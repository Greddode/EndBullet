// Booleans on editable meshes (union, subtract, intersect), with BSP trees: each mesh's
// polygons are cut by the other's tree and the pieces on the right side are kept, as in the
// well-known csg.js method. Faces keep their settings (material, smoothing, UVs, colour);
// pieces of one face are joined again where they stay convex. editmesh.h
#include "mesh/editmesh_internal.h"
#include <raymath.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CSG_EPS 1e-5f

// ---------- Polygons ----------

typedef struct { Vector3 pos; Vector2 uv; float col[4]; } CVert;
typedef struct { Vector3 n; float w; } CPlane;
typedef struct { int off; int count; CPlane plane; int src; bool flipped; } CPoly;   // off: its indices in Pool.idx
typedef struct { CPoly *p; int n, cap; } CList;

typedef struct {
    CVert *verts; int nv, vcap;
    int   *idx;   int ni, icap;     // polygon index lists live here (never freed until the end)
    bool   oom;
} Pool;

static int pool_vert(Pool *P, CVert v) {
    if (P->nv == P->vcap) {
        int c = P->vcap ? P->vcap * 2 : 256;
        CVert *n = realloc(P->verts, (size_t)c * sizeof *n);
        if (!n) { P->oom = true; return -1; }
        P->verts = n; P->vcap = c;
    }
    P->verts[P->nv] = v;
    return P->nv++;
}

// Room for count indices; returns its offset (the pointer moves when the pool grows)
static int pool_idx(Pool *P, int count) {
    if (P->ni + count > P->icap) {
        int c = P->icap ? P->icap : 1024;
        while (c < P->ni + count) c *= 2;
        int *n = realloc(P->idx, (size_t)c * sizeof *n);
        if (!n) { P->oom = true; return -1; }
        P->idx = n; P->icap = c;
    }
    int at = P->ni;
    P->ni += count;
    return at;
}

// A polygon's vertex indices (an offset, as the pool's array moves when it grows)
#define PV(P, poly) ((P)->idx + (poly).off)

static bool list_push(CList *l, CPoly p) {
    if (l->n == l->cap) {
        int c = l->cap ? l->cap * 2 : 16;
        CPoly *n = realloc(l->p, (size_t)c * sizeof *n);
        if (!n) return false;
        l->p = n; l->cap = c;
    }
    l->p[l->n++] = p;
    return true;
}

static void list_free(CList *l) { free(l->p); memset(l, 0, sizeof *l); }

static CPlane plane_of(Pool *P, const int *v, int count) {
    // Newell's normal: steadier than three points for slivers
    Vector3 n = { 0 }, c = { 0 };
    for (int i = 0; i < count; i++) {
        Vector3 a = P->verts[v[i]].pos, b = P->verts[v[(i + 1) % count]].pos;
        n.x += (a.y - b.y) * (a.z + b.z);
        n.y += (a.z - b.z) * (a.x + b.x);
        n.z += (a.x - b.x) * (a.y + b.y);
        c = Vector3Add(c, a);
    }
    float len = Vector3Length(n);
    if (len < 1e-12f) return (CPlane){ { 0, 0, 0 }, 0 };
    n = Vector3Scale(n, 1.0f / len);
    c = Vector3Scale(c, 1.0f / (float)count);
    return (CPlane){ n, Vector3DotProduct(n, c) };
}

static bool make_poly(Pool *P, CList *out, const int *v, int count, int src, bool flipped) {
    if (count < 3) return true;
    CPlane pl = plane_of(P, v, count);
    if (Vector3LengthSqr(pl.n) < 0.5f) return true;               // degenerate: dropped
    int at = pool_idx(P, count);
    if (at < 0) return false;
    memcpy(P->idx + at, v, (size_t)count * sizeof *v);
    return list_push(out, (CPoly){ at, count, pl, src, flipped });
}

static CVert lerp_vert(CVert a, CVert b, float t) {
    CVert r;
    r.pos = Vector3Lerp(a.pos, b.pos, t);
    r.uv = Vector2Lerp(a.uv, b.uv, t);
    for (int k = 0; k < 4; k++) r.col[k] = a.col[k] + (b.col[k] - a.col[k]) * t;
    return r;
}

