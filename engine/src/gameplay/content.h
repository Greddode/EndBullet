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
void Content_LevelResume(lua_State *L, const char *name);      // a parked level is back, with its entities as they were
// Saved games: PushKnown pushes a table with what Content and AI know about these entities; TakeKnown gives such a table (on the
// stack's top; popped) back. GameState calls Content[fn] with the saved game's table on the stack's top (popped).
void Content_PushKnown(lua_State *L, const Entity *entities, int count);
void Content_TakeKnown(lua_State *L);
void Content_GameState(lua_State *L, const char *fn);
void Content_LevelEnter(lua_State *L, const char *name);
#endif
