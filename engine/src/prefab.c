#include "engine/prefab.h"
#include "engine/scene.h"
#include "engine/assets.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "engine/reflect.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

#define NAMED_TYPE(T, nm, fields_, defaults_)                                      \
    { .name = (nm), .size = (uint32_t)sizeof(T), .align = (uint32_t)_Alignof(T),   \
      .fields = (fields_), .field_count = (int)(sizeof(fields_) / sizeof((fields_)[0])), \
      .defaults = (defaults_) }

static const FieldInfo prefab_fields[] = {
    REFLECT_FIELD(CPrefab, path, FIELD_ASSET, .flags = FIELD_READONLY, .tooltip = "The prefab file this entity is an instance of"),
};
const TypeInfo CPrefabType = NAMED_TYPE(CPrefab, "Prefab", prefab_fields, NULL);

ComponentId Prefab_Register(World *w) { return World_RegisterComponent(w, &CPrefabType); }

// ---------- Files ----------

static cJSON *entities(const cJSON *j) { return cJSON_GetObjectItemCaseSensitive(j, "entities"); }
static cJSON *comps(const cJSON *e) { return e ? cJSON_GetObjectItemCaseSensitive(e, "components") : NULL; }

cJSON *Prefab_ToJSON(const World *w, Entity root) {
    cJSON *j = Scene_ToJSON(w, &root, 1);
    cJSON *first = cJSON_GetArrayItem(entities(j), 0);
    if (first) cJSON_DeleteItemFromObjectCaseSensitive(comps(first), "Prefab");
    return j;
}

bool Prefab_Save(const World *w, Entity root, const char *path) {
    cJSON *j = Prefab_ToJSON(w, root);
    char *text = j ? cJSON_Print(j) : NULL;
    cJSON_Delete(j);
    bool ok = text && SaveFileText(path, text);
    cJSON_free(text);
    if (!ok) Log_Error("Prefab: could not write %s", path);
    return ok;
}

cJSON *Prefab_Load(const char *base, const char *ref) {
    const char *rel = Asset_IsRef(ref) ? Assets_Resolve(base, ref) : ref;
    if (!rel) { Log_Error("Prefab: unknown asset %s", ref); return NULL; }
    char path[1100];
    if (!base || !base[0] || rel[0] == '/') snprintf(path, sizeof path, "%s", rel);
    else snprintf(path, sizeof path, "%s/%s", base, rel);
    cJSON *j = Vfs_LoadJSON(path);
    if (!j) Log_Error("Prefab: could not read %s", path);
    return j;
}

Entity Prefab_Instantiate(World *w, const cJSON *prefab, const char *ref, Entity parent, Vector3 pos) {
    Entity root = ENTITY_NULL;
    if (!prefab || Scene_FromJSON(w, prefab, parent, &root, 1) < 1 || !root) return ENTITY_NULL;
    CTransform *t = World_GetRaw(w, root, World_FindComponent(w, "Transform"));
    if (t) t->position = pos;
    CPrefab *p = World_AddRaw(w, root, Prefab_Register(w));
    if (p) snprintf(p->path, sizeof p->path, "%s", ref ? ref : "");
    return root;
}

Entity Prefab_Spawn(World *w, const char *base, const char *ref, Entity parent, Vector3 pos) {
    cJSON *j = Prefab_Load(base, ref);
    Entity e = Prefab_Instantiate(w, j, ref, parent, pos);
    cJSON_Delete(j);
    return e;
}

// ---------- Merging ----------

// A value: the new one unless the instance changed it from the old. Lists (vectors, colors)
// and objects merge item by item, so overriding a position's y keeps a new x.
static cJSON *merge_value(const cJSON *inst, const cJSON *old, const cJSON *nw) {
    if (!old || cJSON_Compare(inst, old, true)) return cJSON_Duplicate(nw, true);
    if (cJSON_IsArray(inst) && cJSON_IsArray(old) && cJSON_IsArray(nw) && cJSON_GetArraySize(inst) == cJSON_GetArraySize(old) &&
        cJSON_GetArraySize(old) == cJSON_GetArraySize(nw)) {
        cJSON *out = cJSON_CreateArray();
        for (int i = 0; out && i < cJSON_GetArraySize(nw); i++)
            cJSON_AddItemToArray(out, merge_value(cJSON_GetArrayItem(inst, i), cJSON_GetArrayItem(old, i), cJSON_GetArrayItem(nw, i)));
        return out;
    }
    if (!cJSON_IsObject(inst) || !cJSON_IsObject(old) || !cJSON_IsObject(nw)) return cJSON_Duplicate(inst, true);
    cJSON *out = cJSON_Duplicate(nw, true);
    for (const cJSON *f = inst->child; f && out; f = f->next) {
        const cJSON *of = cJSON_GetObjectItemCaseSensitive(old, f->string);
        const cJSON *nf = cJSON_GetObjectItemCaseSensitive(nw, f->string);
        if (of && !nf) continue;                                  // gone from the prefab
        cJSON *v = nf ? merge_value(f, of, nf) : cJSON_Duplicate(f, true);
        cJSON_DeleteItemFromObjectCaseSensitive(out, f->string);
        if (v) cJSON_AddItemToObject(out, f->string, v);
    }
    return out;
}

