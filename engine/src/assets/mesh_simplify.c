#include "assets/mesh_simplify.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// ---------- Pieces ----------

typedef struct { double q[10]; } Quadric;          // the upper half of a symmetric 4 x 4: xx xy xz xw yy yz yw zz zw ww

static void quad_plane(Quadric *q, double a, double b, double c, double d, double w) {
    q->q[0] += w * a * a; q->q[1] += w * a * b; q->q[2] += w * a * c; q->q[3] += w * a * d;
    q->q[4] += w * b * b; q->q[5] += w * b * c; q->q[6] += w * b * d;
    q->q[7] += w * c * c; q->q[8] += w * c * d;
    q->q[9] += w * d * d;
}

static double quad_at(const Quadric *q, double x, double y, double z) {
    const double *m = q->q;
    double e = m[0] * x * x + 2 * m[1] * x * y + 2 * m[2] * x * z + 2 * m[3] * x + m[4] * y * y + 2 * m[5] * y * z + 2 * m[6] * y +
               m[7] * z * z + 2 * m[8] * z + m[9];
    return e > 0 ? e : 0;
}

typedef struct { int *at; int n, cap; } List;      // the triangles that touch a vertex (some may have died since)

static bool list_add(List *l, int t) {
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 6;
        int *grown = realloc(l->at, sizeof *grown * (size_t)cap);
        if (!grown) return false;
        l->at = grown; l->cap = cap;
    }
    l->at[l->n++] = t;
    return true;
}

typedef struct { float cost; int from, to; unsigned from_ver, to_ver; } Item;   // collapse 'from' onto 'to'

typedef struct { Item *at; size_t n, cap; } Heap;

static bool heap_push(Heap *h, Item it) {
    if (h->n == h->cap) {
        size_t cap = h->cap ? h->cap * 2 : 1024;
        Item *grown = realloc(h->at, sizeof *grown * cap);
        if (!grown) return false;
        h->at = grown; h->cap = cap;
    }
    size_t i = h->n++;
    while (i > 0) {
        size_t up = (i - 1) / 2;
        if (h->at[up].cost <= it.cost) break;
        h->at[i] = h->at[up];
        i = up;
    }
    h->at[i] = it;
    return true;
}

static Item heap_pop(Heap *h) {
    Item top = h->at[0], last = h->at[--h->n];
    size_t i = 0;
    for (;;) {
        size_t c = i * 2 + 1;
        if (c >= h->n) break;
        if (c + 1 < h->n && h->at[c + 1].cost < h->at[c].cost) c++;
        if (h->at[c].cost >= last.cost) break;
        h->at[i] = h->at[c];
        i = c;
    }
    if (h->n) h->at[i] = last;
    return top;
}

typedef struct {
    const Mesh *m;
    int         nv, ng, nt, alive_tris;
    int        *group;              // per vertex: the position it is at (vertices at the same spot share one: a seam or a hard edge
                                    // gives a spot several vertices, one for each way it looks)
    int        *gstart, *gmem;      // per group: its vertices, gmem[gstart[g] .. gstart[g + 1])
    int        *tri;                // 3 vertices per triangle
    bool       *dead;               // per triangle
    List       *faces;              // per group: the triangles that touch it
    Quadric    *quad;
    float      *area;               // per group: roughly the surface around it, for the weight of the attribute penalties
    bool       *locked;             // per group: on an open edge (the outline of the mesh)
    bool       *gone;
    unsigned   *ver;
    int        *mark, *seen;        // per group, for the neighbour tests
    int         stamp;
    float       diag2;              // the mesh's size, squared
    Heap        heap;
} Work;

static const float *pos(const Work *w, int g) { return w->m->vertices + (size_t)w->gmem[w->gstart[g]] * 3; }
static int members(const Work *w, int g) { return w->gstart[g + 1] - w->gstart[g]; }
static int corner(const Work *w, int t, int k) { return w->group[w->tri[t * 3 + k]]; }

static void tri_normal(const float *a, const float *b, const float *c, double n[3]) {
    double ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
    n[0] = uy * vz - uz * vy; n[1] = uz * vx - ux * vz; n[2] = ux * vy - uy * vx;        // twice the area, as a vector
}

