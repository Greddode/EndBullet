#ifndef EDITOR_ENTITY_DELTA_H
#define EDITOR_ENTITY_DELTA_H
// What a change did to a World's entities: for each entity it created, destroyed or
// changed, its components (bytes) before and after. Putting either side back restores
// those entities under the same handles, so undo of structure changes keeps only the
// entities they touched instead of copies of the whole World.
//
// Uses only the ECS's public API (component data is plain bytes, as World_Clone assumes).
// Component ids and sizes must not change between taking and applying a delta: the
// editor clears its history when the game's types are reloaded.
#include "engine/ecs.h"
#include <stdbool.h>

typedef struct EntityDelta EntityDelta;

// The difference between `before` (a copy taken earlier) and `after`; NULL if out of memory.
EntityDelta *EntityDelta_Diff(const World *before, const World *after);
bool      EntityDelta_IsEmpty(const EntityDelta *d);
int       EntityDelta_Count(const EntityDelta *d);          // entities it holds
void      EntityDelta_Apply(World *world, const EntityDelta *d, bool to_before);
long long EntityDelta_Bytes(const EntityDelta *d);
void      EntityDelta_Free(EntityDelta *d);

#endif
