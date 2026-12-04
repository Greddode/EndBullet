#include "entity_delta.h"
#include <stdlib.h>
#include <string.h>

// One side of an entity: dead, or alive with these components. A record is one block:
//   int count; then count times { ComponentId id; unsigned size; bytes[size] } (aligned)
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

typedef struct { ComponentId id; unsigned size; } Head;

#define MAX_COMPONENTS 256
#define REC_ALIGN(n) (((n) + 15) & ~(size_t)15)

static size_t record_size(const World *w, const ComponentId *ids, int n) {
    size_t s = REC_ALIGN(sizeof(int));
    for (int i = 0; i < n; i++) {
        const TypeInfo *t = World_ComponentType(w, ids[i]);
        s += REC_ALIGN(sizeof(Head)) + REC_ALIGN(t ? t->size : 0);
    }
    return s;
}

static unsigned char *take_record(const World *w, Entity e, size_t *out_size) {
    ComponentId ids[MAX_COMPONENTS];
    int n = World_EntityComponents(w, e, ids, MAX_COMPONENTS);
    if (n > MAX_COMPONENTS) n = MAX_COMPONENTS;
    size_t size = record_size(w, ids, n);
    unsigned char *r = calloc(1, size), *p = r;
    if (!r) return NULL;
    *(int *)p = n;
    p += REC_ALIGN(sizeof(int));
    for (int i = 0; i < n; i++) {
        const TypeInfo *t = World_ComponentType(w, ids[i]);
        Head h = { ids[i], t ? (unsigned)t->size : 0 };
        memcpy(p, &h, sizeof h);
        p += REC_ALIGN(sizeof(Head));
        const void *data = World_GetRaw(w, e, ids[i]);
        if (data && h.size) memcpy(p, data, h.size);
        p += REC_ALIGN(h.size);
    }
    *out_size = size;
    return r;
}

static bool same(const World *a, const World *b, Entity e) {
    ComponentId ia[MAX_COMPONENTS], ib[MAX_COMPONENTS];
    int na = World_EntityComponents(a, e, ia, MAX_COMPONENTS);
    int nb = World_EntityComponents(b, e, ib, MAX_COMPONENTS);
    if (na != nb) return false;
    for (int i = 0; i < na && i < MAX_COMPONENTS; i++) {
        if (ia[i] != ib[i]) return false;
        const TypeInfo *t = World_ComponentType(b, ib[i]);
        const void *da = World_GetRaw(a, e, ia[i]), *db = World_GetRaw(b, e, ib[i]);
        if (t && t->size && memcmp(da, db, t->size) != 0) return false;
    }
    return true;
}

static bool add(EntityDelta *d, const World *before, const World *after, Entity e) {
    if (d->count == d->cap) {
        int cap = d->cap ? d->cap * 2 : 8;
        Entry *n = realloc(d->entries, (size_t)cap * sizeof *n);
        if (!n) return false;
        d->entries = n; d->cap = cap;
    }
    Entry en = { e, NULL, NULL, 0, 0 };
    if (before && World_IsAlive(before, e) && !(en.before = take_record(before, e, &en.before_size))) return false;
    if (after && World_IsAlive(after, e) && !(en.after = take_record(after, e, &en.after_size))) { free(en.before); return false; }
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
            if (!same(before, after, eb)) ok = add(d, before, after, eb);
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

static bool in_record(const unsigned char *r, ComponentId id) {
    int n = *(const int *)r;
    const unsigned char *p = r + REC_ALIGN(sizeof(int));
    for (int i = 0; i < n; i++) {
        Head h;
        memcpy(&h, p, sizeof h);
        if (h.id == id) return true;
        p += REC_ALIGN(sizeof(Head)) + REC_ALIGN(h.size);
    }
    return false;
}

static void put_record(World *w, Entity e, const unsigned char *r) {
    if (!World_IsAlive(w, e) && !World_CreateEntityAt(w, e)) return;
    ComponentId have[MAX_COMPONENTS];
    int nh = World_EntityComponents(w, e, have, MAX_COMPONENTS);
    for (int i = 0; i < nh && i < MAX_COMPONENTS; i++)
        if (!in_record(r, have[i])) World_Remove(w, e, have[i]);
    int n = *(const int *)r;
    const unsigned char *p = r + REC_ALIGN(sizeof(int));
    for (int i = 0; i < n; i++) {
        Head h;
        memcpy(&h, p, sizeof h);
        p += REC_ALIGN(sizeof(Head));
        void *data = World_AddRaw(w, e, h.id);
        if (data && h.size) memcpy(data, p, h.size);
        p += REC_ALIGN(h.size);
    }
}

void EntityDelta_Apply(World *w, const EntityDelta *d, bool to_before) {
    if (!d) return;
    // Entities dead on that side go first, so the slots they held are free again
    for (int i = 0; i < d->count; i++) {
        const Entry *en = &d->entries[i];
        if (!(to_before ? en->before : en->after)) World_DestroyEntity(w, en->entity);
    }
    for (int i = 0; i < d->count; i++) {
        const Entry *en = &d->entries[i];
        const unsigned char *r = to_before ? en->before : en->after;
        if (r) put_record(w, en->entity, r);
    }
}

void EntityDelta_Free(EntityDelta *d) {
    if (!d) return;
    for (int i = 0; i < d->count; i++) { free(d->entries[i].before); free(d->entries[i].after); }
    free(d->entries);
    free(d);
}
