// Editable meshes: the shape generators (editmesh.h). Every shape stands on y = 0, centred
// on x and z, so a new one sits on the ground where it is placed.
#include "engine/editmesh.h"
#include <raymath.h>
#include <math.h>
#include <string.h>
#include <ctype.h>

static int V(EditMesh *mesh, float x, float y, float z) { return EditMesh_AddVertex(mesh, (Vector3){ x, y, z }); }
static void quad(EditMesh *mesh, int a, int b, int c, int d) { int v[4] = { a, b, c, d }; EditMesh_AddFace(mesh, v, 4); }
static void tri(EditMesh *mesh, int a, int b, int c) { int v[3] = { a, b, c }; EditMesh_AddFace(mesh, v, 3); }

// A closed mesh whose faces all wind the same way, but maybe inward: turned outward
static void face_out(EditMesh *mesh) {
    double vol = 0;
    for (int f = 0; f < mesh->face_count; f++) {
        Vector3 a = mesh->verts[EditMesh_FaceVertex(mesh, f, 0)];
        for (int i = 1; i + 1 < mesh->faces[f].count; i++) {
            Vector3 b = mesh->verts[EditMesh_FaceVertex(mesh, f, i)], c = mesh->verts[EditMesh_FaceVertex(mesh, f, i + 1)];
            vol += Vector3DotProduct(a, Vector3CrossProduct(b, c));
        }
    }
    if (vol < 0) {
        int all[4096];
        for (int start = 0; start < mesh->face_count; start += 4096) {
            int n = 0;
            for (int f = start; f < mesh->face_count && n < 4096; f++) all[n++] = f;
            EditMesh_FlipFaces(mesh, all, n);
        }
    }
}

// A 2D outline (a, b) made solid along c from -depth/2 to depth/2; map puts (a, b, c) in place
typedef Vector3 (*MapFn)(float a, float b, float c);
static void solid_outline(EditMesh *mesh, const Vector2 *pts, int n, float depth, MapFn map) {
    int base = mesh->vert_count;
    for (int i = 0; i < n; i++) { Vector3 p = map(pts[i].x, pts[i].y, -depth * 0.5f); V(mesh, p.x, p.y, p.z); }
    for (int i = 0; i < n; i++) { Vector3 p = map(pts[i].x, pts[i].y, depth * 0.5f); V(mesh, p.x, p.y, p.z); }
    int front[512] = {0}, back[512] = {0};   // set below; the zeros keep -O2 from guessing otherwise
    if (n > 512) n = 512;
    for (int i = 0; i < n; i++) { front[i] = base + n + i; back[i] = base + n - 1 - i; }
    EditMesh_AddFace(mesh, front, n);
    EditMesh_AddFace(mesh, back, n);
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        quad(mesh, base + i, base + j, base + n + j, base + n + i);
    }
    face_out(mesh);
}

static Vector3 map_xy(float a, float b, float c) { return (Vector3){ a, b, c }; }
static Vector3 map_zy(float a, float b, float c) { return (Vector3){ c, b, a }; }

static void cube(EditMesh *mesh, const float *p) {
    float x = p[0] * 0.5f, h = p[1], z = p[2] * 0.5f;
    int v[8];
    for (int i = 0; i < 8; i++) v[i] = V(mesh, (i & 1) ? x : -x, (i & 2) ? h : 0, (i & 4) ? z : -z);
    quad(mesh, v[0], v[1], v[3], v[2]);   // -z
    quad(mesh, v[4], v[6], v[7], v[5]);   // +z
    quad(mesh, v[0], v[2], v[6], v[4]);   // -x
    quad(mesh, v[1], v[5], v[7], v[3]);   // +x
    quad(mesh, v[0], v[4], v[5], v[1]);   // bottom
    quad(mesh, v[2], v[3], v[7], v[6]);   // top
    face_out(mesh);
}

