// Scatter data (scatter.h): the instance sets, their file, chunks and the placing rules.
#include "engine/scatter.h"
#include "engine/log.h"
#include "engine/rng.h"
#include "engine/vfs.h"
#include "engine/savefile.h"
#include <math.h>
#include <raymath.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- The component ----------

static const FieldInfo fields[] = {
    REFLECT_FIELD(CScatter, model, FIELD_ASSET, .tooltip = "The model that is copied (a .glb, .gltf, .obj)"),
    REFLECT_FIELD(CScatter, material, FIELD_ASSET, .tooltip = "A .mat for every slot of the model; empty: the model's own"),
    REFLECT_FIELD(CScatter, data, FIELD_ASSET, .tooltip = "The .scatter file that holds the copies (made when first saved)"),
    REFLECT_FIELD(CScatter, cull_distance, FIELD_F32, .min = 0, .max = 5000, .step = 5,
                  .tooltip = "Copies further than this are not drawn (0: no limit)"),
    REFLECT_FIELD(CScatter, simpler, FIELD_ASSET, .tooltip = "The same thing with fewer triangles, drawn from Simpler distance on. Empty: none"),
    REFLECT_FIELD(CScatter, simpler_distance, FIELD_F32, .min = 0, .max = 5000, .step = 5, .visible_if = "simpler"),
    REFLECT_FIELD(CScatter, card_distance, FIELD_F32, .min = 0, .max = 5000, .step = 5,
                  .tooltip = "From here on, copies are flat pictures of the model that turn to the camera: thousands of trees for little (0: never)"),
    REFLECT_FIELD(CScatter, tint_a, FIELD_COLOR, .tooltip = "Each copy gets a colour between Tint a and Tint b, in patches"),
    REFLECT_FIELD(CScatter, tint_b, FIELD_COLOR),
};
static const CScatter defaults = { .data = "scatter/scatter.scatter", .cull_distance = 200, .simpler_distance = 40, .tint_a = { 255, 255, 255, 255 }, .tint_b = { 255, 255, 255, 255 } };
const TypeInfo CScatterType = REFLECT_NAMED_TYPE(CScatter, "Scatter", fields, &defaults,
    .tooltip = "Thousands of copies of one model (trees, grass, rocks), drawn in a few batches");

// ---------- Sets ----------

struct ScatterSet {
    char             path[192];      // relative to the project
    char             root[512];
    ScatterInstance *items;
    int              count, cap;
    unsigned         version;
    bool             dirty;
    // while a game runs: what the set was before the game changed it
    bool             kept, kept_dirty;
    ScatterInstance *before;
    int              before_count;
    unsigned         before_version;
    // chunks, rebuilt when the version moved
    unsigned         chunk_version;
    bool             chunks_valid;
    ScatterInstance *sorted;
    ScatterChunk    *chunks;
    int              chunk_count;
};

// Every .scatter file in use: a growing list (a town of thousands of scatters has thousands of files), found by
// path through a hash table (Scatter_Get runs for every Scatter, every frame)
#define MAX_SETS 100000
static ScatterSet **sets;
static int set_n, set_cap;
static int *set_hash;            // index + 1 into sets, 0 = empty; set_hash_cap is a power of 2
static int set_hash_cap;
static char g_root[512];

void Scatter_SetRoot(const char *root) { snprintf(g_root, sizeof g_root, "%s", root ? root : ""); }

static void set_free(ScatterSet *s) { free(s->items); free(s->before); free(s->sorted); free(s->chunks); free(s); }

static bool playing;

// Called before a set changes: the first change of a game keeps what was there
static void keep(ScatterSet *s) {
    if (!playing || s->kept) return;
    ScatterInstance *copy = malloc(sizeof *copy * (size_t)(s->count + 1));
    if (!copy) return;
    if (s->count) memcpy(copy, s->items, sizeof *copy * (size_t)s->count);
    s->before = copy;
    s->before_count = s->count;
    s->before_version = s->version;
    s->kept_dirty = s->dirty;
    s->kept = true;
}

static void forget_kept(ScatterSet *s) { free(s->before); s->before = NULL; s->kept = false; }

