// What changed in a terrain since its file was read, for a saved game (terrain.h, "Changes"): the blocks of samples that differ
// from the file, and the overlays and decals, which no file has.
#include "world/terrain_internal.h"
#include "engine/log.h"
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CHANGES_MAGIC 0x48435254u        // "TRCH"
#define BLOCKS_END    0xFFFFFFFFu
enum { HEIGHTS = 1, SPLAT4 = 2, HOLES = 4, SPLAT = 8 };         // SPLAT4: the first four layers, as saves of before 0.5 have them

void terrain_put(TerrainBytes *out, const void *data, size_t size) {
    if (out->failed || !size) return;
    if (out->size + size > out->cap) {
        size_t cap = out->cap ? out->cap : 4096;
        while (cap < out->size + size) cap *= 2;
        uint8_t *more = realloc(out->bytes, cap);
        if (!more) { out->failed = true; return; }
        out->bytes = more;
        out->cap = cap;
    }
    memcpy(out->bytes + out->size, data, size);
    out->size += size;
}
static void put_u32(TerrainBytes *out, uint32_t v) {
    const uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    terrain_put(out, b, 4);
}

static int block_side(const Terrain *t, int at) { return t->n - at < UNDO_BLOCK ? t->n - at : UNDO_BLOCK; }

// Is a block's part of an array of n * n items the same in both?
static bool same(const void *a, const void *b, size_t item, int n, int x0, int z0, int w, int d) {
    for (int z = z0; z < z0 + d; z++) {
        size_t at = ((size_t)z * (size_t)n + (size_t)x0) * item;
        if (memcmp((const char *)a + at, (const char *)b + at, (size_t)w * item) != 0) return false;
    }
    return true;
}

static void put_rows(TerrainBytes *out, const void *from, size_t item, int n, int x0, int z0, int w, int d) {
    for (int z = z0; z < z0 + d; z++) terrain_put(out, (const char *)from + ((size_t)z * (size_t)n + (size_t)x0) * item, (size_t)w * item);
}

// The blocks of one map (or region) that are not as in its file; without a file, not as in flat ground
static void put_map(TerrainBytes *out, const Terrain *t, int region, const char *path) {
    Terrain *was = path[0] ? Terrain_Load(path) : NULL;
    if (was && (was->sw || was->cells != t->cells)) { Terrain_Free(was); was = NULL; }
    if (!was) was = Terrain_Create(t->cells, t->spacing);
    if (!was) { out->failed = true; return; }
    for (int z0 = 0; z0 < t->n; z0 += UNDO_BLOCK)
        for (int x0 = 0; x0 < t->n; x0 += UNDO_BLOCK) {
            int w = block_side(t, x0), d = block_side(t, z0);
            uint32_t what = 0;
            if (!same(t->h, was->h, sizeof *t->h, t->n, x0, z0, w, d)) what |= HEIGHTS;
            if (!same(t->splat, was->splat, sizeof *t->splat, t->n, x0, z0, w, d)) what |= SPLAT;
            if (!same(t->hole, was->hole, 1, t->n, x0, z0, w, d)) what |= HOLES;
            if (!what) continue;
            put_u32(out, (uint32_t)region);
            put_u32(out, (uint32_t)x0); put_u32(out, (uint32_t)z0);
            put_u32(out, what);
            if (what & HEIGHTS) put_rows(out, t->h, sizeof *t->h, t->n, x0, z0, w, d);
            if (what & SPLAT) put_rows(out, t->splat, sizeof *t->splat, t->n, x0, z0, w, d);
            if (what & HOLES) put_rows(out, t->hole, 1, t->n, x0, z0, w, d);
        }
    Terrain_Free(was);
}

unsigned char *Terrain_SaveChanges(const Terrain *terrain, const char *path, size_t *size) {
    *size = 0;
    if (!terrain || (!Terrain_IsDirty(terrain) && !terrain->overlays && !terrain->tints_changed)) return NULL;
    TerrainBytes out = { 0 };
    put_u32(&out, CHANGES_MAGIC);
    put_u32(&out, (uint32_t)Terrain_Regions(terrain));
    put_u32(&out, (uint32_t)Terrain_RegionCells(terrain));
    size_t empty = out.size;
    if (!terrain->sw) {
        if (terrain->dirty) put_map(&out, terrain, 0, path ? path : "");
    } else {
        char file[TERRAIN_REGION_PATH_MAX];
        for (int i = 0; i < Terrain_Regions(terrain) * Terrain_Regions(terrain); i++) {
            const Terrain *r = ts_changed_region(terrain, i, file, sizeof file);
            if (r) put_map(&out, r, i, file);
        }
    }
    bool ground = out.size > empty;
    put_u32(&out, BLOCKS_END);
    bool drawn = terrain_overlay_write(terrain, &out);
    if (terrain->tints_changed) {                          // last, and left out when they are the file's: older saves end here
        terrain_put(&out, terrain->layer_tint, sizeof terrain->layer_tint);
        drawn = true;
    }
    if (out.failed) Log_Error("Terrain: out of memory: what changed in the ground is not saved");
    if (out.failed || (!ground && !drawn)) { free(out.bytes); return NULL; }
    *size = out.size;
    return out.bytes;
}

