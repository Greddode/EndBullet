#include "engine/plugin.h"
#include "engine/voxelworld.h"
#include "engine/worldcells.h"
#include "engine/sprite2d.h"
#include "engine/timeline.h"
#include "engine/tilemap.h"
#include "engine/physics2d.h"
#include "engine/input.h"
#include "engine/game_runtime.h"
#include "engine/hooks.h"
#include "engine/decal.h"
#include "engine/editmesh.h"
#include "engine/splinemesh.h"
#include "engine/audio.h"
#include "engine/profiler.h"
#include "engine/crash.h"
#include "engine/quality.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "engine/animgraph.h"
#include "engine/project.h"
#include "engine/prefab.h"
#include "engine/network.h"
#include "engine/character.h"
#include "engine/camera_rail.h"
#include "engine/gui.h"
#include "engine/app.h"
#include "scripting/script_internal.h"
#include "scripting/script_vm.h"
#include "scripting/save_lua.h"
#include "gameplay/game_core.h"
#include "gameplay/content.h"
#include "network/network_runtime.h"
#include "runtime/level_save.h"
#include "engine/navmesh.h"
#include "nav/nav_lua.h"
#include "scripting/mesh_lua.h"
#include "engine/vfs.h"
#include "engine/terrain.h"
#include "engine/scatter.h"
#include "engine/log.h"
#include <raylib.h>
#include "engine/strategy.h"
#include "engine/loading.h"
#include <raymath.h>
#include <stdlib.h>
#include <string.h>

#define STEP        (1.0f / 60.0f)
#define MAX_STEPS   4
#define MAX_TOUCHES 1024

// Touch pairs of the last frame, so on_collision fires when a touch starts
typedef struct { PhysicsTouch now[MAX_TOUCHES], before[MAX_TOUCHES]; int n_now, n_before; } Touches;
static Touches touches;                   // one game runs at a time
static double  next_reload;

// ---------- Lua ----------

static PhysicsWorld *phys(lua_State *L) { return lua_touserdata(L, lua_upvalueindex(1)); }

// Query options: { mask = layers, ignore = entity, triggers = bool, terrain = bool }
static PhysicsFilter read_filter(lua_State *L, int idx) {
    PhysicsFilter f = PHYS_FILTER_DEFAULT;
    if (lua_isnoneornil(L, idx)) return f;
    luaL_checktype(L, idx, LUA_TTABLE);
    if (lua_getfield(L, idx, "mask") != LUA_TNIL) f.mask = (uint32_t)luaL_checkinteger(L, -1);
    lua_pop(L, 1);
    if (lua_getfield(L, idx, "ignore") != LUA_TNIL) f.ignore = Script_CheckEntity(L, -1);
    lua_pop(L, 1);
    if (lua_getfield(L, idx, "triggers") != LUA_TNIL && lua_toboolean(L, -1)) f.flags |= PHYS_QUERY_TRIGGERS;
    lua_pop(L, 1);
    if (lua_getfield(L, idx, "terrain") != LUA_TNIL && !lua_toboolean(L, -1)) f.flags |= PHYS_QUERY_NO_TERRAIN;
    lua_pop(L, 1);
    return f;
}

static Vector3 field_vec3(lua_State *L, int idx, const char *name, Vector3 fallback) {
    Vector3 v = fallback;
    if (lua_getfield(L, idx, name) != LUA_TNIL) v = Script_CheckVector3(L, -1);
    lua_pop(L, 1);
    return v;
}

static float field_num(lua_State *L, int idx, const char *name, float fallback) {
    float v = fallback;
    if (lua_getfield(L, idx, name) != LUA_TNIL) v = (float)luaL_checknumber(L, -1);
    lua_pop(L, 1);
    return v;
}

// { type = "sphere", center, radius } | { type = "capsule", a, b, radius } | { type = "box", center, half [, rotation] }
static PhysicsShape read_shape(lua_State *L, int idx) {
    luaL_checktype(L, idx, LUA_TTABLE);
    lua_getfield(L, idx, "type");
    const char *type = luaL_optstring(L, -1, "sphere");
    PhysicsShape s;
    if (strcmp(type, "sphere") == 0) {
        s = PhysicsShape_Sphere(field_vec3(L, idx, "center", (Vector3){ 0 }), field_num(L, idx, "radius", 0.5f));
    } else if (strcmp(type, "capsule") == 0) {
        s = PhysicsShape_Capsule(field_vec3(L, idx, "a", (Vector3){ 0 }), field_vec3(L, idx, "b", (Vector3){ 0, 1, 0 }),
                                 field_num(L, idx, "radius", 0.5f));
    } else if (strcmp(type, "box") == 0) {
        Quaternion q = QuaternionIdentity();
        if (lua_getfield(L, idx, "rotation") != LUA_TNIL) q = Script_CheckQuaternion(L, -1);
        lua_pop(L, 1);
        s = PhysicsShape_Box(field_vec3(L, idx, "center", (Vector3){ 0 }), q, field_vec3(L, idx, "half", (Vector3){ 0.5f, 0.5f, 0.5f }));
    } else {
        luaL_error(L, "shape type must be \"sphere\", \"capsule\" or \"box\" (got \"%s\")", type);
        s = PhysicsShape_Sphere((Vector3){ 0 }, 0);
    }
    lua_pop(L, 1);
    return s;
}

static void push_hit(lua_State *L, const PhysicsHit *h) {
    lua_createtable(L, 0, 6);
    Script_PushEntity(L, h->entity); lua_setfield(L, -2, "entity");
    Script_PushVector3(L, h->point);  lua_setfield(L, -2, "point");
    Script_PushVector3(L, h->normal); lua_setfield(L, -2, "normal");
    lua_pushnumber(L, h->distance);   lua_setfield(L, -2, "distance");
    lua_pushnumber(L, h->fraction);   lua_setfield(L, -2, "fraction");
    lua_pushboolean(L, h->terrain);   lua_setfield(L, -2, "terrain");
}

static int l_raycast(lua_State *L) {
    Vector3 o = Script_CheckVector3(L, 1), d = Script_CheckVector3(L, 2);
    float max = (float)luaL_optnumber(L, 3, 1000.0);
    PhysicsFilter f = read_filter(L, 4);
    PhysicsHit h;
    if (!Physics_Raycast(phys(L), o, d, max, &f, &h)) { lua_pushnil(L); return 1; }
    push_hit(L, &h);
    return 1;
}

static GameHost *pick_host;                       // the running host: the game view's size and its models, for the mouse queries

// The ray through a screen point: (x, y) in game pixels given at arg, else the mouse. False: no point (mouse outside the view, no camera)
static bool screen_ray_at(lua_State *L, int arg, Vector3 *origin, Vector3 *dir) {
    Vector2 m;
    if (lua_isnumber(L, arg)) m = (Vector2){ (float)luaL_checknumber(L, arg), (float)luaL_checknumber(L, arg + 1) };
    else if (!Gui_ViewMouse(&m)) return false;
    if (!pick_host || !pick_host->world) return false;
    return Scene_ScreenRay(pick_host->world, pick_host->width, pick_host->height, m.x, m.y, origin, dir);
}

// Physics.screen_ray([x, y]) -> origin, direction: the ray through a point of the game view (the mouse when no point is given), or nil
static int l_screen_ray(lua_State *L) {
    Vector3 o, d;
    if (!screen_ray_at(L, 1, &o, &d)) { lua_pushnil(L); return 1; }
    Script_PushVector3(L, o); Script_PushVector3(L, d);
    return 2;
}

// Physics.pick([x, y,] [opts]) -> what is under the point (the mouse when none is given): as raycast, { entity, point, normal, distance,
// terrain } (entity nil: the ground), or nil. opts are raycast's, plus max_distance (default 1000) and models = true, which also lets
// models without colliders be picked (by their shape, nearest wins)
static int l_pick(lua_State *L) {
    int arg = lua_isnumber(L, 1) ? 3 : 1;
    Vector3 o, d;
    if (!screen_ray_at(L, 1, &o, &d)) { lua_pushnil(L); return 1; }
    PhysicsFilter f = read_filter(L, arg);
    float max = 1000.0f;
    bool models = false;
    if (lua_istable(L, arg)) {
        if (lua_getfield(L, arg, "max_distance") != LUA_TNIL) max = (float)luaL_checknumber(L, -1);
        lua_pop(L, 1);
        models = lua_getfield(L, arg, "models") != LUA_TNIL && lua_toboolean(L, -1);
        lua_pop(L, 1);
    }
    PhysicsHit h = { 0 };
    bool hit = Physics_Raycast(phys(L), o, d, max, &f, &h);
    if (models && pick_host && pick_host->models) {
        float t = 0;
        Entity e = Scene_PickModel(pick_host->world, pick_host->models, (Ray){ o, d }, &t);
        if (e != ENTITY_NULL && t <= max && (!hit || t < h.distance) && e != f.ignore) {
            h = (PhysicsHit){ .entity = e, .point = Vector3Add(o, Vector3Scale(d, t)), .normal = Vector3Negate(d), .distance = t, .fraction = max > 0 ? t / max : 0, .terrain = false };
            hit = true;
        }
    }
    if (!hit) { lua_pushnil(L); return 1; }
    push_hit(L, &h);
    return 1;
}

// Physics.sweep(shape, motion [, opts]) -> nil, or the first hit (fraction 0..1 of the motion)
static int l_sweep(lua_State *L) {
    PhysicsShape s = read_shape(L, 1);
    Vector3 m = Script_CheckVector3(L, 2);
    PhysicsFilter f = read_filter(L, 3);
    PhysicsHit h;
    if (!Physics_Sweep(phys(L), &s, m, &f, &h)) { lua_pushnil(L); return 1; }
    push_hit(L, &h);
    return 1;
}

