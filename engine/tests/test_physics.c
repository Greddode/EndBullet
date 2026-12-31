// Physics: shape tests, world queries, rigid bodies and the character controller.
// Runs without a window.
#include "test.h"
#include "engine/physics.h"
#include "engine/jobs.h"
#include "engine/scene.h"
#include "engine/terrain.h"
#include <raymath.h>
#include <stdlib.h>
#include <string.h>

static Entity add(World *world, PhysicsIds ids, Vector3 pos, CCollider col) {
    Entity entity = Scene_Create(world, "e", ENTITY_NULL);
    CTransform *t = World_Get(world, entity, CTransform, World_FindComponent(world, "Transform"));
    t->position = pos;
    CCollider *c = World_AddRaw(world, entity, ids.collider);
    *c = col;
    return entity;
}

static CCollider box(Vector3 he) {
    return (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = he, .layer = 1, .mask = PHYS_LAYER_ALL };
}
static CCollider sphere(float r) {
    return (CCollider){ .shape = PHYS_SHAPE_SPHERE, .radius = r, .layer = 1, .mask = PHYS_LAYER_ALL };
}

static CRigidBody *make_body(World *world, PhysicsIds ids, Entity entity, float mass) {
    CRigidBody *rb = World_AddRaw(world, entity, ids.rigid_body);
    *rb = (CRigidBody){ .mass = mass, .friction = 0.6f, .gravity_scale = 1, .linear_damping = 0.05f,
                        .angular_damping = 0.1f };
    return rb;
}

TEST(shape_tests) {
    PhysicsShape a = PhysicsShape_Sphere((Vector3){ 0, 0, 0 }, 1);
    PhysicsShape b = PhysicsShape_Box((Vector3){ 1.5f, 0, 0 }, QuaternionIdentity(), (Vector3){ 1, 1, 1 });
    CHECK(PhysicsShape_Overlap(&a, &b));
    PhysicsContact c;
    CHECK(PhysicsShape_Contact(&a, &b, &c));
    CHECK_NEAR(c.normal.x, -1, 1e-4);
    CHECK_NEAR(c.depth, 0.5, 1e-4);
    PhysicsShape far = PhysicsShape_Sphere((Vector3){ 5, 0, 0 }, 1);
    CHECK_NEAR(PhysicsShape_Distance(&a, &far), 3, 1e-4);
    PhysicsHit h;
    CHECK(PhysicsShape_Raycast(&b, (Vector3){ 5, 0, 0 }, (Vector3){ -1, 0, 0 }, 10, &h));
    CHECK_NEAR(h.distance, 2.5, 1e-4);
    CHECK(PhysicsShape_Sweep(&a, (Vector3){ 10, 0, 0 }, &far, &h));
    CHECK_NEAR(h.distance, 3, 1e-3);
}

TEST(world_queries) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    Entity wall = add(world, ids, (Vector3){ 5, 0, 0 }, box((Vector3){ 0.5f, 2, 2 }));
    Entity ball = add(world, ids, (Vector3){ 0, 0, 5 }, sphere(1));
    for (int i = 0; i < 50; i++) add(world, ids, (Vector3){ -20.0f - i * 3, 0, 0 }, sphere(0.5f));
    Scene_UpdateTransforms(world);
    Physics_Sync(physics);
    PhysicsHit h;
    CHECK(Physics_Raycast(physics, (Vector3){ 0, 0, 0 }, (Vector3){ 1, 0, 0 }, 100, NULL, &h));
    CHECK(h.entity == wall);
    CHECK_NEAR(h.distance, 4.5, 1e-4);
    PhysicsFilter f = PHYS_FILTER_DEFAULT;
    f.ignore = wall;
    CHECK(!Physics_Raycast(physics, (Vector3){ 0, 0, 0 }, (Vector3){ 1, 0, 0 }, 100, &f, &h));
    Entity out[4];
    PhysicsShape s = PhysicsShape_Sphere((Vector3){ 0, 0, 4.5f }, 0.6f);
    CHECK_EQ_INT(Physics_Overlap(physics, &s, NULL, out, 4), 1);
    CHECK(out[0] == ball);
    // A fast sphere cannot pass through the thin wall
    PhysicsShape bullet = PhysicsShape_Sphere((Vector3){ 0, 0, 0 }, 0.1f);
    CHECK(Physics_Sweep(physics, &bullet, (Vector3){ 50, 0, 0 }, NULL, &h));
    CHECK_NEAR(h.distance, 4.4, 1e-3);
    // Moving a collider refits the tree
    CTransform *t = World_Get(world, wall, CTransform, World_FindComponent(world, "Transform"));
    t->position.x = 8;
    Scene_UpdateTransforms(world);
    Physics_Sync(physics);
    CHECK(Physics_Raycast(physics, (Vector3){ 0, 0, 0 }, (Vector3){ 1, 0, 0 }, 100, NULL, &h));
    CHECK_NEAR(h.distance, 7.5, 1e-4);
    CHECK(Physics_GetStats(physics).refits >= 1);
    Physics_Destroy(physics);
    World_Destroy(world);
}

TEST(terrain_queries) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    Terrain *ter = Terrain_Create(16, 1);
    for (int z = 0; z <= 16; z++)
        for (int x = 0; x <= 16; x++) Terrain_SetSample(ter, x, z, 2);
    Physics_SetTerrain(physics, ter, PHYS_LAYER_DEFAULT);
    Physics_Sync(physics);
    PhysicsHit h;
    CHECK(Physics_Raycast(physics, (Vector3){ 4.3f, 10, 7.7f }, (Vector3){ 0, -1, 0 }, 100, NULL, &h));
    CHECK(h.terrain);
    CHECK_NEAR(h.point.y, 2, 1e-4);
    CHECK_NEAR(h.normal.y, 1, 1e-4);
    PhysicsShape s = PhysicsShape_Sphere((Vector3){ 8, 2.5f, 8 }, 0.6f);
    CHECK(Physics_OverlapTerrain(physics, &s));
    s.a.y = 3;
    CHECK(!Physics_OverlapTerrain(physics, &s));
    Physics_Destroy(physics);
    Terrain_Free(ter);
    World_Destroy(world);
}

