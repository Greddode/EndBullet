#include "test.h"
#include "engine/ecs.h"
#include "engine/jobs.h"
#include <stdlib.h>
#include <string.h>

typedef struct { float x, y, z; } Pos;
typedef struct { float x, y, z; } Vel;
typedef struct { int hp; float scale; } Stats;
typedef struct { char unused; } Tag;
typedef struct { int extra; float scale; int hp; } MoreStats;

static const FieldInfo pos_fields[] = { REFLECT_FIELD(Pos, x, FIELD_F32), REFLECT_FIELD(Pos, y, FIELD_F32), REFLECT_FIELD(Pos, z, FIELD_F32) };
static const FieldInfo vel_fields[] = { REFLECT_FIELD(Vel, x, FIELD_F32), REFLECT_FIELD(Vel, y, FIELD_F32), REFLECT_FIELD(Vel, z, FIELD_F32) };
static const FieldInfo stats_fields[] = { REFLECT_FIELD(Stats, hp, FIELD_I32), REFLECT_FIELD(Stats, scale, FIELD_F32) };
static const FieldInfo tag_fields[] = { REFLECT_FIELD(Tag, unused, FIELD_BOOL, .flags = FIELD_HIDDEN) };
static const Stats stats_defaults = { .hp = 100, .scale = 1.0f };
static const TypeInfo PosType = REFLECT_TYPE(Pos, pos_fields, NULL);
static const TypeInfo VelType = REFLECT_TYPE(Vel, vel_fields, NULL);
static const TypeInfo StatsType = REFLECT_TYPE(Stats, stats_fields, &stats_defaults);
static const TypeInfo TagType = REFLECT_TYPE(Tag, tag_fields, NULL);

static World *w;
static ComponentId POS, VEL, STATS, TAG;

static void fresh(void) {
    if (w) World_Destroy(w);
    w = World_Create();
    POS = World_RegisterComponent(w, &PosType);
    VEL = World_RegisterComponent(w, &VelType);
    STATS = World_RegisterComponent(w, &StatsType);
    TAG = World_RegisterComponent(w, &TagType);
}

TEST(registration) {
    fresh();
    CHECK(POS != COMPONENT_NONE && VEL != POS && STATS != VEL);
    CHECK_EQ_INT(World_RegisterComponent(w, &PosType), POS);        // again: same id
    CHECK_EQ_INT(World_FindComponent(w, "Stats"), STATS);
    CHECK_EQ_INT(World_FindComponent(w, "Nope"), COMPONENT_NONE);
    CHECK(World_ComponentType(w, VEL) == &VelType);
    CHECK_EQ_INT(World_ComponentTypeCount(w), 4);
}

TEST(entities_and_generations) {
    fresh();
    Entity a = World_CreateEntity(w), b = World_CreateEntity(w);
    CHECK(a != ENTITY_NULL && b != ENTITY_NULL && a != b);
    CHECK(World_IsAlive(w, a));
    CHECK(!World_IsAlive(w, ENTITY_NULL));
    CHECK_EQ_INT(World_EntityCount(w), 2);
    World_Add(w, a, Pos, POS)->x = 5;
    World_DestroyEntity(w, a);
    CHECK(!World_IsAlive(w, a));
    CHECK(World_GetRaw(w, a, POS) == NULL);
    Entity c = World_CreateEntity(w);                     // reuses a's slot, new generation
    CHECK_EQ_INT(Entity_Index(c), Entity_Index(a));
    CHECK(c != a);
    CHECK(!World_IsAlive(w, a));
    CHECK(World_GetRaw(w, c, POS) == NULL);                // a's old component is gone
    CHECK(!World_Has(w, a, POS));
    World_Add(w, c, Pos, POS);
    CHECK(World_GetRaw(w, a, POS) == NULL);                // the stale handle reaches nothing
    CHECK_EQ_INT(World_EntityCount(w), 2);
}

