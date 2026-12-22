// A scene's asset fields: the ones that are missing, and moving paths (scene.h).
#include "engine/scene.h"
#include "engine/assets.h"
#include "engine/asset_deps.h"
#include <stdio.h>
#include <string.h>

#define MAX_COMPONENTS 64

typedef struct {
    Entity e;
    const char *root, *from, *to;
    SceneMissingFn fn;
    void *user;
    int count;
} Walk;

typedef void (*FieldFn)(Walk *k, const FieldInfo *f, char *value, const char *name);

static void fields(Walk *k, const TypeInfo *t, unsigned char *obj, const char *prefix, FieldFn fn) {
    for (int i = 0; i < t->field_count; i++) {
        const FieldInfo *f = &t->fields[i];
        char name[160];
        snprintf(name, sizeof name, "%s.%s", prefix, f->name);
        if (f->kind == FIELD_STRUCT && f->type) fields(k, f->type, obj + f->offset, name, fn);
        else if (f->kind == FIELD_ASSET && obj[f->offset]) fn(k, f, (char *)obj + f->offset, name);
    }
}

static void walk(const World *world, Walk *k, FieldFn fn) {
    for (uint32_t s = 0; s < World_SlotCount(world); s++) {
        Entity entity = World_EntityInSlot(world, s);
        if (!entity) continue;
        ComponentId ids[MAX_COMPONENTS];
        int n = World_EntityComponents(world, entity, ids, MAX_COMPONENTS);
        k->e = entity;
        for (int i = 0; i < n && i < MAX_COMPONENTS; i++) {
            const TypeInfo *t = World_ComponentType(world, ids[i]);
            unsigned char *obj = World_GetRaw(world, entity, ids[i]);
            if (t && obj) fields(k, t, obj, t->name, fn);
        }
    }
}

static void check(Walk *k, const FieldInfo *f, char *value, const char *name) {
    (void)f;
    const char *problem = Assets_Problem(k->root, value);
    if (!problem) return;
    k->count++;
    if (k->fn) k->fn(k->e, name, value, problem, k->user);
}

int Scene_MissingAssets(const World *world, const char *root, SceneMissingFn fn, void *user) {
    Walk k = { .root = root, .fn = fn, .user = user };
    if (world) walk(world, &k, check);
    return k.count;
}

static void retarget(Walk *k, const FieldInfo *f, char *value, const char *name) {
    (void)name;
    char moved[1024];
    if (Asset_IsRef(value) || !AssetDependencies_MovedPath(value, k->from, k->to, moved, sizeof moved) || strlen(moved) >= f->size) return;
    memcpy(value, moved, strlen(moved) + 1);
    k->count++;
}

int Scene_RetargetPaths(World *world, const char *from, const char *to) {
    Walk k = { .from = from, .to = to };
    if (world && from && from[0] && to) walk(world, &k, retarget);
    return k.count;
}
