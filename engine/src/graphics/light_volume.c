// Baked light boxes (engine/light_volume.h): the component, and its files kept in memory. environment.c draws with them.
#include "graphics/light_volume.h"
#include "engine/log.h"
#include "engine/scene.h"
#include "engine/vfs.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const FieldInfo fields[] = {
    REFLECT_FIELD(CLightVolume, size, FIELD_VEC3, .step = 0.1f, .tooltip = "The box it lights, metres"),
    REFLECT_FIELD(CLightVolume, spacing, FIELD_F32, .min = 0.1f, .max = 50, .step = 0.05f,
                  .tooltip = "Metres between the points where light is kept. Closer shows more detail and bakes slower. Walls thinner than half of it can let light through"),
    REFLECT_FIELD(CLightVolume, blend, FIELD_F32, .min = 0, .max = 100, .step = 0.05f, .tooltip = "Metres over which it fades in from the box's walls"),
    REFLECT_FIELD(CLightVolume, intensity, FIELD_F32, .min = 0, .max = 8, .step = 0.01f),
    REFLECT_FIELD(CLightVolume, detail, FIELD_F32, .min = 0, .max = 1, .step = 0.01f,
                  .tooltip = "Metres between fine points on the surfaces: sharp shadows of baked lamps and dark corners. 0.05 is sharp, 0 is off. Halving it takes four times as long and as much memory"),
    REFLECT_FIELD(CLightVolume, bounces, FIELD_I32, .min = 0, .max = 8, .tooltip = "How often light bounces from surface to surface"),
    REFLECT_FIELD(CLightVolume, rays, FIELD_I32, .min = 32, .max = 4096, .step = 32, .tooltip = "Rays from each point: more is smoother and bakes slower"),
    REFLECT_FIELD(CLightVolume, data, FIELD_ASSET, .tooltip = "The baked light; Bake makes it"),
};

static const CLightVolume defaults = { .size = { 12, 5, 12 }, .spacing = 1, .blend = 0.5f, .intensity = 1, .detail = 0.05f, .bounces = 3, .rays = 256 };

const TypeInfo CLightVolumeType = REFLECT_NAMED_TYPE(CLightVolume, "LightVolume", fields, &defaults,
                                                     .tooltip = "Baked light: bounces, shaded corners and baked lamps for everything inside its box");

int LightVolume_Points(const CLightVolume *v, const Matrix *m, int out[3]) {
    float len[3] = { fabsf(v->size.x) * Vector3Length((Vector3){ m->m0, m->m1, m->m2 }), fabsf(v->size.y) * Vector3Length((Vector3){ m->m4, m->m5, m->m6 }),
                     fabsf(v->size.z) * Vector3Length((Vector3){ m->m8, m->m9, m->m10 }) };
    for (float step = fmaxf(v->spacing, 0.05f);; step *= 1.1f) {
        for (int i = 0; i < 3; i++) out[i] = (int)Clamp(ceilf(len[i] / step - 0.01f), 1, 1e6f) + 1;
        if (out[0] <= 256 && out[1] <= 256 && out[2] <= 256 && out[0] * out[1] * out[2] <= LIGHT_VOLUME_POINTS) break;
    }
    return out[0] * out[1] * out[2];
}

Vector3 LightVolume_Decode(const uint8_t t[4]) {
    float k = t[3] ? ldexpf(1.0f / 255.0f, t[3] - (t[3] >= 160 ? 192 : 128)) : 0;
    return (Vector3){ t[0] * k, t[1] * k, t[2] * k };
}

void LightVolume_Encode(Vector3 c, uint8_t t[4]) {
    float top = fmaxf(c.x, fmaxf(c.y, c.z));
    if (!(top > 1e-9f)) { t[0] = t[1] = t[2] = 0; t[3] = 97; return; }
    int e;
    frexpf(fminf(top, 60000.0f), &e);
    float k = ldexpf(255.0f, -e);
    t[0] = (uint8_t)Clamp(c.x * k + 0.5f, 0, 255); t[1] = (uint8_t)Clamp(c.y * k + 0.5f, 0, 255); t[2] = (uint8_t)Clamp(c.z * k + 0.5f, 0, 255);
    t[3] = (uint8_t)(e < -30 ? 98 : e + 128);
}

// ---------- Files ----------

