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

RayCollision GetRayCollisionBox(Ray ray, BoundingBox box) {
    RayCollision c = { 0 };
    bool inside = ray.position.x > box.min.x && ray.position.x < box.max.x && ray.position.y > box.min.y &&
                  ray.position.y < box.max.y && ray.position.z > box.min.z && ray.position.z < box.max.z;
    if (inside) ray.direction = Vector3Negate(ray.direction);
    float ix = 1.0f / ray.direction.x, iy = 1.0f / ray.direction.y, iz = 1.0f / ray.direction.z;
    float t0 = (box.min.x - ray.position.x) * ix, t1 = (box.max.x - ray.position.x) * ix;
    float t2 = (box.min.y - ray.position.y) * iy, t3 = (box.max.y - ray.position.y) * iy;
    float t4 = (box.min.z - ray.position.z) * iz, t5 = (box.max.z - ray.position.z) * iz;
    float tmin = fmaxf(fmaxf(fminf(t0, t1), fminf(t2, t3)), fminf(t4, t5));
    float tmax = fminf(fminf(fmaxf(t0, t1), fmaxf(t2, t3)), fmaxf(t4, t5));
    c.hit = !(tmax < 0 || tmin > tmax);
    c.distance = tmin;
    c.point = Vector3Add(ray.position, Vector3Scale(ray.direction, c.distance));
    // The normal: the hit point from the centre, scaled to a unit cube; the axis past 1 wins
    Vector3 n = Vector3Subtract(c.point, Vector3Lerp(box.min, box.max, 0.5f));
    n = Vector3Divide(Vector3Scale(n, 2.01f), Vector3Subtract(box.max, box.min));
    c.normal = Vector3Normalize((Vector3){ (float)(int)n.x, (float)(int)n.y, (float)(int)n.z });
    if (inside) { c.distance *= -1.0f; c.normal = Vector3Negate(c.normal); }
    return c;
}

RayCollision GetRayCollisionTriangle(Ray ray, Vector3 p1, Vector3 p2, Vector3 p3) {
    const float eps = 0.000001f;
    RayCollision c = { 0 };
    Vector3 e1 = Vector3Subtract(p2, p1), e2 = Vector3Subtract(p3, p1);
    Vector3 p = Vector3CrossProduct(ray.direction, e2);
    float det = Vector3DotProduct(e1, p);
    if (det > -eps && det < eps) return c;
    float inv = 1.0f / det;
    Vector3 tv = Vector3Subtract(ray.position, p1);
    float u = Vector3DotProduct(tv, p) * inv;
    if (u < 0.0f || u > 1.0f) return c;
    Vector3 q = Vector3CrossProduct(tv, e1);
    float v = Vector3DotProduct(ray.direction, q) * inv;
    if (v < 0.0f || u + v > 1.0f) return c;
    float t = Vector3DotProduct(e2, q) * inv;
    if (t > eps) {
        c.hit = true;
        c.distance = t;
        c.normal = Vector3Normalize(Vector3CrossProduct(e1, e2));
        c.point = Vector3Add(ray.position, Vector3Scale(ray.direction, t));
    }
    return c;
}

RayCollision GetRayCollisionMesh(Ray ray, Mesh mesh, Matrix transform) {
    RayCollision best = { 0 };
    if (!mesh.vertices) return best;
    const Vector3 *v = (const Vector3 *)mesh.vertices;
    for (int i = 0; i < mesh.triangleCount; i++) {
        int a = 3 * i, b = 3 * i + 1, d = 3 * i + 2;
        if (mesh.indices) { a = mesh.indices[a]; b = mesh.indices[b]; d = mesh.indices[d]; }
        RayCollision h = GetRayCollisionTriangle(ray, Vector3Transform(v[a], transform), Vector3Transform(v[b], transform),
                                                 Vector3Transform(v[d], transform));
        if (h.hit && (!best.hit || h.distance < best.distance)) best = h;
    }
    return best;
}

BoundingBox GetMeshBoundingBox(Mesh mesh) {
    BoundingBox box = { 0 };
    if (!mesh.vertices || mesh.vertexCount <= 0) return box;
    box.min = box.max = (Vector3){ mesh.vertices[0], mesh.vertices[1], mesh.vertices[2] };
    for (int i = 1; i < mesh.vertexCount; i++) {
        Vector3 p = { mesh.vertices[3 * i], mesh.vertices[3 * i + 1], mesh.vertices[3 * i + 2] };
        box.min = Vector3Min(box.min, p);
        box.max = Vector3Max(box.max, p);
    }
    return box;
}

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
