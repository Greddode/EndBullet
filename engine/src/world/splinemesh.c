// SplineMesh (splinemesh.h): building a mesh along a spline. No window or GPU is used here.
#include "engine/splinemesh.h"
#include <raymath.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// ---------- The component ----------

static const char *const kind_names[] = { "Ribbon", "Box", "Pipe", "Bend", "Repeat" };
static const char *const axis_names[] = { "X", "Z" };
static const char *const collider_names[] = { "None", "Mesh" };
#define PROFILE_KIND "kind==Ribbon|Box|Pipe"
#define PIECE_KIND "kind==Bend|Repeat"

static const FieldInfo mesh_fields[] = {
    REFLECT_FIELD(CSplineMesh, kind, FIELD_ENUM, .enum_names = kind_names, .enum_count = SPLINE_MESH_KIND_COUNT,
                  .tooltip = "Ribbon: a flat strip (road, river). Box: a bar (wall). Pipe: a tube. Bend: your model, bent along the curve. Repeat: your model, again and again"),
    REFLECT_FIELD(CSplineMesh, width, FIELD_F32, .min = 0.01f, .max = 200, .step = 0.1f, .visible_if = PROFILE_KIND, .tooltip = "Metres across (a Pipe's diameter)"),
    REFLECT_FIELD(CSplineMesh, height, FIELD_F32, .min = 0.01f, .max = 100, .step = 0.1f, .visible_if = "kind==Box", .tooltip = "Metres tall"),
    REFLECT_FIELD(CSplineMesh, sides, FIELD_I32, .min = 3, .max = 48, .visible_if = "kind==Pipe", .tooltip = "Sides round the tube"),
    REFLECT_FIELD(CSplineMesh, offset, FIELD_F32, .min = -100, .max = 100, .step = 0.05f, .visible_if = PROFILE_KIND, .tooltip = "Lifts the shape (metres)"),
    REFLECT_FIELD(CSplineMesh, uv_length, FIELD_F32, .min = 0.05f, .max = 1000, .step = 0.5f, .visible_if = PROFILE_KIND, .tooltip = "Metres of curve for one repeat of the texture"),
    REFLECT_FIELD(CSplineMesh, caps, FIELD_BOOL, .visible_if = "kind==Box|Pipe", .tooltip = "Close the ends of an open curve"),
    REFLECT_FIELD(CSplineMesh, drape, FIELD_BOOL, .visible_if = PROFILE_KIND, .tooltip = "Follow the terrain's height instead of the curve's (a road over hills)"),
    REFLECT_FIELD(CSplineMesh, lift, FIELD_F32, .min = -10, .max = 10, .step = 0.01f, .visible_if = "drape", .tooltip = "Metres above the ground (keeps a road from sinking into it)"),
    REFLECT_FIELD(CSplineMesh, piece, FIELD_ASSET, .visible_if = PIECE_KIND, .tooltip = "The model to repeat. It runs along its X axis (or Z), Y up"),
    REFLECT_FIELD(CSplineMesh, axis, FIELD_ENUM, .enum_names = axis_names, .enum_count = 2, .visible_if = PIECE_KIND, .tooltip = "The axis the model's length runs along"),
    REFLECT_FIELD(CSplineMesh, piece_scale, FIELD_F32, .min = 0.01f, .max = 100, .step = 0.05f, .visible_if = PIECE_KIND, .tooltip = "Size of the model (its length is fitted to the curve in Bend)"),
    REFLECT_FIELD(CSplineMesh, spacing, FIELD_F32, .min = 0, .max = 1000, .step = 0.1f, .visible_if = "kind==Repeat", .tooltip = "Metres between copies (0: the model's own length)"),
    REFLECT_FIELD(CSplineMesh, step, FIELD_F32, .min = 0.1f, .max = 50, .step = 0.1f, .tooltip = "Detail: metres between cross-sections (Ribbon, Box, Pipe), or the longest polygon left along the curve in a Bend (longer ones are cut so they bend)"),
    REFLECT_FIELD(CSplineMesh, point_piece, FIELD_ASSET, .tooltip = "A model put at every point of the curve (towers, posts), turned to face along it"),
    REFLECT_FIELD(CSplineMesh, point_scale, FIELD_F32, .min = 0.01f, .max = 100, .step = 0.05f, .tooltip = "Size of that model"),
    REFLECT_FIELD(CSplineMesh, upright, FIELD_BOOL, .tooltip = "Stand straight up on slopes (else it tilts with the curve)"),
    REFLECT_FIELD(CSplineMesh, collider, FIELD_ENUM, .enum_names = collider_names, .enum_count = 2, .tooltip = "Mesh: gives the entity a Collider that uses the built mesh (when it has none)"),
    REFLECT_FIELD(CSplineMesh, built, FIELD_U32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const CSplineMesh mesh_defaults = {
    .kind = SPLINE_MESH_RIBBON, .width = 4, .height = 2, .sides = 12, .uv_length = 4, .caps = true, .lift = 0.05f,
    .piece_scale = 1, .step = 0.5f, .point_scale = 1, .upright = true,
};
const TypeInfo CSplineMeshType = REFLECT_NAMED_TYPE(CSplineMesh, "SplineMesh", mesh_fields, &mesh_defaults,
    .tooltip = "Builds a mesh along this entity's Spline: a road, river, wall, pipe, or your own model bent or repeated along it");

uint32_t SplineMesh_Hash(const CSplineMesh *m) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < CSplineMeshType.field_count; i++) {
        const FieldInfo *f = &CSplineMeshType.fields[i];
        if (f->flags & FIELD_TRANSIENT) continue;
        const unsigned char *p = (const unsigned char *)m + f->offset;
        size_t n = f->size;
        if (f->kind == FIELD_STRING || f->kind == FIELD_ASSET) n = strnlen((const char *)p, f->size);
        for (size_t k = 0; k < n; k++) h = (h ^ p[k]) * 16777619u;
        h = (h ^ 0xA5u) * 16777619u;
    }
    return h;
}