TEST(body_falls_and_rests) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    add(world, ids, (Vector3){ 0, -0.5f, 0 }, box((Vector3){ 10, 0.5f, 10 }));
    Entity b = add(world, ids, (Vector3){ 0, 3, 0 }, box((Vector3){ 0.5f, 0.5f, 0.5f }));
    make_body(world, ids, b, 1);
    Entity s = add(world, ids, (Vector3){ 3, 5, 0 }, sphere(0.5f));
    make_body(world, ids, s, 2);
    Scene_UpdateTransforms(world);
    for (int i = 0; i < 300; i++) Physics_Step(physics, 1.0f / 60, 1.0f / 60, 4);
    ComponentId tid = World_FindComponent(world, "Transform");
    CTransform *tb = World_Get(world, b, CTransform, tid), *ts = World_Get(world, s, CTransform, tid);
    CHECK_NEAR(tb->position.y, 0.5, 0.05);
    CHECK_NEAR(ts->position.y, 0.5, 0.05);
    CHECK_NEAR(tb->position.x, 0, 0.05);
    CRigidBody *rb = World_Get(world, b, CRigidBody, ids.rigid_body);
    CHECK(rb->sleeping);
    // A box dropped onto the resting one wakes nothing it should not and comes to rest on top
    Entity top = add(world, ids, (Vector3){ 0, 2.5f, 0 }, box((Vector3){ 0.5f, 0.5f, 0.5f }));
    make_body(world, ids, top, 1);
    Scene_UpdateTransforms(world);
    for (int i = 0; i < 400; i++) Physics_Step(physics, 1.0f / 60, 1.0f / 60, 4);
    CHECK_NEAR(World_Get(world, top, CTransform, tid)->position.y, 1.5, 0.08);
    CHECK_NEAR(World_Get(world, b, CTransform, tid)->position.y, 0.5, 0.05);
    Physics_Destroy(physics);
    World_Destroy(world);
}

TEST(body_on_terrain) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    Terrain *ter = Terrain_Create(16, 1);
    for (int z = 0; z <= 16; z++)
        for (int x = 0; x <= 16; x++) Terrain_SetSample(ter, x, z, 1);
    Physics_SetTerrain(physics, ter, PHYS_LAYER_DEFAULT);
    Entity s = add(world, ids, (Vector3){ 8, 6, 8 }, sphere(0.5f));
    make_body(world, ids, s, 1);
    Entity b = add(world, ids, (Vector3){ 4, 6, 4 }, box((Vector3){ 0.5f, 0.5f, 0.5f }));
    make_body(world, ids, b, 1);
    Scene_UpdateTransforms(world);
    for (int i = 0; i < 300; i++) Physics_Step(physics, 1.0f / 60, 1.0f / 60, 4);
    ComponentId tid = World_FindComponent(world, "Transform");
    CHECK_NEAR(World_Get(world, s, CTransform, tid)->position.y, 1.5, 0.05);
    CHECK_NEAR(World_Get(world, b, CTransform, tid)->position.y, 1.5, 0.05);
    Physics_Destroy(physics);
    Terrain_Free(ter);
    World_Destroy(world);
}

TEST(character) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    add(world, ids, (Vector3){ 0, -0.5f, 0 }, box((Vector3){ 20, 0.5f, 20 }));      // floor, top y = 0
    add(world, ids, (Vector3){ 3, 0.1f, 0 }, box((Vector3){ 0.5f, 0.1f, 2 }));      // a 0.2 step
    add(world, ids, (Vector3){ 0, 1, 5 }, box((Vector3){ 5, 1, 0.5f }));            // a wall at z 4.5
    Scene_UpdateTransforms(world);
    Physics_Sync(physics);

    PhysicsCharacter ch = PhysicsCharacter_Default((Vector3){ 0, 1, 0 });
    for (int i = 0; i < 60; i++) PhysicsCharacter_Update(physics, &ch, (Vector3){ 0 }, 9.81f, 1.0f / 60);
    CHECK(ch.grounded);
    CHECK_NEAR(ch.position.y, ch.skin, 0.01);

    // Walk onto the step and across it
    for (int i = 0; i < 60; i++) PhysicsCharacter_Update(physics, &ch, (Vector3){ 3, 0, 0 }, 9.81f, 1.0f / 60);
    CHECK(ch.position.x > 2.9f);
    CHECK(ch.grounded);
    CHECK_NEAR(ch.position.y, 0.2 + ch.skin, 0.02);
    for (int i = 0; i < 30; i++) PhysicsCharacter_Update(physics, &ch, (Vector3){ 3, 0, 0 }, 9.81f, 1.0f / 60);
    CHECK(ch.grounded);
    CHECK_NEAR(ch.position.y, ch.skin, 0.02);              // stepped back down

    // The wall stops it; walking diagonally slides along it
    for (int i = 0; i < 120; i++) PhysicsCharacter_Update(physics, &ch, (Vector3){ -1, 0, 3 }, 9.81f, 1.0f / 60);
    CHECK(ch.position.z < 4.5f - ch.radius + 0.01f);
    CHECK(ch.position.z > 4.5f - ch.radius - 0.05f);
    CHECK(ch.position.x < 4.0f);

    // Jump
    ch.vertical_speed = 5;
    PhysicsCharacter_Update(physics, &ch, (Vector3){ 0 }, 9.81f, 1.0f / 60);
    CHECK(!ch.grounded);
    CHECK(ch.position.y > 0.05f);
    for (int i = 0; i < 120; i++) PhysicsCharacter_Update(physics, &ch, (Vector3){ 0 }, 9.81f, 1.0f / 60);
    CHECK(ch.grounded);

    // Fits under the open sky, not inside the wall
    CHECK(PhysicsCharacter_Fits(physics, &ch, (Vector3){ -10, 0.05f, -10 }, 1.8f));
    CHECK(!PhysicsCharacter_Fits(physics, &ch, (Vector3){ 0, 0.05f, 5 }, 1.8f));
    Physics_Destroy(physics);
    World_Destroy(world);
}

