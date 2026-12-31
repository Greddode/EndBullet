// Physics against voxel ground: bodies rest on it, rays and queries hit it, digging opens it. No window.
#include "test.h"
#include "engine/physics.h"
#include "engine/character.h"
#include "engine/scene.h"
#include "engine/voxelworld.h"
#include "engine/jobs.h"
#include <math.h>
#include <string.h>
#include <raymath.h>

static Entity add_sphere(World *world, PhysicsIds ids, Vector3 pos, float r) {
    Entity entity = Scene_Create(world, "ball", ENTITY_NULL);
    CTransform *t = World_Get(world, entity, CTransform, World_FindComponent(world, "Transform"));
    t->position = pos;
    CCollider *c = World_AddRaw(world, entity, ids.collider);
    *c = (CCollider){ .shape = PHYS_SHAPE_SPHERE, .radius = r, .layer = 1, .mask = PHYS_LAYER_ALL };
    CRigidBody *rb = World_AddRaw(world, entity, ids.rigid_body);
    *rb = (CRigidBody){ .mass = 1, .friction = 0.6f, .gravity_scale = 1, .linear_damping = 0.05f, .angular_damping = 0.1f };
    return entity;
}

static Entity make_ground(World *world, float height, bool sphere_world) {
    Entity e = Scene_Create(world, "Ground", ENTITY_NULL);
    CVoxelWorld *c = World_Add(world, e, CVoxelWorld, World_FindComponent(world, "VoxelWorld"));
    Reflect_SetDefaults(&CVoxelWorldType, c);
    c->generator = sphere_world ? VOXELGEN_SPHERE : VOXELGEN_FLAT;
    c->ground_height = height; c->amplitude = 0; c->water = false;
    c->view_chunks = 3; c->height_chunks = 3; c->depth_chunks = 2; c->background = false; c->lod1 = 0; c->lod2 = 0;
    return e;
}

static void load(World *world, Vector3 eye) {
    for (int i = 0; i < 40; i++) VoxelWorlds_Update(world, eye);       // a few chunks a frame
}

TEST(a_ball_comes_to_rest_on_flat_voxel_ground) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    Scene_Register(world);
    make_ground(world, 10, false);
    VoxelWorlds_SetPhysics(physics);
    load(world, (Vector3){ 8, 12, 8 });
    CHECK(Physics_Voxels(physics) != NULL);
    Entity ball = add_sphere(world, ids, (Vector3){ 8, 16, 8 }, 0.5f);
    Scene_UpdateTransforms(world);
    for (int i = 0; i < 300; i++) { VoxelWorlds_Update(world, (Vector3){ 8, 12, 8 }); Physics_Step(physics, 1.0f / 60, 1.0f / 60, 4); }
    float y = World_Get(world, ball, CTransform, World_FindComponent(world, "Transform"))->position.y;
    CHECK_NEAR(y, 9.375f + 0.5f, 0.15f);              // the meshed surface (see VoxelWorld_Raycast) plus the radius
    VoxelWorlds_SetPhysics(NULL);
    VoxelWorlds_FreeAll();
    Physics_Destroy(physics);
    World_Destroy(world);
}

TEST(rays_and_overlaps_see_voxel_ground_and_digging_opens_it) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    Physics_Register(world);
    Scene_Register(world);
    Entity g = make_ground(world, 10, false);
    VoxelWorlds_SetPhysics(physics);
    load(world, (Vector3){ 8, 12, 8 });
    PhysicsHit hit;
    CHECK(Physics_Raycast(physics, (Vector3){ 8, 20, 8 }, (Vector3){ 0, -1, 0 }, 30, NULL, &hit));
    CHECK(hit.terrain);
    CHECK_NEAR(hit.point.y, 9.375f, 0.1f);
    CHECK(hit.normal.y > 0.9f);                       // the ground faces up
    CHECK(!Physics_Raycast(physics, (Vector3){ 8, 20, 8 }, (Vector3){ 0, 1, 0 }, 30, NULL, &hit));
    PhysicsShape low = PhysicsShape_Sphere((Vector3){ 8, 9.5f, 8 }, 0.5f);
    PhysicsShape high = PhysicsShape_Sphere((Vector3){ 8, 14, 8 }, 0.5f);
    CHECK(Physics_OverlapTerrain(physics, &low));
    CHECK(!Physics_OverlapTerrain(physics, &high));
    VoxelWorld_Dig(world, g, 8, 9, 8, 4);             // a pit
    for (int i = 0; i < 5; i++) VoxelWorlds_Update(world, (Vector3){ 8, 12, 8 });
    CHECK(Physics_Raycast(physics, (Vector3){ 8, 20, 8 }, (Vector3){ 0, -1, 0 }, 30, NULL, &hit));
    CHECK(hit.point.y < 7.0f);                        // the ray now goes down into the pit
    VoxelWorlds_SetPhysics(NULL);
    VoxelWorlds_FreeAll();
    Physics_Destroy(physics);
    World_Destroy(world);
}

