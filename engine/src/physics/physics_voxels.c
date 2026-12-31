// Voxel ground for physics: the triangles of a ChunkMap's chunks, like terrain_triangles for terrain.
#include "physics/physics_internal.h"
#include "engine/chunkmap.h"
#include <math.h>
#include <raymath.h>

static inline int chunk_of(float w) { return (int)floorf(w / (float)CHUNK_N); }

// The mesher winds triangles with their front facing out of the ground; physics wants the same.
static PShape tri_of(const float *t) {
    return pshape_triangle_wound((Vector3){ t[0], t[1], t[2] }, (Vector3){ t[3], t[4], t[5] }, (Vector3){ t[6], t[7], t[8] });
}

// A moved grid: the box is looked up in the grid's own space, the triangles come out in the world's
static void grid_box(const ChunkMap *map, Vector3 *mn, Vector3 *mx) {
    Vector3 lo = { 1e30f, 1e30f, 1e30f }, hi = { -1e30f, -1e30f, -1e30f };
    for (int k = 0; k < 8; k++) {
        Vector3 c = { k & 1 ? mx->x : mn->x, k & 2 ? mx->y : mn->y, k & 4 ? mx->z : mn->z };
        c = Vector3Transform(c, map->inv);
        lo = Vector3Min(lo, c); hi = Vector3Max(hi, c);
    }
    *mn = lo; *mx = hi;
}

void voxel_triangles(const ChunkMap *map, Vector3 mn, Vector3 mx, TriVisit fn, void *user) {
    if (!map) return;
    if (map->moved) grid_box(map, &mn, &mx);
    int x0 = chunk_of(mn.x), x1 = chunk_of(mx.x), y0 = chunk_of(mn.y), y1 = chunk_of(mx.y), z0 = chunk_of(mn.z), z1 = chunk_of(mx.z);
    if ((long)(x1 - x0 + 1) * (y1 - y0 + 1) * (z1 - z0 + 1) > 4096) return;       // a box that large is not a body
    for (int cz = z0; cz <= z1; cz++)
    for (int cy = y0; cy <= y1; cy++)
    for (int cx = x0; cx <= x1; cx++) {
        const Chunk *c = ChunkMap_Find(map, cx, cy, cz);
        if (!c || !c->col) continue;
        for (int i = 0; i < c->col_tris; i++) {
            const float *t = c->col + i * 9;
            float lx = fminf(t[0], fminf(t[3], t[6])), hx = fmaxf(t[0], fmaxf(t[3], t[6]));
            float ly = fminf(t[1], fminf(t[4], t[7])), hy = fmaxf(t[1], fmaxf(t[4], t[7]));
            float lz = fminf(t[2], fminf(t[5], t[8])), hz = fmaxf(t[2], fmaxf(t[5], t[8]));
            if (hx < mn.x || lx > mx.x || hy < mn.y || ly > mx.y || hz < mn.z || lz > mx.z) continue;
            PShape s;
            if (map->moved) {
                Vector3 a = Vector3Transform((Vector3){ t[0], t[1], t[2] }, map->xf), b = Vector3Transform((Vector3){ t[3], t[4], t[5] }, map->xf),
                        c3 = Vector3Transform((Vector3){ t[6], t[7], t[8] }, map->xf);
                s = pshape_triangle_wound(a, b, c3);
            } else s = tri_of(t);
            if (!fn(&s, user)) return;
        }
    }
}