TEST(add_get_remove_defaults) {
    fresh();
    Entity entity = World_CreateEntity(w);
    Stats *s = World_Add(w, entity, Stats, STATS);
    CHECK(s != NULL);
    CHECK_EQ_INT(s->hp, 100);                              // started from the type's defaults
    CHECK_NEAR(s->scale, 1.0, 0);
    s->hp = 7;
    CHECK(World_Add(w, entity, Stats, STATS) == s);             // adding again returns the same one
    CHECK_EQ_INT(World_Get(w, entity, Stats, STATS)->hp, 7);
    CHECK(World_Has(w, entity, STATS) && !World_Has(w, entity, POS));
    ComponentId ids[8];
    World_Add(w, entity, Pos, POS);
    CHECK_EQ_INT(World_EntityComponents(w, entity, ids, 8), 2);
    World_Remove(w, entity, STATS);
    CHECK(!World_Has(w, entity, STATS));
    CHECK_EQ_INT(World_ComponentCount(w, STATS), 0);
    CHECK(World_AddRaw(w, ENTITY_NULL, POS) == NULL);
}

TEST(packed_after_removals) {
    fresh();
    Entity entity[100];
    for (int i = 0; i < 100; i++) { entity[i] = World_CreateEntity(w); World_Add(w, entity[i], Pos, POS)->x = (float)i; }
    for (int i = 0; i < 100; i += 2) World_Remove(w, entity[i], POS);
    CHECK_EQ_INT(World_ComponentCount(w, POS), 50);
    for (int i = 1; i < 100; i += 2) CHECK_NEAR(World_Get(w, entity[i], Pos, POS)->x, i, 0);
}

TEST(queries) {
    fresh();
    for (int i = 0; i < 1000; i++) {
        Entity entity = World_CreateEntity(w);
        World_Add(w, entity, Pos, POS)->x = (float)i;
        if (i % 2 == 0) World_Add(w, entity, Vel, VEL)->x = 1;
        if (i % 3 == 0) World_Add(w, entity, Stats, STATS);
    }
    ComponentId pv[] = { POS, VEL }, pvs[] = { POS, VEL, STATS }, one[] = { STATS };
    int n = 0;
    for (Query q = World_Query(w, pv, 2); Query_Next(&q);) {
        Pos *p = q.data[0]; Vel *v = q.data[1];
        p->x += v->x;
        n++;
    }
    CHECK_EQ_INT(n, 500);
    n = 0;
    for (Query q = World_Query(w, pvs, 3); Query_Next(&q);) n++;
    CHECK_EQ_INT(n, 167);                                   // multiples of 6 below 1000
    n = 0;
    for (Query q = World_Query(w, one, 1); Query_Next(&q);) n++;
    CHECK_EQ_INT(n, 334);
    ComponentId bad[] = { POS, (ComponentId)900 };
    Query q = World_Query(w, bad, 2);
    CHECK(!Query_Next(&q));
}

TEST(removal_while_iterating) {
    fresh();
    for (int i = 0; i < 300; i++) { Entity entity = World_CreateEntity(w); World_Add(w, entity, Pos, POS)->x = (float)i; World_Add(w, entity, Vel, VEL); }
    ComponentId pv[] = { POS, VEL };
    int seen = 0;
    for (Query q = World_Query(w, pv, 2); Query_Next(&q);) {
        seen++;
        if ((int)((Pos *)q.data[0])->x % 3 == 0) World_DestroyEntity(w, q.entity);   // the current one
    }
    CHECK_EQ_INT(seen, 300);
    CHECK_EQ_INT(World_EntityCount(w), 200);
    CHECK_EQ_INT(World_ComponentCount(w, POS), 200);
}

TEST(queue_destroy_and_flush) {
    fresh();
    Entity a = World_CreateEntity(w), b = World_CreateEntity(w);
    World_QueueDestroy(w, a);
    World_QueueDestroy(w, a);                                // twice is harmless
    CHECK(World_IsAlive(w, a));
    World_Flush(w);
    CHECK(!World_IsAlive(w, a) && World_IsAlive(w, b));
}