// ---------- Geometry in progress ----------

typedef struct { Vector3 p, n; Vector2 uv; } GV;
typedef struct { float *p, *n, *uv; int count, cap, material; } GPart;
typedef struct { GPart *parts; int count, cap; bool oom; long triangles; } Geo;

#define MAX_TRIANGLES 600000L        // a runaway setting stops here instead of eating the memory

static GPart *part_for(Geo *g, int material) {
    for (int i = 0; i < g->count; i++) if (g->parts[i].material == material) return &g->parts[i];
    if (g->count == g->cap) {
        int cap = g->cap ? g->cap * 2 : 4;
        GPart *np = realloc(g->parts, (size_t)cap * sizeof *np);
        if (!np) { g->oom = true; return NULL; }
        g->parts = np; g->cap = cap;
    }
    GPart *p = &g->parts[g->count++];
    memset(p, 0, sizeof *p);
    p->material = material;
    return p;
}

static void tri(Geo *g, int material, GV a, GV b, GV c) {
    if (g->oom || g->triangles >= MAX_TRIANGLES) return;
    GPart *p = part_for(g, material);
    if (!p) return;
    if (p->count + 3 > p->cap) {
        int cap = p->cap ? p->cap * 2 : 384;
        float *np = realloc(p->p, (size_t)cap * 3 * sizeof(float)), *nn, *nu;
        if (!np) { g->oom = true; return; }
        p->p = np;
        if (!(nn = realloc(p->n, (size_t)cap * 3 * sizeof(float)))) { g->oom = true; return; }
        p->n = nn;
        if (!(nu = realloc(p->uv, (size_t)cap * 2 * sizeof(float)))) { g->oom = true; return; }
        p->uv = nu;
        p->cap = cap;
    }
    const GV v[3] = { a, b, c };
    for (int i = 0; i < 3; i++) {
        float *pp = p->p + 3 * (p->count + i), *nn = p->n + 3 * (p->count + i), *uu = p->uv + 2 * (p->count + i);
        pp[0] = v[i].p.x; pp[1] = v[i].p.y; pp[2] = v[i].p.z;
        nn[0] = v[i].n.x; nn[1] = v[i].n.y; nn[2] = v[i].n.z;
        uu[0] = v[i].uv.x; uu[1] = v[i].uv.y;
    }
    p->count += 3;
    g->triangles++;
}

