#include "undo/entity_record.h"
#include "engine/scene.h"
#include <stdlib.h>
#include <string.h>

// A record: int count; then count times { ComponentId id; unsigned size; bytes[size] },
// each part aligned to 16 bytes.

typedef struct { ComponentId id; unsigned size; } Head;

#define MAX_COMPONENTS 256
#define REC_ALIGN(n) (((n) + 15) & ~(size_t)15)

static size_t record_size(const World *world, const ComponentId *ids, int n) {
    size_t s = REC_ALIGN(sizeof(int));
    for (int i = 0; i < n; i++) {
        const TypeInfo *t = World_ComponentType(world, ids[i]);
        s += REC_ALIGN(sizeof(Head)) + REC_ALIGN(t ? t->size : 0);
    }
    return s;
}

unsigned char *EntityRecord_Take(const World *world, Entity entity, size_t *out_size) {
    ComponentId ids[MAX_COMPONENTS];
    int n = World_EntityComponents(world, entity, ids, MAX_COMPONENTS);
    if (n > MAX_COMPONENTS) n = MAX_COMPONENTS;
    size_t size = record_size(world, ids, n);
    unsigned char *r = calloc(1, size), *p = r;
    if (!r) return NULL;
    *(int *)p = n;
    p += REC_ALIGN(sizeof(int));
    for (int i = 0; i < n; i++) {
        const TypeInfo *t = World_ComponentType(world, ids[i]);
        Head h = { ids[i], t ? (unsigned)t->size : 0 };
        memcpy(p, &h, sizeof h);
        p += REC_ALIGN(sizeof(Head));
        const void *data = World_GetRaw(world, entity, ids[i]);
        if (data && h.size) memcpy(p, data, h.size);
        p += REC_ALIGN(h.size);
    }
    if (out_size) *out_size = size;
    return r;
}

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

bool EntityRecord_Put(World *world, Entity entity, const unsigned char *r) {
    if (!World_IsAlive(world, entity) && !World_CreateEntityAt(world, entity)) return false;
    ComponentId have[MAX_COMPONENTS];
    int nh = World_EntityComponents(world, entity, have, MAX_COMPONENTS);
    for (int i = 0; i < nh && i < MAX_COMPONENTS; i++)
        if (!in_record(r, have[i])) World_Remove(world, entity, have[i]);
    int n = *(const int *)r;
    const unsigned char *p = r + REC_ALIGN(sizeof(int));
    for (int i = 0; i < n; i++) {
        Head h;
        memcpy(&h, p, sizeof h);
        p += REC_ALIGN(sizeof(Head));
        void *data = World_AddRaw(world, entity, h.id);
        if (data && h.size) memcpy(data, p, h.size);
        p += REC_ALIGN(h.size);
    }
    return true;
}

bool EntityRecord_Same(const World *a, const World *b, Entity entity) {
    ComponentId ia[MAX_COMPONENTS], ib[MAX_COMPONENTS];
    int na = World_EntityComponents(a, entity, ia, MAX_COMPONENTS);
    int nb = World_EntityComponents(b, entity, ib, MAX_COMPONENTS);
    if (na != nb) return false;
    for (int i = 0; i < na && i < MAX_COMPONENTS; i++) {
        if (ia[i] != ib[i]) return false;
        const TypeInfo *t = World_ComponentType(b, ib[i]);
        const void *da = World_GetRaw(a, entity, ia[i]), *db = World_GetRaw(b, entity, ib[i]);
        size_t size = t ? t->size : 0;
        if (t && strcmp(t->name, "WorldTransform") == 0) size = sizeof(Matrix);    // what follows it is only a cache
        if (size && memcmp(da, db, size) != 0) return false;
    }
    return true;
}
