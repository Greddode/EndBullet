// Lua access to a World: the 'world' object, component views through reflection, and the
// conversions between Lua values and engine values. See script.h for the Lua API.
#include "scripting/script_internal.h"
#include "engine/script_language.h"
#include "engine/scene.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define VIEW_META  "eb.view"
#define WORLD_META "eb.world"

// ---------- Views ----------

// A view names a place inside a component: the entity, the component type and a byte
// offset. Every access looks the component up again (O(1)), so a view never holds a
// pointer that adding or removing components could leave dangling.
typedef enum { VIEW_STRUCT, VIEW_ARRAY, VIEW_VALUE } ViewTag;

typedef struct {
    ViewTag          tag;
    FieldKind        kind;      // VIEW_VALUE: VEC2/3/4, QUAT or COLOR; VIEW_ARRAY: element kind
    Entity           e;
    ComponentId      cid;
    uint32_t         offset;    // of the viewed bytes inside the component
    const TypeInfo  *root;      // the component's type when the view was made
    const TypeInfo  *type;      // VIEW_STRUCT: the struct's type
    const FieldInfo *field;     // VIEW_ARRAY: the array field
} View;

static const char *value_names[] = { "x", "y", "z", "w" };
static const char *color_names[] = { "r", "g", "b", "a" };

static int value_parts(FieldKind k) {
    return k == FIELD_VEC2 ? 2 : k == FIELD_VEC3 ? 3 : 4;
}

static const char *value_kind_name(FieldKind k) {
    switch (k) {
    case FIELD_VEC2:  return "vector2";
    case FIELD_VEC3:  return "vector3";
    case FIELD_VEC4:  return "vector4";
    case FIELD_QUAT:  return "quaternion";
    case FIELD_COLOR: return "color";
    default:          return Reflect_KindName(k);
    }
}

static View *push_view(lua_State *L, ViewTag tag, const View *from, uint32_t offset) {
    View *v = lua_newuserdatauv(L, sizeof(View), 0);
    *v = *from;
    v->tag = tag;
    v->offset = offset;
    luaL_setmetatable(L, VIEW_META);
    return v;
}

// The viewed bytes, or a Lua error if the component is gone
static char *view_ptr(lua_State *L, View *v) {
    World *world = Script_ContextWorld(L);
    const TypeInfo *now = World_ComponentType(world, v->cid);
    if (now != v->root) {
        // Reloaded code: fine if the layout is the same (old descriptions stay valid)
        if (!now || !Reflect_SameLayout(now, v->root))
            luaL_error(L, "this %s view is out of date (the type was reloaded with a new layout): get the component again",
                       v->root->name);
        v->root = now;
    }
    void *base = World_GetRaw(world, v->e, v->cid);
    if (!base) {
        if (!World_IsAlive(world, v->e)) luaL_error(L, "entity %d is gone (its %s view can no longer be used)", (int)v->e, v->root->name);
        luaL_error(L, "entity %d has no %s any more", (int)v->e, v->root->name);
    }
    return (char *)base + v->offset;
}

// ---------- Reading ----------

static void push_element(lua_State *L, const View *owner, FieldKind kind, const FieldInfo *f, uint32_t off, const char *p) {
    switch (kind) {
    case FIELD_BOOL:   { bool b; memcpy(&b, p, sizeof b); lua_pushboolean(L, b); break; }
    case FIELD_I32:    { int32_t i; memcpy(&i, p, 4); lua_pushinteger(L, i); break; }
    case FIELD_U32:    { uint32_t u; memcpy(&u, p, 4); lua_pushinteger(L, (lua_Integer)u); break; }
    case FIELD_F32:    { float x; memcpy(&x, p, 4); lua_pushnumber(L, x); break; }
    case FIELD_ENTITY: { uint32_t u; memcpy(&u, p, 4); Script_PushEntity(L, u); break; }
    case FIELD_ENUM: {
        int32_t i;
        memcpy(&i, p, 4);
        if (i >= 0 && i < f->enum_count && f->enum_names && f->enum_names[i]) lua_pushstring(L, f->enum_names[i]);
        else lua_pushinteger(L, i);
        break;
    }
    case FIELD_STRING:
    case FIELD_ASSET: {
        size_t n = 0;
        while (n < f->size && p[n]) n++;
        lua_pushlstring(L, p, n);
        break;
    }
    case FIELD_STRUCT: {
        View *v = push_view(L, VIEW_STRUCT, owner, off);
        v->type = f->type;
        break;
    }
    default: {   // vectors, quaternions and colors
        View *v = push_view(L, VIEW_VALUE, owner, off);
        v->kind = kind;
        break;
    }
    }
}

// Field f of a struct whose bytes start at struct_off (p points at them)
static void push_field(lua_State *L, const View *owner, const FieldInfo *f, uint32_t struct_off, const char *p) {
    uint32_t off = struct_off + f->offset;
    if (f->count > 1 && f->kind != FIELD_STRING && f->kind != FIELD_ASSET && f->kind != FIELD_STRUCT) {
        View *v = push_view(L, VIEW_ARRAY, owner, off);
        v->field = f;
        v->kind = f->kind;
        return;
    }
    push_element(L, owner, f->kind, f, off, p + f->offset);
}

