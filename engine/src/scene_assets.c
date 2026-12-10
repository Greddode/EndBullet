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

static void walk(const World *w, Walk *k, FieldFn fn) {
    for (uint32_t s = 0; s < World_SlotCount(w); s++) {
        Entity e = World_EntityInSlot(w, s);
        if (!e) continue;
        ComponentId ids[MAX_COMPONENTS];
        int n = World_EntityComponents(w, e, ids, MAX_COMPONENTS);
        k->e = e;
        for (int i = 0; i < n && i < MAX_COMPONENTS; i++) {
            const TypeInfo *t = World_ComponentType(w, ids[i]);
            unsigned char *obj = World_GetRaw(w, e, ids[i]);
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

int Scene_MissingAssets(const World *w, const char *root, SceneMissingFn fn, void *user) {
    Walk k = { .root = root, .fn = fn, .user = user };
    if (w) walk(w, &k, check);
    return k.count;
}

static void retarget(Walk *k, const FieldInfo *f, char *value, const char *name) {
    (void)name;
    char moved[1024];
    if (Asset_IsRef(value) || !AssetDeps_MovedPath(value, k->from, k->to, moved, sizeof moved) || strlen(moved) >= f->size) return;
    memcpy(value, moved, strlen(moved) + 1);
    k->count++;
}

int Scene_RetargetPaths(World *w, const char *from, const char *to) {
    Walk k = { .from = from, .to = to };
    if (w && from && from[0] && to) walk(w, &k, retarget);
    return k.count;
}