// Physics.overlap(shape [, opts]) -> array of the entities the shape touches (the terrain is not listed;
// opts.terrain = true adds a second result: whether it touches the ground)
#define OVERLAP_MAX 256
static int l_overlap(lua_State *L) {
    PhysicsShape s = read_shape(L, 1);
    PhysicsFilter f = read_filter(L, 2);
    Entity out[OVERLAP_MAX];
    int n = Physics_Overlap(phys(L), &s, &f, out, OVERLAP_MAX);
    if (n > OVERLAP_MAX) n = OVERLAP_MAX;
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) { Script_PushEntity(L, out[i]); lua_rawseti(L, -2, i + 1); }
    lua_pushboolean(L, !(f.flags & PHYS_QUERY_NO_TERRAIN) && Physics_OverlapTerrain(phys(L), &s));
    return 2;
}

// Physics.entities_in(trigger) -> array of the entities currently inside a trigger collider
static int l_inside(lua_State *L);

static CRigidBody *body_of(lua_State *L, Entity entity) {
    ComponentId id = World_FindComponent(Physics_World(phys(L)), "RigidBody");
    return id == COMPONENT_NONE ? NULL : World_GetRaw(Physics_World(phys(L)), entity, id);
}

static int l_impulse(lua_State *L) {
    Entity entity = Script_CheckEntity(L, 1);
    Vector3 v = Script_CheckVector3(L, 2);
    CRigidBody *rb = body_of(L, entity);
    if (!rb) return luaL_error(L, "Physics.impulse: the entity has no RigidBody");
    if (rb->mass > 0) {
        rb->velocity.x += v.x / rb->mass; rb->velocity.y += v.y / rb->mass; rb->velocity.z += v.z / rb->mass;
        rb->sleeping = false;
        rb->sleep_time = 0;
    }
    return 0;
}

static int l_wake(lua_State *L) {
    CRigidBody *rb = body_of(L, Script_CheckEntity(L, 1));
    if (rb) { rb->sleeping = false; rb->sleep_time = 0; }
    return 0;
}

static int l_gravity(lua_State *L) { Script_PushVector3(L, Physics_Gravity(phys(L))); return 1; }
static int l_set_gravity(lua_State *L) { Physics_SetGravity(phys(L), Script_CheckVector3(L, 1)); return 0; }

static void open_physics(ScriptVM *vm, PhysicsWorld *physics) {
    static const luaL_Reg fns[] = {
        { "raycast", l_raycast }, { "screen_ray", l_screen_ray }, { "pick", l_pick }, { "sweep", l_sweep }, { "overlap", l_overlap },
        { "inside", l_inside }, { "impulse", l_impulse }, { "wake", l_wake },
        { "gravity", l_gravity }, { "set_gravity", l_set_gravity }, { NULL, NULL },
    };
    lua_State *L = ScriptVM_Lua(vm);
    lua_newtable(L);
    lua_pushlightuserdata(L, physics);
    luaL_setfuncs(L, fns, 1);
    lua_setglobal(L, "Physics");
}

// Prefab.spawn(path [, position [, parent]]) -> the new instance's root
static int l_spawn(lua_State *L) {
    World *world = lua_touserdata(L, lua_upvalueindex(1));
    const char *base = lua_tostring(L, lua_upvalueindex(2));
    const char *ref = luaL_checkstring(L, 1);
    Vector3 pos = lua_isnoneornil(L, 2) ? (Vector3){ 0 } : Script_CheckVector3(L, 2);
    Entity parent = lua_isnoneornil(L, 3) ? ENTITY_NULL : Script_CheckEntity(L, 3);
    Entity entity = Prefab_Spawn(world, base, ref, parent, pos);
    if (!entity) return luaL_error(L, "Prefab.spawn: could not place %s", ref);
    Scene_UpdateTransforms(world);
    Script_PushEntity(L, entity);
    return 1;
}

static void open_prefab(ScriptVM *vm, World *world, const char *root) {
    lua_State *L = ScriptVM_Lua(vm);
    lua_newtable(L);
    lua_pushlightuserdata(L, world);
    lua_pushstring(L, root);
    lua_pushcclosure(L, l_spawn, 2);
    lua_setfield(L, -2, "spawn");
    lua_setglobal(L, "Prefab");
}

// ---------- Triggers ----------
// A Collider with is_trigger fires on_trigger_enter(self, other) / on_trigger_exit(self, other) on its own
// script, and on the other entity's script too (the trigger is the argument there). "Other" is any
// non-trigger collider that overlaps it and is on a layer the trigger's mask lists.

#define MAX_TRIGGERS  128
#define TRIGGER_IN    32
typedef struct { Entity trigger; int n; Entity in[TRIGGER_IN]; } TriggerState;
static TriggerState trig_old[MAX_TRIGGERS], trig_new[MAX_TRIGGERS];
static int trig_old_n, trig_new_n;

static bool trigger_has(const TriggerState *t, Entity entity) {
    for (int i = 0; i < t->n; i++) if (t->in[i] == entity) return true;
    return false;
}

static void update_triggers(GameHost *h) {
    World *world = h->world;
    ComponentId cid = World_FindComponent(world, "Collider");
    trig_new_n = 0;
    if (cid != COMPONENT_NONE) {
        for (Query q = World_Query(world, &cid, 1); Query_Next(&q) && trig_new_n < MAX_TRIGGERS;) {
            const CCollider *c = q.data[0];
            if (!c->is_trigger || c->shape == PHYS_SHAPE_MESH) continue;
            TriggerState *t = &trig_new[trig_new_n++];
            t->trigger = q.entity;
            PhysicsShape s = Physics_ColliderShape(c, Scene_WorldMatrix(world, q.entity));
            PhysicsFilter f = { c->mask ? c->mask : PHYS_LAYER_ALL, q.entity, PHYS_QUERY_NO_TERRAIN };
            Entity out[TRIGGER_IN];
            int n = Physics_Overlap(h->physics, &s, &f, out, TRIGGER_IN);
            t->n = n < TRIGGER_IN ? n : TRIGGER_IN;
            memcpy(t->in, out, sizeof(Entity) * (size_t)t->n);
        }
    }
    // Compare with last frame, then keep this frame's as the new "old" before calling scripts
    // (a script may destroy things or load a level).
    static TriggerState before[MAX_TRIGGERS];
    int before_n = trig_old_n;
    memcpy(before, trig_old, sizeof(TriggerState) * (size_t)before_n);
    memcpy(trig_old, trig_new, sizeof(TriggerState) * (size_t)trig_new_n);
    trig_old_n = trig_new_n;
    if (!h->scripts) return;
    for (int i = 0; i < trig_old_n; i++) {                   // entered
        const TriggerState *now = &trig_old[i], *was = NULL;
        for (int k = 0; k < before_n; k++) if (before[k].trigger == now->trigger) { was = &before[k]; break; }
        for (int k = 0; k < now->n; k++) {
            if (was && trigger_has(was, now->in[k])) continue;
            GameCore_EmitEntities("trigger.enter", now->trigger, now->in[k]);
            ScriptVM_CallMethod(h->scripts, now->trigger, "on_trigger_enter", now->in[k]);
            ScriptVM_CallMethod(h->scripts, now->in[k], "on_trigger_enter", now->trigger);
        }
    }
    for (int i = 0; i < before_n; i++) {                     // left
        const TriggerState *was = &before[i], *now = NULL;
        for (int k = 0; k < trig_old_n; k++) if (trig_old[k].trigger == was->trigger) { now = &trig_old[k]; break; }
        if (!World_IsAlive(world, was->trigger)) continue;
        for (int k = 0; k < was->n; k++) {
            if (now && trigger_has(now, was->in[k])) continue;
            if (!World_IsAlive(world, was->in[k])) continue;
            GameCore_EmitEntities("trigger.exit", was->trigger, was->in[k]);
            ScriptVM_CallMethod(h->scripts, was->trigger, "on_trigger_exit", was->in[k]);
            ScriptVM_CallMethod(h->scripts, was->in[k], "on_trigger_exit", was->trigger);
        }
    }
}

static int l_inside(lua_State *L) {
    Entity entity = Script_CheckEntity(L, 1);
    lua_newtable(L);
    for (int i = 0; i < trig_old_n; i++) {
        if (trig_old[i].trigger != entity) continue;
        for (int k = 0; k < trig_old[i].n; k++) { Script_PushEntity(L, trig_old[i].in[k]); lua_rawseti(L, -2, k + 1); }
    }
    return 1;
}

// ---------- Levels ----------
// Level.load(path [, { keep = { entity, ... } }]) swaps the scene for another at the start of the next frame:
// every root entity (and what is under it) goes, except the ones that are, or hold, a kept entity; then the
// scene file is added. Level.add(path) adds a scene on top at once and returns its roots. Level.current()
// is the path of the last Level.load ("" before any). The removed entities' scripts get stop(self) at the next ScriptVM_Update.

#define LEVEL_KEEP 64
static char   level_pending[512], level_current[512], level_pending_name[512];   // the name is the path as given to Level.load
static Entity level_keep[LEVEL_KEEP];
static int    level_keep_n;
static GameHost *level_host;

static const char *level_path(lua_State *L, int idx) {
    const char *rel = luaL_checkstring(L, idx);
    Project *pr = level_host ? level_host->project : NULL;
    if (!pr || !pr->root[0] || rel[0] == '/' || strchr(rel, ':')) return rel;
    return Project_Path(pr, rel);
}

static int level_build_ref = LUA_NOREF;     // Level.load's build function, run when the level has nothing remembered