TEST(tilted_box_settles) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    add(world, ids, (Vector3){ 0, -0.5f, 0 }, box((Vector3){ 10, 0.5f, 10 }));
    Entity b = add(world, ids, (Vector3){ 0, 2, 0 }, box((Vector3){ 0.5f, 0.5f, 0.5f }));
    ComponentId tid = World_FindComponent(world, "Transform");
    World_Get(world, b, CTransform, tid)->rotation = QuaternionFromEuler(0.3f, 0.2f, 0.5f);
    make_body(world, ids, b, 1);
    Scene_UpdateTransforms(world);
    for (int i = 0; i < 600; i++) Physics_Step(physics, 1.0f / 60, 1.0f / 60, 4);
    CTransform *t = World_Get(world, b, CTransform, tid);
    CHECK_NEAR(t->position.y, 0.5, 0.05);       // on a face
    CHECK(World_Get(world, b, CRigidBody, ids.rigid_body)->sleeping);
    // A fast ball cannot pass through the floor
    Entity s = add(world, ids, (Vector3){ 3, 2, 0 }, sphere(0.1f));
    make_body(world, ids, s, 1)->velocity = (Vector3){ 0, -200, 0 };
    Scene_UpdateTransforms(world);
    for (int i = 0; i < 120; i++) Physics_Step(physics, 1.0f / 60, 1.0f / 60, 4);
    CHECK(World_Get(world, s, CTransform, tid)->position.y > 0.05f);
    Physics_Destroy(physics);
    World_Destroy(world);
}

// A 10 x 10 floor quad facing up (two triangles), and a mesh source that hands it out
static const Vector3 FLOOR[6] = { { -5, 0, -5 }, { -5, 0, 5 }, { 5, 0, 5 }, { -5, 0, -5 }, { 5, 0, 5 }, { 5, 0, -5 } };
static bool floor_source(const char *path, const Vector3 **tris, int *count, void *user) {
    (void)user;
    if (strcmp(path, "floor.glb") != 0) return false;
    *tris = FLOOR;
    *count = 2;
    return true;
}

TEST(mesh_collider) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    Physics_SetMeshSource(physics, floor_source, NULL);
    CCollider mc = { .shape = PHYS_SHAPE_MESH, .layer = 1, .mask = PHYS_LAYER_ALL };
    strcpy(mc.mesh, "floor.glb");
    Entity ground = add(world, ids, (Vector3){ 0, 1, 0 }, mc);
    CTransform *t = World_Get(world, ground, CTransform, World_FindComponent(world, "Transform"));
    t->scale = (Vector3){ 2, 1, 2 };                       // 20 x 20 now
    Entity ball = add(world, ids, (Vector3){ 8, 5, 0 }, sphere(0.5f));
    make_body(world, ids, ball, 1);
    Scene_UpdateTransforms(world);
    Physics_Sync(physics);
    CHECK_EQ_INT(Physics_GetStats(physics).colliders, 3);
    PhysicsHit h;
    CHECK(Physics_Raycast(physics, (Vector3){ 9, 10, 9 }, (Vector3){ 0, -1, 0 }, 100, NULL, &h));
    CHECK(h.entity == ground);
    CHECK_NEAR(h.point.y, 1, 1e-4);
    CHECK(!Physics_Raycast(physics, (Vector3){ 11, 10, 0 }, (Vector3){ 0, -1, 0 }, 100, NULL, &h));
    for (int i = 0; i < 180; i++) Physics_Simulate(physics, 1.0f / 60);   // the ball lands on it
    CTransform *bt = World_Get(world, ball, CTransform, World_FindComponent(world, "Transform"));
    CHECK_NEAR(bt->position.y, 1.5f, 0.05);
    // A dynamic body with a Mesh collider falls as its fitted box
    CCollider rock = mc;
    rock.half_extents = (Vector3){ 0.5f, 0.5f, 0.5f };
    Entity r = add(world, ids, (Vector3){ -5, 4, 0 }, rock);
    make_body(world, ids, r, 1);
    Scene_UpdateTransforms(world);
    for (int i = 0; i < 180; i++) Physics_Simulate(physics, 1.0f / 60);
    CHECK_NEAR(World_Get(world, r, CTransform, World_FindComponent(world, "Transform"))->position.y, 1.5f, 0.05);
    Physics_Destroy(physics);
    World_Destroy(world);
}