#define MAGIC 0x314C4245u        // "EBL1"
#define MAGIC_FINE 0x324C4245u   // "EBL2": the same, then a Fine, the index and the tiles
typedef struct { int32_t cells[3], tiles; float cell; } Fine;
typedef struct { uint32_t magic; int32_t n[3]; float offset; } Header;
typedef struct { char full[1024]; long mtime; double looked; LightGrid grid; unsigned stamp; bool ok; } File;
static File    *files;
static int      file_n, file_cap;
static unsigned stamps;

static size_t index_size(const int cells[3]) { return (size_t)cells[0] * (size_t)cells[1] * (size_t)cells[2] * 3 * 2 * sizeof(uint16_t); }
#define TILE_SIZE (LIGHT_TILE * LIGHT_TILE * 4)

void LightGrid_Free(LightGrid *g) {
    free(g->texel); free(g->index); free(g->tile);
    *g = (LightGrid){ 0 };
}

bool LightGrid_Save(const LightGrid *g, const char *full) {
    char tmp[1040];
    snprintf(tmp, sizeof tmp, "%s.tmp", full);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    const Fine fine = { { g->cells[0], g->cells[1], g->cells[2] }, g->tiles, g->cell };
    Header h = { g->tiles ? MAGIC_FINE : MAGIC, { g->n[0], g->n[1], g->n[2] }, g->offset };
    size_t size = (size_t)g->n[0] * (size_t)g->n[1] * (size_t)g->n[2] * 24;
    bool ok = fwrite(&h, sizeof h, 1, f) == 1 && fwrite(g->texel, 1, size, f) == size;
    if (ok && g->tiles)
        ok = fwrite(&fine, sizeof fine, 1, f) == 1 && fwrite(g->index, 1, index_size(g->cells), f) == index_size(g->cells) &&
             fwrite(g->tile, TILE_SIZE, (size_t)g->tiles, f) == (size_t)g->tiles;
    ok = fclose(f) == 0 && ok;
    if (ok) { remove(full); ok = rename(tmp, full) == 0; }       // Windows' rename does not replace
    if (!ok) remove(tmp);
    for (int i = 0; i < file_n; i++) { files[i].stamp = 0; files[i].looked = -10; }       // (a second bake in the same second has the same time)
    return ok;
}

static bool load_fine(LightGrid *g, const unsigned char *data, size_t size) {
    Fine h;
    memcpy(&h, data, sizeof h);
    double cells = 1;
    for (int i = 0; i < 3; i++) { if (h.cells[i] < 1 || h.cells[i] > 4096) return false; cells *= h.cells[i]; }
    if (cells > 1 << 22 || h.tiles < 1 || h.tiles > LIGHT_VOLUME_TILES || !(h.cell > 0)) return false;
    const size_t index = index_size(h.cells), tiles = (size_t)h.tiles * TILE_SIZE;
    if (size != sizeof h + index + tiles) return false;
    g->index = malloc(index);
    g->tile = malloc(tiles);
    if (!g->index || !g->tile) return false;
    memcpy(g->index, data + sizeof h, index);
    memcpy(g->tile, data + sizeof h + index, tiles);
    for (size_t i = 0; i < index / 2; i++) if (g->index[i] > h.tiles) return false;
    memcpy(g->cells, h.cells, sizeof h.cells);
    g->tiles = h.tiles;
    g->cell = h.cell;
    return true;
}

static void load(File *f) {
    LightGrid_Free(&f->grid);
    f->ok = false;
    f->stamp = ++stamps;
    size_t size = 0;
    unsigned char *data = VirtualFiles_ReadFile(f->full, &size);
    Header h;
    if (data && size > sizeof h) {
        memcpy(&h, data, sizeof h);
        bool sane = h.magic == MAGIC || h.magic == MAGIC_FINE;
        for (int i = 0; i < 3; i++) sane = sane && h.n[i] >= 2 && h.n[i] <= 256;
        size_t want = sane ? (size_t)h.n[0] * (size_t)h.n[1] * (size_t)h.n[2] * 24 : 0;
        if (sane && want <= (size_t)LIGHT_VOLUME_POINTS * 24 && (h.magic == MAGIC ? size == sizeof h + want : size > sizeof h + want + sizeof(Fine)) && (f->grid.texel = malloc(want))) {
            memcpy(f->grid.n, h.n, sizeof h.n);
            f->grid.offset = h.offset;
            memcpy(f->grid.texel, data + sizeof h, want);
            f->ok = h.magic == MAGIC || load_fine(&f->grid, data + sizeof h + want, size - sizeof h - want);
        }
    }
    if (data) VirtualFiles_Free(data);
    if (!f->ok) Log_Warning("LightVolume: cannot read %s; bake it again", f->full);
}