// ---------- Writing ----------

// A number from field 'key' (or array slot 'slot') of the table or view at idx.
// false if it has none (the caller keeps the old value).
static bool part_number(lua_State *L, int idx, const char *key, int slot, lua_Number *out, const char *what) {
    lua_getfield(L, idx, key);
    if (lua_isnil(L, -1) && lua_istable(L, idx)) { lua_pop(L, 1); lua_rawgeti(L, idx, slot); }
    bool have = false;
    if (lua_type(L, -1) == LUA_TNUMBER) { *out = lua_tonumber(L, -1); have = true; }
    else if (!lua_isnil(L, -1)) luaL_error(L, "%s.%s: expected a number, got %s", what, key, luaL_typename(L, -1));
    lua_pop(L, 1);
    return have;
}

static void check_composite(lua_State *L, int idx, const char *what, const char *expected) {
    int t = lua_type(L, idx);
    if (t != LUA_TTABLE && t != LUA_TUSERDATA)
        luaL_error(L, "%s: expected %s, got %s", what, expected, luaL_typename(L, idx));
}

// Reads parts into floats[] (missing ones keep their value)
static void read_floats(lua_State *L, int idx, int n, float *floats, const char *what) {
    idx = lua_absindex(L, idx);
    check_composite(L, idx, what, "a vector (table or view with x, y, z, w)");
    for (int i = 0; i < n; i++) {
        lua_Number x;
        if (part_number(L, idx, value_names[i], i + 1, &x, what)) floats[i] = (float)x;
    }
}

static void read_color(lua_State *L, int idx, unsigned char *rgba, const char *what) {
    idx = lua_absindex(L, idx);
    check_composite(L, idx, what, "a color (table or view with r, g, b, a)");
    for (int i = 0; i < 4; i++) {
        lua_Number x;
        if (!part_number(L, idx, color_names[i], i + 1, &x, what)) continue;
        if (x < 0) x = 0;
        if (x > 255) x = 255;
        rgba[i] = (unsigned char)(x + 0.5);
    }
}

static lua_Integer check_int(lua_State *L, int idx, lua_Integer lo, lua_Integer hi, const char *what) {
    int ok = 0;
    lua_Integer i = lua_type(L, idx) == LUA_TNUMBER ? lua_tointegerx(L, idx, &ok) : 0;
    if (!ok) luaL_error(L, "%s: expected an integer, got %s", what,
                        lua_type(L, idx) == LUA_TNUMBER ? "a fraction" : luaL_typename(L, idx));
    if (i < lo || i > hi) luaL_error(L, "%s: %I is out of range (%I to %I)", what, (LUA_INTEGER)i, (LUA_INTEGER)lo, (LUA_INTEGER)hi);
    return i;
}

// Text cut to fit, never in the middle of a UTF-8 character
static void write_text(char *dst, size_t size, const char *s, size_t len) {
    if (size == 0) return;
    size_t n = len < size - 1 ? len : size - 1;
    if (n < len) while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    memset(dst, 0, size);
    memcpy(dst, s, n);
}

static void write_struct(lua_State *L, int idx, const TypeInfo *t, char *p, const char *what);

static void write_element(lua_State *L, int idx, FieldKind kind, const FieldInfo *f, char *p, const char *what) {
    switch (kind) {
    case FIELD_BOOL: {
        if (!lua_isboolean(L, idx)) luaL_error(L, "%s: expected a boolean, got %s", what, luaL_typename(L, idx));
        bool b = lua_toboolean(L, idx);
        memcpy(p, &b, sizeof b);
        break;
    }
    case FIELD_I32:  { int32_t i = (int32_t)check_int(L, idx, INT32_MIN, INT32_MAX, what); memcpy(p, &i, 4); break; }
    case FIELD_U32:  { uint32_t u = (uint32_t)check_int(L, idx, 0, UINT32_MAX, what); memcpy(p, &u, 4); break; }
    case FIELD_F32: {
        if (lua_type(L, idx) != LUA_TNUMBER) luaL_error(L, "%s: expected a number, got %s", what, luaL_typename(L, idx));
        float x = (float)lua_tonumber(L, idx);
        memcpy(p, &x, 4);
        break;
    }
    case FIELD_ENTITY: {
        uint32_t u = lua_isnil(L, idx) ? 0 : (uint32_t)check_int(L, idx, 0, UINT32_MAX, what);
        memcpy(p, &u, 4);
        break;
    }
    case FIELD_ENUM: {
        int32_t v;
        if (lua_type(L, idx) == LUA_TSTRING) {
            const char *name = lua_tostring(L, idx);
            v = -1;
            for (int i = 0; i < f->enum_count; i++)
                if (f->enum_names && f->enum_names[i] && strcmp(f->enum_names[i], name) == 0) { v = i; break; }
            if (v < 0) {
                luaL_Buffer b;
                luaL_buffinit(L, &b);
                for (int i = 0; i < f->enum_count; i++) {
                    if (i) luaL_addstring(&b, ", ");
                    luaL_addstring(&b, f->enum_names && f->enum_names[i] ? f->enum_names[i] : "?");
                }
                luaL_pushresult(&b);
                luaL_error(L, "%s: no value called '%s' (it can be: %s)", what, name, lua_tostring(L, -1));
            }
        } else {
            v = (int32_t)check_int(L, idx, INT32_MIN, INT32_MAX, what);
        }
        memcpy(p, &v, 4);
        break;
    }
    case FIELD_STRING:
    case FIELD_ASSET: {
        if (lua_type(L, idx) != LUA_TSTRING) luaL_error(L, "%s: expected a string, got %s", what, luaL_typename(L, idx));
        size_t len;
        const char *s = lua_tolstring(L, idx, &len);
        write_text(p, f->size, s, len);
        break;
    }
    case FIELD_STRUCT:
        write_struct(L, idx, f->type, p, what);
        break;
    case FIELD_COLOR: {
        unsigned char c[4];
        memcpy(c, p, 4);
        read_color(L, idx, c, what);
        memcpy(p, c, 4);
        break;
    }
    default: {
        float v[4];
        int n = value_parts(kind);
        memcpy(v, p, (size_t)n * sizeof(float));
        read_floats(L, idx, n, v, what);
        memcpy(p, v, (size_t)n * sizeof(float));
        break;
    }
    }
}

