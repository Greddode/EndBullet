// Cameras: the 3D camera update modes, and conversions between world and screen space.
#include "rl_internal.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>

// ---- world <-> screen ------------------------------------------------------------------

Vector2 GetWorldToScreenEx(Vector3 position, Camera camera, int width, int height)
{
    double aspect = (double)width/(double)height;
    double zn = rlGetCullDistanceNear(), zf = rlGetCullDistanceFar();
    Matrix proj;
    if (camera.projection == CAMERA_ORTHOGRAPHIC) {
        double top = camera.fovy/2.0, right = top*aspect;
        proj = MatrixOrtho(-right, right, -top, top, zn, zf);
    } else {
        proj = MatrixPerspective(camera.fovy*DEG2RAD, aspect, zn, zf);
    }
    Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
    Quaternion q = QuaternionTransform((Quaternion){ position.x, position.y, position.z, 1.0f }, MatrixMultiply(view, proj));
    Vector3 ndc = { q.x/q.w, -q.y/q.w, q.z/q.w };
    return (Vector2){ (ndc.x + 1.0f)*0.5f*(float)width, (ndc.y + 1.0f)*0.5f*(float)height };
}

Vector2 GetWorldToScreen(Vector3 position, Camera camera)
{
    return GetWorldToScreenEx(position, camera, GetScreenWidth(), GetScreenHeight());
}

Vector2 GetWorldToScreen2D(Vector2 position, Camera2D camera)
{
    Vector3 p = Vector3Transform((Vector3){ position.x, position.y, 0.0f }, GetCameraMatrix2D(camera));
    return (Vector2){ p.x, p.y };
}

Vector2 GetScreenToWorld2D(Vector2 position, Camera2D camera)
{
    Vector3 p = Vector3Transform((Vector3){ position.x, position.y, 0.0f }, MatrixInvert(GetCameraMatrix2D(camera)));
    return (Vector2){ p.x, p.y };
}

// ---- camera movement primitives --------------------------------------------------------

static Vector3 cam_forward(const Camera *c) { return Vector3Normalize(Vector3Subtract(c->target, c->position)); }
static Vector3 cam_up(const Camera *c)      { return Vector3Normalize(c->up); }
static Vector3 cam_right(const Camera *c)   { return Vector3Normalize(Vector3CrossProduct(cam_forward(c), cam_up(c))); }

static void cam_shift(Camera *c, Vector3 v)
{
    c->position = Vector3Add(c->position, v);
    c->target = Vector3Add(c->target, v);
}

static Vector3 flatten(Vector3 v) { v.y = 0.0f; return Vector3Normalize(v); }

static void cam_move_forward(Camera *c, float d, bool flat)
{
    Vector3 f = cam_forward(c);
    if (flat) f = flatten(f);
    cam_shift(c, Vector3Scale(f, d));
}

static void cam_move_right(Camera *c, float d, bool flat)
{
    Vector3 r = cam_right(c);
    if (flat) r = flatten(r);
    cam_shift(c, Vector3Scale(r, d));
}

static void cam_move_up(Camera *c, float d) { cam_shift(c, Vector3Scale(cam_up(c), d)); }

// Change the distance to the target (positive = farther); never closer than a hair.
static void cam_dolly(Camera *c, float delta)
{
    float dist = Vector3Distance(c->position, c->target) + delta;
    if (dist < 0.001f) dist = 0.001f;
    c->position = Vector3Subtract(c->target, Vector3Scale(cam_forward(c), dist));
}

static void cam_yaw(Camera *c, float angle, bool aroundTarget)
{
    Vector3 arm = Vector3RotateByAxisAngle(Vector3Subtract(c->target, c->position), cam_up(c), angle);
    if (aroundTarget) c->position = Vector3Subtract(c->target, arm);
    else c->target = Vector3Add(c->position, arm);
}

