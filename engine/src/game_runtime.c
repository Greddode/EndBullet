#include "engine/game_runtime.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "engine/project.h"
#include "engine/prefab.h"
#include "engine/character.h"
#include "engine/gui.h"
#include "engine/app.h"
#include "script_internal.h"
#include <raylib.h>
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

static int l_raycast(lua_State *L) {
    Vector3 o = Script_CheckVector3(L, 1), d = Script_CheckVector3(L, 2);
    float max = (float)luaL_optnumber(L, 3, 1000.0);
    PhysicsHit h;
    if (!Physics_Raycast(phys(L), o, d, max, NULL, &h)) { lua_pushnil(L); return 1; }
    lua_createtable(L, 0, 4);
    Script_PushEntity(L, h.entity); lua_setfield(L, -2, "entity");
    Script_PushVector3(L, h.point);  lua_setfield(L, -2, "point");
    Script_PushVector3(L, h.normal); lua_setfield(L, -2, "normal");
    lua_pushnumber(L, h.distance);   lua_setfield(L, -2, "distance");
    return 1;
}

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
        { "raycast", l_raycast }, { "impulse", l_impulse }, { "wake", l_wake },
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

// ---------- The host's frame ----------

static void draw_overlay(void *host) { GameRuntime_DrawUI(host); }

void GameRuntime_DrawUI(GameHost *h) {
    if (h && h->world) Gui_Draw(h->world, h->width, h->height);
}

void GameRuntime_Start(GameHost *h, const ScriptVMOptions *limits) {
    memset(&touches, 0, sizeof touches);
    next_reload = 0;
    const char *root = h->project ? h->project->root : "";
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
        Gui_OpenLua(h->scripts);
    }
    Gui_SetRoot(root);
    Gui_Focus(h->world, ENTITY_NULL);
    if (!h->in_editor) App_SetOverlay(draw_overlay, h);   // the editor draws it into its view (Play_Draw)
}

void GameRuntime_PreUpdate(GameHost *h, float dt) {
    Gui_Update(h->world, h->width, h->height, dt);         // layout, clicks, typing: this frame's events
    if (!h->scripts) return;
    if (h->in_editor && GetTime() >= next_reload) {        // hot reload of edited scripts
        next_reload = GetTime() + 0.5;
        ScriptVM_ReloadChanged(h->scripts);
    }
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
    if (steps == 0 || !h->scripts) return;
    memcpy(touches.before, touches.now, sizeof touches.now);
    touches.n_before = touches.n_now;
    int n = Physics_Touches(h->physics, touches.now, MAX_TOUCHES);
    touches.n_now = n < MAX_TOUCHES ? n : MAX_TOUCHES;
    for (int i = 0; i < touches.n_now; i++) {
        PhysicsTouch t = touches.now[i];
        if (touched_before(t)) continue;
        ScriptVM_CallMethod(h->scripts, t.a, "on_collision", t.b);
        if (t.b) ScriptVM_CallMethod(h->scripts, t.b, "on_collision", t.a);
    }
}

void GameRuntime_Stop(GameHost *h) {
    if (!h->in_editor) App_SetOverlay(NULL, NULL);
    if (h->world) Gui_Focus(h->world, ENTITY_NULL);
    ScriptVM_Destroy(h->scripts);
    Physics_Destroy(h->physics);
    ModelCache_Destroy(h->models);
    h->scripts = NULL;
    h->physics = NULL;
    h->models = NULL;
}