TEST(a_ball_rests_on_the_outside_of_a_round_world) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    Scene_Register(world);
    make_ground(world, 20, true);
    VoxelWorlds_SetPhysics(physics);
    load(world, (Vector3){ 0, 24, 0 });
    Entity ball = add_sphere(world, ids, (Vector3){ 0, 28, 0 }, 0.5f);
    Scene_UpdateTransforms(world);
    CRigidBody *rb = World_GetRaw(world, ball, World_FindComponent(world, "RigidBody"));
    rb->gravity_scale = 1;
    for (int i = 0; i < 240; i++) { VoxelWorlds_Update(world, (Vector3){ 0, 24, 0 }); Physics_Step(physics, 1.0f / 60, 1.0f / 60, 4); }
    float y = World_Get(world, ball, CTransform, World_FindComponent(world, "Transform"))->position.y;
    CHECK(y > 19.0f && y < 22.0f);                    // on top of the planet, not inside it or fallen through
    VoxelWorlds_SetPhysics(NULL);
    VoxelWorlds_FreeAll();
    Physics_Destroy(physics);
    World_Destroy(world);
}

// Digging, filling and undoing wake who rests there; ground that is unloaded for a while does not
static void check_sleepers(bool background) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    Scene_Register(world);
    Entity g = make_ground(world, 16.6f, false);         // the surface is just under a chunk border: the balls are in another chunk than their ground
    World_Get(world, g, CVoxelWorld, World_FindComponent(world, "VoxelWorld"))->background = background;
    VoxelWorlds_SetPhysics(physics);
    Vector3 eye = { 8, 18, 8 }, away = { 400, 18, 8 };
    ComponentId tid = World_FindComponent(world, "Transform");
    for (int i = 0; i < 400; i++) VoxelWorlds_Update(world, eye);
    PhysicsHit hit;
    CHECK(Physics_Raycast(physics, (Vector3){ 8, 30, 8 }, (Vector3){ 0, -1, 0 }, 30, NULL, &hit));
    float top = hit.point.y;
    Entity a = add_sphere(world, ids, (Vector3){ 8, top + 0.5f, 8 }, 0.5f);
    Entity b = add_sphere(world, ids, (Vector3){ 28, top + 0.5f, 8 }, 0.5f);
    Scene_UpdateTransforms(world);
#define ASLEEP(e) World_Get(world, e, CRigidBody, ids.rigid_body)->sleeping
#define Y(e) World_Get(world, e, CTransform, tid)->position.y
#define GO(eye, n) for (int i_ = 0; i_ < (n); i_++) { VoxelWorlds_Update(world, eye); Physics_Simulate(physics, 1.0f / 60); }
    GO(eye, 180);
    CHECK(ASLEEP(a) && ASLEEP(b));
    // Unloaded and back: they lie where they were
    GO(away, 200);
    CHECK(!Physics_Raycast(physics, (Vector3){ 12, 30, 8 }, (Vector3){ 0, -1, 0 }, 30, NULL, &hit));
    CHECK(ASLEEP(a) && ASLEEP(b));
    GO(eye, 400);
    CHECK(ASLEEP(a) && ASLEEP(b));
    CHECK_NEAR(Y(a), top + 0.5f, 0.05f);
    // Dug away under one of them
    VoxelWorld_Dig(world, g, 8, top - 1, 8, 4);
    GO(eye, 20);
    CHECK(!ASLEEP(a) && ASLEEP(b));
    GO(eye, 300);
    CHECK(Y(a) < top - 1.5f);
    // Dug while nothing is loaded there: it falls once the ground is back, onto it and not through
    GO(away, 200);
    CHECK(ASLEEP(b));
    VoxelWorld_Dig(world, g, 28, top - 1, 8, 4);
    GO(away, 60);
    CHECK_NEAR(Y(b), top + 0.5f, 0.05f);
    GO(eye, 700);
    CHECK(Y(b) < top - 1.5f && Y(b) > top - 7);
    VoxelWorlds_SetPhysics(NULL);
    VoxelWorlds_FreeAll();
    Physics_Destroy(physics);
    World_Destroy(world);
}

