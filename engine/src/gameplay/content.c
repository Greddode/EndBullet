// Content registry glue (engine/lua/content.lua does the work): the ContentRef component, reading content
// files for Lua, and running the Lua part when a game starts.
#include "gameplay/content.h"
#include "scripting/script_internal.h"
#include "scripting/script_vm.h"
#include "engine/profiler.h"
#include "engine/script.h"
#include "engine/vfs.h"
#include "engine/project.h"
#include "engine/log.h"
#include "engine/reflect.h"
#include "cJSON.h"
#include "content_lua.h"          // generated: the Lua parts' bytes (content_lua, grid_lua)
#include "grid_lua.h"
#include "engine/plugin.h"
#include "pieces_lua.h"
#include "gameplay_lua.h"
#include "widgets_lua.h"
#include "ai_lua.h"
#include "strategy_lua.h"
#include <stdlib.h>
#include <string.h>

static const FieldInfo fields[] = {
    REFLECT_FIELD(CContentRef, kind, FIELD_STRING, .tooltip = "What kind of content: item, monster ... (defined in the game's content files)"),
    REFLECT_FIELD(CContentRef, id, FIELD_STRING, .tooltip = "Which one of that kind"),
    REFLECT_FIELD(CContentRef, applied, FIELD_BOOL, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const CContentRef defaults = { 0 };

// AI._zone(true / false): ai.lua marks the time brains take, as the profiler's "AI" zone
static int l_ai_zone(lua_State *L) {
    PROFILE_ZONE(z, "AI");
    if (lua_toboolean(L, 1)) Profiler_Begin(z); else Profiler_End(z);
    return 0;
}

const TypeInfo CContentRefType = REFLECT_NAMED_TYPE(CContentRef, "ContentRef", fields, &defaults,
    .tooltip = "Makes this entity an item, monster or other piece of game content from the content files");

static const FieldInfo cell_fields[] = {
    REFLECT_FIELD(CGridCell, x, FIELD_I32, .tooltip = "Column in the grid"),
    REFLECT_FIELD(CGridCell, y, FIELD_I32, .tooltip = "Row in the grid"),
    REFLECT_FIELD(CGridCell, floor, FIELD_I32, .tooltip = "Which floor (height level) of the grid"),
};
static const CGridCell cell_defaults = { 0 };

const TypeInfo CGridCellType = REFLECT_NAMED_TYPE(CGridCell, "GridCell", cell_fields, &cell_defaults,
    .tooltip = "This entity is the tile at a cell of the game's grid (the Grid table in Lua)");

// ---------- Reading content files ----------

static const char *g_root = "";

static void push_json(lua_State *L, const cJSON *j, int depth) {
    if (depth > 64 || !lua_checkstack(L, 4)) { lua_pushnil(L); return; }
    if (cJSON_IsBool(j)) lua_pushboolean(L, cJSON_IsTrue(j));
    else if (cJSON_IsNumber(j)) {
        double d = j->valuedouble;
        if (d == (double)(long long)d && d > -9e15 && d < 9e15) lua_pushinteger(L, (lua_Integer)d); else lua_pushnumber(L, d);
    }
    else if (cJSON_IsString(j)) lua_pushstring(L, j->valuestring);
    else if (cJSON_IsArray(j)) {
        lua_newtable(L);
        int i = 1;
        for (const cJSON *c = j->child; c; c = c->next) { push_json(L, c, depth + 1); lua_rawseti(L, -2, i++); }
    } else if (cJSON_IsObject(j)) {
        lua_newtable(L);
        for (const cJSON *c = j->child; c; c = c->next) { push_json(L, c, depth + 1); lua_setfield(L, -2, c->string); }
    } else lua_pushnil(L);
}

static bool ends_with(const char *s, const char *suffix) {
    size_t a = strlen(s), b = strlen(suffix);
    if (a < b) return false;
    for (size_t i = 0; i < b; i++) {
        char x = s[a - b + i], y = suffix[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (x != y) return false;
    }
    return true;
}

// Content._file(path) -> the table a .json file holds or a .lua file returns; nil and a message on failure
static int l_file(lua_State *L) {
    const char *rel = luaL_checkstring(L, 1);
    char path[1024];
    if (g_root[0] && rel[0] != '/' && !strchr(rel, ':')) snprintf(path, sizeof path, "%s/%s", g_root, rel);
    else snprintf(path, sizeof path, "%s", rel);
    if (!VirtualFiles_Exists(path)) { lua_pushnil(L); lua_pushstring(L, "no such file"); return 2; }
    if (ends_with(rel, ".lua")) {
        char *text = VirtualFiles_ReadText(path);
        if (!text) { lua_pushnil(L); lua_pushstring(L, "could not read it"); return 2; }
        int rc = luaL_loadbuffer(L, text, strlen(text), rel);
        VirtualFiles_Free(text);
        if (rc == LUA_OK) rc = lua_pcall(L, 0, 1, 0);
        if (rc != LUA_OK) { lua_pushnil(L); lua_insert(L, -2); return 2; }
        if (!lua_istable(L, -1)) { lua_pushnil(L); lua_pushstring(L, "a content .lua file returns a table"); return 2; }
        return 1;
    }
    cJSON *j = VirtualFiles_LoadJSON(path);
    if (!j || !cJSON_IsObject(j)) { cJSON_Delete(j); lua_pushnil(L); lua_pushstring(L, "not a JSON object"); return 2; }
    push_json(L, j, 0);
    cJSON_Delete(j);
    return 1;
}

// Content._text(path) -> a project file's text, or nil
static int l_text(lua_State *L) {
    const char *rel = luaL_checkstring(L, 1);
    char path[1024];
    if (g_root[0] && rel[0] != '/' && !strchr(rel, ':')) snprintf(path, sizeof path, "%s/%s", g_root, rel);
    else snprintf(path, sizeof path, "%s", rel);
    char *text = VirtualFiles_Exists(path) ? VirtualFiles_ReadText(path) : NULL;
    if (!text) { lua_pushnil(L); return 1; }
    lua_pushstring(L, text);
    VirtualFiles_Free(text);
    return 1;
}

static int l_exists(lua_State *L) {
    const char *rel = luaL_checkstring(L, 1);
    char path[1024];
    if (g_root[0] && rel[0] != '/' && !strchr(rel, ':')) snprintf(path, sizeof path, "%s/%s", g_root, rel);
    else snprintf(path, sizeof path, "%s", rel);
    lua_pushboolean(L, VirtualFiles_Exists(path));
    return 1;
}

// Content._parked(entity) -> true if it is with a parked level: not alive now, but not gone either
static int l_parked(lua_State *L) { lua_pushboolean(L, World_IsParked(Script_ContextWorld(L), Script_CheckEntity(L, 1))); return 1; }

static char g_start_scene[512];

// While a game is saved: Content._keep_object(object) -> a number. An object of the engine that a script of another language holds is
// written with what the Lua scripts hold (script_state.c); Content._kept_object(number) is it again while the game is loaded.
static int l_keep_object(lua_State *L) {
    luaL_checkany(L, 1);
    if (lua_getfield(L, LUA_REGISTRYINDEX, SCRIPT_EXTRA_KEY) != LUA_TTABLE) return 0;
    if (lua_getfield(L, -1, "objects") != LUA_TTABLE) { lua_pop(L, 1); lua_newtable(L); lua_pushvalue(L, -1); lua_setfield(L, -3, "objects"); }
    lua_Integer n = (lua_Integer)lua_rawlen(L, -1) + 1;
    lua_pushvalue(L, 1);
    lua_rawseti(L, -2, n);
    lua_pushinteger(L, n);
    return 1;
}
static int l_kept_object(lua_State *L) {
    if (lua_getfield(L, LUA_REGISTRYINDEX, SCRIPT_EXTRA_KEY) != LUA_TTABLE || lua_getfield(L, -1, "objects") != LUA_TTABLE) return 0;
    lua_rawgeti(L, -1, luaL_checkinteger(L, 1));
    return 1;
}

// Content._start_scene() -> the project's main scene ("" if none): where a game saved before any Level.load goes back to
static int l_start_scene(lua_State *L) { lua_pushstring(L, g_start_scene); return 1; }

// ---------- Running the Lua part ----------

void Content_Open(GameHost *h) {
    lua_State *L = ScriptVM_Lua(h->scripts);
    g_root = h->project ? h->project->root : "";
    snprintf(g_start_scene, sizeof g_start_scene, "%s", h->project ? Project_GetString(h->project, "main_scene", "") : "");
    static const luaL_Reg fns[] = { { "_file", l_file }, { "_text", l_text }, { "_exists", l_exists }, { "_start_scene", l_start_scene },
                                    { "_parked", l_parked }, { "_keep_object", l_keep_object }, { "_kept_object", l_kept_object },                                    { NULL, NULL } };
    Script_OpenModule(L, "Content", fns);
    if (luaL_loadbuffer(L, (const char *)content_lua, content_lua_size, "=content.lua") != LUA_OK || lua_pcall(L, 0, 0, 0) != LUA_OK) {
        Log_Error("Content: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return;
    }
    // The libraries of the plugins this project has on (plugin.h) come after the core's own
    const bool grid_on = Plugin_Enabled(h->project, "tile-grid"), inventory_on = Plugin_Enabled(h->project, "inventory"),
               strategy_on = Plugin_Enabled(h->project, "strategy");
    if (grid_on && (luaL_loadbuffer(L, (const char *)grid_lua, grid_lua_size, "=grid.lua") != LUA_OK || lua_pcall(L, 0, 0, 0) != LUA_OK)) {
        Log_Error("Grid: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
    }
    const struct { const unsigned char *bytes; size_t size; const char *name; bool on; } more[] = {   // not static: the sizes are not constant expressions
        { pieces_lua, pieces_lua_size, "=pieces.lua", grid_on },
        { gameplay_lua, gameplay_lua_size, "=gameplay.lua", inventory_on },
        { widgets_lua, widgets_lua_size, "=widgets.lua", inventory_on },
        { ai_lua, ai_lua_size, "=ai.lua", true },
        { strategy_lua, strategy_lua_size, "=strategy.lua", strategy_on },
    };
    for (size_t i = 0; i < sizeof more / sizeof *more; i++) {
        if (!more[i].on) continue;
        if (luaL_loadbuffer(L, (const char *)more[i].bytes, more[i].size, more[i].name) != LUA_OK || lua_pcall(L, 0, 0, 0) != LUA_OK) {
            Log_Error("%s: %s", more[i].name + 1, lua_tostring(L, -1));
            lua_pop(L, 1);
        }
    }
    if (lua_getglobal(L, "AI") == LUA_TTABLE) { lua_pushcfunction(L, l_ai_zone); lua_setfield(L, -2, "_zone"); }
    lua_pop(L, 1);
    // The project's grid settings (the editor's Tile Tools write them): Grid.setup{ cell, floor_height }
    const char *cell = h->project ? Project_GetString(h->project, "grid_cell", "") : "";
    const char *fh = h->project ? Project_GetString(h->project, "grid_floor_height", "") : "";
    if (grid_on && (cell[0] || fh[0])) {
        lua_getglobal(L, "Grid");
        lua_getfield(L, -1, "setup");
        lua_newtable(L);
        if (cell[0]) { lua_pushnumber(L, atof(cell)); lua_setfield(L, -2, "cell"); }
        if (fh[0]) { lua_pushnumber(L, atof(fh)); lua_setfield(L, -2, "floor_height"); }
        if (lua_pcall(L, 1, 1, 0) != LUA_OK) Log_Error("Grid: %s", lua_tostring(L, -1));
        lua_pop(L, 2);
    }
    // The project's "content" setting: files to load at start, separated by commas
    const char *list = h->project ? Project_GetString(h->project, "content", "") : "";
    char buf[1024];
    snprintf(buf, sizeof buf, "%s", list);
    for (char *tok = strtok(buf, ","); tok; tok = strtok(NULL, ",")) {
        while (*tok == ' ') tok++;
        if (!*tok) continue;
        lua_getglobal(L, "Content");
        lua_getfield(L, -1, "load");
        lua_pushstring(L, tok);
        if (lua_pcall(L, 1, 1, 0) != LUA_OK) { Log_Error("Content: %s", lua_tostring(L, -1)); lua_pop(L, 1); }
        else lua_pop(L, 1);
        lua_pop(L, 1);
    }
    // The project's "pieces" setting: .piece files (hand-made rooms), separated by commas
    const char *pieces = h->project ? Project_GetString(h->project, "pieces", "") : "";
    snprintf(buf, sizeof buf, "%s", pieces);
    for (char *tok = strtok(buf, ","); tok; tok = strtok(NULL, ",")) {
        while (*tok == ' ') tok++;
        if (!*tok) continue;
        lua_getglobal(L, "Pieces");
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "load");
            lua_pushstring(L, tok);
            if (lua_pcall(L, 1, 1, 0) != LUA_OK) Log_Error("Pieces: %s", lua_tostring(L, -1));
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    Content_ApplyPending(L);
}

// Calls Content[fn] with the nargs values on the top of the stack; a missing function or an error is logged.
static bool call_content(lua_State *L, const char *fn, int nargs) {
    int base = lua_gettop(L) - nargs;
    lua_getglobal(L, "Content");
    if (!lua_istable(L, -1)) { lua_settop(L, base); return false; }
    lua_getfield(L, -1, fn);
    if (!lua_isfunction(L, -1)) { lua_settop(L, base); return false; }
    lua_remove(L, -2);                             // the table
    lua_insert(L, base + 1);                       // the function goes under its arguments
    bool ok = lua_pcall(L, nargs, 0, 0) == LUA_OK;
    if (!ok) Log_Error("Content.%s: %s", fn, lua_tostring(L, -1));
    lua_settop(L, base);
    return ok;
}

void Content_ApplyPending(lua_State *L) { call_content(L, "apply_pending", 0); }

void Content_LevelLeave(lua_State *L, const char *name, const Entity *keep, int keep_count) {
    lua_pushstring(L, name);
    lua_createtable(L, keep_count, 0);
    for (int i = 0; i < keep_count; i++) { Script_PushEntity(L, keep[i]); lua_rawseti(L, -2, i + 1); }
    call_content(L, "_level_leave", 2);
}

void Content_LevelResume(lua_State *L, const char *name) {
    lua_pushstring(L, name);
    call_content(L, "_level_resume", 1);
}

void Content_PushKnown(lua_State *L, const Entity *entities, int count) {
    lua_newtable(L);
    lua_createtable(L, 0, count);
    for (int i = 0; i < count; i++) { lua_pushboolean(L, 1); lua_rawseti(L, -2, (lua_Integer)entities[i]); }
    lua_pushvalue(L, -2);
    lua_insert(L, -2);
    call_content(L, "_push_known", 2);
}

void Content_TakeKnown(lua_State *L) { call_content(L, "_take_known", 1); }
void Content_GameState(lua_State *L, const char *fn) { call_content(L, fn, 1); }

// The build function (or nil) is on the stack's top; it is taken off.
void Content_LevelEnter(lua_State *L, const char *name) {
    lua_pushstring(L, name);
    lua_insert(L, -2);                             // name, build
    call_content(L, "_level_enter", 2);
}
