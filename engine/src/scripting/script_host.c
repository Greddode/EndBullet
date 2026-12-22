// What a script language in its own library gets from the engine (ScriptHost, script_language.h):
// the engine's script API, which lives in the Lua state, and the components of entities.
//
// Anything that can raise a Lua error runs in a protected call, so no error ever jumps over the
// language's own frames. Reading a plain table cannot raise one.
#include "engine/script_language.h"
#include "engine/log.h"
#include "engine/scene.h"
#include "engine/vfs.h"
#include "scripting/script_internal.h"
#include "scripting/script_vm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CALLBACK_META "eb.callback"
#define MAX_CALLBACK_ARGS 16

// ---------- Errors ----------

static const char *h_error(ScriptVM *vm) { return vm->host_error; }

static void h_set_error(ScriptVM *vm, const char *message) { snprintf(vm->host_error, sizeof vm->host_error, "%s", message ? message : ""); }

static bool fail(ScriptVM *vm, const char *fmt, const char *a, const char *b) {
    snprintf(vm->host_error, sizeof vm->host_error, fmt, a, b);
    return false;
}

// Runs fn(op) in protected mode, leaving its results on the stack
static bool protect(ScriptVM *vm, lua_CFunction fn, void *op) {
    lua_State *L = vm->at;
    if (!lua_checkstack(L, 8)) return fail(vm, "%s%s", "too many nested calls", "");
    lua_pushcfunction(L, fn);
    lua_pushlightuserdata(L, op);
    if (lua_pcall(L, 1, LUA_MULTRET, 0) == LUA_OK) return true;
    h_set_error(vm, lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "(error object is not a string)");
    lua_pop(L, 1);
    return false;
}

// ---------- From Lua ----------

// Plain data (copied by the language), or something whose identity matters: it has a metatable or
// functions of its own
static bool is_plain(lua_State *L, int slot) {
    if (lua_getmetatable(L, slot)) { lua_pop(L, 1); return false; }
    if (!lua_checkstack(L, 3)) return false;
    for (lua_pushnil(L); lua_next(L, slot); lua_pop(L, 1))
        if (lua_isfunction(L, -1)) { lua_pop(L, 2); return false; }
    return true;
}

static void read_value(lua_State *L, int slot, bool live, ScriptValue *v) {
    memset(v, 0, sizeof *v);
    switch (lua_type(L, slot)) {
    case LUA_TNIL: case LUA_TNONE: v->kind = SCRIPT_NIL; break;
    case LUA_TBOOLEAN: v->kind = SCRIPT_BOOL; v->as.boolean = lua_toboolean(L, slot); break;
    case LUA_TNUMBER:
        if (lua_isinteger(L, slot)) { v->kind = SCRIPT_INTEGER; v->as.integer = lua_tointeger(L, slot); }
        else { v->kind = SCRIPT_NUMBER; v->as.number = lua_tonumber(L, slot); }
        break;
    case LUA_TSTRING: v->kind = SCRIPT_STRING; v->as.string = lua_tolstring(L, slot, &v->length); break;
    case LUA_TFUNCTION: {
        lua_Debug d;
        lua_pushvalue(L, slot);
        lua_getinfo(L, ">S", &d);
        v->kind = SCRIPT_FUNCTION;
        v->as.slot = slot;
        v->length = d.what[0] == 'C' || d.source[0] == '=' ? SCRIPT_FROM_ENGINE : 0;   // C, or the engine's Lua parts (scripts are "@file")
        break;
    }
    case LUA_TTABLE: case LUA_TUSERDATA:
        v->kind = lua_istable(L, slot) && !live && is_plain(L, slot) ? SCRIPT_TABLE : SCRIPT_OBJECT;
        v->as.slot = slot;
        if (lua_getmetatable(L, slot)) { v->length = 1; lua_pop(L, 1); }
        break;
    default: v->kind = SCRIPT_OBJECT; v->as.slot = slot; break;
    }
}

// ---------- To Lua ----------

typedef struct { ScriptVM *vm; int language; void *held; } Callback;

