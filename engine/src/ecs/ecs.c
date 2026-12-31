#include "engine/ecs.h"
#include "cJSON.h"
#include "engine/jobs.h"
#include "engine/log.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

// ECS v2: one sparse set per component type (see ecs.h).
//
//   sparse   paged index: entity slot -> position + 1 in the packed arrays (0 = none).
//            Pages of 4096 slots are made only when an entity in that range gets this
//            component, so a type few entities have costs little memory.
//   dense    the entities that have it, packed
//   data     their components, packed in the same order
//   added    the world tick when each was added, packed in the same order
//   changed  the world tick when each was last written (World_Touch / World_Modified)
//
// Removing swaps the last element into the hole, so the arrays stay packed.

#define PAGE_BITS   12
#define PAGE_SIZE   (1u << PAGE_BITS)
#define PAGE_MASK   (PAGE_SIZE - 1)
#define PAGE_COUNT  ((ENTITY_MAX >> PAGE_BITS) + 1)
#define GEN_MASK    ((1u << (32 - ENTITY_INDEX_BITS)) - 1)
#define GEN_PARKED  0x8000u               // in World.gens: the slot is kept for a parked entity of that generation

typedef struct {
    const TypeInfo *type;
    uint32_t        hash;             // of the type's name (World_FindComponent)
    uint32_t        size;             // bytes per component (at least 1)
    uint32_t      **pages;            // PAGE_COUNT pointers, made on first use
    Entity         *dense;
    unsigned char  *data;
    uint32_t       *added, *changed;  // change stamps (see World_ChangeScan), one per component
    uint32_t        count, cap;
} Pool;

// An observer (World_Observe). fn == NULL: removed while an event was being delivered
typedef struct { int id; ComponentId component; WorldEvent event; WorldObserverFn fn; void *user; } Observer;

struct World {
    Entity   *slots;                  // the live handle in each slot, 0 when free
    uint16_t *gens;                   // generation the slot's next occupant gets
    uint32_t  slot_count, slot_cap;   // slot 0 is never used: handle 0 is ENTITY_NULL
    uint32_t *free_slots;
    uint32_t  free_count, free_cap;
    uint32_t  alive;

    Pool     *pools;
    int       pool_count, pool_cap;

    Entity     *pending;              // World_QueueDestroy
    uint32_t    pending_count, pending_cap;
    atomic_flag pending_lock;

    WorldPark  *parks;                // World_Park: the ones that are not back yet

    uint32_t    tick;                 // stamps written now; World_ChangeScan moves it on (starts at 1)
    Observer   *observers;
    int         observer_count, observer_cap, observer_next_id;
    int         dispatching;          // depth of event delivery
    bool        observers_dirty;      // some were removed during delivery
};

static bool grow(void **p, uint32_t *cap, uint32_t need, size_t elem) {
    if (need <= *cap) return true;
    uint32_t n = *cap ? *cap : 64;
    while (n < need) n *= 2;
    void *q = realloc(*p, (size_t)n * elem);
    if (!q) return false;
    *p = q;
    *cap = n;
    return true;
}

// ---------- Pools ----------

static uint32_t *sparse_slot(const Pool *p, uint32_t index) {
    uint32_t *page = p->pages ? p->pages[index >> PAGE_BITS] : NULL;
    return page ? &page[index & PAGE_MASK] : NULL;
}

static uint32_t *sparse_slot_make(Pool *p, uint32_t index) {
    if (!p->pages) {
        p->pages = calloc(PAGE_COUNT, sizeof *p->pages);
        if (!p->pages) return NULL;
    }
    uint32_t **page = &p->pages[index >> PAGE_BITS];
    if (!*page) {
        *page = calloc(PAGE_SIZE, sizeof **page);
        if (!*page) return NULL;
    }
    return &(*page)[index & PAGE_MASK];
}

// Position + 1 of e in the pool, 0 if it has none (a stale handle has none either)
static uint32_t pool_find(const Pool *p, Entity entity) {
    uint32_t *s = sparse_slot(p, Entity_Index(entity));
    if (!s || !*s) return 0;
    return p->dense[*s - 1] == entity ? *s : 0;
}