// A unit cube as 12 triangles (outward winding), for a stretched ramp
static Vector3 CUBE[36];
static bool cube_source(const char *path, const Vector3 **tris, int *count, void *user) {
    (void)user;
    if (strcmp(path, "cube.obj") != 0) return false;
    static const int F[6][4] = { { 0, 1, 2, 3 }, { 5, 4, 7, 6 }, { 4, 0, 3, 7 }, { 1, 5, 6, 2 }, { 3, 2, 6, 7 }, { 4, 5, 1, 0 } };
    Vector3 c[8];
    for (int i = 0; i < 8; i++) c[i] = (Vector3){ (i & 1) ? 0.5f : -0.5f, (i & 2) ? 0.5f : -0.5f, (i & 4) ? 0.5f : -0.5f };
    static const int V[8] = { 0, 1, 3, 2, 4, 5, 7, 6 };
    int n = 0;
    for (int f = 0; f < 6; f++) {
        Vector3 q[4] = { c[V[F[f][0]]], c[V[F[f][1]]], c[V[F[f][2]]], c[V[F[f][3]]] };
        Vector3 nrm = Vector3CrossProduct(Vector3Subtract(q[1], q[0]), Vector3Subtract(q[2], q[0]));
        if (Vector3DotProduct(nrm, q[0]) < 0) { Vector3 tmp = q[1]; q[1] = q[3]; q[3] = tmp; }   // face outwards
        CUBE[n++] = q[0]; CUBE[n++] = q[1]; CUBE[n++] = q[2];
        CUBE[n++] = q[0]; CUBE[n++] = q[2]; CUBE[n++] = q[3];
    }
    *tris = CUBE;
    *count = 12;
    return true;
}

// Walking up a stretched, tilted Mesh collider never goes faster than the walk speed
TEST(mesh_ramp_speed) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    Physics_SetMeshSource(physics, cube_source, NULL);
    CCollider mc = { .shape = PHYS_SHAPE_MESH, .layer = 1, .mask = PHYS_LAYER_ALL };
    strcpy(mc.mesh, "cube.obj");
    Entity ramp = add(world, ids, (Vector3){ 0, 0, 0 }, mc);
    CTransform *t = World_Get(world, ramp, CTransform, World_FindComponent(world, "Transform"));
    t->scale = (Vector3){ 12, 0.4f, 3 };
    t->rotation = QuaternionFromAxisAngle((Vector3){ 0, 0, 1 }, 0.35f);
    Scene_UpdateTransforms(world);
    Physics_Sync(physics);
    PhysicsCharacter c = PhysicsCharacter_Default((Vector3){ -4, 3, 0 });
    float top = 0;
    for (int i = 0; i < 600; i++) {
        PhysicsCharacter_Update(physics, &c, (Vector3){ 5, 0, 0 }, 20, 1.0f / 60);
        float v = sqrtf(c.velocity.x * c.velocity.x + c.velocity.z * c.velocity.z);
        if (i > 120 && v > top) top = v;                     // after landing
    }
    CHECK(top < 8.0f);
    Physics_Destroy(physics);
    World_Destroy(world);
}

// A pile of bodies stepped with worker threads ends exactly where one thread puts it
static void drop_pile(Vector3 *out, int n) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    add(world, ids, (Vector3){ 0, -0.5f, 0 }, box((Vector3){ 30, 0.5f, 30 }));
    Entity entity[256];
    for (int i = 0; i < n; i++) {
        entity[i] = add(world, ids, (Vector3){ (float)(i % 8) * 1.1f - 4, 1.0f + (float)(i / 8) * 1.2f, (float)(i % 3) * 0.3f },
                   i % 2 ? sphere(0.5f) : box((Vector3){ 0.5f, 0.5f, 0.5f }));
        make_body(world, ids, entity[i], 1);
    }
    Scene_UpdateTransforms(world);
    for (int s = 0; s < 240; s++) Physics_Simulate(physics, 1.0f / 60);
    ComponentId tid = World_FindComponent(world, "Transform");
    for (int i = 0; i < n; i++) out[i] = World_Get(world, entity[i], CTransform, tid)->position;
    Physics_Destroy(physics);
    World_Destroy(world);
}

TEST(threads_match_one_thread) {
    enum { N = 96 };
    Vector3 one[N], many[N];
    drop_pile(one, N);
    Jobs_Init(4);
    drop_pile(many, N);
    Jobs_Shutdown();
    int same = 0;
    for (int i = 0; i < N; i++) same += memcmp(&one[i], &many[i], sizeof one[i]) == 0;
    CHECK_EQ_INT(same, N);
    CHECK(one[0].y < 2.0f);                                   // it did fall
}

// ---------- Steadiness ----------

typedef struct { World *w; PhysicsWorld *p; PhysicsIds ids; ComponentId tid; } Sim;

static Sim sim(bool ground) {
    Sim s;
    s.w = World_Create();
    s.p = Physics_Create(s.w);
    s.ids = Physics_Register(s.w);
    s.tid = World_FindComponent(s.w, "Transform");
    if (ground) add(s.w, s.ids, (Vector3){ 0, -0.5f, 0 }, box((Vector3){ 50, 0.5f, 50 }));
    return s;
}
static void sim_end(Sim *s) { Physics_Destroy(s->p); World_Destroy(s->w); }
static CTransform *place(Sim *s, Entity e) { return World_Get(s->w, e, CTransform, s->tid); }
static CRigidBody *rb_of(Sim *s, Entity e) { return World_Get(s->w, e, CRigidBody, s->ids.rigid_body); }
static Entity thing(Sim *s, Vector3 pos, CCollider col, float mass) {
    Entity e = add(s->w, s->ids, pos, col);
    if (mass > 0) make_body(s->w, s->ids, e, mass);
    return e;
}
static void sim_run(Sim *s, float seconds) {
    Scene_UpdateTransforms(s->w);
    for (int i = 0; i < (int)(seconds * 60 + 0.5f); i++) { Physics_Simulate(s->p, 1.0f / 60); Scene_UpdateTransforms(s->w); }
}