static void put(cJSON *obj, const char *key, cJSON *item) {
    cJSON_DeleteItemFromObjectCaseSensitive(obj, key);
    if (item) cJSON_AddItemToObject(obj, key, item);
}

// One entity's components. inst / old may be NULL (no such entity in them).
static cJSON *merge_comps(const cJSON *inst, const cJSON *old, const cJSON *nw, bool root, bool revert) {
    cJSON *out = cJSON_Duplicate(nw, true);
    if (!inst || !out) return out;
    for (const cJSON *c = inst->child; c; c = c->next) {
        const cJSON *oc = cJSON_GetObjectItemCaseSensitive(old, c->string);
        const cJSON *nc = cJSON_GetObjectItemCaseSensitive(nw, c->string);
        bool own = root && (strcmp(c->string, "Transform") == 0 || strcmp(c->string, "Prefab") == 0);
        if (own) put(out, c->string, cJSON_Duplicate(c, true));
        else if (revert) continue;
        else if (!nc) { if (!oc) put(out, c->string, cJSON_Duplicate(c, true)); }    // added here; or gone from the prefab
        else if (!oc) put(out, c->string, cJSON_Duplicate(c, true));                   // both added it: the instance's
        else put(out, c->string, merge_value(c, oc, nc));
    }
    if (revert || !old) return out;
    for (const cJSON *c = old->child; c; c = c->next)              // removed here: stays removed
        if (!cJSON_GetObjectItemCaseSensitive(inst, c->string)) cJSON_DeleteItemFromObjectCaseSensitive(out, c->string);
    return out;
}

static int num(const cJSON *o, const char *key) {
    const cJSON *n = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsNumber(n) ? n->valueint : 0;
}

cJSON *Prefab_Merge(const cJSON *instance, const cJSON *old_base, const cJSON *new_base) {
    const cJSON *ie = entities(instance), *oe = entities(old_base), *ne = entities(new_base);
    bool revert = old_base == NULL;
    int ni = cJSON_GetArraySize(ie), no = revert ? ni : cJSON_GetArraySize(oe), nn = cJSON_GetArraySize(ne);
    cJSON *out = cJSON_CreateObject();
    cJSON_AddNumberToObject(out, "format", num(new_base, "format"));
    cJSON *list = cJSON_AddArrayToObject(out, "entities");
    for (int i = 0; i < nn; i++) {
        const cJSON *n = cJSON_GetArrayItem(ne, i);
        const cJSON *in = i < ni ? cJSON_GetArrayItem(ie, i) : NULL;
        const cJSON *o = !revert && i < no ? cJSON_GetArrayItem(oe, i) : NULL;
        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "id", i + 1);
        cJSON_AddItemToObject(e, "components", merge_comps(comps(in), comps(o), comps(n), i == 0, revert));
        cJSON_AddNumberToObject(e, "parent", num(n, "parent"));
        cJSON_AddItemToArray(list, e);
    }
    // Entities the instance added (after the prefab's own): kept, renumbered to follow
    for (int i = no; !revert && i < ni && nn > 0; i++) {
        cJSON *e = cJSON_Duplicate(cJSON_GetArrayItem(ie, i), true);
        int parent = num(e, "parent");
        parent = parent > no ? parent - no + nn : (parent > nn ? 1 : parent);
        put(e, "id", cJSON_CreateNumber(i - no + nn + 1));
        put(e, "parent", cJSON_CreateNumber(parent < 1 ? 1 : parent));
        cJSON_AddItemToArray(list, e);
    }
    return out;
}

Entity Prefab_Update(World *w, Entity instance, const cJSON *old_base, const cJSON *new_base) {
    cJSON *now = Scene_ToJSON(w, &instance, 1);
    cJSON *merged = Prefab_Merge(now, old_base, new_base);
    cJSON_Delete(now);
    Entity parent = Scene_Parent(w, instance), next = Scene_NextSibling(w, instance), root = ENTITY_NULL;
    Scene_DestroyTree(w, instance);
    if (Scene_FromJSON(w, merged, parent, &root, 1) >= 1 && root && next) Scene_SetParent(w, root, parent, next, false);
    cJSON_Delete(merged);
    return root;
}