static void *pool_add(Pool *p, Entity entity, uint32_t tick) {
    uint32_t at = pool_find(p, entity);
    if (at) return p->data + (size_t)(at - 1) * p->size;
    uint32_t *s = sparse_slot_make(p, Entity_Index(entity));
    if (!s) return NULL;
    uint32_t dcap = p->cap;
    if (!grow((void **)&p->dense, &dcap, p->count + 1, sizeof *p->dense)) return NULL;
    uint32_t ccap = p->cap;
    if (!grow((void **)&p->data, &ccap, p->count + 1, p->size)) return NULL;
    uint32_t acap = p->cap, hcap = p->cap;
    if (!grow((void **)&p->added, &acap, p->count + 1, sizeof *p->added)) return NULL;
    if (!grow((void **)&p->changed, &hcap, p->count + 1, sizeof *p->changed)) return NULL;
    p->cap = dcap < ccap ? dcap : ccap;
    if (acap < p->cap) p->cap = acap;
    if (hcap < p->cap) p->cap = hcap;
    uint32_t i = p->count++;
    p->dense[i] = entity;
    p->added[i] = p->changed[i] = tick;
    *s = i + 1;
    void *c = p->data + (size_t)i * p->size;
    if (p->type->size) Reflect_SetDefaults(p->type, c);
    else memset(c, 0, p->size);
    return c;
}

static void pool_remove(Pool *p, Entity entity) {
    uint32_t at = pool_find(p, entity);
    if (!at) return;
    uint32_t i = at - 1, last = p->count - 1;
    if (i != last) {
        Entity moved = p->dense[last];
        p->dense[i] = moved;
        memcpy(p->data + (size_t)i * p->size, p->data + (size_t)last * p->size, p->size);
        p->added[i] = p->added[last];
        p->changed[i] = p->changed[last];
        *sparse_slot(p, Entity_Index(moved)) = i + 1;
    }
    *sparse_slot(p, Entity_Index(entity)) = 0;
    p->count--;
}

static void pool_clear(Pool *p) {
    if (p->pages) for (uint32_t i = 0; i < PAGE_COUNT; i++) { free(p->pages[i]); p->pages[i] = NULL; }
    p->count = 0;
}

static void pool_free(Pool *p) {
    pool_clear(p);
    free(p->pages);
    free(p->dense);
    free(p->data);
    free(p->added);
    free(p->changed);
    memset(p, 0, sizeof *p);
}

// Gives a component described by 'from' to one described by 'to': field by field, by name (kept where the name and kind still
// match; new fields start from the defaults)
static void convert(const TypeInfo *from, const void *src, const TypeInfo *to, void *dst) {
    Reflect_SetDefaults(to, dst);
    cJSON *json = Reflect_ToJSON(from, src, NULL, NULL);
    if (json) Reflect_FromJSON(to, dst, json, NULL, NULL);
    cJSON_Delete(json);
}

// The same for 'count' components in an array with room for 'cap' (their size changes with the type). False: out of memory
static bool convert_all(unsigned char **data, uint32_t count, uint32_t cap, uint32_t *size, const TypeInfo *from, const TypeInfo *to) {
    uint32_t next = to->size ? to->size : 1;
    if (!cap) { *size = next; return true; }
    unsigned char *out = malloc((size_t)cap * next);
    if (!out) return false;
    for (uint32_t i = 0; i < count; i++) convert(from, *data + (size_t)i * *size, to, out + (size_t)i * next);
    free(*data);
    *data = out;
    *size = next;
    return true;
}

static bool pool_copy(Pool *dst, const Pool *src) {
    *dst = (Pool){ .type = src->type, .size = src->size, .hash = src->hash };
    if (src->count == 0) return true;
    dst->cap = src->count;
    dst->count = src->count;
    dst->dense = malloc((size_t)dst->cap * sizeof *dst->dense);
    dst->data  = malloc((size_t)dst->cap * dst->size);
    dst->added = malloc((size_t)dst->cap * sizeof *dst->added);
    dst->changed = malloc((size_t)dst->cap * sizeof *dst->changed);
    dst->pages = calloc(PAGE_COUNT, sizeof *dst->pages);
    if (!dst->dense || !dst->data || !dst->added || !dst->changed || !dst->pages) return false;
    memcpy(dst->dense, src->dense, (size_t)src->count * sizeof *src->dense);
    memcpy(dst->added, src->added, (size_t)src->count * sizeof *src->added);
    memcpy(dst->changed, src->changed, (size_t)src->count * sizeof *src->changed);
    memcpy(dst->data, src->data, (size_t)src->count * src->size);
    for (uint32_t i = 0; i < PAGE_COUNT; i++) {
        if (!src->pages[i]) continue;
        dst->pages[i] = malloc(PAGE_SIZE * sizeof **dst->pages);
        if (!dst->pages[i]) return false;
        memcpy(dst->pages[i], src->pages[i], PAGE_SIZE * sizeof **dst->pages);
    }
    return true;
}

