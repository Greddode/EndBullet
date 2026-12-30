// CameraRail (camera_rail.h): a camera flying along a Spline. Runs without a window.
#include "test.h"
#include "engine/camera_rail.h"
#include "engine/spline.h"
#include "engine/scene.h"
#include <math.h>
#include <raymath.h>

static Entity make_path(World *world) {
    Entity path = Scene_Create(world, "path", ENTITY_NULL);
    CSpline *s = World_AddRaw(world, path, World_FindComponent(world, "Spline"));
    Reflect_SetDefaults(&CSplineType, s);
    SplineData_Insert(s, 0, (Vector3){ 0, 0, 0 });
    SplineData_Insert(s, 1, (Vector3){ 10, 0, 0 });
    s->corner[0] = s->corner[1] = true;                      // a straight line
    return path;
}

static Entity make_camera(World *world, Entity path, CCameraRail **out) {
    Entity cam = Scene_Create(world, "camera", ENTITY_NULL);
    CCameraRail *r = World_AddRaw(world, cam, CameraRail_Register(world));
    Reflect_SetDefaults(&CCameraRailType, r);
    r->path = path;
    r->duration = 10;
    r->ease = RAIL_LINEAR;
    *out = r;
    return cam;
}

static CTransform *transform(World *world, Entity e) { return World_GetRaw(world, e, World_FindComponent(world, "Transform")); }

static Vector3 forward(Quaternion q) { return Vector3RotateByQuaternion((Vector3){ 0, 0, -1 }, q); }

TEST(flies_the_curve_and_looks_the_way_it_goes) {
    World *world = World_Create();
    Scene_Register(world);
    Entity path = make_path(world);
    CCameraRail *r;
    Entity cam = make_camera(world, path, &r);
    CameraRail_Update(world, 5);
    CHECK_NEAR(transform(world, cam)->position.x, 5, 0.05);
    Vector3 f = forward(transform(world, cam)->rotation);
    CHECK(f.x > 0.99f);
    CameraRail_Update(world, 20);                            // past the end: stops there
    CHECK_NEAR(transform(world, cam)->position.x, 10, 0.05);
    CHECK(!r->playing);
    World_Destroy(world);
}

TEST(a_timeline_may_set_the_time_and_the_look_target_wins) {
    World *world = World_Create();
    Scene_Register(world);
    Entity path = make_path(world);
    Entity thing = Scene_Create(world, "thing", ENTITY_NULL);
    transform(world, thing)->position = (Vector3){ 5, 0, -10 };
    CCameraRail *r;
    Entity cam = make_camera(world, path, &r);
    r->playing = false;
    r->look_at = thing;
    r->time = 2.5f;
    CameraRail_Update(world, 1);                             // not playing: time stays, the camera still follows it
    CHECK_NEAR(r->time, 2.5, 1e-6);
    CHECK_NEAR(transform(world, cam)->position.x, 2.5, 0.05);
    Vector3 f = forward(transform(world, cam)->rotation), want = Vector3Normalize(Vector3Subtract((Vector3){ 5, 0, -10 }, (Vector3){ 2.5f, 0, 0 }));
    CHECK(Vector3DotProduct(f, want) > 0.999f);
    World_Destroy(world);
}

TEST(loops_and_eases) {
    World *world = World_Create();
    Scene_Register(world);
    Entity path = make_path(world);
    CCameraRail *r;
    Entity cam = make_camera(world, path, &r);
    r->loop = true;
    CameraRail_Update(world, 12);
    CHECK(r->playing);
    CHECK_NEAR(r->time, 2, 1e-4);
    r->loop = false; r->playing = false; r->ease = RAIL_EASE_IN; r->time = 5;
    CameraRail_Update(world, 0);
    CHECK_NEAR(transform(world, cam)->position.x, 2.5, 0.05);   // half the time, a quarter of the way
    World_Destroy(world);
}

int main(void) {
    RUN(flies_the_curve_and_looks_the_way_it_goes);
    RUN(a_timeline_may_set_the_time_and_the_look_target_wins);
    RUN(loops_and_eases);
    return TEST_RESULT();
}