TEST(clone_and_clear) {
    fresh();
    Entity entity = World_CreateEntity(w);
    World_Add(w, entity, Stats, STATS)->hp = 42;
    World *c = World_Clone(w);
    CHECK(c != NULL);
    CHECK(World_IsAlive(c, entity));
    CHECK_EQ_INT(World_Get(c, entity, Stats, STATS)->hp, 42);
    World_Get(c, entity, Stats, STATS)->hp = 1;                   // the clone is separate
    CHECK_EQ_INT(World_Get(w, entity, Stats, STATS)->hp, 42);
    Entity f = World_CreateEntity(c);
    CHECK(World_IsAlive(c, f) && !World_IsAlive(w, f));
    World_Destroy(c);

    World_Clear(w);
    CHECK_EQ_INT(World_EntityCount(w), 0);
    CHECK(!World_IsAlive(w, entity));
    CHECK_EQ_INT(World_ComponentTypeCount(w), 4);
    Entity g = World_CreateEntity(w);
    CHECK(g != entity);                                           // old handles stay dead
    CHECK(World_Get(w, g, Stats, STATS) == NULL);
}

TEST(slots_listing) {
    fresh();
    Entity entity[10];
    for (int i = 0; i < 10; i++) entity[i] = World_CreateEntity(w);
    World_DestroyEntity(w, entity[3]);
    int live = 0;
    for (uint32_t s = 0; s < World_SlotCount(w); s++) if (World_EntityInSlot(w, s)) live++;
    CHECK_EQ_INT(live, 9);
}

static void move_one(Entity entity, void **data, void *user, int thread) {
    (void)entity; (void)user; (void)thread;
    Pos *p = data[0]; const Vel *v = data[1];
    p->x += v->x;
}

TEST(parallel_query) {
    fresh();
    const int N = 200000;
    for (int i = 0; i < N; i++) {
        Entity entity = World_CreateEntity(w);
        World_Add(w, entity, Pos, POS);
        World_Add(w, entity, Vel, VEL)->x = 2;
    }
    ComponentId pv[] = { POS, VEL };
    World_QueryParallel(w, pv, 2, move_one, NULL);
    double sum = 0;
    for (Query q = World_Query(w, pv, 2); Query_Next(&q);) sum += ((Pos *)q.data[0])->x;
    CHECK_NEAR(sum, 2.0 * N, 0.5);
}

TEST(many_entities) {
    fresh();
    const int N = 1000000;
    for (int i = 0; i < N; i++) { Entity entity = World_CreateEntity(w); if (i % 7 == 0) World_Add(w, entity, Tag, TAG); }
    CHECK_EQ_INT(World_EntityCount(w), N);
    CHECK_EQ_INT(World_ComponentCount(w, TAG), (N + 6) / 7);
}

TEST(create_at_brings_handles_back) {
    fresh();
    Entity a = World_CreateEntity(w), b = World_CreateEntity(w);
    World_DestroyEntity(w, a);
    CHECK(!World_CreateEntityAt(w, b));                   // b's slot is taken
    CHECK(World_CreateEntityAt(w, a));                    // undo of a's delete
    CHECK(World_IsAlive(w, a));
    CHECK(World_GetRaw(w, a, POS) == NULL);
    CHECK_EQ_INT(World_EntityCount(w), 2);
    Entity c = World_CreateEntity(w);                     // a's slot is no longer free
    CHECK(c != a && Entity_Index(c) != Entity_Index(a));
    // A slot past the end (undo of creates, then redo of a later one): the gap becomes free
    Entity far = (Entity)((3u << ENTITY_INDEX_BITS) | (Entity_Index(c) + 3));
    CHECK(World_CreateEntityAt(w, far));
    CHECK(World_IsAlive(w, far));
    CHECK_EQ_INT(World_EntityCount(w), 4);
    Entity d = World_CreateEntity(w), e = World_CreateEntity(w);
    CHECK(Entity_Index(d) > Entity_Index(c) && Entity_Index(d) < Entity_Index(far));
    CHECK(Entity_Index(e) > Entity_Index(c) && Entity_Index(e) < Entity_Index(far));
    World_DestroyEntity(w, far);
    CHECK(!World_IsAlive(w, far));
    CHECK(!World_CreateEntityAt(w, ENTITY_NULL));
}

