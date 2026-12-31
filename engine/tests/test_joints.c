// Physics joints: hinges, balls, sliders, ropes, springs, welds, limits, motors, breaking,
// and how they hold up (chains, heavy against light, stacks, a car). Runs without a window.
#include "test.h"
#include "engine/physics.h"
#include "engine/jobs.h"
#include "engine/scene.h"
#include <math.h>
#include <raymath.h>
#include <stdlib.h>
#include <string.h>

#define DT (1.0f / 60.0f)

typedef struct { World *world; PhysicsWorld *physics; PhysicsIds ids; ComponentId transform; } Scene;

static Scene make(void) {
    Scene s;
    s.world = World_Create();
    s.physics = Physics_Create(s.world);
    s.ids = Physics_Register(s.world);
    s.transform = World_FindComponent(s.world, "Transform");
    return s;
}

static void done(Scene *s) { Physics_Destroy(s->physics); World_Destroy(s->world); }

static void place(Scene *s, Entity e, Vector3 pos, Quaternion rot) {
    CTransform *t = World_Get(s->world, e, CTransform, s->transform);
    t->position = pos;
    t->rotation = rot;
}

static Vector3 pos_of(Scene *s, Entity e) { return World_Get(s->world, e, CTransform, s->transform)->position; }

static Entity body(Scene *s, CCollider col, Vector3 pos, float mass) {
    Entity e = Scene_Create(s->world, "body", ENTITY_NULL);
    place(s, e, pos, QuaternionIdentity());
    col.layer = 1;
    col.mask = PHYS_LAYER_ALL;
    *(CCollider *)World_AddRaw(s->world, e, s->ids.collider) = col;
    if (mass > 0)
        *(CRigidBody *)World_AddRaw(s->world, e, s->ids.rigid_body) =
            (CRigidBody){ .mass = mass, .friction = 0.6f, .gravity_scale = 1, .linear_damping = 0.01f, .angular_damping = 0.01f };
    return e;
}

static CCollider box(Vector3 he) { return (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = he }; }
static CCollider ball(float r) { return (CCollider){ .shape = PHYS_SHAPE_SPHERE, .radius = r }; }

static CRigidBody *rb(Scene *s, Entity e) { return World_GetRaw(s->world, e, s->ids.rigid_body); }

// Sets a body's speeds (and wakes it: one that sat still has gone to sleep)
static void kick(Scene *s, Entity e, Vector3 v, Vector3 w) {
    rb(s, e)->velocity = v;
    rb(s, e)->angular_velocity = w;
    Physics_WakeBody(s->physics, e);
}

static Entity joint(Scene *s, PhysicsJointType type, Vector3 pos, Quaternion rot, Entity a, Entity b) {
    Entity e = Scene_Create(s->world, "joint", ENTITY_NULL);
    place(s, e, pos, rot);
    CJoint *j = World_AddRaw(s->world, e, s->ids.joint);
    *j = *(const CJoint *)CJointType.defaults;
    j->type = type;
    j->a = a;
    j->b = b;
    return e;
}

static CJoint *jd(Scene *s, Entity e) { return World_GetRaw(s->world, e, s->ids.joint); }

static void run(Scene *s, float seconds) {
    Scene_UpdateTransforms(s->world);
    for (int i = 0; i < (int)(seconds / DT); i++) Physics_Simulate(s->physics, DT);
}

// A static floor top at y = 0
static Entity floor_box(Scene *s) { return body(s, box((Vector3){ 50, 1, 50 }), (Vector3){ 0, -1, 0 }, 0); }

TEST(registered) {
    Scene s = make();
    CHECK(s.ids.joint != COMPONENT_NONE);
    CHECK(World_FindComponent(s.world, "Joint") == s.ids.joint);
    done(&s);
}

