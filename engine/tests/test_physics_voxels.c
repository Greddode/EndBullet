// Physics against voxel ground: bodies rest on it, rays and queries hit it, digging opens it. No window.
#include "test.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include "engine/voxelworld.h"
#include <math.h>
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

int main(void) {
    RUN(a_ball_comes_to_rest_on_flat_voxel_ground);
    RUN(rays_and_overlaps_see_voxel_ground_and_digging_opens_it);
    RUN(a_ball_rests_on_a_grid_that_was_moved);
    RUN(a_ball_rests_on_the_outside_of_a_round_world);
    return TEST_RESULT();
}
