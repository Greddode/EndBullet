#include "engine/prefab.h"
#include "engine/scene.h"
#include "engine/assets.h"
#include "engine/vfs.h"
#include "engine/migrate.h"
#include "engine/log.h"
#include "engine/reflect.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const FieldInfo prefab_fields[] = {
    REFLECT_FIELD(CPrefab, path, FIELD_ASSET, .flags = FIELD_READONLY, .tooltip = "The prefab file this entity is an instance of"),
};
const TypeInfo CPrefabType = REFLECT_NAMED_TYPE(CPrefab, "Prefab", prefab_fields, NULL);

ComponentId Prefab_Register(World *world) { return World_RegisterComponent(world, &CPrefabType); }

// ---------- Files ----------

static cJSON *entities(const cJSON *j) { return cJSON_GetObjectItemCaseSensitive(j, "entities"); }
static cJSON *comps(const cJSON *e) { return e ? cJSON_GetObjectItemCaseSensitive(e, "components") : NULL; }

cJSON *Prefab_ToJSON(const World *world, Entity root) {
    cJSON *j = Scene_ToJSON(world, &root, 1);
    cJSON *first = cJSON_GetArrayItem(entities(j), 0);
    if (first) cJSON_DeleteItemFromObjectCaseSensitive(comps(first), "Prefab");
    return j;
}

bool Prefab_Save(const World *world, Entity root, const char *path) {
    cJSON *j = Prefab_ToJSON(world, root);
    char *text = Scene_Text(j);
    cJSON_Delete(j);
    bool ok = text && SaveFileText(path, text);
    cJSON_free(text);
    if (!ok) Log_Error("Prefab: could not write %s", path);
    return ok;
}

cJSON *Prefab_LoadRaw(const char *base, const char *ref) {
    const char *rel = Asset_IsRef(ref) ? Assets_Resolve(base, ref) : ref;
    if (!rel) { Log_Error("Prefab: unknown asset %s", ref); return NULL; }
    char path[1100];
    if (!base || !base[0] || rel[0] == '/') snprintf(path, sizeof path, "%s", rel);
    else snprintf(path, sizeof path, "%s/%s", base, rel);
    cJSON *j = VirtualFiles_LoadJSON(path);
    if (!j) Log_Error("Prefab: could not read %s", path);
    else if (Migrate_FormatOf(j) < SCENE_FORMAT) Migrate_JSON(MIGRATE_SCENE, j);   // so merges compare like with like
    return j;
}

const char *Prefab_VariantOf(const cJSON *file) {
    const cJSON *v = file ? cJSON_GetObjectItemCaseSensitive(file, "variant") : NULL;
    const cJSON *of = v ? cJSON_GetObjectItemCaseSensitive(v, "of") : NULL;
    return cJSON_IsString(of) && of->valuestring[0] ? of->valuestring : NULL;
}

#define VARIANT_DEPTH 8

static cJSON *load_resolved(const char *base, const char *ref, int depth) {
    cJSON *j = Prefab_LoadRaw(base, ref);
    const char *of = Prefab_VariantOf(j);
    if (!j || !of) return j;
    cJSON *snap = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "variant"), "base");
    cJSON *cur = depth < VARIANT_DEPTH ? load_resolved(base, of, depth + 1) : NULL;
    if (depth >= VARIANT_DEPTH) Log_Error("Prefab: %s is a variant of variants more than %d deep (a loop?)", ref, VARIANT_DEPTH);
    cJSON *out = NULL;
    if (cur && snap) out = Prefab_Merge(j, snap, cur);
    else if (!cur) Log_Error("Prefab: the base of variant %s (%s) cannot be read: it loads as it was saved", ref, of);
    if (!out) {                                   // as saved: the file's own entities
        out = cJSON_Duplicate(j, true);
        cJSON_DeleteItemFromObjectCaseSensitive(out, "variant");
    }
    cJSON_Delete(cur);
    cJSON_Delete(j);
    return out;
}

cJSON *Prefab_Load(const char *base, const char *ref) { return load_resolved(base, ref, 0); }

cJSON *Prefab_MakeVariant(const cJSON *resolved, const char *base_ref, const cJSON *base_resolved) {
    cJSON *out = cJSON_Duplicate(resolved, true);
    if (!out) return NULL;
    cJSON_DeleteItemFromObjectCaseSensitive(out, "variant");
    cJSON *v = cJSON_AddObjectToObject(out, "variant");
    if (!v) { cJSON_Delete(out); return NULL; }
    cJSON_AddStringToObject(v, "of", base_ref ? base_ref : "");
    cJSON_AddItemToObject(v, "base", cJSON_Duplicate(base_resolved, true));
    return out;
}