// What is left of a group's list: only the triangles still alive
static void live(Work *w, int g) {
    List *l = &w->faces[g];
    int k = 0;
    for (int i = 0; i < l->n; i++) if (!w->dead[l->at[i]]) l->at[k++] = l->at[i];
    l->n = k;
}

// How different two vertices look (texture position, normal), 0 for the same
static double look_apart(const Work *w, int v, int u) {
    const Mesh *m = w->m;
    double d = 0;
    if (m->normals) {
        const float *a = m->normals + (size_t)v * 3, *b = m->normals + (size_t)u * 3;
        d += 1.0 - (a[0] * b[0] + a[1] * b[1] + a[2] * b[2]);
    }
    if (m->texcoords) {                                       // (a whole texture counts as much as the whole mesh)
        const float *a = m->texcoords + (size_t)v * 2, *b = m->texcoords + (size_t)u * 2;
        double du = a[0] - b[0], dv = a[1] - b[1];
        d += (du * du + dv * dv) * 4;
    }
    return d;
}

// The vertex of group 'g' that looks most like vertex v
static int closest_in(const Work *w, int g, int v, double *apart) {
    int best = w->gmem[w->gstart[g]];
    double least = 1e30;
    for (int i = w->gstart[g]; i < w->gstart[g + 1]; i++) {
        double d = look_apart(w, w->gmem[i], v);
        if (d < least) { least = d; best = w->gmem[i]; }
    }
    if (apart) *apart = least;
    return best;
}

static float edge_cost(const Work *w, int from, int to) {
    const float *p = pos(w, to);
    double err = quad_at(&w->quad[from], p[0], p[1], p[2]) + quad_at(&w->quad[to], p[0], p[1], p[2]);
    double apart = 0;
    for (int i = w->gstart[from]; i < w->gstart[from + 1]; i++) {
        double d;
        closest_in(w, to, w->gmem[i], &d);
        apart += d;
    }
    apart /= members(w, from);
    return (float)(err + apart * w->area[from] * w->diag2 * 0.02);
}

static void push_edge(Work *w, int from, int to) {
    if (w->locked[from]) return;
    if (members(w, from) > 1 && members(w, to) < members(w, from)) return;      // a seam stays a seam: it only slides along itself
    Item it = { edge_cost(w, from, to), from, to, w->ver[from], w->ver[to] };
    heap_push(&w->heap, it);
}

static bool has(const Work *w, int t, int g) { return corner(w, t, 0) == g || corner(w, t, 1) == g || corner(w, t, 2) == g; }

// Would moving group 'from' onto 'to' leave a sound surface?
static bool can_collapse(Work *w, int from, int to) {
    live(w, from);
    live(w, to);
    int shared = 0;
    w->stamp += 2;
    for (int i = 0; i < w->faces[to].n; i++) {
        int t = w->faces[to].at[i];
        for (int k = 0; k < 3; k++) { int g = corner(w, t, k); if (g != to && g != from) w->mark[g] = w->stamp; }
    }
    int common = 0;
    const float *target = pos(w, to);
    for (int i = 0; i < w->faces[from].n; i++) {
        int t = w->faces[from].at[i];
        for (int k = 0; k < 3; k++) {                            // neighbours of both (the far corners of the triangles they share count)
            int g = corner(w, t, k);
            if (g != from && g != to && w->mark[g] == w->stamp && w->seen[g] != w->stamp) { w->seen[g] = w->stamp; common++; }
        }
        if (has(w, t, to)) { shared++; continue; }
        double before[3], after[3];
        const float *q[3], *r[3];
        for (int k = 0; k < 3; k++) { r[k] = pos(w, corner(w, t, k)); q[k] = corner(w, t, k) == from ? target : r[k]; }
        tri_normal(r[0], r[1], r[2], before);
        tri_normal(q[0], q[1], q[2], after);
        double lb = sqrt(before[0] * before[0] + before[1] * before[1] + before[2] * before[2]);
        double la = sqrt(after[0] * after[0] + after[1] * after[1] + after[2] * after[2]);
        if (lb > 0 && (la < lb * 0.02 || (before[0] * after[0] + before[1] * after[1] + before[2] * after[2]) < lb * la * 0.25)) return false;
    }
    return shared > 0 && common == shared;
}