TEST(parking) {
    fresh();
    enum { N = 50 };
    Entity e[N];
    for (int i = 0; i < N; i++) {
        e[i] = World_CreateEntity(w);
        *World_Add(w, e[i], Pos, POS) = (Pos){ (float)i, 1, 2 };
        if (i % 2) World_Add(w, e[i], Stats, STATS)->hp = i;
    }
    Entity out[N], order[N];
    int n = 0, seen = 0;
    for (Query q = World_Query(w, &POS, 1); Query_Next(&q);) if (Entity_Index(q.entity) > 10) order[seen++] = q.entity;
    for (int i = 0; i < N; i++) if (Entity_Index(e[i]) > 10) out[n++] = e[i];
    out[n++] = out[0];                                              // twice: counted once
    World_QueueDestroy(w, out[3]);                                  // was about to go: goes
    Entity gone = out[3];
    seen--;                                                         // (loops run backwards: the last one, seen first, takes its place)
    Entity last = order[0];
    for (int i = 0; i < seen; i++) order[i] = order[i + 1] == gone ? last : order[i + 1];
    WorldPark *park = World_Park(w, out, n);
    int count = 0;
    CHECK(park && World_ParkedEntities(park, &count) && count == n - 2);
    CHECK_EQ_INT(World_EntityCount(w), 10);
    CHECK(!World_IsAlive(w, out[0]) && World_IsParked(w, out[0]) && !World_IsParked(w, e[0]) && !World_IsParked(w, gone) && !World_IsParked(w, ENTITY_NULL));
    CHECK(World_GetRaw(w, out[0], POS) == NULL);
    CHECK(!World_CreateEntityAt(w, out[0]));
    for (int i = 0; i < 200; i++) {                                 // none of the new ones gets a parked handle or slot
        Entity x = World_CreateEntity(w);
        World_AddRaw(w, x, POS);
        CHECK(!World_IsParked(w, x));
        for (int k = 0; k < n; k++) CHECK(out[k] == gone || Entity_Index(x) != Entity_Index(out[k]));
        World_DestroyEntity(w, x);
    }
    CHECK(World_Unpark(w, park));
    CHECK_EQ_INT(World_EntityCount(w), N - 1);
    for (int i = 0; i < N; i++) {
        if (e[i] == gone) continue;
        CHECK(World_IsAlive(w, e[i]) && !World_IsParked(w, e[i]));
        CHECK_NEAR(World_Get(w, e[i], Pos, POS)->x, i, 0);
        CHECK(World_Has(w, e[i], STATS) == (i % 2 == 1) && (i % 2 == 0 || World_Get(w, e[i], Stats, STATS)->hp == i));
    }
    int at = 0;                                                     // loops see them in the same order
    for (Query q = World_Query(w, &POS, 1); Query_Next(&q);) {
        if (Entity_Index(q.entity) <= 10) continue;
        CHECK(at < seen && order[at++] == q.entity);
    }
    // Forgotten: the handle is never alive again, its slot is used again
    park = World_Park(w, &e[20], 1);
    World_DropPark(w, park);
    CHECK(!World_IsParked(w, e[20]) && !World_IsAlive(w, e[20]));
    Entity next = World_CreateEntity(w);
    CHECK(Entity_Index(next) == Entity_Index(e[20]) && next != e[20]);
    // A type that changed meanwhile, and a world that was cleared
    static const FieldInfo more_fields[] = { REFLECT_FIELD(MoreStats, extra, FIELD_I32), REFLECT_FIELD(MoreStats, scale, FIELD_F32), REFLECT_FIELD(MoreStats, hp, FIELD_I32) };
    static const TypeInfo more = REFLECT_NAMED_TYPE(MoreStats, "Stats", more_fields, NULL);
    park = World_Park(w, &e[21], 1);
    CHECK(World_RetypeComponent(w, STATS, &more));
    CHECK(World_Unpark(w, park));
    CHECK_EQ_INT(((MoreStats *)World_GetRaw(w, e[21], STATS))->hp, 21);
    park = World_Park(w, &e[22], 1);
    World_Clear(w);
    CHECK(!World_Unpark(w, park) && World_EntityCount(w) == 0);
    for (int i = 0; i < N * 5; i++) CHECK(World_CreateEntity(w) != e[22]);
}

// ---------- Change stamps and events ----------