TEST(stacks_stand_and_sleep_together) {
    Sim s = sim(true);
    Entity e[10];
    for (int i = 0; i < 10; i++) e[i] = thing(&s, (Vector3){ 0, 0.5f + (float)i, 0 }, box((Vector3){ 0.5f, 0.5f, 0.5f }), 1);
    Entity apart = thing(&s, (Vector3){ 10, 0.5f, 0 }, box((Vector3){ 0.5f, 0.5f, 0.5f }), 1);
    sim_run(&s, 5);
    for (int i = 0; i < 10; i++) {
        Vector3 p = place(&s, e[i])->position;
        CHECK_NEAR(p.y, 0.5f + (float)i, 0.06);
        CHECK_NEAR(p.x, 0, 0.1);
        CHECK(rb_of(&s, e[i])->sleeping);
    }
    // Waking one wakes all it leans on, and nothing else
    Physics_WakeBody(s.p, e[9]);
    Physics_Sync(s.p);
    CHECK(!rb_of(&s, e[0])->sleeping);
    CHECK(rb_of(&s, apart)->sleeping);
    sim_run(&s, 3);
    CHECK(rb_of(&s, e[0])->sleeping);
    CHECK_NEAR(place(&s, e[9])->position.y, 9.5, 0.08);
    // The lowest is taken away: the others come down
    Scene_DestroyTree(s.w, e[0]);
    sim_run(&s, 5);
    CHECK(place(&s, e[1])->position.y < 0.6f);
    sim_end(&s);
}

TEST(sleepers_notice_the_world) {
    Sim s = sim(false);
    Entity shelf = thing(&s, (Vector3){ 0, 0, 0 }, box((Vector3){ 2, 0.1f, 2 }), 0);
    Entity lift = thing(&s, (Vector3){ 10, 0, 0 }, box((Vector3){ 2, 0.1f, 2 }), 0);
    Entity a = thing(&s, (Vector3){ 0, 0.4f, 0 }, box((Vector3){ 0.3f, 0.3f, 0.3f }), 1);
    Entity b = thing(&s, (Vector3){ 10, 0.4f, 0 }, box((Vector3){ 0.3f, 0.3f, 0.3f }), 1);
    Entity c = thing(&s, (Vector3){ 11, 0.4f, 0 }, box((Vector3){ 0.3f, 0.3f, 0.3f }), 1);
    sim_run(&s, 2);
    CHECK(rb_of(&s, a)->sleeping && rb_of(&s, b)->sleeping && rb_of(&s, c)->sleeping);
    for (int i = 0; i < 120; i++) {                          // the lift goes up and takes them along
        place(&s, lift)->position.y += 0.01f;
        sim_run(&s, 1.0f / 60);
    }
    CHECK_NEAR(place(&s, b)->position.y, 1.6, 0.05);
    CHECK_NEAR(place(&s, b)->position.x, 10, 0.05);
    CHECK(rb_of(&s, a)->sleeping);                           // (the other shelf did not move)
    Scene_DestroyTree(s.w, shelf);
    sim_run(&s, 1);
    CHECK(place(&s, a)->position.y < -2);
    // Put in the air by the game
    sim_run(&s, 2);
    CHECK(rb_of(&s, c)->sleeping);
    place(&s, c)->position = (Vector3){ 10, 5, 1 };
    sim_run(&s, 2);
    CHECK(place(&s, c)->position.y < 2.0f);
    sim_end(&s);
}

TEST(sleepers_notice_terrain_edits) {
    Sim s = sim(false);
    Terrain *t = Terrain_Create(64, 1);
    Physics_SetTerrain(s.p, t, PHYS_LAYER_DEFAULT);
    Vector3 half = { 0.3f, 0.3f, 0.3f };
    Entity a = thing(&s, (Vector3){ 10.5f, 0.35f, 10.5f }, box(half), 1);
    Entity on_a = thing(&s, (Vector3){ 10.5f, 0.96f, 10.5f }, box(half), 1);
    Entity b = thing(&s, (Vector3){ 30.5f, 0.35f, 30.5f }, box(half), 1);
    sim_run(&s, 2);
    CHECK(rb_of(&s, a)->sleeping && rb_of(&s, on_a)->sleeping && rb_of(&s, b)->sleeping);
    float ya = place(&s, a)->position.y;
    // Dug away, with one that stands on it; the other one sleeps on
    Terrain_BeginEdit(t);
    for (int z = 8; z <= 13; z++) for (int x = 8; x <= 13; x++) Terrain_SetSample(t, x, z, -2);
    TerrainUndo *undo = Terrain_EndEdit(t);
    sim_run(&s, 1.0f / 60);
    CHECK(!rb_of(&s, a)->sleeping && !rb_of(&s, on_a)->sleeping && rb_of(&s, b)->sleeping);
    sim_run(&s, 3);
    CHECK_NEAR(place(&s, a)->position.y, ya - 2, 0.05);
    CHECK(rb_of(&s, a)->sleeping && rb_of(&s, on_a)->sleeping);
    // Near it, but not under it
    Terrain_SetSample(t, 14, 10, -1);
    sim_run(&s, 1.0f / 60);
    CHECK(rb_of(&s, a)->sleeping && rb_of(&s, b)->sleeping);
    // Raised a little
    for (int z = 30; z <= 31; z++) for (int x = 30; x <= 31; x++) Terrain_SetSample(t, x, z, 0.1f);
    sim_run(&s, 2);
    CHECK_NEAR(place(&s, b)->position.y, ya + 0.1f, 0.03);
    CHECK(rb_of(&s, b)->sleeping);
    // A hole
    Terrain_SetHole(t, 30, 30, true);
    sim_run(&s, 2);
    CHECK(place(&s, b)->position.y < -5);
    // Undone
    Terrain_Undo(t, undo);
    sim_run(&s, 1.0f / 60);
    CHECK(!rb_of(&s, a)->sleeping);
    Terrain_FreeUndo(undo);
    sim_end(&s);
    Terrain_Free(t);
}