enum { COPLANAR = 0, FRONT = 1, BACK = 2, SPANNING = 3 };

// Sorts a polygon by the plane: into coplanar_front / coplanar_back / front / back
static bool split(Pool *P, CPlane pl, CPoly poly, CList *cf, CList *cb, CList *front, CList *back) {
    int stack_t[64], stack_f[130], stack_b[130];
    int n = poly.count;
    int *types = n <= 64 ? stack_t : malloc((size_t)n * sizeof *types);
    int *fv = n <= 64 ? stack_f : malloc((size_t)(n * 2 + 2) * sizeof *fv);
    int *bv = n <= 64 ? stack_b : malloc((size_t)(n * 2 + 2) * sizeof *bv);
    bool ok = types && fv && bv;
    int ptype = 0;
    for (int i = 0; ok && i < n; i++) {
        float t = Vector3DotProduct(pl.n, P->verts[PV(P, poly)[i]].pos) - pl.w;
        types[i] = t < -CSG_EPS ? BACK : t > CSG_EPS ? FRONT : COPLANAR;
        ptype |= types[i];
    }
    if (ok) switch (ptype) {
    case COPLANAR: ok = list_push(Vector3DotProduct(pl.n, poly.plane.n) > 0 ? cf : cb, poly); break;
    case FRONT: ok = list_push(front, poly); break;
    case BACK: ok = list_push(back, poly); break;
    default: {
        int nf = 0, nb = 0;
        for (int i = 0; i < n && ok; i++) {
            int j = (i + 1) % n;
            int vi = PV(P, poly)[i], vj = PV(P, poly)[j];
            int ti = types[i], tj = types[j];
            if (ti != BACK) fv[nf++] = vi;
            if (ti != FRONT) bv[nb++] = vi;
            if ((ti | tj) == SPANNING) {
                Vector3 a = P->verts[vi].pos, b = P->verts[vj].pos;
                float t = (pl.w - Vector3DotProduct(pl.n, a)) / Vector3DotProduct(pl.n, Vector3Subtract(b, a));
                int nv = pool_vert(P, lerp_vert(P->verts[vi], P->verts[vj], t));
                if (nv < 0) { ok = false; break; }
                fv[nf++] = nv;
                bv[nb++] = nv;
            }
        }
        // the pieces keep the polygon's own plane (they lie in it)
        if (ok && nf >= 3) {
            int at = pool_idx(P, nf);
            if (at < 0) ok = false;
            else { memcpy(P->idx + at, fv, (size_t)nf * sizeof *fv); ok = list_push(front, (CPoly){ at, nf, poly.plane, poly.src, poly.flipped }); }
        }
        if (ok && nb >= 3) {
            int at = pool_idx(P, nb);
            if (at < 0) ok = false;
            else { memcpy(P->idx + at, bv, (size_t)nb * sizeof *bv); ok = list_push(back, (CPoly){ at, nb, poly.plane, poly.src, poly.flipped }); }
        }
    } }
    if (types != stack_t) free(types);
    if (fv != stack_f) free(fv);
    if (bv != stack_b) free(bv);
    return ok;
}

static void flip_poly(Pool *P, CPoly *p) {
    int *v = PV(P, *p);
    for (int i = 0, j = p->count - 1; i < j; i++, j--) { int t = v[i]; v[i] = v[j]; v[j] = t; }
    p->plane.n = Vector3Negate(p->plane.n);
    p->plane.w = -p->plane.w;
    p->flipped = !p->flipped;
}

// ---------- BSP trees (nodes in an array, walked without recursion) ----------

typedef struct { CPlane plane; bool has_plane; int front, back; CList polys; } Node;
typedef struct { Node *n; int count, cap; } Tree;

static int new_node(Tree *t) {
    if (t->count == t->cap) {
        int c = t->cap ? t->cap * 2 : 64;
        Node *n = realloc(t->n, (size_t)c * sizeof *n);
        if (!n) return -1;
        t->n = n; t->cap = c;
    }
    memset(&t->n[t->count], 0, sizeof *t->n);
    t->n[t->count].front = t->n[t->count].back = -1;
    return t->count++;
}

static void tree_free(Tree *t) {
    for (int i = 0; i < t->count; i++) list_free(&t->n[i].polys);
    free(t->n);
    memset(t, 0, sizeof *t);
}