static Pool *pool_of(const World *world, ComponentId id) {
    return id < world->pool_count ? &world->pools[id] : NULL;
}

// ---------- Worlds ----------

World *World_Create(void) {
    World *world = calloc(1, sizeof *world);
    if (!world) return NULL;
    atomic_flag_clear(&world->pending_lock);
    world->slot_count = 1;                       // slot 0 is reserved for ENTITY_NULL
    if (!grow((void **)&world->slots, &world->slot_cap, 1, sizeof *world->slots)) { free(world); return NULL; }
    uint32_t gcap = 0;
    if (!grow((void **)&world->gens, &gcap, world->slot_cap, sizeof *world->gens)) { free(world->slots); free(world); return NULL; }
    world->slots[0] = ENTITY_NULL;
    world->gens[0] = 0;
    world->tick = 1;
    return world;
}

void World_Destroy(World *world) {
    if (!world) return;
    for (int i = 0; i < world->pool_count; i++) pool_free(&world->pools[i]);
    free(world->pools);
    free(world->slots);
    free(world->gens);
    free(world->free_slots);
    free(world->pending);
    free(world->observers);
    free(world);
}

void World_Clear(World *world) {
    for (int i = 0; i < world->pool_count; i++) pool_clear(&world->pools[i]);
    // Generations carry on, so handles from before the clear never come back to life
    world->free_count = 0;
    for (uint32_t i = world->slot_count; i-- > 1;) {
        if (world->slots[i] || (world->gens[i] & GEN_PARKED)) world->gens[i] = (uint16_t)((world->gens[i] + 1) & GEN_MASK);
        world->slots[i] = ENTITY_NULL;
        if (!grow((void **)&world->free_slots, &world->free_cap, world->free_count + 1, sizeof *world->free_slots)) break;
        world->free_slots[world->free_count++] = i;
    }
    world->alive = 0;
    world->pending_count = 0;
}

World *World_Clone(const World *src) {
    World *world = calloc(1, sizeof *world);
    if (!world) return NULL;
    atomic_flag_clear(&world->pending_lock);
    world->tick = src->tick;                     // (observers are not copied)
    world->slot_count = world->slot_cap = src->slot_count;
    world->free_count = world->free_cap = src->free_count;
    world->alive = src->alive;
    world->slots = malloc((size_t)world->slot_cap * sizeof *world->slots);
    world->gens  = malloc((size_t)world->slot_cap * sizeof *world->gens);
    world->free_slots = malloc((size_t)(world->free_cap ? world->free_cap : 1) * sizeof *world->free_slots);
    world->pools = calloc((size_t)(src->pool_count ? src->pool_count : 1), sizeof *world->pools);
    if (!world->slots || !world->gens || !world->free_slots || !world->pools) { World_Destroy(world); return NULL; }
    memcpy(world->slots, src->slots, (size_t)src->slot_count * sizeof *world->slots);
    memcpy(world->gens, src->gens, (size_t)src->slot_count * sizeof *world->gens);
    if (src->free_count) memcpy(world->free_slots, src->free_slots, (size_t)src->free_count * sizeof *world->free_slots);
    world->pool_cap = src->pool_count ? src->pool_count : 1;
    for (int i = 0; i < src->pool_count; i++) {
        world->pool_count = i + 1;
        if (!pool_copy(&world->pools[i], &src->pools[i])) { World_Destroy(world); return NULL; }
    }
    return world;
}

// ---------- Entities ----------

Entity World_CreateEntity(World *world) {
    uint32_t index;
    if (world->free_count > 0) {
        index = world->free_slots[--world->free_count];
    } else {
        if (world->slot_count > ENTITY_MAX) {
            Log_Error("World full (%u entities)", ENTITY_MAX);
            return ENTITY_NULL;
        }
        uint32_t cap = world->slot_cap;
        if (!grow((void **)&world->slots, &cap, world->slot_count + 1, sizeof *world->slots)) return ENTITY_NULL;
        uint32_t gcap = world->slot_cap;
        if (!grow((void **)&world->gens, &gcap, cap, sizeof *world->gens)) return ENTITY_NULL;
        world->slot_cap = cap;
        index = world->slot_count++;
        world->gens[index] = 0;
    }
    Entity entity = ((uint32_t)world->gens[index] << ENTITY_INDEX_BITS) | index;
    world->slots[index] = entity;
    world->alive++;
    return entity;
}

