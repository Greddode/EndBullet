// 2D and 3D overlap tests, and ray intersections.
#include "rl_internal.h"
#include "raymath.h"
#include <math.h>
#include <float.h>

static inline float sq(float v) { return v*v; }
static inline float dist2(Vector2 a, Vector2 b) { return sq(a.x - b.x) + sq(a.y - b.y); }

// ---- 2D ---------------------------------------------------------------------------------

bool CheckCollisionRecs(Rectangle a, Rectangle b)
{
    return a.x < b.x + b.width && a.x + a.width > b.x && a.y < b.y + b.height && a.y + a.height > b.y;
}

Rectangle GetCollisionRec(Rectangle a, Rectangle b)
{
    Rectangle out = { 0, 0, 0, 0 };
    if (!CheckCollisionRecs(a, b)) return out;
    float left = fmaxf(a.x, b.x), top = fmaxf(a.y, b.y);
    float right = fminf(a.x + a.width, b.x + b.width), bottom = fminf(a.y + a.height, b.y + b.height);
    out.x = left; out.y = top; out.width = right - left; out.height = bottom - top;
    return out;
}

bool CheckCollisionCircles(Vector2 c1, float r1, Vector2 c2, float r2)
{
    return dist2(c1, c2) <= sq(r1 + r2);
}

bool CheckCollisionCircleRec(Vector2 c, float r, Rectangle rec)
{
    float nx = fminf(fmaxf(c.x, rec.x), rec.x + rec.width);
    float ny = fminf(fmaxf(c.y, rec.y), rec.y + rec.height);
    return sq(c.x - nx) + sq(c.y - ny) <= r*r;
}

bool CheckCollisionPointCircle(Vector2 p, Vector2 c, float r)
{
    return dist2(p, c) <= r*r;
}

bool CheckCollisionPointTriangle(Vector2 p, Vector2 a, Vector2 b, Vector2 c)
{
    // signed areas of the three sub-triangles must agree with the whole
    float area = (b.x - a.x)*(c.y - a.y) - (c.x - a.x)*(b.y - a.y);
    if (area == 0.0f) return false;
    float u = ((b.x - p.x)*(c.y - p.y) - (c.x - p.x)*(b.y - p.y))/area;
    float v = ((c.x - p.x)*(a.y - p.y) - (a.x - p.x)*(c.y - p.y))/area;
    float w = 1.0f - u - v;
    return u > 0.0f && v > 0.0f && w > 0.0f;
}

// Even-odd rule: count polygon edges that cross a horizontal line from the point.
bool CheckCollisionPointPoly(Vector2 p, const Vector2 *pts, int n)
{
    if (n <= 2) return false;
    bool inside = false;
    for (int i = 0, j = n - 1; i < n; j = i++) {
        Vector2 a = pts[i], b = pts[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x)*(p.y - a.y)/(b.y - a.y) + a.x) inside = !inside;
    }
    return inside;
}

// Distance from a point to a segment.
static float seg_distance(Vector2 p, Vector2 a, Vector2 b)
{
    float dx = b.x - a.x, dy = b.y - a.y;
    float len2 = dx*dx + dy*dy;
    float t = len2 > 0.0f ? ((p.x - a.x)*dx + (p.y - a.y)*dy)/len2 : 0.0f;
    t = fminf(fmaxf(t, 0.0f), 1.0f);
    return sqrtf(dist2(p, (Vector2){ a.x + t*dx, a.y + t*dy }));
}

bool CheckCollisionCircleLine(Vector2 c, float r, Vector2 a, Vector2 b)
{
    return seg_distance(c, a, b) <= r;
}

// Inside the band of half-width threshold around the segment, ends cut square.
bool CheckCollisionPointLine(Vector2 p, Vector2 a, Vector2 b, int threshold)
{
    float dx = b.x - a.x, dy = b.y - a.y;
    float len2 = dx*dx + dy*dy;
    float th = (float)threshold;
    if (len2 == 0.0f) return sqrtf(dist2(p, a)) < th;
    float t = ((p.x - a.x)*dx + (p.y - a.y)*dy)/len2;
    if (t < 0.0f || t > 1.0f) return false;
    float side = fabsf((p.x - a.x)*dy - (p.y - a.y)*dx)/sqrtf(len2);
    return side < th;
}