// A door on a vertical hinge: hangs from the hinge without sagging, and swings on a push
TEST(hinge_door_holds_and_swings) {
    Scene s = make();
    Entity door = body(&s, box((Vector3){ 0.5f, 1, 0.05f }), (Vector3){ 0.5f, 0, 0 }, 20);
    joint(&s, PHYS_JOINT_HINGE, (Vector3){ 0, 0, 0 }, QuaternionIdentity(), door, ENTITY_NULL);
    run(&s, 3);
    Vector3 p = pos_of(&s, door);
    CHECK_NEAR(p.y, 0, 0.02);                       // gravity does not pull it down
    CHECK_NEAR(Vector3Length((Vector3){ p.x, 0, p.z }), 0.5, 0.02);
    kick(&s, door, (Vector3){ 0 }, (Vector3){ 0, 3, 0 });
    run(&s, 1);
    p = pos_of(&s, door);
    CHECK_NEAR(Vector3Length((Vector3){ p.x, 0, p.z }), 0.5, 0.03);   // still on its circle
    CHECK_NEAR(p.y, 0, 0.03);
    CHECK(fabsf(p.z) > 0.05f || p.x < 0.45f);       // it did turn
    done(&s);
}

static float door_angle(Scene *s, Entity door) {
    Vector3 p = pos_of(s, door);
    return atan2f(-p.z, p.x);                       // about +Y: from +X toward -Z is positive
}

TEST(hinge_limits_and_motor) {
    Scene s = make();
    Entity door = body(&s, box((Vector3){ 0.5f, 1, 0.05f }), (Vector3){ 0.5f, 0, 0 }, 20);
    Entity h = joint(&s, PHYS_JOINT_HINGE, (Vector3){ 0, 0, 0 }, QuaternionIdentity(), door, ENTITY_NULL);
    CJoint *j = jd(&s, h);
    j->limit = true;
    j->angle_min = -0.5f;
    j->angle_max = 0.8f;
    kick(&s, door, (Vector3){ 0 }, (Vector3){ 0, 6, 0 });
    float hi = -9;
    Scene_UpdateTransforms(s.world);
    for (int i = 0; i < 120; i++) { Physics_Simulate(s.physics, DT); hi = fmaxf(hi, door_angle(&s, door)); }
    CHECK(hi < 0.8f + 0.06f);
    CHECK(hi > 0.7f);                               // it reached the stop
    kick(&s, door, (Vector3){ 0 }, (Vector3){ 0, -9, 0 });
    float lo = 9;
    for (int i = 0; i < 120; i++) { Physics_Simulate(s.physics, DT); lo = fminf(lo, door_angle(&s, door)); }
    CHECK(lo > -0.5f - 0.06f);
    CHECK(lo < -0.4f);
    // A motor drives it to the other stop
    j->motor = true;
    j->motor_speed = 2;
    j->motor_force = 1000;
    Physics_WakeBody(s.physics, door);
    run(&s, 2);
    CHECK_NEAR(door_angle(&s, door), 0.8, 0.06);
    done(&s);
}

TEST(ball_pendulum_keeps_its_length) {
    Scene s = make();
    Entity bob = body(&s, ball(0.2f), (Vector3){ 1.5f, 5, 0 }, 2);
    joint(&s, PHYS_JOINT_BALL, (Vector3){ 0, 5, 0 }, QuaternionIdentity(), bob, ENTITY_NULL);
    Scene_UpdateTransforms(s.world);
    float worst = 0, lowest = 9;
    for (int i = 0; i < 600; i++) {
        Physics_Simulate(s.physics, DT);
        Vector3 p = pos_of(&s, bob);
        worst = fmaxf(worst, fabsf(Vector3Distance(p, (Vector3){ 0, 5, 0 }) - 1.5f));
        lowest = fminf(lowest, p.y);
    }
    CHECK(worst < 0.04f);
    CHECK(lowest < 3.6f && lowest > 3.4f);          // swung through the bottom, no lower
    done(&s);
}

