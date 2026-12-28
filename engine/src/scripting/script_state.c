// What Lua scripts hold, as bytes for a saved game (ScriptState_Save in script_internal.h).
//
// All instances of a level are written in one piece, so tables that several of them share are still shared afterwards, and
// a table may refer to itself. Tables, text, numbers, booleans, component views, Random streams and other instances are written.
// What has a place outside the scripts is written as that place, not copied: classes (the metatables, and any table that holds
// functions) and functions that can be found from a global or from a script's module, and the definitions of Content. Other functions
// and coroutines are left out.
#include "scripting/script_internal.h"
#include "scripting/script_vm.h"
#include "scripting/mesh_lua.h"
#include "cJSON.h"
#include "gameplay/game_core.h"
#include "engine/bytes.h"
#include "engine/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { S_NIL, S_FALSE, S_TRUE, S_INT, S_NUMBER, S_TEXT, S_TABLE, S_SAME, S_PLACE, S_INSTANCE, S_VIEW, S_WORLD, S_RANDOM, S_END, S_MESH };

#define FORMAT       1
#define MAX_DEPTH    2000            // tables inside tables
#define PLACE_DEPTH  6               // how far from a global a named thing can be
#define PLACE_MAX    200000
#define MODULES_KEY  "eb.modules"    // script_lua.c

// Stack slots of the tables both ways use
enum { SEEN = 1, PLACES, INSTANCES, SLOTS = INSTANCES };

typedef struct {
    lua_State     *L;
    uint8_t       *bytes;
    size_t         size, cap;
    bool           failed;           // out of memory
    int            depth, tables;
    const char    *script;           // whose fields these are
    bool           told;             // it has on_loaded
    char           lost[160];        // the names of its fields that were left out
    int            lost_count;
    char           field[64];
} Writer;

typedef struct {
    lua_State  *L;
    ByteReader  r;
    int         depth, tables;
    const Entity *entities;
    int         count;
} Reader;

// ---------- Places ----------
//
// "G" (the globals), "M<script>" (a script's module) or "D" (the definitions of Content), then for each step a 0 and
// ".<key>", or "^<name>" for a function's upvalue.

// Pushes what a function or table has under that name in 'kind'. False (nothing pushed) if nothing.
static bool step(lua_State *L, int from, char kind, const char *name) {
    from = lua_absindex(L, from);
    if (kind == '.' && lua_istable(L, from)) { lua_pushstring(L, name); lua_rawget(L, from); }
    else if (kind == '^' && lua_isfunction(L, from) && !lua_iscfunction(L, from)) {
        const char *up;
        int i = 1;
        while ((up = lua_getupvalue(L, from, i++)) != NULL) { if (strcmp(up, name) == 0) break; lua_pop(L, 1); }
        if (!up) return false;
    } else return false;
    if (!lua_isnil(L, -1)) return true;
    lua_pop(L, 1);
    return false;
}

static void push_definitions(lua_State *L) {
    lua_getglobal(L, "Content");
    if (lua_istable(L, -1)) { lua_getfield(L, -1, "_defs"); lua_remove(L, -2); }
}

// Pushes what is at the place, or nil
static void find_place(lua_State *L, const char *place, size_t size) {
    const char *end = place + size;
    if (place[0] == 'G') lua_pushglobaltable(L);
    else if (place[0] == 'D') push_definitions(L);
    else {
        lua_getfield(L, LUA_REGISTRYINDEX, MODULES_KEY);
        lua_getfield(L, -1, place + 1);
        lua_remove(L, -2);
    }
    for (place += strlen(place) + 1; place < end; place += strlen(place) + 1) {
        if (!step(L, -1, place[0], place + 1)) { lua_pop(L, 1); lua_pushnil(L); return; }
        lua_remove(L, -2);
    }
}

typedef struct { int count, next; } Queue;