// ---- Parked levels: Level.load(path, { park = "key" }) keeps the level being left and Level.resume("key") brings it back. Nothing
// is written out: the entities are set aside as they are (Scene_ParkTrees) and return under their own handles, and their scripts
// keep their objects in memory, so all variables of every language are there again. What the engine's parts know about the level
// (its cells, ground, navigation, squads, timers, who touches whom) is set aside with it.
#define LEVEL_PARKED 8
typedef struct { int n; TriggerState list[]; } TriggersKept;
typedef struct {
    char key[64], name[512], terrain_path[256];
    WorldPark *entities;
    CorePark *core;
    WorldCellsPark *cells;
    Terrain *terrain;
    NavigationMesh *navigation;
    NavGroups *squads;
    FogKept *fog;
    Touches *touches;                                      // of the last frame, so that what still touches does not begin to again
    TriggersKept *triggers;
    Physics2DTouches *touches_2d;
    Entity focused;
    bool old_fog;                                          // from a game saved before 0.4.3, which does not say what fog it had: what there is stays
    int saved;                                             // from a saved game: a reference to its part of it (0: none). Its scripts are made from it when it is resumed
} ParkedLevel;
static ParkedLevel parked[LEVEL_PARKED];
static char level_park_key[64], level_resume_key[64];     // asked for by Level.load / Level.resume, done at the next frame

static ParkedLevel *parked_find(const char *key) {
    for (int i = 0; i < LEVEL_PARKED; i++) if (parked[i].entities && strcmp(parked[i].key, key) == 0) return &parked[i];
    return NULL;
}
// Forgets it. Its scripts are stopped at the next ScriptVM_Update, as when their entities are destroyed.
static void parked_free(ParkedLevel *p) {
    if (p->entities && level_host && level_host->world) World_DropPark(level_host->world, p->entities);
    GameCore_DropPark(p->core);
    WorldCells_ParkedFree(p->cells);
    Navigation_FreeGroups(p->squads);
    Fog_FreeKept(p->fog);
    free(p->touches);
    free(p->triggers);
    Physics2D_FreeTouches(p->touches_2d);
    Terrain_Free(p->terrain);
    NavigationMesh_Free(p->navigation);
    if (p->saved && level_host && level_host->scripts) luaL_unref(ScriptVM_Lua(level_host->scripts), LUA_REGISTRYINDEX, p->saved);
    memset(p, 0, sizeof *p);
}
static void parked_free_all(void) { for (int i = 0; i < LEVEL_PARKED; i++) parked_free(&parked[i]); }

// Level.load(path [, { keep = {...}, build = fn }]). With build, 'path' is only the level's name (no scene file): the level
// starts empty and fn(name) fills it the first time; later visits get what was remembered.
static bool level_saved;                                   // the pending level is loaded for a saved game, which says itself what fog there is
static int l_level_load(lua_State *L) {
    const char *given = luaL_checkstring(L, 1);
    bool has_build = lua_istable(L, 2) && lua_getfield(L, 2, "build") == LUA_TFUNCTION;
    int build_ref = LUA_NOREF;
    if (has_build) { lua_pushvalue(L, -1); build_ref = luaL_ref(L, LUA_REGISTRYINDEX); }
    if (lua_istable(L, 2)) lua_pop(L, 1);
    const char *path = has_build ? given : level_path(L, 1);
    if (strlen(path) >= sizeof level_pending || strlen(given) >= sizeof level_current) {
        luaL_unref(L, LUA_REGISTRYINDEX, build_ref);
        return luaL_error(L, "Level.load: the path is too long");
    }
    if (!has_build && !VirtualFiles_Exists(path)) return luaL_error(L, "Level.load: there is no scene at %s", path);
    luaL_unref(L, LUA_REGISTRYINDEX, level_build_ref);
    level_build_ref = build_ref;
    level_keep_n = 0;
    if (lua_istable(L, 2) && lua_getfield(L, 2, "keep") == LUA_TTABLE) {
        for (int i = 1; i <= LEVEL_KEEP; i++) {
            if (lua_rawgeti(L, -1, i) == LUA_TNIL) { lua_pop(L, 1); break; }
            level_keep[level_keep_n++] = Script_CheckEntity(L, -1);
            lua_pop(L, 1);
        }
    }
    lua_settop(L, 2);
    level_saved = lua_istable(L, 2) && lua_getfield(L, 2, "_saved") == LUA_TBOOLEAN;
    lua_settop(L, 2);
    level_park_key[0] = level_resume_key[0] = 0;
    if (lua_istable(L, 2) && lua_getfield(L, 2, "park") == LUA_TSTRING) {
        const char *key = lua_tostring(L, -1);
        if (strlen(key) >= sizeof level_park_key) return luaL_error(L, "Level.load: the park name is too long");
        if (!parked_find(key)) {
            int free_slots = 0;
            for (int i = 0; i < LEVEL_PARKED; i++) if (!parked[i].entities) free_slots++;
            if (!free_slots) return luaL_error(L, "Level.load: %d levels are parked already", LEVEL_PARKED);
        }
        snprintf(level_park_key, sizeof level_park_key, "%s", key);
    }
    lua_settop(L, 2);
    snprintf(level_pending, sizeof level_pending, "%s", path);
    snprintf(level_pending_name, sizeof level_pending_name, "%s", given);
    return 0;
}

// Level.resume(key [, { keep = {...}, park = "other" }]): the parked level comes back at the start of the next frame, as it was
// left. With park the level now running is parked first, so two levels can swap places.
static int l_level_resume(lua_State *L) {
    const char *key = luaL_checkstring(L, 1);
    if (!parked_find(key)) return luaL_error(L, "Level.resume: no level is parked as \"%s\"", key);
    luaL_unref(L, LUA_REGISTRYINDEX, level_build_ref);
    level_build_ref = LUA_NOREF;
    level_keep_n = 0;
    level_park_key[0] = 0;
    if (lua_istable(L, 2)) {
        if (lua_getfield(L, 2, "keep") == LUA_TTABLE) {
            for (int i = 1; i <= LEVEL_KEEP; i++) {
                if (lua_rawgeti(L, -1, i) == LUA_TNIL) { lua_pop(L, 1); break; }
                level_keep[level_keep_n++] = Script_CheckEntity(L, -1);
                lua_pop(L, 1);
            }
        }
        lua_settop(L, 2);
        if (lua_getfield(L, 2, "park") == LUA_TSTRING) snprintf(level_park_key, sizeof level_park_key, "%s", lua_tostring(L, -1));
        lua_settop(L, 2);
    }
    snprintf(level_resume_key, sizeof level_resume_key, "%s", key);
    snprintf(level_pending, sizeof level_pending, "%s", "<resume>");
    snprintf(level_pending_name, sizeof level_pending_name, "%s", parked_find(key)->name);
    return 0;
}

// Level.parked() -> the keys of the parked levels;  Level.discard(key) -> true: forgets one, freeing its ground and navigation
static int l_level_parked(lua_State *L) {
    lua_newtable(L);
    int n = 0;
    for (int i = 0; i < LEVEL_PARKED; i++) if (parked[i].entities) { lua_pushstring(L, parked[i].key); lua_rawseti(L, -2, ++n); }
    return 1;
}
static int l_level_discard(lua_State *L) {
    ParkedLevel *p = parked_find(luaL_checkstring(L, 1));
    if (p) parked_free(p);
    lua_pushboolean(L, p != NULL);
    return 1;
}