// A triangle that faces 'want' (turned round if it does not)
static void tri_facing(Geo *g, int material, GV a, GV b, GV c, Vector3 want) {
    Vector3 n = Vector3CrossProduct(Vector3Subtract(b.p, a.p), Vector3Subtract(c.p, a.p));
    if (Vector3DotProduct(n, want) < 0) { GV t = b; b = c; c = t; }
    tri(g, material, a, b, c);
}

// ---------- Profiles: Ribbon, Box, Pipe ----------

typedef struct { float x0, y0, x1, y1, nx0, ny0, nx1, ny1, u0, u1; } Edge;
#define MAX_EDGES 70

// The cross-section as edges, in order, with the solid on the right of the way round (so each
// edge's normal is to its left); poly: the outline's points, for the end caps
static int profile(const CSplineMesh *m, bool drape, Edge *e, Vector2 *poly, int *poly_n) {
    float w = fmaxf(m->width, 0.001f), uvl = fmaxf(m->uv_length, 0.001f), off = m->offset;
    int n = 0;
    *poly_n = 0;
    if (m->kind == SPLINE_MESH_RIBBON) {
        int across = drape ? (int)Clamp(ceilf(w), 2, 64) : 1;
        for (int j = 0; j < across; j++) {
            float a = (float)j / (float)across, b = (float)(j + 1) / (float)across;
            e[n++] = (Edge){ -w / 2 + w * a, off, -w / 2 + w * b, off, 0, 1, 0, 1, a, b };
        }
    } else if (m->kind == SPLINE_MESH_BOX) {
        float h = fmaxf(m->height, 0.001f);
        float x0 = -w / 2, x1 = w / 2, y0 = off, y1 = off + h;
        e[n++] = (Edge){ x0, y1, x1, y1, 0, 1, 0, 1, 0, w / uvl };               // top
        e[n++] = (Edge){ x1, y1, x1, y0, 1, 0, 1, 0, 0, h / uvl };               // right
        e[n++] = (Edge){ x1, y0, x0, y0, 0, -1, 0, -1, 0, w / uvl };             // bottom
        e[n++] = (Edge){ x0, y0, x0, y1, -1, 0, -1, 0, 0, h / uvl };             // left
        poly[0] = (Vector2){ x0, y1 }; poly[1] = (Vector2){ x1, y1 }; poly[2] = (Vector2){ x1, y0 }; poly[3] = (Vector2){ x0, y0 };
        *poly_n = 4;
    } else {
        int sides = (int)Clamp((float)m->sides, 3, 48);
        float r = w / 2, cy = off + r;
        for (int i = 0; i < sides; i++) {
            float a0 = 2 * PI * (float)i / (float)sides, a1 = 2 * PI * (float)(i + 1) / (float)sides;
            e[n++] = (Edge){ r * sinf(a0), cy + r * cosf(a0), r * sinf(a1), cy + r * cosf(a1),
                             sinf(a0), cosf(a0), sinf(a1), cosf(a1), (float)i / (float)sides, (float)(i + 1) / (float)sides };
            poly[i] = (Vector2){ r * sinf(a0), cy + r * cosf(a0) };
        }
        *poly_n = sides;
    }
    return n;
}

typedef struct {
    const SplineBuildContext *ctx;
    Matrix from_world;
    bool drape;
    bool upright;
} Ctx;

// Local point -> where the ground puts it, for a draped shape (the point's own height is replaced)
static Vector3 drape_point(const Ctx *c, Vector3 local, float vert, float lift) {
    Vector3 w = Vector3Transform(local, c->ctx->to_world);
    float ground = c->ctx->height ? c->ctx->height(w.x, w.z, c->ctx->user) : 0;
    w.y = ground + lift + vert;
    return Vector3Transform(w, c->from_world);
}