void Scatter_UndoPlay(void) {
    for (int i = 0; i < set_n; i++) {
        ScatterSet *s = sets[i];
        if (!s->kept) continue;
        free(s->items);
        s->items = s->before;
        s->count = s->before_count;
        s->cap = s->before_count + 1;
        s->dirty = s->kept_dirty;
        s->version++;
        s->before = NULL;
        s->kept = false;
    }
}

void Scatter_SetPlaying(bool on) {
    Scatter_UndoPlay();
    playing = on;
}

ScatterSet *Scatter_PlayChanged(int i, bool *more) {
    *more = i + 1 < set_n;
    return i < set_n && sets[i]->kept && sets[i]->version != sets[i]->before_version ? sets[i] : NULL;
}

void Scatter_FreeAll(void) {
    for (int i = 0; i < set_n; i++) set_free(sets[i]);
    set_n = 0;
    free(set_hash);
    set_hash = NULL;
    set_hash_cap = 0;
}

static bool grow(ScatterSet *s, int need) {
    if (need <= s->cap) return true;
    int c = s->cap ? s->cap : 256;
    while (c < need) c *= 2;
    ScatterInstance *n = realloc(s->items, (size_t)c * sizeof *n);
    if (!n) return false;
    s->items = n;
    s->cap = c;
    return true;
}

static void full_path(const ScatterSet *s, char *out, size_t size) {
    if (s->root[0] && s->path[0] != '/' && !strchr(s->path, ':')) snprintf(out, size, "%s/%s", s->root, s->path);
    else snprintf(out, size, "%s", s->path);
}

// File: "ESCT", u32 version (1), u32 count, then count x { float x, y, z, yaw, scale }
static void load(ScatterSet *s) {
    char full[1024];
    full_path(s, full, sizeof full);
    size_t len = 0;
    unsigned char *data = VirtualFiles_Exists(full) ? VirtualFiles_ReadFile(full, &len) : NULL;
    if (!data) return;
    uint32_t count = 0;
    if (len >= 12 && memcmp(data, "ESCT", 4) == 0) {
        uint32_t ver;
        memcpy(&ver, data + 4, 4);
        memcpy(&count, data + 8, 4);
        if (ver == 1 && (size_t)count * sizeof(ScatterInstance) + 12 <= len && grow(s, (int)count)) {
            memcpy(s->items, data + 12, (size_t)count * sizeof(ScatterInstance));
            s->count = (int)count;
        } else {
            Log_Error("Scatter: %s is damaged", s->path);
        }
    } else {
        Log_Error("Scatter: %s is not a scatter file", s->path);
    }
    VirtualFiles_Free(data);
}

