// Tile sets, tile maps and the TileMap component (tilemap.h)
#include "engine/tilemap.h"
#include "engine/assets.h"
#include "engine/log.h"
#include "engine/scene.h"
#include "engine/vfs.h"
#include "cJSON.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const FieldInfo fields[] = {
    REFLECT_FIELD(CTileMap, tileset, FIELD_ASSET, .tooltip = "A .tileset file: the tiles to draw with"),
    REFLECT_FIELD(CTileMap, map, FIELD_ASSET, .tooltip = "A .tilemap file: the cells"),
    REFLECT_FIELD(CTileMap, cell, FIELD_F32, .min = 0.05f, .max = 1000, .tooltip = "World units to a cell"),
    REFLECT_FIELD(CTileMap, tint, FIELD_COLOR),
    REFLECT_FIELD(CTileMap, layer, FIELD_I32, .tooltip = "Drawn with sprites' layers: higher is on top"),
    REFLECT_FIELD(CTileMap, order, FIELD_I32),
};
static const CTileMap defaults = { .cell = 1, .tint = { 255, 255, 255, 255 } };
const TypeInfo CTileMapType = REFLECT_NAMED_TYPE(CTileMap, "TileMap", fields, &defaults, .tooltip = "A layer of tiles in the XY plane");

// ---------- Files ----------

static cJSON *read_json(const char *path) {
    int size = 0;
    unsigned char *data = VirtualFiles_Exists(path) ? LoadFileData(path, &size) : NULL;
    cJSON *json = data ? cJSON_ParseWithLength((const char *)data, (size_t)size) : NULL;
    if (data) UnloadFileData(data);
    return json;
}

static bool write_json(cJSON *json, const char *path) {
    char *text = Scene_Text(json);
    cJSON_Delete(json);
    bool ok = text && SaveFileText(path, text);
    cJSON_free(text);
    return ok;
}

static int int_of(const cJSON *o, const char *key, int fallback) {
    const cJSON *n = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsNumber(n) ? n->valueint : fallback;
}

bool TileSet_Solid(const TileSet *set, int tile) {
    return tile >= 0 && tile < TILESET_TILES && (set->solid[tile / 8] >> (tile % 8) & 1);
}

void TileSet_SetSolid(TileSet *set, int tile, bool solid) {
    if (tile < 0 || tile >= TILESET_TILES) return;
    if (solid) set->solid[tile / 8] |= (uint8_t)(1 << (tile % 8));
    else set->solid[tile / 8] &= (uint8_t)~(1 << (tile % 8));
}

int TileSet_AutotileOf(const TileSet *set, int tile) {
    for (int i = 0; tile >= 0 && i < set->autotile_count; i++)
        for (int k = 0; k < 16; k++) if (set->autotiles[i].tiles[k] == tile) return i;
    return -1;
}

bool TileSet_Load(TileSet *set, const char *path) {
    memset(set, 0, sizeof *set);
    cJSON *json = read_json(path);
    if (!cJSON_IsObject(json)) {
        Log_Warning("Tile set: cannot read %s", path);
        cJSON_Delete(json);
        return false;
    }
    const char *texture = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json, "texture"));
    snprintf(set->texture, sizeof set->texture, "%s", texture ? texture : "");
    set->columns = int_of(json, "columns", 1);
    set->rows = int_of(json, "rows", 1);
    if (set->columns < 1) set->columns = 1;
    if (set->rows < 1) set->rows = 1;
    set->smooth = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "smooth"));
    const cJSON *item, *tile;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(json, "solid")) TileSet_SetSolid(set, item->valueint, true);
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(json, "autotiles")) {
        if (set->autotile_count == TILESET_AUTOTILES) break;
        Autotile *a = &set->autotiles[set->autotile_count++];
        const char *name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(item, "name"));
        snprintf(a->name, sizeof a->name, "%s", name ? name : "");
        int k = 0;
        cJSON_ArrayForEach(tile, cJSON_GetObjectItemCaseSensitive(item, "tiles")) if (k < 16) a->tiles[k++] = tile->valueint;
        while (k < 16) a->tiles[k++] = -1;
    }
    cJSON_Delete(json);
    return true;
}

