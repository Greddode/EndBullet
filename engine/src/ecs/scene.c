#include "engine/scene.h"
#include "engine/stats.h"
#include "gameplay/content.h"
#include "engine/lighting.h"
#include "engine/particles.h"
#include "engine/sky.h"
#include "engine/scatter.h"
#include "engine/audio.h"
#include "engine/water.h"
#include "engine/gui.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "engine/script.h"
#include "engine/prefab.h"
#include "engine/physics.h"
#include "engine/character.h"
#include "engine/migrate.h"
#include "cJSON.h"
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- Core component descriptions ----------

static const FieldInfo name_fields[] = {
    REFLECT_FIELD(CName, text, FIELD_STRING, .tooltip = "What the Scene panel calls it"),
};
static const FieldInfo transform_fields[] = {
    REFLECT_FIELD(CTransform, position, FIELD_VEC3, .step = 0.1f, .tooltip = "Metres from the parent"),
    REFLECT_FIELD(CTransform, rotation, FIELD_QUAT),
    REFLECT_FIELD(CTransform, scale, FIELD_VEC3, .step = 0.05f),
};
static const FieldInfo world_fields[] = {
    REFLECT_FIELD(CWorldTransform, matrix, FIELD_VEC4, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const FieldInfo hierarchy_fields[] = {
    REFLECT_FIELD(CHierarchy, parent,       FIELD_ENTITY, .flags = FIELD_HIDDEN),
    REFLECT_FIELD(CHierarchy, first_child,  FIELD_ENTITY, .flags = FIELD_HIDDEN),
    REFLECT_FIELD(CHierarchy, next_sibling, FIELD_ENTITY, .flags = FIELD_HIDDEN),
    REFLECT_FIELD(CHierarchy, prev_sibling, FIELD_ENTITY, .flags = FIELD_HIDDEN),
};
static const FieldInfo model_fields[] = {
    REFLECT_FIELD(CModel, path, FIELD_ASSET, .tooltip = "A model file in the project: .glb, .gltf, .obj or .fbx"),
    REFLECT_FIELD(CModel, tint, FIELD_COLOR),
    REFLECT_FIELD(CModel, material, FIELD_ASSET, .tooltip = "A .mat for every slot (empty: the model's own, or its import slots)"),
};

static const FieldInfo camera_fields[] = {
    REFLECT_FIELD(CCamera, fov, FIELD_F32, .min = 10, .max = 150, .step = 0.5f, .tooltip = "Vertical field of view, degrees"),
    REFLECT_FIELD(CCamera, main, FIELD_BOOL, .tooltip = "The game looks through this camera"),
};
static const FieldInfo terrain_fields[] = {
    REFLECT_FIELD(CTerrain, path, FIELD_ASSET, .tooltip = "The .terrain file, relative to the project"),
};
static const FieldInfo animator_fields[] = {
    REFLECT_FIELD(CAnimator, clip, FIELD_STRING, .tooltip = "The clip to play, by name (empty: the model's first clip)"),
    REFLECT_FIELD(CAnimator, speed, FIELD_F32, .min = -10, .max = 10, .step = 0.05f, .tooltip = "1 = as made"),
    REFLECT_FIELD(CAnimator, loop, FIELD_BOOL, .tooltip = "Repeat; otherwise it holds the last frame"),
    REFLECT_FIELD(CAnimator, playing, FIELD_BOOL),
    REFLECT_FIELD(CAnimator, time, FIELD_F32, .flags = FIELD_READONLY | FIELD_TRANSIENT, .tooltip = "Seconds into the clip"),
};
static const CAnimator animator_defaults = { "", 1.0f, true, true, 0.0f, "", 0.0f, 0.0f, 0.0f };
static const FieldInfo socket_fields[] = {
    REFLECT_FIELD(CSocket, bone, FIELD_STRING, .tooltip = "The bone, by name, of the parent's animated Model"),
};
static const CSocket socket_defaults = { "" };
static const FieldInfo viewmodel_fields[] = {
    REFLECT_FIELD(CViewModel, fov, FIELD_F32, .min = 20, .max = 120, .step = 1, .tooltip = "Its own vertical field of view, degrees"),
    REFLECT_FIELD(CViewModel, shadows, FIELD_BOOL, .tooltip = "It casts a shadow into the world"),
};
static const CViewModel viewmodel_defaults = { 60.0f, true };
static const CCamera camera_defaults = { 60.0f, true };
static const CTerrain terrain_defaults = { "terrain/main.terrain" };

static const CTransform transform_defaults = { { 0, 0, 0 }, { 0, 0, 0, 1 }, { 1, 1, 1 } };
static const CWorldTransform world_defaults = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } };
static const CModel model_defaults = { .tint = { 255, 255, 255, 255 } };

