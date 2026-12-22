#ifndef ENGINE_CONTENT_TYPES_H
#define ENGINE_CONTENT_TYPES_H
// The content registry's components (the registry itself is game_runtime.h's Content and Grid tables).
#include "engine/ecs.h"
#include "engine/reflect.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    char kind[24];
    char id[48];
    bool applied;               // its definition's stats and name have been given (not saved)
} CContentRef;                  // "ContentRef": this entity is that item, monster, tile ...

typedef struct { int32_t x, y, floor; } CGridCell;       // "GridCell": a tile's place in the Grid

extern EB_DATA const TypeInfo CContentRefType, CGridCellType;

#endif
