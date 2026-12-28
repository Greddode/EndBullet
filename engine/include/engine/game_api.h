#ifndef ENGINE_GAME_API_H
#define ENGINE_GAME_API_H
#include <stdbool.h>
#include <stddef.h>
#include "engine/ecs.h"
#include "engine/project.h"
#include "engine/terrain.h"

// The contract between a game and whatever runs it.
//
// A game is a set of functions in a GameAPI table, handed out by Game_GetAPI(). Two kinds
// of host run it, and the game cannot tell them apart except by 'in_editor':
//
//   - the game's own small program (a shipped build), with the game linked straight in
//   - the editor's Play mode, with the game built as a separate library (heroes_game.so /
//     .dll) that the editor loads, and loads again whenever the code is rebuilt
//
// HOT RELOAD RULES. The host owns the game's state: a block of 'state_size' bytes, zeroed
// before start(). When the code is rebuilt mid-play, the old library is unloaded and the
// new one gets the SAME block through reloaded(). So:
//   - keep everything in the state block (no global or static variables that matter)
//   - never keep pointers into the library itself in the state: no function pointers, and
//     no string literals (copy text into arrays). They point at unloaded code afterwards.
//   - if 'state_size' changes, the host cannot keep the old state and restarts the session.
// Pointers to engine objects (the terrain, entities in the World) are fine: the engine
// is not reloaded.
//
// JOBS. The host has started the job threads (jobs.h): a game may use Jobs_Run,
// Jobs_ParallelFor and World_QueryParallel, as long as every job it starts has finished
// (Jobs_Wait) before its function returns, since a reload can follow. Lua runs on the main
// thread only: do not call scripts from a job.
// Work that takes longer than a frame belongs in a background task (tasks.h): it runs on its own threads in
// steps, and the host stops it between steps around a reload, so register its function in start() and reloaded().
//
// HOOKS. Code a game runs between the engine's steps, or inside the renderer, is registered with Hooks_AddSystem /
// Hooks_AddDraw (hooks.h). Like tasks, they point into the library: add them in start() AND in reloaded() (the host removes
// them before it unloads the old code).
//
// COMPONENT TYPES. A game lists its component types (reflected structs, see reflect.h) in
// 'types'. The host copies them into the engine (Reflect_Own) and registers them in its
// World, so the editor can show and add them, scene files keep them, and a rebuild that
// changes a struct carries existing data over field by field. In start(), find the ids
// by name: World_FindComponent(host->world, "Health"). Do not register them yourself.

#define GAME_API_VERSION 4

#if defined(_WIN32)
    #define GAME_EXPORT __declspec(dllexport)
#else
    #define GAME_EXPORT __attribute__((visibility("default")))
#endif

typedef struct GameHost {
    int       api_version;      // GAME_API_VERSION of the host
    bool      in_editor;
    Project  *project;
    Terrain  *terrain;          // the level being played (a copy, in the editor)
    World    *world;            // fresh for each session
    int       width, height;    // pixels the game draws into this frame
    void    (*quit)(void);      // leave the game: the program ends, or the editor stops Play
    // Runtime services (game_runtime.h), made by the host; each may be NULL:
    struct ScriptVM     *scripts;   // runs the world's Script components (script.h)
    struct PhysicsWorld *physics;   // simulates its Colliders and RigidBodies (physics.h)
    struct ModelCache   *models;    // models for mesh colliders; a game may draw with it too
} GameHost;

typedef struct GameAPI {
    int         api_version;    // GAME_API_VERSION the game was built with
    const char *name;
    size_t      state_size;
    void (*start)(void *state, GameHost *host);              // a new session; state is zeroed
    void (*update)(void *state, GameHost *host, float dt);
    void (*draw)(void *state, GameHost *host);               // the whole frame (target already bound)
    void (*stop)(void *state, GameHost *host);               // the session ends
    void (*reloaded)(void *state, GameHost *host);           // new code, same state (may be NULL)
    const TypeInfo *const *types;                            // the game's component types, NULL-terminated (may be NULL)
} GameAPI;

typedef const GameAPI *(*GameGetAPIFn)(void);
#define GAME_GET_API_SYMBOL "Game_GetAPI"

// Hosts: copy the game's component types into the engine (call once each time the code is
// loaded, before loading scenes that use them) and, if w is not NULL, register them in w
// and bring w's existing components up to the newest descriptions.
void Game_ApplyTypes(const GameAPI *api, World *world);

// Every game defines this once.
GAME_EXPORT const GameAPI *Game_GetAPI(void);

#endif
