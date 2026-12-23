#include "engine/chunkmap.h"
#include "world/chunkmap_internal.h"
#include "engine/log.h"
#include <math.h>
#include <raymath.h>
#include <stdlib.h>
#include <string.h>
#include "engine/render.h"
#include "engine/jobs.h"
#include <stdatomic.h>

#define LOADS_PER_FRAME   1
#define MESHES_PER_FRAME  2

static int chunk_coord(float w) { return (int)floorf(w / (float)CHUNK_N); }

// ---------- Edit map (open-addressing hash table) ----------

static uint32_t hash3(int x, int y, int z) {
    return (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u;
}

// Find the slot for (x, y, z) in a table of 'cap' slots: the matching slot, or the empty
// slot where it would go. Never NULL while the table has an empty slot (it always does).
static VoxelEdit *probe(VoxelEdit *table, int cap, int x, int y, int z) {
    uint32_t mask = (uint32_t)cap - 1;
    uint32_t i = hash3(x, y, z) & mask;
    for (int n = 0; n < cap; n++) {
        VoxelEdit *e = &table[i];
        if (!e->used || (e->x == x && e->y == y && e->z == z)) return e;
        i = (i + 1) & mask;                       // linear probing: try the next slot
    }
    return NULL;
}

// Double the table: every edit moves to its slot in the bigger one
static bool grow_edits(ChunkMap *chunk_map) {
    int cap = chunk_map->edit_cap * 2;
    if (cap <= 0 || cap > CHUNKMAP_EDITS_LIMIT) return false;
    VoxelEdit *bigger = calloc((size_t)cap, sizeof(VoxelEdit));
    if (!bigger) return false;
    for (int i = 0; i < chunk_map->edit_cap; i++) {
        const VoxelEdit *e = &chunk_map->edits[i];
        if (e->used) *probe(bigger, cap, e->x, e->y, e->z) = *e;
    }
    free(chunk_map->edits);
    chunk_map->edits = bigger;
    chunk_map->edit_cap = cap;
    return true;
}

// The edit for (x, y, z), or NULL. With 'create', makes room for a new one if needed
// (the returned slot is then unused until the caller fills it).
static VoxelEdit *find_edit(ChunkMap *chunk_map, int x, int y, int z, bool create) {
    if (!chunk_map->edits) return NULL;
    VoxelEdit *e = probe(chunk_map->edits, chunk_map->edit_cap, x, y, z);
    if (e && e->used) return e;
    if (!create) return NULL;
    if (chunk_map->edit_count >= chunk_map->edit_cap / 4 * 3) {   // keep the table under 75% full
        if (!grow_edits(chunk_map)) return NULL;
        e = probe(chunk_map->edits, chunk_map->edit_cap, x, y, z);
    }
    return e;
}

// Takes (x, y, z) out of the table. Later slots of its probe run move back to fill the
// gap, so lookups still find them (backward-shift deletion).
static void remove_edit(ChunkMap *chunk_map, int x, int y, int z) {
    VoxelEdit *e = find_edit(chunk_map, x, y, z, false);
    if (!e) return;
    uint32_t mask = (uint32_t)chunk_map->edit_cap - 1;
    uint32_t i = (uint32_t)(e - chunk_map->edits), j = i;
    chunk_map->edits[i].used = false;
    chunk_map->edit_count--;
    for (;;) {
        j = (j + 1) & mask;
        VoxelEdit *n = &chunk_map->edits[j];
        if (!n->used) break;
        uint32_t home = hash3(n->x, n->y, n->z) & mask;
        bool stays = i <= j ? (i < home && home <= j) : (i < home || home <= j);
        if (stays) continue;
        chunk_map->edits[i] = *n;
        n->used = false;
        i = j;
    }
}

// ---------- Setup ----------

static int by_distance(const void *a, const void *b) {
    const int *p = a, *q = b;
    int dp = p[0]*p[0] + p[1]*p[1] + p[2]*p[2], dq = q[0]*q[0] + q[1]*q[1] + q[2]*q[2];
    if (dp != dq) return dp < dq ? -1 : 1;
    for (int i = 0; i < 3; i++) if (p[i] != q[i]) return p[i] < q[i] ? -1 : 1;   // same distance: a fixed order
    return 0;
}

static bool lookup_rebuild(ChunkMap *chunk_map);

void ChunkMap_SetBall(ChunkMap *chunk_map, int radius) {
    free(chunk_map->ball_order);
    chunk_map->ball_order = NULL;
    chunk_map->ball_count = 0;
    chunk_map->ball = false;
    if (radius <= 0) return;
    int side = 2 * radius + 1;
    int *list = malloc((size_t)side * side * side * 3 * sizeof(int));
    if (!list) { Log_Error("Out of memory for the chunk ball"); return; }
    int n = 0;
    for (int dz = -radius; dz <= radius; dz++)
    for (int dy = -radius; dy <= radius; dy++)
    for (int dx = -radius; dx <= radius; dx++)
        if (dx*dx + dy*dy + dz*dz <= radius*radius) { list[n*3] = dx; list[n*3+1] = dy; list[n*3+2] = dz; n++; }
    qsort(list, (size_t)n, 3 * sizeof(int), by_distance);
    chunk_map->ball_order = list;
    chunk_map->ball_count = n;
    chunk_map->ball_radius = radius;
    chunk_map->ball = true;
}

void ChunkMap_Init(ChunkMap *chunk_map, DensityFn fn, ChunkFillFn fill, void *user,
                   int radius, int vradius, int min_cy, int max_cy) {
    *chunk_map = (ChunkMap){ 0 };
    chunk_map->xf = chunk_map->inv = MatrixIdentity();
    chunk_map->fn = fn;
    chunk_map->fill = fill;
    chunk_map->user = user;
    chunk_map->radius = radius;
    chunk_map->vradius = vradius < 0 ? 0 : vradius;
    chunk_map->min_cy = min_cy;
    chunk_map->max_cy = max_cy < min_cy ? min_cy : max_cy;
    chunk_map->limit = CHUNKMAP_MAX;
    lookup_rebuild(chunk_map);                      // makes the (empty) table
    chunk_map->edits = calloc(CHUNKMAP_EDITS_START, sizeof(VoxelEdit));   // calloc: every slot starts unused
    chunk_map->edit_cap = chunk_map->edits ? CHUNKMAP_EDITS_START : 0;
    if (!chunk_map->edits) Log_Error("Could not allocate the edit map");
}

// ---------- Finding a loaded chunk ----------
// Collision asks "which chunk holds this point?" thousands of times a frame, so loaded chunks
// are kept in a small hash table keyed by their coordinates, plus the last answer.

static uint32_t chunk_hash(int cx, int cy, int cz, int cap) {
    return ((uint32_t)cx * 73856093u ^ (uint32_t)cy * 19349663u ^ (uint32_t)cz * 83492791u) & (uint32_t)(cap - 1);
}

static void lookup_insert(ChunkMap *chunk_map, Chunk *c) {
    uint32_t mask = (uint32_t)chunk_map->lookup_cap - 1;
    uint32_t i = chunk_hash(c->cx, c->cy, c->cz, chunk_map->lookup_cap);
    while (chunk_map->lookup[i]) i = (i + 1) & mask;   // linear probing
    chunk_map->lookup[i] = c;
}

// After unloading, rebuild the table (removing from an open-addressing table is fiddly;
// rebuilding is quick, and unloads are rare). Also grows it, so it is never over half full.
static bool lookup_rebuild(ChunkMap *chunk_map) {
    int cap = chunk_map->lookup_cap ? chunk_map->lookup_cap : 1024;
    while (cap < chunk_map->count * 2 + 2) cap *= 2;
    if (cap != chunk_map->lookup_cap) {
        Chunk **bigger = calloc((size_t)cap, sizeof *bigger);
        if (!bigger) return false;
        free(chunk_map->lookup);
        chunk_map->lookup = bigger;
        chunk_map->lookup_cap = cap;
    } else {
        memset(chunk_map->lookup, 0, (size_t)cap * sizeof *chunk_map->lookup);
    }
    for (int i = 0; i < chunk_map->count; i++) lookup_insert(chunk_map, chunk_map->slots[i]);
    chunk_map->last = NULL;
    return true;
}

// Adds a chunk to the map. False if there is no memory (the caller keeps the chunk).
static bool map_add(ChunkMap *chunk_map, Chunk *c) {
    if (chunk_map->count >= chunk_map->slot_cap) {
        int cap = chunk_map->slot_cap ? chunk_map->slot_cap * 2 : 256;
        Chunk **bigger = realloc(chunk_map->slots, (size_t)cap * sizeof *bigger);
        if (!bigger) return false;
        chunk_map->slots = bigger;
        chunk_map->slot_cap = cap;
    }
    chunk_map->slots[chunk_map->count++] = c;
    if (chunk_map->count * 2 > chunk_map->lookup_cap) {
        if (lookup_rebuild(chunk_map)) return true;
        chunk_map->count--;
        return false;
    }
    lookup_insert(chunk_map, c);
    return true;
}

Chunk *ChunkMap_Get(ChunkMap *chunk_map, int cx, int cy, int cz) {
    Chunk *c = chunk_map->last;
    if (c && c->cx == cx && c->cy == cy && c->cz == cz) return c;
    if (!chunk_map->lookup_cap) return NULL;
    uint32_t mask = (uint32_t)chunk_map->lookup_cap - 1;
    for (uint32_t i = chunk_hash(cx, cy, cz, chunk_map->lookup_cap); (c = chunk_map->lookup[i]) != NULL; i = (i + 1) & mask) {
        if (c->cx == cx && c->cy == cy && c->cz == cz) { chunk_map->last = c; return c; }
    }
    return NULL;
}

const Chunk *ChunkMap_Find(const ChunkMap *chunk_map, int cx, int cy, int cz) {
    if (!chunk_map->lookup_cap) return NULL;
    uint32_t mask = (uint32_t)chunk_map->lookup_cap - 1;
    for (uint32_t i = chunk_hash(cx, cy, cz, chunk_map->lookup_cap); chunk_map->lookup[i] != NULL; i = (i + 1) & mask) {
        const Chunk *c = chunk_map->lookup[i];
        if (c->cx == cx && c->cy == cy && c->cz == cz) return c;
    }
    return NULL;
}

bool ChunkMap_Sample(ChunkMap *chunk_map, float x, float y, float z, float *out) {
    Chunk *c = ChunkMap_Get(chunk_map, chunk_coord(x), chunk_coord(y), chunk_coord(z));
    return c && Chunk_Sample(c, x, y, z, out);
}

// ---------- Voxel edits ----------

// Puts the value into every loaded chunk that holds (x, y, z): a voxel on a chunk border is
// stored in up to 8 neighbouring chunks
static void set_in_chunks(ChunkMap *chunk_map, int x, int y, int z, float density, VoxelMaterial mat) {
    int cx0 = chunk_coord((float)x), cy0 = chunk_coord((float)y), cz0 = chunk_coord((float)z);
    for (int cz = cz0 - 1; cz <= cz0; cz++)
    for (int cy = cy0 - 1; cy <= cy0; cy++)
    for (int cx = cx0 - 1; cx <= cx0; cx++) {
        Chunk *c = ChunkMap_Get(chunk_map, cx, cy, cz);
        if (c) Chunk_SetVoxel(c, x, y, z, density, mat);   // false if outside: fine
    }
}

bool ChunkMap_EditOf_(ChunkMap *chunk_map, int x, int y, int z, float *density, VoxelMaterial *mat) {
    const VoxelEdit *e = find_edit(chunk_map, x, y, z, false);
    if (!e) return false;
    *density = e->density;
    *mat = e->material;
    return true;
}

void ChunkMap_ClearVoxel_(ChunkMap *chunk_map, int x, int y, int z) {
    remove_edit(chunk_map, x, y, z);
    VoxelMaterial mat = 0;
    float d = Voxel_ClampDensity(chunk_map->fn((float)x, (float)y, (float)z, chunk_map->user, &mat));
    set_in_chunks(chunk_map, x, y, z, d, mat);
}

bool ChunkMap_SetVoxel(ChunkMap *chunk_map, int x, int y, int z, float density, VoxelMaterial mat) {
    density = Voxel_ClampDensity(density);
    if (chunk_map->recording) ChunkMap_Note_(chunk_map, x, y, z);

    VoxelEdit *e = find_edit(chunk_map, x, y, z, true);
    if (!e) {
        Log_Error("Edit map full: voxel (%d, %d, %d) not changed", x, y, z);
        return false;
    }
    if (!e->used) { e->used = true; e->x = x; e->y = y; e->z = z; chunk_map->edit_count++; }
    e->density  = density;
    e->material = mat;
    set_in_chunks(chunk_map, x, y, z, density, mat);
    return true;
}

void ChunkMap_GetVoxel(ChunkMap *chunk_map, int x, int y, int z, float *density, VoxelMaterial *mat) {
    float d; VoxelMaterial v = 0;

    const VoxelEdit *e = find_edit(chunk_map, x, y, z, false);
    if (e) {
        d = e->density; v = e->material;                     // 1. a player changed it
    } else {
        Chunk *c = ChunkMap_Get(chunk_map, chunk_coord((float)x), chunk_coord((float)y), chunk_coord((float)z));
        if (!c || !Chunk_GetVoxel(c, x, y, z, &d, &v)) {
            d = Voxel_ClampDensity(chunk_map->fn((float)x, (float)y, (float)z, chunk_map->user, &v));  // 3. generator
        }                                                    // 2. otherwise the loaded chunk
    }
    if (density) *density = d;
    if (mat)     *mat     = v;
}

int ChunkMap_EditCount(const ChunkMap *chunk_map)    { return chunk_map->edit_count; }
int ChunkMap_EditCapacity(const ChunkMap *chunk_map) { return chunk_map->edits ? chunk_map->edit_cap : 0; }

bool ChunkMap_EditAt(const ChunkMap *chunk_map, int slot, VoxelEdit *out) {
    if (!chunk_map->edits || slot < 0 || slot >= chunk_map->edit_cap || !chunk_map->edits[slot].used) return false;
    *out = chunk_map->edits[slot];
    return true;
}

// ---------- Streaming ----------

void ChunkMap_SetLod(ChunkMap *chunk_map, int lod1, int lod2, int lod3) {
    chunk_map->lod_from[0] = lod1 < 0 ? 0 : lod1;
    chunk_map->lod_from[1] = lod2 < 0 ? 0 : lod2;
    chunk_map->lod_from[2] = lod3 < 0 ? 0 : lod3;
}

// The level a chunk wants, by its distance in chunks. 'slack' widens the thresholds, so a chunk
// standing on a border does not change back and forth as the player takes a step.
static int lod_at(const ChunkMap *chunk_map, float dist, float slack) {
    int lod = 0;
    for (int k = 0; k < 3; k++) if (chunk_map->lod_from[k] > 0 && dist + slack >= (float)chunk_map->lod_from[k]) lod = k + 1;
    return lod;
}

// Sets the chunk's level for a player at chunk (pcx, pcy, pcz) and marks it dirty if that changed it.
// A new chunk takes its level at once, so it is meshed only once.
static void update_lod(const ChunkMap *chunk_map, Chunk *c, int pcx, int pcy, int pcz, bool is_new) {
    if (!chunk_map->lod_from[0] && !chunk_map->lod_from[1] && !chunk_map->lod_from[2]) {
        if (c->lod) { c->lod = 0; c->dirty = true; }
        return;
    }
    float ex = (float)(c->cx - pcx), ey = (float)(c->cy - pcy), ez = (float)(c->cz - pcz);
    float d = sqrtf(ex*ex + ey*ey + ez*ez);
    int lod = c->lod;
    if (is_new) lod = lod_at(chunk_map, d, 0.0f);
    else {
        int coarser = lod_at(chunk_map, d, -0.5f), finer = lod_at(chunk_map, d, 0.5f);
        if (lod > finer) lod = finer;
        else if (lod < coarser) lod = coarser;
    }
    if (lod != c->lod) { c->lod = lod; c->dirty = true; }
}

void ChunkMap_SetLimit(ChunkMap *chunk_map, int chunks) { chunk_map->limit = chunks < 1 ? 1 : chunks; }

// Background work. A job either fills a new chunk (the job owns it until it is done, so a chunk
// that is still filling is not in the map and nothing can read half-made data) or meshes a copy
// of a chunk's voxels. Finished jobs are collected by ChunkMap_Update on the main thread, which
// alone touches the map and the graphics card.
typedef struct {
    atomic_int  done;
    bool        fill;            // else: mesh
    int         cx, cy, cz;
    Chunk      *chunk;           // fill: the new chunk. mesh: a copy of the chunk's voxels
    ChunkMesh  *mesh;            // mesh: the result
    DensityFn   fn;
    ChunkFillFn fill_fn;
    void       *user;
} ChunkJob;

#define MAX_JOBS 64

struct ChunkJobs {
    ChunkJob  *list[MAX_JOBS];
    int        count;
    JobCounter counter;          // every job in the list, for waiting at the end
};

static void run_job(void *data) {
    ChunkJob *j = data;
    if (j->fill) {
        Chunk_Init(j->chunk, j->cx, j->cy, j->cz);
        if (j->fill_fn) Chunk_FillWith(j->chunk, j->fill_fn, j->user);
        else            Chunk_Fill(j->chunk, j->fn, j->user);
    } else {
        j->mesh = Chunk_BuildMesh(j->chunk);
    }
    atomic_store_explicit(&j->done, 1, memory_order_release);
}

void ChunkMap_SetTransform(ChunkMap *m, Matrix t) {
    m->xf = t;
    m->inv = MatrixInvert(t);
    const float *a = (const float *)&t, *b = (const float *)&(Matrix){ 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
    m->moved = false;
    for (int i = 0; i < 16; i++) if (fabsf(a[i] - b[i]) > 1e-6f) m->moved = true;
}

Vector3 ChunkMap_ToGrid(const ChunkMap *m, Vector3 p)   { return m->moved ? Vector3Transform(p, m->inv) : p; }
Vector3 ChunkMap_ToWorld(const ChunkMap *m, Vector3 p)  { return m->moved ? Vector3Transform(p, m->xf) : p; }
static Vector3 rotate_by(Matrix t, Vector3 d) { return (Vector3){ t.m0 * d.x + t.m4 * d.y + t.m8 * d.z, t.m1 * d.x + t.m5 * d.y + t.m9 * d.z, t.m2 * d.x + t.m6 * d.y + t.m10 * d.z }; }
Vector3 ChunkMap_DirToGrid(const ChunkMap *m, Vector3 d)  { return m->moved ? rotate_by(m->inv, d) : d; }
Vector3 ChunkMap_DirToWorld(const ChunkMap *m, Vector3 d) { return m->moved ? rotate_by(m->xf, d) : d; }

// ---------- Cave light ----------

static bool voxel_is_air(const Chunk *c, int i) { return c->density[i] <= 0.0f; }

// Works out a chunk's sky light from its voxels and the shared border samples of the chunks around it
static void relight(ChunkMap *m, Chunk *c) {
    enum { S = CHUNK_S, N = S * S * S };
    static int queue[N * 12];
    int head = 0, tail = 0;
    unsigned char before[N];
    memcpy(before, c->sky, N);
    unsigned char *L = c->sky;
    memset(L, 0, N);
    const Chunk *up = ChunkMap_Find(m, c->cx, c->cy + 1, c->cz), *down = ChunkMap_Find(m, c->cx, c->cy - 1, c->cz);
    const Chunk *xm = ChunkMap_Find(m, c->cx - 1, c->cy, c->cz), *xp = ChunkMap_Find(m, c->cx + 1, c->cy, c->cz);
    const Chunk *zm = ChunkMap_Find(m, c->cx, c->cy, c->cz - 1), *zp = ChunkMap_Find(m, c->cx, c->cy, c->cz + 1);
    #define SEED(i, v) do { int s_ = (v); if (voxel_is_air(c, (i)) && s_ > L[(i)]) { L[(i)] = (unsigned char)s_; if (tail < N * 12) queue[tail++] = (i); } } while (0)
    for (int a = 0; a < S; a++) for (int b = 0; b < S; b++) {
        int top = CHUNK_N;
        SEED(a + S * (top + S * b), up ? (up->sky_valid ? up->sky[a + S * (0 + S * b)] : 15) : 15);     // open sky above (or not loaded yet)
        if (down && down->sky_valid) SEED(a + S * (0 + S * b), down->sky[a + S * (top + S * b)]);
        if (xm && xm->sky_valid) SEED(0 + S * (a + S * b), xm->sky[top + S * (a + S * b)]);
        if (xp && xp->sky_valid) SEED(top + S * (a + S * b), xp->sky[0 + S * (a + S * b)]);
        if (zm && zm->sky_valid) SEED(b + S * (a + S * 0), zm->sky[b + S * (a + S * top)]);
        if (zp && zp->sky_valid) SEED(b + S * (a + S * top), zp->sky[b + S * (a + S * 0)]);
    }
    #undef SEED
    while (head < tail) {
        int i = queue[head++], x = i % S, y = (i / S) % S, z = i / (S * S), l = L[i];
        if (l <= 1 && !(l == 15)) continue;
        static const int D[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
        for (int d = 0; d < 6; d++) {
            int nx = x + D[d][0], ny = y + D[d][1], nz = z + D[d][2];
            if (nx < 0 || ny < 0 || nz < 0 || nx >= S || ny >= S || nz >= S) continue;
            int j = nx + S * (ny + S * nz);
            if (!voxel_is_air(c, j)) continue;
            int nl = (d == 3 && l == 15) ? 15 : l - 1;               // straight down, sky light does not fade
            if (nl > L[j]) { L[j] = (unsigned char)nl; if (tail < N * 12) queue[tail++] = j; }
        }
    }
    c->sky_valid = true;
    c->light_dirty = false;
    // A shared border sample that now differs from the neighbour's: that chunk must catch up
    const Chunk *nb[6] = { xm, xp, down, up, zm, zp };
    for (int f = 0; f < 6; f++) {
        Chunk *n = (Chunk *)nb[f];
        if (!n || !n->sky_valid) continue;
        bool differs = false;
        for (int a = 0; a < S && !differs; a++) for (int b = 0; b < S && !differs; b++) {
            int mine, theirs, top = CHUNK_N;
            switch (f) {
            case 0: mine = L[0 + S * (a + S * b)];   theirs = n->sky[top + S * (a + S * b)]; break;
            case 1: mine = L[top + S * (a + S * b)]; theirs = n->sky[0 + S * (a + S * b)]; break;
            case 2: mine = L[a + S * (0 + S * b)];   theirs = n->sky[a + S * (top + S * b)]; break;
            case 3: mine = L[a + S * (top + S * b)]; theirs = n->sky[a + S * (0 + S * b)]; break;
            case 4: mine = L[b + S * (a + S * 0)];   theirs = n->sky[b + S * (a + S * top)]; break;
            default: mine = L[b + S * (a + S * top)]; theirs = n->sky[b + S * (a + S * 0)]; break;
            }
            differs = mine != theirs;
        }
        if (differs) { n->light_dirty = true; n->dirty = true; }
    }
    if (memcmp(before, c->sky, N) != 0) c->dirty = true;
}

void ChunkMap_SetCaveLight(ChunkMap *m, bool on) {
    if (m->cave_light == on) return;
    m->cave_light = on;
    for (int i = 0; i < m->count; i++) {
        Chunk *c = m->slots[i];
        c->light_dirty = on;
        if (!on) c->sky_valid = false;
        c->dirty = true;
    }
}

void ChunkMap_SetMeshing(ChunkMap *chunk_map, bool on) { chunk_map->no_mesh = !on; }

void ChunkMap_SetBackground(ChunkMap *chunk_map, bool on) {
    if (on && !chunk_map->jobs) {
        chunk_map->jobs = calloc(1, sizeof *chunk_map->jobs);
        if (!chunk_map->jobs) Log_Error("Out of memory for background chunk building");
        else Voxel_PrepareMeshing();       // the mesher's tables, made here, on the main thread
    } else if (!on && chunk_map->jobs) {
        struct ChunkJobs *jobs = chunk_map->jobs;
        Jobs_Wait(&jobs->counter);
        for (int i = 0; i < jobs->count; i++) {
            ChunkJob *j = jobs->list[i];
            if (j->fill) { Chunk_Free(j->chunk); }
            free(j->chunk);
            ChunkMesh_Free(j->mesh);
            free(j);
        }
        free(jobs);
        chunk_map->jobs = NULL;
    }
}

int ChunkMap_PendingJobs(const ChunkMap *chunk_map) { return chunk_map->jobs ? chunk_map->jobs->count : 0; }

static bool job_for(const ChunkMap *chunk_map, bool fill, int cx, int cy, int cz) {
    const struct ChunkJobs *jobs = chunk_map->jobs;
    if (!jobs) return false;
    for (int i = 0; i < jobs->count; i++) {
        const ChunkJob *j = jobs->list[i];
        if (j->fill == fill && j->cx == cx && j->cy == cy && j->cz == cz) return true;
    }
    return false;
}

static int jobs_of_kind(const ChunkMap *chunk_map, bool fill) {
    int n = 0;
    if (chunk_map->jobs) for (int i = 0; i < chunk_map->jobs->count; i++) n += chunk_map->jobs->list[i]->fill == fill;
    return n;
}

static void start_job(ChunkMap *chunk_map, ChunkJob *j) {
    struct ChunkJobs *jobs = chunk_map->jobs;
    jobs->list[jobs->count++] = j;
    Jobs_Run(run_job, j, &jobs->counter);
}

// Puts every player edit that lands in the chunk into it. Order doesn't matter: the map holds only
// the latest value per voxel. Looking up each of the chunk's 17^3 voxels costs the same however big
// the edit map grows (scanning the table would not).
static void apply_edits(ChunkMap *chunk_map, Chunk *c) {
    if (chunk_map->edit_count <= 0) return;
    int ox = c->cx * CHUNK_N, oy = c->cy * CHUNK_N, oz = c->cz * CHUNK_N;
    for (int z = 0; z < CHUNK_S; z++)
    for (int y = 0; y < CHUNK_S; y++)
    for (int x = 0; x < CHUNK_S; x++) {
        const VoxelEdit *e = find_edit(chunk_map, ox + x, oy + y, oz + z, false);
        if (e) Chunk_SetVoxel(c, e->x, e->y, e->z, e->density, e->material);
    }
}

// A filled chunk joins the map. False if it could not (the caller frees it).
static bool adopt(ChunkMap *chunk_map, Chunk *c, int pcx, int pcy, int pcz) {
    apply_edits(chunk_map, c);
    update_lod(chunk_map, c, pcx, pcy, pcz, true);
    c->dirty = true;
    c->light_dirty = chunk_map->cave_light;
    if (!map_add(chunk_map, c)) return false;
    if (chunk_map->cave_light) {                            // the chunks around now have a neighbour to take light from
        static const int D[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
        for (int d = 0; d < 6; d++) {
            Chunk *n = (Chunk *)ChunkMap_Find(chunk_map, c->cx + D[d][0], c->cy + D[d][1], c->cz + D[d][2]);
            if (n) { n->light_dirty = true; n->dirty = true; }
        }
    }
    return true;
}

// Is this chunk position inside what the player at (pcx, pcy, pcz) loads?
static bool wanted(const ChunkMap *chunk_map, int pcx, int pcy, int pcz, int cx, int cy, int cz) {
    int ex = cx - pcx, ey = cy - pcy, ez = cz - pcz;
    if (cy < chunk_map->min_cy || cy > chunk_map->max_cy) return false;
    if (chunk_map->ball) return ex*ex + ey*ey + ez*ez <= chunk_map->ball_radius * chunk_map->ball_radius;
    return ex*ex + ez*ez <= chunk_map->radius * chunk_map->radius && abs(ey) <= chunk_map->vradius;
}

// The nearest chunk that should be loaded and is neither loaded nor being filled. False if none.
static bool pick_missing(ChunkMap *chunk_map, int pcx, int pcy, int pcz, int *ox, int *oy, int *oz) {
    int r = chunk_map->radius, vr = chunk_map->vradius;
    if (chunk_map->ball) {
        // The first offset (nearest first) whose chunk is not loaded yet and lies in the world's height
        for (int i = 0; i < chunk_map->ball_count; i++) {
            const int *o = &chunk_map->ball_order[i * 3];
            int cy = pcy + o[1];
            if (cy < chunk_map->min_cy || cy > chunk_map->max_cy) continue;
            if (ChunkMap_Get(chunk_map, pcx + o[0], cy, pcz + o[2]) || job_for(chunk_map, true, pcx + o[0], cy, pcz + o[2])) continue;
            *ox = pcx + o[0]; *oy = cy; *oz = pcz + o[2];
            return true;
        }
        return false;
    }
    int cy0 = pcy - vr < chunk_map->min_cy ? chunk_map->min_cy : pcy - vr;
    int cy1 = pcy + vr > chunk_map->max_cy ? chunk_map->max_cy : pcy + vr;
    int bestd = 1 << 30;
    bool found = false;
    for (int dz = -r; dz <= r; dz++)
    for (int dx = -r; dx <= r; dx++) {
        int flat = dx * dx + dz * dz;
        if (flat > r * r || flat >= bestd) continue;       // round view, nearest first
        for (int cy = cy0; cy <= cy1; cy++) {
            int dy = cy - pcy;
            int d = flat + dy * dy;
            if (d >= bestd || ChunkMap_Get(chunk_map, pcx + dx, cy, pcz + dz) || job_for(chunk_map, true, pcx + dx, cy, pcz + dz)) continue;
            *ox = pcx + dx; *oy = cy; *oz = pcz + dz; bestd = d; found = true;
        }
    }
    return found;
}

// Collects finished jobs: new chunks join the map (if they are still wanted), meshes go to the card.
#define UPLOADS_PER_FRAME 4
static void collect_jobs(ChunkMap *chunk_map, int pcx, int pcy, int pcz) {
    struct ChunkJobs *jobs = chunk_map->jobs;
    int uploads = 0;
    for (int i = 0; i < jobs->count; ) {
        ChunkJob *j = jobs->list[i];
        if (!atomic_load_explicit(&j->done, memory_order_acquire) || (!j->fill && uploads >= UPLOADS_PER_FRAME)) { i++; continue; }
        if (j->fill) {
            bool kept = false;
            if (wanted(chunk_map, pcx, pcy, pcz, j->cx, j->cy, j->cz) && chunk_map->count < chunk_map->limit &&
                !ChunkMap_Get(chunk_map, j->cx, j->cy, j->cz))
                kept = adopt(chunk_map, j->chunk, pcx, pcy, pcz);
            if (!kept) { Chunk_Free(j->chunk); free(j->chunk); }
        } else {
            Chunk *c = ChunkMap_Get(chunk_map, j->cx, j->cy, j->cz);
            if (c) { if (chunk_map->no_mesh) Chunk_ApplyCollision(c, j->mesh); else Chunk_ApplyMesh(c, j->mesh); uploads++; }
            else   ChunkMesh_Free(j->mesh);
            free(j->chunk);                                  // the copy of the voxels
        }
        free(j);
        jobs->list[i] = jobs->list[--jobs->count];
    }
    // Jobs_Wait is for the end: the counter only has to be right then
}

void ChunkMap_Update(ChunkMap *chunk_map, float px, float py, float pz) {
    int pcx = chunk_coord(px), pcy = chunk_coord(py), pcz = chunk_coord(pz);
    int r = chunk_map->radius, vr = chunk_map->vradius;
    struct ChunkJobs *jobs = chunk_map->jobs;

    if (jobs) collect_jobs(chunk_map, pcx, pcy, pcz);

    // 1. Unload far chunks (one more than the load radius, so the border doesn't flicker).
    //    Edits live in the edit map, so edited chunks can unload too: they get them back on reload.
    bool unloaded = false;
    for (int i = 0; i < chunk_map->count; ) {
        Chunk *c = chunk_map->slots[i];
        int ex = c->cx - pcx, ey = c->cy - pcy, ez = c->cz - pcz;
        bool far = chunk_map->ball ? ex*ex + ey*ey + ez*ez > (chunk_map->ball_radius + 1) * (chunk_map->ball_radius + 1)
                                   : abs(ex) > r + 1 || abs(ez) > r + 1 || abs(ey) > vr + 1;
        if (far) {
            Chunk_Free(c);
            free(c);
            chunk_map->slots[i] = chunk_map->slots[--chunk_map->count];   // swap in the last one, recheck slot i
            unloaded = true;
        } else {
            update_lod(chunk_map, c, pcx, pcy, pcz, false);
            i++;
        }
    }
    if (unloaded) lookup_rebuild(chunk_map);

    // 2. Load the nearest missing chunk(s)
    if (jobs) {
        int in_flight = jobs_of_kind(chunk_map, true);
        int most = 2 * (Jobs_WorkerCount() + 1);
        while (in_flight < most && jobs->count < MAX_JOBS && chunk_map->count + in_flight < chunk_map->limit) {
            int cx, cy, cz;
            if (!pick_missing(chunk_map, pcx, pcy, pcz, &cx, &cy, &cz)) break;
            ChunkJob *j = calloc(1, sizeof *j);
            Chunk *c = malloc(sizeof *c);
            if (!j || !c) { free(j); free(c); Log_Error("Out of memory loading chunk"); break; }
            j->fill = true; j->cx = cx; j->cy = cy; j->cz = cz; j->chunk = c;
            j->fn = chunk_map->fn; j->fill_fn = chunk_map->fill; j->user = chunk_map->user;
            start_job(chunk_map, j);
            in_flight++;
        }
    } else {
        for (int n = 0; n < LOADS_PER_FRAME; n++) {
            if (chunk_map->count >= chunk_map->limit) break;
            int cx, cy, cz;
            if (!pick_missing(chunk_map, pcx, pcy, pcz, &cx, &cy, &cz)) break;
            Chunk *c = malloc(sizeof(Chunk));
            if (!c) { Log_Error("Out of memory loading chunk"); break; }
            Chunk_Init(c, cx, cy, cz);
            if (chunk_map->fill) Chunk_FillWith(c, chunk_map->fill, chunk_map->user);
            else         Chunk_Fill(c, chunk_map->fn, chunk_map->user);
            if (!adopt(chunk_map, c, pcx, pcy, pcz)) { Log_Error("Out of memory loading chunk"); Chunk_Free(c); free(c); break; }
        }
    }

    // 3. Remesh the nearest dirty chunk(s)
    if (jobs) {
        int in_flight = jobs_of_kind(chunk_map, false);
        int most = 2 * (Jobs_WorkerCount() + 1);
        while (in_flight < most && jobs->count < MAX_JOBS) {
            Chunk *best = NULL;
            int bestd = 1 << 30;
            for (int i = 0; i < chunk_map->count; i++) {
                Chunk *c = chunk_map->slots[i];
                if (!c->dirty) continue;
                int dx = c->cx - pcx, dy = c->cy - pcy, dz = c->cz - pcz;
                int d = dx * dx + dy * dy + dz * dz;
                if (d < bestd && !job_for(chunk_map, false, c->cx, c->cy, c->cz)) { bestd = d; best = c; }
            }
            if (!best) break;
            if (chunk_map->cave_light && best->light_dirty) relight(chunk_map, best);
            ChunkJob *j = calloc(1, sizeof *j);
            Chunk *copy = malloc(sizeof *copy);
            if (!j || !copy) { free(j); free(copy); Log_Error("Out of memory meshing chunk"); break; }
            memcpy(copy, best, sizeof *copy);               // the voxels as they are now; its models are not used
            j->cx = best->cx; j->cy = best->cy; j->cz = best->cz; j->chunk = copy;
            best->dirty = false;                            // an edit from here on sets it again
            start_job(chunk_map, j);
            in_flight++;
        }
    } else {
        for (int n = 0; n < MESHES_PER_FRAME; n++) {
            Chunk *best = NULL;
            int bestd = 1 << 30;
            for (int i = 0; i < chunk_map->count; i++) {
                Chunk *c = chunk_map->slots[i];
                if (!c->dirty) continue;
                int dx = c->cx - pcx, dy = c->cy - pcy, dz = c->cz - pcz;
                int d = dx * dx + dy * dy + dz * dz;
                if (d < bestd) { bestd = d; best = c; }
            }
            if (!best) break;
            if (chunk_map->cave_light && best->light_dirty) relight(chunk_map, best);
            if (chunk_map->no_mesh) Chunk_RemeshCollision(best); else Chunk_Remesh(best);
        }
    }
}

// ---------- Drawing ----------

// Which chunks can the camera see? A chunk is a sphere around its centre; the view is a cone
// around the look direction, wide enough to hold the whole screen (its corners included).
// Chunks behind the camera or off to the side are skipped: about half of them, every frame.
typedef struct { Vector3 eye, fwd; float cos_half, sin_half; } ViewCone;

#define CHUNK_RADIUS (CHUNK_N * 0.8660254f)   // half the diagonal of a 16 m cube

static ViewCone MakeCone(Camera3D cam) {
    ViewCone v;
    v.eye = cam.position;
    Vector3 f = { cam.target.x - cam.position.x, cam.target.y - cam.position.y, cam.target.z - cam.position.z };
    float len = sqrtf(f.x * f.x + f.y * f.y + f.z * f.z);
    if (len < 1e-6f) len = 1.0f;
    v.fwd = (Vector3){ f.x / len, f.y / len, f.z / len };
    float aspect = GetScreenHeight() > 0 ? (float)GetScreenWidth() / (float)GetScreenHeight() : 1.0f;
    float ty = tanf(cam.fovy * 0.5f * DEG2RAD);
    float half = atanf(ty * sqrtf(1.0f + aspect * aspect));       // angle to the screen's corner
    v.cos_half = cosf(half);
    v.sin_half = sinf(half);
    return v;
}

static bool InCone(const ViewCone *v, const Chunk *c) {
    float cx = (c->cx + 0.5f) * CHUNK_N - v->eye.x;
    float cy = (c->cy + 0.5f) * CHUNK_N - v->eye.y;
    float cz = (c->cz + 0.5f) * CHUNK_N - v->eye.z;
    float along = cx * v->fwd.x + cy * v->fwd.y + cz * v->fwd.z;      // distance ahead of us
    if (along < -CHUNK_RADIUS) return false;                          // wholly behind
    float d2 = cx * cx + cy * cy + cz * cz;
    float side = sqrtf(fmaxf(d2 - along * along, 0.0f));              // distance from the view axis
    // The sphere touches the cone if its centre is within radius of the cone's edge
    return side * v->cos_half - along * v->sin_half <= CHUNK_RADIUS;
}

// The camera as the grid sees it (for culling)
static Camera3D grid_camera(const ChunkMap *m, Camera3D cam) {
    if (!m->moved) return cam;
    cam.position = Vector3Transform(cam.position, m->inv);
    cam.target = Vector3Transform(cam.target, m->inv);
    cam.up = ChunkMap_DirToGrid(m, cam.up);
    return cam;
}

void ChunkMap_Draw(ChunkMap *chunk_map, Camera3D cam) {
    Voxel_SetCamera(cam.position);
    ViewCone v = MakeCone(grid_camera(chunk_map, cam));
    chunk_map->drawn = 0;
    for (int i = 0; i < chunk_map->count; i++) {
        const Chunk *c = chunk_map->slots[i];
        if (!c->has_model || !InCone(&v, c)) continue;
        Chunk_DrawIn(c, chunk_map->xf);
        chunk_map->drawn++;
    }
}

void ChunkMap_DrawLiquids(const ChunkMap *chunk_map, Camera3D cam) {
    ViewCone v = MakeCone(grid_camera(chunk_map, cam));
    RenderState saved = Render_GetState(), see_through = saved;
    see_through.depth_write = false;              // see-through: don't hide what lies behind
    see_through.cull = RENDER_CULL_NONE;          // seen from above and from underwater alike
    Render_SetState(see_through);
    for (int i = 0; i < chunk_map->count; i++)
        if (chunk_map->slots[i]->has_liquid && InCone(&v, chunk_map->slots[i])) Chunk_DrawLiquidIn(chunk_map->slots[i], chunk_map->xf);
    Render_SetState(saved);
}

void ChunkMap_Free(ChunkMap *chunk_map) {
    ChunkMap_SetBackground(chunk_map, false);                  // waits for what is in flight
    for (int i = 0; i < chunk_map->count; i++) {
        Chunk_Free(chunk_map->slots[i]);
        free(chunk_map->slots[i]);
    }
    chunk_map->count = 0;
    free(chunk_map->slots);  chunk_map->slots = NULL;  chunk_map->slot_cap = 0;
    free(chunk_map->lookup); chunk_map->lookup = NULL; chunk_map->lookup_cap = 0;
    chunk_map->last = NULL;
    VoxelUndo_Free(ChunkMap_EndEdit(chunk_map));               // a stroke still open
    free(chunk_map->ball_order);
    chunk_map->ball_order = NULL;
    chunk_map->ball_count = 0;
    chunk_map->ball = false;
    free(chunk_map->edits);
    chunk_map->edits = NULL;
    chunk_map->edit_count = 0;
    chunk_map->edit_cap = 0;
}