static int callback_gc(lua_State *L) {
    Callback *c = luaL_checkudata(L, 1, CALLBACK_META);
    if (c->held && c->vm->states[c->language]) Script_LanguageAt(c->language)->drop_function(c->vm->states[c->language], c->held);
    c->held = NULL;
    return 0;
}

static int callback_call(lua_State *L) {
    Callback *c = lua_touserdata(L, lua_upvalueindex(1));
    ScriptVM *vm = c->vm;
    void *state = vm->states[c->language];
    if (!state || !c->held) return luaL_error(L, "the script this function belongs to is gone");
    int n = lua_gettop(L);
    ScriptValue args[MAX_CALLBACK_ARGS];
    if (n > MAX_CALLBACK_ARGS) n = MAX_CALLBACK_ARGS;
    lua_settop(L, n);
    luaL_checkstack(L, 16, "too many nested calls");
    for (int i = 0; i < n; i++) read_value(L, i + 1, false, &args[i]);
    lua_State *before = vm->at;
    vm->at = L;
    bool ok = Script_LanguageAt(c->language)->call_function(state, c->held, args, n);
    vm->at = before;
    if (!ok) { lua_pushstring(L, vm->host_error); return lua_error(L); }
    return lua_gettop(L) - n;                                  // what 'give' left
}

// Pushes the Lua function that calls the language's. The same one each time while Lua has it, so
// that what was added by function can be removed by it.
static void push_callback(lua_State *L, ScriptVM *vm, const ScriptValue *v) {
    int language = 0;
    while (language < SCRIPT_MAX_LANGUAGES && vm->states[language] != v->as.callback.state) language++;
    if (language == SCRIPT_MAX_LANGUAGES || !Script_LanguageAt(language)->hold_function) luaL_error(L, "a function of an unknown language");
    if (!luaL_getsubtable(L, LUA_REGISTRYINDEX, CALLBACK_META "s")) {
        lua_createtable(L, 0, 1);
        lua_pushliteral(L, "v");
        lua_setfield(L, -2, "__mode");
        lua_setmetatable(L, -2);
    }
    if (lua_rawgetp(L, -1, v->as.callback.function) == LUA_TNIL) {
        lua_pop(L, 1);
        Callback *c = lua_newuserdatauv(L, sizeof *c, 0);
        *c = (Callback){ vm, language, NULL };
        if (luaL_newmetatable(L, CALLBACK_META)) { lua_pushcfunction(L, callback_gc); lua_setfield(L, -2, "__gc"); }
        lua_setmetatable(L, -2);
        c->held = Script_LanguageAt(language)->hold_function(vm->states[language], v->as.callback.function);
        if (!c->held) luaL_error(L, "out of memory");
        lua_pushcclosure(L, callback_call, 1);
        lua_pushvalue(L, -1);
        lua_rawsetp(L, -3, v->as.callback.function);
    }
    lua_remove(L, -2);
}

void ScriptHost_ForgetCallbacks(ScriptVM *vm, const void *state) {
    lua_State *L = vm->L;
    if (!lua_checkstack(L, 6)) return;
    if (lua_getfield(L, LUA_REGISTRYINDEX, CALLBACK_META "s") == LUA_TTABLE)
        for (lua_pushnil(L); lua_next(L, -2);) {
            const Callback *c = lua_getupvalue(L, -1, 1) ? lua_touserdata(L, -1) : NULL;
            lua_pop(L, 2);
            if (c && vm->states[c->language] == state) { lua_pushvalue(L, -1); lua_pushnil(L); lua_rawset(L, -4); }
        }
    lua_pop(L, 1);
}