const TypeInfo CNameType           = REFLECT_NAMED_TYPE(CName, "Name", name_fields, NULL);
const TypeInfo CTransformType      = REFLECT_NAMED_TYPE(CTransform, "Transform", transform_fields, &transform_defaults);
const TypeInfo CWorldTransformType = REFLECT_NAMED_TYPE(CWorldTransform, "WorldTransform", world_fields, &world_defaults);
const TypeInfo CHierarchyType      = REFLECT_NAMED_TYPE(CHierarchy, "Hierarchy", hierarchy_fields, NULL);
const TypeInfo CModelType          = REFLECT_NAMED_TYPE(CModel, "Model", model_fields, &model_defaults, .tooltip = "Draws a model file");
const TypeInfo CCameraType         = REFLECT_NAMED_TYPE(CCamera, "Camera", camera_fields, &camera_defaults, .tooltip = "A view into the scene; the main one is what the game shows");
const TypeInfo CTerrainType        = REFLECT_NAMED_TYPE(CTerrain, "Terrain", terrain_fields, &terrain_defaults);
const TypeInfo CSocketType         = REFLECT_NAMED_TYPE(CSocket, "Socket", socket_fields, &socket_defaults, .tooltip = "Pins this entity to a bone of its parent's animated model");
const TypeInfo CViewModelType      = REFLECT_NAMED_TYPE(CViewModel, "ViewModel", viewmodel_fields, &viewmodel_defaults, .tooltip = "Drawn in first person: over the world, with its own field of view");
const TypeInfo CAnimatorType       = REFLECT_NAMED_TYPE(CAnimator, "Animator", animator_fields, &animator_defaults, .tooltip = "Plays the Model's animation clips");

SceneIds Scene_Register(World *w) {
    SceneIds ids;
    ids.name            = World_RegisterComponent(w, &CNameType);
    ids.transform       = World_RegisterComponent(w, &CTransformType);
    ids.world_transform = World_RegisterComponent(w, &CWorldTransformType);
    ids.hierarchy       = World_RegisterComponent(w, &CHierarchyType);
    ids.model           = World_RegisterComponent(w, &CModelType);
    ids.camera          = World_RegisterComponent(w, &CCameraType);
    ids.terrain         = World_RegisterComponent(w, &CTerrainType);
    ids.animator        = World_RegisterComponent(w, &CAnimatorType);
    World_RegisterComponent(w, &CSocketType);
    World_RegisterComponent(w, &CViewModelType);
    Script_Register(w);
    Prefab_Register(w);
    World_RegisterComponent(w, &CColliderType);     // physics and characters: so scenes load them
    World_RegisterComponent(w, &CRigidBodyType);    // everywhere (not Physics_Register: it calls this)
    Character_Register(w);
    World_RegisterComponent(w, &CLightType);
    World_RegisterComponent(w, &CParticlesType);
    World_RegisterComponent(w, &CStatsType);
    World_RegisterComponent(w, &CContentRefType);
    World_RegisterComponent(w, &CGridCellType);
    World_RegisterComponent(w, &CSkyType);
    World_RegisterComponent(w, &CScatterType);
    World_RegisterComponent(w, &CAudioSourceType);
    World_RegisterComponent(w, &CAudioListenerType);
    World_RegisterComponent(w, &CWaterType);
    Gui_Register(w);                                // UI elements (gui.h)
    return ids;
}