// Field f of the struct at p, from the Lua value at idx
static void write_field(lua_State *L, int idx, const TypeInfo *t, const FieldInfo *f, char *p, const char *what_parent) {
    char what[160];
    snprintf(what, sizeof what, "%s.%s", what_parent ? what_parent : t->name, f->name);
    if (f->flags & FIELD_READONLY) luaL_error(L, "%s is read-only", what);
    idx = lua_absindex(L, idx);
    char *fp = p + f->offset;
    if (f->count > 1 && f->kind != FIELD_STRING && f->kind != FIELD_ASSET && f->kind != FIELD_STRUCT) {
        check_composite(L, idx, what, "an array (table or view)");
        uint32_t esize = f->size / f->count;
        for (uint32_t i = 0; i < f->count; i++) {
            lua_geti(L, idx, (lua_Integer)i + 1);
            if (!lua_isnil(L, -1)) {
                char ewhat[176];
                snprintf(ewhat, sizeof ewhat, "%s[%u]", what, (unsigned)i + 1);
                write_element(L, -1, f->kind, f, fp + i * esize, ewhat);
            }
            lua_pop(L, 1);
        }
        return;
    }
    write_element(L, idx, f->kind, f, fp, what);
}

static void write_struct(lua_State *L, int idx, const TypeInfo *t, char *p, const char *what) {
    idx = lua_absindex(L, idx);
    View *src = luaL_testudata(L, idx, VIEW_META);
    if (src && src->tag == VIEW_STRUCT && src->type == t) {
        memmove(p, view_ptr(L, src), t->size);
        return;
    }
    if (!lua_istable(L, idx)) luaL_error(L, "%s: expected a table of %s fields, got %s", what, t->name, luaL_typename(L, idx));
    lua_pushnil(L);
    while (lua_next(L, idx)) {
        if (lua_type(L, -2) != LUA_TSTRING) luaL_error(L, "%s: field names must be strings", what);
        const char *name = lua_tostring(L, -2);
        const FieldInfo *f = Reflect_FindField(t, name);
        if (!f) luaL_error(L, "%s has no field '%s'", what, name);
        write_field(L, -1, t, f, p, what);
        lua_pop(L, 1);
    }
}

// ---------- View metamethods ----------

static int value_index_of(const View *v, const char *key) {
    const char **names = v->kind == FIELD_COLOR ? color_names : value_names;
    for (int i = 0; i < value_parts(v->kind); i++) if (strcmp(names[i], key) == 0) return i;
    return -1;
}

static void push_value_part(lua_State *L, View *v, int i) {
    char *p = view_ptr(L, v);
    if (v->kind == FIELD_COLOR) lua_pushinteger(L, (unsigned char)p[i]);
    else { float x; memcpy(&x, p + i * 4, 4); lua_pushnumber(L, x); }
}

static uint32_t array_index(lua_State *L, const View *v, int idx) {
    int ok = 0;
    lua_Integer i = lua_tointegerx(L, idx, &ok);
    if (!ok || i < 1 || i > (lua_Integer)v->field->count)
        luaL_error(L, "%s.%s: index must be 1 to %d", v->root->name, v->field->name, (int)v->field->count);
    return (uint32_t)(i - 1);
}