TEST(rope_catches_a_fall) {
    Scene s = make();
    Entity b = body(&s, ball(0.2f), (Vector3){ 0, 4, 0 }, 5);          // 1 m below the anchor, rope 2 m
    Entity r = joint(&s, PHYS_JOINT_ROPE, (Vector3){ 0, 4, 0 }, QuaternionIdentity(), b, ENTITY_NULL);
    CJoint *j = jd(&s, r);
    j->anchor_b = (Vector3){ 0, 5, 0 };
    j->distance_max = 2;
    Scene_UpdateTransforms(s.world);
    float worst = 0, lowest = 9;
    for (int i = 0; i < 300; i++) {
        Physics_Simulate(s.physics, DT);
        worst = fmaxf(worst, Vector3Distance(pos_of(&s, b), (Vector3){ 0, 5, 0 }));
        lowest = fminf(lowest, pos_of(&s, b).y);
    }
    CHECK(worst < 2.08f);                           // it fell, and the rope stopped it
    CHECK(lowest < 3.1f);
    CHECK_NEAR(pos_of(&s, b).y, 3, 0.1);
    CHECK_NEAR(jd(&s, r)->force, 49, 10);           // holds its weight
    done(&s);
}

TEST(rod_keeps_distance_both_ways) {
    Scene s = make();
    Entity b = body(&s, ball(0.2f), (Vector3){ 2, 5, 0 }, 5);
    Entity r = joint(&s, PHYS_JOINT_ROPE, (Vector3){ 2, 5, 0 }, QuaternionIdentity(), b, ENTITY_NULL);
    CJoint *j = jd(&s, r);
    j->anchor_b = (Vector3){ 0, 5, 0 };
    j->distance_min = j->distance_max = 2;
    kick(&s, b, (Vector3){ -6, 0, 0 }, (Vector3){ 0 });    // pushed toward the anchor
    Scene_UpdateTransforms(s.world);
    float lo = 9, hi = 0;
    for (int i = 0; i < 240; i++) {
        Physics_Simulate(s.physics, DT);
        float d = Vector3Distance(pos_of(&s, b), (Vector3){ 0, 5, 0 });
        lo = fminf(lo, d); hi = fmaxf(hi, d);
    }
    CHECK(lo > 1.92f);
    CHECK(hi < 2.08f);
    done(&s);
}

TEST(spring_settles_at_its_stretch) {
    Scene s = make();
    Entity b = body(&s, ball(0.2f), (Vector3){ 0, 4, 0 }, 3);
    Entity sp = joint(&s, PHYS_JOINT_SPRING, (Vector3){ 0, 4, 0 }, QuaternionIdentity(), b, ENTITY_NULL);
    CJoint *j = jd(&s, sp);
    j->anchor_b = (Vector3){ 0, 5, 0 };
    j->rest_length = 1;
    j->frequency = 2;
    j->damping_ratio = 1;
    run(&s, 5);
    float w = 2 * PI * 2, stretch = 9.81f / (w * w);
    CHECK_NEAR(5 - pos_of(&s, b).y, 1 + stretch, 0.03);
    // A stiffer spring on the same body stretches less
    Scene t = make();
    Entity b2 = body(&t, ball(0.2f), (Vector3){ 0, 4, 0 }, 3);
    Entity s2 = joint(&t, PHYS_JOINT_SPRING, (Vector3){ 0, 4, 0 }, QuaternionIdentity(), b2, ENTITY_NULL);
    jd(&t, s2)->anchor_b = (Vector3){ 0, 5, 0 };
    jd(&t, s2)->rest_length = 1;
    jd(&t, s2)->frequency = 6;
    jd(&t, s2)->damping_ratio = 1;
    run(&t, 5);
    CHECK(5 - pos_of(&t, b2).y < 1 + stretch * 0.4f);
    done(&s);
    done(&t);
}