static void collapse(Work *w, int from, int to) {
    for (int i = 0; i < w->faces[from].n; i++) {
        int t = w->faces[from].at[i];
        if (w->dead[t]) continue;
        if (has(w, t, to)) { w->dead[t] = true; w->alive_tris--; continue; }
        for (int k = 0; k < 3; k++)
            if (corner(w, t, k) == from) w->tri[t * 3 + k] = closest_in(w, to, w->tri[t * 3 + k], NULL);   // the look of that corner goes to the nearest one there
        list_add(&w->faces[to], t);
    }
    w->gone[from] = true;
    for (int k = 0; k < 10; k++) w->quad[to].q[k] += w->quad[from].q[k];
    w->area[to] += w->area[from] * 0.5f;
    w->ver[to]++;
    live(w, to);
    w->stamp += 2;
    for (int i = 0; i < w->faces[to].n; i++) {                   // everything that touches 'to' costs something else now
        int t = w->faces[to].at[i];
        for (int k = 0; k < 3; k++) {
            int g = corner(w, t, k);
            if (g == to || w->mark[g] == w->stamp) continue;
            w->mark[g] = w->stamp;
            push_edge(w, to, g);
            push_edge(w, g, to);
        }
    }
}

static int cmp_key(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

static const float *sort_pos;
static int cmp_spot(const void *a, const void *b) {            // by position, then by number
    int x = *(const int *)a, y = *(const int *)b;
    const float *p = sort_pos + (size_t)x * 3, *q = sort_pos + (size_t)y * 3;
    for (int k = 0; k < 3; k++) {
        float u = p[k] + 0.0f, v = q[k] + 0.0f;               // (+ 0.0f: -0 is 0)
        if (u < v) return -1;
        if (u > v) return 1;
    }
    return x < y ? -1 : x > y;
}

static bool same_spot(const float *p, int x, int y) {
    for (int k = 0; k < 3; k++) if (p[(size_t)x * 3 + k] + 0.0f != p[(size_t)y * 3 + k] + 0.0f) return false;
    return true;
}

static void work_free(Work *w) {
    if (w->faces) for (int i = 0; i < w->ng; i++) free(w->faces[i].at);
    free(w->group); free(w->gstart); free(w->gmem);
    free(w->tri); free(w->dead); free(w->faces); free(w->quad); free(w->area); free(w->locked); free(w->gone);
    free(w->ver); free(w->mark); free(w->seen); free(w->heap.at);
}

static void cpu_free_mesh(Mesh *m) {
    MemFree(m->vertices); MemFree(m->texcoords); MemFree(m->texcoords2); MemFree(m->normals); MemFree(m->tangents); MemFree(m->colors); MemFree(m->indices);
    *m = (Mesh){ 0 };
}

static void *take(const void *src, size_t bytes) {
    void *p = MemAlloc((unsigned)bytes);
    if (p) memcpy(p, src, bytes);
    return p;
}

Mesh MeshSimplify_Copy(const Mesh *s) {
    Mesh m = { 0 };
    m.vertexCount = s->vertexCount;
    m.triangleCount = s->triangleCount;
    size_t n = (size_t)s->vertexCount;
    if (s->vertices) m.vertices = take(s->vertices, n * 12);
    if (s->normals) m.normals = take(s->normals, n * 12);
    if (s->texcoords) m.texcoords = take(s->texcoords, n * 8);
    if (s->texcoords2) m.texcoords2 = take(s->texcoords2, n * 8);
    if (s->tangents) m.tangents = take(s->tangents, n * 16);
    if (s->colors) m.colors = take(s->colors, n * 4);
    if (s->indices) m.indices = take(s->indices, (size_t)s->triangleCount * 3 * sizeof(unsigned short));
    return m;
}

// ---------- The whole thing ----------

bool MeshSimplify(const Mesh *src, float ratio, Mesh *out) {
    if (!src || !out || !src->indices || !src->vertices || src->triangleCount < 8 || src->vertexCount < 5) return false;
    Work w = { .m = src, .nv = src->vertexCount, .nt = src->triangleCount };
    bool ok = false;
    uint64_t *keys = NULL;
    int *order = NULL;
    w.alive_tris = w.nt;
    order = malloc(sizeof *order * (size_t)w.nv);
    w.group = malloc(sizeof *w.group * (size_t)w.nv);
    w.gmem = malloc(sizeof *w.gmem * (size_t)w.nv);
    w.gstart = malloc(sizeof *w.gstart * ((size_t)w.nv + 1));
    w.tri = malloc(sizeof(int) * 3 * (size_t)w.nt);
    w.dead = calloc((size_t)w.nt, sizeof *w.dead);
    keys = malloc(sizeof *keys * 3 * (size_t)w.nt);
    if (!order || !w.group || !w.gmem || !w.gstart || !w.tri || !w.dead || !keys) goto done;

    // Vertices at the same spot make one group
    for (int v = 0; v < w.nv; v++) order[v] = v;
    sort_pos = src->vertices;
    qsort(order, (size_t)w.nv, sizeof *order, cmp_spot);
    w.ng = 0;
    for (int i = 0; i < w.nv; i++) {
        if (i > 0 && !same_spot(src->vertices, order[i - 1], order[i])) w.ng++;
        w.group[order[i]] = w.ng;
        w.gmem[i] = order[i];
    }
    w.ng++;
    int g_at = 0;
    for (int i = 0; i < w.nv; i++) { if (i == 0 || w.group[order[i]] != w.group[order[i - 1]]) w.gstart[g_at++] = i; }
    w.gstart[w.ng] = w.nv;
    w.faces = calloc((size_t)w.ng, sizeof *w.faces);
    w.quad = calloc((size_t)w.ng, sizeof *w.quad);
    w.area = calloc((size_t)w.ng, sizeof *w.area);
    w.locked = calloc((size_t)w.ng, sizeof *w.locked);
    w.gone = calloc((size_t)w.ng, sizeof *w.gone);
    w.ver = calloc((size_t)w.ng, sizeof *w.ver);
    w.mark = calloc((size_t)w.ng, sizeof *w.mark);
    w.seen = calloc((size_t)w.ng, sizeof *w.seen);
    if (!w.faces || !w.quad || !w.area || !w.locked || !w.gone || !w.ver || !w.mark || !w.seen) goto done;

    float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
    for (int v = 0; v < w.nv; v++)
        for (int k = 0; k < 3; k++) { float x = src->vertices[v * 3 + k]; if (x < lo[k]) lo[k] = x; if (x > hi[k]) hi[k] = x; }
    w.diag2 = (hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2]);
    if (!(w.diag2 > 0)) goto done;

    for (int t = 0; t < w.nt; t++) {
        for (int k = 0; k < 3; k++) {
            int v = src->indices[t * 3 + k];
            if (v >= w.nv) goto done;
            w.tri[t * 3 + k] = v;
        }
        int a = corner(&w, t, 0), b = corner(&w, t, 1), c = corner(&w, t, 2);
        double n[3];
        tri_normal(pos(&w, a), pos(&w, b), pos(&w, c), n);
        double len = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (a == b || b == c || a == c || len <= 0) { w.dead[t] = true; w.alive_tris--; continue; }    // already nothing
        double area = len * 0.5, d = -(n[0] * pos(&w, a)[0] + n[1] * pos(&w, a)[1] + n[2] * pos(&w, a)[2]) / len;
        for (int k = 0; k < 3; k++) {
            int g = corner(&w, t, k);
            list_add(&w.faces[g], t);
            quad_plane(&w.quad[g], n[0] / len, n[1] / len, n[2] / len, d, area);
            w.area[g] += (float)area;
        }
    }

    // Open edges (one triangle), and edges that more than two share, lock their ends
    size_t ne = 0;
    for (int t = 0; t < w.nt; t++) {
        if (w.dead[t]) continue;
        for (int k = 0; k < 3; k++) {
            uint64_t a = (uint64_t)corner(&w, t, k), b = (uint64_t)corner(&w, t, (k + 1) % 3);
            keys[ne++] = a < b ? (a << 32) | b : (b << 32) | a;
        }
    }
    qsort(keys, ne, sizeof *keys, cmp_key);
    for (size_t i = 0; i < ne;) {
        size_t j = i;
        while (j < ne && keys[j] == keys[i]) j++;
        if (j - i != 2) { w.locked[keys[i] >> 32] = true; w.locked[keys[i] & 0xffffffffu] = true; }
        i = j;
    }
    for (size_t i = 0; i < ne;) {                                   // every edge once, both ways
        size_t j = i;
        while (j < ne && keys[j] == keys[i]) j++;
        int a = (int)(keys[i] >> 32), b = (int)(keys[i] & 0xffffffffu);
        push_edge(&w, a, b);
        push_edge(&w, b, a);
        i = j;
    }

    int target = (int)((float)w.nt * ratio);
    if (target < 4) target = 4;
    while (w.alive_tris > target && w.heap.n) {
        Item it = heap_pop(&w.heap);
        if (w.gone[it.from] || w.gone[it.to] || it.from_ver != w.ver[it.from] || it.to_ver != w.ver[it.to]) continue;
        if (!can_collapse(&w, it.from, it.to)) continue;
        collapse(&w, it.from, it.to);
    }
    if (w.alive_tris > (int)((float)w.nt * 0.9f) || w.alive_tris < 1) goto done;

    // What is left, vertices renumbered
    int *map = malloc(sizeof *map * (size_t)w.nv);
    if (!map) goto done;
    int nv = 0;
    for (int v = 0; v < w.nv; v++) map[v] = -1;
    for (int t = 0; t < w.nt; t++) {
        if (w.dead[t]) continue;
        for (int k = 0; k < 3; k++) { int v = w.tri[t * 3 + k]; if (map[v] < 0) map[v] = nv++; }
    }
    Mesh r = { 0 };
    r.vertexCount = nv;
    r.triangleCount = w.alive_tris;
    r.vertices = MemAlloc((unsigned)nv * 12);
    r.indices = MemAlloc((unsigned)w.alive_tris * 3 * sizeof(unsigned short));
    if (src->normals) r.normals = MemAlloc((unsigned)nv * 12);
    if (src->texcoords) r.texcoords = MemAlloc((unsigned)nv * 8);
    if (src->texcoords2) r.texcoords2 = MemAlloc((unsigned)nv * 8);
    if (src->tangents) r.tangents = MemAlloc((unsigned)nv * 16);
    if (src->colors) r.colors = MemAlloc((unsigned)nv * 4);
    if (!r.vertices || !r.indices || (src->normals && !r.normals) || (src->texcoords && !r.texcoords) || (src->texcoords2 && !r.texcoords2) ||
        (src->tangents && !r.tangents) || (src->colors && !r.colors)) { cpu_free_mesh(&r); free(map); goto done; }
    for (int v = 0; v < w.nv; v++) {
        int o = map[v];
        if (o < 0) continue;
        memcpy(r.vertices + o * 3, src->vertices + v * 3, 12);
        if (src->normals) memcpy(r.normals + o * 3, src->normals + v * 3, 12);
        if (src->texcoords) memcpy(r.texcoords + o * 2, src->texcoords + v * 2, 8);
        if (src->texcoords2) memcpy(r.texcoords2 + o * 2, src->texcoords2 + v * 2, 8);
        if (src->tangents) memcpy(r.tangents + o * 4, src->tangents + v * 4, 16);
        if (src->colors) memcpy(r.colors + o * 4, src->colors + v * 4, 4);
    }
    int n = 0;
    for (int t = 0; t < w.nt; t++) {
        if (w.dead[t]) continue;
        for (int k = 0; k < 3; k++) r.indices[n++] = (unsigned short)map[w.tri[t * 3 + k]];
    }
    free(map);
    *out = r;
    ok = true;
done:
    free(keys);
    free(order);
    work_free(&w);
    return ok;
}
