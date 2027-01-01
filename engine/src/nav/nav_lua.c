// Lua: Navigation.find, Navigation.nearest, Navigation.walkable, Navigation.bake, Navigation.load, Navigation.save, Navigation.ready
#include "nav/nav_lua.h"
#include "engine/navmesh.h"
#include "engine/scene.h"
#include "engine/worldcells.h"
#include "engine/script.h"
#include "scripting/script_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static PhysicsWorld *phys;
static char root_dir[1024];

// Navigation.find(from, to [, partial]) -> array of points {x, y, z}, or nil when there is no path
static int l_find(lua_State *L) {
    Vector3 a = Script_CheckVector3(L, 1), b = Script_CheckVector3(L, 2);
    if (!Navigation_Ready()) { lua_pushnil(L); return 1; }
    int cap = 512;                                         // a path that fills the room is asked for again with twice as much
    Vector3 *pts = malloc(sizeof *pts * (size_t)cap);
    int n = 0;
    while (pts) {
        n = Navigation_FindPath(a, b, lua_toboolean(L, 3), pts, cap, NULL);
        if (n < cap || cap >= (1 << 20)) break;
        Vector3 *bigger = realloc(pts, sizeof *pts * (size_t)cap * 2);
        if (!bigger) break;
        pts = bigger; cap *= 2;
    }
    if (!pts || n < 1) { free(pts); lua_pushnil(L); return 1; }
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) { Script_PushVector3(L, pts[i]); lua_rawseti(L, -2, i + 1); }
    free(pts);
    return 1;
}

// Navigation.nearest(point [, max_distance]) -> the closest walkable point, or nil
static int l_nearest(lua_State *L) {
    Vector3 p = Script_CheckVector3(L, 1), out;
    if (!Navigation_Ready() || !Navigation_NearestPoint(p, (float)luaL_optnumber(L, 2, 0), &out)) { lua_pushnil(L); return 1; }
    Script_PushVector3(L, out);
    return 1;
}

// Navigation.walkable(a, b) -> true if the straight line between two points can be walked
static int l_walkable(lua_State *L) {
    Vector3 a = Script_CheckVector3(L, 1), b = Script_CheckVector3(L, 2);
    lua_pushboolean(L, Navigation_WalkableLine(a, b));
    return 1;
}

// Navigation.blocked(point) -> true if an obstacle (a NavObstacle) blocks the mesh there
static int l_blocked(lua_State *L) {
    lua_pushboolean(L, Navigation_BlockedAt(Script_CheckVector3(L, 1)));
    return 1;
}

static int l_ready(lua_State *L) { lua_pushboolean(L, Navigation_Ready()); return 1; }

// Navigation.bake() -> true, spans. Bakes the colliders now with the NavSurface's settings (or the defaults).
static int l_bake(lua_State *L) {
    World *world = Script_ContextWorld(L);
    if (!phys || !Navigation_BakeScene(world, phys, NULL)) { lua_pushboolean(L, 0); return 1; }
    lua_pushboolean(L, 1);
    lua_pushinteger(L, NavigationMesh_SpanCount(Navigation_Active()));
    return 2;
}

// Navigation.bake_cells([overwrite]) -> how many cells were baked. Bakes the loaded world cells, one .navmesh each (worldcells.h).
static int l_bake_cells(lua_State *L) {
    int n = phys ? WorldCells_BakeNav(Script_ContextWorld(L), phys, lua_toboolean(L, 1)) : -1;
    if (n < 0) { lua_pushnil(L); return 1; }
    lua_pushinteger(L, n);
    return 1;
}

static void full_path(char *out, size_t n, const char *rel) {
    snprintf(out, n, "%s%s%s", root_dir, root_dir[0] ? "/" : "", rel);
}

// Navigation.load(file) -> true. A .navmesh file relative to the project.
static int l_load(lua_State *L) {
    char path[1500];
    full_path(path, sizeof path, luaL_checkstring(L, 1));
    NavigationMesh *navigation_mesh = NavigationMesh_Load(path);
    if (navigation_mesh) Navigation_SetActive(navigation_mesh);
    lua_pushboolean(L, navigation_mesh != NULL);
    return 1;
}

static int l_save(lua_State *L) {
    char path[1500];
    full_path(path, sizeof path, luaL_checkstring(L, 1));
    lua_pushboolean(L, Navigation_Active() && NavigationMesh_Save(Navigation_Active(), path));
    return 1;
}

void Navigation_OpenLua(struct ScriptVM *vm, PhysicsWorld *physics, const char *root) {
    phys = physics;
    snprintf(root_dir, sizeof root_dir, "%s", root ? root : "");
    static const luaL_Reg fns[] = {
        { "find", l_find }, { "nearest", l_nearest }, { "walkable", l_walkable }, { "ready", l_ready }, { "blocked", l_blocked },
        { "bake", l_bake }, { "bake_cells", l_bake_cells }, { "load", l_load }, { "save", l_save }, { NULL, NULL },
    };
    Script_OpenModule(ScriptVM_Lua(vm), "Navigation", fns);
}
