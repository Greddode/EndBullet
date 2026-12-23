#include "engine/chunkmap.h"
#include "world/chunkmap_internal.h"
#include "engine/log.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "engine/render.h"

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
    chunk_map->fn = fn;
    chunk_map->fill = fill;
    chunk_map->user = user;
    chunk_map->radius = radius;
    chunk_map->vradius = vradius < 0 ? 0 : vradius;
    chunk_map->min_cy = min_cy;
    chunk_map->max_cy = max_cy < min_cy ? min_cy : max_cy;
    chunk_map->edits = calloc(CHUNKMAP_EDITS_START, sizeof(VoxelEdit));   // calloc: every slot starts unused
    chunk_map->edit_cap = chunk_map->edits ? CHUNKMAP_EDITS_START : 0;
    if (!chunk_map->edits) Log_Error("Could not allocate the edit map");
}

// ---------- Finding a loaded chunk ----------
// Collision asks "which chunk holds this point?" thousands of times a frame, so loaded chunks
// are kept in a small hash table keyed by their coordinates, plus the last answer.

static uint32_t chunk_hash(int cx, int cy, int cz) {
    return ((uint32_t)cx * 73856093u ^ (uint32_t)cy * 19349663u ^ (uint32_t)cz * 83492791u)
           & (CHUNKMAP_LOOKUP - 1);
}

static void lookup_insert(ChunkMap *chunk_map, Chunk *c) {
    uint32_t i = chunk_hash(c->cx, c->cy, c->cz);
    while (chunk_map->lookup[i]) i = (i + 1) & (CHUNKMAP_LOOKUP - 1);   // linear probing
    chunk_map->lookup[i] = c;
}

// After unloading, rebuild the table (removing from an open-addressing table is fiddly;
// rebuilding a few hundred entries is quick, and unloads are rare)
static void lookup_rebuild(ChunkMap *chunk_map) {
    memset(chunk_map->lookup, 0, sizeof chunk_map->lookup);
    for (int i = 0; i < chunk_map->count; i++) lookup_insert(chunk_map, chunk_map->slots[i]);
    chunk_map->last = NULL;
}

Chunk *ChunkMap_Get(ChunkMap *chunk_map, int cx, int cy, int cz) {
    Chunk *c = chunk_map->last;
    if (c && c->cx == cx && c->cy == cy && c->cz == cz) return c;
    for (uint32_t i = chunk_hash(cx, cy, cz); (c = chunk_map->lookup[i]) != NULL; i = (i + 1) & (CHUNKMAP_LOOKUP - 1)) {
        if (c->cx == cx && c->cy == cy && c->cz == cz) { chunk_map->last = c; return c; }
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

void ChunkMap_Update(ChunkMap *chunk_map, float px, float py, float pz) {
    int pcx = chunk_coord(px), pcy = chunk_coord(py), pcz = chunk_coord(pz);
    int r = chunk_map->radius, vr = chunk_map->vradius;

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
            i++;
        }
    }
    if (unloaded) lookup_rebuild(chunk_map);

    // 2. Load the nearest missing chunk(s)
    int cy0 = pcy - vr < chunk_map->min_cy ? chunk_map->min_cy : pcy - vr;
    int cy1 = pcy + vr > chunk_map->max_cy ? chunk_map->max_cy : pcy + vr;
    for (int n = 0; n < LOADS_PER_FRAME; n++) {
        if (chunk_map->count >= CHUNKMAP_MAX) break;

        int bestx = 0, besty = 0, bestz = 0;
        bool found = false;
        if (chunk_map->ball) {
            // The first offset (nearest first) whose chunk is not loaded yet and lies in the world's height
            for (int i = 0; i < chunk_map->ball_count && !found; i++) {
                const int *o = &chunk_map->ball_order[i * 3];
                int cy = pcy + o[1];
                if (cy < chunk_map->min_cy || cy > chunk_map->max_cy) continue;
                if (ChunkMap_Get(chunk_map, pcx + o[0], cy, pcz + o[2])) continue;
                bestx = pcx + o[0]; besty = cy; bestz = pcz + o[2]; found = true;
            }
        } else {
            int bestd = 1 << 30;
            for (int dz = -r; dz <= r; dz++)
            for (int dx = -r; dx <= r; dx++) {
                int flat = dx * dx + dz * dz;
                if (flat > r * r || flat >= bestd) continue;       // round view, nearest first
                for (int cy = cy0; cy <= cy1; cy++) {
                    int dy = cy - pcy;
                    int d = flat + dy * dy;
                    if (d >= bestd || ChunkMap_Get(chunk_map, pcx + dx, cy, pcz + dz)) continue;
                    bestx = pcx + dx; besty = cy; bestz = pcz + dz; bestd = d; found = true;
                }
            }
        }
        if (!found) break;

        Chunk *c = malloc(sizeof(Chunk));
        if (!c) { Log_Error("Out of memory loading chunk"); break; }
        Chunk_Init(c, bestx, besty, bestz);
        if (chunk_map->fill) Chunk_FillWith(c, chunk_map->fill, chunk_map->user);
        else         Chunk_Fill(c, chunk_map->fn, chunk_map->user);

        // Apply every player edit that lands in this chunk. Order doesn't matter: the map
        // holds only the latest value per voxel. Looking up each of the chunk's 17^3 voxels
        // costs the same however big the edit map grows (scanning the table would not).
        if (chunk_map->edit_count > 0) {
            int ox = bestx * CHUNK_N, oy = besty * CHUNK_N, oz = bestz * CHUNK_N;
            for (int z = 0; z < CHUNK_S; z++)
            for (int y = 0; y < CHUNK_S; y++)
            for (int x = 0; x < CHUNK_S; x++) {
                const VoxelEdit *e = find_edit(chunk_map, ox + x, oy + y, oz + z, false);
                if (e) Chunk_SetVoxel(c, e->x, e->y, e->z, e->density, e->material);
            }
        }

        c->dirty = true;
        chunk_map->slots[chunk_map->count++] = c;
        lookup_insert(chunk_map, c);
    }

    // 3. Remesh the nearest dirty chunk(s)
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
        Chunk_Remesh(best);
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

void ChunkMap_Draw(ChunkMap *chunk_map, Camera3D cam) {
    Voxel_SetCamera(cam.position);
    ViewCone v = MakeCone(cam);
    chunk_map->drawn = 0;
    for (int i = 0; i < chunk_map->count; i++) {
        const Chunk *c = chunk_map->slots[i];
        if (!c->has_model || !InCone(&v, c)) continue;
        Chunk_Draw(c);
        chunk_map->drawn++;
    }
}

void ChunkMap_DrawLiquids(const ChunkMap *chunk_map, Camera3D cam) {
    ViewCone v = MakeCone(cam);
    RenderState saved = Render_GetState(), see_through = saved;
    see_through.depth_write = false;              // see-through: don't hide what lies behind
    see_through.cull = RENDER_CULL_NONE;          // seen from above and from underwater alike
    Render_SetState(see_through);
    for (int i = 0; i < chunk_map->count; i++)
        if (chunk_map->slots[i]->has_liquid && InCone(&v, chunk_map->slots[i])) Chunk_DrawLiquid(chunk_map->slots[i]);
    Render_SetState(saved);
}

void ChunkMap_Free(ChunkMap *chunk_map) {
    for (int i = 0; i < chunk_map->count; i++) {
        Chunk_Free(chunk_map->slots[i]);
        free(chunk_map->slots[i]);
    }
    chunk_map->count = 0;
    memset(chunk_map->lookup, 0, sizeof chunk_map->lookup);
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