bool CheckCollisionLines(Vector2 s1, Vector2 e1, Vector2 s2, Vector2 e2, Vector2 *hit)
{
    float d1x = e1.x - s1.x, d1y = e1.y - s1.y, d2x = e2.x - s2.x, d2y = e2.y - s2.y;
    float den = d1x*d2y - d1y*d2x;
    if (den == 0.0f) return false;
    float t = ((s2.x - s1.x)*d2y - (s2.y - s1.y)*d2x)/den;
    float u = ((s2.x - s1.x)*d1y - (s2.y - s1.y)*d1x)/den;
    if (t < 0.0f || t > 1.0f || u < 0.0f || u > 1.0f) return false;
    if (hit) { hit->x = s1.x + t*d1x; hit->y = s1.y + t*d1y; }
    return true;
}

// ---- 3D overlap -------------------------------------------------------------------------

bool CheckCollisionSpheres(Vector3 c1, float r1, Vector3 c2, float r2)
{
    return Vector3DistanceSqr(c1, c2) <= sq(r1 + r2);
}

bool CheckCollisionBoxes(BoundingBox a, BoundingBox b)
{
    return a.max.x >= b.min.x && a.min.x <= b.max.x &&
           a.max.y >= b.min.y && a.min.y <= b.max.y &&
           a.max.z >= b.min.z && a.min.z <= b.max.z;
}

bool CheckCollisionBoxSphere(BoundingBox box, Vector3 c, float r)
{
    float d = 0.0f;
    if (c.x < box.min.x) d += sq(box.min.x - c.x); else if (c.x > box.max.x) d += sq(c.x - box.max.x);
    if (c.y < box.min.y) d += sq(box.min.y - c.y); else if (c.y > box.max.y) d += sq(c.y - box.max.y);
    if (c.z < box.min.z) d += sq(box.min.z - c.z); else if (c.z > box.max.z) d += sq(c.z - box.max.z);
    return d <= r*r;
}

// ---- rays -------------------------------------------------------------------------------

RayCollision GetRayCollisionSphere(Ray ray, Vector3 c, float r)
{
    RayCollision out = { 0 };
    Vector3 oc = Vector3Subtract(c, ray.position);
    float along = Vector3DotProduct(oc, ray.direction);
    float d2 = Vector3DotProduct(oc, oc) - along*along;
    float r2 = r*r;
    if (d2 > r2) return out;
    float half = sqrtf(r2 - d2);
    float start = Vector3DotProduct(oc, oc) < r2 ? along + half : along - half;   // inside: leave point
    if (start < 0.0f && Vector3DotProduct(oc, oc) >= r2) return out;
    out.hit = true;
    out.distance = start;
    out.point = Vector3Add(ray.position, Vector3Scale(ray.direction, start));
    out.normal = Vector3Normalize(Vector3Subtract(out.point, c));
    if (Vector3DotProduct(oc, oc) < r2) out.normal = Vector3Negate(out.normal);
    return out;
}