TEST(sleepers_notice_voxel_edits) {
    check_sleepers(false);
    Jobs_Init(2);
    check_sleepers(true);
    Jobs_Shutdown();
}

TEST(a_ball_rests_on_a_grid_that_was_moved) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    Scene_Register(world);
    Entity g = make_ground(world, 10, false);
    CTransform *t = World_Get(world, g, CTransform, World_FindComponent(world, "Transform"));
    t->position = (Vector3){ 100, 40, -30 };
    Scene_UpdateTransforms(world);
    VoxelWorlds_SetPhysics(physics);
    Vector3 eye = { 108, 52, -22 };
    for (int i = 0; i < 40; i++) VoxelWorlds_Update(world, eye);
    PhysicsHit hit;
    CHECK(Physics_Raycast(physics, (Vector3){ 108, 70, -22 }, (Vector3){ 0, -1, 0 }, 40, NULL, &hit));
    CHECK_NEAR(hit.point.y, 49.375f, 0.1f);
    Entity ball = add_sphere(world, ids, (Vector3){ 108, 56, -22 }, 0.5f);
    Scene_UpdateTransforms(world);
    for (int i = 0; i < 300; i++) { VoxelWorlds_Update(world, eye); Physics_Step(physics, 1.0f / 60, 1.0f / 60, 4); }
    float y = World_Get(world, ball, CTransform, World_FindComponent(world, "Transform"))->position.y;
    CHECK_NEAR(y, 49.375f + 0.5f, 0.15f);
    VoxelWorlds_SetPhysics(NULL);
    VoxelWorlds_FreeAll();
    Physics_Destroy(physics);
    World_Destroy(world);
}

// A grid that slides and turns carries what stands on it, and leaves alone what does not
TEST(a_moving_grid_carries_what_stands_on_it) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    Scene_Register(world);
    Entity g = make_ground(world, 10, false);
    ComponentId tid = World_FindComponent(world, "Transform");
    CTransform *gt = World_Get(world, g, CTransform, tid);
    Scene_UpdateTransforms(world);
    VoxelWorlds_SetPhysics(physics);
    Vector3 eye = { 8, 12, 8 };
    for (int i = 0; i < 40; i++) VoxelWorlds_Update(world, eye);
    Entity ball = add_sphere(world, ids, (Vector3){ 8, 10.4f, 8 }, 0.5f);
    Entity high = add_sphere(world, ids, (Vector3){ 4, 300, 4 }, 0.5f);
    Scene_UpdateTransforms(world);
    for (int i = 0; i < 120; i++) { VoxelWorlds_Carry(world, physics); Scene_UpdateTransforms(world); Physics_Step(physics, 1.0f / 60, 1.0f / 60, 4); VoxelWorlds_Update(world, eye); }
    Vector3 at = Scene_WorldPosition(world, ball);
    CHECK_NEAR(at.y, 9.375f + 0.5f, 0.15f);
    Vector3 high_before = Scene_WorldPosition(world, high);
    float x0 = at.x;
    for (int i = 0; i < 60; i++) {                                  // slide 6 m along x
        gt->position.x += 0.1f;
        VoxelWorlds_Carry(world, physics); Scene_UpdateTransforms(world);
        Physics_Step(physics, 1.0f / 60, 1.0f / 60, 4);
        VoxelWorlds_Update(world, eye);
    }
    at = Scene_WorldPosition(world, ball);
    CHECK_NEAR(at.x - x0, 6.0f, 0.4f);
    CHECK_NEAR(at.y, 9.375f + 0.5f, 0.2f);
    CHECK(Scene_WorldPosition(world, high).y < high_before.y);     // still falling
    CHECK(fabsf(Scene_WorldPosition(world, high).x - 4) < 0.05f);   // and not taken along
    for (int i = 0; i < 90; i++) {                                  // turn it a quarter turn about its own origin
        gt->rotation = QuaternionFromAxisAngle((Vector3){ 0, 1, 0 }, (i + 1) * (PI / 2) / 90);
        VoxelWorlds_Carry(world, physics); Scene_UpdateTransforms(world);
        Physics_Step(physics, 1.0f / 60, 1.0f / 60, 4);
        VoxelWorlds_Update(world, eye);
    }
    at = Scene_WorldPosition(world, ball);
    Vector3 rel = { at.x - gt->position.x, at.y, at.z - gt->position.z };
    CHECK_NEAR(rel.x, 8.0f * cosf(PI / 2) + 8.0f * sinf(PI / 2), 0.5f);   // (8, 8) turned a quarter about the origin: (8, -8)
    CHECK_NEAR(rel.z, -8.0f * sinf(PI / 2) + 8.0f * cosf(PI / 2) - 0.0f, 0.5f);
    CHECK_NEAR(at.y, 9.375f + 0.5f, 0.2f);
    VoxelWorlds_SetPhysics(NULL);
    VoxelWorlds_FreeAll();
    Physics_Destroy(physics);
    World_Destroy(world);
}