TEST(change_scan_sees_adds_and_writes) {
    fresh();
    Entity a = World_CreateEntity(w), b = World_CreateEntity(w), c = World_CreateEntity(w);
    World_Add(w, a, Pos, POS); World_Add(w, b, Pos, POS); World_Add(w, c, Pos, POS);
    uint32_t last = 0;
    uint32_t since = World_ChangeScan(w, &last);
    int seen = 0;
    for (Query q = World_QueryChanged(w, &POS, 1, 0, since); Query_Next(&q); ) seen++;
    CHECK_EQ_INT(seen, 3);                                  // the first scan sees everything
    since = World_ChangeScan(w, &last);
    seen = 0;
    for (Query q = World_QueryChanged(w, &POS, 1, 0, since); Query_Next(&q); ) seen++;
    CHECK_EQ_INT(seen, 0);                                  // nothing new
    World_Get(w, b, Pos, POS)->x = 4;
    World_Touch(w, b, POS);
    Entity d = World_CreateEntity(w);
    World_Add(w, d, Pos, POS);
    since = World_ChangeScan(w, &last);
    Entity found[4]; seen = 0;
    for (Query q = World_QueryChanged(w, &POS, 1, 0, since); Query_Next(&q); ) if (seen < 4) found[seen++] = q.entity;
    CHECK_EQ_INT(seen, 2);                                  // b was written, d was added
    CHECK((found[0] == b && found[1] == d) || (found[0] == d && found[1] == b));
    seen = 0;
    for (Query q = World_QueryAdded(w, &POS, 1, 0, since); Query_Next(&q); ) { seen++; CHECK(q.entity == d); }
    CHECK_EQ_INT(seen, 1);                                  // added: only d
    CHECK(World_AddedSince(w, d, POS, since - 1));
}

TEST(two_scanners_stay_independent) {
    fresh();
    Entity a = World_CreateEntity(w);
    World_Add(w, a, Pos, POS);
    uint32_t l1 = 0, l2 = 0;
    World_ChangeScan(w, &l1);
    World_ChangeScan(w, &l2);
    World_Touch(w, a, POS);
    uint32_t s1 = World_ChangeScan(w, &l1);                 // sees the write
    World_Touch(w, a, POS);
    uint32_t s2 = World_ChangeScan(w, &l2);                 // sees both (one entity)
    CHECK(World_ChangedSince(w, a, POS, s1));
    CHECK(World_ChangedSince(w, a, POS, s2));
    s1 = World_ChangeScan(w, &l1);                          // the second write came after l1's last scan began
    CHECK(World_ChangedSince(w, a, POS, s1));
    s1 = World_ChangeScan(w, &l1);
    CHECK(!World_ChangedSince(w, a, POS, s1));
    CHECK(!World_ChangedSince(w, ENTITY_NULL, POS, 0));
}

TEST(stamps_follow_swapped_removals) {
    fresh();
    Entity e[4];
    for (int i = 0; i < 4; i++) { e[i] = World_CreateEntity(w); World_Add(w, e[i], Pos, POS); }
    uint32_t last = 0;
    World_ChangeScan(w, &last);
    uint32_t since = World_ChangeScan(w, &last);
    World_Touch(w, e[3], POS);                              // the last one is written...
    World_Remove(w, e[0], POS);                             // ...then swapped into the hole
    CHECK(World_ChangedSince(w, e[3], POS, since));
    CHECK(!World_ChangedSince(w, e[1], POS, since));
    CHECK(!World_ChangedSince(w, e[2], POS, since));
    World *copy = World_Clone(w);
    CHECK(World_ChangedSince(copy, e[3], POS, since));      // a clone keeps the stamps
    CHECK(!World_ChangedSince(copy, e[1], POS, since));
    World_Destroy(copy);
}

static int added_n, removed_n, set_n, any_n;
static Entity last_event_entity;
static float seen_x_on_remove;
static void on_event(World *world, Entity e, ComponentId c, WorldEvent ev, void *user) {
    (void)user;
    last_event_entity = e;
    any_n++;
    if (ev == WORLD_ON_ADD) added_n++;
    if (ev == WORLD_ON_SET) set_n++;
    if (ev == WORLD_ON_REMOVE) { removed_n++; const Pos *p = World_GetRaw(world, e, c); seen_x_on_remove = p ? p->x : -1; }
}