static const ScriptValue *push_value(lua_State *L, ScriptVM *vm, const ScriptValue *v, const ScriptValue *end) {
    luaL_checkstack(L, 6, "a table nested too deeply");
    if (v >= end) return luaL_error(L, "a table without an end"), v;
    switch (v->kind) {
    case SCRIPT_BOOL:    lua_pushboolean(L, v->as.boolean); break;
    case SCRIPT_INTEGER: lua_pushinteger(L, (lua_Integer)v->as.integer); break;
    case SCRIPT_NUMBER:  lua_pushnumber(L, v->as.number); break;
    case SCRIPT_STRING:  lua_pushlstring(L, v->as.string, v->length); break;
    case SCRIPT_ENTITY:  Script_PushEntity(L, v->as.entity); break;
    case SCRIPT_OBJECT:  lua_rawgeti(L, LUA_REGISTRYINDEX, v->as.object); break;
    case SCRIPT_CALLBACK: push_callback(L, vm, v); break;
    case SCRIPT_TABLE:
        lua_newtable(L);
        for (v++; v < end && v->kind != SCRIPT_END;) {
            v = push_value(L, vm, v, end);
            v = push_value(L, vm, v, end);
            if (lua_isnil(L, -2)) lua_pop(L, 2); else lua_rawset(L, -3);
        }
        break;
    default: lua_pushnil(L); break;
    }
    return v + 1;
}

// ---------- Values ----------

typedef struct { ScriptVM *vm; int object; const ScriptValue *key, *values; int count; const char *name; int ref; } Op;

static int p_global(lua_State *L) { const Op *op = lua_touserdata(L, 1); lua_getglobal(L, op->name); return 1; }

static int p_call(lua_State *L) {
    const Op *op = lua_touserdata(L, 1);
    lua_settop(L, 0);
    lua_rawgeti(L, LUA_REGISTRYINDEX, op->object);
    for (const ScriptValue *v = op->values, *end = v + op->count; v < end;) v = push_value(L, op->vm, v, end);
    lua_call(L, lua_gettop(L) - 1, LUA_MULTRET);
    return lua_gettop(L);
}

static int p_get(lua_State *L) {
    const Op *op = lua_touserdata(L, 1);
    lua_rawgeti(L, LUA_REGISTRYINDEX, op->object);
    push_value(L, op->vm, op->key, op->key + 1);
    lua_pushvalue(L, -1);
    lua_gettable(L, -3);
    // Its own, or its class's?
    bool own = !lua_isfunction(L, -1) || !lua_istable(L, -3);
    if (own) own = !lua_isfunction(L, -1) || !lua_isuserdata(L, -3);
    else { lua_pushvalue(L, -2); own = lua_rawget(L, -4) != LUA_TNIL; lua_pop(L, 1); }
    lua_pushboolean(L, !own);
    return 2;
}

static int p_set(lua_State *L) {
    const Op *op = lua_touserdata(L, 1);
    lua_rawgeti(L, LUA_REGISTRYINDEX, op->object);
    push_value(L, op->vm, op->key, op->key + 1);
    push_value(L, op->vm, op->values, op->values + op->count);
    lua_settable(L, -3);
    return 0;
}

static int p_give(lua_State *L) {
    const Op *op = lua_touserdata(L, 1);
    lua_settop(L, 0);
    for (const ScriptValue *v = op->values, *end = v + op->count; v < end;) v = push_value(L, op->vm, v, end);
    return lua_gettop(L);
}

static int p_keep(lua_State *L) {                             // the value is the second argument
    Op *op = lua_touserdata(L, 1);
    lua_settop(L, 2);
    op->ref = luaL_ref(L, LUA_REGISTRYINDEX);
    return 0;
}

static int  h_mark(ScriptVM *vm) { return lua_gettop(vm->at); }
static void h_reset(ScriptVM *vm, int mark) { lua_settop(vm->at, mark); }

static bool h_global(ScriptVM *vm, const char *name, ScriptValue *out) {
    Op op = { .vm = vm };
    op.name = name;
    if (!protect(vm, p_global, &op)) return false;
    read_value(vm->at, lua_gettop(vm->at), true, out);
    return true;
}

