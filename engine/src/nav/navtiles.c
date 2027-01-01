// Navigation tiles: a world's navigation as meshes over neighbouring boxes, paths across them (navmesh.h)
#include "engine/navmesh.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct { NavigationMesh *mesh; Vector3 min, max; } Tile;
static Tile *tiles;                                        // grows as tiles come in: there is no fixed number
static int n_tiles, tile_cap;
static uint32_t generation;

bool NavTiles_Add(NavigationMesh *m) {
    if (!m) return false;
    if (n_tiles == tile_cap) {
        int cap = tile_cap ? tile_cap * 2 : 64;
        Tile *grown = realloc(tiles, sizeof *grown * (size_t)cap);
        if (!grown) { NavigationMesh_Free(m); return false; }
        tiles = grown; tile_cap = cap;
    }
    Tile *t = &tiles[n_tiles++];
    t->mesh = m;
    NavigationMesh_Bounds(m, &t->min, &t->max);
    generation++;
    return true;
}

void NavTiles_Remove(NavigationMesh *m) {
    for (int i = 0; i < n_tiles; i++)
        if (tiles[i].mesh == m) { tiles[i] = tiles[--n_tiles]; NavigationMesh_Free(m); generation++; return; }
}

void NavTiles_Take(NavigationMesh *m) {
    for (int i = 0; i < n_tiles; i++)
        if (tiles[i].mesh == m) { tiles[i] = tiles[--n_tiles]; generation++; return; }
}

void NavTiles_Clear(void) {
    for (int i = 0; i < n_tiles; i++) NavigationMesh_Free(tiles[i].mesh);
    n_tiles = 0;
    free(tiles); tiles = NULL; tile_cap = 0;
    generation++;
}

int NavTiles_Count(void) { return n_tiles; }

// ---------- Finding tiles ----------

static bool contains(const Tile *t, Vector3 p) { return p.x >= t->min.x && p.x < t->max.x && p.z >= t->min.z && p.z < t->max.z; }

static float box_dist(const Tile *t, Vector3 p) {
    float dx = fmaxf(fmaxf(t->min.x - p.x, 0), p.x - t->max.x), dz = fmaxf(fmaxf(t->min.z - p.z, 0), p.z - t->max.z);
    return hypotf(dx, dz);
}

// The tile with the point in it, else the nearest
static int tile_at(Vector3 p, bool exact) {
    int best = -1;
    float bd = 1e30f;
    for (int i = 0; i < n_tiles; i++) {
        if (contains(&tiles[i], p)) return i;
        float d = box_dist(&tiles[i], p);
        if (d < bd) { bd = d; best = i; }
    }
    return exact ? -1 : best;
}

// Which side of a tile b touches (0 +x, 1 -x, 2 +z, 3 -z), or -1
static int touching(const Tile *a, const Tile *b) {
    const float eps = 0.05f;
    bool zov = fminf(a->max.z, b->max.z) - fmaxf(a->min.z, b->min.z) > eps;
    bool xov = fminf(a->max.x, b->max.x) - fmaxf(a->min.x, b->min.x) > eps;
    if (zov && fabsf(a->max.x - b->min.x) < eps) return 0;
    if (zov && fabsf(a->min.x - b->max.x) < eps) return 1;
    if (xov && fabsf(a->max.z - b->min.z) < eps) return 2;
    if (xov && fabsf(a->min.z - b->max.z) < eps) return 3;
    return -1;
}

static Vector3 side_step(int side, float cell) {
    switch (side) {
    case 0: return (Vector3){ cell, 0, 0 };
    case 1: return (Vector3){ -cell, 0, 0 };
    case 2: return (Vector3){ 0, 0, cell };
    default: return (Vector3){ 0, 0, -cell };
    }
}

static float flat(Vector3 a, Vector3 b) { return hypotf(a.x - b.x, a.z - b.z); }

typedef struct { Vector3 p, q; float cost; } Cross;

static int by_cost(const void *x, const void *y) {
    float a = ((const Cross *)x)->cost, b = ((const Cross *)y)->cost;
    return a < b ? -1 : a > b;
}