TEST(observers_add_set_remove) {
    fresh();
    added_n = removed_n = set_n = any_n = 0;
    int add_obs = World_Observe(w, POS, WORLD_ON_ADD, on_event, NULL);
    int rem_obs = World_Observe(w, POS, WORLD_ON_REMOVE, on_event, NULL);
    int set_obs = World_Observe(w, POS, WORLD_ON_SET, on_event, NULL);
    CHECK(add_obs && rem_obs && set_obs && add_obs != rem_obs);
    Entity a = World_CreateEntity(w);
    World_Add(w, a, Pos, POS);
    World_Add(w, a, Pos, POS);                              // already there: no event
    World_Add(w, a, Vel, VEL);                              // another type: not heard
    CHECK_EQ_INT(added_n, 1);
    World_Get(w, a, Pos, POS)->x = 7;
    World_Touch(w, a, POS);                                 // a stamp only
    CHECK_EQ_INT(set_n, 0);
    World_Modified(w, a, POS);
    CHECK_EQ_INT(set_n, 1);
    World_Modified(w, a, TAG);                              // not on the entity: nothing
    CHECK_EQ_INT(set_n, 1);
    World_Remove(w, a, POS);
    CHECK_EQ_INT(removed_n, 1);
    CHECK(seen_x_on_remove == 7);                           // still readable when it is announced
    World_Remove(w, a, POS);                                // gone already: no event
    CHECK_EQ_INT(removed_n, 1);
    World_Add(w, a, Pos, POS);
    World_DestroyEntity(w, a);                              // destroying announces every removed component
    CHECK_EQ_INT(removed_n, 2);
    World_Unobserve(w, add_obs);
    Entity b = World_CreateEntity(w);
    World_Add(w, b, Pos, POS);
    CHECK_EQ_INT(added_n, 2);                               // (the second add was before the unobserve)
    CHECK(last_event_entity == a || last_event_entity == b);
}

static int wild_n;
static void count_wild(World *world, Entity e, ComponentId c, WorldEvent ev, void *user) { (void)world; (void)e; (void)c; (void)ev; (void)user; wild_n++; }
static int self_id;
static void remove_self(World *world, Entity e, ComponentId c, WorldEvent ev, void *user) {
    (void)e; (void)c; (void)ev; (void)user;
    World_Unobserve(world, self_id);
    wild_n += 100;
}
static void adds_a_tag(World *world, Entity e, ComponentId c, WorldEvent ev, void *user) {
    (void)c; (void)ev; (void)user;
    World_Add(world, e, Tag, TAG);                          // an observer may change components
}

TEST(observers_wildcard_and_reentrancy) {
    fresh();
    wild_n = 0;
    World_Observe(w, COMPONENT_NONE, WORLD_ON_ADD, count_wild, NULL);
    Entity a = World_CreateEntity(w);
    World_Add(w, a, Pos, POS);
    World_Add(w, a, Vel, VEL);
    CHECK_EQ_INT(wild_n, 2);                                // any component
    self_id = World_Observe(w, COMPONENT_NONE, WORLD_ON_ADD, remove_self, NULL);
    World_Add(w, a, Stats, STATS);
    CHECK_EQ_INT(wild_n, 103);                              // the wildcard and the self-remover both ran once
    World_Add(w, a, Tag, TAG);
    CHECK_EQ_INT(wild_n, 104);                              // the self-remover is gone
    Entity b = World_CreateEntity(w);
    World_Observe(w, POS, WORLD_ON_ADD, adds_a_tag, NULL);
    World_Add(w, b, Pos, POS);
    CHECK(World_Has(w, b, TAG));
    CHECK(World_Observe(w, POS, WORLD_ON_ADD, NULL, NULL) == 0);
}

int main(void) {
    RUN(registration);
    RUN(parking);
    RUN(entities_and_generations);
    RUN(create_at_brings_handles_back);
    RUN(add_get_remove_defaults);
    RUN(packed_after_removals);
    RUN(queries);
    RUN(removal_while_iterating);
    RUN(queue_destroy_and_flush);
    RUN(clone_and_clear);
    RUN(slots_listing);
    RUN(parallel_query);
    Jobs_Init(0);
    RUN(parallel_query);                                     // again, on every core
    Jobs_Shutdown();
    RUN(many_entities);
    RUN(change_scan_sees_adds_and_writes);
    RUN(two_scanners_stay_independent);
    RUN(stamps_follow_swapped_removals);
    RUN(observers_add_set_remove);
    RUN(observers_wildcard_and_reentrancy);
    World_Destroy(w);
    return TEST_RESULT();
}
