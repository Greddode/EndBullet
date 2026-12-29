// Navigation: baking from colliders, paths, files, and the agent system. Runs without a window.
#include <stdatomic.h>
#include "test.h"
#include "engine/navmesh.h"
#include "engine/physics.h"
#include "engine/character.h"
#include "engine/scene.h"
#include "engine/jobs.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct { World *w; PhysicsWorld *p; PhysicsIds ids; } Rig;

static Entity add_box(Rig *r, Vector3 pos, Vector3 half, uint32_t layer) {
    Entity entity = Scene_Create(r->w, "box", ENTITY_NULL);
    CTransform *t = World_GetRaw(r->w, entity, World_FindComponent(r->w, "Transform"));
    t->position = pos;
    CCollider *c = World_AddRaw(r->w, entity, r->ids.collider);
    *c = (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = half, .layer = layer, .mask = PHYS_LAYER_ALL };
    return entity;
}

// A 20 x 20 m floor with its top at y = 0
static Rig make(void) {
    Rig r = { .w = World_Create() };
    r.p = Physics_Create(r.w);
    r.ids = Physics_Register(r.w);
    add_box(&r, (Vector3){ 0, -0.5f, 0 }, (Vector3){ 10, 0.5f, 10 }, 1);
    return r;
}

static NavigationMesh *bake(Rig *r, uint32_t mask) {
    Scene_UpdateTransforms(r->w);
    Physics_Sync(r->p);
    NavigationBakeSettings s = NavBakeSettings_Default();
    s.min = (Vector3){ -10, -2, -10 };
    s.max = (Vector3){ 10, 5, 10 };
    s.mask = mask;
    return NavigationMesh_Bake(r->p, &s);
}

static float path_length(const Vector3 *p, int n) {
    float len = 0;
    for (int i = 1; i < n; i++) len += hypotf(p[i].x - p[i - 1].x, p[i].z - p[i - 1].z);
    return len;
}

TEST(open_floor) {
    Rig r = make();
    NavigationMesh *navigation_mesh = bake(&r, PHYS_LAYER_ALL);
    CHECK(navigation_mesh != NULL);
    if (!navigation_mesh) return;
    CHECK(NavigationMesh_SpanCount(navigation_mesh) > 1000);                  // 40 x 40 cells, less the border the agent cannot stand on
    CHECK(NavigationMesh_LinkCount(navigation_mesh) > NavigationMesh_SpanCount(navigation_mesh) * 6);
    Vector3 pts[64];
    int n = NavigationMesh_FindPath(navigation_mesh, (Vector3){ -8, 0, -8 }, (Vector3){ 8, 0, 5 }, false, pts, 64);
    CHECK_EQ_INT(n, 2);                                   // straightened to one segment
    CHECK_NEAR(pts[n - 1].x, 8, 0.5);
    CHECK_NEAR(pts[n - 1].y, 0, 0.05);
    CHECK(NavigationMesh_Walkable(navigation_mesh, (Vector3){ -8, 0, -8 }, (Vector3){ 8, 0, 5 }));
    Vector3 q;
    CHECK(NavigationMesh_Nearest(navigation_mesh, (Vector3){ 3, 0.8f, 3 }, 0, &q));
    CHECK_NEAR(q.y, 0, 0.05);
    CHECK(!NavigationMesh_Nearest(navigation_mesh, (Vector3){ 50, 0, 50 }, 0, &q));      // off the map
    NavigationMesh_Free(navigation_mesh);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}

TEST(walls_and_gaps) {
    Rig r = make();
    // A wall across the middle with a gap near x = +8
    add_box(&r, (Vector3){ -1, 1, 0 }, (Vector3){ 8.5f, 1, 0.3f }, 1);
    NavigationMesh *navigation_mesh = bake(&r, PHYS_LAYER_ALL);
    CHECK(navigation_mesh != NULL);
    if (!navigation_mesh) return;
    Vector3 a = { -5, 0, -5 }, b = { -5, 0, 5 }, pts[64];
    CHECK(!NavigationMesh_Walkable(navigation_mesh, a, b));
    int n = NavigationMesh_FindPath(navigation_mesh, a, b, false, pts, 64);
    CHECK(n >= 3);
    CHECK(path_length(pts, n) > 20);                      // around by the gap, not the 10 m through the wall
    for (int i = 1; i < n; i++) CHECK(NavigationMesh_Walkable(navigation_mesh, pts[i - 1], pts[i]));
    NavigationMesh_Free(navigation_mesh);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}

