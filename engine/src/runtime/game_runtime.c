#include "engine/game_runtime.h"
#include "engine/audio.h"
#include "engine/crash.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "engine/project.h"
#include "engine/prefab.h"
#include "engine/character.h"
#include "engine/gui.h"
#include "engine/app.h"
#include "scripting/script_internal.h"
#include "scripting/save_lua.h"
#include "gameplay/game_core.h"
#include "gameplay/content.h"
#include "engine/vfs.h"
#include "engine/terrain.h"
#include "engine/log.h"
#include <raylib.h>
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

static CRigidBody *body_of(lua_State *L, Entity e) {
    ComponentId id = World_FindComponent(Physics_World(phys(L)), "RigidBody");
    return id == COMPONENT_NONE ? NULL : World_GetRaw(Physics_World(phys(L)), e, id);
}

static int l_impulse(lua_State *L) {
    Entity e = Script_CheckEntity(L, 1);
    Vector3 v = Script_CheckVector3(L, 2);
    CRigidBody *rb = body_of(L, e);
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

static void open_physics(ScriptVM *vm, PhysicsWorld *p) {
    static const luaL_Reg fns[] = {
        { "raycast", l_raycast }, { "sweep", l_sweep }, { "overlap", l_overlap },
        { "inside", l_inside }, { "impulse", l_impulse }, { "wake", l_wake },
        { "gravity", l_gravity }, { "set_gravity", l_set_gravity }, { NULL, NULL },
    };
    lua_State *L = ScriptVM_Lua(vm);
    lua_newtable(L);
    lua_pushlightuserdata(L, p);
    luaL_setfuncs(L, fns, 1);
    lua_setglobal(L, "Physics");
}

// Prefab.spawn(path [, position [, parent]]) -> the new instance's root
static int l_spawn(lua_State *L) {
    World *w = lua_touserdata(L, lua_upvalueindex(1));
    const char *base = lua_tostring(L, lua_upvalueindex(2));
    const char *ref = luaL_checkstring(L, 1);
    Vector3 pos = lua_isnoneornil(L, 2) ? (Vector3){ 0 } : Script_CheckVector3(L, 2);
    Entity parent = lua_isnoneornil(L, 3) ? ENTITY_NULL : Script_CheckEntity(L, 3);
    Entity e = Prefab_Spawn(w, base, ref, parent, pos);
    if (!e) return luaL_error(L, "Prefab.spawn: could not place %s", ref);
    Scene_UpdateTransforms(w);
    Script_PushEntity(L, e);
    return 1;
}

static void open_prefab(ScriptVM *vm, World *w, const char *root) {
    lua_State *L = ScriptVM_Lua(vm);
    lua_newtable(L);
    lua_pushlightuserdata(L, w);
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

static bool trigger_has(const TriggerState *t, Entity e) {
    for (int i = 0; i < t->n; i++) if (t->in[i] == e) return true;
    return false;
}

static void update_triggers(GameHost *h) {
    World *w = h->world;
    ComponentId cid = World_FindComponent(w, "Collider");
    trig_new_n = 0;
    if (cid != COMPONENT_NONE) {
        for (Query q = World_Query(w, &cid, 1); Query_Next(&q) && trig_new_n < MAX_TRIGGERS;) {
            const CCollider *c = q.data[0];
            if (!c->is_trigger || c->shape == PHYS_SHAPE_MESH) continue;
            TriggerState *t = &trig_new[trig_new_n++];
            t->trigger = q.entity;
            PhysicsShape s = Physics_ColliderShape(c, Scene_WorldMatrix(w, q.entity));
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
        if (!World_IsAlive(w, was->trigger)) continue;
        for (int k = 0; k < was->n; k++) {
            if (now && trigger_has(now, was->in[k])) continue;
            if (!World_IsAlive(w, was->in[k])) continue;
            GameCore_EmitEntities("trigger.exit", was->trigger, was->in[k]);
            ScriptVM_CallMethod(h->scripts, was->trigger, "on_trigger_exit", was->in[k]);
            ScriptVM_CallMethod(h->scripts, was->in[k], "on_trigger_exit", was->trigger);
        }
    }
}

static int l_inside(lua_State *L) {
    Entity e = Script_CheckEntity(L, 1);
    lua_newtable(L);
    for (int i = 0; i < trig_old_n; i++) {
        if (trig_old[i].trigger != e) continue;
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

// Level.load(path [, { keep = {...}, build = fn }]). With build, 'path' is only the level's name (no scene file): the level
// starts empty and fn(name) fills it the first time; later visits get what was remembered.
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
    if (!has_build && !Vfs_Exists(path)) return luaL_error(L, "Level.load: there is no scene at %s", path);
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
    snprintf(level_pending, sizeof level_pending, "%s", path);
    snprintf(level_pending_name, sizeof level_pending_name, "%s", given);
    return 0;
}

static int l_level_add(lua_State *L) {
    const char *path = level_path(L, 1);
    World *w = level_host->world;
    int before = 0;
    for (Entity r = Scene_FirstRoot(w); r; r = Scene_NextSibling(w, r)) before++;
    if (!Scene_Load(w, path)) return luaL_error(L, "Level.add: could not load %s", path);
    Content_ApplyPending(L);
    lua_newtable(L);
    int n = 0;
    int i = 0;
    for (Entity r = Scene_FirstRoot(w); r; r = Scene_NextSibling(w, r), i++) {     // new roots come last
        if (i < before) continue;
        Script_PushEntity(L, r);
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}

static int l_level_current(lua_State *L) { lua_pushstring(L, level_current); return 1; }

static bool level_kept(World *w, Entity root) {
    for (int i = 0; i < level_keep_n; i++)
        if (level_keep[i] == root || Scene_IsAncestor(w, root, level_keep[i])) return true;
    return false;
}

// The terrain file the host's terrain was loaded from (the scene's Terrain entity names it); a level whose scene names
// another one swaps it, so every level can have its own ground.
static char terrain_path[256];

static void swap_terrain(GameHost *h) {
    const char *want = Scene_TerrainPath(h->world, NULL);
    if (strcmp(want, terrain_path) == 0) return;
    Terrain *t = NULL;
    if (want[0]) {
        t = Terrain_Load(h->project ? Project_Path(h->project, want) : want);
        if (!t) {
            Log_Error("Level: could not load the terrain %s", want);
            return;                                        // keep the old ground rather than none
        }
    }
    Terrain *old = h->terrain;
    h->terrain = t;
    snprintf(terrain_path, sizeof terrain_path, "%s", want);
    if (h->physics) Physics_SetTerrain(h->physics, t, PHYS_LAYER_DEFAULT);
    if (h->scripts) ScriptVM_SetTerrain(h->scripts, t);
    Terrain_Free(old);
}

static void apply_level(GameHost *h) {
    World *w = h->world;
    if (h->scripts) Content_LevelLeave(ScriptVM_Lua(h->scripts), level_current, level_keep, level_keep_n);
    Entity roots[4096];
    int n = 0;
    for (Entity r = Scene_FirstRoot(w); r && n < 4096; r = Scene_NextSibling(w, r)) roots[n++] = r;
    for (int i = 0; i < n; i++)
        if (!level_kept(w, roots[i])) Scene_DestroyTree(w, roots[i]);
    char path[512];
    snprintf(path, sizeof path, "%s", level_pending);
    level_pending[0] = 0;
    bool built = level_build_ref != LUA_NOREF;
    bool loaded = built || Scene_Load(w, path);
    if (loaded) snprintf(level_current, sizeof level_current, "%s", level_pending_name);
    else Log_Error("Level.load: could not load %s", path);
    if (loaded) swap_terrain(h);                         // a level made by code starts with no ground, like an empty scene
    if (h->scripts) {
        lua_State *L = ScriptVM_Lua(h->scripts);
        if (built) lua_rawgeti(L, LUA_REGISTRYINDEX, level_build_ref); else lua_pushnil(L);
        Content_LevelEnter(L, level_pending_name);       // remembered state, or the build function (pops it)
        luaL_unref(L, LUA_REGISTRYINDEX, level_build_ref);
        level_build_ref = LUA_NOREF;
        if (loaded) GameCore_EmitString("level.loaded", level_pending_name);
    }
    memset(&touches, 0, sizeof touches);
    trig_old_n = 0;                                        // new level: everything entering counts as new
    Gui_Focus(w, ENTITY_NULL);
}

static void open_level(ScriptVM *vm) {
    static const luaL_Reg fns[] = {
        { "load", l_level_load }, { "add", l_level_add }, { "current", l_level_current }, { NULL, NULL },
    };
    Script_OpenModule(ScriptVM_Lua(vm), "Level", fns);
}

// ---------- The host's frame ----------

static void draw_overlay(void *host) { GameRuntime_DrawUI(host); }

void GameRuntime_DrawUI(GameHost *h) {
    if (h && h->world) Gui_Draw(h->world, h->width, h->height);
}

void GameRuntime_Start(GameHost *h, const ScriptVMOptions *limits) {
    memset(&touches, 0, sizeof touches);
    trig_old_n = trig_new_n = 0;
    level_current[0] = 0;
    next_reload = 0;
    snprintf(terrain_path, sizeof terrain_path, "%s", Scene_TerrainPath(h->world, NULL));
    const char *root = h->project ? h->project->root : "";
    Audio_SetRoot(root);
    {   // the player's volumes are kept where the saves are: the project's .saves folder in the editor, else the game's data folder
        const char *base = h->in_editor ? root : Crash_Folder();
        char file[640];
        snprintf(file, sizeof file, "%s%s", base && base[0] ? base : ".", h->in_editor ? "/.saves/audio.cfg" : "/audio.cfg");
        Audio_SetSettingsFile(file);
    }
    h->models = ModelCache_Create(root, true);
    h->physics = Physics_Create(h->world);
    if (h->physics) {
        Physics_SetTerrain(h->physics, h->terrain, PHYS_LAYER_DEFAULT);
        if (h->models) Physics_SetMeshSource(h->physics, ModelCache_PhysicsMesh, h->models);
    }
    h->scripts = ScriptVM_Create(h->world, limits);
    if (h->scripts) {
        ScriptVM_SetBaseDir(h->scripts, root);
        ScriptVM_SetTerrain(h->scripts, h->terrain);
        if (h->physics) open_physics(h->scripts, h->physics);
        open_prefab(h->scripts, h->world, root);
        level_host = h;
        level_pending[0] = 0;
        level_keep_n = 0;
        level_build_ref = LUA_NOREF;                       // a reference of the last session's Lua state, now gone
        open_level(h->scripts);
        Save_OpenLua(h->scripts, h->in_editor ? root : NULL);
        GameCore_Open(h);
        Content_Open(h);
        Gui_OpenLua(h->scripts);
    }
    Gui_SetRoot(root);
    Gui_Focus(h->world, ENTITY_NULL);
    if (!h->in_editor) App_SetOverlay(draw_overlay, h);   // the editor draws it into its view (Play_Draw)
}

void GameRuntime_PreUpdate(GameHost *h, float dt) {
    if (level_pending[0]) apply_level(h);                  // Level.load from last frame
    Gui_Update(h->world, h->width, h->height, dt);         // layout, clicks, typing: this frame's events
    Audio_Update(h->world, dt);                            // sounds follow their entities; the listener follows the camera
    if (!h->scripts) return;
    if (h->in_editor && GetTime() >= next_reload) {        // hot reload of edited scripts
        next_reload = GetTime() + 0.5;
        ScriptVM_ReloadChanged(h->scripts);
    }
    GameCore_Update(dt);                                   // posted events, then the realtime clock
    Gui_DispatchLua(h->scripts);                           // on_pressed(self) ... and UI.connect's
    ScriptVM_Update(h->scripts, dt);
}

static bool touched_before(PhysicsTouch t) {
    for (int i = 0; i < touches.n_before; i++) {
        PhysicsTouch b = touches.before[i];
        if ((b.a == t.a && b.b == t.b) || (b.a == t.b && b.b == t.a)) return true;
    }
    return false;
}

void GameRuntime_PostUpdate(GameHost *h, float dt) {
    if (!h->physics) return;
    Scene_UpdateTransforms(h->world);                      // where the game and scripts put things
    int steps = Physics_Step(h->physics, dt, STEP, MAX_STEPS);
    Character_Update(h->world, h->physics, dt);            // walkers, then the cameras on them
    FollowCamera_Update(h->world, h->physics, dt);
    Scene_UpdateTransforms(h->world);
    update_triggers(h);
    if (steps == 0 || !h->scripts) return;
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
}

void GameRuntime_Stop(GameHost *h) {
    if (!h->in_editor) App_SetOverlay(NULL, NULL);
    if (h->world) Gui_Focus(h->world, ENTITY_NULL);
    GameCore_Close();
    Audio_StopAll();
    ScriptVM_Destroy(h->scripts);
    Physics_Destroy(h->physics);
    ModelCache_Destroy(h->models);
    h->scripts = NULL;
    h->physics = NULL;
    h->models = NULL;
}