static Vector3 ground_normal(const Ctx *c, Vector3 local) {
    Vector3 w = Vector3Transform(local, c->ctx->to_world);
    if (!c->ctx->height) return (Vector3){ 0, 1, 0 };
    float hx0 = c->ctx->height(w.x - 0.5f, w.z, c->ctx->user), hx1 = c->ctx->height(w.x + 0.5f, w.z, c->ctx->user);
    float hz0 = c->ctx->height(w.x, w.z - 0.5f, c->ctx->user), hz1 = c->ctx->height(w.x, w.z + 0.5f, c->ctx->user);
    Vector3 n = Vector3Normalize((Vector3){ hx0 - hx1, 1.0f, hz0 - hz1 });
    Matrix lin = c->from_world;
    lin.m12 = lin.m13 = lin.m14 = 0;
    return Vector3Normalize(Vector3Transform(n, lin));
}

static void sweep(Geo *g, const SplineLine *line, const CSplineMesh *m, const Ctx *c) {
    Edge edges[MAX_EDGES];
    Vector2 poly[MAX_EDGES];
    int poly_n;
    int ne = profile(m, c->drape, edges, poly, &poly_n);
    float len = line->length, uvl = fmaxf(m->uv_length, 0.001f);
    int segs = line->point_count > 1 ? (line->closed ? line->point_count : line->point_count - 1) : 1;
    int rings = (int)ceilf(len / Clamp(m->step, 0.1f, 4.0f));
    if (rings < 4 * segs) rings = 4 * segs;
    if (rings > 8000) rings = 8000;
    bool pipe = m->kind == SPLINE_MESH_PIPE, ribbon = m->kind == SPLINE_MESH_RIBBON;
    bool level = c->upright && !pipe;

    // every ring: where each edge point lands, and its normal
    typedef struct { Vector3 p0, p1, n0, n1; } RingEdge;
    RingEdge *prev = malloc((size_t)ne * sizeof *prev), *cur = malloc((size_t)ne * sizeof *cur);
    Vector3 first_t = { 0 }, last_t = { 0 }, first_c = { 0 }, last_c = { 0 }, first_r = { 0 }, last_r = { 0 }, first_u = { 0 }, last_u = { 0 };
    if (!prev || !cur) { free(prev); free(cur); g->oom = true; return; }
    for (int k = 0; k <= rings; k++) {
        float d = len * (float)k / (float)rings;
        Vector3 pos, t, right, up_perp;
        SplineLine_At(line, d, &pos, &t);
        if (line->closed && k == rings) SplineLine_At(line, 0, &pos, &t);
        Spline_Frame(t, &right, &up_perp);
        Vector3 up_off = level ? (Vector3){ 0, 1, 0 } : up_perp;
        for (int i = 0; i < ne; i++) {
            const Edge *e = &edges[i];
            RingEdge *r = &cur[i];
            Vector3 pa = Vector3Add(Vector3Add(pos, Vector3Scale(right, e->x0)), Vector3Scale(up_off, e->y0));
            Vector3 pb = Vector3Add(Vector3Add(pos, Vector3Scale(right, e->x1)), Vector3Scale(up_off, e->y1));
            r->n0 = Vector3Normalize(Vector3Add(Vector3Scale(right, e->nx0), Vector3Scale(up_perp, e->ny0)));
            r->n1 = Vector3Normalize(Vector3Add(Vector3Scale(right, e->nx1), Vector3Scale(up_perp, e->ny1)));
            if (c->drape) {
                pa = drape_point(c, pa, e->y0, m->lift);
                pb = drape_point(c, pb, e->y1, m->lift);
                if (ribbon) { r->n0 = ground_normal(c, pa); r->n1 = ground_normal(c, pb); }
            }
            r->p0 = pa; r->p1 = pb;
        }
        if (k > 0) {
            float v0 = (len * (float)(k - 1) / (float)rings) / uvl, v1 = d / uvl;
            for (int i = 0; i < ne; i++) {
                const Edge *e = &edges[i];
                GV a0 = { prev[i].p0, prev[i].n0, { e->u0, v0 } }, a1 = { prev[i].p1, prev[i].n1, { e->u1, v0 } };
                GV b0 = { cur[i].p0, cur[i].n0, { e->u0, v1 } }, b1 = { cur[i].p1, cur[i].n1, { e->u1, v1 } };
                tri(g, 0, a0, a1, b0);
                tri(g, 0, a1, b1, b0);
            }
        }
        if (k == 0) { first_t = t; first_c = pos; first_r = right; first_u = up_off; }
        if (k == rings) { last_t = t; last_c = pos; last_r = right; last_u = up_off; }
        RingEdge *tmp = prev; prev = cur; cur = tmp;
    }
    free(prev); free(cur);

    if (m->caps && poly_n >= 3 && !line->closed) {
        for (int end = 0; end < 2; end++) {
            Vector3 pos = end ? last_c : first_c, right = end ? last_r : first_r, up = end ? last_u : first_u;
            Vector3 want = end ? last_t : Vector3Negate(first_t);
            Vector2 mid = { 0, 0 };
            for (int i = 0; i < poly_n; i++) { mid.x += poly[i].x / (float)poly_n; mid.y += poly[i].y / (float)poly_n; }
            Vector3 pm = Vector3Add(Vector3Add(pos, Vector3Scale(right, mid.x)), Vector3Scale(up, mid.y));
            for (int i = 0; i < poly_n; i++) {
                Vector2 a = poly[i], b = poly[(i + 1) % poly_n];
                GV va = { Vector3Add(Vector3Add(pos, Vector3Scale(right, a.x)), Vector3Scale(up, a.y)), want, { a.x / uvl, a.y / uvl } };
                GV vb = { Vector3Add(Vector3Add(pos, Vector3Scale(right, b.x)), Vector3Scale(up, b.y)), want, { b.x / uvl, b.y / uvl } };
                GV vm = { pm, want, { mid.x / uvl, mid.y / uvl } };
                if (c->drape) {          // a draped tube or bar's ends stay with the ground
                    va.p = drape_point(c, va.p, a.y, m->lift); vb.p = drape_point(c, vb.p, b.y, m->lift); vm.p = drape_point(c, vm.p, mid.y, m->lift);
                }
                tri_facing(g, 0, vm, va, vb, want);
            }
        }
    }
}