TEST(sleepers_notice_another_terrain) {
    Sim s = sim(false);
    Terrain *t = Terrain_Create(64, 1), *same = Terrain_Create(64, 1);
    Physics_SetTerrain(s.p, t, PHYS_LAYER_DEFAULT);
    Entity a = thing(&s, (Vector3){ 10.5f, 0.35f, 10.5f }, box((Vector3){ 0.3f, 0.3f, 0.3f }), 1);
    rb_of(&s, a)->sleeping = true;                           // (as a saved game has it)
    sim_run(&s, 1);
    CHECK(rb_of(&s, a)->sleeping);
    Physics_SetTerrain(s.p, same, PHYS_LAYER_DEFAULT);
    sim_run(&s, 1);
    CHECK(rb_of(&s, a)->sleeping);                           // the same ground
    Physics_SetTerrain(s.p, NULL, PHYS_LAYER_DEFAULT);
    sim_run(&s, 1);
    CHECK(place(&s, a)->position.y < -3);
    sim_end(&s);
    Terrain_Free(t);
    Terrain_Free(same);
}

TEST(a_hit_wakes_and_pushes_at_once) {
    Sim s = sim(false);
    Physics_SetGravity(s.p, (Vector3){ 0 });
    Entity still = thing(&s, (Vector3){ 0, 0, 0 }, sphere(0.5f), 1), ball = thing(&s, (Vector3){ -20, 0, 0 }, sphere(0.5f), 1);
    rb_of(&s, still)->friction = rb_of(&s, ball)->friction = 0;
    sim_run(&s, 1);
    CHECK(rb_of(&s, still)->sleeping);
    Physics_WakeBody(s.p, ball);
    rb_of(&s, ball)->velocity = (Vector3){ 15, 0, 0 };
    sim_run(&s, 2);
    // Equal weights, no bounce: they go on together with half the speed (momentum is kept)
    CHECK_NEAR(rb_of(&s, still)->velocity.x + rb_of(&s, ball)->velocity.x, 15, 1.5);
    CHECK(rb_of(&s, still)->velocity.x > 6);
    sim_end(&s);
}

static Vector3 PANEL[6];
static bool panel_source(const char *path, const Vector3 **tris, int *count, void *user) {
    (void)path; (void)user;
    const Vector3 q[4] = { { 0, -3, -3 }, { 0, -3, 3 }, { 0, 3, 3 }, { 0, 3, -3 } };      // faces -x
    const int o[6] = { 0, 1, 2, 0, 2, 3 };
    for (int i = 0; i < 6; i++) PANEL[i] = q[o[i]];
    *tris = PANEL;
    *count = 2;
    return true;
}

TEST(fast_bodies_stop_at_thin_walls) {
    CCollider shapes[3] = { sphere(0.1f), box((Vector3){ 0.1f, 0.05f, 0.2f }), { .shape = PHYS_SHAPE_CAPSULE, .radius = 0.05f, .half_height = 0.1f, .layer = 1, .mask = PHYS_LAYER_ALL } };
    for (int mesh = 0; mesh < 2; mesh++)
        for (int k = 0; k < 3; k++)
            for (int speed = 20; speed <= 500; speed *= 5) {
                Sim s = sim(false);
                Physics_SetGravity(s.p, (Vector3){ 0 });
                CCollider wall = box((Vector3){ 0.01f, 3, 3 });
                if (mesh) { wall.shape = PHYS_SHAPE_MESH; strcpy(wall.mesh, "panel"); Physics_SetMeshSource(s.p, panel_source, NULL); }
                Entity w = thing(&s, (Vector3){ 0 }, wall, 0);
                Entity b[8];
                for (int i = 0; i < 8; i++) {
                    b[i] = thing(&s, (Vector3){ -2 - 0.13f * (float)i * (float)speed / 60, 0.7f * (float)i - 2.4f, 0.3f }, shapes[k], 1);
                    place(&s, b[i])->rotation = QuaternionFromEuler((float)i, 0.5f * (float)i, 1);
                    rb_of(&s, b[i])->velocity = (Vector3){ (float)speed, 0, 0 };
                }
                sim_run(&s, 1);
                int through = 0;
                for (int i = 0; i < 8; i++) through += place(&s, b[i])->position.x > 0;
                CHECK_EQ_INT(through, 0);
                CHECK(World_IsAlive(s.w, w));
                sim_end(&s);
            }
}

TEST(seams_do_not_catch) {
    for (int k = 0; k < 2; k++) {
        Sim s = sim(false);
        for (int x = 0; x < 30; x++) thing(&s, (Vector3){ (float)x, -0.5f, 0 }, box((Vector3){ 0.5f, 0.5f, 0.5f }), 0);
        Entity b = thing(&s, (Vector3){ 0, 0.3f, 0 }, k ? sphere(0.3f) : box((Vector3){ 0.3f, 0.3f, 0.3f }), 1);
        CRigidBody *r = rb_of(&s, b);
        r->friction = r->linear_damping = 0;
        r->velocity = (Vector3){ 8, 0, 0 };
        sim_run(&s, 3);
        CHECK_NEAR(rb_of(&s, b)->velocity.x, 8, 0.05);
        CHECK_NEAR(place(&s, b)->position.y, 0.3, 0.01);
        sim_end(&s);
    }
}

