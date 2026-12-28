#ifndef ENGINE_CONTENT_H
#define ENGINE_CONTENT_H
// The content registry (game_runtime.h, "Content"): definitions loaded from files, entities made from them,
// per-level state and game saves. The ContentRef component and the glue are in content.c, the rest in
// engine/lua/content.lua.
#include "engine/ecs.h"
#include "engine/game_api.h"
#include "engine/reflect.h"
#include "engine/content_types.h"
#include "lua.h"

void Content_Open(GameHost *h);                          // after Random, Clock, Events, Stats, Level, Save, Prefab
void Content_ApplyPending(lua_State *L);                 // entities with a ContentRef not yet given their definition
void Content_LevelLeave(lua_State *L, const char *name, const Entity *keep, int keep_count);
void Content_LevelResume(lua_State *L, const char *name, const Entity *keep, int keep_count);   // a parked level is back: its content entities get their records
void Content_LevelEnter(lua_State *L, const char *name);
#endif