// ---------- Pieces ----------

// One corner of a source triangle in the frame of the curve: a is along the model's length,
// lat to the right of it, vert up
typedef struct { float a, lat, vert, na, nl, nv; Vector2 uv; } SV;

static SV source_vertex(const SplinePiecePart *part, int i, int axis, Vector3 face_n) {
    const float *p = &part->positions[3 * i];
    float nx, ny, nz;
    if (part->normals) { nx = part->normals[3 * i]; ny = part->normals[3 * i + 1]; nz = part->normals[3 * i + 2]; }
    else { nx = face_n.x; ny = face_n.y; nz = face_n.z; }
    Vector2 uv = part->uvs ? (Vector2){ part->uvs[2 * i], part->uvs[2 * i + 1] } : (Vector2){ 0, 0 };
    if (axis == SPLINE_AXIS_X) return (SV){ p[0], p[2], p[1], nx, nz, ny, uv };
    return (SV){ p[2], -p[0], p[1], nz, -nx, ny, uv };
}

static int part_triangles(const SplinePiecePart *part) {
    return part->indices ? part->triangle_count : part->vertex_count / 3;
}

static void part_triangle(const SplinePiecePart *part, int t, int axis, SV out[3]) {
    int idx[3];
    for (int k = 0; k < 3; k++) {
        idx[k] = part->indices ? part->indices[3 * t + k] : 3 * t + k;
        if (idx[k] >= part->vertex_count || idx[k] < 0) idx[k] = 0;
    }
    const float *a = &part->positions[3 * idx[0]], *b = &part->positions[3 * idx[1]], *c = &part->positions[3 * idx[2]];
    Vector3 fn = Vector3CrossProduct(Vector3Subtract((Vector3){ b[0], b[1], b[2] }, (Vector3){ a[0], a[1], a[2] }),
                                     Vector3Subtract((Vector3){ c[0], c[1], c[2] }, (Vector3){ a[0], a[1], a[2] }));
    fn = Vector3Length(fn) > 1e-12f ? Vector3Normalize(fn) : (Vector3){ 0, 1, 0 };
    for (int k = 0; k < 3; k++) out[k] = source_vertex(part, idx[k], axis, fn);
}