typedef struct { int node; CList list; } Work;
typedef struct { Work *w; int n, cap; } WorkStack;

static bool work_push(WorkStack *s, int node, CList list) {
    if (s->n == s->cap) {
        int c = s->cap ? s->cap * 2 : 64;
        Work *n = realloc(s->w, (size_t)c * sizeof *n);
        if (!n) return false;
        s->w = n; s->cap = c;
    }
    s->w[s->n++] = (Work){ node, list };
    return true;
}

// Adds the polygons to the tree under node 0 (made if the tree is empty); list is consumed
static bool tree_build(Pool *P, Tree *t, CList list) {
    if (list.n == 0) { list_free(&list); return true; }
    if (t->count == 0 && new_node(t) < 0) { list_free(&list); return false; }
    WorkStack st = { 0 };
    bool ok = work_push(&st, 0, list);
    if (!ok) list_free(&list);
    while (st.n > 0) {
        Work w = st.w[--st.n];
        if (!ok) { list_free(&w.list); continue; }
        int ni = w.node;
        if (!t->n[ni].has_plane) { t->n[ni].plane = w.list.p[0].plane; t->n[ni].has_plane = true; }
        CList front = { 0 }, back = { 0 };
        CPlane pl = t->n[ni].plane;
        for (int i = 0; ok && i < w.list.n; i++) {
            CList *mine = &t->n[ni].polys;
            ok = split(P, pl, w.list.p[i], mine, mine, &front, &back);
        }
        list_free(&w.list);
        if (ok && front.n) {
            if (t->n[ni].front < 0) { int c = new_node(t); if (c < 0) ok = false; else t->n[ni].front = c; }
            if (ok) ok = work_push(&st, t->n[ni].front, front);
            if (!ok) list_free(&front);
        } else list_free(&front);
        if (ok && back.n) {
            if (t->n[ni].back < 0) { int c = new_node(t); if (c < 0) ok = false; else t->n[ni].back = c; }
            if (ok) ok = work_push(&st, t->n[ni].back, back);
            if (!ok) list_free(&back);
        } else list_free(&back);
    }
    free(st.w);
    return ok && !P->oom;
}

static void tree_invert(Pool *P, Tree *t) {
    for (int i = 0; i < t->count; i++) {
        Node *n = &t->n[i];
        for (int k = 0; k < n->polys.n; k++) flip_poly(P, &n->polys.p[k]);
        n->plane.n = Vector3Negate(n->plane.n);
        n->plane.w = -n->plane.w;
        int f = n->front; n->front = n->back; n->back = f;
    }
}

// The parts of the polygons outside the tree's solid (list is consumed; the result is new)
static bool tree_clip(Pool *P, const Tree *t, CList list, CList *out) {
    memset(out, 0, sizeof *out);
    if (t->count == 0) { *out = list; return true; }
    WorkStack st = { 0 };
    bool ok = work_push(&st, 0, list);
    if (!ok) list_free(&list);
    while (st.n > 0) {
        Work w = st.w[--st.n];
        if (!ok) { list_free(&w.list); continue; }
        const Node *n = &t->n[w.node];
        if (!n->has_plane) {
            for (int i = 0; ok && i < w.list.n; i++) ok = list_push(out, w.list.p[i]);
            list_free(&w.list);
            continue;
        }
        CList front = { 0 }, back = { 0 };
        for (int i = 0; ok && i < w.list.n; i++) ok = split(P, n->plane, w.list.p[i], &front, &back, &front, &back);
        list_free(&w.list);
        if (ok && n->front >= 0) { ok = work_push(&st, n->front, front); if (!ok) list_free(&front); }
        else { for (int i = 0; ok && i < front.n; i++) ok = list_push(out, front.p[i]); list_free(&front); }
        if (ok && n->back >= 0) { ok = work_push(&st, n->back, back); if (!ok) list_free(&back); }
        else list_free(&back);                                  // inside the solid: dropped
    }
    free(st.w);
    return ok && !P->oom;
}

// Each of t's polygons clipped by other
static bool tree_clip_to(Pool *P, Tree *t, const Tree *other) {
    for (int i = 0; i < t->count; i++) {
        CList kept;
        CList mine = t->n[i].polys;
        memset(&t->n[i].polys, 0, sizeof t->n[i].polys);
        if (!tree_clip(P, other, mine, &kept)) return false;
        t->n[i].polys = kept;
    }
    return true;
}

