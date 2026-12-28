#ifndef ENGINE_GAME_CORE_H
#define ENGINE_GAME_CORE_H
// The game core's Lua tables (Random, Clock, Events, Stats; see game_runtime.h) and the hooks the runtime
// calls. One game runs at a time, so the state is static.
#include "engine/ecs.h"
#include "engine/game_api.h"

void GameCore_Open(GameHost *h);                 // registers the tables in h->scripts
void GameCore_Close(void);                       // frees handlers and jobs
void GameCore_Update(float dt);                  // posted events, then the realtime clock
// A level is parked: the timers its scripts made stop, and the time of its entities' stats stands still, until it is resumed.
// Its event handlers are quiet meanwhile by themselves. Call after its entities are parked (Scene_ParkTrees).
typedef struct CorePark CorePark;
CorePark *GameCore_Park(void);
void GameCore_Return(CorePark *park, const Entity *entities, int count);      // after they are unparked; frees it
void GameCore_DropPark(CorePark *park);
// Emits an event from C: handlers get (a, b) as entities (nil for ENTITY_NULL), or (text) for the string form.
void GameCore_EmitEntities(const char *name, Entity a, Entity b);
void GameCore_EmitString(const char *name, const char *text);
void GameCore_EmitStack(const char *name, int count);    // the top count values of the Lua stack; pops them
#endif