static bool piece_extent(const SplinePiece *pc, int axis, float *lo, float *hi) {
    float mn = 1e30f, mx = -1e30f;
    for (int i = 0; i < pc->part_count; i++) {
        const SplinePiecePart *p = &pc->parts[i];
        for (int v = 0; v < p->vertex_count; v++) {
            float a = p->positions[3 * v + (axis == SPLINE_AXIS_X ? 0 : 2)];
            if (a < mn) mn = a;
            if (a > mx) mx = a;
        }
    }
    if (mx < mn) return false;
    *lo = mn; *hi = mx;
    return true;
}

static SV sv_mid(SV a, SV b) {
    return (SV){ (a.a + b.a) / 2, (a.lat + b.lat) / 2, (a.vert + b.vert) / 2, (a.na + b.na) / 2, (a.nl + b.nl) / 2, (a.nv + b.nv) / 2,
                 { (a.uv.x + b.uv.x) / 2, (a.uv.y + b.uv.y) / 2 } };
}

typedef struct {
    Geo *g;
    const SplineLine *line;
    int material;
    float lo, span;             // the piece's extent along its axis
    float d0, d1;               // where its copy lies along the curve
    float scale, max_len;
    bool upright;
} Bend;

static GV bend_vertex(const Bend *b, SV v) {
    float u = b->span > 1e-9f ? (v.a - b->lo) / b->span : 0;
    float d = b->d0 + u * (b->d1 - b->d0);
    Vector3 pos, t, right, up_perp;
    SplineLine_At(b->line, d, &pos, &t);
    Spline_Frame(t, &right, &up_perp);
    Vector3 up_off = b->upright ? (Vector3){ 0, 1, 0 } : up_perp;
    GV out;
    out.p = Vector3Add(Vector3Add(pos, Vector3Scale(right, v.lat * b->scale)), Vector3Scale(up_off, v.vert * b->scale));
    Vector3 n = Vector3Add(Vector3Add(Vector3Scale(t, v.na), Vector3Scale(right, v.nl)), Vector3Scale(up_perp, v.nv));
    out.n = Vector3Length(n) > 1e-9f ? Vector3Normalize(n) : up_perp;
    out.uv = v.uv;
    return out;
}

static void bend_tri(const Bend *b, SV v0, SV v1, SV v2, int depth) {
    if (b->g->oom || b->g->triangles >= MAX_TRIANGLES) return;
    float k = b->span > 1e-9f ? (b->d1 - b->d0) / b->span : 0;
    SV v[3] = { v0, v1, v2 };
    int worst = -1;
    float worst_len = b->max_len;
    for (int i = 0; i < 3; i++) {
        float along = fabsf(v[i].a - v[(i + 1) % 3].a) * k;
        if (along > worst_len) { worst_len = along; worst = i; }
    }
    if (worst >= 0 && depth < 7) {
        SV x = v[worst], y = v[(worst + 1) % 3], z = v[(worst + 2) % 3], m = sv_mid(x, y);
        bend_tri(b, x, m, z, depth + 1);
        bend_tri(b, m, y, z, depth + 1);
        return;
    }
    tri(b->g, b->material, bend_vertex(b, v0), bend_vertex(b, v1), bend_vertex(b, v2));
}