// A slider along X: gravity does not move it, a motor drives it to the stop
TEST(slider_motor_and_limits) {
    Scene s = make();
    Entity blk = body(&s, box((Vector3){ 0.3f, 0.3f, 0.3f }), (Vector3){ 0, 2, 0 }, 10);
    Quaternion to_x = QuaternionFromAxisAngle((Vector3){ 0, 0, 1 }, -PI / 2);    // local Y -> +X
    Entity sl = joint(&s, PHYS_JOINT_SLIDER, (Vector3){ 0, 2, 0 }, to_x, blk, ENTITY_NULL);
    CJoint *j = jd(&s, sl);
    j->limit = true;
    j->distance_min = -0.5f;
    j->distance_max = 1.2f;
    run(&s, 2);
    Vector3 p = pos_of(&s, blk);
    CHECK_NEAR(p.y, 2, 0.02);                       // held against gravity
    CHECK_NEAR(p.x, 0, 0.02);
    j->motor = true;
    j->motor_speed = 1;
    j->motor_force = 500;
    Physics_WakeBody(s.physics, blk);
    run(&s, 3);
    p = pos_of(&s, blk);
    CHECK_NEAR(p.x, 1.2, 0.05);                     // stopped by the limit
    CHECK_NEAR(p.y, 2, 0.03);
    CHECK_NEAR(p.z, 0, 0.03);
    done(&s);
}

TEST(fixed_welds_two_bodies) {
    Scene s = make();
    floor_box(&s);
    Entity a = body(&s, box((Vector3){ 0.5f, 0.5f, 0.5f }), (Vector3){ 0, 3, 0 }, 5);
    Entity b = body(&s, box((Vector3){ 0.5f, 0.5f, 0.5f }), (Vector3){ 1.2f, 3.2f, 0 }, 5);
    joint(&s, PHYS_JOINT_FIXED, (Vector3){ 0.6f, 3.1f, 0 }, QuaternionIdentity(), a, b);
    rb(&s, a)->angular_velocity = (Vector3){ 1, 2, 3 };
    run(&s, 4);
    Vector3 d = Vector3Subtract(pos_of(&s, b), pos_of(&s, a));
    Quaternion ra = World_Get(s.world, a, CTransform, s.transform)->rotation;
    Quaternion rbq = World_Get(s.world, b, CTransform, s.transform)->rotation;
    CHECK_NEAR(Vector3Length(d), Vector3Length((Vector3){ 1.2f, 0.2f, 0 }), 0.03);
    CHECK(fabsf(ra.x * rbq.x + ra.y * rbq.y + ra.z * rbq.z + ra.w * rbq.w) > 0.998f);       // still turned the same way
    done(&s);
}

TEST(joined_bodies_do_not_collide_unless_asked) {
    for (int pass = 0; pass < 2; pass++) {
        Scene s = make();
        Entity a = body(&s, box((Vector3){ 0.5f, 0.5f, 0.5f }), (Vector3){ 0, 10, 0 }, 1);
        Entity b = body(&s, box((Vector3){ 0.5f, 0.5f, 0.5f }), (Vector3){ 0.4f, 10, 0 }, 1);     // overlapping
        rb(&s, a)->gravity_scale = rb(&s, b)->gravity_scale = 0;
        Entity h = joint(&s, PHYS_JOINT_BALL, (Vector3){ 0.2f, 10, 0 }, QuaternionIdentity(), a, b);
        jd(&s, h)->collide_connected = pass == 1;
        run(&s, 1);
        float gap = Vector3Distance(pos_of(&s, a), pos_of(&s, b));
        if (pass == 0) CHECK_NEAR(gap, 0.4, 0.02);
        else CHECK(gap > 0.48f);                     // pushed apart: the contact strains the joint
        done(&s);
    }
}