static int view_index(lua_State *L) {
    View *v = luaL_checkudata(L, 1, VIEW_META);
    switch (v->tag) {
    case VIEW_STRUCT: {
        const char *key = luaL_checkstring(L, 2);
        const FieldInfo *f = Reflect_FindField(v->type, key);
        if (!f) return luaL_error(L, "%s has no field '%s'", v->type->name, key);
        char *p = view_ptr(L, v);
        push_field(L, v, f, v->offset, p);
        return 1;
    }
    case VIEW_ARRAY: {
        uint32_t i = array_index(L, v, 2);
        uint32_t esize = v->field->size / v->field->count;
        char *p = view_ptr(L, v);
        push_element(L, v, v->kind, v->field, v->offset + i * esize, p + i * esize);
        return 1;
    }
    case VIEW_VALUE: {
        const char *key = luaL_checkstring(L, 2);
        int i = value_index_of(v, key);
        if (i < 0) return luaL_error(L, "%s has no field '%s'", value_kind_name(v->kind), key);
        push_value_part(L, v, i);
        return 1;
    }
    }
    return 0;
}

static int view_newindex(lua_State *L) {
    View *v = luaL_checkudata(L, 1, VIEW_META);
    switch (v->tag) {
    case VIEW_STRUCT: {
        const char *key = luaL_checkstring(L, 2);
        const FieldInfo *f = Reflect_FindField(v->type, key);
        if (!f) return luaL_error(L, "%s has no field '%s'", v->type->name, key);
        char *p = view_ptr(L, v);
        write_field(L, 3, v->type, f, p, v->type->name);
        World_Modified(Script_ContextWorld(L), v->e, v->cid);
        return 0;
    }
    case VIEW_ARRAY: {
        uint32_t i = array_index(L, v, 2);
        uint32_t esize = v->field->size / v->field->count;
        if (v->field->flags & FIELD_READONLY) return luaL_error(L, "%s.%s is read-only", v->root->name, v->field->name);
        char what[160];
        snprintf(what, sizeof what, "%s.%s[%u]", v->root->name, v->field->name, (unsigned)i + 1);
        char *p = view_ptr(L, v);
        write_element(L, 3, v->kind, v->field, p + i * esize, what);
        World_Modified(Script_ContextWorld(L), v->e, v->cid);
        return 0;
    }
    case VIEW_VALUE: {
        const char *key = luaL_checkstring(L, 2);
        int i = value_index_of(v, key);
        if (i < 0) return luaL_error(L, "%s has no field '%s'", value_kind_name(v->kind), key);
        if (lua_type(L, 3) != LUA_TNUMBER)
            return luaL_error(L, "%s.%s: expected a number, got %s", value_kind_name(v->kind), key, luaL_typename(L, 3));
        lua_Number x = lua_tonumber(L, 3);
        char *p = view_ptr(L, v);
        if (v->kind == FIELD_COLOR) p[i] = (char)(unsigned char)(x < 0 ? 0 : x > 255 ? 255 : x + 0.5);
        else { float f = (float)x; memcpy(p + i * 4, &f, 4); }
        World_Modified(Script_ContextWorld(L), v->e, v->cid);
        return 0;
    }
    }
    return 0;
}

static int view_len(lua_State *L) {
    View *v = luaL_checkudata(L, 1, VIEW_META);
    if (v->tag == VIEW_ARRAY) lua_pushinteger(L, v->field->count);
    else if (v->tag == VIEW_VALUE) lua_pushinteger(L, value_parts(v->kind));
    else lua_pushinteger(L, v->type->field_count);
    return 1;
}

static int view_eq(lua_State *L) {
    View *a = luaL_checkudata(L, 1, VIEW_META), *b = luaL_checkudata(L, 2, VIEW_META);
    lua_pushboolean(L, a->tag == b->tag && a->e == b->e && a->cid == b->cid && a->offset == b->offset);
    return 1;
}

static int view_tostring(lua_State *L) {
    View *v = luaL_checkudata(L, 1, VIEW_META);
    char *p = view_ptr(L, v);
    switch (v->tag) {
    case VIEW_STRUCT: lua_pushfstring(L, "%s (entity %d)", v->type->name, (int)v->e); break;
    case VIEW_ARRAY:  lua_pushfstring(L, "%s.%s[%d]", v->root->name, v->field->name, (int)v->field->count); break;
    case VIEW_VALUE: {
        char buf[128];
        if (v->kind == FIELD_COLOR) {
            const unsigned char *c = (const unsigned char *)p;
            snprintf(buf, sizeof buf, "color(%d, %d, %d, %d)", c[0], c[1], c[2], c[3]);
        } else {
            float f[4] = { 0 };
            int n = value_parts(v->kind);
            memcpy(f, p, (size_t)n * 4);
            if (n == 2) snprintf(buf, sizeof buf, "%s(%g, %g)", value_kind_name(v->kind), f[0], f[1]);
            else if (n == 3) snprintf(buf, sizeof buf, "%s(%g, %g, %g)", value_kind_name(v->kind), f[0], f[1], f[2]);
            else snprintf(buf, sizeof buf, "%s(%g, %g, %g, %g)", value_kind_name(v->kind), f[0], f[1], f[2], f[3]);
        }
        lua_pushstring(L, buf);
        break;
    }
    }
    return 1;
}