static void bend_pieces(Geo *g, const SplineLine *line, const CSplineMesh *m, const SplinePiece *pc) {
    float lo, hi;
    if (!pc || !piece_extent(pc, m->axis, &lo, &hi) || hi - lo < 1e-5f || line->length <= 1e-5f) return;
    float sc = m->piece_scale > 0 ? m->piece_scale : 1, len = line->length;
    int count = (int)floorf(len / ((hi - lo) * sc) + 0.5f);
    if (count < 1) count = 1;
    if (count > 4000) count = 4000;
    for (int i = 0; i < count; i++) {
        float d0 = len * (float)i / (float)count, d1 = len * (float)(i + 1) / (float)count;
        // polygons are only cut where the curve turns: a straight stretch keeps the model's own polygons
        float turn = 0;
        Vector3 prev_dir;
        SplineLine_At(line, d0, NULL, &prev_dir);
        for (int k = 1; k <= 8; k++) {
            Vector3 dir;
            SplineLine_At(line, d0 + (d1 - d0) * (float)k / 8, NULL, &dir);
            turn += acosf(Clamp(Vector3DotProduct(prev_dir, dir), -1, 1));
            prev_dir = dir;
        }
        float max_len = turn < 0.02f ? 1e30f : fminf(Clamp(m->step, 0.1f, 50.0f), (d1 - d0) / ceilf(turn / 0.1f));
        for (int pi = 0; pi < pc->part_count; pi++) {
            const SplinePiecePart *part = &pc->parts[pi];
            Bend b = { g, line, part->material, lo, hi - lo, d0, d1, sc, max_len, m->upright };
            int nt = part_triangles(part);
            for (int t = 0; t < nt; t++) {
                SV v[3];
                part_triangle(part, t, m->axis, v);
                bend_tri(&b, v[0], v[1], v[2], 0);
            }
        }
    }
}

// A copy of the piece, not bent: its origin at 'at', turned to face along 'dir'
static void place_piece(Geo *g, const SplinePiece *pc, int axis, Vector3 at, Vector3 dir, float scale, bool upright) {
    Vector3 f = dir, r, u;
    if (upright) {
        f = Vector3Normalize((Vector3){ dir.x, 0, dir.z });
        if (Vector3Length((Vector3){ dir.x, 0, dir.z }) < 1e-4f) f = (Vector3){ 0, 0, -1 };
        r = Vector3Normalize(Vector3CrossProduct(f, (Vector3){ 0, 1, 0 }));
        u = (Vector3){ 0, 1, 0 };
    } else {
        Spline_Frame(dir, &r, &u);
    }
    for (int pi = 0; pi < pc->part_count; pi++) {
        const SplinePiecePart *part = &pc->parts[pi];
        int nt = part_triangles(part);
        for (int t = 0; t < nt; t++) {
            SV v[3];
            part_triangle(part, t, axis, v);
            GV o[3];
            for (int k = 0; k < 3; k++) {
                o[k].p = Vector3Add(Vector3Add(Vector3Add(at, Vector3Scale(f, v[k].a * scale)), Vector3Scale(r, v[k].lat * scale)), Vector3Scale(u, v[k].vert * scale));
                Vector3 n = Vector3Add(Vector3Add(Vector3Scale(f, v[k].na), Vector3Scale(r, v[k].nl)), Vector3Scale(u, v[k].nv));
                o[k].n = Vector3Length(n) > 1e-9f ? Vector3Normalize(n) : u;
                o[k].uv = v[k].uv;
            }
            tri(g, part->material, o[0], o[1], o[2]);
        }
    }
}

static void repeat_pieces(Geo *g, const SplineLine *line, const CSplineMesh *m, const SplinePiece *pc) {
    float lo, hi;
    if (!pc || !piece_extent(pc, m->axis, &lo, &hi) || line->length <= 1e-5f) return;
    float sc = m->piece_scale > 0 ? m->piece_scale : 1, len = line->length;
    float spacing = m->spacing > 0.01f ? m->spacing : fmaxf((hi - lo) * sc, 0.05f);
    int n = (int)floorf(len / spacing + 0.5f);
    if (n < 1) n = 1;
    if (n > 4000) n = 4000;
    int copies = line->closed ? n : n + 1;
    for (int i = 0; i < copies; i++) {
        Vector3 pos, dir;
        SplineLine_At(line, len * (float)i / (float)n, &pos, &dir);
        place_piece(g, pc, m->axis, pos, dir, sc, m->upright);
    }
}