// Where a path can cross from tile a to its neighbour b: floor points p on a's edge with the matching floor q in b, cheapest
// first for a way from 'prev' to 'goal'. Returns how many.
// The list is allocated here and is the caller's to free.
static int crossings(const Tile *a, const Tile *b, int side, Vector3 prev, Vector3 goal, Cross **list) {
    *list = NULL;
    int n = NavigationMesh_Border(a->mesh, side, NULL, 0);          // how long the edge is
    Vector3 *edge = n > 0 ? malloc(sizeof *edge * (size_t)n) : NULL;
    Cross *out = n > 0 ? malloc(sizeof *out * (size_t)n) : NULL;
    if (!edge || !out) { free(edge); free(out); return 0; }
    n = NavigationMesh_Border(a->mesh, side, edge, n);
    int max = n;
    float cell = NavigationMesh_Settings(a->mesh).cell, rise = NavigationMesh_MaxRise(a->mesh);
    int found = 0;
    for (int i = 0; i < n && found < max; i++) {
        Vector3 step = side_step(side, cell);
        Vector3 across = { edge[i].x + step.x, edge[i].y, edge[i].z + step.z };
        Vector3 hit;
        if (!NavigationMesh_Nearest(b->mesh, across, cell * 0.6f, &hit) || fabsf(hit.y - edge[i].y) > rise) continue;
        if (NavigationMesh_IsBlocked(a->mesh, edge[i]) || NavigationMesh_IsBlocked(b->mesh, hit)) continue;
        out[found++] = (Cross){ edge[i], hit, flat(prev, edge[i]) + flat(hit, goal) };
    }
    qsort(out, (size_t)found, sizeof *out, by_cost);
    free(edge);
    *list = out;
    return found;
}

// ---------- Paths ----------

typedef struct { int a, b; } Pair;

// Tiles from 'from' to 'to' over touching tiles, skipping pairs known to have no crossing. Returns the count (0: none).
static int tile_route(int from, int to, const Pair *banned, int n_banned, int *route) {
    float *dist = malloc(sizeof *dist * (size_t)n_tiles);
    int *prev = malloc(sizeof *prev * (size_t)n_tiles);
    bool *done = calloc((size_t)n_tiles, sizeof *done);
    int *tmp = malloc(sizeof *tmp * (size_t)n_tiles);
    if (!dist || !prev || !done || !tmp) { free(dist); free(prev); free(done); free(tmp); return 0; }
    for (int i = 0; i < n_tiles; i++) { dist[i] = 1e30f; prev[i] = -1; }
    dist[from] = 0;
    for (;;) {
        int u = -1;
        for (int i = 0; i < n_tiles; i++) if (!done[i] && dist[i] < 1e29f && (u < 0 || dist[i] < dist[u])) u = i;
        if (u < 0 || u == to) break;
        done[u] = true;
        for (int v = 0; v < n_tiles; v++) {
            if (done[v] || touching(&tiles[u], &tiles[v]) < 0) continue;
            bool no = false;
            for (int k = 0; k < n_banned; k++) no = no || (banned[k].a == u && banned[k].b == v) || (banned[k].a == v && banned[k].b == u);
            if (no) continue;
            Vector3 cu = { (tiles[u].min.x + tiles[u].max.x) * 0.5f, 0, (tiles[u].min.z + tiles[u].max.z) * 0.5f };
            Vector3 cv = { (tiles[v].min.x + tiles[v].max.x) * 0.5f, 0, (tiles[v].min.z + tiles[v].max.z) * 0.5f };
            float d = dist[u] + flat(cu, cv);
            if (d < dist[v]) { dist[v] = d; prev[v] = u; }
        }
    }
    int n = 0;
    if (dist[to] < 1e29f) {
        for (int t = to; t >= 0; t = prev[t]) tmp[n++] = t;
        for (int i = 0; i < n; i++) route[i] = tmp[n - 1 - i];
    }
    free(dist); free(prev); free(done); free(tmp);
    return n;
}

static int append(Vector3 *out, int n, int max, const Vector3 *pts, int count) {
    for (int i = 0; i < count && n < max; i++) out[n++] = pts[i];
    return n;
}