static int h_keep(ScriptVM *vm, int slot) {
    lua_State *L = vm->at;
    Op op = { .vm = vm };
    if (!lua_checkstack(L, 4)) { fail(vm, "%s%s", "too many nested calls", ""); return 0; }
    lua_pushcfunction(L, p_keep);
    lua_pushlightuserdata(L, &op);
    lua_pushvalue(L, slot);
    if (lua_pcall(L, 2, 0, 0) == LUA_OK) return op.ref;
    h_set_error(vm, lua_tostring(L, -1));
    lua_pop(L, 1);
    return 0;
}

static void h_drop(ScriptVM *vm, int object) { luaL_unref(vm->L, LUA_REGISTRYINDEX, object); }

static int h_slot_of(ScriptVM *vm, int object) {
    if (!lua_checkstack(vm->at, 2)) { fail(vm, "%s%s", "too many nested calls", ""); return 0; }
    lua_rawgeti(vm->at, LUA_REGISTRYINDEX, object);
    return lua_gettop(vm->at);
}

static const void *h_identity(ScriptVM *vm, int slot) { return lua_topointer(vm->at, slot); }

static bool h_call(ScriptVM *vm, int function, const ScriptValue *values, int value_count, bool live,
                   ScriptValue *results, int max, int *count) {
    Op op = { .vm = vm };
    op.object = function;
    op.values = values;
    op.count = value_count;
    int before = lua_gettop(vm->at);
    ScriptVM_ResetBudget(vm);
    if (!protect(vm, p_call, &op)) return false;
    *count = lua_gettop(vm->at) - before;
    if (!lua_checkstack(vm->at, 8)) return fail(vm, "%s%s", "too many results", "");
    for (int i = 0; i < *count && i < max; i++) read_value(vm->at, before + 1 + i, live, &results[i]);
    return true;
}

static bool h_get(ScriptVM *vm, int object, const ScriptValue *key, ScriptValue *out) {
    Op op = { .vm = vm };
    op.object = object;
    op.key = key;
    if (!protect(vm, p_get, &op)) return false;
    bool method = lua_toboolean(vm->at, -1);
    lua_pop(vm->at, 1);
    read_value(vm->at, lua_gettop(vm->at), true, out);
    if (method) out->length |= SCRIPT_METHOD;
    return true;
}

static bool h_set(ScriptVM *vm, int object, const ScriptValue *key, const ScriptValue *values, int value_count) {
    Op op = { .vm = vm };
    op.object = object;
    op.key = key;
    op.values = values;
    op.count = value_count;
    return protect(vm, p_set, &op);
}

static int h_list_length(ScriptVM *vm, int slot) {
    lua_State *L = vm->at;
    if (!lua_checkstack(L, 3)) return -1;
    int n = 0, top = lua_gettop(L), length = (int)lua_rawlen(L, slot);
    for (lua_pushnil(L); lua_next(L, slot); lua_pop(L, 1)) {
        n++;
        if (!lua_isinteger(L, -2) || lua_tointeger(L, -2) < 1 || lua_tointeger(L, -2) > length) { lua_settop(L, top); return -1; }
    }
    return n == length ? n : -1;
}

static int h_length(ScriptVM *vm, int slot) { return (int)lua_rawlen(vm->at, slot); }

static bool h_next(ScriptVM *vm, int slot, bool live, int *cursor, ScriptValue *key, ScriptValue *value) {
    lua_State *L = vm->at;
    if (!*cursor) {
        if (!lua_istable(L, slot) || !lua_checkstack(L, 8)) return false;
        lua_pushnil(L);
        *cursor = lua_gettop(L);
    } else {
        lua_settop(L, *cursor);                               // the last key
    }
    if (!lua_next(L, slot)) return false;
    read_value(L, *cursor, live, key);
    read_value(L, *cursor + 1, live, value);
    return true;
}

static bool h_give(ScriptVM *vm, const ScriptValue *values, int value_count) {
    Op op = { .vm = vm };
    op.values = values;
    op.count = value_count;
    return protect(vm, p_give, &op);
}

// ---------- Components ----------

static const char *const value_names[] = { "x", "y", "z", "w" };
static const char *const color_names[] = { "r", "g", "b", "a" };