// The ids in a world that has them (a const world cannot register; it looks them up)
static SceneIds ids_of(const World *w) {
    SceneIds ids;
    ids.name            = World_FindComponent(w, "Name");
    ids.transform       = World_FindComponent(w, "Transform");
    ids.world_transform = World_FindComponent(w, "WorldTransform");
    ids.hierarchy       = World_FindComponent(w, "Hierarchy");
    ids.model           = World_FindComponent(w, "Model");
    ids.camera          = World_FindComponent(w, "Camera");
    ids.terrain         = World_FindComponent(w, "Terrain");
    ids.animator        = World_FindComponent(w, "Animator");
    return ids;
}

void Scene_Animate(World *w, float dt) {
    ComponentId id = World_FindComponent(w, "Animator");
    if (id == COMPONENT_NONE) return;
    ComponentId ids[] = { id };
    for (Query q = World_Query(w, ids, 1); Query_Next(&q);) {
        CAnimator *a = q.data[0];
        if (!a->playing) continue;
        a->time += dt * a->speed;
        if (a->fade > 0) {
            a->from_time += dt * a->speed;
            a->fade_time += dt;
            if (a->fade_time >= a->fade) { a->fade = a->fade_time = 0; a->from[0] = 0; }
        }
    }
}

bool Animator_Play(World *w, Entity e, const char *clip, float fade) {
    CAnimator *a = World_GetRaw(w, e, World_FindComponent(w, "Animator"));
    if (!a) return false;
    if (!clip) clip = "";
    if (strcmp(a->clip, clip) == 0) { a->playing = true; return true; }
    if (fade > 0 && a->playing) {
        // fading again mid-fade: the clip on its way in becomes the one going out
        snprintf(a->from, sizeof a->from, "%s", a->clip);
        a->from_time = a->time;
        a->fade = fade;
        a->fade_time = 0;
    } else {
        a->from[0] = 0;
        a->fade = a->fade_time = 0;
    }
    snprintf(a->clip, sizeof a->clip, "%s", clip);
    a->time = 0;
    a->playing = true;
    return true;
}

const char *Animator_Clip(const World *w, Entity e) {
    const CAnimator *a = World_GetRaw(w, e, World_FindComponent(w, "Animator"));
    return a ? a->clip : "";
}

bool Animator_Fading(const World *w, Entity e) {
    const CAnimator *a = World_GetRaw(w, e, World_FindComponent(w, "Animator"));
    return a && a->fade > 0;
}

static SceneBoneFn bone_fn;
static void       *bone_user;
void Scene_SetBoneResolver(SceneBoneFn fn, void *user) { bone_fn = fn; bone_user = user; }