bool TileSet_Save(const TileSet *set, const char *path) {
    cJSON *json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "texture", set->texture);
    cJSON_AddNumberToObject(json, "columns", set->columns);
    cJSON_AddNumberToObject(json, "rows", set->rows);
    if (set->smooth) cJSON_AddTrueToObject(json, "smooth");
    cJSON *solid = cJSON_AddArrayToObject(json, "solid");
    for (int i = 0; i < TILESET_TILES; i++) if (TileSet_Solid(set, i)) cJSON_AddItemToArray(solid, cJSON_CreateNumber(i));
    cJSON *autos = cJSON_AddArrayToObject(json, "autotiles");
    for (int i = 0; i < set->autotile_count; i++) {
        cJSON *a = cJSON_CreateObject();
        cJSON_AddItemToArray(autos, a);
        cJSON_AddStringToObject(a, "name", set->autotiles[i].name);
        cJSON_AddItemToObject(a, "tiles", cJSON_CreateIntArray(set->autotiles[i].tiles, 16));
    }
    return write_json(json, path);
}

// ---------- Cells ----------

static int floor_div(int v, int by) { return v >= 0 ? v / by : -((-v - 1) / by) - 1; }

static TileChunk *chunk_at(const TileData *d, int cx, int cy) {
    if (d->last < d->chunk_count && d->chunks[d->last]->x == cx && d->chunks[d->last]->y == cy) return d->chunks[d->last];
    for (int i = 0; i < d->chunk_count; i++)
        if (d->chunks[i]->x == cx && d->chunks[i]->y == cy) { ((TileData *)d)->last = i; return d->chunks[i]; }
    return NULL;
}

static TileChunk *add_chunk(TileData *d, int cx, int cy) {
    if (d->chunk_count == d->chunk_cap) {
        int cap = d->chunk_cap ? d->chunk_cap * 2 : 8;
        TileChunk **grown = realloc(d->chunks, sizeof *grown * (size_t)cap);
        if (!grown) return NULL;
        d->chunks = grown; d->chunk_cap = cap;
    }
    TileChunk *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->x = cx; c->y = cy;
    d->chunks[d->chunk_count++] = c;
    return c;
}

int TileData_Get(const TileData *d, int x, int y) {
    int cx = floor_div(x, TILE_CHUNK), cy = floor_div(y, TILE_CHUNK);
    const TileChunk *c = chunk_at(d, cx, cy);
    return c ? c->cells[(y - cy * TILE_CHUNK) * TILE_CHUNK + (x - cx * TILE_CHUNK)] - 1 : -1;
}

bool TileData_Set(TileData *d, int x, int y, int tile) {
    if (tile < -1 || tile >= TILESET_TILES) return false;
    int cx = floor_div(x, TILE_CHUNK), cy = floor_div(y, TILE_CHUNK);
    TileChunk *c = chunk_at(d, cx, cy);
    if (!c && (tile < 0 || !(c = add_chunk(d, cx, cy)))) return false;
    uint16_t *cell = &c->cells[(y - cy * TILE_CHUNK) * TILE_CHUNK + (x - cx * TILE_CHUNK)];
    if (*cell == (uint16_t)(tile + 1)) return false;
    *cell = (uint16_t)(tile + 1);
    d->changed = true;
    return true;
}

void TileData_Free(TileData *d) {
    for (int i = 0; i < d->chunk_count; i++) free(d->chunks[i]);
    free(d->chunks);
    memset(d, 0, sizeof *d);
}