Entity Prefab_Instantiate(World *world, const cJSON *prefab, const char *ref, Entity parent, Vector3 pos) {
    Entity root = ENTITY_NULL;
    if (!prefab || Scene_FromJSON(world, prefab, parent, &root, 1) < 1 || !root) return ENTITY_NULL;
    Scene_NewIds(world, root);                  // each instance's entities have their own
    CTransform *t = World_GetRaw(world, root, World_FindComponent(world, "Transform"));
    if (t) t->position = pos;
    CPrefab *p = World_AddRaw(world, root, Prefab_Register(world));
    if (p) snprintf(p->path, sizeof p->path, "%s", ref ? ref : "");
    return root;
}

Entity Prefab_Spawn(World *world, const char *base, const char *ref, Entity parent, Vector3 pos) {
    cJSON *j = Prefab_Load(base, ref);
    Entity entity = Prefab_Instantiate(world, j, ref, parent, pos);
    cJSON_Delete(j);
    return entity;
}

// ---------- Ids ----------
// Merging works on entities numbered by their place in the list (1, 2, 3 ...): the same
// place in a prefab and in an instance is the same entity, whatever their ids.

typedef uint32_t (*Renumber)(uint32_t id, void *user);

static uint32_t id_of(const cJSON *j) {
    return cJSON_IsNumber(j) && j->valuedouble >= 1 && j->valuedouble <= 0x7FFFFFFF ? (uint32_t)j->valuedouble : 0;
}

static void renumber_number(cJSON *j, Renumber fn, void *user) {
    uint32_t id = id_of(j);
    if (id) cJSON_SetNumberValue(j, fn(id, user));
}

// Every entity field of an object described by t
static void renumber_object(const TypeInfo *t, cJSON *o, Renumber fn, void *user, int depth) {
    if (!t || !o || depth > 8) return;
    for (int i = 0; i < t->field_count; i++) {
        const FieldInfo *f = &t->fields[i];
        if (f->kind != FIELD_ENTITY && f->kind != FIELD_STRUCT) continue;
        cJSON *v = cJSON_GetObjectItemCaseSensitive(o, f->name);
        if (!v) continue;
        if (f->kind == FIELD_STRUCT) renumber_object(f->type, v, fn, user, depth + 1);
        else if (cJSON_IsArray(v)) for (cJSON *c = v->child; c; c = c->next) renumber_number(c, fn, user);
        else renumber_number(v, fn, user);
    }
}

// "parent" (through parent_fn) and every entity reference (through fn) of each entity
static void renumber_refs(cJSON *doc, Renumber parent_fn, Renumber fn, void *user) {
    for (cJSON *e = entities(doc) ? entities(doc)->child : NULL; e; e = e->next) {
        cJSON *parent = cJSON_GetObjectItemCaseSensitive(e, "parent");
        if (parent) renumber_number(parent, parent_fn, user);
        for (cJSON *c = comps(e) ? comps(e)->child : NULL; c; c = c->next)
            renumber_object(Reflect_Find(c->string), c, fn, user, 0);
    }
}

typedef struct { uint32_t *ids; int count; } Ids;

static uint32_t id_to_place(uint32_t id, void *user) {
    const Ids *m = user;
    for (int i = 0; i < m->count; i++) if (m->ids[i] == id) return (uint32_t)i + 1;
    return 0;
}

static uint32_t place_to_id(uint32_t place, void *user) {
    const Ids *m = user;
    return place >= 1 && (int)place <= m->count ? m->ids[place - 1] : 0;
}

static void set_ids(cJSON *doc, const Ids *m) {
    int i = 0;
    for (cJSON *e = entities(doc) ? entities(doc)->child : NULL; e && i < m->count; e = e->next, i++) {
        cJSON *id = cJSON_GetObjectItemCaseSensitive(e, "id");
        if (id) cJSON_SetNumberValue(id, m->ids[i]);
    }
}

static Ids ids_in(const cJSON *doc) {
    int n = cJSON_GetArraySize(entities(doc)), i = 0;
    Ids m = { calloc((size_t)(n ? n : 1), sizeof(uint32_t)), 0 };
    if (!m.ids) return m;
    m.count = n;
    for (const cJSON *e = entities(doc) ? entities(doc)->child : NULL; e; e = e->next, i++)
        m.ids[i] = id_of(cJSON_GetObjectItemCaseSensitive(e, "id"));
    return m;
}

// A copy of doc with ids 1, 2, 3 ...; *out_ids (may be NULL) gets the ids it had
static cJSON *by_place(const cJSON *doc, Ids *out_ids) {
    cJSON *copy = cJSON_Duplicate(doc, true);
    Ids m = ids_in(doc);
    renumber_refs(copy, id_to_place, id_to_place, &m);
    int i = 0;
    for (cJSON *e = entities(copy) ? entities(copy)->child : NULL; e; e = e->next, i++) {
        cJSON_DeleteItemFromObjectCaseSensitive(e, "id");
        cJSON_AddNumberToObject(e, "id", i + 1);
    }
    if (out_ids) *out_ids = m;
    else free(m.ids);
    return copy;
}

static bool taken(const uint32_t *ids, int n, uint32_t id) {
    for (int i = 0; i < n; i++) if (ids[i] == id) return true;
    return false;
}

