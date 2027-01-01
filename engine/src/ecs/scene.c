#include "engine/render.h"
#include "engine/sprite2d.h"
#include "engine/timeline.h"
#include "engine/voxelworld.h"
#include "engine/worldcells.h"
#include "engine/tilemap.h"
#include "engine/physics2d.h"
#include "engine/profiler.h"
#include "engine/jobs.h"
#include "engine/scene.h"
#include "engine/splinemesh.h"
#include "engine/animgraph.h"
#include "engine/editmesh.h"
#include "engine/stats.h"
#include "gameplay/content.h"
#include "engine/lighting.h"
#include "engine/particles.h"
#include "engine/sky.h"
#include "engine/reflection_probe.h"
#include "engine/light_volume.h"
#include "engine/mist.h"
#include "engine/postfx.h"
#include "engine/scatter.h"
#include "engine/audio.h"
#include "engine/navmesh.h"
#include "engine/network.h"
#include "engine/water.h"
#include "engine/wind.h"
#include "engine/grass.h"
#include "engine/decal.h"
#include "engine/extra_pass.h"
#include "engine/gui.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "engine/script.h"
#include "engine/prefab.h"
#include "engine/physics.h"
#include "engine/character.h"
#include "engine/camera_rail.h"
#include "engine/migrate.h"
#include "cJSON.h"
#include "engine/strategy.h"
#include "engine/groups.h"
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
    REFLECT_FIELD(CHierarchy, last_child,   FIELD_ENTITY, .flags = FIELD_HIDDEN),
    REFLECT_FIELD(CHierarchy, id,           FIELD_U32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const FieldInfo model_fields[] = {
    REFLECT_FIELD(CModel, path, FIELD_ASSET, .tooltip = "A model file in the project: .glb, .gltf, .obj or .fbx"),
    REFLECT_FIELD(CModel, tint, FIELD_COLOR),
    REFLECT_FIELD(CModel, material, FIELD_ASSET, .tooltip = "A .mat for every slot (empty: the model's own, or its import slots)"),
    REFLECT_FIELD(CModel, draw_distance, FIELD_F32, .min = -1, .max = 100000, .step = 1,
                  .tooltip = "Not drawn further away than this, in metres (0: the project's default, -1: always drawn)"),
    REFLECT_FIELD(CModel, hidden, FIELD_BOOL, .tooltip = "Not drawn at all (fog of war sets it for units out of sight)"),
    REFLECT_FIELD(CModel, no_decals, FIELD_BOOL, .tooltip = "Decals (blood, tracks, posters) are not laid on it. Animated models never take them"),
};
static const FieldInfo lod_fields[] = {
    REFLECT_FIELD(CModelLod, mesh1, FIELD_ASSET, .tooltip = "A simpler model, drawn from Distance 1 on"),
    REFLECT_FIELD(CModelLod, distance1, FIELD_F32, .min = 0, .max = 100000, .step = 1, .tooltip = "Metres from the camera"),
    REFLECT_FIELD(CModelLod, mesh2, FIELD_ASSET, .tooltip = "A simpler one still, drawn from Distance 2 on (empty: none)"),
    REFLECT_FIELD(CModelLod, distance2, FIELD_F32, .min = 0, .max = 100000, .step = 1, .tooltip = "Metres from the camera"),
};
static const CModelLod lod_defaults = { .distance1 = 40, .distance2 = 120 };

static const FieldInfo camera_fields[] = {
    REFLECT_FIELD(CCamera, fov, FIELD_F32, .min = 10, .max = 150, .step = 0.5f, .tooltip = "Vertical field of view, degrees"),
    REFLECT_FIELD(CCamera, main, FIELD_BOOL, .tooltip = "The game looks through this camera"),
};
static const FieldInfo terrain_fields[] = {
    REFLECT_FIELD(CTerrain, path, FIELD_ASSET, .tooltip = "The .terrain file, relative to the project"),
    REFLECT_FIELD(CTerrain, surface, FIELD_STRING, .tooltip = "A shader of your own for the ground: the project path without the extension (.glsl, or .hlsl on Direct3D 11); snow, moss, blending. Empty = the standard look"),
    REFLECT_FIELD(CTerrain, param0, FIELD_VEC4, .tooltip = "userParam0 in the surface shader"),
    REFLECT_FIELD(CTerrain, param1, FIELD_VEC4, .tooltip = "userParam1 in the surface shader"),
    REFLECT_FIELD(CTerrain, param2, FIELD_VEC4, .tooltip = "userParam2 in the surface shader"),
    REFLECT_FIELD(CTerrain, param3, FIELD_VEC4, .tooltip = "userParam3 in the surface shader"),
    REFLECT_FIELD(CTerrain, map0, FIELD_ASSET, .tooltip = "userMap0 in the surface shader"),
    REFLECT_FIELD(CTerrain, map1, FIELD_ASSET, .tooltip = "userMap1 in the surface shader"),
    REFLECT_FIELD(CTerrain, map2, FIELD_ASSET, .tooltip = "userMap2 in the surface shader"),
    REFLECT_FIELD(CTerrain, map3, FIELD_ASSET, .tooltip = "userMap3 in the surface shader"),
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
static const CTerrain terrain_defaults = { .path = "terrain/main.terrain" };

static const CTransform transform_defaults = { { 0, 0, 0 }, { 0, 0, 0, 1 }, { 1, 1, 1 } };
static const CWorldTransform world_defaults = { .matrix = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } };
static const CModel model_defaults = { .tint = { 255, 255, 255, 255 } };

const TypeInfo CNameType           = REFLECT_NAMED_TYPE(CName, "Name", name_fields, NULL);
const TypeInfo CTransformType      = REFLECT_NAMED_TYPE(CTransform, "Transform", transform_fields, &transform_defaults);
const TypeInfo CWorldTransformType = REFLECT_NAMED_TYPE(CWorldTransform, "WorldTransform", world_fields, &world_defaults);
const TypeInfo CHierarchyType      = REFLECT_NAMED_TYPE(CHierarchy, "Hierarchy", hierarchy_fields, NULL);
const TypeInfo CModelType          = REFLECT_NAMED_TYPE(CModel, "Model", model_fields, &model_defaults, .tooltip = "Draws a model file");
const TypeInfo CModelLodType       = REFLECT_NAMED_TYPE(CModelLod, "ModelLod", lod_fields, &lod_defaults, .tooltip = "Simpler models for the same Model, drawn when it is far away");
const TypeInfo CCameraType         = REFLECT_NAMED_TYPE(CCamera, "Camera", camera_fields, &camera_defaults, .tooltip = "A view into the scene; the main one is what the game shows");
const TypeInfo CTerrainType        = REFLECT_NAMED_TYPE(CTerrain, "Terrain", terrain_fields, &terrain_defaults);
const TypeInfo CSocketType         = REFLECT_NAMED_TYPE(CSocket, "Socket", socket_fields, &socket_defaults, .tooltip = "Pins this entity to a bone of its parent's animated model");
const TypeInfo CViewModelType      = REFLECT_NAMED_TYPE(CViewModel, "ViewModel", viewmodel_fields, &viewmodel_defaults, .tooltip = "Drawn in first person: over the world, with its own field of view");
const TypeInfo CAnimatorType       = REFLECT_NAMED_TYPE(CAnimator, "Animator", animator_fields, &animator_defaults, .tooltip = "Plays the Model's animation clips");

SceneIds Scene_Register(World *world) {
    SceneIds ids;
    ids.name            = World_RegisterComponent(world, &CNameType);
    ids.transform       = World_RegisterComponent(world, &CTransformType);
    ids.world_transform = World_RegisterComponent(world, &CWorldTransformType);
    ids.hierarchy       = World_RegisterComponent(world, &CHierarchyType);
    ids.model           = World_RegisterComponent(world, &CModelType);
    World_RegisterComponent(world, &CModelLodType);
    ids.camera          = World_RegisterComponent(world, &CCameraType);
    ids.terrain         = World_RegisterComponent(world, &CTerrainType);
    ids.animator        = World_RegisterComponent(world, &CAnimatorType);
    World_RegisterComponent(world, &CSocketType);
    World_RegisterComponent(world, &CViewModelType);
    Script_Register(world);
    AnimationGraph_Register(world);
    Prefab_Register(world);
    World_RegisterComponent(world, &CColliderType);     // physics and characters: so scenes load them
    World_RegisterComponent(world, &CRigidBodyType);    // everywhere (not Physics_Register: it calls this)
    World_RegisterComponent(world, &CJointType);
    Character_Register(world);
    CameraRail_Register(world);
    World_RegisterComponent(world, &CLightType);
    World_RegisterComponent(world, &CParticlesType);
    World_RegisterComponent(world, &CStatsType);
    World_RegisterComponent(world, &CContentRefType);
    World_RegisterComponent(world, &CGridCellType);
    World_RegisterComponent(world, &CSkyType);
    World_RegisterComponent(world, &CReflectionProbeType);
    World_RegisterComponent(world, &CDecalType);
    World_RegisterComponent(world, &CExtraPassType);
    World_RegisterComponent(world, &CLightVolumeType);
    World_RegisterComponent(world, &CMistVolumeType);
    World_RegisterComponent(world, &CPostFxAreaType);
    World_RegisterComponent(world, &CPostFxType);
    World_RegisterComponent(world, &CSpriteType);
    World_RegisterComponent(world, &CCamera2DType);
    World_RegisterComponent(world, &CSpriteAnimatorType);
    World_RegisterComponent(world, &CTimelineType);
    World_RegisterComponent(world, &CVoxelWorldType);
    World_RegisterComponent(world, &CWorldCellsType);
    World_RegisterComponent(world, &CParallaxType);
    World_RegisterComponent(world, &CTileMapType);
    World_RegisterComponent(world, &CBody2DType);
    World_RegisterComponent(world, &CCollider2DType);
    World_RegisterComponent(world, &CPostEffectType);
    World_RegisterComponent(world, &CScatterType);
    World_RegisterComponent(world, &CAudioSourceType);
    World_RegisterComponent(world, &CAudioListenerType);
    World_RegisterComponent(world, &CWaterType);
    World_RegisterComponent(world, &CWindType);
    World_RegisterComponent(world, &CGrassType);
    World_RegisterComponent(world, &CNetworkEntityType);       // shared between players (network.h)
    Navigation_Register(world);                                // NavSurface, NavAgent (navmesh.h)
    World_RegisterComponent(world, &CEditMeshRefType);    // editable meshes (editmesh.h)
    World_RegisterComponent(world, &CSplineType);         // splines and what is built along them (spline.h, splinemesh.h)
    World_RegisterComponent(world, &CSplineMeshType);
    Gui_Register(world);                                // UI elements (gui.h)
    Strategy_Register(world);                           // overhead camera, vision, map icons (strategy.h)
    Groups_Register(world);                             // names an entity belongs to (groups.h)
    return ids;
}

// The ids in a world that has them (a const world cannot register; it looks them up)
static SceneIds ids_of(const World *world) {
    SceneIds ids;
    ids.name            = World_FindComponent(world, "Name");
    ids.transform       = World_FindComponent(world, "Transform");
    ids.world_transform = World_FindComponent(world, "WorldTransform");
    ids.hierarchy       = World_FindComponent(world, "Hierarchy");
    ids.model           = World_FindComponent(world, "Model");
    ids.camera          = World_FindComponent(world, "Camera");
    ids.terrain         = World_FindComponent(world, "Terrain");
    ids.animator        = World_FindComponent(world, "Animator");
    return ids;
}

static void animate(World *world, float dt) {
    ComponentId id = World_FindComponent(world, "Animator");
    if (id == COMPONENT_NONE) return;
    ComponentId ids[] = { id };
    for (Query q = World_Query(world, ids, 1); Query_Next(&q);) {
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

void Scene_Animate(World *world, float dt) {
    PROFILE_ZONE(z, "Animation");
    Profiler_Begin(z);
    animate(world, dt);
    Profiler_End(z);
}

bool Animator_Play(World *world, Entity entity, const char *clip, float fade) {
    CAnimator *a = World_GetRaw(world, entity, World_FindComponent(world, "Animator"));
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

const char *Animator_Clip(const World *world, Entity entity) {
    const CAnimator *a = World_GetRaw(world, entity, World_FindComponent(world, "Animator"));
    return a ? a->clip : "";
}

bool Animator_Fading(const World *world, Entity entity) {
    const CAnimator *a = World_GetRaw(world, entity, World_FindComponent(world, "Animator"));
    return a && a->fade > 0;
}

static SceneBoneFn bone_fn;
static void       *bone_user;
void Scene_SetBoneResolver(SceneBoneFn fn, void *user) { bone_fn = fn; bone_user = user; }

// The view from a Camera2D entity, on what is being drawn into now
static Entity camera_2d(const World *world, Entity e, const CCamera2D *c, Camera3D *out) {
    const CWorldTransform *wt = World_GetRaw(world, e, World_FindComponent(world, "WorldTransform"));
    if (out && wt) {
        int w = 0, h = 0;
        if (IsWindowReady()) Render_TargetSize(&w, &h);    // a test or tool has no window
        *out = Camera2D_View(c, wt->matrix, w, h);
    }
    return e;
}

Entity Scene_MainCamera(const World *world, Camera3D *out) {
    const CCamera2D *flat = NULL;
    Entity two = Camera2D_Find(world, &flat);
    if (two && flat->main) return camera_2d(world, two, flat, out);
    ComponentId ids[] = { World_FindComponent(world, "Camera"), World_FindComponent(world, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return two ? camera_2d(world, two, flat, out) : ENTITY_NULL;
    Entity best = ENTITY_NULL;
    const CCamera *cam = NULL;
    const CWorldTransform *wt = NULL;
    for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q);) {
        const CCamera *c = q.data[0];
        if (best && !(c->main && !cam->main)) continue;
        best = q.entity; cam = c; wt = q.data[1];
    }
    if (!best && two) return camera_2d(world, two, flat, out);
    if (best && out) {
        const Matrix m = wt->matrix;
        Vector3 pos = { m.m12, m.m13, m.m14 }, fwd = { -m.m8, -m.m9, -m.m10 }, up = { m.m4, m.m5, m.m6 };
        *out = (Camera3D){ pos, Vector3Add(pos, Vector3Normalize(fwd)), Vector3Normalize(up),
                           cam->fov > 1 ? cam->fov : 60.0f, CAMERA_PERSPECTIVE };
    }
    return best;
}

const char *Scene_TerrainPath(const World *world, Entity *out_entity) {
    ComponentId id = World_FindComponent(world, "Terrain");
    if (out_entity) *out_entity = ENTITY_NULL;
    if (id == COMPONENT_NONE) return "";
    for (Query q = World_Query((World *)world, &id, 1); Query_Next(&q);) {
        const CTerrain *t = q.data[0];
        if (!t->path[0]) continue;
        if (out_entity) *out_entity = q.entity;
        return t->path;
    }
    return "";
}

static CHierarchy *hier(const World *world, Entity entity) {
    return World_GetRaw(world, entity, World_FindComponent(world, "Hierarchy"));
}

// ---------- Ids ----------

// Its own generator: the game's random numbers must not move because an entity was made
uint32_t Scene_RandomId(void) {
    static uint64_t state;
    if (!state) state = (uint64_t)time(NULL) * 1000003u ^ (uint64_t)clock() ^ (uint64_t)(uintptr_t)&state;
    uint32_t id = 0;
    while (!id) {                                   // splitmix64
        uint64_t z = (state += 0x9E3779B97F4A7C15u);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9u;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBu;
        id = (uint32_t)((z ^ (z >> 31)) & 0x7FFFFFFFu);
    }
    return id;
}

uint32_t Scene_Id(const World *world, Entity entity) {
    const CHierarchy *h = hier(world, entity);
    return h ? h->id : 0;
}

void Scene_NewIds(World *world, Entity root) {
    CHierarchy *h = hier(world, root);
    if (!h) return;
    h->id = Scene_RandomId();
    for (Entity c = h->first_child; c; c = Scene_NextSibling(world, c)) Scene_NewIds(world, c);
}

// ---------- The tree ----------

Entity Scene_Parent(const World *world, Entity entity)      { CHierarchy *h = hier(world, entity); return h ? h->parent : ENTITY_NULL; }
Entity Scene_FirstChild(const World *world, Entity entity)  { CHierarchy *h = hier(world, entity); return h ? h->first_child : ENTITY_NULL; }
Entity Scene_NextSibling(const World *world, Entity entity) { CHierarchy *h = hier(world, entity); return h ? h->next_sibling : ENTITY_NULL; }

bool Scene_IsAncestor(const World *world, Entity ancestor, Entity entity) {
    for (Entity p = Scene_Parent(world, entity); p; p = Scene_Parent(world, p))
        if (p == ancestor) return true;
    return false;
}

// Roots are linked as siblings too; the first is the one with no previous sibling.
// 'skip' is an entity being moved: unlinked, it would look like a lone root.
static Entity first_root(const World *world, Entity skip) {
    ComponentId hid = World_FindComponent(world, "Hierarchy");
    if (hid == COMPONENT_NONE) return ENTITY_NULL;
    ComponentId ids[] = { hid };
    for (Query q = World_Query((World *)world, ids, 1); Query_Next(&q);) {
        CHierarchy *h = q.data[0];
        if (q.entity != skip && !h->parent && !h->prev_sibling) return q.entity;
    }
    return ENTITY_NULL;
}

Entity Scene_FirstRoot(const World *world) { return first_root(world, ENTITY_NULL); }

// The end of the roots and of each parent's children is remembered, so that adding does not walk
// the whole list (loading a big scene would take time with the square of its size). A remembered
// entity is checked before use, so a stale one only costs the walk.
static Entity root_tail;

static Entity last_root(const World *world, Entity skip) {
    const CHierarchy *t = root_tail != skip ? hier(world, root_tail) : NULL;
    if (t && !t->parent && !t->next_sibling && t->prev_sibling) return root_tail;
    Entity r = first_root(world, skip), last = ENTITY_NULL;
    for (; r; r = Scene_NextSibling(world, r)) last = r;
    return last;
}

// Takes e out of its sibling list (it keeps its children)
static void sibling_unlink(World *world, Entity entity) {
    CHierarchy *h = hier(world, entity);
    if (!h) return;
    if (!h->next_sibling) {                              // it was the last
        if (h->parent) hier(world, h->parent)->last_child = h->prev_sibling;
        else root_tail = h->prev_sibling;
    }
    if (h->prev_sibling) hier(world, h->prev_sibling)->next_sibling = h->next_sibling;
    else if (h->parent) hier(world, h->parent)->first_child = h->next_sibling;
    if (h->next_sibling) hier(world, h->next_sibling)->prev_sibling = h->prev_sibling;
    h->parent = h->next_sibling = h->prev_sibling = ENTITY_NULL;
}

// Puts e under parent (NULL = among the roots), before 'before' or at the end
static void link(World *world, Entity entity, Entity parent, Entity before) {
    CHierarchy *h = hier(world, entity);
    h->parent = parent;
    if (before && Scene_Parent(world, before) == parent) {
        CHierarchy *b = hier(world, before);
        h->next_sibling = before;
        h->prev_sibling = b->prev_sibling;
        if (b->prev_sibling) hier(world, b->prev_sibling)->next_sibling = entity;
        else if (parent) hier(world, parent)->first_child = entity;
        b->prev_sibling = entity;
        return;
    }
    if (parent) {
        CHierarchy *p = hier(world, parent);
        Entity last = p->last_child;
        const CHierarchy *l = hier(world, last);
        if (!l || l->parent != parent || l->next_sibling) {
            last = ENTITY_NULL;
            for (Entity c = p->first_child; c; c = hier(world, c)->next_sibling) last = c;
        }
        p->last_child = entity;
        if (!last) { p->first_child = entity; return; }
        hier(world, last)->next_sibling = entity;
        h->prev_sibling = last;
        return;
    }
    Entity last = last_root(world, entity);
    root_tail = entity;
    if (!last) return;
    hier(world, last)->next_sibling = entity;
    h->prev_sibling = last;
}

Entity Scene_Create(World *world, const char *name, Entity parent) {
    SceneIds ids = Scene_Register(world);
    Entity entity = World_CreateEntity(world);
    if (!entity) return ENTITY_NULL;
    CName *n = World_Add(world, entity, CName, ids.name);
    snprintf(n->text, sizeof n->text, "%s", name ? name : "Entity");
    World_AddRaw(world, entity, ids.transform);
    World_AddRaw(world, entity, ids.world_transform);
    CHierarchy *h = World_AddRaw(world, entity, ids.hierarchy);
    h->id = Scene_RandomId();
    if (parent && !World_IsAlive(world, parent)) parent = ENTITY_NULL;
    link(world, entity, parent, ENTITY_NULL);
    CWorldTransform *wt = World_GetRaw(world, entity, ids.world_transform);
    wt->matrix = Scene_WorldMatrix(world, entity);
    return entity;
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

static void destroy_below(World *world, Entity entity) {
    Entity c = Scene_FirstChild(world, entity);
    while (c) {
        Entity next = Scene_NextSibling(world, c);
        destroy_below(world, c);
        World_DestroyEntity(world, c);
        c = next;
    }
}

void Scene_DestroyTree(World *world, Entity root) {
    if (!World_IsAlive(world, root)) return;
    destroy_below(world, root);
    sibling_unlink(world, root);
    World_DestroyEntity(world, root);
}

static void collect(const World *world, Entity entity, Entity **list, int *count, int *cap) {
    if (*count == *cap) {
        *cap = *cap ? *cap * 2 : 64;
        *list = realloc(*list, (size_t)*cap * sizeof **list);
    }
    (*list)[(*count)++] = entity;
    for (Entity c = Scene_FirstChild(world, entity); c; c = Scene_NextSibling(world, c)) collect(world, c, list, count, cap);
}

// Many roots at once: 'last' is found once, as a root that is not linked yet would be taken for the first of the list
static void append_root(World *world, Entity *last, Entity entity) {
    CHierarchy *h = hier(world, entity);
    h->parent = h->next_sibling = ENTITY_NULL;
    h->prev_sibling = *last;
    if (*last) hier(world, *last)->next_sibling = entity;
    *last = root_tail = entity;
}

WorldPark *Scene_ParkTrees(World *world, const Entity *roots, int root_count) {
    root_tail = last_root(world, ENTITY_NULL);             // (sibling_unlink keeps it right)
    Entity *list = NULL;
    int count = 0, cap = 0;
    for (int i = 0; i < root_count; i++) {
        if (!hier(world, roots[i])) continue;
        sibling_unlink(world, roots[i]);
        collect(world, roots[i], &list, &count, &cap);
    }
    WorldPark *park = World_Park(world, list, count);
    Entity last = root_tail;
    for (int i = 0; !park && i < root_count; i++) if (hier(world, roots[i])) append_root(world, &last, roots[i]);
    free(list);
    return park;
}

void Scene_PlaceTrees(World *world, const Entity *entities, const Entity *parents, const uint32_t *ids, int count) {
    ComponentId hid = World_FindComponent(world, "Hierarchy");
    Entity last = last_root(world, ENTITY_NULL);
    for (int i = 0; i < count; i++) {
        if (!World_IsAlive(world, entities[i]) || World_Has(world, entities[i], hid)) continue;
        CHierarchy *h = World_AddRaw(world, entities[i], hid);
        if (!h) continue;
        memset(h, 0, sizeof *h);
        h->id = ids[i];
        if (parents[i] && hier(world, parents[i])) link(world, entities[i], parents[i], ENTITY_NULL);
        else append_root(world, &last, entities[i]);
    }
}

bool Scene_UnparkTrees(World *world, WorldPark *park) {
    int count = 0;
    const Entity *list = World_ParkedEntities(park, &count);
    Entity *roots = malloc(sizeof *roots * (size_t)(count ? count : 1));
    if (!roots) return false;                              // (still parked)
    memcpy(roots, list, sizeof *roots * (size_t)count);
    Entity last = last_root(world, ENTITY_NULL);
    bool ok = World_Unpark(world, park);
    ComponentId hid = World_FindComponent(world, "Hierarchy");
    for (int i = 0; i < count; i++) {                      // the roots, in the order they had; the rest hang under them as they did
        const CHierarchy *h = World_GetRaw(world, roots[i], hid);
        if (h && !h->parent) append_root(world, &last, roots[i]);
    }
    free(roots);
    return ok;
}

const char *Scene_Name(const World *world, Entity entity) {
    CName *n = World_GetRaw(world, entity, World_FindComponent(world, "Name"));
    return n ? n->text : "";
}

void Scene_SetName(World *world, Entity entity, const char *name) {
    CName *n = World_GetRaw(world, entity, World_FindComponent(world, "Name"));
    if (n) snprintf(n->text, sizeof n->text, "%s", name ? name : "");
}

// ---------- Transforms ----------

Matrix Scene_LocalMatrix(const CTransform *t) {
    // Scale, then turn, then move, written out: the general matrix products cost several times as much
    Matrix m = QuaternionToMatrix(QuaternionNormalize(t->rotation));
    m.m0 *= t->scale.x; m.m1 *= t->scale.x; m.m2  *= t->scale.x;
    m.m4 *= t->scale.y; m.m5 *= t->scale.y; m.m6  *= t->scale.y;
    m.m8 *= t->scale.z; m.m9 *= t->scale.z; m.m10 *= t->scale.z;
    m.m12 = t->position.x; m.m13 = t->position.y; m.m14 = t->position.z;
    return m;
}

Matrix Scene_WorldMatrix(const World *world, Entity entity) {
    ComponentId tid = World_FindComponent(world, "Transform"), sid = World_FindComponent(world, "Socket");
    Matrix m = MatrixIdentity();
    for (int depth = 0; entity && depth < 4096; depth++, entity = Scene_Parent(world, entity)) {
        const CTransform *t = World_GetRaw(world, entity, tid);
        if (t) m = MatrixMultiply(m, Scene_LocalMatrix(t));
        const CSocket *sk = sid != COMPONENT_NONE ? World_GetRaw(world, entity, sid) : NULL;
        Entity parent = sk ? Scene_Parent(world, entity) : ENTITY_NULL;
        Matrix bone;
        if (sk && parent && sk->bone[0] && bone_fn && bone_fn(world, parent, sk->bone, &bone, bone_user)) m = MatrixMultiply(m, bone);
    }
    return m;
}

Vector3 Scene_WorldPosition(const World *world, Entity entity) {
    Matrix m = Scene_WorldMatrix(world, entity);
    return (Vector3){ m.m12, m.m13, m.m14 };
}

void Scene_SetWorldPosition(World *world, Entity entity, Vector3 p) {
    CTransform *t = World_GetRaw(world, entity, World_FindComponent(world, "Transform"));
    if (!t) return;
    Entity parent = Scene_Parent(world, entity);
    Matrix inv = parent ? MatrixInvert(Scene_WorldMatrix(world, parent)) : MatrixIdentity();
    t->position = Vector3Transform(p, inv);
}

static const CTransform identity_transform = { { 0, 0, 0 }, { 0, 0, 0, 1 }, { 1, 1, 1 } };

// One entity to update with everything under it
typedef struct { Entity entity, parent; Matrix parent_world; bool parent_moved; } TransformTask;

typedef struct {
    World         *world;
    ComponentId    hierarchy, transform, world_transform, socket;
    bool           sockets;                 // some entity has a Socket
    TransformTask *tasks;
} TransformPass;

// Writes one entity's world matrix; returns its Hierarchy. An entity whose Transform and parent are
// as they were last time, under a parent that did not move, keeps its matrix: *moved says which.
static const CHierarchy *update_one(const TransformPass *p, Entity entity, Entity parent, const Matrix *parent_world,
                                    bool parent_moved, Matrix *out, bool *moved, const CHierarchy *h) {
    const CTransform *t = World_GetRaw(p->world, entity, p->transform);
    CWorldTransform *wt = World_GetRaw(p->world, entity, p->world_transform);
    const CSocket *sk = parent && p->socket != COMPONENT_NONE && p->sockets ? World_GetRaw(p->world, entity, p->socket) : NULL;
    bool same = wt && wt->seen_valid && !parent_moved && !sk && wt->seen_parent == parent &&
                (t ? memcmp(&wt->seen, t, sizeof *t) == 0 : memcmp(&wt->seen, &identity_transform, sizeof *t) == 0);
    if (same) {
        *out = wt->matrix;
        *moved = false;
    } else {
        Matrix local = t ? Scene_LocalMatrix(t) : MatrixIdentity();
        if (parent) {
            Matrix bone;
            if (sk && sk->bone[0] && bone_fn && bone_fn(p->world, parent, sk->bone, &bone, bone_user)) local = MatrixMultiply(local, bone);
            *out = MatrixMultiply(local, *parent_world);
        } else {
            *out = local;
        }
        if (wt) {
            wt->matrix = *out;
            wt->seen = t ? *t : identity_transform;
            wt->seen_parent = parent;
            wt->seen_valid = true;
        }
        *moved = true;
    }
    return h;
}

static void update_tree(const TransformPass *p, Entity entity, const CHierarchy *h, Entity parent, const Matrix *parent_world,
                        bool parent_moved, int depth) {
    Matrix m;
    bool moved;
    update_one(p, entity, parent, parent_world, parent_moved, &m, &moved, h);
    if (!h || depth >= 4096) return;
    for (Entity c = h->first_child; c;) {
        const CHierarchy *ch = World_GetRaw(p->world, c, p->hierarchy);
        Entity next = ch ? ch->next_sibling : ENTITY_NULL;
        update_tree(p, c, ch, entity, &m, moved, depth + 1);
        c = next;
    }
}

static void update_range(void *data, int begin, int end, int thread) {
    (void)thread;
    const TransformPass *p = data;
    for (int i = begin; i < end; i++) update_tree(p, p->tasks[i].entity, World_GetRaw(p->world, p->tasks[i].entity, p->hierarchy), p->tasks[i].parent, &p->tasks[i].parent_world, p->tasks[i].parent_moved, 0);
}

static bool push_task(TransformTask **tasks, int *n, int *cap, TransformTask task) {
    if (*n == *cap) {
        int next = *cap ? *cap * 2 : 256;
        TransformTask *grown = realloc(*tasks, sizeof *grown * (size_t)next);
        if (!grown) return false;
        *tasks = grown;
        *cap = next;
    }
    (*tasks)[(*n)++] = task;
    return true;
}

#define PARALLEL_FROM 2000      // entities: below this the threads cost more than they save
#define TASKS_WANTED  256       // a scene with few roots is split at their children until it has this many

static int by_entity_id(const void *a, const void *b) {
    Entity x = *(const Entity *)a, y = *(const Entity *)b;
    return x < y ? -1 : x > y;
}

typedef struct { Entity *list; int n, cap; } ChangedList;

static bool changed_push(ChangedList *l, Entity e) {
    if (l->n == l->cap) {
        int next = l->cap ? l->cap * 2 : 256;
        Entity *grown = realloc(l->list, sizeof *l->list * (size_t)next);
        if (!grown) return false;
        l->list = grown;
        l->cap = next;
    }
    l->list[l->n++] = e;
    return true;
}

// Marks the entity if its matrix is out of date: a Transform or a parent that is not the one the matrix was made from
static void check_one(ChangedList *l, Entity e, const CHierarchy *h, const CTransform *t, CWorldTransform *wt) {
    if (wt->seen_valid && wt->seen_parent == h->parent && memcmp(&wt->seen, t, sizeof wt->seen) == 0) return;
    wt->seen_valid = false;
    changed_push(l, e);
}

#define MAX_SCAN_THREADS 64
static ChangedList per_thread[MAX_SCAN_THREADS];

static void scan_one(Entity e, void **data, void *user, int thread) {
    (void)user;
    check_one(&per_thread[thread < MAX_SCAN_THREADS ? thread : 0], e, data[0], data[1], data[2]);
}

// The entities whose matrix may be out of date, plus any with a Socket (a bone moves it). Each is marked, so the pass
// below recomputes it. Big worlds are scanned on the job threads, each keeping its own list.
static int find_changed(World *world, const SceneIds *ids, ChangedList *out, ComponentId socket) {
    ComponentId q_ids[3] = { ids->hierarchy, ids->transform, ids->world_transform };
    out->n = 0;
    if (Jobs_Running() && Jobs_ThreadCount() <= MAX_SCAN_THREADS && World_ComponentCount(world, ids->world_transform) >= PARALLEL_FROM) {
        for (int i = 0; i < Jobs_ThreadCount(); i++) per_thread[i].n = 0;
        World_QueryParallel(world, q_ids, 3, scan_one, NULL);
        for (int i = 0; i < Jobs_ThreadCount(); i++)
            for (int k = 0; k < per_thread[i].n; k++) changed_push(out, per_thread[i].list[k]);
    } else {
        for (Query q = World_Query(world, q_ids, 3); Query_Next(&q);) check_one(out, q.entity, q.data[0], q.data[1], q.data[2]);
    }
    if (socket != COMPONENT_NONE && World_ComponentCount(world, socket) > 0) {
        ComponentId s_ids[2] = { socket, ids->world_transform };
        for (Query q = World_Query(world, s_ids, 2); Query_Next(&q);) {
            CWorldTransform *wt = q.data[1];
            if (!wt->seen_valid) continue;          // already in the list
            wt->seen_valid = false;
            changed_push(out, q.entity);
        }
    }
    return out->n;
}

void Scene_UpdateTransforms(World *world) {
    SceneIds ids = ids_of(world);
    if (ids.hierarchy == COMPONENT_NONE) return;
    PROFILE_ZONE(z, "Transforms");
    Profiler_Begin(z);
    TransformPass p = { world, ids.hierarchy, ids.transform, ids.world_transform, World_FindComponent(world, "Socket"), false, NULL };
    p.sockets = p.socket != COMPONENT_NONE && World_ComponentCount(world, p.socket) > 0;
    static TransformTask *tasks;              // kept between frames (main thread only)
    static int cap;
    static ChangedList found;
    int changed_n = find_changed(world, &ids, &found, p.socket);
    Entity *changed = found.list;
    if (!changed_n) { Profiler_End(z); return; }
    // Of the entities that changed, those with none above them that did; everything under them is redone
    int n = 0, tops = 0;
    for (int i = 0; i < changed_n; i++) {
        Entity top = changed[i];
        int depth = 0;
        for (Entity e = Scene_Parent(world, changed[i]); e && depth < 4096; e = Scene_Parent(world, e), depth++) {
            const CWorldTransform *wt = World_GetRaw(world, e, ids.world_transform);
            if (wt && !wt->seen_valid) top = e;
        }
        changed[tops++] = top;
    }
    qsort(changed, (size_t)tops, sizeof *changed, by_entity_id);
    for (int i = 0; i < tops; i++) {
        if (i && changed[i] == changed[i - 1]) continue;
        Entity parent = Scene_Parent(world, changed[i]);
        const CWorldTransform *pw = parent ? World_GetRaw(world, parent, ids.world_transform) : NULL;
        Matrix m = pw ? pw->matrix : parent ? Scene_WorldMatrix(world, parent) : MatrixIdentity();
        push_task(&tasks, &n, &cap, (TransformTask){ changed[i], parent, m, false });
    }
    // Finding a socket's bone poses a model, which only one thread may do
    bool parallel = Jobs_Running() && World_ComponentCount(world, ids.hierarchy) >= PARALLEL_FROM && !p.sockets;
    int first = 0;
    while (parallel && first < n && n - first < TASKS_WANTED) {      // update one here, queue its children
        TransformTask task = tasks[first++];
        Matrix m;
        bool moved;
        const CHierarchy *h = World_GetRaw(world, task.entity, ids.hierarchy);
        update_one(&p, task.entity, task.parent, &task.parent_world, task.parent_moved, &m, &moved, h);
        for (Entity c = h ? h->first_child : ENTITY_NULL; c; c = Scene_NextSibling(world, c))
            if (!push_task(&tasks, &n, &cap, (TransformTask){ c, task.entity, m, moved }))
                update_tree(&p, c, World_GetRaw(world, c, ids.hierarchy), task.entity, &m, moved, 0);
    }
    p.tasks = tasks + first;
    int count = n - first;
    if (parallel) Jobs_ParallelFor(count, count / (Jobs_ThreadCount() * 8) + 1, update_range, &p);
    else if (count) update_range(&p, 0, count, 0);
    Profiler_End(z);
}

// ---------- Files ----------

// Entity <-> file id, sorted by whichever is looked up
typedef struct { Entity entity; uint32_t id; int index; } IdPair;
typedef struct { const IdPair *sorted; int count; } IdMap;

static int by_entity(const void *a, const void *b) {
    Entity x = ((const IdPair *)a)->entity, y = ((const IdPair *)b)->entity;
    return x < y ? -1 : x > y;
}

static int by_id(const void *a, const void *b) {      // equal ids: in list order
    const IdPair *x = a, *y = b;
    if (x->id != y->id) return x->id < y->id ? -1 : 1;
    return x->index - y->index;
}

static int same_id(const void *key, const void *item) {
    uint32_t x = *(const uint32_t *)key, y = ((const IdPair *)item)->id;
    return x < y ? -1 : x > y;
}

static uint32_t to_file_id(uint32_t e, void *user) {
    const IdMap *m = user;
    if (!e || !m->count) return 0;
    IdPair key = { e, 0, 0 };
    const IdPair *found = bsearch(&key, m->sorted, (size_t)m->count, sizeof key, by_entity);
    return found ? found->id : 0;
}

// Gives every pair a different id that is not 0, the first in the list keeping a shared one.
// 'pairs' comes out sorted by entity.
static void unique_ids(const World *world, IdPair *pairs, int count) {
    for (bool again = true; again;) {
        again = false;
        qsort(pairs, (size_t)count, sizeof *pairs, by_id);
        uint32_t previous = 0;
        for (int i = 0; i < count; i++) {
            if (pairs[i].id && pairs[i].id != previous) { previous = pairs[i].id; continue; }
            previous = pairs[i].id;
            pairs[i].id = Scene_RandomId();
            CHierarchy *h = hier(world, pairs[i].entity);      // kept, so the next save says the same
            if (h) h->id = pairs[i].id;
            again = true;                              // the new one is checked too
        }
    }
    qsort(pairs, (size_t)count, sizeof *pairs, by_entity);
}

typedef struct { const TypeInfo *type; ComponentId id; } Saved;

static int by_name(const void *a, const void *b) {
    return strcmp(((const Saved *)a)->type->name, ((const Saved *)b)->type->name);
}

cJSON *Scene_ToJSON(const World *world, const Entity *roots, int root_count) {
    Entity *list = NULL;
    int count = 0, cap = 0;
    if (roots) {
        for (int i = 0; i < root_count; i++) if (World_IsAlive(world, roots[i])) collect(world, roots[i], &list, &count, &cap);
    } else {
        for (Entity r = Scene_FirstRoot(world); r; r = Scene_NextSibling(world, r)) collect(world, r, &list, &count, &cap);
    }
    IdPair *pairs = malloc(sizeof *pairs * (size_t)(count ? count : 1));
    if (!pairs) { free(list); return NULL; }
    for (int i = 0; i < count; i++) pairs[i] = (IdPair){ list[i], Scene_Id(world, list[i]), i };
    unique_ids(world, pairs, count);
    IdMap map = { pairs, count };
    ComponentId hid = World_FindComponent(world, "Hierarchy");
    ComponentId wid = World_FindComponent(world, "WorldTransform");

    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "format", SCENE_FORMAT);
    cJSON *ents = cJSON_AddArrayToObject(root, "entities");
    for (int i = 0; i < count; i++) {
        cJSON *je = cJSON_CreateObject();
        cJSON_AddNumberToObject(je, "id", to_file_id(list[i], &map));
        // Children follow their parents in the list, in order, so the parent id is enough
        cJSON_AddNumberToObject(je, "parent", to_file_id(Scene_Parent(world, list[i]), &map));
        cJSON *comps = cJSON_AddObjectToObject(je, "components");
        ComponentId ids[64];
        int n = World_EntityComponents(world, list[i], ids, 64), saved_count = 0;
        if (n > 64) n = 64;
        Saved saved[64];
        for (int k = 0; k < n; k++) {
            if (ids[k] == hid || ids[k] == wid) continue;   // the tree is written as "parent" above;
                                                            // world transforms are worked out on load
            saved[saved_count++] = (Saved){ World_ComponentType(world, ids[k]), ids[k] };
        }
        qsort(saved, (size_t)saved_count, sizeof *saved, by_name);
        for (int k = 0; k < saved_count; k++) {
            const TypeInfo *t = saved[k].type;
            cJSON *jc = Reflect_ToJSON(t, World_GetRaw(world, list[i], saved[k].id), to_file_id, &map);
            if (jc) cJSON_AddItemToObject(comps, t->name, jc);
        }
        cJSON_AddItemToArray(ents, je);
    }
    free(pairs);
    free(list);
    return root;
}

// Loading: file id -> the entity made for it
static uint32_t from_file_id(uint32_t id, void *user) {
    const IdMap *m = user;
    if (!id || !m->count) return ENTITY_NULL;
    const IdPair *found = bsearch(&id, m->sorted, (size_t)m->count, sizeof *m->sorted, same_id);
    if (!found) return ENTITY_NULL;
    while (found > m->sorted && found[-1].id == id) found--;     // a repeated id means its first entity
    return found->entity;
}

static uint32_t json_id(const cJSON *j) {
    return cJSON_IsNumber(j) && j->valuedouble >= 1 && j->valuedouble <= 0x7FFFFFFF ? (uint32_t)j->valuedouble : 0;
}

// A scene being read in slices (scene.h: Scene_LoadBegin). Scene_FromJSON and Scene_Load run every slice at once.
struct SceneLoad {
    World *world;
    char path[512];
    cJSON *json_owned;                    // the parsed file (Begin from a path); NULL when the caller owns the JSON
    cJSON *upgraded;                      // an older file's upgraded copy
    const cJSON *json, *ents, *je;
    SceneIds ids;
    IdPair *pairs;
    Entity *made;
    Entity parent, *out_roots;
    int max, count, paired, index, roots;
    int phase;                            // 0 read, 1 create entities, 2 fill them, 3 finish, 4 done
    bool ok;
    float fraction;
};

static const char *load_detail(const SceneLoad *l) {
    static const char *names[] = { "Reading the scene file", "Creating entities", "Filling in components", "Finishing", "Done" };
    return names[l->phase < 5 ? l->phase : 4];
}

static void load_prepare(SceneLoad *l) {
    const cJSON *json = l->json;
    l->ents = cJSON_GetObjectItemCaseSensitive(json, "entities");
    if (!cJSON_IsArray(l->ents)) { Log_Error("Scene: no \"entities\" list"); l->phase = 4; return; }
    // An older file is upgraded in memory first (a copy: json is the caller's)
    int format = Migrate_FormatOf(json);
    if (format > SCENE_FORMAT) Log_Warning("Scene: made by a newer engine (format %d); some settings may be ignored", format);
    else if (format < SCENE_FORMAT) {
        l->upgraded = cJSON_Duplicate(json, true);
        if (l->upgraded && Migrate_JSON(MIGRATE_SCENE, l->upgraded) == MIGRATE_OLDER) {
            l->json = l->upgraded;
            l->ents = cJSON_GetObjectItemCaseSensitive(l->json, "entities");
        }
    }
    l->ids = Scene_Register(l->world);
    l->count = cJSON_GetArraySize(l->ents);
    l->pairs = calloc((size_t)(l->count ? l->count : 1), sizeof *l->pairs);
    l->made = calloc((size_t)(l->count ? l->count : 1), sizeof *l->made);
    if (!l->pairs || !l->made) { l->ok = false; l->phase = 4; return; }
    l->je = l->ents->child;
    l->index = 0;
    l->phase = 1;
}

static SceneLoad *load_new(World *world, const cJSON *json, Entity parent, Entity *out_roots, int max) {
    SceneLoad *l = calloc(1, sizeof *l);
    if (!l) return NULL;
    l->world = world; l->json = json; l->parent = parent; l->out_roots = out_roots; l->max = max;
    l->ok = true;
    return l;
}

SceneLoad *Scene_LoadBegin(World *world, const char *path) {
    SceneLoad *l = load_new(world, NULL, ENTITY_NULL, NULL, 0);
    if (!l) return NULL;
    snprintf(l->path, sizeof l->path, "%s", path);
    return l;                                           // nothing is read until the first Scene_LoadStep
}

static void load_entity_create(SceneLoad *l) {
    int i = l->index;
    l->made[i] = Scene_Create(l->world, "", ENTITY_NULL);      // it has a new id until the file's is set
    uint32_t id = json_id(cJSON_GetObjectItemCaseSensitive(l->je, "id"));
    if (!id) { Log_Error("Scene: an entity has no usable id"); return; }
    CHierarchy *h = hier(l->world, l->made[i]);
    if (h) h->id = id;
    if (l->made[i]) l->pairs[l->paired++] = (IdPair){ l->made[i], id, i };
}

static void load_entity_fill(SceneLoad *l, IdMap *map) {
    World *world = l->world;
    const cJSON *je = l->je;
    Entity entity = l->made[l->index];
    if (!entity) return;
    const cJSON *comps = cJSON_GetObjectItemCaseSensitive(je, "components");
    const cJSON *jc;
    cJSON_ArrayForEach(jc, comps) {
        ComponentId cid = World_FindComponent(world, jc->string);
        if (cid == COMPONENT_NONE) {
            const TypeInfo *t = Reflect_Find(jc->string);
            if (t) cid = World_RegisterComponent(world, t);
        }
        if (cid == COMPONENT_NONE) { Log_Error("Scene: unknown component \"%s\" skipped", jc->string); continue; }
        if (cid == l->ids.hierarchy) continue;
        Reflect_FromJSON(World_ComponentType(world, cid), World_AddRaw(world, entity, cid), jc, from_file_id, map);
    }
    // A UI element or canvas (gui.h) lives on the screen: no Transform unless it has one
    if (!cJSON_GetObjectItemCaseSensitive(comps, "Transform") &&
        (cJSON_GetObjectItemCaseSensitive(comps, "Control") || cJSON_GetObjectItemCaseSensitive(comps, "Canvas"))) {
        World_Remove(world, entity, l->ids.transform);
        World_Remove(world, entity, l->ids.world_transform);
    }
    Entity p = from_file_id(json_id(cJSON_GetObjectItemCaseSensitive(je, "parent")), map);
    if (p && p != entity && !Scene_IsAncestor(world, entity, p)) {
        Scene_SetParent(world, entity, p, ENTITY_NULL, false);
    } else {
        if (l->parent) Scene_SetParent(world, entity, l->parent, ENTITY_NULL, false);
        else Scene_SetParent(world, entity, ENTITY_NULL, ENTITY_NULL, false);     // to the end of the roots
        if (l->out_roots && l->roots < l->max) l->out_roots[l->roots] = entity;
        l->roots++;
    }
}

bool Scene_LoadStep(SceneLoad *l, double budget_ms) {
    if (!l) return true;
    double end = GetTime() + budget_ms / 1000.0;
    IdMap map = { l->pairs, l->paired };   // (refreshed when the ids are sorted)
    while (l->phase < 4) {
        if (l->phase == 0) {
            if (!l->json) {
                l->json_owned = VirtualFiles_LoadJSON(l->path);       // text, or the binary form from an export
                if (!l->json_owned) { Log_Error("Scene: could not read %s", l->path); l->ok = false; l->phase = 4; break; }
                l->json = l->json_owned;
            }
            load_prepare(l);
            l->fraction = 0.1f;
        } else if (l->phase == 1) {
            if (l->index < l->count && l->je) {
                load_entity_create(l);
                l->index++; l->je = l->je->next;
                l->fraction = 0.1f + 0.2f * (float)l->index / (float)(l->count ? l->count : 1);
            } else {
                qsort(l->pairs, (size_t)l->paired, sizeof *l->pairs, by_id);
                for (int i = 1; i < l->paired; i++)
                    if (l->pairs[i].id == l->pairs[i - 1].id) Log_Warning("Scene: id %u is used twice; the next save gives one a new id", l->pairs[i].id);
                map.sorted = l->pairs; map.count = l->paired;
                l->je = l->ents->child; l->index = 0; l->phase = 2;
            }
        } else if (l->phase == 2) {
            if (l->index < l->count && l->je) {
                load_entity_fill(l, &map);
                l->index++; l->je = l->je->next;
                l->fraction = 0.3f + 0.65f * (float)l->index / (float)(l->count ? l->count : 1);
            } else l->phase = 3;
        } else {
            Scene_UpdateTransforms(l->world);
            l->fraction = 1.0f;
            l->phase = 4;
        }
        if (l->phase < 4 && budget_ms >= 0 && GetTime() >= end) return false;
    }
    return true;
}

float Scene_LoadProgress(const SceneLoad *l) { return l ? l->fraction : 1.0f; }
const char *Scene_LoadDetail(const SceneLoad *l) { return l ? load_detail(l) : ""; }
int Scene_LoadEntities(const SceneLoad *l) { return l ? l->count : 0; }

void Scene_LoadCancel(SceneLoad *l) {
    if (!l) return;
    l->phase = 4;                                        // what is in the world stays: the caller throws the world away
    Scene_LoadEnd(l, NULL);
}

bool Scene_LoadEnd(SceneLoad *l, int *roots) {
    if (!l) return false;
    if (l->phase < 4) Scene_LoadStep(l, -1);             // finish it first
    bool ok = l->ok;
    if (roots) *roots = l->roots;
    free(l->pairs);
    free(l->made);
    cJSON_Delete(l->upgraded);
    cJSON_Delete(l->json_owned);
    free(l);
    return ok;
}

int Scene_FromJSON(World *world, const cJSON *json, Entity parent, Entity *out_roots, int max) {
    SceneLoad *l = load_new(world, json, parent, out_roots, max);
    if (!l) return 0;
    int roots = 0;
    Scene_LoadEnd(l, &roots);
    return roots;
}

typedef struct { char *data; size_t length, cap; bool failed; } Text;

static void text_add(Text *t, const char *s, size_t n) {
    if (t->failed) return;
    if (t->length + n + 1 > t->cap) {
        size_t cap = t->cap ? t->cap : 4096;
        while (cap < t->length + n + 1) cap *= 2;
        char *grown = cJSON_malloc(cap);
        if (!grown) { t->failed = true; return; }
        if (t->length) memcpy(grown, t->data, t->length);
        cJSON_free(t->data);
        t->data = grown;
        t->cap = cap;
    }
    memcpy(t->data + t->length, s, n);
    t->length += n;
    t->data[t->length] = '\0';
}

static void text_indent(Text *t, int depth) {
    for (int i = 0; i < depth; i++) text_add(t, "\t", 1);
}

// A number, string, true, false or null: as cJSON writes it
static void text_scalar(Text *t, const cJSON *v) {
    // Most are whole numbers or plain text: written here, several times as fast
    if (cJSON_IsNumber(v) && v->valuedouble >= -1e15 && v->valuedouble <= 1e15 &&
        v->valuedouble == (double)(long long)v->valuedouble) {
        char number[24];
        int n = snprintf(number, sizeof number, "%lld", (long long)v->valuedouble);
        text_add(t, number, (size_t)n);
        return;
    }
    if (cJSON_IsString(v) && v->valuestring) {
        const unsigned char *c = (const unsigned char *)v->valuestring;
        while (*c >= 0x20 && *c != '"' && *c != '\\') c++;
        if (!*c) {
            text_add(t, "\"", 1);
            text_add(t, v->valuestring, (size_t)(c - (const unsigned char *)v->valuestring));
            text_add(t, "\"", 1);
            return;
        }
    }
    char *s = cJSON_PrintUnformatted(v);
    if (!s) { t->failed = true; return; }
    text_add(t, s, strlen(s));
    cJSON_free(s);
}

static void text_value(Text *t, const cJSON *v, int depth) {
    bool object = cJSON_IsObject(v);
    if (!object && !cJSON_IsArray(v)) { text_scalar(t, v); return; }
    bool lines = object;
    for (const cJSON *c = v->child; c && !lines; c = c->next) lines = cJSON_IsObject(c) || cJSON_IsArray(c);
    text_add(t, object ? "{" : "[", 1);
    for (const cJSON *c = v->child; c; c = c->next) {
        if (lines) { text_add(t, "\n", 1); text_indent(t, depth + 1); }
        if (object) {
            cJSON key = { 0 };
            key.type = cJSON_String;
            key.valuestring = c->string;
            text_scalar(t, &key);
            text_add(t, ": ", 2);
        }
        text_value(t, c, depth + 1);
        if (c->next) text_add(t, lines ? "," : ", ", lines ? 1 : 2);
    }
    if (lines && v->child) { text_add(t, "\n", 1); text_indent(t, depth); }
    text_add(t, object ? "}" : "]", 1);
}

char *Scene_Text(const cJSON *json) {
    if (!json) return NULL;
    Text t = { 0 };
    text_value(&t, json, 0);
    text_add(&t, "\n", 1);
    if (t.failed) { cJSON_free(t.data); return NULL; }
    return t.data;
}

bool Scene_Save(const World *world, const char *path) {
    cJSON *json = Scene_ToJSON(world, NULL, 0);
    char *text = Scene_Text(json);
    cJSON_Delete(json);
    if (!text) return false;
    bool ok = SaveFileText(path, text);
    cJSON_free(text);
    if (!ok) Log_Error("Scene: could not write %s", path);
    return ok;
}

bool Scene_Load(World *world, const char *path) {
    PROFILE_ZONE(z, "Scene load");
    Profiler_Begin(z);
    SceneLoad *l = Scene_LoadBegin(world, path);
    bool ok = l && Scene_LoadEnd(l, NULL);
    Profiler_End(z);
    return ok;
}

// ---------- Screen points ----------

static bool camera_matrices(const World *world, int width, int height, Matrix *view, Matrix *proj) {
    Camera3D cam;
    if (width <= 0 || height <= 0 || !Scene_MainCamera(world, &cam)) return false;
    double aspect = (double)width / (double)height;
    *view = MatrixLookAt(cam.position, cam.target, cam.up);
    if (cam.projection == CAMERA_ORTHOGRAPHIC) {
        double top = cam.fovy * 0.5, right = top * aspect;
        *proj = MatrixOrtho(-right, right, -top, top, 0.01, 1000.0);
    } else {
        *proj = MatrixPerspective(cam.fovy * DEG2RAD, aspect, 0.01, 10000.0);
    }
    return true;
}

static bool to_screen(Matrix vp, Vector3 p, int width, int height, Vector2 *out) {
    float x = p.x * vp.m0 + p.y * vp.m4 + p.z * vp.m8 + vp.m12;
    float y = p.x * vp.m1 + p.y * vp.m5 + p.z * vp.m9 + vp.m13;
    float w = p.x * vp.m3 + p.y * vp.m7 + p.z * vp.m11 + vp.m15;
    if (w <= 1e-6f) return false;
    out->x = (x / w * 0.5f + 0.5f) * (float)width;
    out->y = (1.0f - (y / w * 0.5f + 0.5f)) * (float)height;
    return true;
}

bool Scene_WorldToScreen(const World *world, Vector3 point, int width, int height, Vector2 *out) {
    Matrix view, proj;
    if (!camera_matrices(world, width, height, &view, &proj)) return false;
    return to_screen(MatrixMultiply(view, proj), point, width, height, out);
}

bool Scene_ScreenRay(const World *world, int width, int height, float x, float y, Vector3 *origin, Vector3 *direction) {
    Camera3D cam;
    if (width <= 0 || height <= 0 || !Scene_MainCamera(world, &cam)) return false;
    // From the camera's own axes, not by inverting the projection: with a near plane of 0.01 and a far plane of 10000 the
    // inverse loses too many digits to aim a ray at a point far from the middle of the screen.
    Vector3 f = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(f, cam.up));
    Vector3 up = Vector3CrossProduct(right, f);
    float aspect = (float)width / (float)height;
    float nx = x / (float)width * 2.0f - 1.0f, ny = 1.0f - y / (float)height * 2.0f;
    if (cam.projection == CAMERA_ORTHOGRAPHIC) {
        float top = cam.fovy * 0.5f, r = top * aspect;
        *origin = Vector3Add(cam.position, Vector3Add(Vector3Scale(right, nx * r), Vector3Scale(up, ny * top)));
        *direction = f;
        return true;
    }
    float t = tanf(cam.fovy * DEG2RAD * 0.5f);
    Vector3 d = Vector3Add(f, Vector3Add(Vector3Scale(right, nx * t * aspect), Vector3Scale(up, ny * t)));
    if (Vector3LengthSqr(d) < 1e-12f) return false;
    *origin = cam.position;
    *direction = Vector3Normalize(d);
    return true;
}

int Scene_EntitiesInRect(const World *world, int width, int height, Rectangle rect, const char *with, Entity *out, int max) {
    Matrix view, proj;
    ComponentId filter = World_FindComponent(world, with && with[0] ? with : "Model");
    ComponentId wt = World_FindComponent(world, "WorldTransform");
    if (filter == COMPONENT_NONE || wt == COMPONENT_NONE || !camera_matrices(world, width, height, &view, &proj)) return 0;
    Matrix vp = MatrixMultiply(view, proj);
    float x0 = fminf(rect.x, rect.x + rect.width), x1 = fmaxf(rect.x, rect.x + rect.width);
    float y0 = fminf(rect.y, rect.y + rect.height), y1 = fmaxf(rect.y, rect.y + rect.height);
    int found = 0;
    ComponentId ids[2] = { filter, wt };
    for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q);) {
        const Matrix *m = &((const CWorldTransform *)q.data[1])->matrix;
        Vector2 s;
        if (!to_screen(vp, (Vector3){ m->m12, m->m13, m->m14 }, width, height, &s)) continue;
        if (s.x < x0 || s.x > x1 || s.y < y0 || s.y > y1) continue;
        if (out && found < max) out[found] = q.entity;
        found++;
    }
    return found;
}
