// CharacterController and FollowCamera components over the physics world. Runs without a
// window (no keyboard: player_input is off, moves come from the component).
#include "test.h"
#include "engine/character.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include <raymath.h>

TEST(walk_jump_follow) {
    World *world = World_Create();
    SceneIds sids = Scene_Register(world);
    PhysicsIds pids = Physics_Register(world);
    CharacterIds ids = Character_Register(world);
    PhysicsWorld *physics = Physics_Create(world);

    Entity ground = Scene_Create(world, "Ground", ENTITY_NULL);
    CCollider *g = World_AddRaw(world, ground, pids.collider);
    g->shape = PHYS_SHAPE_BOX;
    g->half_extents = (Vector3){ 50, 0.5f, 50 };
    g->offset = (Vector3){ 0, -0.5f, 0 };                  // top at y = 0
    Entity wall = Scene_Create(world, "Wall", ENTITY_NULL);
    Scene_SetWorldPosition(world, wall, (Vector3){ 0, 1, -6 });
    CCollider *wc = World_AddRaw(world, wall, pids.collider);
    wc->shape = PHYS_SHAPE_BOX;
    wc->half_extents = (Vector3){ 5, 3, 0.5f };

    Entity me = Scene_Create(world, "Player", ENTITY_NULL);
    Scene_SetWorldPosition(world, me, (Vector3){ 0, 2, 0 });
    CCharacter *c = World_AddRaw(world, me, ids.character);
    CHECK(c && c->walk_speed > 0 && c->player_input);
    c->player_input = false;
    Entity cam = Scene_Create(world, "Camera", ENTITY_NULL);
    CFollowCamera *f = World_AddRaw(world, cam, ids.follow_camera);
    f->target = me;
    f->collide = false;

    float dt = 1.0f / 60;
    Scene_UpdateTransforms(world);
    for (int i = 0; i < 120; i++) { Physics_Simulate(physics, dt); Character_Update(world, physics, dt); }
    c = World_GetRaw(world, me, ids.character);
    CHECK(c->grounded);
    CHECK_NEAR(Scene_WorldPosition(world, me).y, 0, 0.05);        // fell onto the ground

    // Walks towards -Z for a second and stops at the wall (its face at z = -5.5)
    for (int i = 0; i < 180; i++) {
        c = World_GetRaw(world, me, ids.character);
        c->move = (Vector3){ 0, 0, -1 };
        Physics_Simulate(physics, dt);
        Character_Update(world, physics, dt);
    }
    Vector3 at = Scene_WorldPosition(world, me);
    CHECK(at.z < -4.5f && at.z > -5.5f);
    CTransform *t = World_GetRaw(world, me, sids.transform);       // faces the way it walked
    Vector3 fwd = Vector3RotateByQuaternion((Vector3){ 0, 0, -1 }, t->rotation);
    CHECK(fwd.z < -0.9f);

    // Jumps
    c = World_GetRaw(world, me, ids.character);
    c->move = (Vector3){ 0 };
    c->jump = true;
    float top = 0;
    for (int i = 0; i < 90; i++) {
        Physics_Simulate(physics, dt);
        Character_Update(world, physics, dt);
        float y = Scene_WorldPosition(world, me).y;
        if (y > top) top = y;
    }
    CHECK(top > 1.0f);                                        // 5 m/s up: about 1.27 m
    CHECK(World_Get(world, me, CCharacter, ids.character)->grounded);

    // The camera sits behind and above, looking the same way
    FollowCamera_Update(world, physics, dt);
    Vector3 eye = Scene_WorldPosition(world, cam);
    CHECK(eye.y > Scene_WorldPosition(world, me).y + 1.6f);
    CHECK(eye.z > Scene_WorldPosition(world, me).z + 2.0f);
    f = World_GetRaw(world, cam, ids.follow_camera);
    f->mode = FOLLOW_FIRST_PERSON;
    FollowCamera_Update(world, physics, dt);
    CHECK_NEAR(Vector3Distance(Scene_WorldPosition(world, cam), Vector3Add(Scene_WorldPosition(world, me), (Vector3){ 0, 1.6f, 0 })), 0, 1e-3);

    Physics_Destroy(physics);
    World_Destroy(world);
}

// A big sideways speed (a slide down a ramp, a push out of a wall) never becomes the walking speed
TEST(speed_is_capped) {
    World *world = World_Create();
    Scene_Register(world);
    PhysicsIds pids = Physics_Register(world);
    CharacterIds ids = Character_Register(world);
    PhysicsWorld *physics = Physics_Create(world);
    Entity ground = Scene_Create(world, "Ground", ENTITY_NULL);
    CCollider *g = World_AddRaw(world, ground, pids.collider);
    g->shape = PHYS_SHAPE_BOX;
    g->half_extents = (Vector3){ 500, 0.5f, 500 };
    g->offset = (Vector3){ 0, -0.5f, 0 };
    Entity me = Scene_Create(world, "Player", ENTITY_NULL);
    CCharacter *c = World_AddRaw(world, me, ids.character);
    c->player_input = false;
    Scene_UpdateTransforms(world);
    float dt = 1.0f / 60;
    for (int i = 0; i < 60; i++) { Physics_Simulate(physics, dt); Character_Update(world, physics, dt); }
    c = World_GetRaw(world, me, ids.character);
    c->velocity = (Vector3){ 60, 0, 0 };
    c->move = (Vector3){ 1, 0, 0 };
    Character_Update(world, physics, dt);
    c = World_GetRaw(world, me, ids.character);
    CHECK(c->velocity.x < fmaxf(c->walk_speed, c->run_speed) + 0.5f);
    Physics_Destroy(physics);
    World_Destroy(world);
}

int main(void) {
    RUN(walk_jump_follow);
    RUN(speed_is_capped);
    return TEST_RESULT();
}
