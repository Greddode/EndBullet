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
// LUA gets a Physics table. A SHAPE is { type = "sphere", center, radius } or
// { type = "capsule", a, b, radius } or { type = "box", center, half [, rotation] }, in world space.
// OPTS (every query takes them last, all optional): { mask = layers, ignore = entity,
// triggers = true (also hit trigger colliders), terrain = false (leave the ground out) }.
//   Physics.raycast(origin, dir [, max_dist [, opts]])
//                              nil, or { entity, point, normal, distance, terrain } (entity nil: the terrain)
//   Physics.sweep(shape, motion [, opts])   sphere or capsule moved by motion: nil, or the first hit
//                              (as raycast, with fraction 0..1 of the motion)
//   Physics.overlap(shape [, opts])   array of the entities touching the shape; second result: touches the ground
//   Physics.inside(trigger)    array of the entities now inside a trigger collider
//   Physics.impulse(e, v)      adds v / mass to e's RigidBody velocity and wakes it
//   Physics.wake(e)            after setting a sleeping body's velocity yourself
//   Physics.gravity() / Physics.set_gravity(v)
// a Prefab table:
//   Prefab.spawn(path [, position [, parent]])   places a prefab (path or "guid:..."), returns its root
// a Level table (scenes as levels):
//   Level.load(path [, { keep = { e, ... } }])   next frame: every root entity goes, except those that are or
//                              hold a kept one (the player, a HUD), and the scene is added
//   Level.add(path)            adds a scene now; returns its new roots
//   Level.current()            the path given to the last Level.load
// a Save table (save files of Lua values: tables of numbers, strings, booleans and tables; vectors come
// back as plain tables, which vec3(t) accepts):
//   Save.write(slot, table)    true, or false and why (slot: letters, digits, _ and - up to 64; the old file
//                              is kept as .bak, a crash mid-save never loses it)
//   Save.read(slot)            the table, or nil     Save.exists(slot)   Save.delete(slot)
//   Save.list()                the slots, sorted     Save.folder()       where they live
//                              (a game: the game's data folder; Play in the editor: <project>/.saves)
// and a UI table (gui.h). A script's callbacks:
//   on_collision(self, other)          its body starts touching something (other nil: the terrain)
//   on_trigger_enter(self, other)      a Collider with is_trigger on the entity: something entered it; also called on
//   on_trigger_exit(self, other)       the other entity's script, with the trigger as 'other'. Triggers see
//                                      every non-trigger collider on a layer in their mask.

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