// pairs(view): the fields of a struct, the elements of an array, the parts of a value
static int view_next(lua_State *L) {
    View *v = luaL_checkudata(L, 1, VIEW_META);
    int i = 0;   // the next position, 0-based
    if (!lua_isnil(L, 2)) {
        if (v->tag == VIEW_ARRAY) i = (int)lua_tointeger(L, 2);
        else {
            const char *key = luaL_checkstring(L, 2);
            if (v->tag == VIEW_VALUE) i = value_index_of(v, key) + 1;
            else {
                const FieldInfo *f = Reflect_FindField(v->type, key);
                i = f ? (int)(f - v->type->fields) + 1 : v->type->field_count;
            }
        }
    }
    int n = v->tag == VIEW_ARRAY ? (int)v->field->count : v->tag == VIEW_VALUE ? value_parts(v->kind) : v->type->field_count;
    if (i >= n) return 0;
    if (v->tag == VIEW_ARRAY) lua_pushinteger(L, i + 1);
    else if (v->tag == VIEW_VALUE) lua_pushstring(L, (v->kind == FIELD_COLOR ? color_names : value_names)[i]);
    else lua_pushstring(L, v->type->fields[i].name);
    lua_pushvalue(L, -1);
    lua_gettable(L, 1);
    return 2;
}

static int view_pairs(lua_State *L) {
    luaL_checkudata(L, 1, VIEW_META);
    lua_pushcfunction(L, view_next);
    lua_pushvalue(L, 1);
    lua_pushnil(L);
    return 3;
}

// ---------- The world object ----------

static void check_world(lua_State *L) { luaL_checkudata(L, 1, WORLD_META); }

// The component type named at idx: registered in the world on first use if the engine
// knows it. Unknown names are an error.
static ComponentId check_type(lua_State *L, int idx) {
    World *world = Script_ContextWorld(L);
    const char *name = luaL_checkstring(L, idx);
    ComponentId id = World_FindComponent(world, name);
    if (id == COMPONENT_NONE) {
        const TypeInfo *t = Reflect_Find(name);
        if (t) id = World_RegisterComponent(world, t);
    }
    if (id == COMPONENT_NONE) luaL_error(L, "no component type called '%s'", name);
    return id;
}

static Entity check_alive(lua_State *L, int idx) {
    Entity entity = Script_CheckEntity(L, idx);
    if (!World_IsAlive(Script_ContextWorld(L), entity)) luaL_error(L, "entity %d is not alive", (int)entity);
    return entity;
}

static void push_component(lua_State *L, Entity entity, ComponentId id) {
    World *world = Script_ContextWorld(L);
    const TypeInfo *t = World_ComponentType(world, id);
    View base = { .e = entity, .cid = id, .root = t, .type = t };
    push_view(L, VIEW_STRUCT, &base, 0);
}

bool Script_ViewPath(lua_State *L, int idx, Entity *entity, char *out, size_t size) {
    const View *v = luaL_testudata(L, idx, VIEW_META);
    if (!v) return false;
    ScriptView view = { v->tag == VIEW_STRUCT ? SCRIPT_VIEW_STRUCT : v->tag == VIEW_ARRAY ? SCRIPT_VIEW_ARRAY : SCRIPT_VIEW_VALUE,
                        v->kind, v->e, v->cid, v->offset, v->root, v->type, v->field };
    *entity = v->e;
    return ScriptView_Path(&view, out, size);
}

void Script_PushViewAt(lua_State *L, Entity entity, const char *path) {
    World *world = Script_ContextWorld(L);
    char part[96];
    size_t n = strcspn(path, ".");
    snprintf(part, sizeof part, "%.*s", (int)n, path);
    ComponentId id = World_FindComponent(world, part);
    if (id == COMPONENT_NONE || !World_GetRaw(world, entity, id)) { lua_pushnil(L); return; }
    push_component(L, entity, id);
    while (path[n] && lua_isuserdata(L, -1)) {
        path += n + 1;
        n = strcspn(path, ".");
        lua_pushlstring(L, path, n);
        if (path[0] >= '0' && path[0] <= '9') { lua_Integer i = lua_tointeger(L, -1); lua_pop(L, 1); lua_pushinteger(L, i + 1); }
        lua_gettable(L, -2);                                  // (an error if the type has no such field any more: the caller's to catch)
        lua_remove(L, -2);
    }
}

static int w_create(lua_State *L) {
    check_world(L);
    Entity entity = World_CreateEntity(Script_ContextWorld(L));
    if (!entity) return luaL_error(L, "the world is full");
    Script_PushEntity(L, entity);
    return 1;
}

static int w_spawn(lua_State *L) {
    check_world(L);
    const char *name = luaL_optstring(L, 2, "Entity");
    Entity parent = lua_isnoneornil(L, 3) ? ENTITY_NULL : check_alive(L, 3);
    Entity entity = Scene_Create(Script_ContextWorld(L), name, parent);
    if (!entity) return luaL_error(L, "the world is full");
    Script_PushEntity(L, entity);
    return 1;
}