Entity Scene_MainCamera(const World *w, Camera3D *out) {
    ComponentId ids[] = { World_FindComponent(w, "Camera"), World_FindComponent(w, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return ENTITY_NULL;
    Entity best = ENTITY_NULL;
    const CCamera *cam = NULL;
    const CWorldTransform *wt = NULL;
    for (Query q = World_Query((World *)w, ids, 2); Query_Next(&q);) {
        const CCamera *c = q.data[0];
        if (best && !(c->main && !cam->main)) continue;
        best = q.entity; cam = c; wt = q.data[1];
    }
    if (best && out) {
        const Matrix m = wt->matrix;
        Vector3 pos = { m.m12, m.m13, m.m14 }, fwd = { -m.m8, -m.m9, -m.m10 }, up = { m.m4, m.m5, m.m6 };
        *out = (Camera3D){ pos, Vector3Add(pos, Vector3Normalize(fwd)), Vector3Normalize(up),
                           cam->fov > 1 ? cam->fov : 60.0f, CAMERA_PERSPECTIVE };
    }
    return best;
}

const char *Scene_TerrainPath(const World *w, Entity *out_entity) {
    ComponentId id = World_FindComponent(w, "Terrain");
    if (out_entity) *out_entity = ENTITY_NULL;
    if (id == COMPONENT_NONE) return "";
    for (Query q = World_Query((World *)w, &id, 1); Query_Next(&q);) {
        const CTerrain *t = q.data[0];
        if (!t->path[0]) continue;
        if (out_entity) *out_entity = q.entity;
        return t->path;
    }
    return "";
}

static CHierarchy *hier(const World *w, Entity e) {
    return World_GetRaw(w, e, World_FindComponent(w, "Hierarchy"));
}

// ---------- The tree ----------

Entity Scene_Parent(const World *w, Entity e)      { CHierarchy *h = hier(w, e); return h ? h->parent : ENTITY_NULL; }
Entity Scene_FirstChild(const World *w, Entity e)  { CHierarchy *h = hier(w, e); return h ? h->first_child : ENTITY_NULL; }
Entity Scene_NextSibling(const World *w, Entity e) { CHierarchy *h = hier(w, e); return h ? h->next_sibling : ENTITY_NULL; }

bool Scene_IsAncestor(const World *w, Entity ancestor, Entity e) {
    for (Entity p = Scene_Parent(w, e); p; p = Scene_Parent(w, p))
        if (p == ancestor) return true;
    return false;
}

// Roots are linked as siblings too; the first is the one with no previous sibling.
// 'skip' is an entity being moved: unlinked, it would look like a lone root.
static Entity first_root(const World *w, Entity skip) {
    ComponentId hid = World_FindComponent(w, "Hierarchy");
    if (hid == COMPONENT_NONE) return ENTITY_NULL;
    ComponentId ids[] = { hid };
    for (Query q = World_Query((World *)w, ids, 1); Query_Next(&q);) {
        CHierarchy *h = q.data[0];
        if (q.entity != skip && !h->parent && !h->prev_sibling) return q.entity;
    }
    return ENTITY_NULL;
}

Entity Scene_FirstRoot(const World *w) { return first_root(w, ENTITY_NULL); }

static Entity last_root(const World *w, Entity skip) {
    Entity r = first_root(w, skip), last = ENTITY_NULL;
    for (; r; r = Scene_NextSibling(w, r)) last = r;
    return last;
}

// Takes e out of its sibling list (it keeps its children)
static void sibling_unlink(World *w, Entity e) {
    CHierarchy *h = hier(w, e);
    if (!h) return;
    if (h->prev_sibling) hier(w, h->prev_sibling)->next_sibling = h->next_sibling;
    else if (h->parent) hier(w, h->parent)->first_child = h->next_sibling;
    if (h->next_sibling) hier(w, h->next_sibling)->prev_sibling = h->prev_sibling;
    h->parent = h->next_sibling = h->prev_sibling = ENTITY_NULL;
}

// Puts e under parent (NULL = among the roots), before 'before' or at the end
static void link(World *w, Entity e, Entity parent, Entity before) {
    CHierarchy *h = hier(w, e);
    h->parent = parent;
    if (before && Scene_Parent(w, before) == parent) {
        CHierarchy *b = hier(w, before);
        h->next_sibling = before;
        h->prev_sibling = b->prev_sibling;
        if (b->prev_sibling) hier(w, b->prev_sibling)->next_sibling = e;
        else if (parent) hier(w, parent)->first_child = e;
        b->prev_sibling = e;
        return;
    }
    Entity last = ENTITY_NULL;
    if (parent) {
        for (Entity c = hier(w, parent)->first_child; c; c = hier(w, c)->next_sibling) last = c;
        if (!last) { hier(w, parent)->first_child = e; return; }
    } else {
        last = last_root(w, e);
        if (!last) return;
    }
    hier(w, last)->next_sibling = e;
    h->prev_sibling = last;
}

Entity Scene_Create(World *w, const char *name, Entity parent) {
    SceneIds ids = Scene_Register(w);
    Entity e = World_CreateEntity(w);
    if (!e) return ENTITY_NULL;
    CName *n = World_Add(w, e, CName, ids.name);
    snprintf(n->text, sizeof n->text, "%s", name ? name : "Entity");
    World_AddRaw(w, e, ids.transform);
    World_AddRaw(w, e, ids.world_transform);
    World_AddRaw(w, e, ids.hierarchy);
    if (parent && !World_IsAlive(w, parent)) parent = ENTITY_NULL;
    link(w, e, parent, ENTITY_NULL);
    CWorldTransform *wt = World_GetRaw(w, e, ids.world_transform);
    wt->matrix = Scene_WorldMatrix(w, e);
    return e;
}

bool Scene_SetParent(World *w, Entity child, Entity parent, Entity before, bool keep_world) {
    if (!hier(w, child)) return false;
    if (parent && (!hier(w, parent) || parent == child || Scene_IsAncestor(w, child, parent))) return false;
    if (before == child) return true;
    Matrix world = Scene_WorldMatrix(w, child);
    sibling_unlink(w, child);
    link(w, child, parent, before);
    if (keep_world) {
        CTransform *t = World_GetRaw(w, child, World_FindComponent(w, "Transform"));
        if (t) {
            Matrix parent_world = parent ? Scene_WorldMatrix(w, parent) : MatrixIdentity();
            Matrix local = MatrixMultiply(world, MatrixInvert(parent_world));
            MatrixDecompose(local, &t->position, &t->rotation, &t->scale);
        }
    }
    return true;
}

static void destroy_below(World *w, Entity e) {
    Entity c = Scene_FirstChild(w, e);
    while (c) {
        Entity next = Scene_NextSibling(w, c);
        destroy_below(w, c);
        World_DestroyEntity(w, c);
        c = next;
    }
}

void Scene_DestroyTree(World *w, Entity root) {
    if (!World_IsAlive(w, root)) return;
    destroy_below(w, root);
    sibling_unlink(w, root);
    World_DestroyEntity(w, root);
}

const char *Scene_Name(const World *w, Entity e) {
    CName *n = World_GetRaw(w, e, World_FindComponent(w, "Name"));
    return n ? n->text : "";
}

void Scene_SetName(World *w, Entity e, const char *name) {
    CName *n = World_GetRaw(w, e, World_FindComponent(w, "Name"));
    if (n) snprintf(n->text, sizeof n->text, "%s", name ? name : "");
}

// ---------- Transforms ----------

Matrix Scene_LocalMatrix(const CTransform *t) {
    Matrix s = MatrixScale(t->scale.x, t->scale.y, t->scale.z);
    Matrix r = QuaternionToMatrix(QuaternionNormalize(t->rotation));
    Matrix p = MatrixTranslate(t->position.x, t->position.y, t->position.z);
    return MatrixMultiply(MatrixMultiply(s, r), p);    // raylib order: scale, then turn, then move
}

Matrix Scene_WorldMatrix(const World *w, Entity e) {
    ComponentId tid = World_FindComponent(w, "Transform"), sid = World_FindComponent(w, "Socket");
    Matrix m = MatrixIdentity();
    for (int depth = 0; e && depth < 4096; depth++, e = Scene_Parent(w, e)) {
        const CTransform *t = World_GetRaw(w, e, tid);
        if (t) m = MatrixMultiply(m, Scene_LocalMatrix(t));
        const CSocket *sk = sid != COMPONENT_NONE ? World_GetRaw(w, e, sid) : NULL;
        Entity parent = sk ? Scene_Parent(w, e) : ENTITY_NULL;
        Matrix bone;
        if (sk && parent && sk->bone[0] && bone_fn && bone_fn(w, parent, sk->bone, &bone, bone_user)) m = MatrixMultiply(m, bone);
    }
    return m;
}

Vector3 Scene_WorldPosition(const World *w, Entity e) {
    Matrix m = Scene_WorldMatrix(w, e);
    return (Vector3){ m.m12, m.m13, m.m14 };
}

void Scene_SetWorldPosition(World *w, Entity e, Vector3 p) {
    CTransform *t = World_GetRaw(w, e, World_FindComponent(w, "Transform"));
    if (!t) return;
    Entity parent = Scene_Parent(w, e);
    Matrix inv = parent ? MatrixInvert(Scene_WorldMatrix(w, parent)) : MatrixIdentity();
    t->position = Vector3Transform(p, inv);
}

static void update_below(World *w, SceneIds ids, ComponentId socket, Entity parent, Entity e, Matrix parent_world, int depth) {
    for (; e; e = Scene_NextSibling(w, e)) {
        const CTransform *t = World_GetRaw(w, e, ids.transform);
        Matrix local = t ? Scene_LocalMatrix(t) : MatrixIdentity();
        const CSocket *sk = socket != COMPONENT_NONE && parent ? World_GetRaw(w, e, socket) : NULL;
        Matrix bone;
        if (sk && sk->bone[0] && bone_fn && bone_fn(w, parent, sk->bone, &bone, bone_user)) local = MatrixMultiply(local, bone);
        Matrix m = MatrixMultiply(local, parent_world);
        CWorldTransform *wt = World_GetRaw(w, e, ids.world_transform);
        if (wt) wt->matrix = m;
        if (depth < 4096) update_below(w, ids, socket, e, Scene_FirstChild(w, e), m, depth + 1);
    }
}

void Scene_UpdateTransforms(World *w) {
    SceneIds ids = ids_of(w);
    if (ids.hierarchy == COMPONENT_NONE) return;
    update_below(w, ids, World_FindComponent(w, "Socket"), ENTITY_NULL, Scene_FirstRoot(w), MatrixIdentity(), 0);
}

// ---------- Files ----------

// Saving: live entity -> its index in the list being written (+1; 0 = none or outside)
typedef struct { const Entity *list; int count; } SaveMap;

static uint32_t to_file_id(uint32_t e, void *user) {
    const SaveMap *m = user;
    for (int i = 0; i < m->count; i++) if (m->list[i] == e) return (uint32_t)i + 1;
    return 0;
}

static void collect(const World *w, Entity e, Entity **list, int *count, int *cap) {
    if (*count == *cap) {
        *cap = *cap ? *cap * 2 : 64;
        *list = realloc(*list, (size_t)*cap * sizeof **list);
    }
    (*list)[(*count)++] = e;
    for (Entity c = Scene_FirstChild(w, e); c; c = Scene_NextSibling(w, c)) collect(w, c, list, count, cap);
}

cJSON *Scene_ToJSON(const World *w, const Entity *roots, int root_count) {
    Entity *list = NULL;
    int count = 0, cap = 0;
    if (roots) {
        for (int i = 0; i < root_count; i++) if (World_IsAlive(w, roots[i])) collect(w, roots[i], &list, &count, &cap);
    } else {
        for (Entity r = Scene_FirstRoot(w); r; r = Scene_NextSibling(w, r)) collect(w, r, &list, &count, &cap);
    }
    SaveMap map = { list, count };
    ComponentId hid = World_FindComponent(w, "Hierarchy");
    ComponentId wid = World_FindComponent(w, "WorldTransform");

    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "format", SCENE_FORMAT);
    cJSON *ents = cJSON_AddArrayToObject(root, "entities");
    for (int i = 0; i < count; i++) {
        cJSON *je = cJSON_CreateObject();
        cJSON_AddNumberToObject(je, "id", i + 1);
        cJSON *comps = cJSON_AddObjectToObject(je, "components");
        ComponentId ids[64];
        int n = World_EntityComponents(w, list[i], ids, 64);
        if (n > 64) n = 64;
        for (int k = 0; k < n; k++) {
            if (ids[k] == hid || ids[k] == wid) continue;   // the tree is written as "parent" below;
                                                            // world transforms are worked out on load
            const TypeInfo *t = World_ComponentType(w, ids[k]);
            cJSON *jc = Reflect_ToJSON(t, World_GetRaw(w, list[i], ids[k]), to_file_id, &map);
            if (jc) cJSON_AddItemToObject(comps, t->name, jc);
        }
        // Children follow their parents in the list, in order, so the parent id is enough
        cJSON_AddNumberToObject(je, "parent", to_file_id(Scene_Parent(w, list[i]), &map));
        cJSON_AddItemToArray(ents, je);
    }
    free(list);
    return root;
}

// Loading: file id -> the entity made for it
typedef struct { Entity *made; int count; } LoadMap;

static uint32_t from_file_id(uint32_t id, void *user) {
    const LoadMap *m = user;
    return (id >= 1 && (int)id <= m->count) ? m->made[id - 1] : ENTITY_NULL;
}

int Scene_FromJSON(World *w, const cJSON *json, Entity parent, Entity *out_roots, int max) {
    const cJSON *ents = cJSON_GetObjectItemCaseSensitive(json, "entities");
    if (!cJSON_IsArray(ents)) { Log_Error("Scene: no \"entities\" list"); return 0; }
    // An older file is upgraded in memory first (a copy: json is the caller's)
    cJSON *upgraded = NULL;
    int format = Migrate_FormatOf(json);
    if (format > SCENE_FORMAT) Log_Warning("Scene: made by a newer engine (format %d); some settings may be ignored", format);
    else if (format < SCENE_FORMAT) {
        upgraded = cJSON_Duplicate(json, true);
        if (upgraded && Migrate_JSON(MIGRATE_SCENE, upgraded) == MIGRATE_OLDER) {
            json = upgraded;
            ents = cJSON_GetObjectItemCaseSensitive(json, "entities");
        }
    }

    SceneIds ids = Scene_Register(w);
    int count = cJSON_GetArraySize(ents);
    LoadMap map = { calloc((size_t)(count ? count : 1), sizeof(Entity)), count };
    if (!map.made) { cJSON_Delete(upgraded); return 0; }

    // First every entity, so references between them (in any order) can be resolved
    for (int i = 0; i < count; i++) {
        const cJSON *je = cJSON_GetArrayItem(ents, i);
        const cJSON *jid = cJSON_GetObjectItemCaseSensitive(je, "id");
        int id = cJSON_IsNumber(jid) ? jid->valueint : i + 1;
        if (id < 1 || id > count || map.made[id - 1]) { Log_Error("Scene: bad or repeated id %d", id); continue; }
        map.made[id - 1] = Scene_Create(w, "", ENTITY_NULL);
    }
    int roots = 0;
    for (int i = 0; i < count; i++) {
        const cJSON *je = cJSON_GetArrayItem(ents, i);
        const cJSON *jid = cJSON_GetObjectItemCaseSensitive(je, "id");
        int id = cJSON_IsNumber(jid) ? jid->valueint : i + 1;
        if (id < 1 || id > count) continue;
        Entity e = map.made[id - 1];
        if (!e) continue;
        const cJSON *comps = cJSON_GetObjectItemCaseSensitive(je, "components");
        const cJSON *jc;
        cJSON_ArrayForEach(jc, comps) {
            ComponentId cid = World_FindComponent(w, jc->string);
            if (cid == COMPONENT_NONE) {
                const TypeInfo *t = Reflect_Find(jc->string);
                if (t) cid = World_RegisterComponent(w, t);
            }
            if (cid == COMPONENT_NONE) { Log_Error("Scene: unknown component \"%s\" skipped", jc->string); continue; }
            if (cid == ids.hierarchy) continue;
            Reflect_FromJSON(World_ComponentType(w, cid), World_AddRaw(w, e, cid), jc, from_file_id, &map);
        }
        // A UI element or canvas (gui.h) lives on the screen: no Transform unless it has one
        if (!cJSON_GetObjectItemCaseSensitive(comps, "Transform") &&
            (cJSON_GetObjectItemCaseSensitive(comps, "Control") || cJSON_GetObjectItemCaseSensitive(comps, "Canvas"))) {
            World_Remove(w, e, ids.transform);
            World_Remove(w, e, ids.world_transform);
        }
        const cJSON *jp = cJSON_GetObjectItemCaseSensitive(je, "parent");
        Entity p = cJSON_IsNumber(jp) ? from_file_id((uint32_t)jp->valueint, &map) : ENTITY_NULL;
        if (p && p != e && !Scene_IsAncestor(w, e, p)) {
            Scene_SetParent(w, e, p, ENTITY_NULL, false);
        } else {
            if (parent) Scene_SetParent(w, e, parent, ENTITY_NULL, false);
            else Scene_SetParent(w, e, ENTITY_NULL, ENTITY_NULL, false);     // to the end of the roots
            if (out_roots && roots < max) out_roots[roots] = e;
            roots++;
        }
    }
    free(map.made);
    cJSON_Delete(upgraded);
    Scene_UpdateTransforms(w);
    return roots;
}

bool Scene_Save(const World *w, const char *path) {
    cJSON *json = Scene_ToJSON(w, NULL, 0);
    char *text = cJSON_Print(json);
    cJSON_Delete(json);
    if (!text) return false;
    bool ok = SaveFileText(path, text);
    cJSON_free(text);
    if (!ok) Log_Error("Scene: could not write %s", path);
    return ok;
}

bool Scene_Load(World *w, const char *path) {
    cJSON *json = Vfs_LoadJSON(path);             // text, or the binary form from an export
    if (!json) { Log_Error("Scene: could not read %s", path); return false; }
    Scene_FromJSON(w, json, ENTITY_NULL, NULL, 0);
    cJSON_Delete(json);
    return true;
}