TEST(joint_breaks_under_load) {
    float limits[2] = { 500, 5000 };
    for (int i = 0; i < 2; i++) {
        Scene s = make();
        Entity w = body(&s, ball(0.3f), (Vector3){ 0, 4, 0 }, 100);       // 981 N
        Entity h = joint(&s, PHYS_JOINT_BALL, (Vector3){ 0, 5, 0 }, QuaternionIdentity(), w, ENTITY_NULL);
        jd(&s, h)->break_force = limits[i];
        run(&s, 2);
        if (i == 0) { CHECK(jd(&s, h)->broken); CHECK(pos_of(&s, w).y < 0); }
        else { CHECK(!jd(&s, h)->broken); CHECK_NEAR(pos_of(&s, w).y, 4, 0.05); CHECK_NEAR(jd(&s, h)->force, 981, 120); }
        done(&s);
    }
}

TEST(sleeping_bodies_wake_together) {
    Scene s = make();
    Entity a = body(&s, box((Vector3){ 0.5f, 0.5f, 0.5f }), (Vector3){ 0, 3, 0 }, 1);
    Entity b = body(&s, box((Vector3){ 0.5f, 0.5f, 0.5f }), (Vector3){ 3, 3, 0 }, 1);
    joint(&s, PHYS_JOINT_ROPE, (Vector3){ 0, 3, 0 }, QuaternionIdentity(), a, b);
    Scene_UpdateTransforms(s.world);
    rb(&s, b)->sleeping = true;
    Physics_Simulate(s.physics, DT);
    CHECK(!rb(&s, b)->sleeping);                     // a is awake and falling
    done(&s);
}

TEST(resting_joint_sleeps) {
    Scene s = make();
    Entity b = body(&s, ball(0.2f), (Vector3){ 0, 4, 0 }, 2);
    joint(&s, PHYS_JOINT_BALL, (Vector3){ 0, 5, 0 }, QuaternionIdentity(), b, ENTITY_NULL);
    CRigidBody *r = rb(&s, b);
    r->linear_damping = 2;
    r->angular_damping = 2;
    run(&s, 12);
    CHECK(r->sleeping);
    CHECK_NEAR(pos_of(&s, b).y, 4, 0.02);
    done(&s);
}

// A chain of 20 links hung from a point holds together and hangs straight down
TEST(chain_holds) {
    Scene s = make();
    enum { N = 20 };
    Entity link[N];
    float len = 0.5f;
    Entity prev = ENTITY_NULL;
    for (int i = 0; i < N; i++) {
        link[i] = body(&s, box((Vector3){ 0.05f, len * 0.5f - 0.02f, 0.05f }), (Vector3){ 0.5f + i * 0.0f, 10 - len * (i + 0.5f), 0 }, 1);
        joint(&s, PHYS_JOINT_BALL, (Vector3){ 0.5f, 10 - len * i, 0 }, QuaternionIdentity(), link[i], prev);
        prev = link[i];
    }
    run(&s, 6);
    float worst = 0;
    for (int i = 1; i < N; i++) worst = fmaxf(worst, fabsf(Vector3Distance(pos_of(&s, link[i]), pos_of(&s, link[i - 1])) - len));
    CHECK(worst < 0.03f);
    CHECK_NEAR(pos_of(&s, link[N - 1]).y, 10 - len * (N - 0.5f), 0.1);
    done(&s);
}

// A body 100 times heavier than the links that hold it
// A weight 20 times a link's, let go with the chain level: it swings and the chain holds
TEST(heavy_end_swings) {
    Scene s = make();
    Entity last = ENTITY_NULL;
    for (int i = 0; i <= 20; i++) {
        float x = 0.2f + 0.4f * (float)i;
        Entity e = body(&s, i < 20 ? box((Vector3){ 0.2f, 0.06f, 0.06f }) : ball(0.2f), (Vector3){ x, 0, 0 }, i < 20 ? 1.0f : 20.0f);
        joint(&s, PHYS_JOINT_BALL, (Vector3){ x - 0.2f, 0, 0 }, QuaternionIdentity(), e, last);
        last = e;
    }
    float longest = 0;
    for (int i = 0; i < 40; i++) { run(&s, 0.1f); longest = fmaxf(longest, Vector3Length(pos_of(&s, last))); }
    CHECK(longest < 8.2f * 1.08f);
    CHECK(longest > 8.0f);
    done(&s);
}