// A box on a post narrower than itself, and one lying over a ridge: no corner touches anything
TEST(boxes_rest_on_things_smaller_than_they_are) {
    Sim s = sim(false);
    Physics_SetMeshSource(s.p, cube_source, NULL);
    CCollider post = { .shape = PHYS_SHAPE_MESH, .layer = 1, .mask = PHYS_LAYER_ALL };
    strcpy(post.mesh, "cube.obj");
    Entity m = thing(&s, (Vector3){ 0, 0, 0 }, post, 0);
    place(&s, m)->scale = (Vector3){ 0.4f, 2, 0.4f };
    thing(&s, (Vector3){ 5, 0, 0 }, box((Vector3){ 0.2f, 1, 0.2f }), 0);
    Entity a = thing(&s, (Vector3){ 0, 1.55f, 0 }, box((Vector3){ 1, 0.5f, 1 }), 5), b = thing(&s, (Vector3){ 5, 1.55f, 0 }, box((Vector3){ 1, 0.5f, 1 }), 5);
    sim_run(&s, 3);
    CHECK_NEAR(place(&s, a)->position.y, 1.5, 0.03);
    CHECK_NEAR(place(&s, b)->position.y, 1.5, 0.03);
    CHECK(rb_of(&s, a)->sleeping && rb_of(&s, b)->sleeping);
    sim_end(&s);
}

// Two long boxes crossed like an X on edge: edge against edge
TEST(crossed_edges_hold) {
    Sim s = sim(false);
    Entity low = thing(&s, (Vector3){ 0, 0, 0 }, box((Vector3){ 3, 0.5f, 0.5f }), 0);
    place(&s, low)->rotation = QuaternionFromAxisAngle((Vector3){ 1, 0, 0 }, PI / 4);
    Entity top = thing(&s, (Vector3){ 0, 1.45f, 0 }, box((Vector3){ 0.5f, 0.5f, 3 }), 1);
    place(&s, top)->rotation = QuaternionFromAxisAngle((Vector3){ 0, 0, 1 }, PI / 4);
    rb_of(&s, top)->friction = 1;
    sim_run(&s, 0.2f);
    CHECK_NEAR(place(&s, top)->position.y, 1.414, 0.03);
    sim_end(&s);
}

TEST(capsule_lies_down) {
    Sim s = sim(true);
    CCollider cap = { .shape = PHYS_SHAPE_CAPSULE, .radius = 0.3f, .half_height = 0.8f, .layer = 1, .mask = PHYS_LAYER_ALL };
    Entity c = thing(&s, (Vector3){ 0, 1.3f, 0 }, cap, 2);
    place(&s, c)->rotation = QuaternionFromAxisAngle((Vector3){ 0, 0, 1 }, 1.3f);
    sim_run(&s, 8);
    Vector3 up = Vector3RotateByQuaternion((Vector3){ 0, 1, 0 }, place(&s, c)->rotation);
    CHECK_NEAR(place(&s, c)->position.y, 0.3, 0.02);
    CHECK_NEAR(up.y, 0, 0.02);
    CHECK(rb_of(&s, c)->sleeping);
    sim_end(&s);
}

TEST(friction_and_bounce) {
    // Slope 0.3 rad (tan 0.309): friction 0.6 with 0.6 holds, 0.05 with 0.6 (0.17) slides at g (sin - mu cos)
    Sim s = sim(false);
    Entity slope = thing(&s, (Vector3){ 0 }, box((Vector3){ 30, 0.5f, 5 }), 0);
    place(&s, slope)->rotation = QuaternionFromAxisAngle((Vector3){ 0, 0, 1 }, 0.3f);
    Vector3 n = { -sinf(0.3f), cosf(0.3f), 0 };
    Entity e[2];
    for (int i = 0; i < 2; i++) {
        Vector3 p = Vector3Scale(n, 1.0f);
        p.z = i ? 2.0f : -2.0f;
        e[i] = thing(&s, p, box((Vector3){ 0.5f, 0.5f, 0.5f }), 3);
        place(&s, e[i])->rotation = place(&s, slope)->rotation;
        rb_of(&s, e[i])->linear_damping = 0;
    }
    rb_of(&s, e[1])->friction = 0.05f;
    sim_run(&s, 1);
    CHECK(Vector3Length(rb_of(&s, e[0])->velocity) < 0.02f);
    CHECK_NEAR(Vector3Length(rb_of(&s, e[1])->velocity), 9.81f * (sinf(0.3f) - sqrtf(0.03f) * cosf(0.3f)), 0.1);
    sim_end(&s);

    s = sim(true);
    Entity ball = thing(&s, (Vector3){ 0, 5.5f, 0 }, sphere(0.5f), 1);
    rb_of(&s, ball)->restitution = 0.8f;
    rb_of(&s, ball)->linear_damping = 0;
    sim_run(&s, 1.05f);
    float top = 0;
    for (int i = 0; i < 90; i++) { sim_run(&s, 1.0f / 60); top = fmaxf(top, place(&s, ball)->position.y - 0.5f); }
    CHECK_NEAR(top, 5 * 0.64f, 0.25);
    sim_end(&s);
}

// ---------- The two trees ----------

static float frand(unsigned *seed, float lo, float hi) {
    *seed = *seed * 1664525u + 1013904223u;
    return lo + (hi - lo) * (float)(*seed >> 8) / 16777216.0f;
}

