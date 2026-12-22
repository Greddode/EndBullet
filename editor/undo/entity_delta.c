#include "undo/entity_delta.h"
#include "undo/entity_record.h"
#include <stdlib.h>
#include <string.h>

// One side of an entity: dead, or alive with these components (entity_record.c)
typedef struct {
    Entity entity;
    unsigned char *before, *after;     // NULL: not alive on that side
    size_t before_size, after_size;
} Entry;

struct EntityDelta {
    Entry *entries;
    int count, cap;
    long long bytes;
};

static bool add(EntityDelta *d, const World *before, const World *after, Entity entity) {
    if (d->count == d->cap) {
        int cap = d->cap ? d->cap * 2 : 8;
        Entry *n = realloc(d->entries, (size_t)cap * sizeof *n);
        if (!n) return false;
        d->entries = n; d->cap = cap;
    }
    Entry en = { entity, NULL, NULL, 0, 0 };
    if (before && World_IsAlive(before, entity) && !(en.before = EntityRecord_Take(before, entity, &en.before_size))) return false;
    if (after && World_IsAlive(after, entity) && !(en.after = EntityRecord_Take(after, entity, &en.after_size))) { free(en.before); return false; }
    d->entries[d->count++] = en;
    d->bytes += (long long)(sizeof en + en.before_size + en.after_size);
    return true;
}

EntityDelta *EntityDelta_Diff(const World *before, const World *after) {
    EntityDelta *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    uint32_t nb = World_SlotCount(before), na = World_SlotCount(after);
    uint32_t n = nb > na ? nb : na;
    for (uint32_t i = 0; i < n; i++) {
        Entity eb = i < nb ? World_EntityInSlot(before, i) : ENTITY_NULL;
        Entity ea = i < na ? World_EntityInSlot(after, i) : ENTITY_NULL;
        bool ok = true;
        if (eb && eb == ea) {
            if (!EntityRecord_Same(before, after, eb)) ok = add(d, before, after, eb);
        } else {
            if (eb) ok = add(d, before, after, eb);           // gone (after: not alive)
            if (ok && ea) ok = add(d, before, after, ea);     // new (before: not alive)
        }
        if (!ok) { EntityDelta_Free(d); return NULL; }
    }
    return d;
}

bool EntityDelta_IsEmpty(const EntityDelta *d) { return !d || d->count == 0; }
int  EntityDelta_Count(const EntityDelta *d) { return d ? d->count : 0; }
long long EntityDelta_Bytes(const EntityDelta *d) { return d ? d->bytes + (long long)sizeof *d : 0; }

void EntityDelta_Apply(World *world, const EntityDelta *d, bool to_before) {
    if (!d) return;
    // Entities dead on that side go first, so the slots they held are free again
    for (int i = 0; i < d->count; i++) {
        const Entry *en = &d->entries[i];
        if (!(to_before ? en->before : en->after)) World_DestroyEntity(world, en->entity);
    }
    for (int i = 0; i < d->count; i++) {
        const Entry *en = &d->entries[i];
        const unsigned char *r = to_before ? en->before : en->after;
        if (r) EntityRecord_Put(world, en->entity, r);
    }
}

void EntityDelta_Free(EntityDelta *d) {
    if (!d) return;
    for (int i = 0; i < d->count; i++) { free(d->entries[i].before); free(d->entries[i].after); }
    free(d->entries);
    free(d);
}
