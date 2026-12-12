#ifndef ENGINE_GAME_RUNTIME_H
#define ENGINE_GAME_RUNTIME_H
#include "engine/game_api.h"
#include "engine/script.h"

// What a host (the editor's Play mode, a game's own program) runs around a game: Lua
// scripts and physics over the game's world. A frame is
//
//     GameRuntime_PreUpdate(&host, dt);      // the UI's input and events, scripts: update(self, dt)
//     api->update(state, &host, dt);         // the game
//     GameRuntime_PostUpdate(&host, dt);     // physics, then collision callbacks
// and after the game's draw(), the UI (gui.h) is drawn over it: by App's overlay in a game's
// own program (GameRuntime_Start sets it), by GameRuntime_DrawUI in the editor.
//
// PHYSICS runs at a fixed 60 steps a second (at most 4 a frame) over every Collider and
// RigidBody, with the terrain as ground and mesh colliders taking triangles from
// host->models. A body's Transform is written back after each step. Then every
// CharacterController moves and every FollowCamera follows (character.h).
//
// LUA gets a Physics table:
//   Physics.raycast(origin, dir [, max_dist])  nil, or { entity, point, normal, distance }
//                                              (entity nil: the terrain)
//   Physics.impulse(e, v)      adds v / mass to e's RigidBody velocity and wakes it
//   Physics.wake(e)            after setting a sleeping body's velocity yourself
//   Physics.gravity() / Physics.set_gravity(v)
// and a Prefab table:
//   Prefab.spawn(path [, position [, parent]])   places a prefab (path or "guid:..."), returns its root
// and a UI table (gui.h), and a script's on_collision(self, other) is called when its entity's body starts
// touching something (other nil: the terrain).

// Makes host->scripts, host->physics and host->models for host->world, host->terrain and
// host->project (which must be set). limits may be NULL. In the editor (host->in_editor)
// changed scripts reload by themselves.
void GameRuntime_Start(GameHost *host, const ScriptVMOptions *limits);
void GameRuntime_PreUpdate(GameHost *host, float dt);
void GameRuntime_PostUpdate(GameHost *host, float dt);
// Draws the world's UI (gui.h) over the frame, host->width x host->height
void GameRuntime_DrawUI(GameHost *host);
// Stops the scripts (stop(self)) and frees the services; before the world goes.
void GameRuntime_Stop(GameHost *host);

#endif