static bool raycast_grid(const ChunkMap *map, Vector3 o, Vector3 d, float max_dist, float *dist, Vector3 *normal) {
    float best = max_dist;
    bool any = false;
    int seen[8][3], seen_n = 0;
    const float step = CHUNK_N * 0.5f;
    for (float t = 0; ; t += step) {
        if (t > max_dist) t = max_dist;
        int cx = chunk_of(o.x + d.x * t), cy = chunk_of(o.y + d.y * t), cz = chunk_of(o.z + d.z * t);
        bool dup = false;
        for (int i = 0; i < seen_n; i++) dup |= seen[i][0] == cx && seen[i][1] == cy && seen[i][2] == cz;
        if (!dup) {
            if (seen_n < 8) { seen[seen_n][0] = cx; seen[seen_n][1] = cy; seen[seen_n][2] = cz; seen_n++; }
            else seen_n = 0;
            const Chunk *c = ChunkMap_Find(map, cx, cy, cz);
            for (int i = 0; c && c->col && i < c->col_tris; i++) {
                PShape s = tri_of(c->col + i * 9);
                float th;
                Vector3 n;
                if (pshape_raycast(&s, o, d, best, &th, &n) && (th < best || !any)) { best = th; *normal = n; any = true; }
            }
        }
        if (t >= max_dist) break;
    }
    if (any) *dist = best;
    return any;
}

bool voxel_raycast(const ChunkMap *map, Vector3 o, Vector3 d, float max_dist, float *dist, Vector3 *normal) {
    if (!map) return false;
    if (!map->moved) return raycast_grid(map, o, d, max_dist, dist, normal);
    Vector3 n = { 0, 1, 0 };                              // a rigid motion keeps distances: cast in the grid's space
    if (!raycast_grid(map, ChunkMap_ToGrid(map, o), ChunkMap_DirToGrid(map, d), max_dist, dist, &n)) return false;
    *normal = ChunkMap_DirToWorld(map, n);
    return true;
}

bool voxel_stamp(const ChunkMap *map, Vector3 mn, Vector3 mx, unsigned *stamp) {
    *stamp = 0;
    if (map->moved) grid_box(map, &mn, &mx);
    int x0 = chunk_of(mn.x), x1 = chunk_of(mx.x), y0 = chunk_of(mn.y), y1 = chunk_of(mx.y), z0 = chunk_of(mn.z), z1 = chunk_of(mx.z);
    if ((long)(x1 - x0 + 1) * (y1 - y0 + 1) * (z1 - z0 + 1) > 4096) return true;
    if (y0 < map->min_cy) y0 = map->min_cy;            // (there are no chunks above and below the world)
    if (y1 > map->max_cy) y1 = map->max_cy;
    bool loaded = true;
    for (int cz = z0; cz <= z1; cz++)
    for (int cy = y0; cy <= y1; cy++)
    for (int cx = x0; cx <= x1; cx++) {
        const Chunk *c = ChunkMap_Find(map, cx, cy, cz);
        if (!c || c->ground == 0) loaded = false;
        else if (c->ground > *stamp) *stamp = c->ground;
    }
    return loaded;
}

// A body at p, in a chunk that is not loaded but next to one that is, waits for it (as over streaming
// terrain). So does one in a chunk whose ground is still being worked out.
bool voxel_pending(const ChunkMap *map, Vector3 p) {
    if (!map) return false;
    p = ChunkMap_ToGrid(map, p);
    int cx = chunk_of(p.x), cy = chunk_of(p.y), cz = chunk_of(p.z);
    if (cy < map->min_cy || cy > map->max_cy) return false;
    const Chunk *here = ChunkMap_Find(map, cx, cy, cz);
    if (here) return here->ground == 0;
    static const int N[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
    for (int i = 0; i < 6; i++) if (ChunkMap_Find(map, cx + N[i][0], cy + N[i][1], cz + N[i][2])) return true;
    return false;
}

bool Physics_VoxelSupport(const PhysicsWorld *physics, Vector3 point, Vector3 dir, float reach) {
    if (!physics->voxels) return false;
    float len = Vector3Length(dir);
    if (len < 1e-6f) return false;
    dir = Vector3Scale(dir, 1.0f / len);
    const float back = 0.25f;
    float dist;
    Vector3 n;
    return voxel_raycast(physics->voxels, Vector3Subtract(point, Vector3Scale(dir, back)), dir, back + reach, &dist, &n);
}
