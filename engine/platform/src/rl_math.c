// raylib compatibility: raymath's functions (compiled once here), rays and bounds.
// GetRayCollisionBox / Triangle / Mesh, GetMeshBoundingBox and GetScreenToWorldRayEx follow
// raylib 6.2 (zlib licence, (c) Ramon Santamaria; see ../LICENSE-raylib.txt).
#define RAYMATH_IMPLEMENTATION
#include "rl_internal.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>

// The projection's clip planes (rlgl state the editor sets for its view)
static double clip_near = RL_CULL_DISTANCE_NEAR, clip_far = RL_CULL_DISTANCE_FAR;
void   rlSetClipPlanes(double nearPlane, double farPlane) { clip_near = nearPlane; clip_far = farPlane; }
double rlGetCullDistanceNear(void) { return clip_near; }
double rlGetCullDistanceFar(void) { return clip_far; }

Ray GetScreenToWorldRayEx(Vector2 position, Camera camera, int width, int height) {
    float x = 2.0f * position.x / (float)width - 1.0f, y = 1.0f - 2.0f * position.y / (float)height;
    Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
    double aspect = (double)width / (double)height;
    Matrix proj = MatrixIdentity();
    if (camera.projection == CAMERA_PERSPECTIVE) {
        proj = MatrixPerspective(camera.fovy * DEG2RAD, aspect, clip_near, clip_far);
    } else {
        double top = camera.fovy / 2.0, right = top * aspect;
        proj = MatrixOrtho(-right, right, -top, top, clip_near, clip_far);
    }
    Vector3 nearp = Vector3Unproject((Vector3){ x, y, 0.0f }, proj, view);
    Vector3 farp = Vector3Unproject((Vector3){ x, y, 1.0f }, proj, view);
    Ray ray = { camera.position, Vector3Normalize(Vector3Subtract(farp, nearp)) };
    if (camera.projection == CAMERA_ORTHOGRAPHIC) ray.position = Vector3Unproject((Vector3){ x, y, -1.0f }, proj, view);
    return ray;
}

Ray GetScreenToWorldRay(Vector2 position, Camera camera) {
    return GetScreenToWorldRayEx(position, camera, GetScreenWidth(), GetScreenHeight());
}
