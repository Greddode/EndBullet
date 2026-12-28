#include "runtime/level_save.h"
#include "engine/log.h"
#include "engine/reflect.h"
#include "engine/scene.h"
#include "engine/voxelworld.h"
#include <cJSON.h>
#include <lauxlib.h>
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PIECE (16 * 1024 * 1024)       // DecompressData has a limit

// These have state that is not among their fields (stats and modifiers, a path, a crossfade): their bytes are kept too
static bool has_bytes(const char *type) { return strcmp(type, "Stats") == 0 || strcmp(type, "NavAgent") == 0 || strcmp(type, "Animator") == 0; }

// Any bytes, made smaller, as a list of strings
void LevelSave_PushBytes(lua_State *L, const char *bytes, size_t size) {
    lua_newtable(L);
    for (int i = 1; size; i++) {
        int part = size > PIECE ? PIECE : (int)size, packed = 0;
        unsigned char *small = CompressData((const unsigned char *)bytes, part, &packed);
        lua_pushlstring(L, small ? (const char *)small : "", small ? (size_t)packed : 0);
        lua_rawseti(L, -2, i);
        MemFree(small);
        bytes += part;
        size -= (size_t)part;
    }
}

// The bytes of such a list on the stack's top, and a 0 (free it). NULL: damaged
char *LevelSave_GetBytes(lua_State *L, size_t *size) {
    char *all = NULL;
    int top = lua_gettop(L);
    *size = 0;
    for (int i = 1; lua_istable(L, -1) && lua_rawgeti(L, -1, i) == LUA_TSTRING; i++) {
        size_t packed;
        const char *small = lua_tolstring(L, -1, &packed);
        int n = 0;
        unsigned char *part = DecompressData((const unsigned char *)small, (int)packed, &n);
        char *more = part && n > 0 ? realloc(all, *size + (size_t)n + 1) : NULL;
        if (more) { memcpy(more + *size, part, (size_t)n); *size += (size_t)n; more[*size] = 0; all = more; }
        MemFree(part);
        lua_pop(L, 1);
        if (!more) { free(all); return NULL; }
    }
    lua_settop(L, top);                                        // (off the nil after the last one)
    return all;
}

static int by_value(const void *a, const void *b) {
    Entity x = *(const Entity *)a, y = *(const Entity *)b;
    return x < y ? -1 : x > y;
}
static bool among(const Entity *sorted, int count, Entity e) { return count && bsearch(&e, sorted, (size_t)count, sizeof e, by_value); }

typedef struct { Entity e; const CHierarchy *h; } Place;

typedef struct { const World *world; const WorldCellsPark *cells; Entity *list; int count; } Found;

static void add_tree(Found *f, Entity e) {
    if (WorldCells_IsRoot(f->cells, e)) return;
    f->list[f->count++] = e;
    for (Entity c = Scene_FirstChild(f->world, e); c; c = Scene_NextSibling(f->world, c)) add_tree(f, c);
}

// The entities to keep, parents first
static bool find_entities(Found *f, const WorldPark *park, const Entity *in_tree, const CHierarchy *links, int link_count) {
    const World *world = f->world;
    if (!park) {
        f->list = malloc(sizeof *f->list * (size_t)(World_EntityCount(world) + 1));
        if (!f->list) return false;
        for (Entity r = Scene_FirstRoot(world); r; r = Scene_NextSibling(world, r)) add_tree(f, r);
        ComponentId hid = World_FindComponent(world, "Hierarchy");
        for (uint32_t i = 0; i < World_SlotCount(world); i++) {
            Entity e = World_EntityInSlot(world, i);
            if (e && !World_Has(world, e, hid)) f->list[f->count++] = e;
        }
        return true;
    }
    int n = 0;
    const Entity *all = World_ParkedEntities(park, &n);       // (parents first already)
    f->list = malloc(sizeof *f->list * (size_t)(n + 1));
    Entity *gone = malloc(sizeof *gone * (size_t)(n + 1));    // sorted: the cells' roots and what is under them
    Place *places = malloc(sizeof *places * (size_t)(link_count + 1));
    int gone_count = 0;
    if (f->list && gone && places) {
        for (int i = 0; i < link_count; i++) places[i] = (Place){ in_tree[i], &links[i] };
        qsort(places, (size_t)link_count, sizeof *places, by_value);
        for (int i = 0; i < n; i++) {
            const Place *p = bsearch(&all[i], places, (size_t)link_count, sizeof *places, by_value);
            if (!WorldCells_IsRoot(f->cells, all[i]) && !(p && p->h->parent && among(gone, gone_count, p->h->parent))) { f->list[f->count++] = all[i]; continue; }
            int at = gone_count++;
            for (; at > 0 && gone[at - 1] > all[i]; at--) gone[at] = gone[at - 1];
            gone[at] = all[i];
        }
    }
    bool ok = f->list && gone && places;
    free(gone);
    free(places);
    return ok;
}