TEST(closed_off_and_partial) {
    Rig r = make();
    add_box(&r, (Vector3){ 0, 1, 0 }, (Vector3){ 10, 1, 0.3f }, 1);       // a wall from edge to edge
    NavigationMesh *navigation_mesh = bake(&r, PHYS_LAYER_ALL);
    CHECK(navigation_mesh != NULL);
    if (!navigation_mesh) return;
    Vector3 a = { 0, 0, -6 }, b = { 0, 0, 6 }, pts[64];
    CHECK_EQ_INT(NavigationMesh_FindPath(navigation_mesh, a, b, false, pts, 64), 0);
    int n = NavigationMesh_FindPath(navigation_mesh, a, b, true, pts, 64);    // as close as it gets: this side of the wall
    CHECK(n >= 1);
    CHECK(pts[n - 1].z < -0.3f && pts[n - 1].z > -1.8f);
    NavigationMesh_Free(navigation_mesh);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}

TEST(inside_an_obstacle) {
    Rig r = make();
    NavigationMesh *navigation_mesh = bake(&r, PHYS_LAYER_ALL);
    CHECK(navigation_mesh != NULL);
    if (!navigation_mesh) return;
    NavBlock b = { .shape = NAV_BLOCK_BOX, .center = { 0, 1, 0 }, .rotation = { 0, 0, 0, 1 }, .half = { 3, 1, 3 } };
    NavigationMesh_Block(navigation_mesh, &b);
    Vector3 pts[64], out = { 8, 0, 0 }, in = { 0, 0, 0 };
    CHECK_EQ_INT(NavigationMesh_FindPath(navigation_mesh, out, in, false, pts, 64), 0);        // the middle of a building: no way in
    int n = NavigationMesh_FindPath(navigation_mesh, out, in, true, pts, 64);                   // but as near as it gets
    CHECK(n >= 1 && hypotf(pts[n - 1].x, pts[n - 1].z) > 2.9f);      // at the building's edge, not inside it
    n = NavigationMesh_FindPath(navigation_mesh, in, out, false, pts, 64);                      // caught inside one: out through it
    CHECK(n >= 1);
    if (n >= 1) CHECK_NEAR(pts[n - 1].x, 8, 0.6);
    NavigationMesh_Free(navigation_mesh);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}

TEST(steps_slopes_and_ceilings) {
    Rig r = make();
    add_box(&r, (Vector3){ -6, 0.15f, 0 }, (Vector3){ 1, 0.15f, 1 }, 1);   // a 0.3 m step: walkable
    add_box(&r, (Vector3){ 6, 0.5f, 0 }, (Vector3){ 1, 0.5f, 1 }, 1);      // a 1 m block: its top is not reachable
    add_box(&r, (Vector3){ 0, 1.5f, 6 }, (Vector3){ 2, 0.1f, 2 }, 1);      // a low ceiling (1.4 m up): under it is too low
    NavigationMesh *navigation_mesh = bake(&r, PHYS_LAYER_ALL);
    CHECK(navigation_mesh != NULL);
    if (!navigation_mesh) return;
    Vector3 q, pts_unused[4];
    CHECK(NavigationMesh_Nearest(navigation_mesh, (Vector3){ -6, 0.3f, 0 }, 0.6f, &q));        // on top of the step
    CHECK_NEAR(q.y, 0.3, 0.05);
    CHECK_EQ_INT(NavigationMesh_FindPath(navigation_mesh, (Vector3){ -9, 0, 3 }, (Vector3){ 6, 1.0f, 0 }, false, pts_unused, 4), 0);   // its top is an island
    CHECK(!NavigationMesh_Nearest(navigation_mesh, (Vector3){ 0, 0, 6 }, 0.6f, &q));           // not under the low ceiling
    Vector3 pts[64];
    CHECK(NavigationMesh_FindPath(navigation_mesh, (Vector3){ -9, 0, 0 }, (Vector3){ -6, 0.3f, 0 }, false, pts, 64) > 0);
    CHECK_NEAR(pts[1].y > 0 ? pts[1].y : 0.3, 0.3, 0.05);
    NavigationMesh_Free(navigation_mesh);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}

TEST(layers_are_left_out) {
    Rig r = make();
    add_box(&r, (Vector3){ 0, 1, 0 }, (Vector3){ 10, 1, 0.3f }, 2);       // a full wall, but on layer 2 (a character)
    NavigationMesh *all = bake(&r, PHYS_LAYER_ALL), *only1 = bake(&r, 1u);
    CHECK(all && only1);
    if (all && only1) {
        Vector3 pts[8];
        CHECK_EQ_INT(NavigationMesh_FindPath(all, (Vector3){ 0, 0, -6 }, (Vector3){ 0, 0, 6 }, false, pts, 8), 0);
        CHECK(NavigationMesh_FindPath(only1, (Vector3){ 0, 0, -6 }, (Vector3){ 0, 0, 6 }, false, pts, 8) > 0);
    }
    NavigationMesh_Free(all);
    NavigationMesh_Free(only1);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}

