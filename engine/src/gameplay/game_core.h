#ifndef ENGINE_GAME_CORE_H
#define ENGINE_GAME_CORE_H
// The game core's Lua tables (Random, Clock, Events, Stats; see game_runtime.h) and the hooks the runtime
// calls. One game runs at a time, so the state is static.
#include "engine/ecs.h"
#include "engine/game_api.h"
#include <lua.h>

void GameCore_Open(GameHost *h);                 // registers the tables in h->scripts
void GameCore_Close(void);                       // frees handlers and jobs
void GameCore_Update(float dt);                  // posted events, then the realtime clock
// A level is parked: the timers its scripts made stop, and the time of its entities' stats stands still, until it is resumed.
// Its event handlers are quiet meanwhile by themselves. Call after its entities are parked (Scene_ParkTrees).
typedef struct CorePark CorePark;
CorePark *GameCore_Park(void);
void GameCore_Return(CorePark *park, const Entity *entities, int count);      // after they are unparked; frees it
void GameCore_DropPark(CorePark *park);
// Saved games. PushSaved pushes a table: the tick the level was left at (now, for the running level with park = NULL), the parked
// timers that emit an event, and which of the entities' scripts have functions in Events or the Clock, which cannot be saved.
// A level of a saved game is parked with SavedPark; ReturnJobs starts the timers of that table (at a stack index) when it is back.
void GameCore_PushSaved(const CorePark *park, const Entity *entities, int count);
CorePark *GameCore_SavedPark(int64_t tick);
void GameCore_ReturnJobs(int saved);
void GameCore_ForgetScripts(void);               // every event handler that belongs to an entity or its script: a game is being loaded
// A stream made with Random.new: its state (false if the value is none), and one with that state pushed
bool GameCore_RandomState(lua_State *L, int idx, uint64_t state[2]);
void GameCore_PushRandom(lua_State *L, const uint64_t state[2]);
// Emits an event from C: handlers get (a, b) as entities (nil for ENTITY_NULL), or (text) for the string form.
void GameCore_EmitEntities(const char *name, Entity a, Entity b);
void GameCore_EmitString(const char *name, const char *text);
void GameCore_EmitStack(const char *name, int count);    // the top count values of the Lua stack; pops them
#endif