static bool tree_all(const Tree *t, CList *out) {
    memset(out, 0, sizeof *out);
    for (int i = 0; i < t->count; i++)
        for (int k = 0; k < t->n[i].polys.n; k++) if (!list_push(out, t->n[i].polys.p[k])) return false;
    return true;
}

// ---------- From and to meshes ----------

typedef struct { int material, smooth; float uv[5]; bool own_uvs; Color color; } Src;

static bool convex_face(const EditMesh *mesh, int f) {
    const EMFace *fc = &mesh->faces[f];
    if (fc->count == 3) return true;
    Vector3 n = EditMesh_FaceNormal(mesh, f);
    for (int i = 0; i < fc->count; i++) {
        Vector3 a = mesh->verts[EditMesh_FaceVertex(mesh, f, i)], b = mesh->verts[EditMesh_FaceVertex(mesh, f, i + 1)];
        Vector3 c = mesh->verts[EditMesh_FaceVertex(mesh, f, i + 2)];
        if (Vector3DotProduct(Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, b)), n) < -1e-7f) return false;
    }
    return true;
}

// The mesh's faces as convex polygons (concave ones as triangles), vertices put through mat
static bool add_mesh(Pool *P, CList *out, Src **srcs, int *nsrc, const EditMesh *mesh, Matrix mat) {
    bool mirror = MatrixDeterminant(mat) < 0;                 // a mirrored copy winds the other way
    Src *s = realloc(*srcs, ((size_t)*nsrc + (size_t)mesh->face_count + 1) * sizeof *s);
    if (!s) return false;
    *srcs = s;
    int tris[3 * 256];
    Vector2 uvs_stack[256];
    for (int f = 0; f < mesh->face_count; f++) {
        const EMFace *fc = &mesh->faces[f];
        int src = (*nsrc)++;
        s[src] = (Src){ fc->material, fc->smooth, { 0 }, fc->own_uvs, fc->color };
        memcpy(s[src].uv, fc->uv, sizeof fc->uv);
        int cnt = fc->count;
        Vector2 *uvs = cnt <= 256 ? uvs_stack : malloc((size_t)cnt * sizeof *uvs);
        int *ids = malloc((size_t)cnt * sizeof *ids);
        if (!uvs || !ids) { if (uvs != uvs_stack) free(uvs); free(ids); return false; }
        EditMesh__FaceUVs(mesh, f, uvs);
        for (int i = 0; i < cnt; i++) {
            int v = mesh->corners[fc->start + i].vertex;
            Color c = EditMesh_VertexColor(mesh, v);
            CVert cv = { Vector3Transform(mesh->verts[v], mat), mesh->corners[fc->start + i].uv, { c.r, c.g, c.b, c.a } };
            if (fc->own_uvs) cv.uv = uvs[i];
            ids[i] = pool_vert(P, cv);
            if (ids[i] < 0) { if (uvs != uvs_stack) free(uvs); free(ids); return false; }
        }
        bool ok = true;
        if (convex_face(mesh, f) || cnt > 256) {
            if (mirror) for (int i = 0, j = cnt - 1; i < j; i++, j--) { int t = ids[i]; ids[i] = ids[j]; ids[j] = t; }
            ok = make_poly(P, out, ids, cnt, src, false);
        } else {
            int t = EditMesh_TriangulateFace(mesh, f, tris, 256);
            for (int k = 0; ok && k < t; k++) {
                int tri[3] = { ids[tris[k * 3]], ids[tris[k * 3 + 1]], ids[tris[k * 3 + 2]] };
                if (mirror) { int x = tri[0]; tri[0] = tri[2]; tri[2] = x; }
                ok = make_poly(P, out, tri, 3, src, false);
            }
        }
        if (uvs != uvs_stack) free(uvs);
        free(ids);
        if (!ok) return false;
    }
    return true;
}

// Output vertices: points that round to the same grid cell are one vertex
typedef struct { long long key[3]; int vertex; } Cell;
typedef struct { Cell *c; int cap; } Grid;