TEST(file_round_trip) {
    Rig r = make();
    add_box(&r, (Vector3){ -1, 1, 0 }, (Vector3){ 8.5f, 1, 0.3f }, 1);
    NavigationMesh *navigation_mesh = bake(&r, PHYS_LAYER_ALL);
    CHECK(navigation_mesh != NULL);
    if (!navigation_mesh) return;
    char path[256];
    snprintf(path, sizeof path, "%s/eb_test_nav.navmesh", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    CHECK(NavigationMesh_Save(navigation_mesh, path));
    NavigationMesh *back = NavigationMesh_Load(path);
    CHECK(back != NULL);
    if (back) {
        CHECK_EQ_INT(NavigationMesh_SpanCount(back), NavigationMesh_SpanCount(navigation_mesh));
        CHECK_EQ_INT(NavigationMesh_LinkCount(back), NavigationMesh_LinkCount(navigation_mesh));
        Vector3 p1[64], p2[64];
        int n1 = NavigationMesh_FindPath(navigation_mesh, (Vector3){ -5, 0, -5 }, (Vector3){ -5, 0, 5 }, false, p1, 64);
        int n2 = NavigationMesh_FindPath(back, (Vector3){ -5, 0, -5 }, (Vector3){ -5, 0, 5 }, false, p2, 64);
        CHECK(n1 > 0 && n1 == n2);
        NavigationMesh_Free(back);
    }
    remove(path);
    CHECK(NavigationMesh_Load(path) == NULL);                      // gone
    NavigationMesh_Free(navigation_mesh);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}

TEST(agent_walks_the_path) {
    Rig r = make();
    add_box(&r, (Vector3){ -1, 1, 0 }, (Vector3){ 8.5f, 1, 0.3f }, 1);
    NavigationMesh *navigation_mesh = bake(&r, PHYS_LAYER_ALL);
    CHECK(navigation_mesh != NULL);
    if (!navigation_mesh) return;
    Navigation_SetActive(navigation_mesh);
    Entity entity = Scene_Create(r.w, "agent", ENTITY_NULL);
    CTransform *t = World_GetRaw(r.w, entity, World_FindComponent(r.w, "Transform"));
    t->position = (Vector3){ -5, 0, -5 };
    CNavAgent *a = World_AddRaw(r.w, entity, World_FindComponent(r.w, "NavAgent"));
    *a = CNavAgentType.defaults ? *(const CNavAgent *)CNavAgentType.defaults : *a;
    a->speed = 6;
    CHECK(Navigation_SetTarget(r.w, entity, (Vector3){ -5, 0, 5 }));
    CHECK_EQ_INT(Navigation_State(r.w, entity), NAV_MOVING);
    float max_x = -99;
    for (int i = 0; i < 60 * 20 && Navigation_State(r.w, entity) == NAV_MOVING; i++) {
        Navigation_Update(r.w, 1.0f / 60, NULL);
        if (t->position.x > max_x) max_x = t->position.x;
        CHECK(!(fabsf(t->position.z) < 0.2f && t->position.x < 6.9f));   // never through the wall
    }
    CHECK_EQ_INT(Navigation_State(r.w, entity), NAV_ARRIVED);
    CHECK(max_x > 6.5f);                                    // went round by the gap
    CHECK_NEAR(t->position.z, 5, 0.3);
    CHECK_NEAR(t->position.y, 0, 0.1);
    // A target off the map fails
    CHECK(Navigation_SetTarget(r.w, entity, (Vector3){ 80, 0, 80 }));
    Navigation_Update(r.w, 1.0f / 60, NULL);
    CHECK_EQ_INT(Navigation_State(r.w, entity), NAV_FAILED);
    Navigation_Stop(r.w, entity);
    CHECK_EQ_INT(Navigation_State(r.w, entity), NAV_IDLE);
    Navigation_SetActive(NULL);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}

TEST(agent_steers_a_character_controller) {
    Rig r = make();
    add_box(&r, (Vector3){ -1, 1, 0 }, (Vector3){ 8.5f, 1, 0.3f }, 1);
    NavigationMesh *navigation_mesh = bake(&r, PHYS_LAYER_ALL);
    CHECK(navigation_mesh != NULL);
    if (!navigation_mesh) return;
    Navigation_SetActive(navigation_mesh);
    Entity entity = Scene_Create(r.w, "npc", ENTITY_NULL);
    CTransform *t = World_GetRaw(r.w, entity, World_FindComponent(r.w, "Transform"));
    t->position = (Vector3){ -5, 0.05f, -5 };
    CCharacter *cc = World_AddRaw(r.w, entity, World_FindComponent(r.w, "CharacterController"));
    *cc = *(const CCharacter *)CCharacterType.defaults;
    cc->player_input = false;
    CNavAgent *a = World_AddRaw(r.w, entity, World_FindComponent(r.w, "NavAgent"));
    *a = *(const CNavAgent *)CNavAgentType.defaults;
    a->speed = 4;
    CHECK(Navigation_SetTarget(r.w, entity, (Vector3){ -5, 0, 5 }));
    for (int i = 0; i < 60 * 30 && Navigation_State(r.w, entity) == NAV_MOVING; i++) {
        Navigation_Update(r.w, 1.0f / 60, NULL);
        Character_Update(r.w, r.p, 1.0f / 60);
        Scene_UpdateTransforms(r.w);
        Physics_Sync(r.p);
        CHECK(!(fabsf(t->position.z) < 0.25f && t->position.x < 6.5f));    // the controller never goes through the wall
    }
    CHECK_EQ_INT(Navigation_State(r.w, entity), NAV_ARRIVED);
    CHECK_NEAR(t->position.z, 5, 0.5);
    CHECK_NEAR(cc->move.x, 0, 1e-6);                       // stopped steering on arrival
    Navigation_SetActive(NULL);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}

typedef struct { const NavigationMesh *m; atomic_int ok; } ParallelPaths;
static void parallel_paths(void *user, int begin, int end, int thread) {
    ParallelPaths *pp = user; (void)thread;
    for (int i = begin; i < end; i++) {
        Vector3 pts[16];
        float z = -9 + (float)(i % 18);
        int n = NavigationMesh_FindPath(pp->m, (Vector3){ -9, 0, z }, (Vector3){ 9, 0, -z }, false, pts, 16);
        if (n < 2 || fabsf(pts[n - 1].x - 9) > 0.6f || fabsf(pts[n - 1].z + z) > 0.6f) atomic_store(&pp->ok, 0);
    }
}

TEST(paths_can_be_searched_on_job_threads) {
    Rig r = make();
    NavigationMesh *navigation_mesh = bake(&r, PHYS_LAYER_ALL);
    CHECK(navigation_mesh != NULL);
    if (!navigation_mesh) return;
    Jobs_Init(3);
    ParallelPaths pp = { navigation_mesh, 1 };
    Jobs_ParallelFor(400, 4, parallel_paths, &pp);
    CHECK(atomic_load(&pp.ok));
    Jobs_Shutdown();
    NavigationMesh_Free(navigation_mesh);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}

// 1,000 agents in 40 squads cross a 40 x 40 m field in two streams
TEST(obstacles_come_and_go_one_at_a_time) {
    Rig r = make();
    NavigationMesh *m = bake(&r, PHYS_LAYER_ALL);
    CHECK(m != NULL);
    if (!m) return;
    NavBlock a = { .shape = NAV_BLOCK_BOX, .center = { -3, 0.5f, 0 }, .rotation = { 0, 0, 0, 1 }, .half = { 1, 1, 1 } };
    NavBlock b = { .shape = NAV_BLOCK_BOX, .center = { -2.5f, 0.5f, 0 }, .rotation = { 0, 0, 0, 1 }, .half = { 1, 1, 1 } };      // overlaps a
    NavBlock far_away = { .shape = NAV_BLOCK_BOX, .center = { 6, 0.5f, 6 }, .rotation = { 0, 0, 0, 1 }, .half = { 1, 1, 1 } };
    NavBlock list[3] = { a, b, far_away };
    uint64_t keys[3] = { 1, 2, 3 };
    uint32_t v0 = NavigationMesh_BlockVersion(m);
    CHECK_EQ_INT(NavigationMesh_SetBlocks(m, list, keys, 3), 3);
    CHECK(NavigationMesh_BlockVersion(m) != v0);
    CHECK(NavigationMesh_IsBlocked(m, (Vector3){ -3, 0, 0 }));
    CHECK_EQ_INT(NavigationMesh_SetBlocks(m, list, keys, 3), 0);                           // nothing changed, nothing touched
    uint32_t v1 = NavigationMesh_BlockVersion(m);
    uint64_t keys2[2] = { 2, 3 };
    NavBlock list2[2] = { b, far_away };
    CHECK_EQ_INT(NavigationMesh_SetBlocks(m, list2, keys2, 2), 1);                         // a left; the cells b also holds stay blocked
    CHECK(NavigationMesh_IsBlocked(m, (Vector3){ -2.5f, 0, 0 }));
    CHECK(!NavigationMesh_IsBlocked(m, (Vector3){ -4.2f, 0, 0 }));
    CHECK(NavigationMesh_BlockVersion(m) != v1);
    // A path across the map is only told to look again when the change was near it
    Vector3 way[1] = { { 8, 0, -8 } };
    uint32_t v2 = NavigationMesh_BlockVersion(m);
    NavBlock near_way = { .shape = NAV_BLOCK_BOX, .center = { 0, 0.5f, -8 }, .rotation = { 0, 0, 0, 1 }, .half = { 1, 1, 1 } };
    NavBlock list3[3] = { b, far_away, near_way };
    uint64_t keys3[3] = { 2, 3, 4 };
    CHECK_EQ_INT(NavigationMesh_SetBlocks(m, list3, keys3, 3), 1);
    CHECK(NavigationMesh_ChangedAlong(m, v2, (Vector3){ -8, 0, -8 }, way, 1));            // it stands on the way
    CHECK(!NavigationMesh_ChangedAlong(m, v2, (Vector3){ -8, 0, 8 }, (Vector3[]){ { 8, 0, 8 } }, 1));   // the other side of the map
    CHECK(!NavigationMesh_ChangedAlong(m, NavigationMesh_BlockVersion(m), (Vector3){ -8, 0, -8 }, way, 1));
    CHECK_EQ_INT(NavigationMesh_SetBlocks(m, NULL, NULL, 0), 3);
    CHECK_EQ_INT(NavigationMesh_BlockedCount(m), 0);
    NavigationMesh_Free(m);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}

TEST(squads_cross_without_overlapping) {
    Rig r = { .w = World_Create() };
    r.p = Physics_Create(r.w);
    r.ids = Physics_Register(r.w);
    add_box(&r, (Vector3){ 0, -0.5f, 0 }, (Vector3){ 22, 0.5f, 22 }, 1);
    add_box(&r, (Vector3){ 0, 1, 0 }, (Vector3){ 1.5f, 1, 1.5f }, 1);             // a pillar in the middle
    Scene_UpdateTransforms(r.w);
    Physics_Sync(r.p);
    NavigationBakeSettings bs = NavBakeSettings_Default();
    bs.min = (Vector3){ -22, -2, -22 }; bs.max = (Vector3){ 22, 5, 22 };
    NavigationMesh *navigation_mesh = NavigationMesh_Bake(r.p, &bs);
    CHECK(navigation_mesh != NULL);
    if (!navigation_mesh) return;
    Navigation_SetActive(navigation_mesh);
    ComponentId nav_id = World_FindComponent(r.w, "NavAgent"), tid = World_FindComponent(r.w, "Transform");
    enum { SQUADS = 40, PER = 25, N = SQUADS * PER };
    static Entity ents[N];
    for (int sq = 0; sq < SQUADS; sq++) {
        bool left = sq % 2 == 0;
        float row = -19.0f + (float)(sq / 2) * 2.0f;
        for (int k = 0; k < PER; k++) {
            Entity e = Scene_Create(r.w, "u", ENTITY_NULL);
            CTransform *t = World_GetRaw(r.w, e, tid);
            t->position = (Vector3){ (left ? -19.5f : 19.5f) + (left ? 1 : -1) * (float)(k % 5) * 0.7f, 0, row + (float)(k / 5) * 0.34f };
            CNavAgent *a = World_AddRaw(r.w, e, nav_id);
            *a = *(const CNavAgent *)CNavAgentType.defaults;
            a->speed = 4; a->group = sq + 1; a->radius = 0.15f; a->stopping_distance = 0.3f;
            a->slot = (Vector2){ (float)(k % 5 - 2) * 0.5f, (float)(k / 5) * -0.5f };
            ents[sq * PER + k] = e;
        }
    }
    Scene_UpdateTransforms(r.w);
    for (int sq = 0; sq < SQUADS; sq++)
        CHECK_EQ_INT(Navigation_SetGroupTarget(r.w, sq + 1, (Vector3){ sq % 2 == 0 ? 17.0f : -17.0f, 0, -19.0f + (float)(sq / 2) * 2.0f }), PER);
    double total = 0, worst_frame = 0;
    int frames = 0, moving = N;
    float worst_overlap = 0;
    for (int f = 0; f < 60 * 25 && moving > 0; f++, frames++) {
        double t0 = GetTime();
        Navigation_Update(r.w, 1.0f / 30, NULL);
        double ms = (GetTime() - t0) * 1000;
        total += ms; if (ms > worst_frame) worst_frame = ms;
        moving = 0;
        for (int i = 0; i < N; i++) if (Navigation_State(r.w, ents[i]) == NAV_MOVING) moving++;
        if (f % 4 == 0) {
            for (int i = 0; i < N; i++) {
                const CTransform *a = World_GetRaw(r.w, ents[i], tid);
                for (int j = i + 1; j < N; j++) {
                    const CTransform *b = World_GetRaw(r.w, ents[j], tid);
                    float d = hypotf(a->position.x - b->position.x, a->position.z - b->position.z);
                    if (0.3f - d > worst_overlap) { worst_overlap = 0.3f - d; }
                }
            }
        }
    }
    printf("  squads: %d frames, Navigation_Update avg %.2f ms, worst %.2f ms, worst overlap %.3f m, %d still moving\n",
           frames, total / (frames ? frames : 1), worst_frame, worst_overlap, moving);
    CHECK_EQ_INT(moving, 0);
    CHECK(worst_overlap < 0.2f);                               // squeezing past the pillar, two agents get within half a radius, never on top of each other
    int arrived = 0;
    for (int i = 0; i < N; i++) if (Navigation_State(r.w, ents[i]) == NAV_ARRIVED) arrived++;
    CHECK(arrived > N * 95 / 100);
    Navigation_SetActive(NULL);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}

// ---------- Uneven ground ----------

static float hill(float x) { return 1.5f * (1 + cosf(3.14159265f * x / 8)); }        // 3 m high in the middle, 0 at x = 8 and -8

// The hill as columns as wide as a cell, so the floor under each cell's middle is hill() there
static NavigationMesh *hill_mesh(Rig *r) {
    *r = (Rig){ .w = World_Create() };
    r->p = Physics_Create(r->w);
    r->ids = Physics_Register(r->w);
    for (int i = 0; i < 40; i++) {
        float x = -9.75f + (float)i * 0.5f, h = hill(x);
        add_box(r, (Vector3){ x, h - 0.5f, 0 }, (Vector3){ 0.25f, 0.5f, 10 }, 1);
    }
    return bake(r, PHYS_LAYER_ALL);
}

static Entity walker(Rig *r, Vector3 pos, int group, float radius) {
    Entity e = Scene_Create(r->w, "walker", ENTITY_NULL);
    CTransform *t = World_GetRaw(r->w, e, World_FindComponent(r->w, "Transform"));
    t->position = pos;
    CNavAgent *a = World_AddRaw(r->w, e, World_FindComponent(r->w, "NavAgent"));
    *a = *(const CNavAgent *)CNavAgentType.defaults;
    a->speed = 4; a->group = group; a->radius = radius;
    return e;
}

static void check_on_the_hill(int group, float radius) {
    Rig r;
    NavigationMesh *m = hill_mesh(&r);
    CHECK(m != NULL);
    if (!m) return;
    Navigation_SetActive(m);
    enum { N = 3 };
    Entity e[N];
    ComponentId tid = World_FindComponent(r.w, "Transform"), nid = World_FindComponent(r.w, "NavAgent");
    for (int i = 0; i < N; i++) {
        e[i] = walker(&r, (Vector3){ -7.6f, hill(-7.6f), (float)i * 0.5f }, group, radius);
        ((CNavAgent *)World_GetRaw(r.w, e[i], nid))->slot = (Vector2){ (float)i, 0 };
    }
    Scene_UpdateTransforms(r.w);
    if (group) CHECK_EQ_INT(Navigation_SetGroupTarget(r.w, group, (Vector3){ 7.6f, 0, 0 }), N);
    else for (int i = 0; i < N; i++) CHECK(Navigation_SetTarget(r.w, e[i], (Vector3){ 7.6f, hill(7.6f), (float)i * 0.5f }));
    float worst = 0;
    int moving = N;
    for (int f = 0; f < 60 * 20 && moving; f++) {
        Navigation_Update(r.w, 1.0f / 60, NULL);
        moving = 0;
        for (int i = 0; i < N; i++) {
            const CTransform *t = World_GetRaw(r.w, e[i], tid);
            worst = fmaxf(worst, fabsf(t->position.y - hill(t->position.x)));
            moving += Navigation_State(r.w, e[i]) == NAV_MOVING;
        }
    }
    printf("  group %d radius %.1f: worst height error %.2f m\n", group, radius, worst);
    CHECK(worst < 0.1f);
    for (int i = 0; i < N; i++) CHECK_EQ_INT(Navigation_State(r.w, e[i]), NAV_ARRIVED);
    Navigation_SetActive(NULL);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}

TEST(squads_stay_on_a_hill) { check_on_the_hill(1, 0); check_on_the_hill(1, 0.4f); }
TEST(single_agents_stay_on_a_hill) { check_on_the_hill(0, 0); }

TEST(an_order_never_starts_with_a_step_back) {
    Rig r = make();
    NavigationMesh *m = bake(&r, PHYS_LAYER_ALL);
    CHECK(m != NULL);
    if (!m) return;
    Navigation_SetActive(m);
    ComponentId tid = World_FindComponent(r.w, "Transform");
    // Ahead of its cell's middle (0.25), told to walk on: also when told again and again, as a chase does
    Entity e = walker(&r, (Vector3){ 0.45f, 0, 0.25f }, 0, 0);
    const CTransform *t = World_GetRaw(r.w, e, tid);
    float last = t->position.x;
    for (int f = 0; f < 60; f++) {
        if (f % 5 == 0) CHECK(Navigation_SetTarget(r.w, e, (Vector3){ 8, 0, 0.25f }));
        Navigation_Update(r.w, 1.0f / 60, NULL);
        CHECK(t->position.x >= last);
        last = t->position.x;
    }
    CHECK(last > 4.0f);
    // A target in its own cell
    Entity near = walker(&r, (Vector3){ 0.30f, 0, 3.25f }, 0, 0);
    ((CNavAgent *)World_GetRaw(r.w, near, World_FindComponent(r.w, "NavAgent")))->stopping_distance = 0.02f;
    t = World_GetRaw(r.w, near, tid);
    CHECK(Navigation_SetTarget(r.w, near, (Vector3){ 0.48f, 0, 3.25f }));
    last = t->position.x;
    for (int f = 0; f < 60 && Navigation_State(r.w, near) == NAV_MOVING; f++) {
        Navigation_Update(r.w, 1.0f / 60, NULL);
        CHECK(t->position.x >= last);
        last = t->position.x;
    }
    CHECK_EQ_INT(Navigation_State(r.w, near), NAV_ARRIVED);
    CHECK_NEAR(last, 0.48f, 0.13f);                        // a way point counts as reached from 0.12 m
    Navigation_SetActive(NULL);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}

// Units that push each other in the corner of a cell were put back to its middle, every frame, for ever
static void check_nobody_freezes(float radius, float gap) {
    Rig r = make();
    NavigationMesh *m = bake(&r, PHYS_LAYER_ALL);
    CHECK(m != NULL);
    if (!m) return;
    Navigation_SetActive(m);
    enum { N = 4 };
    Entity e[N];
    ComponentId nid = World_FindComponent(r.w, "NavAgent");
    for (int i = 0; i < N; i++) {
        float side = ((float)i - 1.5f) * (2 * radius + gap);
        e[i] = walker(&r, (Vector3){ -7, 0, side }, 1, radius);
        ((CNavAgent *)World_GetRaw(r.w, e[i], nid))->slot = (Vector2){ side, 0 };
    }
    Scene_UpdateTransforms(r.w);
    CHECK_EQ_INT(Navigation_SetGroupTarget(r.w, 1, (Vector3){ 7, 0, 0 }), N);
    for (int f = 0; f < 60 * 10; f++) Navigation_Update(r.w, 1.0f / 60, NULL);
    for (int i = 0; i < N; i++) CHECK_EQ_INT(Navigation_State(r.w, e[i]), NAV_ARRIVED);
    Navigation_SetActive(NULL);
    Physics_Destroy(r.p);
    World_Destroy(r.w);
}
TEST(squads_do_not_freeze_on_open_ground) { check_nobody_freezes(0.2f, 0.1f); check_nobody_freezes(0.4f, 0.5f); }

// ---------- Many of everything ----------

static Rig flat_rig(void) {
    Rig r = make();
    NavigationMesh *m = bake(&r, PHYS_LAYER_ALL);
    CHECK(m != NULL);
    Navigation_SetActive(m);
    return r;
}
static void end(Rig *r) {
    Navigation_SetActive(NULL);
    Navigation_SetGroups(NULL);
    Physics_Destroy(r->p);
    World_Destroy(r->w);
}

TEST(a_target_of_its_own_beats_the_squads) {
    Rig r = flat_rig();
    ComponentId tid = World_FindComponent(r.w, "Transform");
    Entity e = walker(&r, (Vector3){ 0, 0, 0 }, 1, 0);
    CHECK_EQ_INT(Navigation_SetGroupTarget(r.w, 1, (Vector3){ 9, 0, 0 }), 1);
    for (int f = 0; f < 10; f++) Navigation_Update(r.w, 1.0f / 60, NULL);
    const CTransform *t = World_GetRaw(r.w, e, tid);
    float from = t->position.x;
    CHECK(from > 0.4f);
    CHECK(Navigation_SetTarget(r.w, e, (Vector3){ -9, 0, 0 }));
    for (int f = 0; f < 60 * 5; f++) { Navigation_Update(r.w, 1.0f / 60, NULL); CHECK(t->position.x <= from + 1e-3f); }
    CHECK_EQ_INT(Navigation_State(r.w, e), NAV_ARRIVED);
    CHECK_NEAR(t->position.x, -9, 0.5);
    CHECK_EQ_INT(Navigation_SetGroupTarget(r.w, 1, (Vector3){ 9, 0, 0 }), 1);          // and the squad's next order takes it along again
    for (int f = 0; f < 60 * 6; f++) Navigation_Update(r.w, 1.0f / 60, NULL);
    CHECK_NEAR(t->position.x, 9, 0.5);
    end(&r);
}

TEST(squad_numbers_never_run_out) {
    Rig r = flat_rig();
    ComponentId nid = World_FindComponent(r.w, "NavAgent");
    Entity e = walker(&r, (Vector3){ 0, 0, 0 }, 1, 0);
    for (int g = 1; g <= 1000; g++) {                                                  // a new number for each order
        ((CNavAgent *)World_GetRaw(r.w, e, nid))->group = g;
        CHECK_EQ_INT(Navigation_SetGroupTarget(r.w, g, (Vector3){ 5, 0, 5 }), 1);
    }
    CHECK(Navigation_ListGroups(NULL, NULL, 0) <= 256);                                // the old ones are forgotten
    enum { N = 400 };                                                                  // that many at once
    for (int i = 0; i < N; i++) walker(&r, (Vector3){ -9, 0, -9 + (float)i * 0.04f }, 2000 + i, 0);
    for (int i = 0; i < N; i++) CHECK_EQ_INT(Navigation_SetGroupTarget(r.w, 2000 + i, (Vector3){ 0, 0, 0 }), 1);
    CHECK(Navigation_ListGroups(NULL, NULL, 0) >= N);
    NavGroups *kept = Navigation_TakeGroups();
    int n = Navigation_ListGroups(kept, NULL, 0);
    CHECK(n >= N);
    CHECK_EQ_INT(Navigation_ListGroups(NULL, NULL, 0), 0);
    Navigation_SetGroups(kept);
    CHECK_EQ_INT(Navigation_ListGroups(NULL, NULL, 0), n);
    end(&r);
}

TEST(every_agent_walks_and_every_obstacle_blocks) {
    Rig r = flat_rig();
    ComponentId tid = World_FindComponent(r.w, "Transform"), oid = World_FindComponent(r.w, "NavObstacle");
    enum { N = 3000, OBSTACLES = 700 };
    static Entity es[N];
    for (int i = 0; i < N; i++) es[i] = walker(&r, (Vector3){ -9, 0, -9 + (float)i * 0.003f }, 1, 0);
    CHECK_EQ_INT(Navigation_SetGroupTarget(r.w, 1, (Vector3){ 9, 0, -4 }), N);
    for (int f = 0; f < 60; f++) Navigation_Update(r.w, 1.0f / 60, NULL);
    int walked = 0;
    for (int i = 0; i < N; i++) walked += ((const CTransform *)World_GetRaw(r.w, es[i], tid))->position.x > -8;
    CHECK_EQ_INT(walked, N);
    static Entity obs[OBSTACLES];
    for (int i = 0; i < OBSTACLES; i++) {                                              // all but the last in one place
        obs[i] = Scene_Create(r.w, "o", ENTITY_NULL);
        CNavObstacle *o = World_AddRaw(r.w, obs[i], oid);
        *o = *(const CNavObstacle *)CNavObstacleType.defaults;
        ((CTransform *)World_GetRaw(r.w, obs[i], tid))->position = (Vector3){ i == OBSTACLES - 1 ? 5.25f : 0.25f + (float)i * 0.001f, 0, 5.25f };
    }
    Scene_UpdateTransforms(r.w);
    Navigation_Update(r.w, 1.0f / 60, NULL);
    CHECK(Navigation_BlockedAt((Vector3){ 5.25f, 0, 5.25f }));
    end(&r);
}

int main(void) {
    RUN(open_floor);
    RUN(walls_and_gaps);
    RUN(closed_off_and_partial);
    RUN(inside_an_obstacle);
    RUN(steps_slopes_and_ceilings);
    RUN(layers_are_left_out);
    RUN(file_round_trip);
    RUN(agent_walks_the_path);
    RUN(agent_steers_a_character_controller);
    RUN(paths_can_be_searched_on_job_threads);
    RUN(obstacles_come_and_go_one_at_a_time);
    RUN(squads_cross_without_overlapping);
    RUN(squads_stay_on_a_hill);
    RUN(single_agents_stay_on_a_hill);
    RUN(an_order_never_starts_with_a_step_back);
    RUN(squads_do_not_freeze_on_open_ground);
    RUN(a_target_of_its_own_beats_the_squads);
    RUN(squad_numbers_never_run_out);
    RUN(every_agent_walks_and_every_obstacle_blocks);
    return TEST_RESULT();
}
