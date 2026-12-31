#ifndef ENGINE_HOOKS_H
#define ENGINE_HOOKS_H
#include <raylib.h>
#include <stdbool.h>
#include "engine/ecs.h"

// Hooks: places where a game runs its own C code, without changing the engine.
//
// SYSTEM HOOKS run between the engine's steps of a frame (game_runtime.h). DRAW HOOKS run inside the renderer
// at fixed points, with the camera the engine is drawing with, so a game can draw its own meshes with its own
// shaders (render.h) in the right place: after the terrain, after the models, before the post-processing, and
// in the shadow passes.
//
// A hook is a function with a name. Adding a hook with a name that is already used replaces it, so a game
// may add its hooks again whenever it likes. Hooks of a stage run in the order they were added, unless Hooks_Order says that
// one must run before another. Like a game's other
// function pointers they point into the game's library, so they follow the hot-reload rules (game_api.h):
// add them in start() AND in reloaded(). The host removes all hooks before it unloads the library
// (Hooks_Clear), and again when the session ends.
//
//   static void Wind(World *w, float dt, void *user) { ... }
//   Hooks_AddSystem(HOOK_AFTER_SCRIPTS, "wind", Wind, NULL);               // in start() and reloaded()
//
//   static void Rings(World *w, const DrawHookInfo *info, void *user) { Render_Draw(...); }
//   Hooks_AddDraw(DRAW_AFTER_MODELS, "rings", Rings, NULL);

#define HOOK_NAME_MAX 32
#define HOOK_MAX      32          // per kind and stage, in all

typedef enum {
    HOOK_FRAME_START,       // before anything else in the frame (the UI's input, scripts)
    HOOK_AFTER_SCRIPTS,     // scripts have run (update, timelines), before the game's update
    HOOK_BEFORE_PHYSICS,    // the world is up to date; the physics step is next
    HOOK_AFTER_PHYSICS,     // physics, navigation agents and characters have moved
    HOOK_FRAME_END,         // everything has run; what changes now is what the other players are sent
    HOOK_STAGE_COUNT
} HookStage;

typedef void (*SystemHookFn)(World *world, float dt, void *user);

// False if all HOOK_MAX places are taken, the stage is not one of the above, or fn or name is NULL / empty.
bool Hooks_AddSystem(HookStage stage, const char *name, SystemHookFn fn, void *user);
bool Hooks_RemoveSystem(const char *name);          // from whichever stage it is in; false if there is none
// "first runs before second", for system hooks (or draw hooks: Hooks_OrderDraw) of the same stage. By name, so an add-on can say it
// before the other hook is added, and it holds when either is added again after a hot reload (say it again then: it is not
// repeated twice). Hooks nobody mentions keep the order they were added in. A loop (a before b, b before a) is logged once and
// those hooks run in the order they were added. False: a name is empty or the same, or the list is full (2 * HOOK_MAX).
bool Hooks_Order(const char *first, const char *second);

typedef enum {
    DRAW_AFTER_TERRAIN,     // Terrain_Draw has drawn the ground
    DRAW_AFTER_MODELS,      // Scene_Draw has drawn the models, water, voxel worlds and sprites
    DRAW_BEFORE_POST,       // PostFx_End is called: what is drawn now goes through the post-processing
    DRAW_SHADOW_PASS,       // inside each real-time shadow map (info->shadow is set): draw casters with info->depth_shader
    DRAW_AFTER_SOLIDS,      // the solid models are drawn, water and see-through things are not: PostFx_Behind is the picture so far
    DRAW_AFTER_POST,        // the finished picture is on the target, whose depth is clear: PostFx_End, also when there is no post-processing
    DRAW_STAGE_COUNT
} DrawHookStage;

typedef struct {
    DrawHookStage stage;
    Matrix        view, projection;     // what is being drawn with: the camera's, or the light's in a shadow map
    Vector3       eye;                  // the camera (or the light's origin)
    bool          shadow;               // a shadow map is being drawn: write depth, not colour
    unsigned      depth_shader;         // shadow: the id of the shader that writes the shadow map (RenderShader.id)
} DrawHookInfo;

typedef void (*DrawHookFn)(World *world, const DrawHookInfo *info, void *user);

bool Hooks_AddDraw(DrawHookStage stage, const char *name, DrawHookFn fn, void *user);
bool Hooks_RemoveDraw(const char *name);
bool Hooks_OrderDraw(const char *first, const char *second);

// For hosts and the engine.
void Hooks_Clear(void);                                  // every hook of both kinds goes
void Hooks_SetWorld(World *world);                       // the world draw hooks are given (the runtime sets it)
void Hooks_RunSystems(HookStage stage, World *world, float dt);
void Hooks_RunDraw(DrawHookStage stage, Matrix view, Matrix projection, Vector3 eye, bool shadow, unsigned depth_shader);
void Hooks_RunDrawNow(DrawHookStage stage);              // draw hooks of a stage, with the renderer's current view and projection
int  Hooks_Count(void);                                  // all hooks in use
#endif