// Names the value on the top of the stack (popped) if it can be looked into and has no name yet: the place at 'parent' and one more step
static void name_it(lua_State *L, int queue, Queue *q, const char *parent, size_t parent_size, char kind, const char *key, int depth) {
    int type = lua_type(L, -1);
    int value = lua_gettop(L);
    if ((type != LUA_TTABLE && type != LUA_TFUNCTION) || q->count >= PLACE_MAX) { lua_pop(L, 1); return; }
    lua_pushvalue(L, value);
    if (lua_rawget(L, INSTANCES) != LUA_TNIL) { lua_settop(L, value - 1); return; }        // a script's object is not a place
    lua_pushvalue(L, value);
    if (lua_rawget(L, PLACES) != LUA_TNIL) { lua_settop(L, value - 1); return; }
    lua_settop(L, value);
    luaL_Buffer b;
    luaL_buffinit(L, &b);
    luaL_addlstring(&b, parent, parent_size);
    if (key) { luaL_addchar(&b, kind); luaL_addstring(&b, key); }
    luaL_addchar(&b, 0);
    luaL_pushresult(&b);
    lua_pushvalue(L, value);
    lua_insert(L, -2);
    lua_rawset(L, PLACES);
    lua_createtable(L, 2, 0);
    lua_pushvalue(L, value); lua_rawseti(L, -2, 1);
    lua_pushinteger(L, depth); lua_rawseti(L, -2, 2);
    lua_rawseti(L, queue, ++q->count);
    lua_pop(L, 1);
}

// Everything that has a name, nearest first
static void find_places(lua_State *L) {
    Queue q = { 0, 1 };
    lua_newtable(L);
    int queue = lua_gettop(L);
    lua_pushglobaltable(L);
    name_it(L, queue, &q, "G", 1, 0, NULL, 0);
    push_definitions(L);
    name_it(L, queue, &q, "D", 1, 0, NULL, PLACE_DEPTH - 3);
    lua_getfield(L, LUA_REGISTRYINDEX, MODULES_KEY);
    int modules = lua_gettop(L);
    if (lua_istable(L, modules)) {
        lua_pushnil(L);
        while (lua_next(L, modules)) {
            char name[200];
            snprintf(name, sizeof name, "M%s", lua_tostring(L, -2));
            name_it(L, queue, &q, name, strlen(name), 0, NULL, 1);
        }
    }
    lua_settop(L, queue);
    for (; q.next <= q.count; q.next++) {
        lua_rawgeti(L, queue, q.next);
        lua_rawgeti(L, -1, 1);
        lua_rawgeti(L, -2, 2);
        int depth = (int)lua_tointeger(L, -1), value = queue + 2;
        lua_pushnil(L);
        lua_rawseti(L, queue, q.next);
        if (depth < PLACE_DEPTH) {
            size_t size;
            lua_pushvalue(L, value);
            lua_rawget(L, PLACES);
            const char *place = lua_tolstring(L, -1, &size);
            if (lua_istable(L, value)) {
                lua_pushnil(L);
                while (lua_next(L, value)) {
                    if (lua_type(L, -2) == LUA_TSTRING && lua_checkstack(L, 20)) name_it(L, queue, &q, place, size, '.', lua_tostring(L, -2), depth + 1);
                    else lua_pop(L, 1);
                }
            } else if (!lua_iscfunction(L, value)) {
                const char *up;
                for (int i = 1; (up = lua_getupvalue(L, value, i)) != NULL; i++) {
                    if (up[0] && strcmp(up, "_ENV") != 0) name_it(L, queue, &q, place, size, '^', up, depth + 1);
                    else lua_pop(L, 1);
                }
            }
        }
        lua_settop(L, queue);
    }
    lua_pop(L, 1);
}

// ---------- Writing ----------

static void put(Writer *w, const void *bytes, size_t size) {
    if (w->size + size > w->cap) {
        size_t cap = w->cap ? w->cap * 2 : 4096;
        while (cap < w->size + size) cap *= 2;
        uint8_t *more = w->failed ? NULL : realloc(w->bytes, cap);
        if (!more) { w->failed = true; return; }
        w->bytes = more;
        w->cap = cap;
    }
    if (size) memcpy(w->bytes + w->size, bytes, size);
    w->size += size;
}