static void plane(EditMesh *mesh, const float *p) {
    float w = p[0], d = p[1];
    int sx = (int)p[2], sz = (int)p[3];
    if (sx < 1) sx = 1;
    if (sz < 1) sz = 1;
    for (int k = 0; k <= sz; k++)
        for (int i = 0; i <= sx; i++) V(mesh, -w * 0.5f + w * (float)i / (float)sx, 0, -d * 0.5f + d * (float)k / (float)sz);
    for (int k = 0; k < sz; k++)
        for (int i = 0; i < sx; i++) {
            int a = k * (sx + 1) + i;
            quad(mesh, a, a + sx + 1, a + sx + 2, a + 1);    // faces up (+y)
        }
}

static void cylinder(EditMesh *mesh, const float *p) {
    float r = p[0], h = p[1];
    int sides = (int)p[2], rows = (int)p[3];
    if (sides < 3) sides = 3;
    if (rows < 1) rows = 1;
    for (int k = 0; k <= rows; k++)
        for (int i = 0; i < sides; i++) {
            float a = 2.0f * PI * (float)i / (float)sides;
            V(mesh, cosf(a) * r, h * (float)k / (float)rows, sinf(a) * r);
        }
    for (int k = 0; k < rows; k++)
        for (int i = 0; i < sides; i++) {
            int j = (i + 1) % sides;
            quad(mesh, k * sides + i, (k + 1) * sides + i, (k + 1) * sides + j, k * sides + j);
        }
    int cap[512];
    int n = sides < 512 ? sides : 512;
    for (int i = 0; i < n; i++) cap[i] = rows * sides + (n - 1 - i);
    EditMesh_AddFace(mesh, cap, n);
    for (int i = 0; i < n; i++) cap[i] = i;
    EditMesh_AddFace(mesh, cap, n);
    face_out(mesh);
}

static void cone(EditMesh *mesh, const float *p) {
    float r = p[0], h = p[1];
    int sides = (int)p[2];
    if (sides < 3) sides = 3;
    if (sides > 512) sides = 512;
    for (int i = 0; i < sides; i++) {
        float a = 2.0f * PI * (float)i / (float)sides;
        V(mesh, cosf(a) * r, 0, sinf(a) * r);
    }
    int top = V(mesh, 0, h, 0);
    for (int i = 0; i < sides; i++) tri(mesh, i, top, (i + 1) % sides);
    int cap[512];
    for (int i = 0; i < sides; i++) cap[i] = i;
    EditMesh_AddFace(mesh, cap, sides);
    face_out(mesh);
}

static void sphere(EditMesh *mesh, const float *p) {
    float r = p[0];
    int rings = (int)p[1], segs = (int)p[2];
    if (rings < 2) rings = 2;
    if (segs < 3) segs = 3;
    int bottom = V(mesh, 0, 0, 0);
    for (int k = 1; k < rings; k++) {
        float t = PI * (float)k / (float)rings, y = r - cosf(t) * r, rr = sinf(t) * r;
        for (int i = 0; i < segs; i++) {
            float a = 2.0f * PI * (float)i / (float)segs;
            V(mesh, cosf(a) * rr, y, sinf(a) * rr);
        }
    }
    int top = V(mesh, 0, 2 * r, 0);
    for (int i = 0; i < segs; i++) tri(mesh, bottom, 1 + i, 1 + (i + 1) % segs);
    for (int k = 0; k + 1 < rings - 1; k++)
        for (int i = 0; i < segs; i++) {
            int j = (i + 1) % segs, a = 1 + k * segs, b = 1 + (k + 1) * segs;
            quad(mesh, a + i, b + i, b + j, a + j);
        }
    int last = 1 + (rings - 2) * segs;
    for (int i = 0; i < segs; i++) tri(mesh, last + i, top, last + (i + 1) % segs);
    face_out(mesh);
}

static void torus(EditMesh *mesh, const float *p) {
    float R = p[0], r = p[1];
    int rings = (int)p[2], sides = (int)p[3];
    if (rings < 3) rings = 3;
    if (sides < 3) sides = 3;
    for (int k = 0; k < rings; k++) {
        float a = 2.0f * PI * (float)k / (float)rings;
        for (int i = 0; i < sides; i++) {
            float b = 2.0f * PI * (float)i / (float)sides, d = R + cosf(b) * r;
            V(mesh, cosf(a) * d, r + sinf(b) * r, sinf(a) * d);
        }
    }
    for (int k = 0; k < rings; k++)
        for (int i = 0; i < sides; i++) {
            int k2 = (k + 1) % rings, i2 = (i + 1) % sides;
            quad(mesh, k * sides + i, k * sides + i2, k2 * sides + i2, k2 * sides + i);
        }
    face_out(mesh);
}