// Brings back an entity under a handle it had before (undo of a delete): its slot must be
// free. Slots past the end are added, the ones skipped over become free.
bool World_CreateEntityAt(World *world, Entity entity) {
    uint32_t index = Entity_Index(entity);
    if (entity == ENTITY_NULL || index == 0) return false;
    if (index >= world->slot_count) {
        uint32_t cap = world->slot_cap;
        if (!grow((void **)&world->slots, &cap, index + 1, sizeof *world->slots)) return false;
        uint32_t gcap = world->slot_cap;
        if (!grow((void **)&world->gens, &gcap, cap, sizeof *world->gens)) return false;
        world->slot_cap = cap;
        if (!grow((void **)&world->free_slots, &world->free_cap, world->free_count + (index - world->slot_count), sizeof *world->free_slots))
            return false;
        for (uint32_t i = world->slot_count; i < index; i++) {
            world->slots[i] = ENTITY_NULL;
            world->gens[i] = 0;
            world->free_slots[world->free_count++] = i;
        }
        world->slot_count = index + 1;
    } else {
        if (world->slots[index] != ENTITY_NULL || (world->gens[index] & GEN_PARKED)) return false;
        uint32_t k = 0;
        while (k < world->free_count && world->free_slots[k] != index) k++;
        if (k < world->free_count) {             // (not there if growing the free list once failed)
            memmove(world->free_slots + k, world->free_slots + k + 1, (world->free_count - k - 1) * sizeof *world->free_slots);
            world->free_count--;
        }
    }
    world->gens[index] = (uint16_t)Entity_Generation(entity);
    world->slots[index] = entity;
    world->alive++;
    return true;
}

bool World_IsAlive(const World *world, Entity entity) {
    uint32_t i = Entity_Index(entity);
    return entity != ENTITY_NULL && i < world->slot_count && world->slots[i] == entity;
}

// ---------- Events ----------

// Calls the observers of this event. Observers added meanwhile hear the next event; one removed meanwhile is skipped.
static void fire(World *world, Entity entity, ComponentId id, WorldEvent event) {
    int n = world->observer_count;
    world->dispatching++;
    for (int i = 0; i < n; i++) {
        Observer o = world->observers[i];
        if (!o.fn || o.event != event || (o.component != COMPONENT_NONE && o.component != id)) continue;
        o.fn(world, entity, id, event, o.user);
    }
    if (--world->dispatching == 0 && world->observers_dirty) {
        int k = 0;
        for (int i = 0; i < world->observer_count; i++) if (world->observers[i].fn) world->observers[k++] = world->observers[i];
        world->observer_count = k;
        world->observers_dirty = false;
    }
}

int World_Observe(World *world, ComponentId component, WorldEvent event, WorldObserverFn fn, void *user) {
    if (!fn || event < 0 || event >= WORLD_EVENT_COUNT) return 0;
    if (world->observer_count == world->observer_cap) {
        uint32_t cap = (uint32_t)world->observer_cap;
        if (!grow((void **)&world->observers, &cap, cap + 1, sizeof *world->observers)) return 0;
        world->observer_cap = (int)cap;
    }
    int id = ++world->observer_next_id;
    world->observers[world->observer_count++] = (Observer){ id, component, event, fn, user };
    return id;
}

void World_Unobserve(World *world, int observer) {
    for (int i = 0; i < world->observer_count; i++) {
        if (world->observers[i].id != observer || !world->observers[i].fn) continue;
        if (world->dispatching) { world->observers[i].fn = NULL; world->observers_dirty = true; }
        else world->observers[i] = world->observers[--world->observer_count];
        return;
    }
}