static void put_byte(Writer *w, uint8_t v) { put(w, &v, 1); }
static void put_u32(Writer *w, uint32_t v) { uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) }; put(w, b, 4); }
static void put_u64(Writer *w, uint64_t v) { put_u32(w, (uint32_t)v); put_u32(w, (uint32_t)(v >> 32)); }
static void put_text(Writer *w, const char *text, size_t size) { put_u32(w, (uint32_t)size); put(w, text, size); }

static void lose(Writer *w) {
    put_byte(w, S_NIL);
    if (w->told || w->lost_count++ >= 4) return;
    size_t n = strlen(w->lost);
    snprintf(w->lost + n, sizeof w->lost - n, "%s%s", n ? ", " : "", w->field[0] ? w->field : "?");
}

static bool has_functions(lua_State *L, int table) {
    lua_pushnil(L);
    while (lua_next(L, table)) {
        bool is = lua_isfunction(L, -1) || (lua_type(L, -2) == LUA_TSTRING && strcmp(lua_tostring(L, -2), "__index") == 0);
        lua_pop(L, is ? 2 : 1);
        if (is) return true;
    }
    return false;
}

// Writes where the value at idx can be found. False if it has no place.
static bool put_place(Writer *w, int idx) {
    lua_State *L = w->L;
    lua_pushvalue(L, idx);
    if (lua_rawget(L, PLACES) != LUA_TSTRING) { lua_pop(L, 1); return false; }
    size_t size;
    const char *place = lua_tolstring(L, -1, &size);
    put_byte(w, S_PLACE);
    put_text(w, place, size);
    lua_pop(L, 1);
    return true;
}

static void put_value(Writer *w, int idx);

static void put_pairs(Writer *w, int table, bool instance) {
    lua_State *L = w->L;
    lua_pushnil(L);
    while (lua_next(L, table)) {
        int key = lua_gettop(L) - 1, type = lua_type(L, key), what = lua_type(L, key + 1);
        const char *name = type == LUA_TSTRING ? lua_tostring(L, key) : NULL;
        if (instance && name && (strcmp(name, "entity") == 0 || strcmp(name, "world") == 0)) { lua_pop(L, 1); continue; }
        if (instance) snprintf(w->field, sizeof w->field, "%.60s", name ? name : "?");
        if (type == LUA_TFUNCTION || type == LUA_TTHREAD || (type == LUA_TTABLE && what == LUA_TNIL)) { lua_pop(L, 1); continue; }
        put_value(w, key);
        put_value(w, key + 1);
        lua_pop(L, 1);
    }
    put_byte(w, S_END);
}

static void put_table(Writer *w, int idx) {
    lua_State *L = w->L;
    lua_pushvalue(L, idx);
    if (lua_rawget(L, INSTANCES) == LUA_TNUMBER) { put_byte(w, S_INSTANCE); put_u32(w, (uint32_t)lua_tointeger(L, -1)); lua_pop(L, 1); return; }
    lua_pop(L, 1);
    lua_pushvalue(L, idx);
    if (lua_rawget(L, SEEN) == LUA_TNUMBER) { put_byte(w, S_SAME); put_u32(w, (uint32_t)lua_tointeger(L, -1)); lua_pop(L, 1); return; }
    lua_pop(L, 1);
    lua_pushvalue(L, idx);
    lua_rawget(L, PLACES);
    bool definition = lua_type(L, -1) == LUA_TSTRING && lua_tostring(L, -1)[0] == 'D', placed = !lua_isnil(L, -1);
    lua_pop(L, 1);
    if (definition || (placed && has_functions(L, idx))) { put_place(w, idx); return; }
    if (w->depth >= MAX_DEPTH) { lose(w); return; }
    lua_pushvalue(L, idx);
    lua_pushinteger(L, ++w->tables);
    lua_rawset(L, SEEN);
    put_byte(w, S_TABLE);
    if (!lua_getmetatable(L, idx)) put_byte(w, S_NIL);
    else {
        if (!put_place(w, lua_gettop(L))) lose(w);
        lua_pop(L, 1);
    }
    w->depth++;
    put_pairs(w, idx, false);
    w->depth--;
}