RayCollision GetRayCollisionBox(Ray ray, BoundingBox box)
{
    RayCollision out = { 0 };
    const float o[3] = { ray.position.x, ray.position.y, ray.position.z };
    const float d[3] = { ray.direction.x, ray.direction.y, ray.direction.z };
    const float lo[3] = { box.min.x, box.min.y, box.min.z };
    const float hi[3] = { box.max.x, box.max.y, box.max.z };
    float tmin = -FLT_MAX, tmax = FLT_MAX;
    bool inside = true;
    for (int i = 0; i < 3; i++) {
        if (!(o[i] > lo[i] && o[i] < hi[i])) inside = false;
        if (d[i] == 0.0f) {
            if (o[i] <= lo[i] || o[i] >= hi[i]) return out;    // parallel to and outside (or on) the slab
            continue;
        }
        float inv = 1.0f/d[i];
        float t0 = (lo[i] - o[i])*inv, t1 = (hi[i] - o[i])*inv;
        if (t0 > t1) { float t = t0; t0 = t1; t1 = t; }
        if (t0 > tmin) tmin = t0;
        if (t1 < tmax) tmax = t1;
    }
    if (tmax < 0.0f || tmin > tmax) return out;
    float t = inside ? tmax : tmin;
    if (t < 0.0f) return out;
    out.hit = true;
    out.distance = t;
    out.point = Vector3Add(ray.position, Vector3Scale(ray.direction, t));
    // the normal points out through every face plane the hit point lies on (corners give diagonals)
    Vector3 centre = Vector3Scale(Vector3Add(box.min, box.max), 0.5f);
    Vector3 half = Vector3Scale(Vector3Subtract(box.max, box.min), 0.5f);
    Vector3 rel = Vector3Subtract(out.point, centre);
    const float r[3] = { rel.x, rel.y, rel.z }, h[3] = { half.x, half.y, half.z };
    float n[3] = { 0, 0, 0 };
    float best = 0.0f; int bi = 0;
    for (int i = 0; i < 3; i++) {
        float s = h[i] != 0.0f ? fabsf(r[i])/h[i] : 0.0f;
        if (s > best) { best = s; bi = i; }
        if (s >= 0.9999f) n[i] = r[i] < 0.0f ? -1.0f : 1.0f;
    }
    if (n[0] == 0 && n[1] == 0 && n[2] == 0) n[bi] = r[bi] < 0.0f ? -1.0f : 1.0f;
    out.normal = Vector3Normalize((Vector3){ n[0], n[1], n[2] });
    if (inside) out.normal = Vector3Negate(out.normal);
    return out;
}

RayCollision GetRayCollisionTriangle(Ray ray, Vector3 a, Vector3 b, Vector3 c)
{
    RayCollision out = { 0 };
    Vector3 e1 = Vector3Subtract(b, a), e2 = Vector3Subtract(c, a);
    Vector3 p = Vector3CrossProduct(ray.direction, e2);
    float det = Vector3DotProduct(e1, p);
    if (det > -EPSILON && det < EPSILON) return out;
    float inv = 1.0f/det;
    Vector3 s = Vector3Subtract(ray.position, a);
    float u = Vector3DotProduct(s, p)*inv;
    if (u < 0.0f || u > 1.0f) return out;
    Vector3 q = Vector3CrossProduct(s, e1);
    float v = Vector3DotProduct(ray.direction, q)*inv;
    if (v < 0.0f || u + v > 1.0f) return out;
    float t = Vector3DotProduct(e2, q)*inv;
    if (t <= EPSILON) return out;
    out.hit = true;
    out.distance = t;
    out.point = Vector3Add(ray.position, Vector3Scale(ray.direction, t));
    out.normal = Vector3Normalize(Vector3CrossProduct(e1, e2));
    return out;
}

RayCollision GetRayCollisionQuad(Ray ray, Vector3 p1, Vector3 p2, Vector3 p3, Vector3 p4)
{
    RayCollision out = GetRayCollisionTriangle(ray, p1, p2, p4);
    if (!out.hit) out = GetRayCollisionTriangle(ray, p2, p3, p4);
    return out;
}

RayCollision GetRayCollisionMesh(Ray ray, Mesh mesh, Matrix transform)
{
    RayCollision best = { 0 };
    if (!mesh.vertices) return best;
    const Vector3 *v = (const Vector3 *)mesh.vertices;
    for (int i = 0; i < mesh.triangleCount; i++) {
        int idx[3] = { 3*i, 3*i + 1, 3*i + 2 };
        if (mesh.indices) for (int k = 0; k < 3; k++) idx[k] = mesh.indices[idx[k]];
        RayCollision h = GetRayCollisionTriangle(ray, Vector3Transform(v[idx[0]], transform),
                                                 Vector3Transform(v[idx[1]], transform), Vector3Transform(v[idx[2]], transform));
        if (h.hit && (!best.hit || h.distance < best.distance)) best = h;
    }
    return best;
}

BoundingBox GetMeshBoundingBox(Mesh mesh)
{
    BoundingBox box = { { 0, 0, 0 }, { 0, 0, 0 } };
    if (!mesh.vertices || mesh.vertexCount <= 0) return box;
    const Vector3 *v = (const Vector3 *)mesh.vertices;
    box.min = box.max = v[0];
    for (int i = 1; i < mesh.vertexCount; i++) { box.min = Vector3Min(box.min, v[i]); box.max = Vector3Max(box.max, v[i]); }
    return box;
}
