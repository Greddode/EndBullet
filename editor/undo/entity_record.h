#ifndef EDITOR_ENTITY_RECORD_H
#define EDITOR_ENTITY_RECORD_H
// An entity's components as one block of bytes, to put back later under the same handle.
// Component data is plain bytes (as World_Clone assumes); ids and sizes must not change
// between taking and putting a record (the editor clears its history when they might).
#include "engine/ecs.h"
#include <stdbool.h>
#include <stddef.h>

// A copy of e's components (malloc'd, free with free()); NULL if out of memory.
unsigned char *EntityRecord_Take(const World *world, Entity entity, size_t *out_size);
// Makes e alive (World_CreateEntityAt) with exactly the record's components. False if its
// slot is taken by another entity.
bool EntityRecord_Put(World *world, Entity entity, const unsigned char *record);
// Whether e has the same components, with the same bytes, in a and b.
bool EntityRecord_Same(const World *a, const World *b, Entity entity);

#endif