TEST(heavy_on_light_chain) {
    Scene s = make();
    enum { N = 8 };
    Entity prev = ENTITY_NULL, last = ENTITY_NULL;
    float len = 0.5f;
    for (int i = 0; i < N; i++) {
        Entity l = body(&s, box((Vector3){ 0.05f, len * 0.5f - 0.02f, 0.05f }), (Vector3){ 0, 10 - len * (i + 0.5f), 0 }, 1);
        joint(&s, PHYS_JOINT_BALL, (Vector3){ 0, 10 - len * i, 0 }, QuaternionIdentity(), l, prev);
        prev = last = l;
    }
    Entity weight = body(&s, ball(0.3f), (Vector3){ 0, 10 - len * N - 0.3f, 0 }, 100);
    joint(&s, PHYS_JOINT_BALL, (Vector3){ 0, 10 - len * N, 0 }, QuaternionIdentity(), weight, last);
    run(&s, 5);
    float hang = 10 - len * N - 0.3f;
    CHECK(pos_of(&s, weight).y > hang - 0.5f);       // stretches, but holds
    CHECK(pos_of(&s, weight).y < hang + 0.05f);
    done(&s);
}

// A pendulum swinging beside a stack: the stack stays up with joints in the scene
TEST(stack_stays_up_with_joints) {
    Scene s = make();
    floor_box(&s);
    Entity top = ENTITY_NULL;
    for (int i = 0; i < 8; i++) top = body(&s, box((Vector3){ 0.5f, 0.5f, 0.5f }), (Vector3){ 0, 0.5f + i * 1.0f, 0 }, 5);
    Entity bob = body(&s, ball(0.2f), (Vector3){ 5, 4, 0 }, 3);
    joint(&s, PHYS_JOINT_BALL, (Vector3){ 5, 6, 0 }, QuaternionIdentity(), bob, ENTITY_NULL);
    run(&s, 5);
    Vector3 p = pos_of(&s, top);
    CHECK_NEAR(p.y, 7.5, 0.1);
    CHECK_NEAR(p.x, 0, 0.05);
    done(&s);
}

// A car: a heavy chassis on four wheels on hinges, driven by motors
TEST(car_drives) {
    Scene s = make();
    floor_box(&s);
    Entity chassis = body(&s, box((Vector3){ 1.0f, 0.2f, 0.5f }), (Vector3){ 0, 0.6f, 0 }, 400);
    Quaternion axle = QuaternionFromAxisAngle((Vector3){ 1, 0, 0 }, PI / 2);      // local Y -> +Z
    Entity wheels[4];
    for (int i = 0; i < 4; i++) {
        float x = (i & 1) ? 0.8f : -0.8f, z = (i & 2) ? 0.65f : -0.65f;
        wheels[i] = body(&s, ball(0.3f), (Vector3){ x, 0.3f, z }, 20);
        rb(&s, wheels[i])->friction = 1;
        Entity h = joint(&s, PHYS_JOINT_HINGE, (Vector3){ x, 0.3f, z }, axle, wheels[i], chassis);
        jd(&s, h)->motor = true;
        jd(&s, h)->motor_speed = -8;                  // about the +Z axis, negative rolls toward +X
        jd(&s, h)->motor_force = 400;
    }
    run(&s, 4);
    Vector3 p = pos_of(&s, chassis);
    CHECK(fabsf(p.x) > 3.0f);                         // it drove
    CHECK_NEAR(p.y, 0.6, 0.15);                       // and stayed on its wheels
    CHECK(fabsf(p.z) < 0.5f);
    done(&s);
}