static int w_destroy(lua_State *L) {
    check_world(L);
    World *world = Script_ContextWorld(L);
    Entity entity = Script_CheckEntity(L, 2);
    if (!World_IsAlive(world, entity)) return 0;
    if (World_Has(world, entity, World_FindComponent(world, "Hierarchy"))) Scene_DestroyTree(world, entity);
    else World_DestroyEntity(world, entity);
    return 0;
}

static int w_alive(lua_State *L) {
    check_world(L);
    lua_pushboolean(L, World_IsAlive(Script_ContextWorld(L), Script_CheckEntity(L, 2)));
    return 1;
}

static int w_add(lua_State *L) {
    check_world(L);
    Entity entity = check_alive(L, 2);
    ComponentId id = check_type(L, 3);
    World *world = Script_ContextWorld(L);
    if (strcmp(World_ComponentType(world, id)->name, "Hierarchy") == 0 && !World_Has(world, entity, id))
        return luaL_error(L, "Hierarchy is added by world:spawn, not world:add");
    char *p = World_AddRaw(world, entity, id);
    if (!p) return luaL_error(L, "could not add %s", lua_tostring(L, 3));
    if (!lua_isnoneornil(L, 4)) write_struct(L, 4, World_ComponentType(world, id), p, World_ComponentType(world, id)->name);
    push_component(L, entity, id);
    return 1;
}

static int w_get(lua_State *L) {
    check_world(L);
    Entity entity = Script_CheckEntity(L, 2);
    ComponentId id = check_type(L, 3);
    if (World_Has(Script_ContextWorld(L), entity, id)) push_component(L, entity, id);
    else lua_pushnil(L);
    return 1;
}

static int w_has(lua_State *L) {
    check_world(L);
    Entity entity = Script_CheckEntity(L, 2);
    ComponentId id = check_type(L, 3);
    lua_pushboolean(L, World_Has(Script_ContextWorld(L), entity, id));
    return 1;
}

static int w_remove(lua_State *L) {
    check_world(L);
    Entity entity = Script_CheckEntity(L, 2);
    ComponentId id = check_type(L, 3);
    World *world = Script_ContextWorld(L);
    // The tree links would point at an entity without links: change trees with
    // set_parent and destroy instead
    if (strcmp(World_ComponentType(world, id)->name, "Hierarchy") == 0)
        return luaL_error(L, "Hierarchy cannot be removed (use world:set_parent or world:destroy)");
    World_Remove(world, entity, id);
    return 0;
}

static int w_count(lua_State *L) {
    check_world(L);
    ComponentId id = check_type(L, 2);
    lua_pushinteger(L, World_ComponentCount(Script_ContextWorld(L), id));
    return 1;
}

// world:each: the entities are listed when the loop starts, then each one is checked again
// as it comes up, so the loop body may create, destroy, add and remove freely.
typedef struct {
    int         terms, pos, count;
    ComponentId ids[QUERY_MAX_TERMS];
    Entity      entities[];
} EachState;

static int each_next(lua_State *L) {
    EachState *s = lua_touserdata(L, lua_upvalueindex(1));
    World *world = Script_ContextWorld(L);
    while (s->pos < s->count) {
        Entity entity = s->entities[s->pos++];
        bool all = World_IsAlive(world, entity);
        for (int i = 0; all && i < s->terms; i++) all = World_Has(world, entity, s->ids[i]);
        if (!all) continue;
        luaL_checkstack(L, s->terms + 1, "world:each");
        Script_PushEntity(L, entity);
        for (int i = 0; i < s->terms; i++) push_component(L, entity, s->ids[i]);
        return s->terms + 1;
    }
    return 0;
}

static int w_each(lua_State *L) {
    check_world(L);
    int terms = lua_gettop(L) - 1;
    if (terms < 1 || terms > QUERY_MAX_TERMS) return luaL_error(L, "world:each takes 1 to %d type names", QUERY_MAX_TERMS);
    World *world = Script_ContextWorld(L);
    ComponentId ids[QUERY_MAX_TERMS];
    uint32_t most = UINT32_MAX;
    for (int i = 0; i < terms; i++) {
        ids[i] = check_type(L, i + 2);
        uint32_t c = World_ComponentCount(world, ids[i]);
        if (c < most) most = c;
    }
    EachState *s = lua_newuserdatauv(L, sizeof(EachState) + (size_t)most * sizeof(Entity), 0);
    s->terms = terms;
    s->pos = 0;
    s->count = 0;
    memcpy(s->ids, ids, sizeof ids);
    for (Query q = World_Query(world, ids, terms); Query_Next(&q) && (uint32_t)s->count < most;)
        s->entities[s->count++] = q.entity;
    for (int i = 0; i < s->count / 2; i++) {      // the query runs backwards: oldest first is nicer
        Entity t = s->entities[i];
        s->entities[i] = s->entities[s->count - 1 - i];
        s->entities[s->count - 1 - i] = t;
    }
    lua_pushcclosure(L, each_next, 1);
    return 1;
}