static cJSON *hex(const void *bytes, size_t size) {
    static const char digits[] = "0123456789abcdef";
    while (size && ((const uint8_t *)bytes)[size - 1] == 0) size--;       // (mostly room not used)
    char *text = malloc(size * 2 + 1);
    if (!text) return NULL;
    for (size_t i = 0; i < size; i++) { uint8_t b = ((const uint8_t *)bytes)[i]; text[i * 2] = digits[b >> 4]; text[i * 2 + 1] = digits[b & 15]; }
    text[size * 2] = 0;
    cJSON *j = cJSON_CreateString(text);
    free(text);
    return j;
}

static void from_hex(const char *text, void *out, size_t size) {
    memset(out, 0, size);
    for (size_t i = 0; i < size && text[i * 2] && text[i * 2 + 1]; i++) {
        unsigned v = 0;
        if (sscanf(text + i * 2, "%2x", &v) != 1) return;
        ((uint8_t *)out)[i] = (uint8_t)v;
    }
}

void LevelSave_Push(lua_State *L, const World *world, const WorldPark *park, const WorldCellsPark *cells, Entity **list, int *count) {
    const Entity *in_tree = NULL;
    const CHierarchy *links = NULL;
    int link_count = World_ComponentData(world, park, World_FindComponent(world, "Hierarchy"), &in_tree, (const void **)&links);
    Found f = { .world = world, .cells = cells };
    lua_newtable(L);
    *list = NULL;
    *count = 0;
    if (!find_entities(&f, park, in_tree, links, link_count)) { free(f.list); Log_Error("Save: out of memory"); return; }
    cJSON *root = cJSON_CreateObject(), *entities = cJSON_AddArrayToObject(root, "entities"), *types = cJSON_AddObjectToObject(root, "components");
    for (int i = 0; i < f.count; i++) cJSON_AddItemToArray(entities, cJSON_CreateNumber(f.list[i]));
    qsort(f.list, (size_t)f.count, sizeof *f.list, by_value);
    for (int id = 0; id < World_ComponentTypeCount(world); id++) {
        const TypeInfo *type = World_ComponentType(world, (ComponentId)id);
        const Entity *whose;
        const void *data;
        int n = World_ComponentData(world, park, (ComponentId)id, &whose, &data);
        if (!n || strcmp(type->name, "WorldTransform") == 0) continue;     // (worked out again)
        cJSON *jt = cJSON_CreateObject(), *je = cJSON_AddArrayToObject(jt, "entities"), *jv = cJSON_AddArrayToObject(jt, "values");
        cJSON *jb = has_bytes(type->name) ? cJSON_AddArrayToObject(jt, "bytes") : NULL;
        if (jb) cJSON_AddNumberToObject(jt, "size", (double)type->size);
        for (int i = 0; i < n; i++) {
            if (!among(f.list, f.count, whose[i])) continue;
            const char *at = (const char *)data + type->size * (size_t)i;
            cJSON_AddItemToArray(je, cJSON_CreateNumber(whose[i]));
            cJSON_AddItemToArray(jv, Reflect_StateToJSON(type, at));
            if (jb) cJSON_AddItemToArray(jb, hex(at, type->size));
        }
        cJSON_AddItemToObject(types, type->name, jt);
    }
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (text) LevelSave_PushBytes(L, text, strlen(text));
    else { Log_Error("Save: out of memory"); lua_newtable(L); }
    lua_setfield(L, -2, "entities");
    cJSON_free(text);
    lua_newtable(L);
    ComponentId voxels = World_FindComponent(world, "VoxelWorld");
    const Entity *whose = NULL;
    const void *data;
    int n = voxels == COMPONENT_NONE ? 0 : World_ComponentData(world, park, voxels, &whose, &data);
    for (int i = 0; i < n; i++) {
        int size = 0;
        unsigned char *bytes = among(f.list, f.count, whose[i]) ? VoxelWorld_EditBytes(whose[i], &size) : NULL;
        if (!bytes) continue;
        LevelSave_PushBytes(L, (const char *)bytes, (size_t)size);
        lua_rawseti(L, -2, (lua_Integer)whose[i]);
        free(bytes);
    }
    lua_setfield(L, -2, "voxels");
    *list = f.list;
    *count = f.count;
}