static const File *file_of(const char *full) {
    double now = GetTime();
    File *f = NULL;
    for (int i = 0; i < file_n && !f; i++) if (strcmp(files[i].full, full) == 0) f = &files[i];
    if (!f) {
        if (file_n == file_cap) {
            int cap = file_cap ? file_cap * 2 : 8;
            File *grown = realloc(files, sizeof *files * (size_t)cap);
            if (!grown) return NULL;
            files = grown; file_cap = cap;
        }
        f = &files[file_n++];
        memset(f, 0, sizeof *f);
        snprintf(f->full, sizeof f->full, "%s", full);
    } else if (now - f->looked < 1.0) return f;
    f->looked = now;
    long mtime = VirtualFiles_ModTime(full);
    if (!f->stamp || mtime != f->mtime) { f->mtime = mtime; load(f); }
    return f;
}

void LightVolume_Unload(void) {
    for (int i = 0; i < file_n; i++) LightGrid_Free(&files[i].grid);
    free(files);
    files = NULL;
    file_n = file_cap = 0;
}

// ---------- In use ----------

bool LightVolume_Any(const World *world) {
    ComponentId id = world ? World_FindComponent(world, CLightVolumeType.name) : COMPONENT_NONE;
    if (id == COMPONENT_NONE) return false;
    bool any = false;
    for (Query q = World_Query((World *)world, &id, 1); Query_Next(&q);) if (((const CLightVolume *)q.data[0])->data[0]) any = true;
    return any;
}

int LightVolume_Gather(const World *world, ModelCache *c, Vector3 eye, LightBox out[LIGHT_VOLUMES]) {
    ComponentId ids[] = { World_FindComponent(world, CLightVolumeType.name), World_FindComponent(world, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return 0;
    float dist[LIGHT_VOLUMES];
    int n = 0;
    for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q);) {
        const CLightVolume *v = q.data[0];
        if (!v->data[0] || v->intensity <= 0) continue;
        Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
        LightBox b = { .entity = q.entity, .v = v, .pos = { m.m12, m.m13, m.m14 }, .axis = { { m.m0, m.m1, m.m2 }, { m.m4, m.m5, m.m6 }, { m.m8, m.m9, m.m10 } } };
        float size[3] = { v->size.x, v->size.y, v->size.z }, half[3], out2 = 0;
        for (int i = 0; i < 3; i++) {
            half[i] = fabsf(size[i]) * Vector3Length(b.axis[i]) * 0.5f;
            b.axis[i] = Vector3Normalize(b.axis[i]);
            float d = fmaxf(fabsf(Vector3DotProduct(Vector3Subtract(eye, b.pos), b.axis[i])) - half[i], 0);
            out2 += d * d;
        }
        b.half = (Vector3){ half[0], half[1], half[2] };
        int at = n;                                      // kept in order of distance, the furthest falls off
        while (at > 0 && dist[at - 1] > out2) at--;
        if (at == LIGHT_VOLUMES) continue;
        int last = n < LIGHT_VOLUMES ? n : LIGHT_VOLUMES - 1;
        for (int i = last; i > at; i--) { out[i] = out[i - 1]; dist[i] = dist[i - 1]; }
        out[at] = b; dist[at] = out2;
        if (n < LIGHT_VOLUMES) n++;
    }
    int kept = 0;
    for (int i = 0; i < n; i++) {
        char full[1024];
        ModelCache_FullPath(c, out[i].v->data, full, sizeof full);
        const File *f = file_of(full);
        if (!f || !f->ok) continue;
        out[i].stamp = f->stamp;
        out[kept++] = out[i];
    }
    for (int i = 0; i < kept; i++) {                     // (looked up once all are loaded: the list may have moved)
        char full[1024];
        ModelCache_FullPath(c, out[i].v->data, full, sizeof full);
        out[i].grid = &file_of(full)->grid;
    }
    for (int i = 1; i < kept; i++)                       // the smallest first
        for (int k = i; k > 0 && out[k].half.x * out[k].half.y * out[k].half.z < out[k - 1].half.x * out[k - 1].half.y * out[k - 1].half.z; k--) {
            LightBox t = out[k]; out[k] = out[k - 1]; out[k - 1] = t;
        }
    return kept;
}
