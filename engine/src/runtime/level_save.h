#ifndef ENGINE_LEVEL_SAVE_H
#define ENGINE_LEVEL_SAVE_H
// A level's entities in a saved game: every component as it is, under the same handles (scripts keep handles in their variables).
// Entities of loaded world cells are left out: they come back from their files and the changes kept of them (worldcells.h).
#include "engine/ecs.h"
#include "engine/worldcells.h"
#include <lua.h>
#include <stddef.h>

// Pushes a table with the entities of a parked level, or all that are alive (park and cells NULL). *list: them, sorted (free it).
void LevelSave_Push(lua_State *L, const World *world, const WorldPark *park, const WorldCellsPark *cells, Entity **list, int *count);
// Makes the entities of such a table (at a stack index), whose handles must be free. *list: them, parents first (free it). What this
// build of the game does not have (a component type, a field) is left out. False (reported): the data is damaged.
bool LevelSave_Make(lua_State *L, int idx, World *world, Entity **list, int *count);

// Bytes, packed, as a list of strings: pushed, and read back from the stack's top (left there), with a 0 after them (free it; NULL: damaged or none)
void LevelSave_PushBytes(lua_State *L, const char *bytes, size_t size);
char *LevelSave_GetBytes(lua_State *L, size_t *size);

#endif