TEST(a_character_standing_on_a_moving_grid_goes_with_it) {
    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    Physics_Register(world);
    Scene_Register(world);
    CharacterIds cids = Character_Register(world);
    Entity g = make_ground(world, 10, false);
    ComponentId tid = World_FindComponent(world, "Transform");
    CTransform *gt = World_Get(world, g, CTransform, tid);
    Scene_UpdateTransforms(world);
    VoxelWorlds_SetPhysics(physics);
    Vector3 eye = { 8, 12, 8 };
    for (int i = 0; i < 40; i++) VoxelWorlds_Update(world, eye);
    Entity who = Scene_Create(world, "who", ENTITY_NULL);
    World_Get(world, who, CTransform, tid)->position = (Vector3){ 8, 9.375f, 8 };
    CCharacter *c = World_AddRaw(world, who, cids.character);
    memset(c, 0, sizeof *c);
    c->radius = 0.35f; c->height = 1.8f; c->grounded = true;
    Scene_UpdateTransforms(world);
    for (int i = 0; i < 30; i++) { gt->position.z -= 0.1f; VoxelWorlds_Carry(world, physics); Scene_UpdateTransforms(world); VoxelWorlds_Update(world, eye); }
    Vector3 at = Scene_WorldPosition(world, who);
    CHECK_NEAR(at.z, 8.0f - 2.9f, 0.2f);                 // the first frame only learns where the grid is
    CHECK_NEAR(at.y, 9.375f, 0.05f);
    c->grounded = false;                                // in the air it stays where it is
    float z = at.z;
    for (int i = 0; i < 10; i++) { gt->position.z -= 0.1f; VoxelWorlds_Carry(world, physics); Scene_UpdateTransforms(world); VoxelWorlds_Update(world, eye); }
    CHECK_NEAR(Scene_WorldPosition(world, who).z, z, 0.001f);
    VoxelWorlds_SetPhysics(NULL);
    VoxelWorlds_FreeAll();
    Physics_Destroy(physics);
    World_Destroy(world);
}

int main(void) {
    RUN(a_ball_comes_to_rest_on_flat_voxel_ground);
    RUN(rays_and_overlaps_see_voxel_ground_and_digging_opens_it);
    RUN(sleepers_notice_voxel_edits);
    RUN(a_ball_rests_on_a_grid_that_was_moved);
    RUN(a_ball_rests_on_the_outside_of_a_round_world);
    RUN(a_moving_grid_carries_what_stands_on_it);
    RUN(a_character_standing_on_a_moving_grid_goes_with_it);
    return TEST_RESULT();
}