static void cam_pitch(Camera *c, float angle, bool lockView, bool aroundTarget, bool rotateUp)
{
    Vector3 up = cam_up(c);
    Vector3 arm = Vector3Subtract(c->target, c->position);
    if (lockView) {
        float maxUp = Vector3Angle(up, arm) - 0.001f;
        float maxDown = Vector3Angle(Vector3Negate(up), arm) - 0.001f;
        if (angle > maxUp) angle = maxUp;
        if (angle < -maxDown) angle = -maxDown;
    }
    arm = Vector3RotateByAxisAngle(arm, cam_right(c), angle);
    if (aroundTarget) c->position = Vector3Subtract(c->target, arm);
    else c->target = Vector3Add(c->position, arm);
    if (rotateUp) c->up = Vector3RotateByAxisAngle(c->up, cam_right(c), angle);
}

static void cam_roll(Camera *c, float angle)
{
    c->up = Vector3RotateByAxisAngle(c->up, cam_forward(c), angle);
}

void UpdateCameraPro(Camera *camera, Vector3 movement, Vector3 rotation, float zoom)
{
    cam_yaw(camera, -rotation.x*DEG2RAD, false);
    cam_pitch(camera, -rotation.y*DEG2RAD, true, false, false);
    cam_roll(camera, rotation.z*DEG2RAD);
    cam_move_forward(camera, movement.x, true);
    cam_move_right(camera, movement.y, true);
    cam_move_up(camera, movement.z);
    cam_dolly(camera, zoom);
}

// ---- modes driven by keyboard and mouse -------------------------------------------------

#define MOVE_SPEED      5.4f     // units per second
#define FAST_FACTOR     2.0f
#define LOOK_SENS       0.003f   // radians per mouse pixel
#define ORBIT_SPEED     0.5f     // radians per second
#define ZOOM_STEP       2.0f

static float key_axis(int plus, int minus) { return (IsKeyDown(plus) ? 1.0f : 0.0f) - (IsKeyDown(minus) ? 1.0f : 0.0f); }

void UpdateCamera(Camera *camera, int mode)
{
    if (mode == CAMERA_CUSTOM) return;

    Vector2 mouse = GetMouseDelta();
    float dt = GetFrameTime();
    float step = MOVE_SPEED*dt*(IsKeyDown(KEY_LEFT_SHIFT) ? FAST_FACTOR : 1.0f);
    float wheel = GetMouseWheelMove();

    switch (mode) {
    case CAMERA_FREE:
        cam_yaw(camera, -mouse.x*LOOK_SENS, false);
        cam_pitch(camera, -mouse.y*LOOK_SENS, true, false, false);
        cam_move_forward(camera, key_axis(KEY_W, KEY_S)*step, false);
        cam_move_right(camera, key_axis(KEY_D, KEY_A)*step, false);
        cam_move_up(camera, key_axis(KEY_SPACE, KEY_LEFT_CONTROL)*step);
        cam_dolly(camera, -wheel*ZOOM_STEP);
        break;
    case CAMERA_FIRST_PERSON:
        cam_yaw(camera, -mouse.x*LOOK_SENS, false);
        cam_pitch(camera, -mouse.y*LOOK_SENS, true, false, false);
        cam_move_forward(camera, key_axis(KEY_W, KEY_S)*step, true);
        cam_move_right(camera, key_axis(KEY_D, KEY_A)*step, true);
        break;
    case CAMERA_THIRD_PERSON:
        cam_yaw(camera, -mouse.x*LOOK_SENS, true);
        cam_pitch(camera, -mouse.y*LOOK_SENS, true, true, false);
        cam_move_forward(camera, key_axis(KEY_W, KEY_S)*step, true);
        cam_move_right(camera, key_axis(KEY_D, KEY_A)*step, true);
        cam_dolly(camera, -wheel*ZOOM_STEP);
        break;
    case CAMERA_ORBITAL:
        cam_yaw(camera, ORBIT_SPEED*dt, true);
        cam_dolly(camera, -wheel*ZOOM_STEP);
        break;
    default: break;
    }
}