static int w_name(lua_State *L) {
    check_world(L);
    lua_pushstring(L, Scene_Name(Script_ContextWorld(L), Script_CheckEntity(L, 2)));
    return 1;
}

static int w_set_name(lua_State *L) {
    check_world(L);
    Entity entity = check_alive(L, 2);
    Scene_SetName(Script_ContextWorld(L), entity, luaL_checkstring(L, 3));
    return 0;
}

static int w_parent(lua_State *L) {
    check_world(L);
    Script_PushEntity(L, Scene_Parent(Script_ContextWorld(L), Script_CheckEntity(L, 2)));
    return 1;
}

static int w_children(lua_State *L) {
    check_world(L);
    World *world = Script_ContextWorld(L);
    Entity entity = lua_isnoneornil(L, 2) ? ENTITY_NULL : Script_CheckEntity(L, 2);
    lua_newtable(L);
    int n = 0;
    if (entity && !World_IsAlive(world, entity)) return 1;
    for (Entity c = entity ? Scene_FirstChild(world, entity) : Scene_FirstRoot(world); c; c = Scene_NextSibling(world, c)) {
        Script_PushEntity(L, c);
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}

static int w_set_parent(lua_State *L) {
    check_world(L);
    Entity entity = check_alive(L, 2);
    Entity parent = lua_isnoneornil(L, 3) ? ENTITY_NULL : check_alive(L, 3);
    lua_pushboolean(L, Scene_SetParent(Script_ContextWorld(L), entity, parent, ENTITY_NULL, lua_toboolean(L, 4)));
    return 1;
}

static int w_position(lua_State *L) {
    check_world(L);
    Entity entity = check_alive(L, 2);
    Script_PushVector3(L, Scene_WorldPosition(Script_ContextWorld(L), entity));
    return 1;
}

static int w_set_position(lua_State *L) {
    check_world(L);
    Entity entity = check_alive(L, 2);
    Scene_SetWorldPosition(Script_ContextWorld(L), entity, Script_CheckVector3(L, 3));
    return 0;
}

static int w_tostring(lua_State *L) {
    lua_pushfstring(L, "world (%d entities)", (int)World_EntityCount(Script_ContextWorld(L)));
    return 1;
}

// ---------- Values ----------

static float opt_part(lua_State *L, int idx, const char *key, int slot, float fallback) {
    lua_Number x;
    return part_number(L, idx, key, slot, &x, "value") ? (float)x : fallback;
}

static void check_vec(lua_State *L, int idx, int n, float *out) {
    idx = lua_absindex(L, idx);
    for (int i = 0; i < n; i++) out[i] = 0;
    read_floats(L, idx, n, out, "argument");
}

Vector2 Script_CheckVector2(lua_State *L, int idx) { float f[4]; check_vec(L, idx, 2, f); return (Vector2){ f[0], f[1] }; }
Vector3 Script_CheckVector3(lua_State *L, int idx) { float f[4]; check_vec(L, idx, 3, f); return (Vector3){ f[0], f[1], f[2] }; }
Vector4 Script_CheckVector4(lua_State *L, int idx) { float f[4]; check_vec(L, idx, 4, f); return (Vector4){ f[0], f[1], f[2], f[3] }; }
Quaternion Script_CheckQuaternion(lua_State *L, int idx) {
    idx = lua_absindex(L, idx);
    float f[4] = { 0, 0, 0, 1 };
    read_floats(L, idx, 4, f, "argument");
    return (Quaternion){ f[0], f[1], f[2], f[3] };
}

Color Script_CheckColor(lua_State *L, int idx) {
    unsigned char c[4] = { 0, 0, 0, 255 };
    read_color(L, idx, c, "argument");
    return (Color){ c[0], c[1], c[2], c[3] };
}

Ray Script_CheckRay(lua_State *L, int idx) {
    idx = lua_absindex(L, idx);
    luaL_checktype(L, idx, LUA_TTABLE);
    Ray r;
    lua_getfield(L, idx, "position");
    r.position = Script_CheckVector3(L, -1);
    lua_getfield(L, idx, "direction");
    r.direction = Script_CheckVector3(L, -1);
    lua_pop(L, 2);
    return r;
}

Entity Script_CheckEntity(lua_State *L, int idx) {
    if (lua_isnoneornil(L, idx)) return ENTITY_NULL;
    int ok = 0;
    lua_Integer i = lua_type(L, idx) == LUA_TNUMBER ? lua_tointegerx(L, idx, &ok) : 0;
    if (!ok || i < 0 || i > (lua_Integer)UINT32_MAX)
        luaL_error(L, "bad argument #%d: expected an entity (integer or nil), got %s", idx, luaL_typename(L, idx));
    return (Entity)i;
}

static void push_floats(lua_State *L, const float *f, int n, const char *const *names) {
    lua_createtable(L, 0, n);
    for (int i = 0; i < n; i++) { lua_pushnumber(L, f[i]); lua_setfield(L, -2, names[i]); }
}

void Script_PushVector2(lua_State *L, Vector2 v)    { float f[2] = { v.x, v.y }; push_floats(L, f, 2, value_names); }
void Script_PushVector3(lua_State *L, Vector3 v)    { float f[3] = { v.x, v.y, v.z }; push_floats(L, f, 3, value_names); }
void Script_PushVector4(lua_State *L, Vector4 v)    { float f[4] = { v.x, v.y, v.z, v.w }; push_floats(L, f, 4, value_names); }
void Script_PushQuaternion(lua_State *L, Quaternion q) { float f[4] = { q.x, q.y, q.z, q.w }; push_floats(L, f, 4, value_names); }

void Script_PushColor(lua_State *L, Color c) {
    unsigned char b[4] = { c.r, c.g, c.b, c.a };
    lua_createtable(L, 0, 4);
    for (int i = 0; i < 4; i++) { lua_pushinteger(L, b[i]); lua_setfield(L, -2, color_names[i]); }
}

void Script_PushRay(lua_State *L, Ray r) {
    lua_createtable(L, 0, 2);
    Script_PushVector3(L, r.position);
    lua_setfield(L, -2, "position");
    Script_PushVector3(L, r.direction);
    lua_setfield(L, -2, "direction");
}

void Script_PushEntity(lua_State *L, Entity entity) {
    if (entity) lua_pushinteger(L, (lua_Integer)entity);
    else lua_pushnil(L);
}

// vector3(x, y, z) or vector3(anything with x, y, z): a plain table
static int make_value(lua_State *L, int n, const char *const *names, float fallback_last) {
    float f[4] = { 0, 0, 0, fallback_last };
    if (lua_istable(L, 1) || lua_isuserdata(L, 1)) {
        for (int i = 0; i < n; i++) f[i] = opt_part(L, 1, names[i], i + 1, f[i]);
    } else {
        for (int i = 0; i < n; i++) f[i] = (float)luaL_optnumber(L, i + 1, f[i]);
    }
    if (names == color_names) {
        lua_createtable(L, 0, 4);
        for (int i = 0; i < 4; i++) {
            float x = f[i] < 0 ? 0 : f[i] > 255 ? 255 : f[i];
            lua_pushinteger(L, (lua_Integer)(x + 0.5f));
            lua_setfield(L, -2, names[i]);
        }
    } else {
        push_floats(L, f, n, names);
    }
    return 1;
}

static int l_vec2(lua_State *L)  { return make_value(L, 2, value_names, 0); }
static int l_vec3(lua_State *L)  { return make_value(L, 3, value_names, 0); }
static int l_vec4(lua_State *L)  { return make_value(L, 4, value_names, 0); }
static int l_quat(lua_State *L)  { return make_value(L, 4, value_names, 1); }
static int l_color(lua_State *L) { return make_value(L, 4, color_names, 255); }

// ---------- Opening ----------

void Script_OpenWorld(lua_State *L) {
    static const luaL_Reg view_meta[] = {
        { "__index", view_index }, { "__newindex", view_newindex }, { "__len", view_len },
        { "__eq", view_eq }, { "__tostring", view_tostring }, { "__pairs", view_pairs },
        { NULL, NULL }
    };
    luaL_newmetatable(L, VIEW_META);
    luaL_setfuncs(L, view_meta, 0);
    lua_pop(L, 1);

    static const luaL_Reg world_methods[] = {
        { "create", w_create }, { "spawn", w_spawn }, { "destroy", w_destroy }, { "alive", w_alive },
        { "add", w_add }, { "get", w_get }, { "has", w_has }, { "remove", w_remove },
        { "count", w_count }, { "each", w_each },
        { "name", w_name }, { "set_name", w_set_name }, { "parent", w_parent },
        { "children", w_children }, { "set_parent", w_set_parent },
        { "position", w_position }, { "set_position", w_set_position },
        { NULL, NULL }
    };
    luaL_newmetatable(L, WORLD_META);
    luaL_newlib(L, world_methods);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, w_tostring);
    lua_setfield(L, -2, "__tostring");
    lua_pushliteral(L, "world");
    lua_setfield(L, -2, "__metatable");      // getmetatable(world) cannot reach the methods
    lua_pop(L, 1);

    lua_newuserdatauv(L, 1, 0);
    luaL_setmetatable(L, WORLD_META);
    lua_pushvalue(L, -1);
    lua_setfield(L, LUA_REGISTRYINDEX, "eb.world_object");
    lua_setglobal(L, "world");

    static const luaL_Reg values[] = {
        { "vector2", l_vec2 }, { "vector3", l_vec3 }, { "vector4", l_vec4 }, { "quaternion", l_quat }, { "color", l_color },
        { NULL, NULL }
    };
    lua_pushglobaltable(L);
    luaL_setfuncs(L, values, 0);
    lua_pop(L, 1);
}