// Things come, go, move, stop, get and lose bodies, in any order; queries always see what is there
TEST(trees_follow_every_change) {
    enum { N = 400 };
    Sim s = sim(false);
    Physics_SetMeshSource(s.p, cube_source, NULL);
    static Entity e[N];
    static float half[N];                                    // of a cube
    memset(e, 0, sizeof e);
    unsigned seed = 7;
    int wrong = 0, most_settled = 0;
    for (int round = 0; round < 300; round++) {
        int changes = round < 5 ? N : round % 50 < 25 ? 12 : 0;
        for (int c = 0; c < changes; c++) {
            int i = (int)frand(&seed, 0, N - 0.01f);
            float what = frand(&seed, 0, 1);
            if (!e[i]) {
                half[i] = frand(&seed, 0.1f, 1);
                Vector3 p = { frand(&seed, -20, 20), frand(&seed, -5, 5), frand(&seed, -20, 20) };
                CCollider col = box((Vector3){ half[i], half[i], half[i] });
                bool mesh = what < 0.2f;
                if (mesh) { col.shape = PHYS_SHAPE_MESH; strcpy(col.mesh, "cube.obj"); }
                e[i] = add(s.w, s.ids, p, col);
                if (mesh) place(&s, e[i])->scale = (Vector3){ 2 * half[i], 2 * half[i], 2 * half[i] };
                if (what > 0.7f) { make_body(s.w, s.ids, e[i], what > 0.9f ? 0.0f : 1.0f); rb_of(&s, e[i])->sleeping = true; }
            } else if (what < 0.4f) { Scene_DestroyTree(s.w, e[i]); e[i] = ENTITY_NULL; }
            else if (what < 0.8f) place(&s, e[i])->position.x += frand(&seed, -2, 2);
            else if (what < 0.9f && World_GetRaw(s.w, e[i], s.ids.rigid_body)) World_Remove(s.w, e[i], s.ids.rigid_body);
        }
        Scene_UpdateTransforms(s.w);
        Physics_Sync(s.p);
        int settled = Physics_GetStats(s.p).settled;
        if (settled > most_settled) most_settled = settled;
        for (int q = 0; q < 6; q++) {
            Vector3 c = { frand(&seed, -20, 20), frand(&seed, -5, 5), frand(&seed, -20, 20) };
            float r = frand(&seed, 0.5f, 5);
            PhysicsShape ball = PhysicsShape_Sphere(c, r);
            static Entity found[8192];
            int n = Physics_Overlap(s.p, &ball, NULL, found, 8192), listed = 0, real = 0;
            for (int i = 0; i < N; i++) {
                if (!e[i]) continue;
                Vector3 p = place(&s, e[i])->position, d = { fmaxf(fabsf(c.x - p.x) - half[i], 0), fmaxf(fabsf(c.y - p.y) - half[i], 0), fmaxf(fabsf(c.z - p.z) - half[i], 0) };
                float dist = Vector3Length(d);
                CCollider *col = World_Get(s.w, e[i], CCollider, s.ids.collider);
                if (col->shape == PHYS_SHAPE_MESH && fmaxf(fabsf(c.x - p.x), fmaxf(fabsf(c.y - p.y), fabsf(c.z - p.z))) < half[i]) continue;   // inside it: hollow
                if (fabsf(dist - r) < 1e-3f) continue;       // too close to call
                bool in = false;
                for (int k = 0; k < n && !in; k++) in = found[k] == e[i];
                listed += in;
                real += dist < r;
                wrong += in != (dist < r);
            }
            wrong += listed != real;
        }
    }
    CHECK_EQ_INT(wrong, 0);
    CHECK(most_settled > 50);
    sim_end(&s);
}

TEST(still_level_is_left_alone) {
    Sim s = sim(false);
    Entity e[300];
    for (int i = 0; i < 300; i++) e[i] = thing(&s, (Vector3){ (float)(i % 20) * 3, 0, (float)(i / 20) * 3 }, box((Vector3){ 1, 1, 1 }), 0);
    Entity ball = thing(&s, (Vector3){ 0, 1.5f, 0 }, sphere(0.5f), 1);
    sim_run(&s, 0.2f);
    PhysicsStats a = Physics_GetStats(s.p);
    CHECK_EQ_INT(a.settled, 300);
    CHECK_EQ_INT(a.colliders, 301);
    // A door moves: it leaves the settled tree and is still found; the rest stays
    for (int i = 0; i < 10; i++) { place(&s, e[5])->position.y += 0.5f; sim_run(&s, 1.0f / 60); }
    CHECK_EQ_INT(Physics_GetStats(s.p).settled, 299);
    PhysicsHit h;
    CHECK(Physics_Raycast(s.p, (Vector3){ 15, 20, 0 }, (Vector3){ 0, -1, 0 }, 50, NULL, &h));
    CHECK(h.entity == e[5]);
    CHECK_NEAR(h.point.y, 6, 1e-3);
    PhysicsFilter f = PHYS_FILTER_DEFAULT;
    f.flags = PHYS_QUERY_NO_STATIC;
    CHECK(!Physics_Raycast(s.p, (Vector3){ 15, 20, 0 }, (Vector3){ 0, -1, 0 }, 50, &f, &h));
    CHECK(Physics_Raycast(s.p, (Vector3){ 0, 20, 0 }, (Vector3){ 0, -1, 0 }, 50, &f, &h) && h.entity == ball);
    sim_end(&s);
}

int main(void) {
    RUN(shape_tests);
    RUN(world_queries);
    RUN(terrain_queries);
    RUN(body_falls_and_rests);
    RUN(body_on_terrain);
    RUN(tilted_box_settles);
    RUN(character);
    RUN(mesh_collider);
    RUN(mesh_ramp_speed);
    RUN(threads_match_one_thread);
    RUN(stacks_stand_and_sleep_together);
    RUN(sleepers_notice_the_world);
    RUN(sleepers_notice_terrain_edits);
    RUN(sleepers_notice_another_terrain);
    RUN(a_hit_wakes_and_pushes_at_once);
    RUN(fast_bodies_stop_at_thin_walls);
    RUN(seams_do_not_catch);
    RUN(boxes_rest_on_things_smaller_than_they_are);
    RUN(crossed_edges_hold);
    RUN(capsule_lies_down);
    RUN(friction_and_bounce);
    RUN(trees_follow_every_change);
    RUN(still_level_is_left_alone);
    return TEST_RESULT();
}