TEST(same_result_every_time) {
    Vector3 first = { 0 };
    for (int pass = 0; pass < 3; pass++) {
        if (pass == 2) Jobs_Init(4);                  // and with the contacts found on four threads
        Scene s = make();
        Entity prev = ENTITY_NULL, last = ENTITY_NULL;
        for (int i = 0; i < 6; i++) {
            Entity l = body(&s, box((Vector3){ 0.05f, 0.23f, 0.05f }), (Vector3){ 0.5f * i + 0.25f, 5, 0 }, 1);
            joint(&s, PHYS_JOINT_HINGE, (Vector3){ 0.5f * i, 5, 0 }, QuaternionFromAxisAngle((Vector3){ 1, 0, 0 }, PI / 2), l, prev);
            prev = last = l;
        }
        run(&s, 2);
        Vector3 p = pos_of(&s, last);
        if (pass == 0) first = p;
        else CHECK(memcmp(&p, &first, sizeof p) == 0);
        done(&s);
    }
    Jobs_Shutdown();
}

// A joint saved with its scene finds its bodies again, even when they get other ids on loading
TEST(saved_and_loaded) {
    Scene s = make();
    Entity door = body(&s, box((Vector3){ 0.5f, 1, 0.05f }), (Vector3){ 0.5f, 0, 0 }, 20);
    Entity h = joint(&s, PHYS_JOINT_HINGE, (Vector3){ 0, 0, 0 }, QuaternionIdentity(), door, ENTITY_NULL);
    jd(&s, h)->limit = true;
    jd(&s, h)->angle_max = 0.9f;
    jd(&s, h)->motor_speed = 1.5f;
    run(&s, 0.5f);                                   // so the worked-out fields are set
    const char *path = "test_joints.scene";
    CHECK(Scene_Save(s.world, path));
    Scene t = make();
    for (int i = 0; i < 7; i++) Scene_Create(t.world, "other", ENTITY_NULL);      // so ids differ
    CHECK(Scene_Load(t.world, path));
    CJoint *j = NULL;
    Entity door2 = ENTITY_NULL;
    for (Query q = World_Query(t.world, &t.ids.joint, 1); Query_Next(&q);) { j = q.data[0]; }
    CHECK(j != NULL);
    if (j) {
        CHECK(j->type == PHYS_JOINT_HINGE && j->limit && j->angle_max == 0.9f && j->motor_speed == 1.5f);
        CHECK(!j->ready);                            // worked out again on the first step
        door2 = j->a;
        CHECK(door2 != ENTITY_NULL && door2 != door);
        CHECK(World_GetRaw(t.world, door2, t.ids.rigid_body) != NULL);
        run(&t, 2);
        CHECK_NEAR(pos_of(&t, door2).y, 0, 0.02);    // it holds up its door
    }
    remove(path);
    done(&t);
    done(&s);
}

int main(void) {
    RUN(registered);
    RUN(hinge_door_holds_and_swings);
    RUN(hinge_limits_and_motor);
    RUN(ball_pendulum_keeps_its_length);
    RUN(rope_catches_a_fall);
    RUN(rod_keeps_distance_both_ways);
    RUN(spring_settles_at_its_stretch);
    RUN(slider_motor_and_limits);
    RUN(fixed_welds_two_bodies);
    RUN(joined_bodies_do_not_collide_unless_asked);
    RUN(joint_breaks_under_load);
    RUN(sleeping_bodies_wake_together);
    RUN(resting_joint_sleeps);
    RUN(chain_holds);
    RUN(heavy_end_swings);
    RUN(heavy_on_light_chain);
    RUN(stack_stays_up_with_joints);
    RUN(car_drives);
    RUN(same_result_every_time);
    RUN(saved_and_loaded);
    return TEST_RESULT();
}