// From places to the ids wanted (0 or a repeat: a new one)
static void from_place(cJSON *doc, Ids *want) {
    for (int i = 0; i < want->count; i++)
        while (!want->ids[i] || taken(want->ids, i, want->ids[i])) want->ids[i] = Scene_RandomId();
    renumber_refs(doc, place_to_id, place_to_id, want);
    set_ids(doc, want);
}

void Prefab_KeepIds(cJSON *doc, const cJSON *from) {
    Ids own, theirs = ids_in(from);
    cJSON *placed = by_place(doc, &own);
    for (int i = 0; i < own.count && i < theirs.count; i++) if (theirs.ids[i]) own.ids[i] = theirs.ids[i];
    if (placed && entities(placed)) {
        from_place(placed, &own);
        cJSON_ReplaceItemInObjectCaseSensitive(doc, "entities", cJSON_DetachItemFromObjectCaseSensitive(placed, "entities"));
    }
    cJSON_Delete(placed);
    free(own.ids);
    free(theirs.ids);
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

// An instance's places, as they will be in the merged result: entities it added move to
// follow the new prefab's; a place the prefab no longer has becomes the root or nothing
typedef struct { int old_count, new_count; } Shift;

static uint32_t shift_ref(uint32_t p, void *user) {
    const Shift *s = user;
    if ((int)p > s->old_count) return (uint32_t)((int)p - s->old_count + s->new_count);
    return (int)p > s->new_count ? 0 : p;
}

static uint32_t shift_parent(uint32_t p, void *user) {
    uint32_t q = shift_ref(p, user);
    return q ? q : 1;
}

cJSON *Prefab_Merge(const cJSON *instance, const cJSON *old_base, const cJSON *new_base) {
    bool revert = old_base == NULL;
    Ids own, fresh;
    cJSON *inst = by_place(instance, &own), *old = revert ? NULL : by_place(old_base, NULL), *now = by_place(new_base, &fresh);
    const cJSON *ie = entities(inst), *oe = entities(old), *ne = entities(now);
    int ni = cJSON_GetArraySize(ie), no = revert ? ni : cJSON_GetArraySize(oe), nn = cJSON_GetArraySize(ne);
    if (!revert) {
        Shift shift = { no, nn };
        renumber_refs(inst, shift_parent, shift_ref, &shift);
    }
    cJSON *out = cJSON_CreateObject();
    cJSON_AddNumberToObject(out, "format", num(new_base, "format"));
    cJSON *list = cJSON_AddArrayToObject(out, "entities");
    for (int i = 0; i < nn; i++) {
        const cJSON *n = cJSON_GetArrayItem(ne, i);
        const cJSON *in = i < ni && i < no ? cJSON_GetArrayItem(ie, i) : NULL;   // past no: added by the instance
        const cJSON *o = !revert && i < no ? cJSON_GetArrayItem(oe, i) : NULL;
        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "id", i + 1);
        cJSON_AddNumberToObject(e, "parent", num(n, "parent"));
        cJSON_AddItemToObject(e, "components", merge_comps(comps(in), comps(o), comps(n), i == 0, revert));
        cJSON_AddItemToArray(list, e);
    }
    // Entities the instance added (after the prefab's own): kept, numbered to follow
    for (int i = no; !revert && i < ni && nn > 0; i++) {
        cJSON *e = cJSON_Duplicate(cJSON_GetArrayItem(ie, i), true);
        if (num(e, "parent") < 1) put(e, "parent", cJSON_CreateNumber(1));
        put(e, "id", cJSON_CreateNumber(i - no + nn + 1));
        cJSON_AddItemToArray(list, e);
    }
    // Back to real ids: the instance's where it has the entity, else the prefab's
    Ids want = { NULL, cJSON_GetArraySize(list) };
    want.ids = calloc((size_t)(want.count ? want.count : 1), sizeof *want.ids);
    if (want.ids) {
        for (int i = 0; i < want.count; i++) {
            if (i < nn) want.ids[i] = i < no && i < own.count ? own.ids[i] : i < fresh.count ? fresh.ids[i] : 0;
            else want.ids[i] = own.ids[i - nn + no];
        }
        from_place(out, &want);
    }
    free(want.ids);
    free(own.ids);
    free(fresh.ids);
    cJSON_Delete(inst);
    cJSON_Delete(old);
    cJSON_Delete(now);
    return out;
}

Entity Prefab_Update(World *world, Entity instance, const cJSON *old_base, const cJSON *new_base) {
    cJSON *now = Scene_ToJSON(world, &instance, 1);
    cJSON *merged = Prefab_Merge(now, old_base, new_base);
    cJSON_Delete(now);
    Entity parent = Scene_Parent(world, instance), next = Scene_NextSibling(world, instance), root = ENTITY_NULL;
    Scene_DestroyTree(world, instance);
    if (Scene_FromJSON(world, merged, parent, &root, 1) >= 1 && root && next) Scene_SetParent(world, root, parent, next, false);
    cJSON_Delete(merged);
    return root;
}