static void stairs(EditMesh *mesh, const float *p) {
    float w = p[0], h = p[1], d = p[2];
    int steps = (int)p[3];
    if (steps < 1) steps = 1;
    if (steps > 200) steps = 200;
    Vector2 pts[404];
    int n = 0;
    float sd = d / (float)steps, sh = h / (float)steps;
    // the side outline (z forward, y up): along the bottom, up the back, then down the steps
    pts[n++] = (Vector2){ -d * 0.5f, 0 };
    pts[n++] = (Vector2){ d * 0.5f, 0 };
    pts[n++] = (Vector2){ d * 0.5f, h };
    for (int s = steps - 1; s >= 0; s--) {
        float z = -d * 0.5f + sd * (float)s, y = sh * (float)(s + 1);
        pts[n++] = (Vector2){ z, y };
        if (s > 0) pts[n++] = (Vector2){ z, y - sh };
    }
    solid_outline(mesh, pts, n, w, map_zy);
}

static void arch(EditMesh *mesh, const float *p) {
    float r = p[0], t = p[1], d = p[2], ang = p[4] * DEG2RAD;
    int segs = (int)p[3];
    if (segs < 1) segs = 1;
    if (segs > 250) segs = 250;
    Vector2 pts[504];
    int n = 0;
    float start = (PI - ang) * 0.5f;
    for (int i = 0; i <= segs; i++) {             // the outer edge, right to left
        float a = start + ang * (float)i / (float)segs;
        pts[n++] = (Vector2){ cosf(a) * (r + t), sinf(a) * (r + t) };
    }
    for (int i = segs; i >= 0; i--) {             // the inner edge back
        float a = start + ang * (float)i / (float)segs;
        pts[n++] = (Vector2){ cosf(a) * r, sinf(a) * r };
    }
    // Solid between each pair of outer/inner points: quads, not one concave outline
    int base = mesh->vert_count;
    for (int i = 0; i < n; i++) V(mesh, pts[i].x, pts[i].y, -d * 0.5f);
    for (int i = 0; i < n; i++) V(mesh, pts[i].x, pts[i].y, d * 0.5f);
    for (int i = 0; i < segs; i++) {
        int o0 = i, o1 = i + 1, i0 = n - 1 - i, i1 = n - 2 - i;
        quad(mesh, base + o0, base + o1, base + i1, base + i0);                     // back face
        quad(mesh, base + n + o0, base + n + i0, base + n + i1, base + n + o1);     // front face
        quad(mesh, base + o0, base + n + o0, base + n + o1, base + o1);             // outside
        quad(mesh, base + i0, base + i1, base + n + i1, base + n + i0);             // inside
    }
    int e0 = 0, e1 = n - 1, f0 = segs, f1 = segs + 1;                           // the two ends
    quad(mesh, base + e0, base + e1, base + n + e1, base + n + e0);
    quad(mesh, base + f0, base + n + f0, base + n + f1, base + f1);
    face_out(mesh);
}

static void prism(EditMesh *mesh, const float *p) {
    float w = p[0], h = p[1], d = p[2];
    Vector2 pts[3] = { { -w * 0.5f, 0 }, { w * 0.5f, 0 }, { 0, h } };
    solid_outline(mesh, pts, 3, d, map_xy);
}

