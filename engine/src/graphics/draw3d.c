// Lines and simple solids on eb_render's batch (draw3d.h). Solids are convex, so each
// triangle is turned to face away from the shape's centre: front faces are counter-clockwise.
#include "engine/draw3d.h"
#include "engine/render.h"
#include <raymath.h>
#include <math.h>

static RenderVertex vtx(Vector3 p, Color c) { return (RenderVertex){ p.x, p.y, p.z, 0, 0, c.r, c.g, c.b, c.a }; }

void Draw3D_Line(Vector3 a, Vector3 b, Color c) {
    RenderVertex v[2] = { vtx(a, c), vtx(b, c) };
    Render_Vertices(RENDER_LINES, (RenderImage){ 0 }, v, 2);
}

void Draw3D_WireBox(BoundingBox b, Color c) {
    Vector3 k[8];
    for (int i = 0; i < 8; i++)
        k[i] = (Vector3){ (i & 1) ? b.max.x : b.min.x, (i & 2) ? b.max.y : b.min.y, (i & 4) ? b.max.z : b.min.z };
    RenderVertex v[24];
    int n = 0;
    for (int i = 0; i < 8; i++)
        for (int bit = 1; bit < 8; bit <<= 1)
            if (!(i & bit)) { v[n++] = vtx(k[i], c); v[n++] = vtx(k[i | bit], c); }
    Render_Vertices(RENDER_LINES, (RenderImage){ 0 }, v, n);
}

void Draw3D_Circle(Vector3 o, Vector3 u, Vector3 w, float r, int segments, Color c) {
    if (segments < 3) segments = 3;
    Vector3 prev = Vector3Add(o, Vector3Scale(u, r));
    for (int i = 1; i <= segments; i++) {
        float t = 2.0f * PI * (float)i / (float)segments;
        Vector3 p = Vector3Add(o, Vector3Add(Vector3Scale(u, r * cosf(t)), Vector3Scale(w, r * sinf(t))));
        Draw3D_Line(prev, p, c);
        prev = p;
    }
}

void Draw3D_Grid(int slices, float spacing) {
    float half = slices * spacing / 2.0f;
    for (int i = -slices / 2; i <= slices / 2; i++) {
        Color c = i == 0 ? (Color){ 128, 128, 128, 255 } : (Color){ 191, 191, 191, 255 };
        float d = i * spacing;
        Draw3D_Line((Vector3){ d, 0, -half }, (Vector3){ d, 0, half }, c);
        Draw3D_Line((Vector3){ -half, 0, d }, (Vector3){ half, 0, d }, c);
    }
}

// Triangles of a convex shape, each wound to face away from its centre
typedef struct { RenderVertex v[96]; int n; Vector3 center; Color c; } Tris;

static void flush(Tris *t) { Render_Vertices(RENDER_TRIANGLES, (RenderImage){ 0 }, t->v, t->n); t->n = 0; }

static void tri(Tris *t, Vector3 a, Vector3 b, Vector3 d) {
    Vector3 n = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(d, a));
    Vector3 out = Vector3Subtract(Vector3Scale(Vector3Add(Vector3Add(a, b), d), 1.0f / 3.0f), t->center);
    if (Vector3DotProduct(n, out) < 0) { Vector3 s = b; b = d; d = s; }
    if (t->n + 3 > (int)(sizeof t->v / sizeof t->v[0])) flush(t);
    t->v[t->n++] = vtx(a, t->c);
    t->v[t->n++] = vtx(b, t->c);
    t->v[t->n++] = vtx(d, t->c);
}

static void quad(Tris *t, Vector3 a, Vector3 b, Vector3 d, Vector3 e) { tri(t, a, b, d); tri(t, a, d, e); }

void Draw3D_Cube(Vector3 p, Vector3 s, Color c) {
    Tris t = { .center = p, .c = c };
    Vector3 h = Vector3Scale(s, 0.5f), k[8];
    for (int i = 0; i < 8; i++)
        k[i] = (Vector3){ p.x + ((i & 1) ? h.x : -h.x), p.y + ((i & 2) ? h.y : -h.y), p.z + ((i & 4) ? h.z : -h.z) };
    quad(&t, k[0], k[1], k[3], k[2]); quad(&t, k[4], k[5], k[7], k[6]);    // -z, +z
    quad(&t, k[0], k[1], k[5], k[4]); quad(&t, k[2], k[3], k[7], k[6]);    // -y, +y
    quad(&t, k[0], k[2], k[6], k[4]); quad(&t, k[1], k[3], k[7], k[5]);    // -x, +x
    flush(&t);
}

void Draw3D_Sphere(Vector3 o, float r, Color c) {
    enum { RINGS = 12, SLICES = 16 };
    Tris t = { .center = o, .c = c };
    for (int i = 0; i < RINGS; i++) {
        float a0 = PI * ((float)i / RINGS - 0.5f), a1 = PI * ((float)(i + 1) / RINGS - 0.5f);
        for (int j = 0; j < SLICES; j++) {
            float b0 = 2 * PI * (float)j / SLICES, b1 = 2 * PI * (float)(j + 1) / SLICES;
            Vector3 p[4];
            float as[4] = { a0, a0, a1, a1 }, bs[4] = { b0, b1, b1, b0 };
            for (int k = 0; k < 4; k++)
                p[k] = (Vector3){ o.x + r * cosf(as[k]) * cosf(bs[k]), o.y + r * sinf(as[k]), o.z + r * cosf(as[k]) * sinf(bs[k]) };
            if (i > 0) tri(&t, p[0], p[1], p[2]);              // the poles' rows are single triangles
            if (i < RINGS - 1) tri(&t, p[0], p[2], p[3]);
        }
    }
    flush(&t);
}

void Draw3D_Cylinder(Vector3 a, Vector3 b, float ra, float rb, int sides, Color c) {
    if (sides < 3) sides = 3;
    Vector3 axis = Vector3Subtract(b, a);
    if (Vector3LengthSqr(axis) < 1e-12f) return;
    Vector3 u = Vector3Normalize(Vector3Perpendicular(axis)), w = Vector3Normalize(Vector3CrossProduct(axis, u));
    Tris t = { .center = Vector3Scale(Vector3Add(a, b), 0.5f), .c = c };
    for (int i = 0; i < sides; i++) {
        float t0 = 2 * PI * (float)i / sides, t1 = 2 * PI * (float)(i + 1) / sides;
        Vector3 d0 = Vector3Add(Vector3Scale(u, cosf(t0)), Vector3Scale(w, sinf(t0)));
        Vector3 d1 = Vector3Add(Vector3Scale(u, cosf(t1)), Vector3Scale(w, sinf(t1)));
        Vector3 a0 = Vector3Add(a, Vector3Scale(d0, ra)), a1 = Vector3Add(a, Vector3Scale(d1, ra));
        Vector3 b0 = Vector3Add(b, Vector3Scale(d0, rb)), b1 = Vector3Add(b, Vector3Scale(d1, rb));
        if (ra > 0) tri(&t, a, a0, a1);
        if (rb > 0) tri(&t, b, b0, b1);
        if (ra > 0) tri(&t, a0, a1, b1);
        if (rb > 0) tri(&t, a0, b1, b0);
    }
    flush(&t);
}