static void make_components(World *world, const cJSON *jt) {
    ComponentId id = World_FindComponent(world, jt->string);
    if (id == COMPONENT_NONE) { Log_Warning("Load: this game has no component %s any more: it is left out", jt->string); return; }
    const TypeInfo *type = World_ComponentType(world, id);
    const cJSON *size = cJSON_GetObjectItem(jt, "size");
    const cJSON *e = cJSON_GetObjectItem(jt, "entities"), *v = cJSON_GetObjectItem(jt, "values"), *b = cJSON_GetObjectItem(jt, "bytes");
    e = e ? e->child : NULL;
    v = v ? v->child : NULL;
    b = b && size && size->valuedouble == (double)type->size ? b->child : NULL;
    for (; e && v; e = e->next, v = v->next, b = b ? b->next : NULL) {
        Entity entity = (Entity)e->valuedouble;
        void *data = World_IsAlive(world, entity) ? World_AddRaw(world, entity, id) : NULL;
        if (!data) continue;
        if (b && cJSON_IsString(b)) from_hex(b->valuestring, data, type->size);
        else Reflect_StateFromJSON(type, data, v);
    }
}

bool LevelSave_Make(lua_State *L, int idx, World *world, Entity **list, int *count) {
    int top = lua_gettop(L);
    idx = lua_absindex(L, idx);
    *list = NULL;
    *count = 0;
    size_t size;
    lua_getfield(L, idx, "entities");
    char *text = LevelSave_GetBytes(L, &size);
    cJSON *root = text ? cJSON_Parse(text) : NULL;
    free(text);
    lua_settop(L, top);
    const cJSON *entities = cJSON_GetObjectItem(root, "entities"), *types = cJSON_GetObjectItem(root, "components");
    if (!entities || !types) { cJSON_Delete(root); Log_Error("Load: the entities of a level in this saved game cannot be read"); return false; }
    int n = cJSON_GetArraySize(entities);
    Entity *made = malloc(sizeof *made * (size_t)(n + 1)), *parents = calloc((size_t)n + 1, sizeof *parents), *placed = malloc(sizeof *placed * (size_t)(n + 1));
    uint32_t *ids = calloc((size_t)n + 1, sizeof *ids);
    int lost = 0;
    if (made && parents && ids && placed) {
        for (const cJSON *e = entities->child; e; e = e->next) {
            Entity entity = (Entity)e->valuedouble;
            if (World_CreateEntityAt(world, entity)) made[(*count)++] = entity; else lost++;
        }
        // The tree: from the parents alone, in the order of the list
        const cJSON *tree = cJSON_GetObjectItem(types, "Hierarchy");
        const cJSON *e = cJSON_GetObjectItem(tree, "entities"), *v = cJSON_GetObjectItem(tree, "values");
        e = e ? e->child : NULL;
        v = v ? v->child : NULL;
        Place *places = malloc(sizeof *places * (size_t)(n + 1));
        CHierarchy *links = calloc((size_t)n + 1, sizeof *links);
        int link_count = 0, place_count = 0;
        for (; places && links && e && v && link_count < n; e = e->next, v = v->next) {
            Reflect_StateFromJSON(World_ComponentType(world, World_FindComponent(world, "Hierarchy")), &links[link_count], v);
            const cJSON *parent = cJSON_GetObjectItem(v, "parent"), *id = cJSON_GetObjectItem(v, "id");
            if (parent) links[link_count].parent = (Entity)parent->valuedouble;
            if (id) links[link_count].id = (uint32_t)id->valuedouble;
            places[link_count] = (Place){ (Entity)e->valuedouble, &links[link_count] };
            link_count++;
        }
        if (places && links) {
            qsort(places, (size_t)link_count, sizeof *places, by_value);
            for (int i = 0; i < *count; i++) {
                const Place *p = bsearch(&made[i], places, (size_t)link_count, sizeof *places, by_value);
                if (!p) continue;
                placed[place_count] = made[i];
                parents[place_count] = p->h->parent;
                ids[place_count++] = p->h->id;
            }
            Scene_PlaceTrees(world, placed, parents, ids, place_count);
        }
        free(places);
        free(links);
        for (const cJSON *t = types->child; t; t = t->next) if (strcmp(t->string, "Hierarchy") != 0) make_components(world, t);
        // World transforms: every entity with a Transform has one
        ComponentId tid = World_FindComponent(world, "Transform"), wid = World_FindComponent(world, "WorldTransform");
        for (int i = 0; i < *count; i++) if (World_Has(world, made[i], tid)) World_AddRaw(world, made[i], wid);
    }
    free(placed);
    free(parents);
    free(ids);
    cJSON_Delete(root);
    if (lost) Log_Error("Load: %d entities of this saved game could not be made", lost);
    if (lua_getfield(L, idx, "voxels") == LUA_TTABLE) {
        lua_pushnil(L);
        while (lua_next(L, top + 1)) {
            char *bytes = LevelSave_GetBytes(L, &size);
            if (bytes) VoxelWorld_KeepEdits((Entity)lua_tointeger(L, -2), bytes, (int)size);
            free(bytes);
            lua_pop(L, 1);
        }
    }
    lua_settop(L, top);
    *list = made;
    return made != NULL;
}