static int tiles_find_path(Vector3 from, Vector3 to, bool partial, Vector3 *out, int max, int *search) {
    if (!n_tiles) return 0;
    int tf = tile_at(from, false);
    int tt = tile_at(to, !partial);
    if (tt < 0) return 0;
    if (!contains(&tiles[tt], to)) {                                  // the target is where nothing is loaded: go as near as the tiles reach
        to.x = fminf(fmaxf(to.x, tiles[tt].min.x + 0.01f), tiles[tt].max.x - 0.01f);
        to.z = fminf(fmaxf(to.z, tiles[tt].min.z + 0.01f), tiles[tt].max.z - 0.01f);
        partial = true;
    }
    static Vector3 seg[512];
    if (tf == tt) {
        int n = NavigationMesh_FindPath(tiles[tf].mesh, from, to, partial, seg, 512);
        if (search) *search += NavigationMesh_LastSearchSize(tiles[tf].mesh);
        return append(out, 0, max, seg, n);
    }
    Pair banned[16];
    int n_banned = 0;
    int *route = malloc(sizeof *route * (size_t)n_tiles);
    if (!route) return 0;
    for (int attempt = 0; attempt < 16; attempt++) {
        int rn = tile_route(tf, tt, banned, n_banned, route);
        if (rn < 2) { free(route); return 0; }
        int n = 0, bad = -1;
        Vector3 start = from;
        for (int i = 0; i < rn && bad < 0; i++) {
            bool last = i == rn - 1;
            if (last) {
                int k = NavigationMesh_FindPath(tiles[route[i]].mesh, start, to, partial, seg, 512);
                if (search) *search += NavigationMesh_LastSearchSize(tiles[route[i]].mesh);
                if (k < 1) { bad = i - 1; break; }                 // the crossing led somewhere the target cannot be reached from
                n = append(out, n, max, seg, k);
                break;
            }
            const Tile *a = &tiles[route[i]], *b = &tiles[route[i + 1]];
            Cross *cand;
            int nc = crossings(a, b, touching(a, b), start, to, &cand);
            int tries = 0;
            bool crossed = false;
            for (int c = 0; c < nc && tries < 12 && !crossed; c++) {
                bool near_failed = false;                          // a spot next to one that did not lead anywhere
                for (int f = 0; f < c && !near_failed; f++) near_failed = cand[f].cost < 0 && flat(cand[f].p, cand[c].p) < 3.0f;
                if (near_failed) continue;
                tries++;
                int k = NavigationMesh_FindPath(a->mesh, start, cand[c].p, false, seg, 512);
                if (search) *search += NavigationMesh_LastSearchSize(a->mesh);
                if (k < 1) { cand[c].cost = -1; continue; }
                n = append(out, n, max, seg, k);
                start = cand[c].q;
                crossed = true;
            }
            free(cand);
            if (!crossed) bad = i;
        }
        if (bad < 0) { free(route); return n; }
        if (n_banned == 16) { free(route); return 0; }
        banned[n_banned++] = (Pair){ route[bad], route[bad + 1] };
    }
    free(route);
    return 0;
}

// ---------- What the game asks (mesh or tiles) ----------

bool Navigation_Ready(void) { return n_tiles > 0 || Navigation_Active() != NULL; }

float Navigation_CellSize(void) {
    if (n_tiles) return NavigationMesh_Settings(tiles[0].mesh).cell;
    return Navigation_Active() ? NavigationMesh_Settings(Navigation_Active()).cell : 0.5f;
}

uint32_t Navigation_BlockVersion(void) {
    uint32_t v = generation;
    for (int i = 0; i < n_tiles; i++) v += NavigationMesh_BlockVersion(tiles[i].mesh);
    return n_tiles ? v : NavigationMesh_BlockVersion(Navigation_Active());
}

int Navigation_FindPath(Vector3 from, Vector3 to, bool partial, Vector3 *out, int max, int *search) {
    if (n_tiles) return tiles_find_path(from, to, partial, out, max, search);
    const NavigationMesh *m = Navigation_Active();
    if (!m) return 0;
    int n = NavigationMesh_FindPath(m, from, to, partial, out, max);
    if (search) *search += NavigationMesh_LastSearchSize(m);
    return n;
}

bool Navigation_NearestPoint(Vector3 p, float max_dist, Vector3 *out) {
    if (n_tiles) {
        int t = tile_at(p, false);
        return NavigationMesh_Nearest(tiles[t].mesh, p, max_dist, out);
    }
    return Navigation_Active() && NavigationMesh_Nearest(Navigation_Active(), p, max_dist, out);
}

bool Navigation_GroundHeight(Vector3 p, float *y) {
    if (n_tiles) return NavigationMesh_HeightAt(tiles[tile_at(p, false)].mesh, p, y);
    return NavigationMesh_HeightAt(Navigation_Active(), p, y);
}

bool Navigation_WalkableLine(Vector3 a, Vector3 b) {
    if (n_tiles) {
        int ta = tile_at(a, true), tb = tile_at(b, true);
        return ta >= 0 && ta == tb && NavigationMesh_Walkable(tiles[ta].mesh, a, b);
    }
    return Navigation_Active() && NavigationMesh_Walkable(Navigation_Active(), a, b);
}

bool Navigation_BlockedAt(Vector3 p) {
    if (n_tiles) {
        int t = tile_at(p, true);
        return t >= 0 && NavigationMesh_IsBlocked(tiles[t].mesh, p);
    }
    return Navigation_Active() && NavigationMesh_IsBlocked(Navigation_Active(), p);
}

// Obstacles reach every tile (called by Navigation_Update)
void NavTiles_ApplyObstacles(World *world) {
    for (int i = 0; i < n_tiles; i++) Navigation_ApplyObstacles(world, tiles[i].mesh);
}