static int value_parts(FieldKind k) { return k == FIELD_VEC2 ? 2 : k == FIELD_VEC3 ? 3 : 4; }

static ComponentId component(ScriptVM *vm, const char *type) {
    ComponentId id = World_FindComponent(vm->w, type);
    if (id == COMPONENT_NONE) {
        const TypeInfo *t = Reflect_Find(type);               // known, but new to this world
        if (t) id = World_RegisterComponent(vm->w, t);
    }
    if (id == COMPONENT_NONE) fail(vm, "no component type called '%s'%s", type, "");
    return id;
}

static bool h_add_component(ScriptVM *vm, Entity entity, const char *type) {
    ComponentId id = component(vm, type);
    if (id == COMPONENT_NONE) return false;
    if (!World_IsAlive(vm->w, entity)) return fail(vm, "the entity is not alive%s%s", "", "");
    if (World_Has(vm->w, entity, id)) return true;
    if (strcmp(World_ComponentType(vm->w, id)->name, "Hierarchy") == 0) return fail(vm, "Hierarchy is added by world.spawn%s%s", "", "");
    return World_AddRaw(vm->w, entity, id) ? true : fail(vm, "could not add %s%s", type, "");
}

static int h_view(ScriptVM *vm, Entity entity, const char *type, ScriptView *out) {
    ComponentId id = component(vm, type);
    if (id == COMPONENT_NONE) return -1;
    if (!World_Has(vm->w, entity, id)) return 0;
    const TypeInfo *t = World_ComponentType(vm->w, id);
    *out = (ScriptView){ .kind = SCRIPT_VIEW_STRUCT, .entity = entity, .component = id, .root = t, .type = t };
    return 1;
}

static bool h_view_of(ScriptVM *vm, ScriptView *v, Entity entity) {
    if (!World_Has(vm->w, entity, v->component)) return false;
    v->entity = entity;
    v->root = v->type = World_ComponentType(vm->w, v->component);
    return true;
}

// The viewed bytes, or NULL if the component is gone
static char *view_bytes(ScriptVM *vm, ScriptView *v) {
    const TypeInfo *now = World_ComponentType(vm->w, v->component);
    if (now != v->root) {
        // Reloaded game code: fine while the layout is the same
        if (!now || !Reflect_SameLayout(now, v->root)) {
            fail(vm, "this %s is out of date (its type was reloaded with a new layout): get the component again%s", v->root->name, "");
            return NULL;
        }
        v->root = now;
    }
    char *base = World_GetRaw(vm->w, v->entity, v->component);
    if (!base) {
        if (World_IsAlive(vm->w, v->entity)) fail(vm, "the entity has no %s any more%s", v->root->name, "");
        else fail(vm, "the entity is gone, and its %s with it%s", v->root->name, "");
        return NULL;
    }
    return base + v->offset;
}

static const char *view_type_name(const ScriptView *v) {
    if (v->kind == SCRIPT_VIEW_STRUCT) return v->type->name;
    return v->kind == SCRIPT_VIEW_ARRAY ? v->field->name : v->value_kind == FIELD_COLOR ? "color" : "vector";
}

static bool is_composite(FieldKind k) {
    return k == FIELD_VEC2 || k == FIELD_VEC3 || k == FIELD_VEC4 || k == FIELD_QUAT || k == FIELD_COLOR || k == FIELD_STRUCT;
}
static bool is_array(const FieldInfo *f) { return f->count > 1 && f->kind != FIELD_STRING && f->kind != FIELD_ASSET && f->kind != FIELD_STRUCT; }