#define MAX_SHAPES 32
static EditMeshShape shapes[MAX_SHAPES] = {
    { "Cube", { "Width", "Height", "Depth" }, { 1, 1, 1 }, { 0.01f, 0.01f, 0.01f }, { 1000, 1000, 1000 }, { 0 }, cube },
    { "Plane", { "Width", "Depth", "Columns", "Rows" }, { 4, 4, 1, 1 }, { 0.01f, 0.01f, 1, 1 }, { 1000, 1000, 64, 64 }, { 0, 0, 1, 1 }, plane },
    { "Cylinder", { "Radius", "Height", "Sides", "Rows" }, { 0.5f, 1, 16, 1 }, { 0.01f, 0.01f, 3, 1 }, { 1000, 1000, 128, 64 }, { 0, 0, 1, 1 }, cylinder },
    { "Cone", { "Radius", "Height", "Sides" }, { 0.5f, 1, 16 }, { 0.01f, 0.01f, 3 }, { 1000, 1000, 128 }, { 0, 0, 1 }, cone },
    { "Sphere", { "Radius", "Rings", "Segments" }, { 0.5f, 8, 16 }, { 0.01f, 2, 3 }, { 1000, 64, 128 }, { 0, 1, 1 }, sphere },
    { "Torus", { "Radius", "Tube", "Rings", "Sides" }, { 1, 0.25f, 24, 12 }, { 0.01f, 0.01f, 3, 3 }, { 1000, 1000, 128, 64 }, { 0, 0, 1, 1 }, torus },
    { "Stairs", { "Width", "Height", "Depth", "Steps" }, { 2, 2, 3, 6 }, { 0.01f, 0.01f, 0.01f, 1 }, { 1000, 1000, 1000, 200 }, { 0, 0, 0, 1 }, stairs },
    { "Arch", { "Radius", "Thickness", "Depth", "Segments", "Angle" }, { 1.5f, 0.4f, 1, 12, 180 }, { 0.01f, 0.01f, 0.01f, 1, 1 }, { 1000, 1000, 1000, 250, 360 }, { 0, 0, 0, 1, 0 }, arch },
    { "Prism", { "Width", "Height", "Depth" }, { 1, 1, 1 }, { 0.01f, 0.01f, 0.01f }, { 1000, 1000, 1000 }, { 0 }, prism },
};
static int shape_count = 9;

int EditMesh_ShapeCount(void) { return shape_count; }
const EditMeshShape *EditMesh_ShapeAt(int i) { return i >= 0 && i < shape_count ? &shapes[i] : NULL; }

const EditMeshShape *EditMesh_FindShape(const char *name) {
    for (int i = 0; name && i < shape_count; i++) {
        const char *a = shapes[i].name, *b = name;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; }
        if (!*a && !*b) return &shapes[i];
    }
    return NULL;
}

bool EditMesh_RegisterShape(const EditMeshShape *s) {
    if (!s || !s->name || !s->build || EditMesh_FindShape(s->name) || shape_count >= MAX_SHAPES) return false;
    shapes[shape_count++] = *s;
    return true;
}

static Vector3 map_ground(float a, float b, float c) { return (Vector3){ a, c, b }; }

EditMesh *EditMesh_FromOutline(const Vector2 *pts, int n, float height) {
    if (!pts || n < 3 || n > 512) return NULL;
    EditMesh *mesh = EditMesh_New();
    if (!mesh) return NULL;
    if (height > 1e-5f) {
        solid_outline(mesh, pts, n, height, map_ground);       // centred on y = 0: lifted below
        for (int i = 0; i < mesh->vert_count; i++) mesh->verts[i].y += height * 0.5f;
    } else {
        int v[512];
        for (int i = 0; i < n; i++) v[i] = V(mesh, pts[i].x, 0, pts[i].y);
        EditMesh_AddFace(mesh, v, n);
        if (EditMesh_FaceNormal(mesh, 0).y < 0) { int f = 0; EditMesh_FlipFaces(mesh, &f, 1); }
    }
    return mesh;
}

EditMesh *EditMesh_MakeShape(const char *name, const float *params) {
    const EditMeshShape *s = EditMesh_FindShape(name);
    if (!s) return NULL;
    float p[EDITMESH_SHAPE_PARAMS];
    for (int i = 0; i < EDITMESH_SHAPE_PARAMS; i++) {
        // Only named parameters are read: a caller's array holds just those
        float v = params && s->param_names[i] ? params[i] : s->defaults[i];
        if (s->min[i] < s->max[i]) v = Clamp(v, s->min[i], s->max[i]);
        if (s->whole[i]) v = roundf(v);
        p[i] = v;
    }
    EditMesh *mesh = EditMesh_New();
    if (!mesh) return NULL;
    s->build(mesh, p);
    return mesh;
}