bool TileData_Load(TileData *d, const char *path) {
    TileData_Free(d);
    if (!VirtualFiles_Exists(path)) return true;
    cJSON *json = read_json(path);
    if (!cJSON_IsObject(json)) {
        Log_Warning("Tile map: cannot read %s", path);
        cJSON_Delete(json);
        return false;
    }
    const cJSON *chunk, *cell;
    cJSON_ArrayForEach(chunk, cJSON_GetObjectItemCaseSensitive(json, "chunks")) {
        TileChunk *c = add_chunk(d, int_of(chunk, "x", 0), int_of(chunk, "y", 0));
        if (!c) break;
        int i = 0;
        cJSON_ArrayForEach(cell, cJSON_GetObjectItemCaseSensitive(chunk, "cells"))
            if (i < TILE_CHUNK * TILE_CHUNK) c->cells[i++] = (uint16_t)(cell->valueint > 0 && cell->valueint <= TILESET_TILES ? cell->valueint : 0);
    }
    cJSON_Delete(json);
    return true;
}

static int chunk_order(const void *a, const void *b) {
    const TileChunk *x = *(TileChunk *const *)a, *y = *(TileChunk *const *)b;
    return x->y != y->y ? (x->y < y->y ? -1 : 1) : x->x < y->x ? -1 : x->x > y->x;
}

bool TileData_Save(const TileData *d, const char *path) {
    // in a fixed order and without empty chunks, so the file only changes where the map did
    TileChunk **sorted = malloc(sizeof *sorted * (size_t)(d->chunk_count ? d->chunk_count : 1));
    if (!sorted) return false;
    memcpy(sorted, d->chunks, sizeof *sorted * (size_t)d->chunk_count);
    qsort(sorted, (size_t)d->chunk_count, sizeof *sorted, chunk_order);
    cJSON *json = cJSON_CreateObject();
    cJSON *chunks = cJSON_AddArrayToObject(json, "chunks");
    for (int i = 0; i < d->chunk_count; i++) {
        int values[TILE_CHUNK * TILE_CHUNK];
        bool any = false;
        for (int k = 0; k < TILE_CHUNK * TILE_CHUNK; k++) any |= (values[k] = sorted[i]->cells[k]) != 0;
        if (!any) continue;
        cJSON *c = cJSON_CreateObject();
        cJSON_AddItemToArray(chunks, c);
        cJSON_AddNumberToObject(c, "x", sorted[i]->x);
        cJSON_AddNumberToObject(c, "y", sorted[i]->y);
        cJSON_AddItemToObject(c, "cells", cJSON_CreateIntArray(values, TILE_CHUNK * TILE_CHUNK));
    }
    free(sorted);
    return write_json(json, path);
}

// ---------- Loaded files ----------

typedef struct { char name[128]; bool ok; TileSet set; } LoadedSet;
typedef struct { char name[128]; TileData data; } LoadedMap;
static LoadedSet **sets;
static LoadedMap **maps;
static int set_n, map_n;
static char root[1024];

void TileMaps_Clear(void) {
    for (int i = 0; i < set_n; i++) free(sets[i]);
    for (int i = 0; i < map_n; i++) { TileData_Free(&maps[i]->data); free(maps[i]); }
    free(sets); free(maps);
    sets = NULL; maps = NULL;
    set_n = map_n = 0;
}

void TileMaps_SetRoot(const char *project_root) {
    if (strcmp(root, project_root ? project_root : "") == 0) return;
    TileMaps_Clear();
    snprintf(root, sizeof root, "%s", project_root ? project_root : "");
}

const char *TileMaps_FullPath(const char *name) {
    static char full[1200];
    const char *rel = Asset_IsRef(name) ? Assets_Resolve(root, name) : name;
    if (!rel) rel = "";
    bool absolute = rel[0] == '/' || rel[0] == '\\' || (rel[0] && rel[1] == ':');
    if (absolute || !root[0]) snprintf(full, sizeof full, "%s", rel);
    else snprintf(full, sizeof full, "%s/%s", root, rel);
    return full;
}