static int grid_vertex(Grid *g, EditMesh *mesh, Vector3 p, const float *col) {
    const float q = 1.0f / 1e-4f;
    long long k[3] = { llroundf(p.x * q), llroundf(p.y * q), llroundf(p.z * q) };
    unsigned long long h = (unsigned long long)k[0] * 73856093ULL ^ (unsigned long long)k[1] * 19349663ULL ^ (unsigned long long)k[2] * 83492791ULL;
    for (int i = (int)(h % (unsigned long long)g->cap);; i = (i + 1) % g->cap) {
        Cell *c = &g->c[i];
        if (c->vertex < 0) {
            int v = EditMesh_AddVertex(mesh, p);
            if (v < 0) return -1;
            Color cc = { (unsigned char)Clamp(col[0] + 0.5f, 0, 255), (unsigned char)Clamp(col[1] + 0.5f, 0, 255),
                         (unsigned char)Clamp(col[2] + 0.5f, 0, 255), (unsigned char)Clamp(col[3] + 0.5f, 0, 255) };
            if (cc.r != 255 || cc.g != 255 || cc.b != 255 || cc.a != 255) EditMesh_SetVertexColor(mesh, v, cc);
            memcpy(c->key, k, sizeof k);
            c->vertex = v;
            return v;
        }
        if (memcmp(c->key, k, sizeof k) == 0) return c->vertex;
    }
}

// An output polygon: mesh vertex indices and the corner UVs
typedef struct { int *v; Vector2 *uv; int count; int src; Vector3 n; float w; bool dead; } OPoly;

static bool convex_loop(const EditMesh *mesh, const int *v, int count, Vector3 n) {
    for (int i = 0; i < count; i++) {
        Vector3 a = mesh->verts[v[i]], b = mesh->verts[v[(i + 1) % count]], c = mesh->verts[v[(i + 2) % count]];
        if (Vector3DotProduct(Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, b)), n) < -1e-6f) return false;
    }
    for (int i = 0; i < count; i++) for (int j = i + 1; j < count; j++) if (v[i] == v[j]) return false;
    return true;
}

// Joins pieces of one face that share an edge while the result stays convex
static void merge_pieces(const EditMesh *mesh, OPoly *ps, int n) {
    bool merged = true;
    int guard = 0;
    while (merged && guard++ < 64) {
        merged = false;
        for (int i = 0; i < n; i++) {
            if (ps[i].dead) continue;
            for (int j = i + 1; j < n; j++) {
                OPoly *a = &ps[i], *b = &ps[j];
                if (b->dead || a->src != b->src || Vector3DotProduct(a->n, b->n) < 0.9999f || fabsf(a->w - b->w) > 1e-4f) continue;
                // an edge u->v in a that b has as v->u
                int ea = -1, eb = -1;
                for (int x = 0; x < a->count && ea < 0; x++) {
                    int u = a->v[x], w = a->v[(x + 1) % a->count];
                    for (int y = 0; y < b->count; y++)
                        if (b->v[y] == w && b->v[(y + 1) % b->count] == u) { ea = x; eb = y; break; }
                }
                if (ea < 0) continue;
                int count = a->count + b->count - 2;
                int *nv = malloc((size_t)count * sizeof *nv);
                Vector2 *nuv = malloc((size_t)count * sizeof *nuv);
                if (!nv || !nuv) { free(nv); free(nuv); return; }
                int k = 0;
                // a from the edge's end round to its start, then b's corners between
                for (int s = 0; s < a->count; s++) { int at = (ea + 1 + s) % a->count; nv[k] = a->v[at]; nuv[k++] = a->uv[at]; }
                for (int s = 0; s < b->count - 2; s++) { int at = (eb + 2 + s) % b->count; nv[k] = b->v[at]; nuv[k++] = b->uv[at]; }
                if (!convex_loop(mesh, nv, count, a->n)) { free(nv); free(nuv); continue; }
                free(a->v); free(a->uv);
                a->v = nv; a->uv = nuv; a->count = count;
                b->dead = true;
                merged = true;
            }
        }
    }
}