static int read_field(FieldKind kind, const FieldInfo *f, const char *p, ScriptValue *out) {
    memset(out, 0, sizeof *out);
    switch (kind) {
    case FIELD_BOOL:   { bool b; memcpy(&b, p, sizeof b); out->kind = SCRIPT_BOOL; out->as.boolean = b; break; }
    case FIELD_I32:    { int32_t i; memcpy(&i, p, 4); out->kind = SCRIPT_INTEGER; out->as.integer = i; break; }
    case FIELD_U32:    { uint32_t u; memcpy(&u, p, 4); out->kind = SCRIPT_INTEGER; out->as.integer = u; break; }
    case FIELD_F32:    { float x; memcpy(&x, p, 4); out->kind = SCRIPT_NUMBER; out->as.number = x; break; }
    case FIELD_ENTITY: { uint32_t u; memcpy(&u, p, 4); out->kind = SCRIPT_ENTITY; out->as.entity = u; break; }
    case FIELD_ENUM: {
        int32_t i;
        memcpy(&i, p, 4);
        if (i >= 0 && i < f->enum_count && f->enum_names && f->enum_names[i]) {
            out->kind = SCRIPT_STRING;
            out->as.string = f->enum_names[i];
            out->length = strlen(f->enum_names[i]);
        } else { out->kind = SCRIPT_INTEGER; out->as.integer = i; }
        break;
    }
    default:                                                  // STRING, ASSET
        out->kind = SCRIPT_STRING;
        out->as.string = p;
        while (out->length < f->size && p[out->length]) out->length++;
        break;
    }
    return 1;
}

static int h_view_count(const ScriptView *v) {
    return v->kind == SCRIPT_VIEW_STRUCT ? v->type->field_count : v->kind == SCRIPT_VIEW_ARRAY ? (int)v->field->count : value_parts(v->value_kind);
}

static const char *h_view_name(const ScriptView *v, int part) {
    if (v->kind == SCRIPT_VIEW_ARRAY || part < 0 || part >= h_view_count(v)) return NULL;
    return v->kind == SCRIPT_VIEW_STRUCT ? v->type->fields[part].name : (v->value_kind == FIELD_COLOR ? color_names : value_names)[part];
}

static int h_view_get(ScriptVM *vm, ScriptView *v, int part, ScriptValue *out, ScriptView *sub) {
    if (part < 0 || part >= h_view_count(v)) return fail(vm, "%s: there is no such part%s", view_type_name(v), "");
    const char *p = view_bytes(vm, v);
    if (!p) return 0;
    if (v->kind == SCRIPT_VIEW_VALUE) {
        memset(out, 0, sizeof *out);
        if (v->value_kind == FIELD_COLOR) { out->kind = SCRIPT_INTEGER; out->as.integer = (unsigned char)p[part]; }
        else { float x; memcpy(&x, p + part * 4, 4); out->kind = SCRIPT_NUMBER; out->as.number = x; }
        return 1;
    }
    bool in_array = v->kind == SCRIPT_VIEW_ARRAY;
    const FieldInfo *f = in_array ? v->field : &v->type->fields[part];
    uint32_t offset = in_array ? (uint32_t)part * (f->size / f->count) : f->offset;
    if (!in_array && is_array(f)) {
        *sub = *v;
        sub->kind = SCRIPT_VIEW_ARRAY;
        sub->field = f;
        sub->value_kind = f->kind;
        sub->offset += offset;
        return 2;
    }
    if (is_composite(f->kind)) {
        *sub = *v;
        sub->kind = f->kind == FIELD_STRUCT ? SCRIPT_VIEW_STRUCT : SCRIPT_VIEW_VALUE;
        sub->type = f->type;
        sub->field = f;
        sub->value_kind = f->kind;
        sub->offset += offset;
        return 2;
    }
    return read_field(f->kind, f, p + offset, out);
}

static bool whole(const ScriptValue *v, int64_t lo, int64_t hi, int64_t *out) {
    if (v->kind == SCRIPT_INTEGER) *out = v->as.integer;
    else if (v->kind == SCRIPT_NUMBER && v->as.number >= -9e15 && v->as.number <= 9e15 && v->as.number == (double)(int64_t)v->as.number) *out = (int64_t)v->as.number;
    else return false;
    return *out >= lo && *out <= hi;
}