void World_DestroyEntity(World *world, Entity entity) {
    if (!World_IsAlive(world, entity)) return;
    for (int i = 0; i < world->pool_count; i++) {
        if (world->observer_count && pool_find(&world->pools[i], entity)) fire(world, entity, (ComponentId)i, WORLD_ON_REMOVE);
        pool_remove(&world->pools[i], entity);
    }
    uint32_t index = Entity_Index(entity);
    world->slots[index] = ENTITY_NULL;
    world->gens[index] = (uint16_t)((world->gens[index] + 1) & GEN_MASK);
    if (grow((void **)&world->free_slots, &world->free_cap, world->free_count + 1, sizeof *world->free_slots))
        world->free_slots[world->free_count++] = index;           // (if this fails the slot is just never reused)
    world->alive--;
}

uint32_t World_EntityCount(const World *world) { return world->alive; }
uint32_t World_SlotCount(const World *world)   { return world->slot_count; }

Entity World_EntityInSlot(const World *world, uint32_t slot) {
    return slot < world->slot_count ? world->slots[slot] : ENTITY_NULL;
}

// ---------- Parking ----------

// One component type's part of a park, in the order it had in the pool
typedef struct {
    ComponentId     id;
    uint32_t        size, count;
    Entity         *entities;
    unsigned char  *data;
} ParkedPool;

struct WorldPark {
    Entity     *entities;
    int         count;
    ParkedPool *pools;
    int         pool_count;
    WorldPark  *next;                      // the world's other parks
};

static bool slot_parked(const World *world, uint32_t index) { return (world->gens[index] & GEN_PARKED) != 0; }

bool World_IsParked(const World *world, Entity entity) {
    uint32_t i = Entity_Index(entity);
    return entity != ENTITY_NULL && i < world->slot_count && world->gens[i] == (GEN_PARKED | Entity_Generation(entity));
}

const Entity *World_ParkedEntities(const WorldPark *park, int *count) {
    if (count) *count = park ? park->count : 0;
    return park ? park->entities : NULL;
}

int World_ComponentData(const World *world, const WorldPark *park, ComponentId id, const Entity **entities, const void **data) {
    for (int i = 0; park && i < park->pool_count; i++) {
        if (park->pools[i].id != id) continue;
        *entities = park->pools[i].entities;
        *data = park->pools[i].data;
        return (int)park->pools[i].count;
    }
    const Pool *p = park ? NULL : pool_of(world, id);
    if (!p) return 0;
    *entities = p->dense;
    *data = p->data;
    return (int)p->count;
}

static void park_free(World *world, WorldPark *park) {
    for (WorldPark **p = &world->parks; *p; p = &(*p)->next) if (*p == park) { *p = park->next; break; }
    for (int i = 0; i < park->pool_count; i++) { free(park->pools[i].entities); free(park->pools[i].data); }
    free(park->pools);
    free(park->entities);
    free(park);
}

WorldPark *World_Park(World *world, const Entity *entities, int count) {
    World_Flush(world);                                    // what is about to go does not come along
    WorldPark *park = calloc(1, sizeof *park);
    if (!park) return NULL;
    park->entities = malloc(sizeof *park->entities * (size_t)(count > 0 ? count : 1));
    park->pools = calloc((size_t)(world->pool_count ? world->pool_count : 1), sizeof *park->pools);
    if (!park->entities || !park->pools) { park_free(world, park); return NULL; }
    for (int i = 0; i < count; i++) {
        uint32_t index = Entity_Index(entities[i]);
        if (!World_IsAlive(world, entities[i]) || slot_parked(world, index)) continue;      // (or it is in the list twice)
        world->gens[index] |= GEN_PARKED;                  // marks them for the copies below
        park->entities[park->count++] = entities[i];
    }
    bool ok = true;
    for (int k = 0; k < world->pool_count && ok; k++) {
        const Pool *p = &world->pools[k];
        uint32_t n = 0;
        for (uint32_t i = 0; i < p->count; i++) n += slot_parked(world, Entity_Index(p->dense[i]));
        if (!n) continue;
        ParkedPool *out = &park->pools[park->pool_count++];
        *out = (ParkedPool){ .id = (ComponentId)k, .size = p->size };
        out->entities = malloc(sizeof *out->entities * n);
        out->data = malloc((size_t)n * p->size);
        ok = out->entities && out->data;
        for (uint32_t i = 0; i < p->count && ok; i++) {
            if (!slot_parked(world, Entity_Index(p->dense[i]))) continue;
            out->entities[out->count] = p->dense[i];
            memcpy(out->data + (size_t)out->count++ * p->size, p->data + (size_t)i * p->size, p->size);
        }
    }
    if (!ok) {
        for (int i = 0; i < park->count; i++) world->gens[Entity_Index(park->entities[i])] &= GEN_MASK;
        park_free(world, park);
        Log_Error("World_Park: out of memory");
        return NULL;
    }
    for (int k = 0; k < park->pool_count; k++)
        for (uint32_t i = 0; i < park->pools[k].count; i++) pool_remove(&world->pools[park->pools[k].id], park->pools[k].entities[i]);
    for (int i = 0; i < park->count; i++) world->slots[Entity_Index(park->entities[i])] = ENTITY_NULL;      // (not among the free ones)
    world->alive -= (uint32_t)park->count;
    park->next = world->parks;
    world->parks = park;
    return park;
}