static void put_value(Writer *w, int idx) {
    lua_State *L = w->L;
    if (!lua_checkstack(L, 20)) { lose(w); return; }
    switch (lua_type(L, idx)) {
    case LUA_TNIL:     put_byte(w, S_NIL); return;
    case LUA_TBOOLEAN: put_byte(w, lua_toboolean(L, idx) ? S_TRUE : S_FALSE); return;
    case LUA_TNUMBER:
        if (lua_isinteger(L, idx)) { put_byte(w, S_INT); put_u64(w, (uint64_t)lua_tointeger(L, idx)); }
        else { double d = lua_tonumber(L, idx); uint64_t v; memcpy(&v, &d, 8); put_byte(w, S_NUMBER); put_u64(w, v); }
        return;
    case LUA_TSTRING: {
        size_t size;
        const char *text = lua_tolstring(L, idx, &size);
        put_byte(w, S_TEXT);
        put_text(w, text, size);
        return;
    }
    case LUA_TTABLE: put_table(w, idx); return;
    case LUA_TFUNCTION: if (!put_place(w, idx)) lose(w); return;
    case LUA_TUSERDATA: {
        char path[256];
        Entity entity;
        if (Script_ViewPath(L, idx, &entity, path, sizeof path)) {
            put_byte(w, S_VIEW);
            put_u32(w, entity);
            put_text(w, path, strlen(path));
            return;
        }
        lua_getfield(L, LUA_REGISTRYINDEX, "eb.world_object");
        bool world = lua_rawequal(L, idx, -1);
        lua_pop(L, 1);
        if (world) { put_byte(w, S_WORLD); return; }
        uint64_t state[2];
        if (GameCore_RandomState(L, idx, state)) { put_byte(w, S_RANDOM); put_u64(w, state[0]); put_u64(w, state[1]); return; }
        lua_pushvalue(L, idx);
        if (lua_rawget(L, SEEN) == LUA_TNUMBER) { put_byte(w, S_SAME); put_u32(w, (uint32_t)lua_tointeger(L, -1)); lua_pop(L, 1); return; }
        lua_pop(L, 1);
        int id;
        char *text = Mesh_ToText(L, idx, &id);
        if (text) {
            put_byte(w, S_MESH);
            put_u32(w, (uint32_t)id);
            put_text(w, text, strlen(text));
            cJSON_free(text);
            lua_pushvalue(L, idx);
            lua_pushinteger(L, ++w->tables);               // counted like a table: several variables may hold it
            lua_rawset(L, SEEN);
            return;
        }
        lose(w);
        return;
    }
    default: lose(w);
    }
}

typedef struct { Writer *w; const int *instances; const Entity *entities; int count; } SaveCall;

// Runs protected: arguments are the call and the extra table
static int save_body(lua_State *L) {
    SaveCall *c = lua_touserdata(L, 1);
    Writer *w = c->w;
    lua_remove(L, 1);                                         // [extra]
    lua_newtable(L); lua_insert(L, SEEN);
    lua_newtable(L); lua_insert(L, PLACES);
    lua_newtable(L); lua_insert(L, INSTANCES);
    for (int i = 0; i < c->count; i++) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, c->instances[i]);
        lua_pushinteger(L, c->entities[i]);
        lua_rawset(L, INSTANCES);
    }
    find_places(L);
    put_byte(w, FORMAT);
    for (int i = 0; i < c->count; i++) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, c->instances[i]);
        int self = lua_gettop(L);
        w->told = lua_getfield(L, self, "on_loaded") == LUA_TFUNCTION;
        lua_pop(L, 1);
        w->lost[0] = 0;
        w->lost_count = 0;
        put_u32(w, c->entities[i]);
        put_pairs(w, self, true);
        if (w->lost_count) {
            const char *name = "a script";
            if (lua_getmetatable(L, self) && lua_getfield(L, -1, "__index") == LUA_TTABLE && lua_rawget(L, PLACES) == LUA_TSTRING) name = lua_tostring(L, -1);
            Log_Warning("Save: %s: %s%s cannot be saved (a function, a coroutine or an object of the engine). Give the script an on_loaded that sets it up again",
                        name[0] == 'M' ? name + 1 : name, w->lost, w->lost_count > 4 ? ", ..." : "");
        }
        lua_settop(L, self - 1);
    }
    put_u32(w, 0);
    w->told = true;
    put_value(w, SLOTS + 1);
    return 0;
}

