// The navigation mesh: baking from the physics world, A* paths, and the file format.
#include "engine/navmesh.h"
#include "engine/draw3d.h"
#include "engine/log.h"
#include "engine/jobs.h"
#include "engine/savefile.h"
#include "engine/vfs.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NAV_THREADS 64
#define MAX_CELLS   4000000
#define MAX_LAYERS  8
#define NAV_MAGIC   0x56414E45u    // "ENAV"
#define NAV_VERSION 1u

// 8 directions: even ones are straight, odd ones diagonal; the opposite of d is (d + 4) & 7
static const int DX[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
static const int DZ[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };

struct NavigationMesh {
    NavigationBakeSettings s;
    int      w, d;               // columns on x and z
    float    ox, oz;             // the corner of column (0, 0)
    int      n;                  // spans
    int     *col_start;          // w*d+1: the spans of column c are col_start[c] .. col_start[c+1]-1
    float   *y;                  // per span: the floor height
    uint8_t *links;              // per span: bit k set = it connects to direction k
    uint8_t *blocked;            // per span: how many obstacles block it (runtime layer, not saved; NULL = none)
    int      blocked_n;
    bool     from_level;         // the one the level's NavSurface names (nav.c); false: made or loaded while the game ran
    uint32_t block_version;
    uint64_t block_sig;          // what the obstacle layer was built from (0 = nothing yet)
    int     *col_of;             // per span: its column
    NavBlock *applied;           // the obstacles the blocked layer was built from (NavigationMesh_SetBlocks), with a key each
    uint64_t *applied_key;
    int      applied_n, applied_cap;
    struct { uint32_t version; float x0, z0, x1, z1; } dirty[16];     // where the last changes of the blocked layer were (a ring)
    int      dirty_n;
    int     *nbr;                // per span and direction: the span across the link, -1 for none (made the first time a flow field needs it)
    // Scratch for paths: one per thread, so searches may run on job threads at the same time
    struct NavScratch *scratch[NAV_THREADS];
};

typedef struct NavScratch {
    uint32_t *stamp;
    float    *g;
    int      *parent;
    uint32_t  generation;
    int      *heap;
    int       heap_cap;
    float    *f;                 // the search's estimates
    int       searched;          // spans the last FindPath expanded
} NavScratch;

static void scratch_free(NavScratch *sc) {
    if (!sc) return;
    free(sc->stamp); free(sc->g); free(sc->parent); free(sc->heap); free(sc->f);
    free(sc);
}
static NavScratch *scratch_of(const NavigationMesh *cnm) {
    NavigationMesh *m = (NavigationMesh *)cnm;     // the scratch is the only thing changed
    int t = Jobs_ThreadIndex();
    if (t < 0 || t >= NAV_THREADS) t = 0;
    if (!m->scratch[t]) m->scratch[t] = calloc(1, sizeof(NavScratch));
    return m->scratch[t];
}

NavigationBakeSettings NavBakeSettings_Default(void) {
    return (NavigationBakeSettings){ .min = { -20, -10, -20 }, .max = { 20, 30, 20 }, .cell = 0.5f, .agent_radius = 0.4f,
                              .agent_height = 1.8f, .step_height = 0.4f, .max_slope = 0.8f, .mask = PHYS_LAYER_ALL };
}

NavigationBakeSettings NavigationMesh_Settings(const NavigationMesh *navigation_mesh) { return navigation_mesh->s; }
int NavigationMesh_SpanCount(const NavigationMesh *navigation_mesh) { return navigation_mesh->n; }
int NavigationMesh_LinkCount(const NavigationMesh *navigation_mesh) {
    int c = 0;
    for (int i = 0; i < navigation_mesh->n; i++) for (int k = 0; k < 8; k++) c += (navigation_mesh->links[i] >> k) & 1;
    return c;
}

void NavigationMesh_Free(NavigationMesh *navigation_mesh) {
    if (!navigation_mesh) return;
    free(navigation_mesh->col_start); free(navigation_mesh->y); free(navigation_mesh->links); free(navigation_mesh->blocked); free(navigation_mesh->col_of); free(navigation_mesh->nbr); free(navigation_mesh->applied); free(navigation_mesh->applied_key);
    for (int i = 0; i < NAV_THREADS; i++) scratch_free(navigation_mesh->scratch[i]);
    free(navigation_mesh);
}

// The largest rise between neighbouring floors that still counts as walkable: a step, or a
// slope of max_slope over the distance between the cell centres
static float max_rise(const NavigationBakeSettings *s, int dir) {
    float len = s->cell * ((dir & 1) ? 1.41421356f : 1.0f);
    float slope = tanf(s->max_slope) * len;
    return slope > s->step_height ? slope : s->step_height;
}

// The span of column c nearest in height to y that is within max_dy of it, or -1
static int span_near(const NavigationMesh *navigation_mesh, int c, float y, float max_dy) {
    int best = -1;
    float bd = max_dy;
    for (int i = navigation_mesh->col_start[c]; i < navigation_mesh->col_start[c + 1]; i++) {
        float dy = fabsf(navigation_mesh->y[i] - y);
        if (dy <= bd) { bd = dy; best = i; }
    }
    return best;
}

static int neighbour(const NavigationMesh *navigation_mesh, int span, int dir) {
    int c = navigation_mesh->col_of[span];
    int cx = c % navigation_mesh->w, cz = c / navigation_mesh->w;
    int nx = cx + DX[dir], nz = cz + DZ[dir];
    if (nx < 0 || nz < 0 || nx >= navigation_mesh->w || nz >= navigation_mesh->d) return -1;
    return span_near(navigation_mesh, nz * navigation_mesh->w + nx, navigation_mesh->y[span], max_rise(&navigation_mesh->s, dir));
}

// ---------- Baking ----------

static bool floor_clear(const PhysicsWorld *physics, const NavigationBakeSettings *s, const PhysicsFilter *f, float x, float y, float z) {
    float r = s->agent_radius, bottom = y + s->step_height, top = y + s->agent_height;
    float ya = bottom + r, yb = top - r;
    if (yb < ya) ya = yb = 0.5f * (bottom + top);
    PhysicsShape cap = PhysicsShape_Capsule((Vector3){ x, ya, z }, (Vector3){ x, yb, z }, r);
    if (Physics_Overlap(physics, &cap, f, NULL, 0) > 0) return false;
    return !Physics_OverlapTerrain(physics, &cap);
}

typedef struct { float *y; int n, cap; } FloatList;
static bool push_y(FloatList *l, float v) {
    if (l->n == l->cap) {
        int nc = l->cap ? l->cap * 2 : 1024;
        float *ny = realloc(l->y, (size_t)nc * sizeof *ny);
        if (!ny) return false;
        l->y = ny; l->cap = nc;
    }
    l->y[l->n++] = v;
    return true;
}

NavigationMesh *NavigationMesh_Bake(const PhysicsWorld *physics, const NavigationBakeSettings *in) {
    if (!physics || !in) return NULL;
    NavigationBakeSettings s = *in;
    if (s.cell < 0.05f) s.cell = 0.05f;
    if (s.agent_radius < 0.01f) s.agent_radius = 0.01f;
    if (s.agent_height < s.agent_radius * 2) s.agent_height = s.agent_radius * 2;
    if (s.step_height < 0) s.step_height = 0;
    float sx = s.max.x - s.min.x, sz = s.max.z - s.min.z;
    if (sx <= 0 || sz <= 0 || s.max.y <= s.min.y) return NULL;
    long long w = (long long)ceilf(sx / s.cell), d = (long long)ceilf(sz / s.cell);
    if (w < 1 || d < 1 || w * d > MAX_CELLS) { Log_Error("NavigationMesh: the box is %lld x %lld cells (at most %d)", w, d, MAX_CELLS); return NULL; }

    NavigationMesh *navigation_mesh = calloc(1, sizeof *navigation_mesh);
    if (!navigation_mesh) return NULL;
    navigation_mesh->s = s; navigation_mesh->w = (int)w; navigation_mesh->d = (int)d; navigation_mesh->ox = s.min.x; navigation_mesh->oz = s.min.z;
    navigation_mesh->col_start = malloc((size_t)(w * d + 1) * sizeof(int));
    FloatList ys = { 0 };
    PhysicsFilter f = { s.mask, ENTITY_NULL, 0 };
    float min_ny = cosf(s.max_slope);
    bool ok = navigation_mesh->col_start != NULL;
    for (int c = 0; ok && c < navigation_mesh->w * navigation_mesh->d; c++) {
        navigation_mesh->col_start[c] = ys.n;
        float x = navigation_mesh->ox + ((c % navigation_mesh->w) + 0.5f) * s.cell, z = navigation_mesh->oz + ((c / navigation_mesh->w) + 0.5f) * s.cell;
        float y0 = s.max.y, above = 1e30f;      // above: the surface over the one just hit
        for (int layer = 0; layer < MAX_LAYERS && y0 > s.min.y; layer++) {
            PhysicsHit hit;
            if (!Physics_Raycast(physics, (Vector3){ x, y0, z }, (Vector3){ 0, -1, 0 }, y0 - s.min.y, &f, &hit)) break;
            y0 = hit.point.y - 0.02f;
            float room = above - hit.point.y;
            above = hit.point.y;
            if (hit.normal.y < min_ny || room < s.agent_height) continue;     // too steep, or inside something or too low
            if (!floor_clear(physics, &s, &f, x, hit.point.y, z)) continue;
            ok = push_y(&ys, hit.point.y);
        }
    }
    if (!ok || ys.n == 0) { if (ok) Log_Warning("NavigationMesh: nothing walkable found in the box"); free(ys.y); NavigationMesh_Free(navigation_mesh); return NULL; }
    navigation_mesh->col_start[navigation_mesh->w * navigation_mesh->d] = ys.n;
    navigation_mesh->n = ys.n;
    navigation_mesh->y = ys.y;
    navigation_mesh->links = calloc((size_t)navigation_mesh->n, 1);
    navigation_mesh->col_of = malloc((size_t)navigation_mesh->n * sizeof(int));
    if (!navigation_mesh->links || !navigation_mesh->col_of) { NavigationMesh_Free(navigation_mesh); return NULL; }
    for (int c = 0; c < navigation_mesh->w * navigation_mesh->d; c++)
        for (int i = navigation_mesh->col_start[c]; i < navigation_mesh->col_start[c + 1]; i++) navigation_mesh->col_of[i] = c;

    // Links: straight ones first, then diagonals that have both straight neighbours
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < navigation_mesh->n; i++) {
            int c = navigation_mesh->col_of[i];
            float x = navigation_mesh->ox + ((c % navigation_mesh->w) + 0.5f) * s.cell, z = navigation_mesh->oz + ((c / navigation_mesh->w) + 0.5f) * s.cell;
            for (int k = pass; k < 8; k += 2) {
                int j = neighbour(navigation_mesh, i, k);
                if (j < 0) continue;
                if (pass == 1 && (!((navigation_mesh->links[i] >> ((k + 7) & 7)) & 1) || !((navigation_mesh->links[i] >> ((k + 1) & 7)) & 1))) continue;
                // A wall thinner than a cell: a ray at the height of a step, between the two floors
                float h = s.step_height + 0.05f;
                Vector3 a = { x, navigation_mesh->y[i] + h, z };
                Vector3 b = { x + DX[k] * s.cell, navigation_mesh->y[j] + h, z + DZ[k] * s.cell };
                Vector3 dir = { b.x - a.x, b.y - a.y, b.z - a.z };
                float len = sqrtf(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
                PhysicsHit hit;
                if (len > 1e-5f && Physics_Raycast(physics, a, dir, len, &f, &hit)) continue;
                navigation_mesh->links[i] |= (uint8_t)(1u << k);
            }
        }
    return navigation_mesh;
}

// ---------- Blocked cells ----------

static Vector3 span_pos(const NavigationMesh *navigation_mesh, int i);
static int nearest_span_ex(const NavigationMesh *navigation_mesh, Vector3 p, float max_dist, bool free_only);

// The blocked layer changed in this rectangle (world x and z): a new version, kept in a short ring so an agent can tell whether a change touched its path
static void note_change(NavigationMesh *m, float x0, float z0, float x1, float z1) {
    uint32_t v = ++m->block_version;
    int i = m->dirty_n++ % 16;
    m->dirty[i].version = v; m->dirty[i].x0 = x0; m->dirty[i].z0 = z0; m->dirty[i].x1 = x1; m->dirty[i].z1 = z1;
}

void NavigationMesh_ClearBlocked(NavigationMesh *navigation_mesh) {
    if (!navigation_mesh) return;
    if (navigation_mesh->blocked) memset(navigation_mesh->blocked, 0, (size_t)navigation_mesh->n);
    navigation_mesh->blocked_n = 0;
    navigation_mesh->applied_n = 0;
    note_change(navigation_mesh, -1e30f, -1e30f, 1e30f, 1e30f);
}
int NavigationMesh_BlockedCount(const NavigationMesh *navigation_mesh) { return navigation_mesh ? navigation_mesh->blocked_n : 0; }
uint32_t NavigationMesh_BlockVersion(const NavigationMesh *navigation_mesh) { return navigation_mesh ? navigation_mesh->block_version : 0; }
uint64_t NavigationMesh_BlockSignature(const NavigationMesh *navigation_mesh) { return navigation_mesh ? navigation_mesh->block_sig : 0; }
void     NavigationMesh_SetBlockSignature(NavigationMesh *navigation_mesh, uint64_t sig) { if (navigation_mesh) navigation_mesh->block_sig = sig; }

static Vector3 rot_inv(Quaternion q, Vector3 v) {          // rotate v by the inverse of the unit quaternion q
    float x = -q.x, y = -q.y, z = -q.z, w = q.w;
    float tx = 2 * (y * v.z - z * v.y), ty = 2 * (z * v.x - x * v.z), tz = 2 * (x * v.y - y * v.x);
    return (Vector3){ v.x + w * tx + (y * tz - z * ty), v.y + w * ty + (z * tx - x * tz), v.z + w * tz + (x * ty - y * tx) };
}

// Adds (delta +1) or takes away (-1) one obstacle's hold on the cells it touches. Returns how many cells went from free to blocked (or back).
static int block_apply(NavigationMesh *navigation_mesh, const NavBlock *b, int delta) {
    if (!navigation_mesh || !b) return 0;
    if (!navigation_mesh->blocked) { navigation_mesh->blocked = calloc((size_t)navigation_mesh->n, 1); if (!navigation_mesh->blocked) return 0; }
    float m = b->margin + navigation_mesh->s.agent_radius + navigation_mesh->s.cell * 0.35f;
    float ah = navigation_mesh->s.agent_height * 0.5f;
    // The columns the shape can reach: its bounding circle on the ground plane
    float reach = (b->shape == NAV_BLOCK_CYLINDER ? b->half.x : sqrtf(b->half.x * b->half.x + b->half.y * b->half.y + b->half.z * b->half.z)) + m;
    int x0 = (int)floorf((b->center.x - reach - navigation_mesh->ox) / navigation_mesh->s.cell), x1 = (int)floorf((b->center.x + reach - navigation_mesh->ox) / navigation_mesh->s.cell);
    int z0 = (int)floorf((b->center.z - reach - navigation_mesh->oz) / navigation_mesh->s.cell), z1 = (int)floorf((b->center.z + reach - navigation_mesh->oz) / navigation_mesh->s.cell);
    if (x0 < 0) x0 = 0;
    if (z0 < 0) z0 = 0;
    if (x1 >= navigation_mesh->w) x1 = navigation_mesh->w - 1;
    if (z1 >= navigation_mesh->d) z1 = navigation_mesh->d - 1;
    int changed = 0;
    for (int cz = z0; cz <= z1; cz++)
        for (int cx = x0; cx <= x1; cx++) {
            int c = cz * navigation_mesh->w + cx;
            for (int i = navigation_mesh->col_start[c]; i < navigation_mesh->col_start[c + 1]; i++) {
                if (delta < 0 && !navigation_mesh->blocked[i]) continue;
                Vector3 p = span_pos(navigation_mesh, i);
                Vector3 d = { p.x - b->center.x, p.y + ah - b->center.y, p.z - b->center.z };
                Vector3 q = rot_inv(b->rotation, d);
                bool hit;
                if (b->shape == NAV_BLOCK_CYLINDER) hit = q.x * q.x + q.z * q.z <= (b->half.x + m) * (b->half.x + m) && fabsf(q.y) <= b->half.y + ah;
                else hit = fabsf(q.x) <= b->half.x + m && fabsf(q.z) <= b->half.z + m && fabsf(q.y) <= b->half.y + ah;
                if (!hit) continue;
                if (delta > 0) { if (navigation_mesh->blocked[i] < 255 && navigation_mesh->blocked[i]++ == 0) changed++; }
                else if (--navigation_mesh->blocked[i] == 0) changed++;
            }
        }
    navigation_mesh->blocked_n += delta > 0 ? changed : -changed;
    float cell = navigation_mesh->s.cell;
    note_change(navigation_mesh, navigation_mesh->ox + (float)x0 * cell, navigation_mesh->oz + (float)z0 * cell,
                navigation_mesh->ox + (float)(x1 + 1) * cell, navigation_mesh->oz + (float)(z1 + 1) * cell);
    return changed;
}

int NavigationMesh_Block(NavigationMesh *navigation_mesh, const NavBlock *b) { return block_apply(navigation_mesh, b, 1); }
int NavigationMesh_Unblock(NavigationMesh *navigation_mesh, const NavBlock *b) { return block_apply(navigation_mesh, b, -1); }

typedef struct { uint64_t key; int index; } KeyIdx;
static int by_key(const void *pa, const void *pb) {
    const KeyIdx *a = pa, *b = pb;
    return a->key < b->key ? -1 : a->key > b->key ? 1 : a->index - b->index;
}

// Makes the blocked layer hold exactly these obstacles, touching only the ones that came or went (an obstacle is its key: the same key is the same obstacle).
int NavigationMesh_SetBlocks(NavigationMesh *m, const NavBlock *list, const uint64_t *keys, int n) {
    if (!m) return 0;
    KeyIdx *nw = malloc(sizeof *nw * (size_t)(n + 1)), *old = malloc(sizeof *old * (size_t)(m->applied_n + 1));
    if (!nw || !old) { free(nw); free(old); return 0; }
    for (int i = 0; i < n; i++) nw[i] = (KeyIdx){ keys[i], i };
    for (int i = 0; i < m->applied_n; i++) old[i] = (KeyIdx){ m->applied_key[i], i };
    qsort(nw, (size_t)n, sizeof *nw, by_key);
    qsort(old, (size_t)m->applied_n, sizeof *old, by_key);
    int changes = 0, a = 0, b = 0, on = m->applied_n;
    NavBlock *gone = malloc(sizeof *gone * (size_t)(on + 1));
    int gone_n = 0;
    NavBlock *prev = m->applied;                                 // read before it is replaced
    for (; a < n || b < on;) {
        if (a < n && b < on && nw[a].key == old[b].key) { a++; b++; continue; }
        if (b < on && (a >= n || old[b].key < nw[a].key)) { gone[gone_n++] = prev[old[b].index]; b++; }
        else { changes++; NavigationMesh_Block(m, &list[nw[a].index]); a++; }
    }
    for (int i = 0; i < gone_n; i++) { changes++; NavigationMesh_Unblock(m, &gone[i]); }
    if (changes || m->applied_n != n) {
        if (m->applied_cap < n) {
            int cap = n < 16 ? 16 : n * 2;
            NavBlock *g1 = realloc(m->applied, sizeof *g1 * (size_t)cap);
            uint64_t *g2 = realloc(m->applied_key, sizeof *g2 * (size_t)cap);
            if (g1) m->applied = g1;
            if (g2) m->applied_key = g2;
            if (g1 && g2) m->applied_cap = cap;
        }
        if (m->applied_cap >= n) { memcpy(m->applied, list, sizeof *list * (size_t)n); memcpy(m->applied_key, keys, sizeof *keys * (size_t)n); m->applied_n = n; }
    }
    free(nw); free(old); free(gone);
    return changes;
}

// Did the blocked layer change, since `version`, anywhere near the walk from `from` along pts? (A change older than the ring remembers counts as yes.)
bool NavigationMesh_ChangedAlong(const NavigationMesh *m, uint32_t version, Vector3 from, const Vector3 *pts, int n) {
    if (!m || version == m->block_version) return false;
    uint32_t newest = m->block_version, count = newest - version;
    if (count > 16 || count > (uint32_t)m->dirty_n) return true;
    float pad = m->s.cell;
    for (int k = 0; k < 16; k++) {
        if (m->dirty[k].version == 0 || (int32_t)(m->dirty[k].version - version) <= 0) continue;
        float x0 = m->dirty[k].x0 - pad, z0 = m->dirty[k].z0 - pad, x1 = m->dirty[k].x1 + pad, z1 = m->dirty[k].z1 + pad;
        Vector3 a = from;
        for (int i = 0; i < n; i++) {
            Vector3 b = pts[i];
            float lo = 0, hi = 1, dx = b.x - a.x, dz = b.z - a.z;           // the segment against the rectangle (slab test)
            bool miss = false;
            float p[4] = { -dx, dx, -dz, dz }, q[4] = { a.x - x0, x1 - a.x, a.z - z0, z1 - a.z };
            for (int e = 0; e < 4 && !miss; e++) {
                if (p[e] == 0) { if (q[e] < 0) miss = true; }
                else { float t = q[e] / p[e]; if (p[e] < 0) { if (t > hi) miss = true; else if (t > lo) lo = t; } else { if (t < lo) miss = true; else if (t < hi) hi = t; } }
            }
            if (!miss && lo <= hi) return true;
            a = b;
        }
    }
    return false;
}

bool NavigationMesh_IsBlocked(const NavigationMesh *navigation_mesh, Vector3 p) {
    if (!navigation_mesh || !navigation_mesh->blocked) return false;
    int i = nearest_span_ex(navigation_mesh, p, navigation_mesh->s.cell * 1.5f + 0.5f, false);
    return i >= 0 && navigation_mesh->blocked[i];
}

void NavigationMesh_DrawBlocked(const NavigationMesh *navigation_mesh, Color c) {
    if (!navigation_mesh || !navigation_mesh->blocked || navigation_mesh->blocked_n == 0) return;
    float h = navigation_mesh->s.cell * 0.45f;
    for (int i = 0; i < navigation_mesh->n; i++) {
        if (!navigation_mesh->blocked[i]) continue;
        Vector3 p = span_pos(navigation_mesh, i);
        p.y += 0.06f;
        Vector3 a = { p.x - h, p.y, p.z - h }, b = { p.x + h, p.y, p.z - h }, e = { p.x + h, p.y, p.z + h }, d = { p.x - h, p.y, p.z + h };
        Draw3D_Line(a, b, c); Draw3D_Line(b, e, c); Draw3D_Line(e, d, c); Draw3D_Line(d, a, c);
        Draw3D_Line(a, e, c); Draw3D_Line(b, d, c);
    }
}

// ---------- Queries ----------

static Vector3 span_pos(const NavigationMesh *navigation_mesh, int i) {
    int c = navigation_mesh->col_of[i];
    return (Vector3){ navigation_mesh->ox + ((c % navigation_mesh->w) + 0.5f) * navigation_mesh->s.cell, navigation_mesh->y[i], navigation_mesh->oz + ((c / navigation_mesh->w) + 0.5f) * navigation_mesh->s.cell };
}

// The span nearest to p within max_dist (a sphere), or -1
static int nearest_span_ex(const NavigationMesh *navigation_mesh, Vector3 p, float max_dist, bool free_only) {
    int cx = (int)floorf((p.x - navigation_mesh->ox) / navigation_mesh->s.cell), cz = (int)floorf((p.z - navigation_mesh->oz) / navigation_mesh->s.cell);
    int reach = (int)ceilf(max_dist / navigation_mesh->s.cell) + 1;
    int best = -1;
    float bd = max_dist * max_dist;
    for (int dz = -reach; dz <= reach; dz++)
        for (int dx = -reach; dx <= reach; dx++) {
            int x = cx + dx, z = cz + dz;
            if (x < 0 || z < 0 || x >= navigation_mesh->w || z >= navigation_mesh->d) continue;
            int c = z * navigation_mesh->w + x;
            for (int i = navigation_mesh->col_start[c]; i < navigation_mesh->col_start[c + 1]; i++) {
                if (free_only && navigation_mesh->blocked && navigation_mesh->blocked[i]) continue;
                Vector3 q = span_pos(navigation_mesh, i);
                float ex = q.x - p.x, ey = q.y - p.y, ez = q.z - p.z, dd = ex * ex + ey * ey + ez * ez;
                if (dd <= bd) { bd = dd; best = i; }
            }
        }
    return best;
}

// The span in p's own column that is nearest in height (within 1.2 m), else the nearest span around: the quick lookup for agents on the mesh
static int span_in_column(const NavigationMesh *m, Vector3 p) {
    int cx = (int)floorf((p.x - m->ox) / m->s.cell), cz = (int)floorf((p.z - m->oz) / m->s.cell);
    if (cx >= 0 && cz >= 0 && cx < m->w && cz < m->d) {
        int c = cz * m->w + cx, best = -1;
        float bd = 1.2f;
        for (int i = m->col_start[c]; i < m->col_start[c + 1]; i++) {
            float d = fabsf(m->y[i] - p.y);
            if (d < bd) { bd = d; best = i; }
        }
        return best;
    }
    return -1;
}
static int span_under(const NavigationMesh *m, Vector3 p) {
    int in = span_in_column(m, p);
    return in >= 0 ? in : nearest_span_ex(m, p, m->s.cell * 2.5f, false);
}

static int nearest_span(const NavigationMesh *navigation_mesh, Vector3 p, float max_dist) { return nearest_span_ex(navigation_mesh, p, max_dist, true); }

static float default_reach(const NavigationMesh *navigation_mesh, float max_dist) {
    return max_dist > 0 ? max_dist : 4 * navigation_mesh->s.cell + 1.0f;
}

bool NavigationMesh_Contains(const NavigationMesh *m, Vector3 p) {
    int i = m ? span_in_column(m, p) : -1;
    return i >= 0 && !(m->blocked && m->blocked[i]);
}

// The floor's height at p itself: between the middles of the cells around it, so it changes evenly along a slope. Where
// the mesh ends on one side the slope from the other side goes on.
bool NavigationMesh_HeightAt(const NavigationMesh *m, Vector3 p, float *y) {
    int cur = m ? span_under(m, p) : -1;
    if (cur < 0) return false;
    Vector3 c = span_pos(m, cur);
    float fx = (p.x - c.x) / m->s.cell, fz = (p.z - c.z) / m->s.cell;
    fx = fminf(fmaxf(fx, -0.5f), 0.5f); fz = fminf(fmaxf(fz, -0.5f), 0.5f);
    int sx = fx >= 0 ? 1 : -1, sz = fz >= 0 ? 1 : -1;
    float rise[3] = { 0 };                          // to the cell beside p along x, along z, and across the corner
    bool have[3] = { false };
    const int want[3][2] = { { sx, 0 }, { 0, sz }, { sx, sz } };
    for (int pass = 0; pass < 2; pass++) {          // the near side, else the far side turned round
        for (int a = 0; a < (pass ? 2 : 3); a++) {
            if (have[a]) continue;
            int wx = pass ? -want[a][0] : want[a][0], wz = pass ? -want[a][1] : want[a][1];
            for (int k = 0; k < 8; k++) {
                if (DX[k] != wx || DZ[k] != wz || !((m->links[cur] >> k) & 1)) continue;
                int nb = neighbour(m, cur, k);
                if (nb >= 0) { rise[a] = pass ? c.y - m->y[nb] : m->y[nb] - c.y; have[a] = true; }
            }
        }
    }
    if (!have[2]) rise[2] = rise[0] + rise[1];
    fx = fabsf(fx); fz = fabsf(fz);
    *y = c.y + rise[0] * fx + rise[1] * fz + (rise[2] - rise[0] - rise[1]) * fx * fz;
    return true;
}

void NavigationMesh_Bounds(const NavigationMesh *m, Vector3 *min, Vector3 *max) {
    *min = (Vector3){ m->ox, m->s.min.y, m->oz };
    *max = (Vector3){ m->ox + (float)m->w * m->s.cell, m->s.max.y, m->oz + (float)m->d * m->s.cell };
}

int NavigationMesh_Border(const NavigationMesh *m, int side, Vector3 *out, int max) {
    int n = 0;
    if (!out) max = 0x7fffffff;                            // only counting
    int len = side < 2 ? m->d : m->w;
    for (int k = 0; k < len; k++) {
        int cx = side == 0 ? m->w - 1 : side == 1 ? 0 : k;
        int cz = side == 2 ? m->d - 1 : side == 3 ? 0 : k;
        int c = cz * m->w + cx;
        for (int i = m->col_start[c]; i < m->col_start[c + 1] && n < max; i++) { if (out) out[n] = span_pos(m, i); n++; }
    }
    return n;
}

float NavigationMesh_MaxRise(const NavigationMesh *m) { return max_rise(&m->s, 0); }

bool NavigationMesh_Nearest(const NavigationMesh *navigation_mesh, Vector3 p, float max_dist, Vector3 *out) {
    if (!navigation_mesh) return false;
    int i = nearest_span(navigation_mesh, p, default_reach(navigation_mesh, max_dist));
    if (i < 0) return false;
    if (out) *out = span_pos(navigation_mesh, i);
    return true;
}

// A binary min-heap of spans by f = g + h
static bool heap_push(NavScratch *sc, int *n, int span, const float *fv) {
    if (*n == sc->heap_cap) {
        int nc = sc->heap_cap ? sc->heap_cap * 2 : 256;
        int *nh = realloc(sc->heap, (size_t)nc * sizeof(int));
        if (!nh) return false;
        sc->heap = nh; sc->heap_cap = nc;
    }
    int i = (*n)++;
    sc->heap[i] = span;
    while (i > 0) {
        int pa = (i - 1) / 2;
        if (fv[sc->heap[pa]] <= fv[sc->heap[i]]) break;
        int t = sc->heap[pa]; sc->heap[pa] = sc->heap[i]; sc->heap[i] = t;
        i = pa;
    }
    return true;
}
static int heap_pop(NavScratch *sc, int *n, const float *fv) {
    int top = sc->heap[0];
    sc->heap[0] = sc->heap[--(*n)];
    int i = 0;
    for (;;) {
        int l = 2 * i + 1, r = l + 1, m = i;
        if (l < *n && fv[sc->heap[l]] < fv[sc->heap[m]]) m = l;
        if (r < *n && fv[sc->heap[r]] < fv[sc->heap[m]]) m = r;
        if (m == i) break;
        int t = sc->heap[m]; sc->heap[m] = sc->heap[i]; sc->heap[i] = t;
        i = m;
    }
    return top;
}

static float dist3(Vector3 a, Vector3 b) {
    float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return sqrtf(x * x + y * y + z * z);
}

// Walks the straight line a..b over the mesh, column by column, along links
bool NavigationMesh_Walkable(const NavigationMesh *navigation_mesh, Vector3 a, Vector3 b) {
    if (!navigation_mesh) return false;
    int cur = span_under(navigation_mesh, a);    // the start may be inside an obstacle
    if (cur < 0) return false;
    float len = sqrtf((b.x - a.x) * (b.x - a.x) + (b.z - a.z) * (b.z - a.z));
    int steps = (int)ceilf(len / (navigation_mesh->s.cell * 0.5f));
    int cx = navigation_mesh->col_of[cur] % navigation_mesh->w, cz = navigation_mesh->col_of[cur] / navigation_mesh->w;
    for (int s = 1; s <= steps; s++) {
        float t = (float)s / (float)steps;
        int x = (int)floorf((a.x + (b.x - a.x) * t - navigation_mesh->ox) / navigation_mesh->s.cell);
        int z = (int)floorf((a.z + (b.z - a.z) * t - navigation_mesh->oz) / navigation_mesh->s.cell);
        if (x == cx && z == cz) continue;
        int dx = x - cx, dz = z - cz, dir = -1;
        for (int k = 0; k < 8; k++) if (DX[k] == dx && DZ[k] == dz) dir = k;
        if (dir < 0 || !((navigation_mesh->links[cur] >> dir) & 1)) return false;
        cur = neighbour(navigation_mesh, cur, dir);
        if (cur < 0 || (navigation_mesh->blocked && navigation_mesh->blocked[cur])) return false;
        cx = x; cz = z;
    }
    return true;
}

// The estimate counts a little more than the real distance (weighted A*): the search heads for the goal instead of fanning out over a whole open map; the straightening afterwards takes the bends out
#define HEURISTIC_WEIGHT 1.15f

int NavigationMesh_FindPath(const NavigationMesh *cnm, Vector3 from, Vector3 to, bool partial, Vector3 *out, int max) {
    const NavigationMesh *navigation_mesh = cnm;
    if (!navigation_mesh || !out || max < 1) return 0;
    NavScratch *sc = scratch_of(cnm);
    if (!sc) return 0;
    float reach = default_reach(navigation_mesh, 0);
    int start = nearest_span_ex(navigation_mesh, from, reach, false), goal = nearest_span(navigation_mesh, to, reach);
    // A goal deep inside an obstacle or off the mesh: when a partial path will do, look further for the nearest free span
    for (float wide = reach * 2; partial && goal < 0 && wide <= reach * 32; wide *= 2) goal = nearest_span(navigation_mesh, to, wide);
    if (start < 0 || goal < 0) return 0;
    if (!sc->stamp) {
        sc->stamp = calloc((size_t)navigation_mesh->n, sizeof(uint32_t));
        sc->g = malloc((size_t)navigation_mesh->n * sizeof(float));
        sc->parent = malloc((size_t)navigation_mesh->n * sizeof(int));
        if (!sc->stamp || !sc->g || !sc->parent) return 0;
    }
    sc->searched = 0;
    if (!sc->f) sc->f = malloc((size_t)navigation_mesh->n * sizeof(float));   // kept: a big one is slow to make
    float *fv = sc->f;
    if (!fv) return 0;
    if (++sc->generation == 0) { memset(sc->stamp, 0, (size_t)navigation_mesh->n * sizeof(uint32_t)); sc->generation = 1; }
    Vector3 gp = span_pos(navigation_mesh, goal);
    int hn = 0, found = -1, closest = start;
    bool start_blocked = navigation_mesh->blocked && navigation_mesh->blocked[start];
    float closest_h = dist3(span_pos(navigation_mesh, start), gp);
    sc->stamp[start] = sc->generation; sc->g[start] = 0; sc->parent[start] = -1; fv[start] = closest_h * HEURISTIC_WEIGHT;
    heap_push(sc, &hn, start, fv);
    while (hn > 0) {
        int cur = heap_pop(sc, &hn, fv);
        if (cur == goal) { found = cur; break; }
        sc->searched++;
        Vector3 cp = span_pos(navigation_mesh, cur);
        float h = dist3(cp, gp);
        if (h < closest_h) { closest_h = h; closest = cur; }
        for (int k = 0; k < 8; k++) {
            if (!((navigation_mesh->links[cur] >> k) & 1)) continue;
            int nb = neighbour(navigation_mesh, cur, k);
            bool inside = false;                      // an agent caught inside an obstacle may walk out through it
            if (nb < 0) continue;
            if (navigation_mesh->blocked && navigation_mesh->blocked[nb]) {
                if (!(start_blocked && navigation_mesh->blocked[cur])) continue;
                inside = true;
            }
            Vector3 np = span_pos(navigation_mesh, nb);
            float ng = sc->g[cur] + dist3(cp, np) * (inside ? 3.0f : 1.0f);
            if (sc->stamp[nb] == sc->generation && sc->g[nb] <= ng) continue;
            sc->stamp[nb] = sc->generation; sc->g[nb] = ng; sc->parent[nb] = cur;
            fv[nb] = ng + dist3(np, gp) * HEURISTIC_WEIGHT;
            if (!heap_push(sc, &hn, nb, fv)) return 0;
        }
    }
    if (found < 0) {
        if (!partial || closest == start) return 0;
        found = closest;
    }
    int len = 0;
    for (int i = found; i >= 0; i = sc->parent[i]) len++;
    Vector3 *pts = malloc((size_t)len * sizeof *pts);
    if (!pts) return 0;
    int k = len;
    for (int i = found; i >= 0; i = sc->parent[i]) pts[--k] = span_pos(navigation_mesh, i);
    // Straighten: from each point, jump to the furthest one that can be walked to in a line
    int count = 0, i = 0;
    if (len < 1) { free(pts); return 0; }
    out[count++] = pts[0];
    while (i < len - 1 && count < max) {
        int j = i + 1;
        for (int t = (i + 64 < len - 1 ? i + 64 : len - 1); t > i + 1; t--)
            if (NavigationMesh_Walkable(navigation_mesh, pts[i], pts[t])) { j = t; break; }
        out[count++] = pts[j];
        i = j;
    }
    free(pts);
    return count;
}

int NavigationMesh_LastSearchSize(const NavigationMesh *navigation_mesh) { NavScratch *sc = navigation_mesh ? scratch_of(navigation_mesh) : NULL; return sc ? sc->searched : 0; }

static int popcount8(unsigned v) { int c = 0; for (; v; v >>= 1) c += (int)(v & 1u); return c; }

// Is p on a span with a wall, an obstacle or the mesh's end beside it?
bool NavigationMesh_NearEdge(const NavigationMesh *m, Vector3 p) {
    int i = m ? span_under(m, p) : -1;
    if (i < 0) return true;
    if (m->links[i] != 0xFF) return true;
    if (m->blocked) for (int k = 0; k < 8; k++) { int nb = neighbour(m, i, k); if (nb >= 0 && m->blocked[nb]) return true; }
    return false;
}

// ---------- Flow fields: one search for a whole squad ----------

struct NavFlow {
    int       n, goal;
    float    *dist;               // the cost to the goal; final for every span at or below `settled`
    uint32_t  block_version;
    int       spans;              // spans the search expanded so far
    NavScratch heap;              // the search, kept so it can go on next frame
    int       hn;
    float     settled;
    bool      done;
};

static const int *nbr_table(const NavigationMesh *cm) {          // (the mesh is only changed here, on the thread that builds flow fields)
    NavigationMesh *m = (NavigationMesh *)cm;
    if (!m->nbr) {
        int *t = malloc((size_t)m->n * 8 * sizeof(int));
        if (!t) return NULL;
        for (int i = 0; i < m->n; i++)
            for (int k = 0; k < 8; k++) t[i * 8 + k] = ((m->links[i] >> k) & 1) ? neighbour(m, i, k) : -1;
        m->nbr = t;
    }
    return m->nbr;
}

NavFlow *NavFlow_Build(const NavigationMesh *m, Vector3 target) {
    if (!m || m->n < 1) return NULL;
    int goal = nearest_span(m, target, default_reach(m, 0));
    if (goal < 0 || !nbr_table(m)) return NULL;
    NavFlow *fl = calloc(1, sizeof *fl);
    float *dist = malloc((size_t)m->n * sizeof(float));
    if (!fl || !dist) { free(fl); free(dist); return NULL; }
    for (int i = 0; i < m->n; i++) dist[i] = 1e30f;
    fl->n = m->n; fl->goal = goal; fl->dist = dist; fl->block_version = m->block_version;
    dist[goal] = 0;
    heap_push(&fl->heap, &fl->hn, goal, dist);
    return fl;
}

// Searches on for at most max_spans; returns how many it did. The field is usable, for the spans it has reached, in between.
int NavFlow_Advance(NavFlow *fl, const NavigationMesh *m, int max_spans) {
    if (!fl || fl->done || !m || fl->n != m->n) return 0;
    const int *nbr = m->nbr;
    float *dist = fl->dist;
    int done_now = 0;
    while (fl->hn > 0 && done_now < max_spans) {
        int cur = heap_pop(&fl->heap, &fl->hn, dist);
        fl->spans++; done_now++;
        fl->settled = dist[cur];
        Vector3 cp = span_pos(m, cur);
        for (int k = 0; k < 8; k++) {
            int nb = nbr[cur * 8 + k];
            if (nb < 0 || (m->blocked && m->blocked[nb])) continue;
            int open = popcount8(m->links[nb]);        // spans at a wall or an obstacle cost more: a crowd keeps off the edges
            float ng = dist[cur] + dist3(cp, span_pos(m, nb)) + (8 - open) * m->s.cell * 0.6f;
            if (ng >= dist[nb]) continue;
            dist[nb] = ng;
            if (!heap_push(&fl->heap, &fl->hn, nb, dist)) { fl->hn = 0; break; }
        }
    }
    if (fl->hn == 0) { fl->done = true; free(fl->heap.heap); fl->heap.heap = NULL; fl->heap.heap_cap = 0; }
    return done_now;
}

bool NavFlow_Done(const NavFlow *fl) { return !fl || fl->done; }
// Has the search settled the span under p yet (or is it finished)?
bool NavFlow_Reaches(const NavFlow *fl, const NavigationMesh *m, Vector3 p) {
    if (!fl || !m || fl->n != m->n) return false;
    if (fl->done) return true;
    int cur = span_under(m, p);
    return cur >= 0 && fl->dist[cur] <= fl->settled;
}

void NavFlow_Free(NavFlow *fl) { if (fl) { free(fl->dist); free(fl->heap.heap); free(fl); } }
int  NavFlow_Spans(const NavFlow *fl) { return fl ? fl->spans : 0; }
bool NavFlow_Current(const NavFlow *fl, const NavigationMesh *m) { return fl && m && fl->n == m->n && fl->block_version == m->block_version; }

bool NavFlow_Direction(const NavFlow *fl, const NavigationMesh *m, Vector3 from, Vector3 *dir) {
    if (!fl || !m || fl->n != m->n) return false;
    int cur = span_under(m, from);
    if (cur < 0 || fl->dist[cur] >= 1e29f) return false;
    // The neighbour that is nearest the goal; a straight step is worth a little more than a diagonal's reach
    int best = -1;
    float best_d = fl->dist[cur];
    for (int k = 0; k < 8; k++) {
        if (!((m->links[cur] >> k) & 1)) continue;
        int nb = neighbour(m, cur, k);
        if (nb < 0 || (m->blocked && m->blocked[nb]) || fl->dist[nb] >= best_d) continue;
        best = nb; best_d = fl->dist[nb];
    }
    if (best < 0) { *dir = (Vector3){ 0 }; return true; }       // at the goal's span
    Vector3 bp = span_pos(m, best);
    float dx = bp.x - from.x, dz = bp.z - from.z, len = hypotf(dx, dz);
    *dir = len > 1e-5f ? (Vector3){ dx / len, 0, dz / len } : (Vector3){ 0 };
    return true;
}

// ---------- Debug view ----------

void NavigationMesh_DrawDebug(const NavigationMesh *navigation_mesh, Color floor, Color links) {
    if (!navigation_mesh) return;
    float h = navigation_mesh->s.cell * 0.5f, up = 0.03f;
    for (int i = 0; i < navigation_mesh->n; i++) {
        Vector3 p = span_pos(navigation_mesh, i);
        p.y += up;
        Vector3 a = { p.x - h, p.y, p.z - h }, b = { p.x + h, p.y, p.z - h }, c = { p.x + h, p.y, p.z + h }, d = { p.x - h, p.y, p.z + h };
        // Only the edges where the mesh ends: a cell's side with no link across it
        if (!((navigation_mesh->links[i] >> 6) & 1)) Draw3D_Line(a, b, floor);
        if (!((navigation_mesh->links[i] >> 0) & 1)) Draw3D_Line(b, c, floor);
        if (!((navigation_mesh->links[i] >> 2) & 1)) Draw3D_Line(c, d, floor);
        if (!((navigation_mesh->links[i] >> 4) & 1)) Draw3D_Line(d, a, floor);
        for (int k = 0; k < 8; k += 2) {            // links between cells on different heights (steps, ramps)
            if (!((navigation_mesh->links[i] >> k) & 1)) continue;
            int j = neighbour(navigation_mesh, i, k);
            if (j >= 0 && fabsf(navigation_mesh->y[j] - navigation_mesh->y[i]) > 0.05f && (k == 0 || k == 2))
                Draw3D_Line(p, (Vector3){ p.x + DX[k] * navigation_mesh->s.cell, navigation_mesh->y[j] + up, p.z + DZ[k] * navigation_mesh->s.cell }, links);
        }
    }
}

// ---------- Files ----------

typedef struct { uint32_t magic, version; NavigationBakeSettings s; int32_t w, d, n; float ox, oz; } FileHeader;

unsigned char *NavigationMesh_ToBytes(const NavigationMesh *navigation_mesh, size_t *out) {
    *out = 0;
    if (!navigation_mesh) return NULL;
    size_t cols = (size_t)navigation_mesh->w * navigation_mesh->d + 1;
    size_t size = sizeof(FileHeader) + cols * 4 + (size_t)navigation_mesh->n * 4 + (size_t)navigation_mesh->n;
    unsigned char *buf = malloc(size), *q = buf;
    if (!buf) return NULL;
    FileHeader h = { NAV_MAGIC, NAV_VERSION, navigation_mesh->s, navigation_mesh->w, navigation_mesh->d, navigation_mesh->n, navigation_mesh->ox, navigation_mesh->oz };
    memcpy(q, &h, sizeof h); q += sizeof h;
    memcpy(q, navigation_mesh->col_start, cols * 4); q += cols * 4;
    memcpy(q, navigation_mesh->y, (size_t)navigation_mesh->n * 4); q += (size_t)navigation_mesh->n * 4;
    memcpy(q, navigation_mesh->links, (size_t)navigation_mesh->n);
    *out = size;
    return buf;
}

bool NavigationMesh_Save(const NavigationMesh *navigation_mesh, const char *path) {
    size_t size = 0;
    unsigned char *buf = path ? NavigationMesh_ToBytes(navigation_mesh, &size) : NULL;
    if (!buf) return false;
    char folder[1100];
    snprintf(folder, sizeof folder, "%s", path);
    char *slash = strrchr(folder, '/');
    if (slash) { *slash = 0; SaveFile_MakeFolder(folder); }
    bool ok = SaveFileData(path, buf, (int)size);
    free(buf);
    if (!ok) Log_Error("NavigationMesh: could not write %s", path);
    return ok;
}

void NavigationMesh_SetFromLevel(NavigationMesh *navigation_mesh) { navigation_mesh->from_level = true; }
bool NavigationMesh_FromLevel(const NavigationMesh *navigation_mesh) { return navigation_mesh && navigation_mesh->from_level; }

NavigationMesh *NavigationMesh_Load(const char *path) {
    size_t len = 0;
    unsigned char *data = path && VirtualFiles_Exists(path) ? VirtualFiles_ReadFile(path, &len) : NULL;
    if (!data) { Log_Error("NavigationMesh: could not read %s", path ? path : "(none)"); return NULL; }
    NavigationMesh *navigation_mesh = NavigationMesh_FromBytes(data, len, path);
    VirtualFiles_Free(data);
    return navigation_mesh;
}

NavigationMesh *NavigationMesh_FromBytes(const void *bytes, size_t len, const char *path) {
    const unsigned char *data = bytes;
    NavigationMesh *navigation_mesh = NULL;
    FileHeader h = { 0 };
    if (len >= sizeof h) memcpy(&h, data, sizeof h);
    if (len < sizeof h || h.magic != NAV_MAGIC || h.version != NAV_VERSION || h.w < 1 || h.d < 1 || h.n < 1 ||
        (long long)h.w * h.d > MAX_CELLS) {
        Log_Error("NavigationMesh: %s is not a navigation mesh this version can read (bake it again)", path);
        goto done;
    }
    size_t cols = (size_t)h.w * h.d + 1;
    if (len != sizeof h + cols * 4 + (size_t)h.n * 5) { Log_Error("NavigationMesh: %s is damaged", path); goto done; }
    navigation_mesh = calloc(1, sizeof *navigation_mesh);
    if (!navigation_mesh) goto done;
    navigation_mesh->s = h.s; navigation_mesh->w = h.w; navigation_mesh->d = h.d; navigation_mesh->n = h.n; navigation_mesh->ox = h.ox; navigation_mesh->oz = h.oz;
    navigation_mesh->col_start = malloc(cols * 4); navigation_mesh->y = malloc((size_t)h.n * 4); navigation_mesh->links = malloc((size_t)h.n); navigation_mesh->col_of = malloc((size_t)h.n * 4);
    if (!navigation_mesh->col_start || !navigation_mesh->y || !navigation_mesh->links || !navigation_mesh->col_of) { NavigationMesh_Free(navigation_mesh); navigation_mesh = NULL; goto done; }
    const unsigned char *q = data + sizeof h;
    memcpy(navigation_mesh->col_start, q, cols * 4); q += cols * 4;
    memcpy(navigation_mesh->y, q, (size_t)h.n * 4); q += (size_t)h.n * 4;
    memcpy(navigation_mesh->links, q, (size_t)h.n);
    for (int c = 0; c < navigation_mesh->w * navigation_mesh->d; c++) {
        if (navigation_mesh->col_start[c] < 0 || navigation_mesh->col_start[c + 1] < navigation_mesh->col_start[c] || navigation_mesh->col_start[c + 1] > navigation_mesh->n) { Log_Error("NavigationMesh: %s is damaged", path); NavigationMesh_Free(navigation_mesh); navigation_mesh = NULL; goto done; }
        for (int i = navigation_mesh->col_start[c]; i < navigation_mesh->col_start[c + 1]; i++) navigation_mesh->col_of[i] = c;
    }
done:
    return navigation_mesh;
}