static bool get_rows(ByteReader *in, void *to, size_t item, int n, int x0, int z0, int w, int d) {
    for (int z = z0; z < z0 + d; z++) Bytes_Get(in, (char *)to + ((size_t)z * (size_t)n + (size_t)x0) * item, (int)((size_t)w * item));
    return in->ok;
}

static bool get_block(ByteReader *in, Terrain *t, uint32_t what, int x0, int z0) {
    int w = block_side(t, x0), d = block_side(t, z0);
    if (what & HEIGHTS) {
        if (!get_rows(in, t->h, sizeof *t->h, t->n, x0, z0, w, d)) return false;
        for (int z = z0; z < z0 + d; z++)
            for (int x = x0; x < x0 + w; x++) {
                float *h = &t->h[(size_t)z * (size_t)t->n + (size_t)x];
                if (!isfinite(*h)) *h = 0;
                if (*h < t->min_h) t->min_h = *h;
                if (*h > t->max_h) t->max_h = *h;
            }
    }
    if ((what & SPLAT) && !get_rows(in, t->splat, sizeof *t->splat, t->n, x0, z0, w, d)) return false;
    if (what & SPLAT4) {
        for (int z = z0; z < z0 + d; z++)
            for (int x = x0; x < x0 + w; x++) {
                TerrainWeights *k = &t->splat[(size_t)z * (size_t)t->n + (size_t)x];
                memset(k, 0, sizeof *k);
                Bytes_Get(in, k->w, 4);
            }
        if (!in->ok) return false;
    }
    if (what & HOLES) {
        uint8_t now[UNDO_BLOCK * UNDO_BLOCK];
        Bytes_Get(in, now, w * d);
        if (!in->ok) return false;
        for (int i = 0; i < w * d; i++) {
            uint8_t *k = &t->hole[(size_t)(z0 + i / w) * (size_t)t->n + (size_t)(x0 + i % w)], hole = now[i] != 0;
            t->hole_cells += (int)hole - (int)(*k != 0);
            *k = hole;
        }
    }
    t->dirty = true;                                       // not as in its file: the next saved game has it too
    terrain_mark_rect(t, x0, z0, x0 + w - 1, z0 + d - 1);
    return true;
}

bool Terrain_LoadChanges(Terrain *terrain, const void *bytes, size_t size) {
    if (!terrain || !bytes || size > INT_MAX) return false;
    ByteReader in = Bytes_Reader(bytes, (int)size);
    if (Bytes_U32(&in) != CHANGES_MAGIC) return false;
    uint32_t regions = Bytes_U32(&in), cells = Bytes_U32(&in);
    if (!in.ok) return false;
    if (regions != (uint32_t)Terrain_Regions(terrain) || cells != (uint32_t)Terrain_RegionCells(terrain)) {
        Log_Warning("Terrain: its size is not what it was when the game was saved: the changes made to it are left out");
        return false;
    }
    int last = -1;
    Terrain *t = NULL;
    for (;;) {
        uint32_t region = Bytes_U32(&in);
        if (!in.ok) return false;
        if (region == BLOCKS_END) break;
        uint32_t x0 = Bytes_U32(&in), z0 = Bytes_U32(&in), what = Bytes_U32(&in);
        if (!in.ok || region >= regions * regions || x0 > cells || z0 > cells || x0 % UNDO_BLOCK || z0 % UNDO_BLOCK) return false;
        if ((int)region != last) {
            if (terrain->sw && t) ts_region_changed(terrain, last);
            last = (int)region;
            t = terrain->sw ? ts_region_loaded(terrain, last) : terrain;
            if (!t) return false;
        }
        if (!get_block(&in, t, what, (int)x0, (int)z0)) return false;
    }
    if (terrain->sw && t) ts_region_changed(terrain, last);
    if (!terrain_overlay_read(terrain, &in)) return false;
    if (in.pos < in.len) {
        Color tints[TERRAIN_LAYERS];
        int count = in.len - in.pos >= (int)sizeof tints ? TERRAIN_LAYERS : 4;          // (saves of before 0.5: four)
        Bytes_Get(&in, tints, count * 4);
        if (!in.ok) return false;
        for (int i = 0; i < count; i++) Terrain_SetLayerTint(terrain, i, tints[i]);
    }
    return true;
}