static void point_pieces(Geo *g, const SplineLine *line, const CSpline *s, const CSplineMesh *m, const SplinePiece *pc) {
    if (!pc) return;
    float sc = m->point_scale > 0 ? m->point_scale : 1;
    for (int i = 0; i < s->count; i++) {
        Vector3 pos, dir;
        float d = line->at_point ? line->at_point[i] : 0;
        SplineLine_At(line, d, &pos, &dir);
        place_piece(g, pc, m->axis, s->points[i], dir, sc, m->upright);
    }
}

// ---------- Building ----------

bool SplineGeo_Build(const CSpline *s, const CSplineMesh *m, const SplineBuildContext *ctx, SplineGeo *out) {
    memset(out, 0, sizeof *out);
    out->bounds = (BoundingBox){ { 0, 0, 0 }, { 0, 0, 0 } };
    if (!s || !m || s->count < 1) return true;
    SplineLine line;
    if (!SplineLine_Build(&line, s, 0.25f)) return false;
    Geo g = { 0 };
    SplineBuildContext none = { 0 };
    if (!ctx) ctx = &none;
    if (ctx->to_world.m0 == 0 && ctx->to_world.m5 == 0 && ctx->to_world.m10 == 0) { none = *ctx; none.to_world = MatrixIdentity(); ctx = &none; }
    Ctx c = { ctx, MatrixInvert(ctx->to_world), m->drape && m->kind <= SPLINE_MESH_PIPE, m->upright };
    if (s->count >= 2 && line.length > 1e-5f) {
        switch (m->kind) {
        case SPLINE_MESH_RIBBON: case SPLINE_MESH_BOX: case SPLINE_MESH_PIPE: sweep(&g, &line, m, &c); break;
        case SPLINE_MESH_BEND:   bend_pieces(&g, &line, m, ctx->piece); break;
        case SPLINE_MESH_REPEAT: repeat_pieces(&g, &line, m, ctx->piece); break;
        default: break;
        }
    }
    point_pieces(&g, &line, s, m, ctx->point_piece);
    SplineLine_Free(&line);
    if (g.oom) {
        for (int i = 0; i < g.count; i++) { free(g.parts[i].p); free(g.parts[i].n); free(g.parts[i].uv); }
        free(g.parts);
        return false;
    }
    out->parts = malloc((size_t)(g.count ? g.count : 1) * sizeof *out->parts);
    if (!out->parts) { g.oom = true; }
    BoundingBox box = { { 1e30f, 1e30f, 1e30f }, { -1e30f, -1e30f, -1e30f } };
    for (int i = 0; i < g.count; i++) {
        GPart *p = &g.parts[i];
        if (g.oom || p->count == 0) { free(p->p); free(p->n); free(p->uv); continue; }
        SplineGeoPart *o = &out->parts[out->part_count++];
        *o = (SplineGeoPart){ p->material, p->count, p->p, p->n, p->uv };
        for (int v = 0; v < p->count; v++) {
            Vector3 q = { p->p[3 * v], p->p[3 * v + 1], p->p[3 * v + 2] };
            box.min = Vector3Min(box.min, q);
            box.max = Vector3Max(box.max, q);
        }
        out->triangle_count += p->count / 3;
    }
    free(g.parts);
    if (g.oom) { SplineGeo_Free(out); return false; }
    if (out->part_count) out->bounds = box;
    return true;
}

void SplineGeo_Free(SplineGeo *geo) {
    if (!geo) return;
    for (int i = 0; i < geo->part_count; i++) { free(geo->parts[i].positions); free(geo->parts[i].normals); free(geo->parts[i].uvs); }
    free(geo->parts);
    memset(geo, 0, sizeof *geo);
}
