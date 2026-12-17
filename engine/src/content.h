#ifndef ENGINE_CONTENT_H
#define ENGINE_CONTENT_H
// The content registry (game_runtime.h, "Content"): definitions loaded from files, entities made from them,
// per-level state and game saves. The ContentRef component and the glue are in content.c, the rest in
// engine/lua/content.lua.
#include "engine/ecs.h"
#include "engine/game_api.h"
#include "engine/reflect.h"
#include "lua.h"

typedef struct {
    char kind[24];
    char id[48];
    bool applied;               // its definition's stats and name have been given (not saved)
} CContentRef;                  // "ContentRef"

extern EB_DATA const TypeInfo CContentRefType;

typedef struct { int32_t x, y, floor; } CGridCell;       // "GridCell": a tile's place in the Grid (engine/lua/grid.lua)
extern EB_DATA const TypeInfo CGridCellType;

void Content_Open(GameHost *h);                          // after Rng, Clock, Events, Stats, Level, Save, Prefab
void Content_ApplyPending(lua_State *L);                 // entities with a ContentRef not yet given their definition
void Content_LevelLeave(lua_State *L, const char *name, const Entity *keep, int keep_count);
void Content_LevelEnter(lua_State *L, const char *name);
#endif