// Where a vertex lies on the middle of another polygon's edge (pieces of a cut meet there),
// it goes into that edge too: then neighbouring faces share every vertex, and moving one
// (sculpting, say) cannot open a crack
static void fix_t_junctions(const EditMesh *mesh, OPoly *ps, int n) {
    const float eps = 2e-4f;
    for (int i = 0; i < n; i++) {
        OPoly *o = &ps[i];
        if (o->dead) continue;
        for (int c = 0; c < o->count; c++) {
            int a = o->v[c], b = o->v[(c + 1) % o->count];
            Vector3 pa = mesh->verts[a], pb = mesh->verts[b], ab = Vector3Subtract(pb, pa);
            float len2 = Vector3LengthSqr(ab);
            if (len2 < 1e-12f) continue;
            Vector3 lo = Vector3Min(pa, pb), hi = Vector3Max(pa, pb);
            // the nearest vertex strictly inside the edge: put it in, and look at the new edge again
            int best = -1;
            float best_t = 2;
            for (int v = 0; v < mesh->vert_count; v++) {
                if (v == a || v == b) continue;
                Vector3 p = mesh->verts[v];
                if (p.x < lo.x - eps || p.y < lo.y - eps || p.z < lo.z - eps || p.x > hi.x + eps || p.y > hi.y + eps || p.z > hi.z + eps) continue;
                float t = Vector3DotProduct(Vector3Subtract(p, pa), ab) / len2;
                if (t <= 1e-4f || t >= 1 - 1e-4f || t >= best_t) continue;
                if (Vector3DistanceSqr(p, Vector3Add(pa, Vector3Scale(ab, t))) > eps * eps) continue;
                best = v;
                best_t = t;
            }
            if (best < 0) continue;
            int *nv = realloc(o->v, ((size_t)o->count + 1) * sizeof *nv);
            if (!nv) return;
            o->v = nv;
            Vector2 *nuv = realloc(o->uv, ((size_t)o->count + 1) * sizeof *nuv);
            if (!nuv) return;
            o->uv = nuv;
            Vector2 ua = o->uv[c], ub = o->uv[(c + 1) % o->count];
            memmove(&o->v[c + 2], &o->v[c + 1], (size_t)(o->count - c - 1) * sizeof *o->v);
            memmove(&o->uv[c + 2], &o->uv[c + 1], (size_t)(o->count - c - 1) * sizeof *o->uv);
            o->v[c + 1] = best;
            o->uv[c + 1] = Vector2Lerp(ua, ub, best_t);
            o->count++;
            c--;                                                   // the edge a -> best, again
        }
    }
}

static int src_cmp(const void *x, const void *y) { const OPoly *a = x, *b = y; return (a->src > b->src) - (a->src < b->src); }

static EditMesh *to_mesh(Pool *P, const CList *polys, const Src *srcs) {
    EditMesh *mesh = EditMesh_New();
    OPoly *ps = calloc((size_t)polys->n + 1, sizeof *ps);
    Grid g = { NULL, 0 };
    long long corners = 0;
    for (int i = 0; i < polys->n; i++) corners += polys->p[i].count;
    g.cap = 64;
    while (g.cap < corners * 2 + 16) g.cap *= 2;                // never full: at most one vertex a corner
    g.c = malloc((size_t)g.cap * sizeof *g.c);
    if (!mesh || !ps || !g.c) { EditMesh_Free(mesh); free(ps); free(g.c); return NULL; }
    for (int i = 0; i < g.cap; i++) g.c[i].vertex = -1;
    int np = 0;
    bool ok = true;
    for (int i = 0; ok && i < polys->n; i++) {
        const CPoly *cp = &polys->p[i];
        OPoly *o = &ps[np];
        o->v = malloc((size_t)cp->count * sizeof *o->v);
        o->uv = malloc((size_t)cp->count * sizeof *o->uv);
        if (!o->v || !o->uv) { free(o->v); free(o->uv); ok = false; break; }
        int k = 0;
        for (int c = 0; c < cp->count; c++) {
            const CVert *cv = &P->verts[PV(P, *cp)[c]];
            int v = grid_vertex(&g, mesh, cv->pos, cv->col);
            if (v < 0) { ok = false; break; }
            if (k > 0 && o->v[k - 1] == v) continue;            // welded into its neighbour
            o->v[k] = v;
            o->uv[k++] = cv->uv;
        }
        while (k > 1 && o->v[k - 1] == o->v[0]) k--;
        if (!ok || k < 3) { free(o->v); free(o->uv); o->v = NULL; o->uv = NULL; continue; }
        o->count = k;
        o->src = cp->src;
        o->n = cp->plane.n;
        o->w = cp->plane.w;
        np++;
    }
    free(g.c);
    if (ok) {
        qsort(ps, (size_t)np, sizeof *ps, src_cmp);
        for (int i = 0; i < np;) {                              // each source face's pieces
            int j = i;
            while (j < np && ps[j].src == ps[i].src) j++;
            if (j - i > 1) merge_pieces(mesh, ps + i, j - i);
            i = j;
        }
    }
    if (ok) fix_t_junctions(mesh, ps, np);
    for (int i = 0; ok && i < np; i++) {
        OPoly *o = &ps[i];
        if (o->dead) continue;
        int f = EditMesh_AddFace(mesh, o->v, o->count);
        if (f < 0) continue;
        const Src *s = &srcs[o->src];
        EMFace *fc = &mesh->faces[f];
        fc->material = s->material;
        fc->smooth = s->smooth;
        memcpy(fc->uv, s->uv, sizeof fc->uv);
        fc->color = s->color;
        fc->own_uvs = s->own_uvs;
        if (s->own_uvs) for (int c = 0; c < o->count; c++) mesh->corners[fc->start + c].uv = o->uv[c];
    }
    for (int i = 0; i < np; i++) { free(ps[i].v); free(ps[i].uv); }
    free(ps);
    if (!ok) { EditMesh_Free(mesh); return NULL; }
    EditMesh_Compact(mesh);
    return mesh;
}