bool World_Unpark(World *world, WorldPark *park) {
    if (!park) return false;
    bool ok = true;
    for (int i = 0; i < park->count; i++) {
        Entity e = park->entities[i];
        if (!World_IsParked(world, e)) { ok = false; continue; }       // (the world was cleared)
        world->gens[Entity_Index(e)] = (uint16_t)Entity_Generation(e);
        world->slots[Entity_Index(e)] = e;
        world->alive++;
    }
    for (int k = 0; k < park->pool_count; k++) {
        const ParkedPool *from = &park->pools[k];
        Pool *p = &world->pools[from->id];
        for (uint32_t i = 0; i < from->count; i++) {
            if (!World_IsAlive(world, from->entities[i])) continue;
            void *c = pool_add(p, from->entities[i], world->tick);
            if (c) memcpy(c, from->data + (size_t)i * from->size, from->size); else ok = false;
        }
    }
    if (!ok) Log_Error("World_Unpark: not everything could be brought back");
    park_free(world, park);
    return ok;
}

void World_DropPark(World *world, WorldPark *park) {
    if (!park) return;
    for (int i = 0; i < park->count; i++) {
        uint32_t index = Entity_Index(park->entities[i]);
        if (!World_IsParked(world, park->entities[i])) continue;
        world->gens[index] = (uint16_t)((Entity_Generation(park->entities[i]) + 1) & GEN_MASK);
        if (grow((void **)&world->free_slots, &world->free_cap, world->free_count + 1, sizeof *world->free_slots))
            world->free_slots[world->free_count++] = index;
    }
    park_free(world, park);
}

// ---------- Component types ----------

// Components are looked up by name in hot places: compare a hash first, not every string
static uint32_t name_hash(const char *s) {
    uint32_t h = 2166136261u;
    while (*s) h = (h ^ (unsigned char)*s++) * 16777619u;
    return h;
}

ComponentId World_FindComponent(const World *world, const char *name) {
    if (!name) return COMPONENT_NONE;
    uint32_t hash = name_hash(name);
    for (int i = 0; i < world->pool_count; i++)
        if (world->pools[i].hash == hash && strcmp(world->pools[i].type->name, name) == 0) return (ComponentId)i;
    return COMPONENT_NONE;
}

ComponentId World_RegisterComponent(World *world, const TypeInfo *type) {
    if (!type || !type->name) { Log_Error("World_RegisterComponent: no type"); return COMPONENT_NONE; }
    ComponentId found = World_FindComponent(world, type->name);
    if (found != COMPONENT_NONE) {
        if (world->pools[found].type->size != type->size)
            Log_Error("Component %s registered twice with different sizes", type->name);
        return found;
    }
    if (world->pool_count >= COMPONENT_MAX) { Log_Error("Too many component types (%d)", COMPONENT_MAX); return COMPONENT_NONE; }
    if (world->pool_count == world->pool_cap) {
        int n = world->pool_cap ? world->pool_cap * 2 : 32;
        Pool *p = realloc(world->pools, (size_t)n * sizeof *p);
        if (!p) return COMPONENT_NONE;
        world->pools = p;
        world->pool_cap = n;
    }
    Reflect_Register(type);                  // so the editor and bindings can find it by name
    world->pools[world->pool_count] = (Pool){ .type = type, .size = type->size ? type->size : 1, .hash = name_hash(type->name) };
    return (ComponentId)world->pool_count++;
}