TileSet *TileMaps_Set(const char *name) {
    if (!name || !name[0]) return NULL;
    for (int i = 0; i < set_n; i++) if (strcmp(sets[i]->name, name) == 0) return sets[i]->ok ? &sets[i]->set : NULL;
    LoadedSet **grown = realloc(sets, sizeof *grown * (size_t)(set_n + 1));
    if (!grown) return NULL;
    sets = grown;
    LoadedSet *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    sets[set_n++] = s;
    snprintf(s->name, sizeof s->name, "%s", name);
    s->ok = TileSet_Load(&s->set, TileMaps_FullPath(name));
    return s->ok ? &s->set : NULL;
}

TileData *TileMaps_Data(const char *name) {
    if (!name || !name[0]) return NULL;
    for (int i = 0; i < map_n; i++) if (strcmp(maps[i]->name, name) == 0) return &maps[i]->data;
    LoadedMap **grown = realloc(maps, sizeof *grown * (size_t)(map_n + 1));
    if (!grown) return NULL;
    maps = grown;
    LoadedMap *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    maps[map_n++] = m;
    snprintf(m->name, sizeof m->name, "%s", name);
    TileData_Load(&m->data, TileMaps_FullPath(name));
    return &m->data;
}

const TileData *TileMaps_Changed(int i, const char **name, bool *more) {
    *more = i + 1 < map_n;
    if (i >= map_n || !maps[i]->data.changed) return NULL;
    *name = maps[i]->name;
    return &maps[i]->data;
}

void TileMaps_Restore(const char *name, const TileChunk *chunks, int count) {
    TileData *d = TileMaps_Data(name);
    if (!d) return;
    TileData_Free(d);
    d->changed = true;
    for (int i = 0; i < count; i++) {
        TileChunk *c = add_chunk(d, chunks[i].x, chunks[i].y);
        if (!c) break;
        for (int k = 0; k < TILE_CHUNK * TILE_CHUNK; k++) c->cells[k] = chunks[i].cells[k] <= TILESET_TILES ? chunks[i].cells[k] : 0;
    }
}

void TileMaps_Reload(void) {
    for (int i = 0; i < map_n; i++)
        if (maps[i]->data.changed) TileData_Load(&maps[i]->data, TileMaps_FullPath(maps[i]->name));
}

// ---------- On entities ----------

static const CTileMap *map_of(const World *world, Entity e) {
    return World_GetRaw(world, e, World_FindComponent(world, "TileMap"));
}

bool TileMap_CellAt(const World *world, Entity e, Vector3 point, int *x, int *y) {
    const CTileMap *m = map_of(world, e);
    if (!m || m->cell <= 0) return false;
    Vector3 local = Vector3Transform(point, MatrixInvert(Scene_WorldMatrix(world, e)));
    *x = (int)floorf(local.x / m->cell);
    *y = (int)floorf(local.y / m->cell);
    return true;
}

int TileMap_Get(World *world, Entity e, int x, int y) {
    const CTileMap *m = map_of(world, e);
    const TileData *d = m ? TileMaps_Data(m->map) : NULL;
    return d ? TileData_Get(d, x, y) : -1;
}

bool TileMap_Set(World *world, Entity e, int x, int y, int tile) {
    const CTileMap *m = map_of(world, e);
    TileData *d = m ? TileMaps_Data(m->map) : NULL;
    return d && TileData_Set(d, x, y, tile);
}

void TileMap_Fill(World *world, Entity e, int x, int y, int width, int height, int tile) {
    if (width > 4096 || height > 4096) return;
    for (int j = 0; j < height; j++)
        for (int i = 0; i < width; i++) TileMap_Set(world, e, x + i, y + j, tile);
}

Vector2 TileMap_Cell(World *world, Entity e, Vector3 point) {
    int x = 0, y = 0;
    TileMap_CellAt(world, e, point, &x, &y);
    return (Vector2){ (float)x, (float)y };
}

bool TileMap_Solid(World *world, Entity e, int x, int y) {
    const CTileMap *m = map_of(world, e);
    const TileSet *set = m ? TileMaps_Set(m->tileset) : NULL;
    return set && TileSet_Solid(set, TileMap_Get(world, e, x, y));
}
