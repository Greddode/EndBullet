// Terrain streaming: a world of regions, each a Terrain of its own, kept in memory around a point.
// See the "Streaming" section of engine/terrain.h for the model. The Terrain functions in terrain.c
// hand over to the ts_* functions here when their terrain is a world.
#include "world/terrain_internal.h"
#include "engine/jobs.h"
#include "engine/log.h"
#include "engine/savefile.h"
#include "engine/vfs.h"
#include <raymath.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FAR_STEP_M     16.0f      // metres between the far mesh's samples
#define PATH_CAP       1100
#define NAME_CAP       300
#define DIR_CAP        (PATH_CAP + NAME_CAP + 8)       // a path plus a folder name
#define FILE_CAP       (DIR_CAP + 64)                  // a folder plus a file name
#define MAX_INFLIGHT   2          // region reads running at once
#define FAR_MAGIC      0x52464245u   // "EBFR"

// One region's read, on a worker (or at once on the calling thread when Jobs_Init was not called)
typedef struct {
    atomic_int done;
    Terrain   *result;
    bool       exists;            // false: make a flat one
    int        cells;
    float      spacing;
    char       path[FILE_CAP];
} LoadJob;

typedef struct {
    Terrain *t;                   // in memory, or NULL
    LoadJob *job;                 // being read
    bool     on_disk;             // has a file
    bool     failed;              // the file would not read
    bool     in_edit;             // part of the current Terrain_BeginEdit .. EndEdit
    bool     dirty_before;
    bool     far_stale;           // its far samples are out of date
    bool     complete;            // all its tiles were drawn last frame
} Region;

struct StreamWorld {
    Terrain *self;
    int      N, rc;               // regions per side, cells per region side
    float    spacing, rsize;      // rsize = metres per region side
    Region  *reg;
    char     index_path[PATH_CAP];
    char     dir[DIR_CAP];        // its region folder, with the trailing slash
    char     base_dir[DIR_CAP];  // another folder to look in for regions this one has no file for
    // settings
    int      radius, installs, tile_builds;
    bool     far_on;
    TerrainQueryMode mode;
    // the window
    bool     manual, have_focus;
    int      cx, cz;
    JobCounter inflight;
    // editing
    bool     editing, no_undo;
    float   *snap;                // a smoothing brush reads the heights from before it: world samples snap_x0.., snap_w wide
    int      snap_x0, snap_z0, snap_w, snap_d;
    // the far mesh
    int      far_fs, far_per, far_n;      // samples per far step, far cells per region side, far samples per side
    float   *far_h;
    TerrainWeights *far_c;
    Mesh    *far_mesh;                    // per region
    uint8_t *far_state;                   // 0 none, 1 built, 2 stale
    bool     far_dirty;                   // the far data differs from the file
    int      pending_tiles;
    Terrain **trash;                      // regions let go, whose meshes are freed a few tiles a frame
    int      trash_n, trash_cap;
};