bool World_RetypeComponent(World *world, ComponentId id, const TypeInfo *type) {
    Pool *p = pool_of(world, id);
    if (!p || !type) return false;
    if (p->type == type) return true;
    if (Reflect_SameLayout(p->type, type)) { p->type = type; return true; }
    // A new layout. Parked entities take part: the old description may be gone when they come back
    for (WorldPark *park = world->parks; park; park = park->next)
        for (int i = 0; i < park->pool_count; i++)
            if (park->pools[i].id == id && !convert_all(&park->pools[i].data, park->pools[i].count, park->pools[i].count, &park->pools[i].size, p->type, type)) return false;
    if (!convert_all(&p->data, p->count, p->cap, &p->size, p->type, type)) return false;
    p->type = type;
    return true;
}

void World_UpdateTypes(World *world) {
    for (int i = 0; i < world->pool_count; i++) {
        const TypeInfo *newest = Reflect_Find(world->pools[i].type->name);
        if (newest && newest != world->pools[i].type) World_RetypeComponent(world, (ComponentId)i, newest);
    }
}

const TypeInfo *World_ComponentType(const World *world, ComponentId id) {
    const Pool *p = pool_of(world, id);
    return p ? p->type : NULL;
}

int World_ComponentTypeCount(const World *world) { return world->pool_count; }

// ---------- Components ----------

void *World_AddRaw(World *world, Entity entity, ComponentId id) {
    Pool *p = pool_of(world, id);
    if (!p || !World_IsAlive(world, entity)) {
        Log_Error("World_Add: %s entity or unknown component %u", World_IsAlive(world, entity) ? "live" : "dead", (unsigned)id);
        return NULL;
    }
    bool had = world->observer_count && pool_find(p, entity);
    void *c = pool_add(p, entity, world->tick);
    if (c && world->observer_count && !had) fire(world, entity, id, WORLD_ON_ADD);
    return c;
}

void *World_GetRaw(const World *world, Entity entity, ComponentId id) {
    const Pool *p = pool_of(world, id);
    if (!p) return NULL;
    uint32_t at = pool_find(p, entity);
    return at ? p->data + (size_t)(at - 1) * p->size : NULL;
}

bool World_Has(const World *world, Entity entity, ComponentId id) {
    const Pool *p = pool_of(world, id);
    return p && pool_find(p, entity) != 0;
}

void World_Remove(World *world, Entity entity, ComponentId id) {
    Pool *p = pool_of(world, id);
    if (!p) return;
    if (world->observer_count && pool_find(p, entity)) fire(world, entity, id, WORLD_ON_REMOVE);
    pool_remove(p, entity);
}

uint32_t World_ComponentCount(const World *world, ComponentId id) {
    const Pool *p = pool_of(world, id);
    return p ? p->count : 0;
}

int World_EntityComponents(const World *world, Entity entity, ComponentId *out, int max) {
    int n = 0;
    if (!World_IsAlive(world, entity)) return 0;
    for (int i = 0; i < world->pool_count; i++) {
        if (!pool_find(&world->pools[i], entity)) continue;
        if (n < max && out) out[n] = (ComponentId)i;
        n++;
    }
    return n;
}

// ---------- Queries ----------

Query World_Query(World *world, const ComponentId *ids, int count) {
    Query q = { .world = world, .count = count, .pos = 0, .driver = -1 };
    if (count < 1 || count > QUERY_MAX_TERMS) { q.count = 0; return q; }
    uint32_t best = UINT32_MAX;
    for (int i = 0; i < count; i++) {
        q.ids[i] = ids[i];
        const Pool *p = pool_of(world, ids[i]);
        if (!p) { q.driver = -1; q.count = 0; return q; }     // an unknown type: nothing matches
        if (p->count < best) { best = p->count; q.driver = i; }
    }
    q.pos = best;                                              // Query_Next steps down first
    return q;
}

// Fills q->data for the entity at 'pos' in the driver's set; false if it lacks a component
static bool gather(const World *world, const ComponentId *ids, int count, int driver, uint32_t pos,
                   Entity *out_e, void **data) {
    const Pool *d = &world->pools[ids[driver]];
    Entity entity = d->dense[pos];
    for (int i = 0; i < count; i++) {
        if (i == driver) { data[i] = d->data + (size_t)pos * d->size; continue; }
        const Pool *p = &world->pools[ids[i]];
        uint32_t at = pool_find(p, entity);
        if (!at) return false;
        data[i] = p->data + (size_t)(at - 1) * p->size;
    }
    *out_e = entity;
    return true;
}