static bool protected(lua_State *L, lua_CFunction body, void *arg, int extra, int results, const char *what) {
    lua_pushcfunction(L, body);
    lua_pushlightuserdata(L, arg);
    if (extra) lua_pushvalue(L, extra);
    if (lua_pcall(L, extra ? 2 : 1, results, 0) == LUA_OK) return true;
    Log_Error("Save: the scripts could not be %s: %s", what, lua_tostring(L, -1));
    lua_pop(L, 1);
    return false;
}

bool ScriptState_Save(lua_State *L, const int *instances, const Entity *entities, int count, ScriptWriteFn write, void *context) {
    Writer w = { .L = L };
    SaveCall c = { &w, instances, entities, count };
    bool ok = protected(L, save_body, &c, lua_gettop(L), 0, "saved") && !w.failed;
    if (ok) write(context, w.bytes, w.size);
    else if (w.failed) Log_Error("Save: out of memory");
    free(w.bytes);
    return ok;
}

// ---------- Reading ----------

static uint64_t get_u64(ByteReader *r) { uint64_t low = Bytes_U32(r); return low | (uint64_t)Bytes_U32(r) << 32; }

static const char *get_text(Reader *r, size_t *size) {
    *size = Bytes_U32(&r->r);
    if (!r->r.ok || *size > (size_t)(r->r.len - r->r.pos)) luaL_error(r->L, "the data is damaged");
    const char *text = (const char *)r->r.buf + r->r.pos;
    r->r.pos += (int)*size;
    return text;
}

static int view_at(lua_State *L) { Script_PushViewAt(L, (Entity)lua_tointeger(L, 1), lua_tostring(L, 2)); return 1; }

static void get_value(Reader *r, int kind);

static void get_pairs(Reader *r, int table) {
    lua_State *L = r->L;
    for (int kind; (kind = Bytes_U8(&r->r)) != S_END;) {
        if (!r->r.ok) luaL_error(L, "the data is damaged");
        get_value(r, kind);
        get_value(r, Bytes_U8(&r->r));
        bool number = lua_type(L, -2) == LUA_TNUMBER, usable = !lua_isnil(L, -2);
        if (number && lua_tonumber(L, -2) != lua_tonumber(L, -2)) usable = false;
        if (usable) lua_rawset(L, table); else lua_pop(L, 2);
    }
}