EditMesh *EditMesh_Boolean(const EditMesh *a, const EditMesh *b, Matrix b_to_a, EditMeshBoolean op) {
    if (!a || !b || op < EDITMESH_UNION || op > EDITMESH_INTERSECT) return NULL;
    Pool P = { 0 };
    Src *srcs = NULL;
    int nsrc = 0;
    CList la = { 0 }, lb = { 0 }, all = { 0 }, extra = { 0 };
    Tree A = { 0 }, B = { 0 };
    EditMesh *out = NULL;
    bool ok = add_mesh(&P, &la, &srcs, &nsrc, a, MatrixIdentity()) && add_mesh(&P, &lb, &srcs, &nsrc, b, b_to_a);
    if (ok) {
        CList ta = la, tb = lb;
        memset(&la, 0, sizeof la);
        memset(&lb, 0, sizeof lb);
        ok = tree_build(&P, &A, ta) && tree_build(&P, &B, tb);
    }
    if (ok) switch (op) {
    case EDITMESH_UNION:
        ok = tree_clip_to(&P, &A, &B) && tree_clip_to(&P, &B, &A);
        if (ok) { tree_invert(&P, &B); ok = tree_clip_to(&P, &B, &A); tree_invert(&P, &B); }
        if (ok) ok = tree_all(&B, &extra) && tree_build(&P, &A, extra);
        memset(&extra, 0, sizeof extra);
        break;
    case EDITMESH_SUBTRACT:
        tree_invert(&P, &A);
        ok = tree_clip_to(&P, &A, &B) && tree_clip_to(&P, &B, &A);
        if (ok) { tree_invert(&P, &B); ok = tree_clip_to(&P, &B, &A); tree_invert(&P, &B); }
        if (ok) ok = tree_all(&B, &extra) && tree_build(&P, &A, extra);
        memset(&extra, 0, sizeof extra);
        tree_invert(&P, &A);
        break;
    case EDITMESH_INTERSECT:
        tree_invert(&P, &A);
        ok = tree_clip_to(&P, &B, &A);
        if (ok) { tree_invert(&P, &B); ok = tree_clip_to(&P, &A, &B) && tree_clip_to(&P, &B, &A); }
        if (ok) ok = tree_all(&B, &extra) && tree_build(&P, &A, extra);
        memset(&extra, 0, sizeof extra);
        tree_invert(&P, &A);
        break;
    }
    if (ok && tree_all(&A, &all)) out = to_mesh(&P, &all, srcs);
    list_free(&all);
    list_free(&la);
    list_free(&lb);
    tree_free(&A);
    tree_free(&B);
    free(P.verts);
    free(P.idx);
    free(srcs);
    return out;
}