bool Query_Next(Query *q) {
    if (q->count == 0 || q->driver < 0) return false;
    const Pool *d = &q->world->pools[q->ids[q->driver]];
    // Removals during the loop can shrink the set below where we are
    if (q->pos > (int64_t)d->count) q->pos = d->count;
    while (--q->pos >= 0) {
        if (!gather(q->world, q->ids, q->count, q->driver, (uint32_t)q->pos, &q->entity, q->data)) continue;
        if (q->filtered) {
            const Pool *sp = &q->world->pools[q->ids[q->stamp_term]];
            uint32_t at = pool_find(sp, q->entity);
            if (!at || (q->added_only ? sp->added : sp->changed)[at - 1] <= q->since) continue;
        }
        return true;
    }
    q->entity = ENTITY_NULL;
    return false;
}

typedef struct {
    const World *w;
    const ComponentId *ids;
    int count, driver;
    QueryFn fn;
    void *user;
} ParallelQuery;

static void parallel_batch(void *data, int begin, int end, int thread) {
    const ParallelQuery *pq = data;
    void *comps[QUERY_MAX_TERMS];
    Entity entity;
    for (int i = begin; i < end; i++)
        if (gather(pq->w, pq->ids, pq->count, pq->driver, (uint32_t)i, &entity, comps)) pq->fn(entity, comps, pq->user, thread);
}

void World_QueryParallel(World *world, const ComponentId *ids, int count, QueryFn fn, void *user) {
    Query q = World_Query(world, ids, count);
    if (q.count == 0 || q.driver < 0 || q.pos == 0) return;
    ParallelQuery pq = { world, q.ids, q.count, q.driver, fn, user };
    Jobs_ParallelFor((int)q.pos, 256, parallel_batch, &pq);
}

// ---------- Deferred changes ----------

void World_QueueDestroy(World *world, Entity entity) {
    while (atomic_flag_test_and_set_explicit(&world->pending_lock, memory_order_acquire)) { /* spin: held for a moment */ }
    if (grow((void **)&world->pending, &world->pending_cap, world->pending_count + 1, sizeof *world->pending))
        world->pending[world->pending_count++] = entity;
    else
        Log_Error("World_QueueDestroy: out of memory");
    atomic_flag_clear_explicit(&world->pending_lock, memory_order_release);
}

void World_Flush(World *world) {
    for (uint32_t i = 0; i < world->pending_count; i++) World_DestroyEntity(world, world->pending[i]);
    world->pending_count = 0;
}

// ---------- Change stamps ----------

uint32_t World_Tick(const World *world) { return world->tick; }

uint32_t World_ChangeScan(World *world, uint32_t *last) {
    uint32_t since = *last;
    *last = world->tick;
    world->tick++;                         // writes from now on are newer than anything this scan saw
    return since;
}

void World_Touch(World *world, Entity entity, ComponentId id) {
    const Pool *p = pool_of(world, id);
    if (!p) return;
    uint32_t at = pool_find(p, entity);
    if (at) p->changed[at - 1] = world->tick;
}

void World_Modified(World *world, Entity entity, ComponentId id) {
    const Pool *p = pool_of(world, id);
    if (!p) return;
    uint32_t at = pool_find(p, entity);
    if (!at) return;
    p->changed[at - 1] = world->tick;
    if (world->observer_count) fire(world, entity, id, WORLD_ON_SET);
}

bool World_AddedSince(const World *world, Entity entity, ComponentId id, uint32_t since) {
    const Pool *p = pool_of(world, id);
    uint32_t at = p ? pool_find(p, entity) : 0;
    return at && p->added[at - 1] > since;
}

bool World_ChangedSince(const World *world, Entity entity, ComponentId id, uint32_t since) {
    const Pool *p = pool_of(world, id);
    uint32_t at = p ? pool_find(p, entity) : 0;
    return at && p->changed[at - 1] > since;
}

Query World_QueryChanged(World *world, const ComponentId *ids, int count, int term, uint32_t since) {
    Query q = World_Query(world, ids, count);
    if (q.count && term >= 0 && term < count) { q.filtered = true; q.stamp_term = term; q.since = since; }
    else q.count = 0;
    return q;
}

Query World_QueryAdded(World *world, const ComponentId *ids, int count, int term, uint32_t since) {
    Query q = World_QueryChanged(world, ids, count, term, since);
    q.added_only = true;
    return q;
}

void Query_Touch(const Query *q, int term) {
    if (q->entity != ENTITY_NULL && term >= 0 && term < q->count) World_Touch(q->world, q->entity, q->ids[term]);
}