static bool write_field(ScriptVM *vm, FieldKind kind, const FieldInfo *f, char *p, const char *name, const ScriptValue *v) {
    int64_t i;
    switch (kind) {
    case FIELD_BOOL:
        if (v->kind != SCRIPT_BOOL) return fail(vm, "%s: expected true or false%s", name, "");
        memcpy(p, &v->as.boolean, sizeof(bool));
        return true;
    case FIELD_I32: {
        if (!whole(v, INT32_MIN, INT32_MAX, &i)) return fail(vm, "%s: expected a whole number in range%s", name, "");
        int32_t x = (int32_t)i;
        memcpy(p, &x, 4);
        return true;
    }
    case FIELD_U32: {
        if (!whole(v, 0, UINT32_MAX, &i)) return fail(vm, "%s: expected a whole number, 0 or more%s", name, "");
        uint32_t x = (uint32_t)i;
        memcpy(p, &x, 4);
        return true;
    }
    case FIELD_ENTITY: {
        i = 0;
        if (v->kind != SCRIPT_NIL && !whole(v, 0, UINT32_MAX, &i)) return fail(vm, "%s: expected an entity%s", name, "");
        uint32_t x = (uint32_t)i;
        memcpy(p, &x, 4);
        return true;
    }
    case FIELD_F32: {
        if (v->kind != SCRIPT_NUMBER && v->kind != SCRIPT_INTEGER) return fail(vm, "%s: expected a number%s", name, "");
        float x = v->kind == SCRIPT_NUMBER ? (float)v->as.number : (float)v->as.integer;
        memcpy(p, &x, 4);
        return true;
    }
    case FIELD_ENUM: {
        int32_t x = -1;
        if (v->kind == SCRIPT_STRING) {
            for (int k = 0; k < f->enum_count && x < 0; k++)
                if (f->enum_names && f->enum_names[k] && strcmp(f->enum_names[k], v->as.string) == 0) x = k;
            if (x < 0) {
                char list[512] = "";
                for (int k = 0; k < f->enum_count; k++) {
                    size_t n = strlen(list);
                    snprintf(list + n, sizeof list - n, "%s%s", k ? ", " : "", f->enum_names && f->enum_names[k] ? f->enum_names[k] : "?");
                }
                return fail(vm, "%s: no such value (it can be: %s)", name, list);
            }
        } else if (whole(v, INT32_MIN, INT32_MAX, &i)) x = (int32_t)i;
        else return fail(vm, "%s: expected the name of a value%s", name, "");
        memcpy(p, &x, 4);
        return true;
    }
    case FIELD_STRING: case FIELD_ASSET: {
        if (v->kind != SCRIPT_STRING) return fail(vm, "%s: expected a string%s", name, "");
        if (!f->size) return true;
        size_t n = v->length < f->size - 1 ? v->length : f->size - 1;
        if (n < v->length) while (n > 0 && ((unsigned char)v->as.string[n] & 0xC0) == 0x80) n--;      // not inside a UTF-8 character
        char *copy = malloc(n + 1);                           // the text may be this very field's
        if (!copy) return fail(vm, "out of memory%s%s", "", "");
        memcpy(copy, v->as.string, n);
        memset(p, 0, f->size);
        memcpy(p, copy, n);
        free(copy);
        return true;
    }
    default: return fail(vm, "%s: expected an object with its parts%s", name, "");
    }
}