static int imin_(int a, int b) { return a < b ? a : b; }
static int imax_(int a, int b) { return a > b ? a : b; }
static int clampi_(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// ---------- Making and freeing ----------

static bool valid_shape(int regions, int rc, float spacing) {
    return regions >= 1 && regions <= TERRAIN_MAX_REGIONS && rc >= TERRAIN_MIN_CELLS && rc <= TERRAIN_MAX_CELLS &&
           rc % TERRAIN_TILE == 0 && spacing > 0.05f && spacing <= 1e4f;
}

static Terrain *make_world(int regions, int rc, float spacing) {
    if (!valid_shape(regions, rc, spacing)) { Log_Error("Terrain: a world of %d x %d regions of %d cells at %g m is not allowed", regions, regions, rc, spacing); return NULL; }
    Terrain *terrain = terrain_new_shell(regions * rc, spacing);
    StreamWorld *sw = calloc(1, sizeof *sw);
    if (!terrain || !sw) { Terrain_Free(terrain); free(sw); return NULL; }
    sw->self = terrain;
    sw->N = regions; sw->rc = rc; sw->spacing = spacing; sw->rsize = rc * spacing;
    sw->reg = calloc((size_t)regions * regions, sizeof *sw->reg);
    sw->radius = 1; sw->installs = 1; sw->tile_builds = 8; sw->far_on = true; sw->mode = TERRAIN_QUERY_SKIP;
    sw->cx = sw->cz = -1;
    sw->far_fs = 16;
    int want = (int)(FAR_STEP_M / spacing + 0.5f);
    while (sw->far_fs > want && sw->far_fs > 1) sw->far_fs /= 2;
    while (sw->far_fs > 1 && rc % sw->far_fs) sw->far_fs /= 2;
    sw->far_per = rc / sw->far_fs;
    sw->far_n = regions * sw->far_per + 1;
    size_t fc = (size_t)sw->far_n * sw->far_n;
    sw->far_h = calloc(fc, sizeof *sw->far_h);
    sw->far_c = malloc(fc * sizeof *sw->far_c);
    sw->far_mesh = calloc((size_t)regions * regions, sizeof *sw->far_mesh);
    sw->far_state = calloc((size_t)regions * regions, 1);
    if (!sw->reg || !sw->far_h || !sw->far_c || !sw->far_mesh || !sw->far_state) {
        terrain->sw = sw; ts_free(terrain);
        return NULL;
    }
    for (size_t i = 0; i < fc; i++) sw->far_c[i] = TERRAIN_FIRST_LAYER;
    terrain->sw = sw;
    return terrain;
}

Terrain *Terrain_CreateWorld(int regions, int region_cells, float spacing) { return make_world(regions, region_cells, spacing); }

static void far_chunk_free(StreamWorld *sw, int i) {
    if (sw->far_mesh[i].vaoId || sw->far_mesh[i].vertices) UnloadMesh(sw->far_mesh[i]);
    memset(&sw->far_mesh[i], 0, sizeof sw->far_mesh[i]);
    sw->far_state[i] = 0;
}

// Freeing hundreds of meshes at once is a hitch: a region that leaves is kept aside until its meshes are gone
static void trash_flush(StreamWorld *sw, int tiles) {
    for (int i = 0; i < sw->trash_n; ) {
        Terrain *terrain = sw->trash[i];
        if (terrain_unload_some(terrain, tiles) == 0) {
            Terrain_Free(terrain);
            sw->trash[i] = sw->trash[--sw->trash_n];
        } else {
            tiles = 0;
            i++;
        }
    }
}

static void region_free(StreamWorld *sw, int i) {
    Region *r = &sw->reg[i];
    if (r->t) {
        if (sw->trash_n == sw->trash_cap) {
            Terrain **nt = realloc(sw->trash, (size_t)(sw->trash_cap ? sw->trash_cap * 2 : 8) * sizeof *nt);
            if (nt) { sw->trash = nt; sw->trash_cap = sw->trash_cap ? sw->trash_cap * 2 : 8; }
        }
        if (sw->trash_n < sw->trash_cap) sw->trash[sw->trash_n++] = r->t;
        else Terrain_Free(r->t);
        r->t = NULL;
    }
    r->in_edit = false;
    r->complete = false;
}

void ts_free(Terrain *terrain) {
    StreamWorld *sw = terrain->sw;
    if (sw) {
        Jobs_Wait(&sw->inflight);                  // reads still running hold pointers into us
        for (int i = 0; sw->reg && i < sw->N * sw->N; i++) {
            if (sw->reg[i].job) { Terrain_Free(sw->reg[i].job->result); free(sw->reg[i].job); }
            region_free(sw, i);
            if (sw->far_mesh) far_chunk_free(sw, i);
        }
        for (int i = 0; i < sw->trash_n; i++) Terrain_Free(sw->trash[i]);
        free(sw->trash);
        free(sw->reg); free(sw->far_h); free(sw->far_c); free(sw->far_mesh); free(sw->far_state);
        free(sw);
    }
    free(terrain);
}

// ---------- Where things are ----------

static StreamWorld *SW(const Terrain *terrain) { return terrain->sw; }
static int ridx(const StreamWorld *sw, int rx, int rz) { return rz * sw->N + rx; }
static int rcoord(const StreamWorld *sw, float v) { return clampi_((int)floorf(v / sw->rsize), 0, sw->N - 1); }
static float world_size(const StreamWorld *sw) { return sw->N * sw->rsize; }

static void region_path(const StreamWorld *sw, int rx, int rz, char *out, size_t cap) {
    snprintf(out, cap, "%sr%d_%d.terrain", sw->dir, rx, rz);
    if (sw->base_dir[0] && VirtualFiles_FileSize(out) < 0) snprintf(out, cap, "%sr%d_%d.terrain", sw->base_dir, rx, rz);
}

// ---------- Reading regions ----------

static void load_job(void *data) {
    LoadJob *j = data;
    Terrain *terrain = NULL;
    if (j->exists) {
        terrain = Terrain_Load(j->path);
        if (terrain && (terrain->cells != j->cells || fabsf(terrain->spacing - j->spacing) > 1e-4f)) {
            Log_Error("Terrain: %s is %d cells at %g m, the world's regions are %d at %g", j->path, terrain->cells, terrain->spacing, j->cells, j->spacing);
            Terrain_Free(terrain);
            terrain = NULL;
        }
    } else {
        terrain = Terrain_Create(j->cells, j->spacing);
    }
    j->result = terrain;
    atomic_store(&j->done, 1);
}

static void far_sample_region(StreamWorld *sw, int rx, int rz);
static void mark_sides(StreamWorld *sw, int rx, int rz);

static void install(StreamWorld *sw, int rx, int rz, Terrain *terrain) {
    Region *r = &sw->reg[ridx(sw, rx, rz)];
    terrain->origin_x = rx * sw->rsize; terrain->origin_z = rz * sw->rsize;
    terrain->region_x = rx; terrain->region_z = rz;
    terrain->owner = sw;
    terrain->evict_lods = true;
    terrain->version = terrain_next_version();     // ground that was not there before, for whoever looks at the newest version
    r->t = terrain;
    r->complete = false;
    if (terrain->min_h < sw->self->min_h) sw->self->min_h = terrain->min_h;
    if (terrain->max_h > sw->self->max_h) sw->self->max_h = terrain->max_h;
    far_sample_region(sw, rx, rz);
    mark_sides(sw, rx, rz);
}

static void start_load(StreamWorld *sw, int rx, int rz) {
    Region *r = &sw->reg[ridx(sw, rx, rz)];
    LoadJob *j = calloc(1, sizeof *j);
    if (!j) return;
    j->exists = r->on_disk;
    j->cells = sw->rc; j->spacing = sw->spacing;
    if (j->exists) region_path(sw, rx, rz, j->path, sizeof j->path);
    r->job = j;
    Jobs_Run(load_job, j, &sw->inflight);          // no Jobs_Init: runs now
}

// Puts finished reads in place, at most 'max' of them. Returns how many.
static int poll(StreamWorld *sw, int max) {
    int n = 0;
    for (int i = 0; i < sw->N * sw->N && n < max; i++) {
        Region *r = &sw->reg[i];
        if (!r->job || !atomic_load(&r->job->done)) continue;
        Terrain *terrain = r->job->result;
        free(r->job);
        r->job = NULL;
        if (terrain) install(sw, i % sw->N, i / sw->N, terrain);
        else r->failed = true;
        n++;
    }
    return n;
}

static bool sync_load(StreamWorld *sw, int rx, int rz) {
    Region *r = &sw->reg[ridx(sw, rx, rz)];
    if (r->t) return true;
    if (r->failed) return false;
    if (r->job) {
        while (!atomic_load(&r->job->done)) Jobs_Wait(&sw->inflight);
        Terrain *terrain = r->job->result;
        free(r->job);
        r->job = NULL;
        if (terrain) install(sw, rx, rz, terrain); else r->failed = true;
        return r->t != NULL;
    }
    LoadJob j = { .exists = r->on_disk, .cells = sw->rc, .spacing = sw->spacing };
    if (j.exists) region_path(sw, rx, rz, j.path, sizeof j.path);
    load_job(&j);
    if (!j.result) { r->failed = true; return false; }
    install(sw, rx, rz, j.result);
    return true;
}

// A region for a question: NULL where nothing is loaded (or loaded now, if the mode says so)
static Terrain *query_region(const Terrain *wt, int rx, int rz) {
    StreamWorld *sw = SW(wt);
    Region *r = &sw->reg[ridx(sw, rx, rz)];
    if (r->t) return r->t;
    if (sw->mode == TERRAIN_QUERY_LOAD && sync_load(sw, rx, rz)) return r->t;
    return NULL;
}

// A region to change: always loaded, and part of the open edit
static Terrain *edit_region(StreamWorld *sw, int rx, int rz) {
    Region *r = &sw->reg[ridx(sw, rx, rz)];
    if (!r->t && !sync_load(sw, rx, rz)) return NULL;
    if (sw->editing && !sw->no_undo && !r->in_edit) {
        r->dirty_before = r->t->dirty;
        Terrain_BeginEdit(r->t);
        r->in_edit = true;
    }
    return r->t;
}

// ---------- The window ----------

// The centre region follows the point, but only changes once it is well inside another one
static int hysteresis(const StreamWorld *sw, int cur, float v) {
    int c = rcoord(sw, v);
    if (cur < 0 || c == cur) return c < 0 ? 0 : (cur < 0 ? c : cur);
    float lo = cur * sw->rsize, hi = lo + sw->rsize, m = sw->rsize * 0.06f;
    return (v > lo - m && v < hi + m) ? cur : c;
}

static void request_window(StreamWorld *sw) {
    int inflight = 0;
    for (int i = 0; i < sw->N * sw->N; i++) if (sw->reg[i].job) inflight++;
    for (int d = 0; d <= sw->radius && inflight < MAX_INFLIGHT + sw->installs - 1; d++)
        for (int dz = -d; dz <= d; dz++)
            for (int dx = -d; dx <= d; dx++) {
                if (imax_(abs(dx), abs(dz)) != d) continue;
                int rx = sw->cx + dx, rz = sw->cz + dz;
                if (rx < 0 || rz < 0 || rx >= sw->N || rz >= sw->N) continue;
                Region *r = &sw->reg[ridx(sw, rx, rz)];
                if (r->t || r->job || r->failed || inflight >= MAX_INFLIGHT + sw->installs - 1) continue;
                start_load(sw, rx, rz);
                inflight++;
            }
}

static void drop_far(StreamWorld *sw) {
    for (int i = 0; i < sw->N * sw->N; i++) {
        Region *r = &sw->reg[i];
        if (!r->t || r->t->dirty || r->in_edit) continue;              // changed regions stay until saved
        int rx = i % sw->N, rz = i / sw->N;
        if (imax_(abs(rx - sw->cx), abs(rz - sw->cz)) <= sw->radius) continue;
        region_free(sw, i);
        mark_sides(sw, rx, rz);
    }
}

static void stream_to(StreamWorld *sw, float x, float z, int installs) {
    sw->cx = hysteresis(sw, sw->have_focus ? sw->cx : -1, x);
    sw->cz = hysteresis(sw, sw->have_focus ? sw->cz : -1, z);
    sw->have_focus = true;
    poll(sw, installs);
    request_window(sw);
    poll(sw, installs);
    drop_far(sw);
    if (!sw->manual) return;                      // Terrain_Draw frees the rest, a few at a time
    trash_flush(sw, 24);
}

void Terrain_Stream(Terrain *terrain, float x, float z) {
    if (!terrain || !terrain->sw) return;
    terrain->sw->manual = true;
    stream_to(terrain->sw, x, z, terrain->sw->installs);
}

void Terrain_StreamWait(Terrain *terrain) {
    if (!terrain || !terrain->sw || !terrain->sw->have_focus) return;
    StreamWorld *sw = terrain->sw;
    for (int guard = 0; guard < 100000; guard++) {
        request_window(sw);
        Jobs_Wait(&sw->inflight);
        bool busy = false;
        poll(sw, 1 << 30);
        for (int i = 0; i < sw->N * sw->N; i++) if (sw->reg[i].job) busy = true;
        if (busy) continue;
        bool missing = false;
        for (int dz = -sw->radius; dz <= sw->radius; dz++)
            for (int dx = -sw->radius; dx <= sw->radius; dx++) {
                int rx = sw->cx + dx, rz = sw->cz + dz;
                if (rx < 0 || rz < 0 || rx >= sw->N || rz >= sw->N) continue;
                Region *r = &sw->reg[ridx(sw, rx, rz)];
                if (!r->t && !r->failed) missing = true;
            }
        if (!missing) break;
    }
    drop_far(sw);
    trash_flush(sw, 1 << 20);
}

bool Terrain_LoadRegion(Terrain *terrain, int rx, int rz) {
    if (!terrain) return false;
    if (!terrain->sw) return rx == 0 && rz == 0;
    StreamWorld *sw = terrain->sw;
    if (rx < 0 || rz < 0 || rx >= sw->N || rz >= sw->N) return false;
    return sync_load(sw, rx, rz);
}

bool Terrain_UnloadRegion(Terrain *terrain, int rx, int rz) {
    if (!terrain || !terrain->sw) return false;
    StreamWorld *sw = terrain->sw;
    if (rx < 0 || rz < 0 || rx >= sw->N || rz >= sw->N) return false;
    Region *r = &sw->reg[ridx(sw, rx, rz)];
    if (!r->t || r->t->dirty || r->in_edit) return false;
    region_free(sw, ridx(sw, rx, rz));
    mark_sides(sw, rx, rz);
    return true;
}

void Terrain_StreamSettings(Terrain *terrain, int radius, int installs, int tile_builds, bool far) {
    if (!terrain || !terrain->sw) return;
    terrain->sw->radius = clampi_(radius, 0, 4);
    terrain->sw->installs = imax_(installs, 1);
    terrain->sw->tile_builds = tile_builds;
    terrain->sw->far_on = far;
}

void Terrain_SetQueryMode(Terrain *terrain, TerrainQueryMode mode) { if (terrain && terrain->sw) terrain->sw->mode = mode; }

// ---------- Questions about the world as a whole ----------

bool Terrain_IsStreamed(const Terrain *terrain) { return terrain && terrain->sw; }

bool ts_dirty(const Terrain *terrain) {
    StreamWorld *sw = SW(terrain);
    for (int i = 0; i < sw->N * sw->N; i++) if (sw->reg[i].t && sw->reg[i].t->dirty) return true;
    return false;
}

bool Terrain_IsDirty(const Terrain *terrain) { return terrain && (terrain->sw ? ts_dirty(terrain) : terrain->dirty); }

bool Terrain_IsLoadedAt(const Terrain *terrain, float x, float z) {
    if (!terrain->sw) return true;
    StreamWorld *sw = terrain->sw;
    if (x < 0 || z < 0 || x > world_size(sw) || z > world_size(sw)) return true;      // outside: nothing to wait for
    return sw->reg[ridx(sw, rcoord(sw, x), rcoord(sw, z))].t != NULL;
}

bool terrain_stamp(const Terrain *terrain, float x0, float z0, float x1, float z1, unsigned *stamp) {
    *stamp = terrain->version;
    if (!terrain->sw) return true;
    const StreamWorld *sw = terrain->sw;
    float more = terrain->spacing;
    *stamp = 0;
    if (x1 < 0 || z1 < 0 || x0 > world_size(sw) || z0 > world_size(sw)) return true;     // beside the world: no ground
    bool loaded = true;
    for (int rz = rcoord(sw, z0 - more); rz <= rcoord(sw, z1 + more); rz++)
        for (int rx = rcoord(sw, x0 - more); rx <= rcoord(sw, x1 + more); rx++) {
            const Terrain *r = sw->reg[ridx(sw, rx, rz)].t;
            if (!r) loaded = false;
            else if (r->version > *stamp) *stamp = r->version;
        }
    return loaded;
}

int Terrain_Regions(const Terrain *terrain) { return terrain->sw ? terrain->sw->N : 1; }
int Terrain_RegionCells(const Terrain *terrain) { return terrain->sw ? terrain->sw->rc : terrain->cells; }

void Terrain_RegionAt(const Terrain *terrain, float x, float z, int *rx, int *rz) {
    if (rx) *rx = terrain->sw ? rcoord(terrain->sw, x) : 0;
    if (rz) *rz = terrain->sw ? rcoord(terrain->sw, z) : 0;
}

TerrainRegionState Terrain_RegionState(const Terrain *terrain, int rx, int rz) {
    if (!terrain->sw) return terrain->dirty ? TERRAIN_REGION_DIRTY : TERRAIN_REGION_LOADED;
    const StreamWorld *sw = terrain->sw;
    if (rx < 0 || rz < 0 || rx >= sw->N || rz >= sw->N) return TERRAIN_REGION_EMPTY;
    const Region *r = &sw->reg[ridx(sw, rx, rz)];
    if (r->t) return r->t->dirty ? TERRAIN_REGION_DIRTY : TERRAIN_REGION_LOADED;
    if (r->job) return TERRAIN_REGION_LOADING;
    if (r->failed) return TERRAIN_REGION_FAILED;
    return r->on_disk ? TERRAIN_REGION_ON_DISK : TERRAIN_REGION_EMPTY;
}

Terrain *Terrain_Region(Terrain *terrain, int rx, int rz) {
    if (!terrain->sw) return rx == 0 && rz == 0 ? terrain : NULL;
    StreamWorld *sw = terrain->sw;
    if (rx < 0 || rz < 0 || rx >= sw->N || rz >= sw->N) return NULL;
    return sw->reg[ridx(sw, rx, rz)].t;
}

// A tile's meshes in the graphics card, about: 36 bytes a vertex, 6 a triangle
static size_t tile_mesh_bytes(const Tile *tl) {
    size_t b = 0;
    for (int l = 0; l < LODS; l++) {
        if (!(tl->have & (1u << l))) continue;
        int q = TERRAIN_TILE >> l;
        b += (size_t)((q + 1) * (q + 1) + 4 * (q + 1)) * 36 + (size_t)(2 * q * q + 8 * q) * 6;
    }
    return b;
}

TerrainStreamInfo Terrain_StreamInfo(const Terrain *terrain) {
    TerrainStreamInfo info = { 0 };
    if (!terrain->sw) {
        info.loaded = 1;
        size_t c = (size_t)terrain->n * terrain->n;
        info.bytes = c * (sizeof(float) + sizeof(TerrainWeights) + 1);
        return info;
    }
    const StreamWorld *sw = terrain->sw;
    for (int i = 0; i < sw->N * sw->N; i++) {
        const Region *r = &sw->reg[i];
        if (r->job) info.loading++;
        if (!r->t) continue;
        info.loaded++;
        if (r->t->dirty) info.dirty++;
        size_t c = (size_t)r->t->n * r->t->n;
        info.bytes += c * (sizeof(float) + sizeof(TerrainWeights) + 1);
        for (int k = 0; k < r->t->tiles * r->t->tiles; k++) info.bytes += tile_mesh_bytes(&r->t->tile[k]);
    }
    size_t fc = (size_t)sw->far_n * sw->far_n;
    info.bytes += fc * (sizeof(float) + sizeof(TerrainWeights));
    info.tiles_pending = sw->pending_tiles;
    return info;
}

// ---------- Samples across regions ----------

// The regions that hold world sample ix (along one axis), and its place in each: two on a border
static int owners(const StreamWorld *sw, int ix, int rs[2], int ls[2]) {
    int r = imin_(ix / sw->rc, sw->N - 1);
    rs[0] = r; ls[0] = ix - r * sw->rc;
    if (ls[0] == 0 && r > 0) { rs[1] = r - 1; ls[1] = sw->rc; return 2; }
    return 1;
}

static bool in_grid(const Terrain *terrain, int ix, int iz) { return ix >= 0 && iz >= 0 && ix <= terrain->cells && iz <= terrain->cells; }

float ts_sample(const Terrain *terrain, int ix, int iz) {
    if (!in_grid(terrain, ix, iz)) return 0.0f;
    StreamWorld *sw = SW(terrain);
    int rx = imin_(ix / sw->rc, sw->N - 1), rz = imin_(iz / sw->rc, sw->N - 1);
    Terrain *r = query_region(terrain, rx, rz);
    return r ? Terrain_GetSample(r, ix - rx * sw->rc, iz - rz * sw->rc) : 0.0f;
}

TerrainWeights ts_splat(const Terrain *terrain, int ix, int iz) {
    if (!in_grid(terrain, ix, iz)) return TERRAIN_FIRST_LAYER;
    StreamWorld *sw = SW(terrain);
    int rx = imin_(ix / sw->rc, sw->N - 1), rz = imin_(iz / sw->rc, sw->N - 1);
    Terrain *r = query_region(terrain, rx, rz);
    return r ? Terrain_GetWeights(r, ix - rx * sw->rc, iz - rz * sw->rc) : TERRAIN_FIRST_LAYER;
}

float ts_height_at(const Terrain *terrain, float x, float z) {
    StreamWorld *sw = SW(terrain);
    float size = world_size(sw);
    x = Clamp(x, 0.0f, size); z = Clamp(z, 0.0f, size);
    int rx = rcoord(sw, x), rz = rcoord(sw, z);
    Terrain *r = query_region(terrain, rx, rz);
    return r ? Terrain_HeightAt(r, x - rx * sw->rsize, z - rz * sw->rsize) : 0.0f;
}

void ts_splat_at(const Terrain *terrain, float x, float z, float w[TERRAIN_LAYERS]) {
    StreamWorld *sw = SW(terrain);
    float size = world_size(sw);
    x = Clamp(x, 0.0f, size); z = Clamp(z, 0.0f, size);
    int rx = rcoord(sw, x), rz = rcoord(sw, z);
    Terrain *r = query_region(terrain, rx, rz);
    if (r) { Terrain_SplatAt(r, x - rx * sw->rsize, z - rz * sw->rsize, w); return; }
    w[0] = 1; for (int i = 1; i < TERRAIN_LAYERS; i++) w[i] = 0;
}

bool ts_get_hole(const Terrain *terrain, int ix, int iz) {
    if (ix < 0 || iz < 0 || ix >= terrain->cells || iz >= terrain->cells) return false;
    StreamWorld *sw = SW(terrain);
    int rx = ix / sw->rc, rz = iz / sw->rc;
    Terrain *r = query_region(terrain, rx, rz);
    if (!r) return true;                          // no ground loaded here: nothing to stand on or hit
    return Terrain_GetHole(r, ix - rx * sw->rc, iz - rz * sw->rc);
}

bool ts_is_hole(const Terrain *terrain, float x, float z) {
    if (x < 0 || z < 0) return false;
    return ts_get_hole(terrain, (int)(x / terrain->spacing), (int)(z / terrain->spacing));
}

int ts_hole_count(const Terrain *terrain) {
    StreamWorld *sw = SW(terrain);
    int n = 0;
    for (int i = 0; i < sw->N * sw->N; i++) if (sw->reg[i].t) n += Terrain_HoleCount(sw->reg[i].t);
    return n;
}

static void far_stale_at(StreamWorld *sw, int rx, int rz) { sw->reg[ridx(sw, rx, rz)].far_stale = true; sw->far_dirty = true; }

void ts_set_sample(Terrain *terrain, int ix, int iz, float h) {
    if (!in_grid(terrain, ix, iz) || !isfinite(h)) return;
    StreamWorld *sw = SW(terrain);
    int xr[2], xl[2], zr[2], zl[2];
    int nx = owners(sw, ix, xr, xl), nz = owners(sw, iz, zr, zl);
    for (int a = 0; a < nx; a++)
        for (int b = 0; b < nz; b++) {
            Terrain *r = edit_region(sw, xr[a], zr[b]);
            if (!r) continue;
            Terrain_SetSample(r, xl[a], zl[b], h);
            far_stale_at(sw, xr[a], zr[b]);
            if (h < sw->self->min_h) sw->self->min_h = h;
            if (h > sw->self->max_h) sw->self->max_h = h;
        }
    // Neighbours' normals use this sample too
    for (int a = 0; a < nx; a++)
        for (int b = 0; b < nz; b++)
            for (int dz = -1; dz <= 1; dz++)
                for (int dx = -1; dx <= 1; dx++) {
                    int rx = xr[a] + dx, rz = zr[b] + dz;
                    if (rx < 0 || rz < 0 || rx >= sw->N || rz >= sw->N) continue;
                    Terrain *r = sw->reg[ridx(sw, rx, rz)].t;
                    if (r) terrain_mark_rect(r, ix - rx * sw->rc - 1, iz - rz * sw->rc - 1, ix - rx * sw->rc + 1, iz - rz * sw->rc + 1);
                }
}

void ts_set_splat(Terrain *terrain, int ix, int iz, TerrainWeights c) {
    if (!in_grid(terrain, ix, iz)) return;
    StreamWorld *sw = SW(terrain);
    int xr[2], xl[2], zr[2], zl[2];
    int nx = owners(sw, ix, xr, xl), nz = owners(sw, iz, zr, zl);
    for (int a = 0; a < nx; a++)
        for (int b = 0; b < nz; b++) {
            Terrain *r = edit_region(sw, xr[a], zr[b]);
            if (!r) continue;
            Terrain_SetWeights(r, xl[a], zl[b], c);
            far_stale_at(sw, xr[a], zr[b]);
        }
}

void ts_set_hole(Terrain *terrain, int ix, int iz, bool hole) {
    if (ix < 0 || iz < 0 || ix >= terrain->cells || iz >= terrain->cells) return;
    StreamWorld *sw = SW(terrain);
    int rx = ix / sw->rc, rz = iz / sw->rc;
    Terrain *r = edit_region(sw, rx, rz);
    if (r) Terrain_SetHole(r, ix - rx * sw->rc, iz - rz * sw->rc, hole);
}

// Make every region holding sample (ix, iz) agree: the highest one wins
static void unify(StreamWorld *sw, int ix, int iz) {
    int xr[2], xl[2], zr[2], zl[2];
    int nx = owners(sw, ix, xr, xl), nz = owners(sw, iz, zr, zl);
    if (nx * nz < 2) return;
    int win_a = 0, win_b = 0;                                    // owners() lists the higher region first
    Terrain *w = edit_region(sw, xr[win_a], zr[win_b]);
    if (!w) return;
    float h = Terrain_GetSample(w, xl[win_a], zl[win_b]);
    TerrainWeights c = Terrain_GetWeights(w, xl[win_a], zl[win_b]);
    for (int a = 0; a < nx; a++)
        for (int b = 0; b < nz; b++) {
            if (a == win_a && b == win_b) continue;
            Terrain *r = edit_region(sw, xr[a], zr[b]);
            if (!r) continue;
            if (Terrain_GetSample(r, xl[a], zl[b]) != h) Terrain_SetSample(r, xl[a], zl[b], h);
            TerrainWeights o = Terrain_GetWeights(r, xl[a], zl[b]);
            if (memcmp(&o, &c, sizeof c) != 0) Terrain_SetWeights(r, xl[a], zl[b], c);
        }
}

// After an edit over world samples [x0..x1] x [z0..z1]: the shared border samples inside it agree again
static void seam_sync(StreamWorld *sw, int x0, int z0, int x1, int z1) {
    x0 = clampi_(x0, 0, sw->N * sw->rc); x1 = clampi_(x1, 0, sw->N * sw->rc);
    z0 = clampi_(z0, 0, sw->N * sw->rc); z1 = clampi_(z1, 0, sw->N * sw->rc);
    for (int k = 1; k < sw->N; k++) {
        int b = k * sw->rc;
        if (b >= x0 && b <= x1) for (int z = z0; z <= z1; z++) unify(sw, b, z);
        if (b >= z0 && b <= z1) for (int x = x0; x <= x1; x++) unify(sw, x, b);
    }
}

// Meshes of the regions around a changed area use its samples for their normals
static void mark_area(StreamWorld *sw, int x0, int z0, int x1, int z1) {
    int rx0 = clampi_((x0 - 1) / sw->rc, 0, sw->N - 1), rx1 = clampi_((x1 + 1) / sw->rc, 0, sw->N - 1);
    int rz0 = clampi_((z0 - 1) / sw->rc, 0, sw->N - 1), rz1 = clampi_((z1 + 1) / sw->rc, 0, sw->N - 1);
    for (int rz = rz0; rz <= rz1; rz++)
        for (int rx = rx0; rx <= rx1; rx++) {
            Terrain *r = sw->reg[ridx(sw, rx, rz)].t;
            if (r) terrain_mark_rect(r, x0 - rx * sw->rc - 1, z0 - rz * sw->rc - 1, x1 - rx * sw->rc + 1, z1 - rz * sw->rc + 1);
        }
}

// A region came or went: its neighbours' edge tiles redo their normals
static void mark_sides(StreamWorld *sw, int rx, int rz) {
    for (int dz = -1; dz <= 1; dz++)
        for (int dx = -1; dx <= 1; dx++) {
            int ax = rx + dx, az = rz + dz;
            if ((!dx && !dz) || ax < 0 || az < 0 || ax >= sw->N || az >= sw->N) continue;
            Terrain *r = sw->reg[ridx(sw, ax, az)].t;
            if (!r) continue;
            int rc = sw->rc;
            // (ax, az) lies on the (dx, dz) side of the changed region: its edge facing it
            int x0 = dx > 0 ? 0 : dx < 0 ? rc - 1 : 0, x1 = dx > 0 ? 1 : rc;
            int z0 = dz > 0 ? 0 : dz < 0 ? rc - 1 : 0, z1 = dz > 0 ? 1 : rc;
            terrain_mark_rect(r, x0, z0, x1, z1);
        }
}

// ---------- Brushes, roads, import ----------

static void region_range(const StreamWorld *sw, float lo, float hi, int *r0, int *r1) {
    *r0 = rcoord(sw, lo);
    *r1 = rcoord(sw, hi);
}

static float world_h(const StreamWorld *sw, const Terrain *r, int ix, int iz);

void ts_brush(Terrain *terrain, const TerrainBrush *b, float dt) {
    StreamWorld *sw = SW(terrain);
    if (b->radius <= 0.0f || b->op >= TERRAIN_BRUSH_COUNT) return;
    float size = world_size(sw);
    if (b->center.x + b->radius < 0 || b->center.y + b->radius < 0 || b->center.x - b->radius > size || b->center.y - b->radius > size) return;
    int rx0, rx1, rz0, rz1;
    region_range(sw, b->center.x - b->radius, b->center.x + b->radius, &rx0, &rx1);
    region_range(sw, b->center.y - b->radius, b->center.y + b->radius, &rz0, &rz1);
    int x0 = (int)floorf((b->center.x - b->radius) / sw->spacing), x1 = (int)ceilf((b->center.x + b->radius) / sw->spacing);
    int z0 = (int)floorf((b->center.y - b->radius) / sw->spacing), z1 = (int)ceilf((b->center.y + b->radius) / sw->spacing);
    if (b->op == TERRAIN_BRUSH_SMOOTH) {      // every region smooths from the same heights, so a shared border comes out the same
        int lo_x = clampi_(x0 - 1, 0, sw->N * sw->rc), hi_x = clampi_(x1 + 1, 0, sw->N * sw->rc);
        int lo_z = clampi_(z0 - 1, 0, sw->N * sw->rc), hi_z = clampi_(z1 + 1, 0, sw->N * sw->rc);
        int w = hi_x - lo_x + 1, d = hi_z - lo_z + 1;
        float *snap = malloc((size_t)w * d * sizeof *snap);
        if (snap) {
            for (int z = 0; z < d; z++)
                for (int x = 0; x < w; x++) {
                    int wx = lo_x + x, wz = lo_z + z;
                    int rx = imin_(wx / sw->rc, sw->N - 1), rz = imin_(wz / sw->rc, sw->N - 1);
                    const Terrain *o = sw->reg[ridx(sw, rx, rz)].t;
                    snap[z * w + x] = o ? o->h[(wz - rz * sw->rc) * o->n + (wx - rx * sw->rc)] : 0.0f;
                }
            sw->snap = snap; sw->snap_x0 = lo_x; sw->snap_z0 = lo_z; sw->snap_w = w; sw->snap_d = d;
        }
    }
    for (int rz = rz0; rz <= rz1; rz++)
        for (int rx = rx0; rx <= rx1; rx++) {
            Terrain *r = edit_region(sw, rx, rz);
            if (!r) continue;
            TerrainBrush lb = *b;
            lb.center.x -= rx * sw->rsize;
            lb.center.y -= rz * sw->rsize;
            Terrain_ApplyBrush(r, &lb, dt);
            far_stale_at(sw, rx, rz);
        }
    free(sw->snap);
    sw->snap = NULL;
    seam_sync(sw, x0, z0, x1, z1);
    mark_area(sw, x0, z0, x1, z1);
}

void ts_road(Terrain *terrain, const Vector3 *pts, int n, const TerrainRoad *road) {
    StreamWorld *sw = SW(terrain);
    float reach = road->width * 0.5f + fmaxf(fmaxf(road->shoulder, 0.0f), sw->spacing) + sw->spacing;
    float lo_x = pts[0].x, hi_x = pts[0].x, lo_z = pts[0].z, hi_z = pts[0].z;
    for (int i = 1; i < n; i++) {
        lo_x = fminf(lo_x, pts[i].x); hi_x = fmaxf(hi_x, pts[i].x);
        lo_z = fminf(lo_z, pts[i].z); hi_z = fmaxf(hi_z, pts[i].z);
    }
    float size = world_size(sw);
    if (hi_x + reach < 0 || hi_z + reach < 0 || lo_x - reach > size || lo_z - reach > size) return;
    Vector3 *local = malloc((size_t)n * sizeof *local);
    if (!local) return;
    int rx0, rx1, rz0, rz1;
    region_range(sw, lo_x - reach, hi_x + reach, &rx0, &rx1);
    region_range(sw, lo_z - reach, hi_z + reach, &rz0, &rz1);
    for (int rz = rz0; rz <= rz1; rz++)
        for (int rx = rx0; rx <= rx1; rx++) {
            Terrain *r = edit_region(sw, rx, rz);
            if (!r) continue;
            for (int i = 0; i < n; i++) local[i] = (Vector3){ pts[i].x - rx * sw->rsize, pts[i].y, pts[i].z - rz * sw->rsize };
            Terrain_ApplyRoad(r, local, n, road);
            far_stale_at(sw, rx, rz);
        }
    free(local);
    int x0 = (int)floorf((lo_x - reach) / sw->spacing), x1 = (int)ceilf((hi_x + reach) / sw->spacing);
    int z0 = (int)floorf((lo_z - reach) / sw->spacing), z1 = (int)ceilf((hi_z + reach) / sw->spacing);
    seam_sync(sw, x0, z0, x1, z1);
    mark_area(sw, x0, z0, x1, z1);
}

static bool save_region(StreamWorld *sw, int rx, int rz);

// A heightmap over the whole world: region by region. A world's import is not undoable (it would
// keep a copy of the whole world), and is written out as it goes when the world has a file, so the
// regions do not pile up in memory.
void ts_import(Terrain *terrain, const float *p, int w, int h, float min_h, float max_h) {
    StreamWorld *sw = SW(terrain);
    bool was = sw->no_undo;
    sw->no_undo = true;
    for (int rz = 0; rz < sw->N; rz++)
        for (int rx = 0; rx < sw->N; rx++) {
            Terrain *r = edit_region(sw, rx, rz);
            if (!r) continue;
            terrain_import_part(r, p, w, h, min_h, max_h, rx * sw->rc, rz * sw->rc, sw->N * sw->rc);
            far_stale_at(sw, rx, rz);
            if (min_h < sw->self->min_h) sw->self->min_h = min_h;
            if (max_h > sw->self->max_h) sw->self->max_h = max_h;
            if (sw->index_path[0] && save_region(sw, rx, rz)) {
                sw->reg[ridx(sw, rx, rz)].t->dirty = false;
                if (imax_(abs(rx - sw->cx), abs(rz - sw->cz)) > sw->radius || !sw->have_focus) region_free(sw, ridx(sw, rx, rz));
            }
        }
    sw->no_undo = was;
}

// ---------- Undo ----------

void ts_begin_edit(Terrain *terrain) {
    StreamWorld *sw = SW(terrain);
    sw->editing = true;                        // regions join as the edit reaches them
    for (int i = 0; i < sw->N * sw->N; i++) sw->reg[i].in_edit = false;
}

TerrainUndo *ts_end_edit(Terrain *terrain) {
    StreamWorld *sw = SW(terrain);
    if (!sw->editing) return NULL;
    sw->editing = false;
    TerrainUndo *u = calloc(1, sizeof *u);
    if (!u) return NULL;
    for (int i = 0; i < sw->N * sw->N; i++) {
        Region *r = &sw->reg[i];
        if (!r->in_edit) continue;
        r->in_edit = false;
        TerrainUndo *part = Terrain_EndEdit(r->t);
        if (!part) { r->t->dirty = r->dirty_before; continue; }        // nothing really changed here
        TerrainUndo **np = realloc(u->part, (size_t)(u->parts + 1) * sizeof *np);
        int *nr = realloc(u->part_region, (size_t)(u->parts + 1) * sizeof *nr);
        if (np) u->part = np;
        if (nr) u->part_region = nr;
        if (!np || !nr) { Terrain_FreeUndo(part); continue; }
        u->part[u->parts] = part;
        u->part_region[u->parts] = i;
        u->parts++;
    }
    if (!u->parts) { free(u); return NULL; }
    return u;
}

void ts_undo(Terrain *terrain, const TerrainUndo *u, bool after) {
    StreamWorld *sw = SW(terrain);
    bool was = sw->editing;
    sw->editing = false;
    for (int i = 0; i < u->parts; i++) {
        int ri = u->part_region[i];
        if (ri < 0 || ri >= sw->N * sw->N) continue;
        int rx = ri % sw->N, rz = ri / sw->N;
        Terrain *r = edit_region(sw, rx, rz);
        if (!r) continue;
        if (after) Terrain_Redo(r, u->part[i]); else Terrain_Undo(r, u->part[i]);
        far_stale_at(sw, rx, rz);
        mark_sides(sw, rx, rz);
    }
    sw->editing = was;
}

// ---------- Neighbours' samples, for normals and smoothing ----------

static float world_h(const StreamWorld *sw, const Terrain *r, int ix, int iz) {
    int wx = clampi_(r->region_x * sw->rc + ix, 0, sw->N * sw->rc), wz = clampi_(r->region_z * sw->rc + iz, 0, sw->N * sw->rc);
    int rx = imin_(wx / sw->rc, sw->N - 1), rz = imin_(wz / sw->rc, sw->N - 1);
    const Terrain *o = sw->reg[ridx(sw, rx, rz)].t;
    if (o) return o->h[(wz - rz * sw->rc) * o->n + (wx - rx * sw->rc)];
    return r->h[clampi_(iz, 0, r->cells) * r->n + clampi_(ix, 0, r->cells)];       // not loaded: this region's own edge
}

float ts_neighbour_h(const Terrain *r, int ix, int iz) {
    const StreamWorld *sw = r->owner;
    if (sw->snap) {
        int wx = clampi_(r->region_x * sw->rc + ix, 0, sw->N * sw->rc) - sw->snap_x0, wz = clampi_(r->region_z * sw->rc + iz, 0, sw->N * sw->rc) - sw->snap_z0;
        if (wx >= 0 && wz >= 0 && wx < sw->snap_w && wz < sw->snap_d) return sw->snap[wz * sw->snap_w + wx];
    }
    return world_h(sw, r, ix, iz);
}

// ---------- The far mesh ----------

// What a region contributes to the world-wide coarse samples
static void far_sample_region(StreamWorld *sw, int rx, int rz) {
    Region *r = &sw->reg[ridx(sw, rx, rz)];
    if (!r->t) return;
    int per = sw->far_per, fs = sw->far_fs;
    int fx1 = rx == sw->N - 1 ? per : per - 1, fz1 = rz == sw->N - 1 ? per : per - 1;
    bool changed = false;
    for (int fz = 0; fz <= fz1; fz++)
        for (int fx = 0; fx <= fx1; fx++) {
            int i = (r->t->n) * (fz * fs) + fx * fs;
            size_t o = (size_t)(rz * per + fz) * sw->far_n + (rx * per + fx);
            TerrainWeights c = r->t->splat[i];
            if (sw->far_h[o] != r->t->h[i] || memcmp(&c, &sw->far_c[o], sizeof c) != 0) changed = true;
            sw->far_h[o] = r->t->h[i];
            sw->far_c[o] = c;
        }
    r->far_stale = false;
    if (!changed) return;
    sw->far_dirty = true;
    for (int dz = -1; dz <= 1; dz++)                    // a chunk and its neighbours (normals) are out of date
        for (int dx = -1; dx <= 1; dx++) {
            int ax = rx + dx, az = rz + dz;
            if (ax < 0 || az < 0 || ax >= sw->N || az >= sw->N) continue;
            if (sw->far_state[ridx(sw, ax, az)] == 1) sw->far_state[ridx(sw, ax, az)] = 2;
        }
}

static void far_refresh(StreamWorld *sw) {
    for (int i = 0; i < sw->N * sw->N; i++)
        if (sw->reg[i].t && (sw->reg[i].far_stale || sw->reg[i].t->dirty)) far_sample_region(sw, i % sw->N, i / sw->N);
}

static float far_h_at(const StreamWorld *sw, int fx, int fz) {
    return sw->far_h[(size_t)clampi_(fz, 0, sw->far_n - 1) * sw->far_n + clampi_(fx, 0, sw->far_n - 1)];
}

// One region's square of the far mesh, with a skirt: it fills in where the detailed terrain is not
static void far_chunk_build(StreamWorld *sw, int rx, int rz) {
    int i = ridx(sw, rx, rz);
    if (sw->far_mesh[i].vaoId || sw->far_mesh[i].vertices) far_chunk_free(sw, i);
    int per = sw->far_per, side = per + 1;
    int grid = side * side, skirt = 4 * side;
    float step = sw->far_fs * sw->spacing;
    float bias = step * 0.1f;                           // sunk a little, so the detailed terrain wins where they overlap
    float drop = step * 2.0f + 1.0f;
    Mesh m = { 0 };
    m.vertexCount = grid + skirt;
    m.triangleCount = per * per * 2 + 4 * per * 2;
    m.vertices  = MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.normals   = MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.texcoords = MemAlloc(m.vertexCount * 2 * sizeof(float));
    m.colors    = MemAlloc(m.vertexCount * 4);
    m.tangents  = MemAlloc(m.vertexCount * 4 * sizeof(float));
    m.indices   = MemAlloc(m.triangleCount * 3 * sizeof(unsigned short));
    int v = 0;
    for (int pass = 0; pass < 5; pass++) {              // 0: the grid, 1..4: the skirt's four edges
        for (int k = 0; k < side; k++) {
            for (int l = 0; l < (pass ? 1 : side); l++) {
                int x, z;
                if (pass == 0) { x = l; z = k; }
                else { int e = pass - 1; x = e < 2 ? k : (e == 2 ? 0 : per); z = e < 2 ? (e == 0 ? 0 : per) : k; }
                int fx = rx * per + x, fz = rz * per + z;
                float dy = 0.0f;
                if (pass) {
                    int edge = imin_(imin_(fx, sw->far_n - 1 - fx), imin_(fz, sw->far_n - 1 - fz));
                    dy = fminf(drop, 0.25f * step * (float)edge);           // no wall at the world's own border
                }
                float nx = far_h_at(sw, fx - 1, fz) - far_h_at(sw, fx + 1, fz);
                float nz = far_h_at(sw, fx, fz - 1) - far_h_at(sw, fx, fz + 1);
                Vector3 nn = Vector3Normalize((Vector3){ nx, 2.0f * step, nz });
                TerrainWeights c = sw->far_c[(size_t)clampi_(fz, 0, sw->far_n - 1) * sw->far_n + clampi_(fx, 0, sw->far_n - 1)];
                float wx = fx * step, wz = fz * step;
                m.vertices[v * 3 + 0] = wx; m.vertices[v * 3 + 1] = far_h_at(sw, fx, fz) - bias - dy; m.vertices[v * 3 + 2] = wz;
                m.normals[v * 3 + 0] = nn.x; m.normals[v * 3 + 1] = nn.y; m.normals[v * 3 + 2] = nn.z;
                m.texcoords[v * 2 + 0] = wx; m.texcoords[v * 2 + 1] = wz;
                terrain_put_weights(&m, v, c);
                v++;
            }
        }
    }
    int k = 0;
    for (int z = 0; z < per; z++)
        for (int x = 0; x < per; x++) {
            unsigned short a = (unsigned short)(z * side + x), b = (unsigned short)(a + side);
            unsigned short c = (unsigned short)(a + 1), d = (unsigned short)(b + 1);
            m.indices[k++] = a; m.indices[k++] = b; m.indices[k++] = c;
            m.indices[k++] = c; m.indices[k++] = b; m.indices[k++] = d;
        }
    for (int e = 0; e < 4; e++)
        for (int q = 0; q < per; q++) {
            int x = e < 2 ? q : (e == 2 ? 0 : per), z = e < 2 ? (e == 0 ? 0 : per) : q;
            int x2 = e < 2 ? q + 1 : x, z2 = e < 2 ? z : q + 1;
            unsigned short top0 = (unsigned short)(z * side + x), top1 = (unsigned short)(z2 * side + x2);
            unsigned short low0 = (unsigned short)(grid + e * side + q), low1 = (unsigned short)(low0 + 1);
            m.indices[k++] = top0; m.indices[k++] = low0; m.indices[k++] = top1;
            m.indices[k++] = top1; m.indices[k++] = low0; m.indices[k++] = low1;
        }
    m.triangleCount = k / 3;
    UploadMesh(&m, false);
    if (m.vaoId) {
        MemFree(m.vertices); MemFree(m.normals); MemFree(m.texcoords); MemFree(m.colors); MemFree(m.tangents); MemFree(m.indices);
        m.vertices = NULL; m.normals = NULL; m.texcoords = NULL; m.colors = NULL; m.tangents = NULL; m.indices = NULL;
    }
    sw->far_mesh[i] = m;
    sw->far_state[i] = 1;
}

// ---------- Drawing ----------

void ts_draw(Terrain *terrain, Vector3 eye, RenderShader with) {
    StreamWorld *sw = SW(terrain);
    terrain_ensure_shader();
    if (!sw->manual) stream_to(sw, eye.x, eye.z, sw->installs);
    far_refresh(sw);
    if (with.id == terrain_shader().id) trash_flush(sw, 24);
    TerrainPass p;
    terrain_pass_begin(&p, terrain, eye, with);
    terrain_reset_drawn();
    int budget = sw->tile_builds, pending = 0;
    for (int i = 0; i < sw->N * sw->N; i++) {
        Region *r = &sw->reg[i];
        if (!r->t) { r->complete = false; continue; }
        int missing = terrain_pass_region(&p, r->t, eye, &budget);
        r->complete = missing == 0;
        pending += missing;
    }
    sw->pending_tiles = pending;
    if (sw->far_on && p.own) {
        int chunk_budget = 6;
        for (int i = 0; i < sw->N * sw->N; i++) {
            if (sw->reg[i].t && sw->reg[i].complete) continue;
            float x0 = (i % sw->N) * sw->rsize, z0 = (i / sw->N) * sw->rsize, drop = sw->far_fs * sw->spacing * 2.0f + 2.0f;
            if (!terrain_pass_sees(&p, (Vector3){ x0, sw->self->min_h - drop - sw->far_fs * sw->spacing * 0.1f, z0 }, (Vector3){ x0 + sw->rsize, sw->self->max_h, z0 + sw->rsize })) continue;
            if (sw->far_state[i] != 1) {
                if (chunk_budget <= 0) continue;
                far_chunk_build(sw, i % sw->N, i / sw->N);
                chunk_budget--;
            }
            terrain_pass_mesh(&p, &sw->far_mesh[i], 0.0f);
        }
    }
    terrain_pass_end(&p);
}

// ---------- Saving ----------

static bool save_region(StreamWorld *sw, int rx, int rz) {
    Region *r = &sw->reg[ridx(sw, rx, rz)];
    char path[FILE_CAP];
    snprintf(path, sizeof path, "%sr%d_%d.terrain", sw->dir, rx, rz);
    SaveFile_MakeFolder(sw->dir);
    if (!Terrain_Save(r->t, path)) return false;
    r->on_disk = true;
    return true;
}

static void put_u32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t get_u32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static bool write_far(const StreamWorld *sw, const char *path) {
    size_t fc = (size_t)sw->far_n * sw->far_n;
    bool more = terrain_uses_more(sw->far_c, fc);              // layers 4 to 7 follow, if any is painted
    size_t len = 8 + fc * 4 + fc * (more ? 8 : 4);
    uint8_t *buf = malloc(len);
    if (!buf) return false;
    put_u32(buf, FAR_MAGIC);
    put_u32(buf + 4, (uint32_t)sw->far_n);
    for (size_t i = 0; i < fc; i++) { uint32_t u; memcpy(&u, &sw->far_h[i], 4); put_u32(buf + 8 + i * 4, u); }
    uint8_t *c = buf + 8 + fc * 4;
    for (size_t i = 0; i < fc; i++) memcpy(c + i * 4, sw->far_c[i].w, 4);
    for (size_t i = 0; more && i < fc; i++) memcpy(c + (fc + i) * 4, sw->far_c[i].w + 4, 4);
    bool ok = terrain_write_file(path, buf, len);
    free(buf);
    return ok;
}

static bool read_far(StreamWorld *sw, const char *path) {
    size_t size = 0;
    unsigned char *data = VirtualFiles_ReadFile(path, &size);
    if (!data) return false;
    size_t fc = (size_t)sw->far_n * sw->far_n;
    bool ok = (size == 8 + fc * 8 || size == 8 + fc * 12) && get_u32(data) == FAR_MAGIC && get_u32(data + 4) == (uint32_t)sw->far_n;
    if (ok) {
        for (size_t i = 0; i < fc; i++) { uint32_t u = get_u32(data + 8 + i * 4); memcpy(&sw->far_h[i], &u, 4); if (!isfinite(sw->far_h[i])) sw->far_h[i] = 0; }
        const uint8_t *c = data + 8 + fc * 4;
        for (size_t i = 0; i < fc; i++) {
            memset(&sw->far_c[i], 0, sizeof sw->far_c[i]);
            memcpy(sw->far_c[i].w, c + i * 4, 4);
            if (size == 8 + fc * 12) memcpy(sw->far_c[i].w + 4, c + (fc + i) * 4, 4);
        }
    }
    VirtualFiles_Free(data);
    return ok;
}

bool ts_save(const Terrain *wt, const char *path) {
    StreamWorld *sw = SW(wt);
    if (strlen(path) >= PATH_CAP - NAME_CAP) { Log_Error("Terrain: path too long: %s", path); return false; }
    bool same = !sw->index_path[0] || strcmp(sw->index_path, path) == 0;
    char dir[PATH_CAP], stem[256], own_dir[DIR_CAP], far_name[NAME_CAP], region_dir[NAME_CAP], far_path[FILE_CAP];
    terrain_path_dir(path, dir, sizeof dir);
    terrain_path_stem(path, stem, sizeof stem);
    snprintf(region_dir, sizeof region_dir, "%s.regions", stem);
    snprintf(far_name, sizeof far_name, "%s.far", stem);
    snprintf(own_dir, sizeof own_dir, "%s%s/", dir, region_dir);
    snprintf(far_path, sizeof far_path, "%s%s", dir, far_name);
    SaveFile_MakeFolder(own_dir);

    char old_dir[DIR_CAP];
    snprintf(old_dir, sizeof old_dir, "%s", sw->dir);
    if (same) snprintf(sw->dir, sizeof sw->dir, "%s", own_dir);

    // Regions first: the index only names them once they are written
    bool ok = true;
    for (int i = 0; i < sw->N * sw->N && ok; i++) {
        Region *r = &sw->reg[i];
        int rx = i % sw->N, rz = i / sw->N;
        if (r->t && r->t->dirty) {
            char file[FILE_CAP];
            snprintf(file, sizeof file, "%sr%d_%d.terrain", own_dir, rx, rz);
            ok = Terrain_Save(r->t, file);
            if (ok && same) r->on_disk = true;
            else if (ok) r->t->dirty = true;                       // written elsewhere: the real file is still behind
        } else if (!same && r->on_disk && sw->base_dir[0]) {
            // a region this world found in its own base: the copy needs it in the folder it points at
            char file[FILE_CAP];
            snprintf(file, sizeof file, "%sr%d_%d.terrain", old_dir, rx, rz);
            if (VirtualFiles_FileSize(file) < 0) {                        // only in the base
                Terrain *t2 = r->t ? r->t : NULL;
                bool temp = false;
                if (!t2 && sync_load(sw, rx, rz)) { t2 = r->t; temp = true; }
                if (t2) {
                    snprintf(file, sizeof file, "%sr%d_%d.terrain", own_dir, rx, rz);
                    ok = Terrain_Save(t2, file);
                }
                if (temp && imax_(abs(rx - sw->cx), abs(rz - sw->cz)) > sw->radius) region_free(sw, i);
            }
        }
    }
    if (!ok) return false;

    far_refresh(sw);
    if (!write_far(sw, far_path)) return false;
    if (same) sw->far_dirty = false;

    cJSON *doc = cJSON_CreateObject();
    if (!doc) return false;
    cJSON_AddNumberToObject(doc, "format", TERRAIN_WORLD_FORMAT);
    cJSON_AddStringToObject(doc, "kind", "world");
    cJSON_AddNumberToObject(doc, "regions", sw->N);
    cJSON_AddNumberToObject(doc, "region_cells", sw->rc);
    cJSON_AddNumberToObject(doc, "spacing", sw->spacing);
    cJSON_AddItemToObject(doc, "layers", terrain_layers_json(wt));
    terrain_ground_json(wt, doc);
    cJSON_AddStringToObject(doc, "region_dir", region_dir);
    cJSON_AddStringToObject(doc, "far", far_name);
    cJSON_AddNumberToObject(doc, "far_step", sw->far_fs * sw->spacing);
    cJSON *present = cJSON_AddArrayToObject(doc, "present");
    for (int i = 0; present && i < sw->N * sw->N; i++) {
        const Region *r = &sw->reg[i];
        bool has = r->on_disk || (r->t && r->t->dirty && !same);
        if (has) cJSON_AddItemToArray(present, cJSON_CreateNumber(i));
    }
    if (!same && old_dir[0]) cJSON_AddStringToObject(doc, "base_regions", old_dir);
    else if (same && sw->base_dir[0]) cJSON_AddStringToObject(doc, "base_regions", sw->base_dir);
    char *text = cJSON_Print(doc);
    cJSON_Delete(doc);
    if (!text) return false;
    ok = terrain_write_file(path, text, strlen(text));
    cJSON_free(text);
    if (ok && same) {
        snprintf(sw->index_path, sizeof sw->index_path, "%s", path);
        sw->base_dir[0] = '\0';                  // every region it had is in its own folder now (or still found in the base)
    }
    return ok;
}

// ---------- For terrain_changes.c ----------

const Terrain *ts_changed_region(const Terrain *terrain, int i, char *path, size_t cap) {
    const StreamWorld *sw = SW(terrain);
    const Region *r = &sw->reg[i];
    if (!r->t || !r->t->dirty) return NULL;
    path[0] = '\0';
    if (r->on_disk) region_path(sw, i % sw->N, i / sw->N, path, cap);
    return r->t;
}

Terrain *ts_region_loaded(Terrain *terrain, int i) {
    StreamWorld *sw = SW(terrain);
    return sync_load(sw, i % sw->N, i / sw->N) ? sw->reg[i].t : NULL;
}

void ts_region_changed(Terrain *terrain, int i) {
    StreamWorld *sw = SW(terrain);
    const Terrain *r = sw->reg[i].t;
    if (r->min_h < terrain->min_h) terrain->min_h = r->min_h;
    if (r->max_h > terrain->max_h) terrain->max_h = r->max_h;
    far_stale_at(sw, i % sw->N, i / sw->N);
    mark_sides(sw, i % sw->N, i / sw->N);
}

// ---------- Loading ----------

Terrain *ts_load_index(cJSON *doc, const char *path) {
    Terrain *terrain = NULL;
    int regions, rc;
    double sp = 0;
    const cJSON *spj = cJSON_GetObjectItemCaseSensitive(doc, "spacing");
    const cJSON *rj = cJSON_GetObjectItemCaseSensitive(doc, "regions"), *cj = cJSON_GetObjectItemCaseSensitive(doc, "region_cells");
    if (!cJSON_IsNumber(rj) || !cJSON_IsNumber(cj) || !cJSON_IsNumber(spj)) { Log_Error("Terrain: %s needs \"regions\", \"region_cells\" and \"spacing\"", path); goto fail; }
    regions = (int)rj->valuedouble; rc = (int)cj->valuedouble; sp = spj->valuedouble;
    if (rj->valuedouble != regions || cj->valuedouble != rc || !valid_shape(regions, rc, (float)sp)) {
        Log_Error("Terrain: %s: %g regions of %g cells at %g m is not a world this engine can read (up to %d regions of up to %d cells, a multiple of %d)",
                  path, rj->valuedouble, cj->valuedouble, sp, TERRAIN_MAX_REGIONS, TERRAIN_MAX_CELLS, TERRAIN_TILE);
        goto fail;
    }
    terrain = make_world(regions, rc, (float)sp);
    if (!terrain) goto fail;
    StreamWorld *sw = terrain->sw;
    if (!terrain_json_layers(terrain, cJSON_GetObjectItemCaseSensitive(doc, "layers"), path)) goto fail;
    terrain_json_ground(terrain, doc);

    char dir[PATH_CAP], name[FILE_CAP];
    terrain_path_dir(path, dir, sizeof dir);
    const cJSON *rd = cJSON_GetObjectItemCaseSensitive(doc, "region_dir");
    const cJSON *far = cJSON_GetObjectItemCaseSensitive(doc, "far");
    const cJSON *base = cJSON_GetObjectItemCaseSensitive(doc, "base_regions");
    if (!cJSON_IsString(rd) || !rd->valuestring[0] || strlen(rd->valuestring) >= NAME_CAP || strpbrk(rd->valuestring, "/\\:") || !strcmp(rd->valuestring, "..") || !strcmp(rd->valuestring, ".")) {
        Log_Error("Terrain: %s: \"region_dir\" must be a folder name next to it", path);
        goto fail;
    }
    snprintf(sw->dir, sizeof sw->dir, "%s%s/", dir, rd->valuestring);
    if (cJSON_IsString(base) && strlen(base->valuestring) + 1 < sizeof sw->base_dir) snprintf(sw->base_dir, sizeof sw->base_dir, "%s", base->valuestring);
    snprintf(sw->index_path, sizeof sw->index_path, "%s", path);

    const cJSON *present = cJSON_GetObjectItemCaseSensitive(doc, "present");
    if (present && !cJSON_IsArray(present)) { Log_Error("Terrain: %s: \"present\" must be an array", path); goto fail; }
    const cJSON *e;
    int count = 0;
    cJSON_ArrayForEach(e, present) {
        if (!cJSON_IsNumber(e) || e->valuedouble < 0 || e->valuedouble >= regions * regions || e->valuedouble != floor(e->valuedouble)) {
            Log_Error("Terrain: %s: \"present\" holds a bad region number", path);
            goto fail;
        }
        sw->reg[(int)e->valuedouble].on_disk = true;
        count++;
    }

    bool have_far = false;
    if (cJSON_IsString(far) && far->valuestring[0] && strlen(far->valuestring) < NAME_CAP && !strpbrk(far->valuestring, "/\\:")) {
        snprintf(name, sizeof name, "%s%s", dir, far->valuestring);
        have_far = read_far(sw, name);
    }
    if (!have_far && count) {
        // No far data (or it does not fit): read each region once and keep its coarse samples
        Log_Info("Terrain: %s has no far mesh data; building it from its %d regions", path, count);
        for (int i = 0; i < regions * regions; i++) {
            if (!sw->reg[i].on_disk) continue;
            if (sync_load(sw, i % regions, i / regions)) region_free(sw, i);
        }
        sw->far_dirty = true;
    }
    cJSON_Delete(doc);
    return terrain;
fail:
    Terrain_Free(terrain);
    cJSON_Delete(doc);
    return NULL;
}

// ---------- A copy, and a map as a world ----------

Terrain *ts_clone(const Terrain *wt) {
    StreamWorld *sw = SW(wt);
    Terrain *c = make_world(sw->N, sw->rc, sw->spacing);
    if (!c) return NULL;
    StreamWorld *cs = c->sw;
    terrain_copy_layers(c, wt);
    memcpy(cs->index_path, sw->index_path, sizeof cs->index_path);
    memcpy(cs->dir, sw->dir, sizeof cs->dir);
    memcpy(cs->base_dir, sw->base_dir, sizeof cs->base_dir);
    cs->radius = sw->radius; cs->installs = sw->installs; cs->tile_builds = sw->tile_builds; cs->far_on = sw->far_on; cs->mode = sw->mode;
    cs->self->min_h = sw->self->min_h; cs->self->max_h = sw->self->max_h;
    size_t fc = (size_t)sw->far_n * sw->far_n;
    memcpy(cs->far_h, sw->far_h, fc * sizeof *sw->far_h);
    memcpy(cs->far_c, sw->far_c, fc * sizeof *sw->far_c);
    cs->far_dirty = sw->far_dirty;
    for (int i = 0; i < sw->N * sw->N; i++) {
        cs->reg[i].on_disk = sw->reg[i].on_disk;
        if (sw->reg[i].t && sw->reg[i].t->dirty) {            // the copy keeps the unsaved edits; the rest it reads from the files
            Terrain *rc = Terrain_Clone(sw->reg[i].t);
            if (!rc) continue;
            install(cs, i % sw->N, i / sw->N, rc);
            rc->dirty = true;
        }
    }
    return c;
}

Terrain *Terrain_MakeWorld(const Terrain *map, int regions, int region_cells, int at_x, int at_z) {
    if (!map || map->sw) return NULL;
    Terrain *w = make_world(regions, region_cells, map->spacing);
    if (!w) return NULL;
    StreamWorld *sw = w->sw;
    terrain_copy_layers(w, map);
    int rc = region_cells;
    int ox = at_x * rc, oz = at_z * rc;                        // where the map's sample (0, 0) sits, in world samples
    for (int rz = 0; rz < regions; rz++)
        for (int rx = 0; rx < regions; rx++) {
            if (rx * rc >= ox + map->cells || (rx + 1) * rc <= ox || rz * rc >= oz + map->cells || (rz + 1) * rc <= oz) continue;
            Terrain *r = Terrain_Create(rc, map->spacing);
            if (!r) continue;
            for (int z = 0; z <= rc; z++)
                for (int x = 0; x <= rc; x++) {
                    int mx = rx * rc + x - ox, mz = rz * rc + z - oz;
                    int cx = clampi_(mx, 0, map->cells), cz = clampi_(mz, 0, map->cells);
                    size_t i = (size_t)z * r->n + x, k = (size_t)cz * map->n + cx;
                    r->h[i] = map->h[k];
                    r->splat[i] = map->splat[k];
                    if (x < rc && z < rc && mx >= 0 && mz >= 0 && mx < map->cells && mz < map->cells && map->hole[k]) { r->hole[i] = 1; r->hole_cells++; }
                    if (r->h[i] < r->min_h) r->min_h = r->h[i];
                    if (r->h[i] > r->max_h) r->max_h = r->h[i];
                }
            r->dirty = true;                                    // not in any file yet
            install(sw, rx, rz, r);
        }
    sw->far_dirty = true;
    return w;
}