static void get_value(Reader *r, int kind) {
    lua_State *L = r->L;
    size_t size;
    if (!r->r.ok || r->depth > MAX_DEPTH + 1) luaL_error(L, "the data is damaged");
    luaL_checkstack(L, 20, "saved scripts");
    switch (kind) {
    case S_NIL:    lua_pushnil(L); return;
    case S_FALSE:  lua_pushboolean(L, 0); return;
    case S_TRUE:   lua_pushboolean(L, 1); return;
    case S_INT:    lua_pushinteger(L, (lua_Integer)get_u64(&r->r)); return;
    case S_NUMBER: { uint64_t v = get_u64(&r->r); double d; memcpy(&d, &v, 8); lua_pushnumber(L, d); return; }
    case S_TEXT:   { const char *text = get_text(r, &size); lua_pushlstring(L, text, size); return; }
    case S_SAME:   lua_rawgeti(L, SEEN, (lua_Integer)Bytes_U32(&r->r)); return;
    case S_WORLD:  lua_getfield(L, LUA_REGISTRYINDEX, "eb.world_object"); return;
    case S_INSTANCE: lua_rawgeti(L, INSTANCES, (lua_Integer)Bytes_U32(&r->r)); return;
    case S_RANDOM: { uint64_t state[2]; state[0] = get_u64(&r->r); state[1] = get_u64(&r->r); GameCore_PushRandom(L, state); return; }
    case S_MESH: {
        int id = (int)Bytes_U32(&r->r);
        const char *text = get_text(r, &size);
        lua_pushlstring(L, text, size);
        Mesh_PushText(L, lua_tostring(L, -1), id);
        lua_remove(L, -2);
        lua_pushvalue(L, -1);
        lua_rawseti(L, SEEN, ++r->tables);
        return;
    }
    case S_PLACE: {
        const char *place = get_text(r, &size);
        if (!size || place[size - 1]) luaL_error(L, "the data is damaged");
        lua_pushlstring(L, place, size);                      // (a copy: the search may collect garbage)
        find_place(L, lua_tostring(L, -1), size);
        lua_remove(L, -2);
        return;
    }
    case S_VIEW: {
        lua_pushcfunction(L, view_at);
        lua_pushinteger(L, (lua_Integer)Bytes_U32(&r->r));
        const char *path = get_text(r, &size);
        lua_pushlstring(L, path, size);
        if (lua_pcall(L, 2, 1, 0) != LUA_OK) { lua_pop(L, 1); lua_pushnil(L); }
        return;
    }
    case S_TABLE: {
        lua_newtable(L);
        int table = lua_gettop(L);
        lua_pushvalue(L, table);
        lua_rawseti(L, SEEN, ++r->tables);
        r->depth++;
        get_value(r, Bytes_U8(&r->r));                        // the metatable
        if (lua_istable(L, -1)) lua_setmetatable(L, table); else lua_pop(L, 1);
        get_pairs(r, table);
        r->depth--;
        return;
    }
    default: luaL_error(L, "the data is damaged");
    }
}

typedef struct { Reader *r; const int *instances; } LoadCall;

static int load_body(lua_State *L) {
    LoadCall *c = lua_touserdata(L, 1);
    Reader *r = c->r;
    lua_settop(L, 0);
    for (int i = 0; i < SLOTS; i++) lua_newtable(L);
    for (int i = 0; i < r->count; i++) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, c->instances[i]);
        lua_rawseti(L, INSTANCES, (lua_Integer)r->entities[i]);
    }
    if (Bytes_U8(&r->r) != FORMAT) return luaL_error(L, "made by another version of the engine");
    for (uint32_t entity; (entity = Bytes_U32(&r->r)) != 0;) {
        if (lua_rawgeti(L, INSTANCES, (lua_Integer)entity) != LUA_TTABLE) { lua_pop(L, 1); lua_newtable(L); }      // its script is gone: read past it
        else {                                                // what new_instance or a module gave it goes
            lua_pushnil(L);
            while (lua_next(L, -2)) {
                lua_pop(L, 1);
                if (lua_type(L, -1) == LUA_TSTRING && (strcmp(lua_tostring(L, -1), "entity") == 0 || strcmp(lua_tostring(L, -1), "world") == 0)) continue;
                lua_pushvalue(L, -1);
                lua_pushnil(L);
                lua_rawset(L, -4);
            }
        }
        get_pairs(r, lua_gettop(L));
        lua_pop(L, 1);
    }
    get_value(r, Bytes_U8(&r->r));
    return 1;
}

bool ScriptState_Load(lua_State *L, const int *instances, const Entity *entities, int count, const void *bytes, size_t size) {
    Reader r = { .L = L, .r = Bytes_Reader(bytes, (int)size), .entities = entities, .count = count };
    LoadCall c = { &r, instances };
    if (protected(L, load_body, &c, 0, 1, "loaded")) return true;
    lua_pushnil(L);
    return false;
}
