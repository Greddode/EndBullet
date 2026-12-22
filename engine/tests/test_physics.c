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
    return TEST_RESULT();
}