static int l_level_add(lua_State *L) {
    const char *path = level_path(L, 1);
    World *world = level_host->world;
    int before = 0;
    for (Entity r = Scene_FirstRoot(world); r; r = Scene_NextSibling(world, r)) before++;
    if (!Scene_Load(world, path)) return luaL_error(L, "Level.add: could not load %s", path);
    Content_ApplyPending(L);
    lua_newtable(L);
    int n = 0;
    int i = 0;
    for (Entity r = Scene_FirstRoot(world); r; r = Scene_NextSibling(world, r), i++) {     // new roots come last
        if (i < before) continue;
        Script_PushEntity(L, r);
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}

static int l_level_current(lua_State *L) { lua_pushstring(L, level_current); return 1; }

static bool level_kept(World *world, Entity root) {
    for (int i = 0; i < level_keep_n; i++)
        if (level_keep[i] == root || Scene_IsAncestor(world, root, level_keep[i])) return true;
    return false;
}

// The terrain file the host's terrain was loaded from (the scene's Terrain entity names it); a level whose scene names
// another one swaps it, so every level can have its own ground.
static char terrain_path[256];

static const char *full_path(const GameHost *h, const char *path) { return h->project ? Project_Path(h->project, path) : path; }

static void swap_terrain(GameHost *h) {
    const char *want = Scene_TerrainPath(h->world, NULL);
    if (strcmp(want, terrain_path) == 0 && (!want[0] || !(Terrain_IsDirty(h->terrain) || Terrain_TintsChanged(h->terrain)))) return;        // (one that was changed is read again: a level starts as its files are)
    Terrain *terrain = NULL;
    if (want[0]) {
        terrain = Terrain_Load(full_path(h, want));
        if (!terrain) {
            Log_Error("Level: could not load the terrain %s", want);
            return;                                        // keep the old ground rather than none
        }
    }
    Terrain *old = h->terrain;
    h->terrain = terrain;
    snprintf(terrain_path, sizeof terrain_path, "%s", want);
    if (h->physics) Physics_SetTerrain(h->physics, terrain, PHYS_LAYER_DEFAULT);
    if (h->scripts) ScriptVM_SetTerrain(h->scripts, terrain);
    Terrain_Free(old);
}

static void set_terrain(GameHost *h, Terrain *terrain, const char *path) {
    h->terrain = terrain;
    snprintf(terrain_path, sizeof terrain_path, "%s", path);
    if (h->physics) Physics_SetTerrain(h->physics, terrain, PHYS_LAYER_DEFAULT);
    if (h->scripts) ScriptVM_SetTerrain(h->scripts, terrain);
}

// Tells the scripts of the level that is about to be parked (on_parked). They can still reach everything.
static void tell_parked(GameHost *h) {
    ScriptVM *vm = h->scripts;
    for (int i = 0; vm && i < vm->run_count; i++) {
        if (vm->run[i].parked) continue;
        Entity root = vm->run[i].e;
        for (Entity p = Scene_Parent(h->world, root); p; p = Scene_Parent(h->world, p)) root = p;
        if (World_IsAlive(h->world, root) && !level_kept(h->world, root)) ScriptVM_CallInstance(vm, i, "on_parked", NULL, 0);
    }
}

// Level.load's park option: the level being left is set aside. False (reported) if it cannot be; it is left as usual then.
static bool park_current(GameHost *h) {
    World *world = h->world;
    ParkedLevel *slot = parked_find(level_park_key);
    if (slot) parked_free(slot);
    for (int i = 0; !slot && i < LEVEL_PARKED; i++) if (!parked[i].entities) slot = &parked[i];
    if (!slot) { Log_Error("Level: no room to park \"%s\"", level_park_key); return false; }
    WorldCellsPark *cells = WorldCells_LevelPark(world);
    Entity *roots = NULL;
    int n = 0, cap = 0;
    for (Entity r = Scene_FirstRoot(world); r; r = Scene_NextSibling(world, r)) {
        if (level_kept(world, r)) continue;
        if (n == cap) {
            Entity *more = realloc(roots, sizeof *more * (size_t)(cap ? cap * 2 : 256));
            if (!more) break;
            roots = more;
            cap = cap ? cap * 2 : 256;
        }
        roots[n++] = r;
    }
    Entity focused = Gui_Focused();
    WorldPark *entities = Scene_ParkTrees(world, roots, n);
    free(roots);
    if (!entities) { WorldCells_LevelReturn(cells); Log_Error("Level: could not park \"%s\"", level_park_key); return false; }
    *slot = (ParkedLevel){ .entities = entities, .cells = cells, .focused = focused };
    if (h->scripts) ScriptVM_Parked(h->scripts);
    slot->core = GameCore_Park();
    slot->squads = Navigation_TakeGroups();
    slot->fog = Fog_Take(world);
    slot->touches_2d = Physics2D_TakeTouches();
    slot->touches = malloc(sizeof *slot->touches);
    if (slot->touches) *slot->touches = touches;
    slot->triggers = malloc(sizeof *slot->triggers + sizeof(TriggerState) * (size_t)trig_old_n);
    if (slot->triggers) { slot->triggers->n = trig_old_n; memcpy(slot->triggers->list, trig_old, sizeof(TriggerState) * (size_t)trig_old_n); }
    snprintf(slot->key, sizeof slot->key, "%s", level_park_key);
    snprintf(slot->name, sizeof slot->name, "%s", level_current);
    snprintf(slot->terrain_path, sizeof slot->terrain_path, "%s", terrain_path);
    slot->terrain = h->terrain;
    slot->navigation = Navigation_TakeActive();
    set_terrain(h, NULL, "");                              // the ground goes with it, not freed
    return true;
}

// Level.resume: the parked level is the running one again
static void unpark(GameHost *h, ParkedLevel *p) {
    World *world = h->world;
    Navigation_SetActive(p->navigation);                   // frees the level just left's mesh
    Navigation_SetGroups(p->squads);
    if (!p->old_fog) Fog_Put(p->fog);
    Terrain *old = h->terrain;
    set_terrain(h, p->terrain, p->terrain_path);
    Terrain_Free(old);
    int count = 0;
    const Entity *list = World_ParkedEntities(p->entities, &count);
    Entity *back = malloc(sizeof *back * (size_t)(count ? count : 1));
    if (back) memcpy(back, list, sizeof *back * (size_t)count);
    Scene_UnparkTrees(world, p->entities);
    GameCore_Return(p->core, back, back ? count : 0);
    ComponentId network = World_FindComponent(world, "NetworkEntity");
    for (int i = 0; back && i < count && network != COMPONENT_NONE; i++) {      // shared anew with the other players, as a new level's are
        CNetworkEntity *n = World_GetRaw(world, back[i], network);
        if (n) { n->id = 0; n->owner = 0; n->remote = false; }
    }
    free(back);
    WorldCells_LevelReturn(p->cells);
    Physics2D_SetTouches(p->touches_2d);
    if (p->touches) touches = *p->touches;
    if (p->triggers) { trig_old_n = p->triggers->n; memcpy(trig_old, p->triggers->list, sizeof(TriggerState) * (size_t)trig_old_n); }
    Gui_Focus(world, World_IsAlive(world, p->focused) ? p->focused : ENTITY_NULL);
    free(p->touches);
    free(p->triggers);
    snprintf(level_current, sizeof level_current, "%s", p->name);
    snprintf(level_pending_name, sizeof level_pending_name, "%s", p->name);
    memset(p, 0, sizeof *p);
    WorldCells_LoadNow(world);                             // the cells around where the focus is now
}

// ---- Saved games that hold their levels whole (Save.game when a level is parked, or its whole option): the parked ones and
// the one running, each a table: its entities, the timers of its scripts and what those hold in their variables.

static int saved_game = LUA_NOREF;          // the game Save.load_game read, put in place at the next frame

static void set_text(lua_State *L, const char *field, const char *text) { lua_pushstring(L, text); lua_setfield(L, -2, field); }
static void get_text(lua_State *L, int idx, const char *field, char *out, size_t size) {
    lua_getfield(L, idx, field);
    snprintf(out, size, "%s", lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "");
    lua_pop(L, 1);
}
static void add_number(lua_State *L, double v) { lua_pushnumber(L, v); lua_rawseti(L, -2, (lua_Integer)lua_rawlen(L, -2) + 1); }
static double number_at(lua_State *L, int idx, int i) { lua_rawgeti(L, idx, i); double v = lua_tonumber(L, -1); lua_pop(L, 1); return v; }

// Pushes the table of a parked level, or of the running one (p = NULL)
// The ground and navigation mesh of the level, where they are not as in its files (nothing if they are)
static void push_ground(lua_State *L, GameHost *h, const ParkedLevel *p, int level) {
    size_t size = 0;
    const char *path = p ? p->terrain_path : terrain_path;
    unsigned char *bytes = path[0] ? Terrain_SaveChanges(p ? p->terrain : h->terrain, full_path(h, path), &size) : NULL;
    if (bytes) { LevelSave_PushBytes(L, (const char *)bytes, size); lua_setfield(L, level, "ground"); }
    free(bytes);
    const NavigationMesh *mesh = p ? p->navigation : Navigation_Active();
    bytes = NavigationMesh_FromLevel(mesh) ? NULL : NavigationMesh_ToBytes(mesh, &size);
    if (bytes) { LevelSave_PushBytes(L, (const char *)bytes, size); lua_setfield(L, level, "navigation"); }
    free(bytes);
}

static void push_level(lua_State *L, GameHost *h, const ParkedLevel *p) {
    if (p && p->saved) { lua_rawgeti(L, LUA_REGISTRYINDEX, p->saved); return; }        // not resumed since it was loaded: as it was
    Entity *list;
    int count;
    LevelSave_Push(L, h->world, p ? p->entities : NULL, p ? p->cells : NULL, &list, &count);
    int level = lua_gettop(L);
    if (p) set_text(L, "key", p->key);
    set_text(L, "name", p ? p->name : level_current);
    set_text(L, "terrain", p ? p->terrain_path : terrain_path);
    lua_pushinteger(L, p ? p->focused : Gui_Focused());
    lua_setfield(L, level, "focused");
    GameCore_PushSaved(p ? p->core : NULL, list, count);
    lua_setfield(L, level, "timers");
    Content_PushKnown(L, list, count);                     // Content.data and AI brains, which may share tables with the scripts
    ScriptVM_PushSaved(h->scripts, list, count, lua_gettop(L));
    lua_setfield(L, level, "scripts");
    lua_pop(L, 1);
    free(list);
    int n = p && !p->squads ? 0 : Navigation_ListGroups(p ? p->squads : NULL, NULL, 0);
    NavGroupTarget *squads = malloc(sizeof *squads * (size_t)(n + 1));
    if (!squads) n = 0;
    if (n) Navigation_ListGroups(p ? p->squads : NULL, squads, n);
    lua_newtable(L);
    for (int i = 0; i < n; i++) {
        add_number(L, squads[i].group);
        add_number(L, squads[i].target.x); add_number(L, squads[i].target.y); add_number(L, squads[i].target.z);
        add_number(L, squads[i].facing.x); add_number(L, squads[i].facing.y);
    }
    lua_setfield(L, level, "squads");
    free(squads);
    size_t fog_size = 0;
    unsigned char *fog = p && !p->fog ? NULL : Fog_ToBytes(p ? p->fog : NULL, &fog_size);
    LevelSave_PushBytes(L, (const char *)fog, fog_size);   // (none: an empty list)
    lua_setfield(L, level, "fog");
    free(fog);
    const Touches *t = p ? p->touches : &touches;
    lua_newtable(L);
    for (int i = 0; t && i < t->n_before; i++) { add_number(L, t->before[i].a); add_number(L, t->before[i].b); add_number(L, t->before[i].terrain); }
    lua_setfield(L, level, "touches");
    const Physics2DPair *pairs = NULL;
    n = p && !p->touches_2d ? 0 : Physics2D_ListTouches(p ? p->touches_2d : NULL, &pairs);
    lua_newtable(L);
    for (int i = 0; i < n; i++) { add_number(L, pairs[i].a); add_number(L, pairs[i].b); add_number(L, pairs[i].trigger); }
    lua_setfield(L, level, "touches_2d");
    const TriggerState *in = p ? (p->triggers ? p->triggers->list : NULL) : trig_old;
    n = p ? (p->triggers ? p->triggers->n : 0) : trig_old_n;
    lua_newtable(L);
    for (int i = 0; i < n; i++) {
        add_number(L, in[i].trigger);
        add_number(L, in[i].n);
        for (int k = 0; k < in[i].n; k++) add_number(L, in[i].in[k]);
    }
    lua_setfield(L, level, "triggers");
    push_ground(L, h, p, level);
}

// The tile maps that were changed since their files were read; every level may use them
static void push_tilemaps(lua_State *L) {
    lua_newtable(L);
    bool more = true;
    for (int i = 0, n = 0; more; i++) {
        const char *name = "";
        const TileData *map = TileMaps_Changed(i, &name, &more);
        TileChunk *chunks = map ? malloc(sizeof *chunks * (size_t)(map->chunk_count + 1)) : NULL;
        if (!chunks) continue;
        for (int k = 0; k < map->chunk_count; k++) chunks[k] = *map->chunks[k];
        lua_newtable(L);
        set_text(L, "map", name);
        LevelSave_PushBytes(L, (const char *)chunks, sizeof *chunks * (size_t)map->chunk_count);
        lua_setfield(L, -2, "cells");
        lua_rawseti(L, -2, ++n);
        free(chunks);
    }
}

static void take_tilemaps(lua_State *L, int idx) {
    int top = lua_gettop(L);
    TileMaps_Reload();
    for (int i = 1; lua_istable(L, idx) && lua_rawgeti(L, idx, i) == LUA_TTABLE; i++, lua_settop(L, top)) {
        char name[128];
        get_text(L, top + 1, "map", name, sizeof name);
        lua_getfield(L, top + 1, "cells");
        size_t size = 0;
        char *chunks = LevelSave_GetBytes(L, &size);
        TileMaps_Restore(name, (const TileChunk *)(const void *)chunks, (int)(size / sizeof(TileChunk)));      // (none left: an emptied map)
        free(chunks);
    }
    lua_settop(L, top);
}

// The same for the copies of Scatter components (trees that were cut down)
static void push_scatter(lua_State *L) {
    lua_newtable(L);
    bool more = true;
    for (int i = 0, n = 0; more; i++) {
        const ScatterSet *set = Scatter_PlayChanged(i, &more);
        if (!set) continue;
        lua_newtable(L);
        set_text(L, "data", ScatterSet_Path(set));
        LevelSave_PushBytes(L, (const char *)ScatterSet_Items(set), sizeof(ScatterInstance) * (size_t)ScatterSet_Count(set));
        lua_setfield(L, -2, "copies");
        lua_rawseti(L, -2, ++n);
    }
}

static void take_scatter(lua_State *L, int idx) {
    int top = lua_gettop(L);
    Scatter_UndoPlay();
    for (int i = 1; lua_istable(L, idx) && lua_rawgeti(L, idx, i) == LUA_TTABLE; i++, lua_settop(L, top)) {
        char path[192];
        get_text(L, top + 1, "data", path, sizeof path);
        lua_getfield(L, top + 1, "copies");
        size_t size = 0;
        char *copies = LevelSave_GetBytes(L, &size);
        ScatterSet_Replace(Scatter_Get(NULL, path), (const ScatterInstance *)(const void *)copies, (int)(size / sizeof(ScatterInstance)));
        free(copies);
    }
    lua_settop(L, top);
}

// Level._save(whole) -> a list with the table of every level, the running one last; nil if none is parked and whole is not true
static int l_level_save(lua_State *L) {
    int n = 0;
    for (int i = 0; i < LEVEL_PARKED; i++) if (parked[i].entities) n++;
    if (!n && !lua_toboolean(L, 1)) return 0;
    lua_newtable(L);
    int list = lua_gettop(L);
    n = 0;
    for (int i = 0; i < LEVEL_PARKED; i++) if (parked[i].entities) { push_level(L, level_host, &parked[i]); lua_rawseti(L, list, ++n); }
    push_level(L, level_host, NULL);
    lua_rawseti(L, list, ++n);
    push_tilemaps(L);
    lua_setfield(L, list, "tilemaps");
    push_scatter(L);
    lua_setfield(L, list, "scatter");
    Mesh_PushShown(L);
    lua_setfield(L, list, "meshes");
    return 1;
}

// Level._load_saved(game): put in place at the start of the next frame
static int l_level_load_saved(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    luaL_unref(L, LUA_REGISTRYINDEX, saved_game);
    saved_game = luaL_ref(L, LUA_REGISTRYINDEX);
    level_park_key[0] = level_resume_key[0] = 0;
    snprintf(level_pending, sizeof level_pending, "%s", "<saved>");
    return 0;
}

// Makes the level of the table at 'level': its entities, ground and navigation. All but its scripts, which 'p' gets the rest for
static void make_level(lua_State *L, GameHost *h, int level, ParkedLevel *p) {
    World *world = h->world;
    Entity *list;
    int count;
    LevelSave_Make(L, level, world, &list, &count);
    get_text(L, level, "key", p->key, sizeof p->key);
    get_text(L, level, "name", p->name, sizeof p->name);
    get_text(L, level, "terrain", p->terrain_path, sizeof p->terrain_path);
    lua_getfield(L, level, "focused"); p->focused = (Entity)lua_tointeger(L, -1); lua_pop(L, 1);
    int top = lua_gettop(L), at = top + 1, n = 0;
    lua_getfield(L, level, "timers");
    if (lua_istable(L, at)) { lua_getfield(L, at, "tick"); p->core = GameCore_SavedPark((int64_t)lua_tointeger(L, -1)); }
    lua_settop(L, top);
    if (lua_getfield(L, level, "squads") == LUA_TTABLE) {
        int size = (int)lua_rawlen(L, at);
        NavGroupTarget *squads = malloc(sizeof *squads * (size_t)(size / 6 + 1));
        for (int i = 1; squads && i + 5 <= size; i += 6)
            squads[n++] = (NavGroupTarget){ (int32_t)number_at(L, at, i), { (float)number_at(L, at, i + 1), (float)number_at(L, at, i + 2), (float)number_at(L, at, i + 3) },
                                            { (float)number_at(L, at, i + 4), (float)number_at(L, at, i + 5) } };
        p->squads = Navigation_MakeGroups(squads, n);
        free(squads);
    }
    lua_settop(L, top);
    p->old_fog = lua_getfield(L, level, "fog") != LUA_TTABLE;
    size_t fog_size = 0;
    char *fog = LevelSave_GetBytes(L, &fog_size);
    p->fog = Fog_FromBytes(fog, fog_size);
    free(fog);
    lua_settop(L, top);
    p->touches = calloc(1, sizeof *p->touches);
    if (lua_getfield(L, level, "touches") == LUA_TTABLE && p->touches)
        for (int i = 1; i + 2 <= (int)lua_rawlen(L, at) && p->touches->n_before < MAX_TOUCHES; i += 3)
            p->touches->before[p->touches->n_before++] = (PhysicsTouch){ (Entity)number_at(L, at, i), (Entity)number_at(L, at, i + 1), number_at(L, at, i + 2) != 0 };
    if (p->touches) { p->touches->n_now = p->touches->n_before; memcpy(p->touches->now, p->touches->before, sizeof p->touches->now); }
    lua_settop(L, top);
    if (lua_getfield(L, level, "touches_2d") == LUA_TTABLE) {
        n = (int)lua_rawlen(L, at) / 3;
        Physics2DPair *pairs = malloc(sizeof *pairs * (size_t)(n + 1));
        for (int i = 0; pairs && i < n; i++) pairs[i] = (Physics2DPair){ (Entity)number_at(L, at, i * 3 + 1), (Entity)number_at(L, at, i * 3 + 2), number_at(L, at, i * 3 + 3) != 0 };
        if (pairs) p->touches_2d = Physics2D_MakeTouches(pairs, n);
        free(pairs);
    }
    lua_settop(L, top);
    p->triggers = calloc(1, sizeof *p->triggers + sizeof(TriggerState) * MAX_TRIGGERS);
    if (lua_getfield(L, level, "triggers") == LUA_TTABLE && p->triggers)
        for (int i = 1, size = (int)lua_rawlen(L, at); i + 1 <= size && p->triggers->n < MAX_TRIGGERS;) {
            TriggerState *t = &p->triggers->list[p->triggers->n++];
            t->trigger = (Entity)number_at(L, at, i++);
            int in = (int)number_at(L, at, i++);
            for (int k = 0; k < in && i <= size; k++, i++) if (t->n < TRIGGER_IN) t->in[t->n++] = (Entity)number_at(L, at, i);
        }
    lua_settop(L, top);
    size_t size = 0;
    Navigation_SetActive(NULL);
    lua_getfield(L, level, "navigation");                  // baked or loaded while the game ran; else the level's own
    char *bytes = LevelSave_GetBytes(L, &size);
    p->navigation = bytes ? NavigationMesh_FromBytes(bytes, size, "the one in the saved game") : NULL;
    free(bytes);
    lua_settop(L, top);
    if (!p->navigation) {
        Navigation_LoadScene(world, h->project ? h->project->root : "");
        p->navigation = Navigation_TakeActive();
    }
    if (p->terrain_path[0]) {
        p->terrain = Terrain_Load(full_path(h, p->terrain_path));
        if (!p->terrain) Log_Error("Level: could not load the terrain %s", p->terrain_path);
        lua_getfield(L, level, "ground");
        bytes = LevelSave_GetBytes(L, &size);
        if (p->terrain && bytes && !Terrain_LoadChanges(p->terrain, bytes, size)) Log_Error("Level: what was changed in the terrain %s could not all be put back", p->terrain_path);
        free(bytes);
        lua_settop(L, top);
    }
    int root_count = 0;                                    // all of it is set aside, the level that will run too: it comes back like a resumed one
    for (int i = 0; i < count; i++) if (World_IsAlive(world, list[i]) && !Scene_Parent(world, list[i])) list[root_count++] = list[i];
    p->entities = Scene_ParkTrees(world, list, root_count);
    free(list);
    lua_pushvalue(L, level);
    p->saved = luaL_ref(L, LUA_REGISTRYINDEX);
}

// The scripts of a level that came from a saved game, once it is running (its table is on the stack's top; popped)
static void return_scripts(lua_State *L, GameHost *h, bool resumed) {
    int level = lua_gettop(L);
    lua_getfield(L, level, "scripts");
    ScriptVM_LoadSaved(h->scripts, level + 1);
    Content_TakeKnown(L);
    lua_getfield(L, level, "timers");
    int timers = lua_gettop(L);
    if (lua_istable(L, timers)) {
        GameCore_ReturnJobs(timers);
        lua_getfield(L, timers, "holders");
        ScriptVM_Loaded(h->scripts, timers + 1, resumed);
    } else ScriptVM_Loaded(h->scripts, 0, resumed);
    lua_settop(L, level - 1);
}

// Save.load_game with a game whose levels were saved whole: everything there is goes, and the game's levels take its place
static void apply_saved_game(GameHost *h) {
    World *world = h->world;
    lua_State *L = ScriptVM_Lua(h->scripts);
    lua_settop(L, 0);
    ScriptVM_StopAll(h->scripts);
    GameCore_ForgetScripts();
    parked_free_all();
    level_pending[0] = level_park_key[0] = level_resume_key[0] = 0;       // (what a stop asked for)
    luaL_unref(L, LUA_REGISTRYINDEX, level_build_ref);
    level_build_ref = LUA_NOREF;
    level_keep_n = 0;
    WorldCells_LevelLeave(world);
    for (uint32_t i = 0; i < World_SlotCount(world); i++) {               // every one, so that the saved ones can have their handles
        Entity e = World_EntityInSlot(world, i);
        if (e) World_DestroyEntity(world, e);
    }
    VoxelWorlds_FreeAll();
    Network_LevelGone();
    Navigation_SetGroups(NULL);
    Physics2D_Reset();
    Terrain *ground = h->terrain;
    set_terrain(h, NULL, "");
    Terrain_Free(ground);
    lua_rawgeti(L, LUA_REGISTRYINDEX, saved_game);
    luaL_unref(L, LUA_REGISTRYINDEX, saved_game);
    saved_game = LUA_NOREF;
    lua_getfield(L, 1, "whole");
    ParkedLevel running = { 0 };
    int n = lua_istable(L, 2) ? (int)lua_rawlen(L, 2) : 0;
    if (n) {
        lua_getfield(L, 2, "tilemaps");
        take_tilemaps(L, 3);
        lua_getfield(L, 2, "meshes");
        Mesh_TakeShown(L, 4);
        lua_getfield(L, 2, "scatter");
        take_scatter(L, 5);
        lua_settop(L, 2);
    }
    for (int i = 1, slot = 0; i <= n; i++) {
        lua_rawgeti(L, 2, i);
        if (lua_istable(L, 3) && (i == n || slot < LEVEL_PARKED)) make_level(L, h, 3, i == n ? &running : &parked[slot++]);
        lua_settop(L, 2);
    }
    lua_pushvalue(L, 1);
    Content_GameState(L, "_game_state");                   // the clock, Random, what changed in cells, the registered sections
    if (!running.entities) return;
    lua_rawgeti(L, LUA_REGISTRYINDEX, running.saved);
    luaL_unref(L, LUA_REGISTRYINDEX, running.saved);
    unpark(h, &running);
    Network_LevelHere(level_current);
    return_scripts(L, h, false);
    lua_settop(L, 1);
    Content_GameState(L, "_game_loaded");                  // "game.loaded"
}

#define LEVEL_SLICED_BYTES (256 * 1024)        // a scene file this big loads in slices behind a loading screen
static SceneLoad *level_scene;                 // a level being read (its file is in level_scene_path)
static char level_scene_path[512];
static void level_finish(GameHost *h, bool resuming, bool built, bool loaded, int saved, const char *path);

// One slice of a level being read. True while it goes on.
static ModelWarm *level_warm;                  // then the level's models are loaded, a few a frame
static bool level_scene_ok, level_warming;

static bool level_step(GameHost *h) {
    if (!level_scene) return false;
    if (!level_warming) {
        bool done = Scene_LoadStep(level_scene, 30.0);
        Loading_Update(0.7f * Scene_LoadProgress(level_scene), Scene_LoadDetail(level_scene));
        if (!done) return true;
        level_scene_ok = Scene_LoadEnd(level_scene, NULL);
        level_warm = level_scene_ok ? ModelWarm_Begin(h->world, h->models) : NULL;
        level_warming = true;
        return true;
    }
    if (level_warm && !ModelWarm_Step(level_warm, 30.0)) {
        Loading_Update(0.7f + 0.3f * ModelWarm_Progress(level_warm), "Loading models and textures");
        return true;
    }
    ModelWarm_End(level_warm);
    level_warm = NULL;
    level_warming = false;
    level_scene = NULL;
    level_finish(h, false, false, level_scene_ok, 0, level_scene_path);
    Loading_End();
    return false;
}

static void apply_level(GameHost *h) {
    if (saved_game != LUA_NOREF && h->scripts) { apply_saved_game(h); return; }
    World *world = h->world;
    bool resuming = level_resume_key[0] != 0, was_parked = false;
    if (resuming && !parked_find(level_resume_key)) {
        Log_Error("Level.resume: \"%s\" is not parked any more", level_resume_key);
        level_pending[0] = level_park_key[0] = level_resume_key[0] = 0;
        return;
    }
    if (level_park_key[0]) tell_parked(h);
    if (h->scripts) Content_LevelLeave(ScriptVM_Lua(h->scripts), level_current, level_keep, level_keep_n);      // (a parked level too: a game saved meanwhile has it)
    if (level_park_key[0]) was_parked = park_current(h);
    if (!was_parked) WorldCells_LevelLeave(world);         // what changed in the loaded cells is kept
    PROFILE_ZONE(z_unload, "Scene unload");
    Profiler_Begin(z_unload);
    for (Entity r = Scene_FirstRoot(world), next; r; r = next) {
        next = Scene_NextSibling(world, r);
        if (!level_kept(world, r)) Scene_DestroyTree(world, r);
    }
    Profiler_End(z_unload);
    if (!was_parked && (resuming || !level_saved)) { Fog_Clear(world); Fog_ClearGround(h->terrain); }        // the level's own, like its squads
    level_saved = false;
    Network_LevelGone();
    memset(&touches, 0, sizeof touches);
    trig_old_n = 0;                                        // new level: everything entering counts as new
    Gui_Focus(world, ENTITY_NULL);
    char path[512], key[64];
    snprintf(path, sizeof path, "%s", level_pending);
    snprintf(key, sizeof key, "%s", level_resume_key);
    level_pending[0] = level_park_key[0] = level_resume_key[0] = 0;
    bool built = !resuming && level_build_ref != LUA_NOREF;
    bool loaded;
    int saved = 0;                                         // of a level that came from a saved game
    if (resuming) {
        ParkedLevel *p = parked_find(key);                 // (it may be the one parked just now)
        loaded = p != NULL;
        if (p) saved = p->saved;
        if (p) unpark(h, p);
    } else if (!built && VirtualFiles_FileSize(path) >= LEVEL_SLICED_BYTES) {
        // A big scene is read in slices over the next frames, with a loading screen (loading.h); level_step finishes it
        level_scene = Scene_LoadBegin(world, path);
        if (level_scene) {
            snprintf(level_scene_path, sizeof level_scene_path, "%s", path);
            const char *slash = strrchr(path, '/'), *back = strrchr(path, '\\');
            if (back > slash) slash = back;
            char name[512];
            snprintf(name, sizeof name, "%s", slash ? slash + 1 : path);
            char *dot = strrchr(name, '.');
            if (dot) *dot = 0;
            for (char *c = name; *c; c++) if (*c == '_') *c = ' ';
            Loading_Begin(name);
            Loading_Update(0.0f, "Reading the scene file");
            return;
        }
        loaded = false;
    } else {
        loaded = built || Scene_Load(world, path);
    }
    level_finish(h, resuming, built, loaded, saved, path);
}

// The end of a level change: what follows the scene being in the world
static void level_finish(GameHost *h, bool resuming, bool built, bool loaded, int saved, const char *path) {
    World *world = h->world;
    if (!resuming) {
        if (loaded) snprintf(level_current, sizeof level_current, "%s", level_pending_name);
        else Log_Error("Level.load: could not load %s", path);
        if (loaded) {                                      // each level has its own navigation mesh and squads
            Navigation_SetActive(NULL);
            Navigation_SetGroups(NULL);
            Navigation_LoadScene(world, h->project ? h->project->root : "");
        }
        if (loaded) swap_terrain(h);                     // a level made by code starts with no ground, like an empty scene
        WorldCells_LoadNow(world);                       // this level's cells, before its scripts start
    }
    Network_LevelHere(level_current);                    // before scripts add to it: what they place is sent as new
    if (!h->scripts) return;
    lua_State *L = ScriptVM_Lua(h->scripts);
    if (resuming) {
        if (!loaded) return;
        Content_LevelResume(L, level_current);
        if (saved) {
            lua_rawgeti(L, LUA_REGISTRYINDEX, saved);
            luaL_unref(L, LUA_REGISTRYINDEX, saved);
            return_scripts(L, h, true);
        }
        ScriptVM_Resumed(h->scripts);                    // its scripts go on where they were: on_resumed, not start
        GameCore_EmitString("level.resumed", level_current);
        return;
    }
    if (built) lua_rawgeti(L, LUA_REGISTRYINDEX, level_build_ref); else lua_pushnil(L);
    Content_LevelEnter(L, level_pending_name);           // remembered state, or the build function (pops it)
    luaL_unref(L, LUA_REGISTRYINDEX, level_build_ref);
    level_build_ref = LUA_NOREF;
    if (loaded) GameCore_EmitString("level.loaded", level_pending_name);
}

// A multiplayer host is on another level: go there as Level.load would ("" is the project's main scene)
static bool follow_host(const char *name, void *user) {
    (void)user;
    Project *pr = level_host ? level_host->project : NULL;
    if (!pr) return false;
    const char *path = Project_Path(pr, name[0] ? name : Project_GetString(pr, "main_scene", "scenes/main.scene"));
    if (!IsFileExtension(path, ".scene") || !VirtualFiles_Exists(path) || strlen(path) >= sizeof level_pending) return false;
    if (level_host->scripts) luaL_unref(ScriptVM_Lua(level_host->scripts), LUA_REGISTRYINDEX, level_build_ref);
    level_build_ref = LUA_NOREF;
    level_keep_n = 0;
    snprintf(level_pending, sizeof level_pending, "%s", path);
    snprintf(level_pending_name, sizeof level_pending_name, "%s", name);
    return true;
}

// Loading.style{ title, tip, image, font, background, accent, text, hide }
static void style_text(lua_State *L, const char *key, char *out, size_t size) {
    if (lua_getfield(L, 1, key) == LUA_TSTRING) snprintf(out, size, "%s", lua_tostring(L, -1));
    lua_pop(L, 1);
}
static void style_color(lua_State *L, const char *key, Color *out) {     // "#rrggbb" or { r, g, b [, a] } (0 to 255)
    int type = lua_getfield(L, 1, key);
    if (type == LUA_TSTRING) {
        const char *t = lua_tostring(L, -1);
        if (t[0] == '#') {
            unsigned v = (unsigned)strtoul(t + 1, NULL, 16);
            if (strlen(t) == 7) *out = (Color){ (unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v, 255 };
        }
    } else if (type == LUA_TTABLE) {
        lua_rawgeti(L, -1, 1); lua_rawgeti(L, -2, 2); lua_rawgeti(L, -3, 3); lua_rawgeti(L, -4, 4);
        out->r = (unsigned char)lua_tointeger(L, -4); out->g = (unsigned char)lua_tointeger(L, -3); out->b = (unsigned char)lua_tointeger(L, -2);
        out->a = lua_isnil(L, -1) ? 255 : (unsigned char)lua_tointeger(L, -1);
        lua_pop(L, 4);
    }
    lua_pop(L, 1);
}
static int l_loading_style(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    LoadingStyle *st = Loading_Style();
    style_text(L, "title", st->title, sizeof st->title);
    style_text(L, "tip", st->tip, sizeof st->tip);
    style_text(L, "image", st->image, sizeof st->image);
    style_text(L, "font", st->font, sizeof st->font);
    style_color(L, "background", &st->background);
    style_color(L, "accent", &st->accent);
    style_color(L, "text", &st->text);
    if (lua_getfield(L, 1, "hide") == LUA_TBOOLEAN) st->hide = lua_toboolean(L, -1);
    lua_pop(L, 1);
    return 0;
}

static void open_level(ScriptVM *vm) {
    static const luaL_Reg loading_fns[] = {
        { "style", l_loading_style }, { NULL, NULL },
    };
    Script_OpenModule(ScriptVM_Lua(vm), "Loading", loading_fns);
    static const luaL_Reg fns[] = {
        { "load", l_level_load }, { "add", l_level_add }, { "current", l_level_current }, { "resume", l_level_resume },
        { "parked", l_level_parked }, { "discard", l_level_discard }, { "_save", l_level_save }, { "_load_saved", l_level_load_saved }, { NULL, NULL },
    };
    Script_OpenModule(ScriptVM_Lua(vm), "Level", fns);
}

// ---------- The host's frame ----------

static void draw_overlay(void *host) { GameRuntime_DrawUI(host); }

void GameRuntime_DrawUI(GameHost *h) {
    PROFILE_ZONE(z, "Game UI draw");
    Profiler_Begin(z);
    if (h && h->world) Gui_Draw(h->world, h->width, h->height);
    Loading_Draw(h ? h->width : 0, h ? h->height : 0, GetFrameTime());     // over everything, while a level is being read
    Profiler_End(z);
}

// The game is being made: played in the editor, or by it
static bool in_project(const GameHost *h) { return h->in_editor || Project_PlayedByEditor(); }

void GameRuntime_Start(GameHost *h, const ScriptVMOptions *limits) {
    Hooks_SetWorld(h->world);
    pick_host = h;
    memset(&touches, 0, sizeof touches);
    trig_old_n = trig_new_n = 0;
    level_current[0] = 0;
    next_reload = 0;
    snprintf(terrain_path, sizeof terrain_path, "%s", Scene_TerrainPath(h->world, NULL));
    const char *root = h->project ? h->project->root : "";
    Audio_SetRoot(root);
    Loading_ResetStyle();                                  // the loading screen's look: project.json's "loading_*" settings
    if (h->project) {
        LoadingStyle *ls = Loading_Style();
        snprintf(ls->title, sizeof ls->title, "%s", Project_GetString(h->project, "loading_title", ""));
        snprintf(ls->tip, sizeof ls->tip, "%s", Project_GetString(h->project, "loading_tip", ""));
        snprintf(ls->image, sizeof ls->image, "%s", Project_GetString(h->project, "loading_image", ""));
        const char *hex[3] = { Project_GetString(h->project, "loading_background", ""), Project_GetString(h->project, "loading_accent", ""), Project_GetString(h->project, "loading_text", "") };
        Color *slots[3] = { &ls->background, &ls->accent, &ls->text };
        for (int i = 0; i < 3; i++) {
            unsigned v = (unsigned)strtoul(hex[i][0] == '#' ? hex[i] + 1 : hex[i], NULL, 16);
            if (strlen(hex[i]) == 7 && hex[i][0] == '#') *slots[i] = (Color){ (unsigned char)(v >> 16), (unsigned char)(v >> 8), (unsigned char)v, 255 };
        }
    }
    {   // the player's volumes are kept where the saves are: the project's .saves folder in the editor, else the game's data folder
        const char *base = in_project(h) ? root : Crash_Folder();
        char file[640];
        snprintf(file, sizeof file, "%s%s", base && base[0] ? base : ".", in_project(h) ? "/.saves/audio.cfg" : "/audio.cfg");
        Audio_SetSettingsFile(file);
        snprintf(file, sizeof file, "%s%s", base && base[0] ? base : ".", in_project(h) ? "/.saves/controls.cfg" : "/controls.cfg");
        Input_SetSettingsFile(file);
        char levels[640];
        snprintf(levels, sizeof levels, "%.600s%s" QUALITY_FILE, root, root[0] ? "/" : "");
        snprintf(file, sizeof file, "%s%s", base && base[0] ? base : ".", in_project(h) ? "/.saves/graphics.cfg" : "/graphics.cfg");
        Quality_Start(levels, file);
    }
    h->models = ModelCache_Create(root, true);
    Scene_SetDrawDistance(h->project ? (float)atof(Project_GetString(h->project, "draw_distance", "0")) : 0);
    h->physics = Physics_Create(h->world);
    if (h->physics) {
        Physics_SetTerrain(h->physics, h->terrain, PHYS_LAYER_DEFAULT);
        VoxelWorlds_SetPhysics(h->physics);
        if (h->models) Physics_SetMeshSource(h->physics, ModelCache_PhysicsMesh, h->models);
    }
    h->scripts = ScriptVM_Create(h->world, limits);
    if (h->scripts) {
        ScriptVM_SetBaseDir(h->scripts, root);
        ScriptVM_SetTerrain(h->scripts, h->terrain);
        VoxelWorlds_SetScripts(h->scripts);
        if (h->physics) open_physics(h->scripts, h->physics);
        open_prefab(h->scripts, h->world, root);
        Navigation_OpenLua(h->scripts, h->physics, root);
        Mesh_OpenLua(h->scripts, h->models, root);
        Navigation_LoadScene(h->world, root);
        level_pending[0] = 0;
        level_keep_n = 0;
        level_build_ref = saved_game = LUA_NOREF;          // references of the last session's Lua state, now gone
        open_level(h->scripts);
        Save_OpenLua(h->scripts, in_project(h) ? root : NULL);
        GameCore_Open(h);
        Content_Open(h);
        Gui_OpenLua(h->scripts);
    }
    level_host = h;
    Network_Open(h, follow_host);
    Gui_SetRoot(root);
    TileMaps_Clear();                                       // maps as their files have them
    TileMaps_SetRoot(root);
    Scatter_SetRoot(root);                                  // so that scripts change the copies that are drawn
    Scatter_SetPlaying(true);
    Physics2D_Reset();
    Physics2D_SetGravity((Vector2){ 0, -20 });
    Gui_Focus(h->world, ENTITY_NULL);
    WorldCells_Reset();
    WorldCells_SetRoot(root);
    WorldCells_LoadNow(h->world);                          // the cells around the start are there before scripts run
    if (!h->in_editor) App_SetOverlay(draw_overlay, h);   // the editor draws it into its view (Play_Draw)
}

// A sprite animation's event or end, told to the entity's script
static void sprite_event(Entity e, const char *name, bool end, void *user) {
    GameHost *h = user;
    int running = ScriptVM_FindRunning(h->scripts, e);
    ScriptValue v = { .kind = SCRIPT_STRING, .as.string = name, .length = strlen(name) };
    if (running >= 0) ScriptVM_CallInstance(h->scripts, running, end ? "on_animation_end" : "on_animation_event", &v, 1);
}

// A timeline's event or end, told to the entity's script; its sounds play on their bus
static void timeline_event(Entity e, const char *name, bool end, void *user) {
    GameHost *h = user;
    int running = h->scripts ? ScriptVM_FindRunning(h->scripts, e) : -1;
    ScriptValue v = { .kind = SCRIPT_STRING, .as.string = name, .length = strlen(name) };
    if (running < 0) return;
    if (end) ScriptVM_CallInstance(h->scripts, running, "on_timeline_end", NULL, 0);
    else ScriptVM_CallInstance(h->scripts, running, "on_timeline_event", &v, 1);
}
static void timeline_audio(const char *sound, const char *bus, float volume, void *user) { (void)user; Audio_Play(sound, bus, volume); }

// The overhead camera and the fog of war, in real time (a paused game can be looked around in): after the scripts
static void strategy_frame(GameHost *h, float real_dt) {
    if (!Plugin_Enabled(h->project, "strategy")) return;
    PROFILE_ZONE(z, "Camera and fog");
    Profiler_Begin(z);
    OverheadCamera_Update(h->world, h->terrain, real_dt, (float)h->width, (float)h->height);
    Fog_Step(h->world, h->terrain, real_dt);
    Profiler_End(z);
}

void GameRuntime_PreUpdate(GameHost *h, float dt) {
    Hooks_RunSystems(HOOK_FRAME_START, h->world, dt);
    PROFILE_ZONE(z_net, "Network");
    Profiler_Begin(z_net);
    Network_BeginFrame();                                  // messages, and where the others' entities are now
    Profiler_End(z_net);
    if (level_scene) { if (level_step(h)) return; }        // a big level is still being read: only the loading screen runs
    else if (level_pending[0]) { apply_level(h); if (level_scene) return; }    // Level.load from last frame
    PROFILE_ZONE(z_gui, "Game UI update");
    PROFILE_ZONE(z_audio, "Audio");
    PROFILE_ZONE(z_script, "Scripts");
    Profiler_Begin(z_gui);
    Gui_Update(h->world, h->width, h->height, dt);         // layout, clicks, typing: this frame's events
    Input_Update(dt);                                      // rebinding, toggles (after the UI took its keys)
    Profiler_End(z_gui);
    Profiler_Begin(z_audio);
    Audio_Update(h->world, dt);                            // sounds follow their entities; the listener follows the camera
    Profiler_End(z_audio);
    float real_dt = dt;
    dt = GameSpeed_Begin(real_dt);                         // from here on the game's time: slowed, sped up or paused (strategy.h)
    AnimationGraph_Update(h->world, h->project ? h->project->root : "", dt);   // animation graphs pick the clips Scene_Animate plays
    EditMesh_Sync(h->world, h->models);                    // editable meshes' models and colliders (editmesh.h)
    SplineMeshes_Update(h->world, h->models, h->terrain);  // meshes built along splines (splinemesh.h)
    TimelineHooks timeline_hooks = { timeline_event, timeline_audio, h };
    if (!h->scripts) {
        Timelines_Update(h->world, h->project ? h->project->root : "", dt, &timeline_hooks);
        SpriteAnimators_Update(h->world, h->project ? h->project->root : "", dt, NULL, NULL);
        Hooks_RunSystems(HOOK_AFTER_SCRIPTS, h->world, dt);
        strategy_frame(h, real_dt);
        return;
    }
    if (in_project(h) && GetTime() >= next_reload) {        // hot reload of edited scripts
        next_reload = GetTime() + 0.5;
        ScriptVM_ReloadChanged(h->scripts);
    }
    Profiler_Begin(z_script);
    GameCore_Update(dt);                                   // posted events, then the realtime clock
    Gui_DispatchLua(h->scripts);                           // on_pressed(self) ... and UI.connect's
    ScriptVM_Update(h->scripts, dt);
    Profiler_End(z_script);
    Timelines_Update(h->world, h->project ? h->project->root : "", dt, &timeline_hooks);   // after scripts, so a cutscene has the last word
    SpriteAnimators_Update(h->world, h->project ? h->project->root : "", dt, sprite_event, h);   // after scripts chose clips
    Hooks_RunSystems(HOOK_AFTER_SCRIPTS, h->world, dt);
    strategy_frame(h, real_dt);
}

static bool touched_before(PhysicsTouch t) {
    for (int i = 0; i < touches.n_before; i++) {
        PhysicsTouch b = touches.before[i];
        if ((b.a == t.a && b.b == t.b) || (b.a == t.b && b.b == t.a)) return true;
    }
    return false;
}

// What 2D physics saw begin or end, told to the entity's script as the 3D ones are
static void event_2d(Entity self, Entity other, Physics2DEvent event, void *user) {
    GameHost *h = user;
    if (event == PHYSICS2D_COLLISION) {
        if (self < other) GameCore_EmitEntities("collision", self, other);
        ScriptVM_CallMethod(h->scripts, self, "on_collision", other);
    } else ScriptVM_CallMethod(h->scripts, self, event == PHYSICS2D_ENTER ? "on_trigger_enter" : "on_trigger_exit", other);
}

static void step_world(GameHost *h, float dt) {
    Scene_UpdateTransforms(h->world);                      // where the game and scripts put things
    WorldCells_Update(h->world, h->project ? h->project->root : "", dt);   // cells near the player come in, far ones go
    Physics2D_Step(h->world, dt, h->scripts ? event_2d : NULL, h);
    Scene_UpdateTransforms(h->world);
    Camera2D_Update(h->world, dt);                         // after what they follow has moved
    Scene_UpdateTransforms(h->world);
    CameraRail_Update(h->world, dt);                       // cameras flying along a curve
    Scene_UpdateTransforms(h->world);
    if (!h->physics) {                                     // no physics: the hooks still run, in order
        Hooks_RunSystems(HOOK_BEFORE_PHYSICS, h->world, dt);
        Hooks_RunSystems(HOOK_AFTER_PHYSICS, h->world, dt);
        return;
    }
    PROFILE_ZONE(z_phys, "Physics");
    PROFILE_ZONE(z_char, "Characters");
    PROFILE_ZONE(z_cb, "Collision callbacks");
    Scene_UpdateTransforms(h->world);                      // where the game and scripts put things
    VoxelWorlds_Carry(h->world, h->physics);               // what stands on a moving voxel world goes with it
    Scene_UpdateTransforms(h->world);
    Hooks_RunSystems(HOOK_BEFORE_PHYSICS, h->world, dt);
    Scene_UpdateTransforms(h->world);                      // (what a hook moved)
    Profiler_Begin(z_phys);
    int steps = Physics_Step(h->physics, dt, STEP, MAX_STEPS);
    Profiler_End(z_phys);
    Navigation_Update(h->world, dt, h->scripts);                  // agents choose their way; controllers then walk it
    Profiler_Begin(z_char);
    Character_Update(h->world, h->physics, dt);            // walkers, then the cameras on them
    FollowCamera_Update(h->world, h->physics, dt);
    Profiler_End(z_char);
    Scene_UpdateTransforms(h->world);
    Hooks_RunSystems(HOOK_AFTER_PHYSICS, h->world, dt);
    Profiler_Begin(z_cb);
    update_triggers(h);
    if (steps == 0 || !h->scripts) { Profiler_End(z_cb); return; }
    memcpy(touches.before, touches.now, sizeof touches.now);
    touches.n_before = touches.n_now;
    int n = Physics_Touches(h->physics, touches.now, MAX_TOUCHES);
    touches.n_now = n < MAX_TOUCHES ? n : MAX_TOUCHES;
    for (int i = 0; i < touches.n_now; i++) {
        PhysicsTouch t = touches.now[i];
        if (touched_before(t)) continue;
        GameCore_EmitEntities("collision", t.a, t.b);
        ScriptVM_CallMethod(h->scripts, t.a, "on_collision", t.b);
        if (t.b) ScriptVM_CallMethod(h->scripts, t.b, "on_collision", t.a);
    }
    Profiler_End(z_cb);
}

void GameRuntime_PostUpdate(GameHost *h, float dt) {
    if (level_scene) return;                               // a level is being read
    dt *= GameSpeed_FrameScale();                          // the game's time, as PreUpdate worked it out
    PROFILE_ZONE(z_net, "Network");
    step_world(h, dt);
    Decals_Update(h->world, dt);
    Hooks_RunSystems(HOOK_FRAME_END, h->world, dt);
    Profiler_Begin(z_net);
    Network_EndFrame();                                    // what changed, to the other players
    Profiler_End(z_net);
}

void GameRuntime_Stop(GameHost *h) {
    if (level_scene) {
        if (!level_warming) Scene_LoadCancel(level_scene);
        ModelWarm_End(level_warm);
        level_warm = NULL; level_warming = false; level_scene = NULL;
        Loading_End();
    }
    Hooks_Clear();                                         // they point into the game
    Hooks_SetWorld(NULL);
    pick_host = NULL;
    if (!h->in_editor) App_SetOverlay(NULL, NULL);
    if (h->world) Gui_Focus(h->world, ENTITY_NULL);
    Network_Close();
    WorldCells_Reset();
    GameCore_Close();
    Navigation_SetActive(NULL);
    Navigation_SetGroups(NULL);
    Fog_Clear(h->world);                                   // what a script set for this run does not reach the next one
    Fog_ClearGround(h->terrain);
    Minimap_Clear();
    GameSpeed_Reset();
    parked_free_all();
    level_park_key[0] = level_resume_key[0] = 0;
    Audio_StopAll();
    TileMaps_Clear();                                         // what scripts changed goes
    Scatter_SetPlaying(false);
    Scene_SetDrawDistance(0);                                 // the editor's own view has no default limit
    VoxelWorlds_SetScripts(NULL);
    ScriptVM_Destroy(h->scripts);
    Quality_Stop();
    Input_SetSettingsFile(NULL);                           // saves; the editor's UI preview is back to normal
    Mesh_CloseLua();
    VoxelWorlds_SetPhysics(NULL);
    Physics_Destroy(h->physics);
    ModelCache_Destroy(h->models);
    h->scripts = NULL;
    h->physics = NULL;
    h->models = NULL;
}