static bool h_view_set(ScriptVM *vm, ScriptView *v, int part, const ScriptValue *value) {
    char name[192];
    if (part < 0 || part >= h_view_count(v)) return fail(vm, "%s: there is no such part%s", view_type_name(v), "");
    bool in_struct = v->kind == SCRIPT_VIEW_STRUCT;
    const FieldInfo *f = in_struct ? &v->type->fields[part] : v->field;
    // A vector's parts follow its field: read-only counts for them too
    if (v->kind == SCRIPT_VIEW_ARRAY) snprintf(name, sizeof name, "%s.%s[%d]", v->root->name, f->name, part);
    else if (in_struct) snprintf(name, sizeof name, "%s.%s", v->type->name, f->name);
    else snprintf(name, sizeof name, "%s.%s", f->name, h_view_name(v, part));
    if (f->flags & FIELD_READONLY) return fail(vm, "%s is read-only%s", name, "");
    char *p = view_bytes(vm, v);
    if (!p) return false;
    if (v->kind == SCRIPT_VIEW_VALUE) {
        if (value->kind != SCRIPT_NUMBER && value->kind != SCRIPT_INTEGER) return fail(vm, "%s: expected a number%s", name, "");
        double x = value->kind == SCRIPT_NUMBER ? value->as.number : (double)value->as.integer;
        if (v->value_kind == FIELD_COLOR) p[part] = (char)(unsigned char)(!(x > 0) ? 0 : x > 255 ? 255 : x + 0.5);
        else { float number = (float)x; memcpy(p + part * 4, &number, 4); }
        return true;
    }
    if (in_struct && is_array(f)) return fail(vm, "%s: expected an array%s", name, "");
    return write_field(vm, f->kind, f, p + (in_struct ? f->offset : (uint32_t)part * (f->size / f->count)), name, value);
}

static int h_entities(ScriptVM *vm, const char *const *types, int type_count, Entity **out) {
    *out = NULL;
    if (type_count < 1 || type_count > QUERY_MAX_TERMS) { fail(vm, "world.each takes 1 to 8 type names%s%s", "", ""); return -1; }
    ComponentId ids[QUERY_MAX_TERMS];
    uint32_t most = UINT32_MAX, n = 0;
    for (int i = 0; i < type_count; i++) {
        ids[i] = component(vm, types[i]);
        if (ids[i] == COMPONENT_NONE) return -1;
        uint32_t c = World_ComponentCount(vm->w, ids[i]);
        if (c < most) most = c;
    }
    Entity *list = malloc(((size_t)most + 1) * sizeof *list);
    if (!list) { fail(vm, "out of memory%s%s", "", ""); return -1; }
    for (Query q = World_Query(vm->w, ids, type_count); Query_Next(&q) && n < most;) list[n++] = q.entity;
    for (uint32_t i = 0; i < n / 2; i++) { Entity t = list[i]; list[i] = list[n - 1 - i]; list[n - 1 - i] = t; }      // the query runs backwards
    *out = list;
    return (int)n;
}

static void h_free_entities(Entity *entities) { free(entities); }

static uint32_t h_component_type(ScriptVM *vm, const char *type, size_t size) {
    ComponentId id = component(vm, type);
    if (id == COMPONENT_NONE) return 0;
    if (World_ComponentType(vm->w, id)->size != size) { fail(vm, "the component %s has changed: build the scripts again%s", type, ""); return 0; }
    return (uint32_t)id + 1;
}

static void *h_component(ScriptVM *vm, Entity entity, uint32_t type) { return type ? World_GetRaw(vm->w, entity, (ComponentId)(type - 1)) : NULL; }

// ---------- The table ----------

static void h_log(int level, const char *text) {
    if (level == 2) Log_Error("%s", text);
    else if (level == 1) Log_Warning("%s", text);
    else Log_Info("%s", text);
}

static void h_free_text(char *text) { VirtualFiles_Free(text); }

const ScriptHost *Script_Host(void) {
    static const ScriptHost host = {
        .version = SCRIPT_LANGUAGE_VERSION, .report_error = Script_ReportError, .log = h_log,
        .read_file = ScriptVM_ReadImport, .free_text = h_free_text, .error = h_error, .set_error = h_set_error,
        .mark = h_mark, .reset = h_reset, .global = h_global, .keep = h_keep, .drop = h_drop, .slot_of = h_slot_of,
        .identity = h_identity, .call = h_call, .get = h_get, .set = h_set, .list_length = h_list_length,
        .length = h_length, .next = h_next, .give = h_give,
        .add_component = h_add_component, .view = h_view, .view_of = h_view_of, .view_get = h_view_get, .view_set = h_view_set,
        .view_count = h_view_count, .view_name = h_view_name, .entities = h_entities, .free_entities = h_free_entities,
        .component_type = h_component_type, .component = h_component,
    };
    return &host;
}