static unsigned hash_of(const char *root, const char *path) {
    unsigned h = 2166136261u;
    for (const char *p = root; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
    h = (h ^ 0xFFu) * 16777619u;
    for (const char *p = path; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
    return h;
}

static bool rehash(int cap) {
    int *t = calloc((size_t)cap, sizeof *t);
    if (!t) return false;
    for (int i = 0; i < set_n; i++) {
        unsigned j = hash_of(sets[i]->root, sets[i]->path) & (unsigned)(cap - 1);
        while (t[j]) j = (j + 1) & (unsigned)(cap - 1);
        t[j] = i + 1;
    }
    free(set_hash);
    set_hash = t;
    set_hash_cap = cap;
    return true;
}

ScatterSet *Scatter_Get(const char *root, const char *data_path) {
    if (!data_path || !data_path[0]) return NULL;
    if (!root || !root[0]) root = g_root;
    if (set_hash_cap) {
        unsigned j = hash_of(root, data_path) & (unsigned)(set_hash_cap - 1);
        while (set_hash[j]) {
            ScatterSet *f = sets[set_hash[j] - 1];
            if (strcmp(f->path, data_path) == 0 && strcmp(f->root, root) == 0) return f;
            j = (j + 1) & (unsigned)(set_hash_cap - 1);
        }
    }
    if (set_n >= MAX_SETS) { Log_Error("Scatter: too many scatter files"); return NULL; }
    if (set_n >= set_cap) {
        int c = set_cap ? set_cap * 2 : 64;
        ScatterSet **n = realloc(sets, (size_t)c * sizeof *n);
        if (!n) return NULL;
        sets = n;
        set_cap = c;
    }
    if (set_n * 2 >= set_hash_cap && !rehash(set_hash_cap ? set_hash_cap * 2 : 128)) return NULL;
    ScatterSet *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    snprintf(s->path, sizeof s->path, "%s", data_path);
    snprintf(s->root, sizeof s->root, "%s", root);
    load(s);
    sets[set_n++] = s;
    unsigned j = hash_of(root, data_path) & (unsigned)(set_hash_cap - 1);
    while (set_hash[j]) j = (j + 1) & (unsigned)(set_hash_cap - 1);
    set_hash[j] = set_n;
    return s;
}

int ScatterSet_Count(const ScatterSet *s) { return s ? s->count : 0; }
const ScatterInstance *ScatterSet_Items(const ScatterSet *s) { return s ? s->items : NULL; }
unsigned ScatterSet_Version(const ScatterSet *s) { return s ? s->version : 0; }
bool ScatterSet_Dirty(const ScatterSet *s) { return s && s->dirty; }

bool ScatterSet_Save(ScatterSet *s) {
    if (!s) return false;
    size_t size = 12 + (size_t)s->count * sizeof(ScatterInstance);
    unsigned char *buf = malloc(size);
    if (!buf) return false;
    uint32_t ver = 1, count = (uint32_t)s->count;
    memcpy(buf, "ESCT", 4); memcpy(buf + 4, &ver, 4); memcpy(buf + 8, &count, 4);
    if (s->count) memcpy(buf + 12, s->items, (size_t)s->count * sizeof(ScatterInstance));
    char full[1024], folder[1024];
    full_path(s, full, sizeof full);
    snprintf(folder, sizeof folder, "%s", full);
    char *slash = strrchr(folder, '/');
    if (slash) { *slash = 0; SaveFile_MakeFolder(folder); }
    bool ok = SaveFileData(full, buf, (int)size);
    free(buf);
    if (ok) { s->dirty = false; forget_kept(s); }          // (saved by a game: that is what the file has now)
    else Log_Error("Scatter: cannot write %s", full);
    return ok;
}

int Scatter_SaveDirty(void) {
    int n = 0;
    for (int i = 0; i < set_n; i++) if (sets[i]->dirty && ScatterSet_Save(sets[i])) n++;
    return n;
}

static void touch(ScatterSet *s) { s->version++; s->dirty = true; }

void ScatterSet_Add(ScatterSet *s, ScatterInstance inst) {
    if (!s) return;
    keep(s);
    if (!grow(s, s->count + 1)) return;
    s->items[s->count++] = inst;
    touch(s);
}

void ScatterSet_Replace(ScatterSet *s, const ScatterInstance *items, int count) {
    if (!s || count < 0) return;
    keep(s);
    if (!grow(s, count)) return;
    if (count) memcpy(s->items, items, (size_t)count * sizeof *items);
    s->count = count;
    touch(s);
}

const char *ScatterSet_Path(const ScatterSet *s) { return s ? s->path : ""; }

void ScatterSet_Clear(ScatterSet *s) {
    if (!s || s->count == 0) return;
    keep(s);
    s->count = 0;
    touch(s);
}

int ScatterSet_Erase(ScatterSet *s, float x, float z, float radius) {
    if (!s || !(radius > 0.0f)) return 0;        // nothing to erase with no reach (or a negative or NaN one)
    keep(s);
    int kept = 0;
    float r2 = radius * radius;
    for (int i = 0; i < s->count; i++) {
        float dx = s->items[i].x - x, dz = s->items[i].z - z;
        if (dx * dx + dz * dz <= r2) continue;
        s->items[kept++] = s->items[i];
    }
    int removed = s->count - kept;
    if (removed) { s->count = kept; touch(s); }
    return removed;
}

// ---------- Chunks ----------

typedef struct { int cx, cz; ScatterInstance in; } Keyed;

static int by_chunk(const void *a, const void *b) {
    const Keyed *x = a, *y = b;
    if (x->cz != y->cz) return x->cz < y->cz ? -1 : 1;
    return x->cx < y->cx ? -1 : x->cx > y->cx;
}

static void build_chunks(ScatterSet *s) {
    free(s->sorted); free(s->chunks);
    s->sorted = NULL; s->chunks = NULL; s->chunk_count = 0;
    s->chunks_valid = true;
    s->chunk_version = s->version;
    if (s->count == 0) return;
    Keyed *k = malloc((size_t)s->count * sizeof *k);
    s->sorted = malloc((size_t)s->count * sizeof *s->sorted);
    s->chunks = malloc((size_t)s->count * sizeof *s->chunks);          // at most one per instance
    if (!k || !s->sorted || !s->chunks) { free(k); free(s->sorted); free(s->chunks); s->sorted = NULL; s->chunks = NULL; return; }
    for (int i = 0; i < s->count; i++) {
        k[i].in = s->items[i];
        k[i].cx = (int)floorf(s->items[i].x / SCATTER_CHUNK);
        k[i].cz = (int)floorf(s->items[i].z / SCATTER_CHUNK);
    }
    qsort(k, (size_t)s->count, sizeof *k, by_chunk);
    for (int i = 0; i < s->count; i++) {
        s->sorted[i] = k[i].in;
        bool fresh = i == 0 || k[i].cx != k[i - 1].cx || k[i].cz != k[i - 1].cz;
        if (fresh) {
            ScatterChunk *c = &s->chunks[s->chunk_count++];
            *c = (ScatterChunk){ .first = i, .count = 0, .min_x = 1e30f, .min_y = 1e30f, .min_z = 1e30f, .max_x = -1e30f, .max_y = -1e30f, .max_z = -1e30f };
        }
        ScatterChunk *c = &s->chunks[s->chunk_count - 1];
        c->count++;
        const ScatterInstance *p = &k[i].in;
        c->min_x = fminf(c->min_x, p->x); c->max_x = fmaxf(c->max_x, p->x);
        c->min_y = fminf(c->min_y, p->y); c->max_y = fmaxf(c->max_y, p->y);
        c->min_z = fminf(c->min_z, p->z); c->max_z = fmaxf(c->max_z, p->z);
    }
    free(k);
}

int ScatterSet_Chunks(ScatterSet *s, const ScatterChunk **out) {
    if (!s) { *out = NULL; return 0; }
    if (!s->chunks_valid || s->chunk_version != s->version) build_chunks(s);
    *out = s->chunks;
    return s->chunk_count;
}

const ScatterInstance *ScatterSet_Sorted(ScatterSet *s) {
    const ScatterChunk *c;
    ScatterSet_Chunks(s, &c);
    return s ? s->sorted : NULL;
}

// ---------- Placing by rules ----------

static float ground_y(const Terrain *terrain, float x, float z) { return terrain ? Terrain_HeightAt(terrain, x, z) : 0.0f; }

// A small deterministic generator (the same seed, the same forest, on every platform)
static uint32_t next(uint32_t *st) {
    uint32_t x = *st;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return *st = x ? x : 0x9E3779B9u;
}
static float unit(uint32_t *st) { return (float)(next(st) >> 8) / 16777216.0f; }

typedef struct { float x1, z1, x2, z2, cx, cz, r; bool circle; } Area;

static bool near_existing(const ScatterSet *s, float x, float z, float spacing) {
    // a linear search is fine for brush-sized fills; big fills pass spacing 0
    float s2 = spacing * spacing;
    for (int i = 0; i < s->count; i++) {
        float dx = s->items[i].x - x, dz = s->items[i].z - z;
        if (dx * dx + dz * dz < s2) return true;
    }
    return false;
}

static int fill(ScatterSet *s, const Terrain *terrain, Area a, const ScatterRules *r) {
    if (!s || !r || r->density <= 0) return 0;
    float w = a.x2 - a.x1, h = a.z2 - a.z1;
    float area = a.circle ? 3.14159265f * a.r * a.r : w * h;
    if (area <= 0) return 0;
    float expect = area * r->density / 100.0f;
    int want = (int)expect;
    uint32_t st = r->seed * 2654435761u + 12345u;
    if (!st) st = 1;
    if (unit(&st) < expect - (float)want) want++;               // the fraction, by chance
    float lo = r->min_scale > 0 ? r->min_scale : 1.0f, hi = r->max_scale >= lo ? r->max_scale : lo;
    float cos_max = cosf((r->max_slope > 0 ? r->max_slope : 90.0f) * 3.14159265f / 180.0f);
    int added = 0;
    for (int i = 0, tries = 0; i < want && tries < want * 8 + 16; tries++) {
        float x, z;
        if (a.circle) {                                          // uniform over the disc
            float ang = unit(&st) * 6.2831853f, rad = a.r * sqrtf(unit(&st));
            x = a.cx + cosf(ang) * rad; z = a.cz + sinf(ang) * rad;
        } else {
            x = a.x1 + unit(&st) * w; z = a.z1 + unit(&st) * h;
        }
        float yaw = unit(&st) * 6.2831853f, scale = lo + (hi - lo) * unit(&st);
        if (terrain && (!Terrain_Contains(terrain, x, z) || Terrain_IsHole(terrain, x, z))) continue;       // off the map, or over a hole
        float y = ground_y(terrain, x, z);
        if (r->max_height > r->min_height && (y < r->min_height || y > r->max_height)) continue;      // no range: any height
        if (terrain && Terrain_NormalAt(terrain, x, z).y < cos_max) continue;
        if (r->min_spacing > 0 && near_existing(s, x, z, r->min_spacing)) continue;
        ScatterInstance in = { x, y, z, yaw, scale };
        ScatterSet_Add(s, in);
        added++; i++;
    }
    return added;
}

int Scatter_FillRect(ScatterSet *s, const Terrain *terrain, float x1, float z1, float x2, float z2, const ScatterRules *r) {
    Area a = { fminf(x1, x2), fminf(z1, z2), fmaxf(x1, x2), fmaxf(z1, z2), 0, 0, 0, false };
    return fill(s, terrain, a, r);
}

int Scatter_FillCircle(ScatterSet *s, const Terrain *terrain, float cx, float cz, float radius, const ScatterRules *r) {
    Area a = { cx - radius, cz - radius, cx + radius, cz + radius, cx, cz, radius, true };
    return fill(s, terrain, a, r);
}

// ---------- For Lua ----------

static ScatterSet *set_of(const World *world, Entity entity) {
    ComponentId id = World_FindComponent(world, CScatterType.name);
    if (id == COMPONENT_NONE || !entity) return NULL;
    const CScatter *c = World_GetRaw(world, entity, id);
    return c ? Scatter_Get(NULL, c->data) : NULL;
}

int  Scatter_Count(const World *world, Entity entity) { return ScatterSet_Count(set_of(world, entity)); }
void Scatter_Add(const World *world, Entity entity, Vector3 p, float yaw, float scale) {
    ScatterSet_Add(set_of(world, entity), (ScatterInstance){ p.x, p.y, p.z, yaw, scale > 0 ? scale : 1.0f });
}
void Scatter_Clear(const World *world, Entity entity) { ScatterSet_Clear(set_of(world, entity)); }
int  Scatter_Erase(const World *world, Entity entity, Vector3 c, float radius) { return ScatterSet_Erase(set_of(world, entity), c.x, c.z, radius); }
bool Scatter_Save(const World *world, Entity entity) { return ScatterSet_Save(set_of(world, entity)); }

static ScatterRules rules(float density, float lo, float hi, float slope, float min_h, float max_h, float spacing, int seed) {
    return (ScatterRules){ density, lo, hi, slope, min_h, max_h, spacing, (uint32_t)seed };
}

int Scatter_Fill(const World *world, const Terrain *terrain, Entity entity, float x1, float z1, float x2, float z2,
                 float density, float lo, float hi, float slope, float min_h, float max_h, float spacing, int seed) {
    ScatterRules r = rules(density, lo, hi, slope, min_h, max_h, spacing, seed);
    return Scatter_FillRect(set_of(world, entity), terrain, x1, z1, x2, z2, &r);
}

int Scatter_FillCircle2(const World *world, const Terrain *terrain, Entity entity, Vector3 c, float radius,
                        float density, float lo, float hi, float slope, float min_h, float max_h, float spacing, int seed) {
    ScatterRules r = rules(density, lo, hi, slope, min_h, max_h, spacing, seed);
    return Scatter_FillCircle(set_of(world, entity), terrain, c.x, c.z, radius, &r);
}
