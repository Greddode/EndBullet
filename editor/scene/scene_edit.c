#include "app/editor.h"
#include "engine/sprite2d.h"
#include "engine/tilemap.h"
#include <math.h>
#include "engine/scatter.h"
#include "engine/lighting.h"
#include "engine/sky.h"
#include "engine/water.h"
#include "engine/reflection_probe.h"
#include "engine/decal.h"
#include "engine/light_volume.h"
#include "engine/mist.h"
#include "engine/postfx.h"
#include "engine/particles.h"
#include "undo/scene_cmd.h"
#include "engine/physics.h"
#include "engine/splinemesh.h"
#include <raymath.h>
#include <math.h>
#include "engine/log.h"
#include "engine/savefile.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

// The edited scene: a World loaded from the project's main scene, and the changes that can
// be made to its structure. Each change is one undo step, made of scene commands
// (scene_cmd.c) that keep only what they change.

static const char *scene_rel(void) {
    return Project_GetString(&ed.project, "main_scene", DEFAULT_SCENE_PATH);
}

static World *new_world(SceneIds *ids) {
    World *world = World_Create();
    *ids = Scene_Register(world);
    Physics_Register(world);                 // Collider and RigidBody, so they load and can be added
    Play_ApplyGameTypes(world);              // the game's types, so its components load and can be added
    return world;
}

static SceneLoad *opening;                   // the project's scene being read in slices (SceneEdit_OpenBegin)

void SceneEdit_OpenBegin(void) {
    SceneEdit_Close();
    ed.world = new_world(&ed.ids);
    const char *path = Project_Path(&ed.project, scene_rel());
    if (FileExists(path)) opening = Scene_LoadBegin(ed.world, path);
}

bool SceneEdit_OpenStep(double budget_ms, float *fraction, const char **detail) {
    if (!opening) { *fraction = 1; *detail = ""; return true; }
    bool done = Scene_LoadStep(opening, budget_ms);
    *fraction = Scene_LoadProgress(opening);
    *detail = Scene_LoadDetail(opening);
    return done;
}

void SceneEdit_OpenEnd(void) {
    if (opening) {
        if (Scene_LoadEnd(opening, NULL)) Log_Info("Loaded scene %s (%d entities)", scene_rel(), World_EntityCount(ed.world));
        opening = NULL;
    }
    MissingAssets_Report();
}

void SceneEdit_Open(void) {
    SceneEdit_OpenBegin();
    float f; const char *d;
    SceneEdit_OpenStep(-1, &f, &d);
    SceneEdit_OpenEnd();
}

bool SceneEdit_Load(const char *path) {
    SceneIds ids;
    World *world = new_world(&ids);
    if (!Scene_Load(world, path)) { World_Destroy(world); return false; }
    SceneEdit_Close();
    ed.world = world;
    ed.ids = ids;
    MissingAssets_Report();
    return true;
}

void SceneEdit_Close(void) {
    if (opening) { Scene_LoadCancel(opening); opening = NULL; }
    LightBakeEdit_Cancel();
    Selection_Clear();
    if (ed.world) World_Destroy(ed.world);
    ed.world = NULL;
}

bool SceneEdit_Save(void) {
    if (!ed.world) return true;
    char rel[PROJECT_PATH_MAX];
    snprintf(rel, sizeof rel, "%s", scene_rel());
    char folder[PROJECT_PATH_MAX];
    snprintf(folder, sizeof folder, "%s", Project_Path(&ed.project, rel));
    char *slash = strrchr(folder, '/');
    if (slash) { *slash = 0; SaveFile_MakeFolder(folder); }
    if (!Scene_Save(ed.world, Project_Path(&ed.project, rel))) return false;
    Scatter_SaveDirty();                              // the scatter files that changed
    Project_SetString(&ed.project, "main_scene", rel);
    return true;
}

void SceneEdit_Frame(void) {
    if (!ed.world) return;
    Selection_Validate();
    if (!Play_IsPlaying()) Scene_Animate(ed.world, GetFrameTime());   // previews Animators
    Scene_UpdateTransforms(ed.world);
    if (!Play_IsPlaying()) SplineMeshes_Update(ed.world, ed.models, ed.terrain);   // walls, roads and fences follow their curves
}

// ---------- Changes (each one undo step) ----------

// The step's commands run between begin() and end(); the selection is kept with the step
static void begin(const char *label) { History_Begin(label); }
static void end(void) { History_End(); if (!Play_IsPlaying()) Editor_MarkDirty(); }

Entity SceneEdit_Create(const char *name, Entity parent, Vector3 world_pos, const char *model) {
    if (!ed.world) return ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, name, parent);
    if (!entity) return ENTITY_NULL;
    Scene_SetWorldPosition(ed.world, entity, world_pos);
    if (model && model[0]) {
        CModel *m = World_AddRaw(ed.world, entity, ed.ids.model);
        if (m) snprintf(m->path, sizeof m->path, "%s", AssetDatabase_RefFor(ed.assets, model));   // survives renames
    }
    begin("Create");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreateLight(int type, Vector3 world_pos) {
    static const char *names[] = { "Sun", "Point light", "Spot light", "Area light" };
    if (!ed.world || type < LIGHT_DIRECTIONAL || type > LIGHT_AREA) return ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, names[type], ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    Scene_SetWorldPosition(ed.world, entity, world_pos);
    ComponentId id = World_RegisterComponent(ed.world, &CLightType);
    CLight *l = World_AddRaw(ed.world, entity, id);
    CTransform *t = World_GetRaw(ed.world, entity, ed.ids.transform);
    if (l) {
        Reflect_SetDefaults(&CLightType, l);
        l->type = type;
        l->intensity = Light_DefaultIntensity(type);
        if (type == LIGHT_SPOT) l->range = 15;
    }
    if (t && type == LIGHT_DIRECTIONAL) t->rotation = QuaternionFromEuler(-50 * DEG2RAD, 30 * DEG2RAD, 0);
    if (t && (type == LIGHT_SPOT || type == LIGHT_AREA)) t->rotation = QuaternionFromEuler(-90 * DEG2RAD, 0, 0);
    Scene_UpdateTransforms(ed.world);
    begin("Create light");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreatePostEffect(void) {
    if (!ed.world) return ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, "Post effect", ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    CPostEffect *p = World_AddRaw(ed.world, entity, World_RegisterComponent(ed.world, &CPostEffectType));
    if (p) Reflect_SetDefaults(&CPostEffectType, p);
    Scene_UpdateTransforms(ed.world);
    begin("Create post effect");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreatePostFx(void) {
    if (!ed.world) return ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, "Post-processing", ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    CPostFx *p = World_AddRaw(ed.world, entity, World_RegisterComponent(ed.world, &CPostFxType));
    if (p) Reflect_SetDefaults(&CPostFxType, p);
    Scene_UpdateTransforms(ed.world);
    begin("Create post-processing");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreateSky(void) {
    if (!ed.world) return ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, "Sky", ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    CSky *s = World_AddRaw(ed.world, entity, World_RegisterComponent(ed.world, &CSkyType));
    if (s) {
        Reflect_SetDefaults(&CSkyType, s);
        s->mode = SKY_REALISTIC;
        s->clouds = 0.4f;
        s->high_clouds = 0.4f;
        s->light = 0.6f;                     // (off by default, so scenes made before it look as they did)
    }
    Scene_UpdateTransforms(ed.world);
    begin("Create sky");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreateWater(Vector3 world_pos) {
    if (!ed.world) return ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, "Water", ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    CWater *water = World_AddRaw(ed.world, entity, World_RegisterComponent(ed.world, &CWaterType));
    if (water) {
        Reflect_SetDefaults(&CWaterType, water);
        water->clarity = 5;                  // (0 by default, so sheets made before it look as they did)
        water->waves = 0.15f;
        water->wave_length = 6;
    }
    Scene_SetWorldPosition(ed.world, entity, world_pos);
    Scene_UpdateTransforms(ed.world);
    begin("Create water");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreateReflectionProbe(Vector3 world_pos) {
    if (!ed.world) return ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, "Reflection probe", ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    CReflectionProbe *p = World_AddRaw(ed.world, entity, World_RegisterComponent(ed.world, &CReflectionProbeType));
    if (p) {
        Reflect_SetDefaults(&CReflectionProbeType, p);
        world_pos.y += p->size.y * 0.5f - 0.1f;                            // the box stands on what was clicked, and holds its surface
    }
    Scene_SetWorldPosition(ed.world, entity, world_pos);
    Scene_UpdateTransforms(ed.world);
    begin("Create reflection probe");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreateDecal(Vector3 at, Vector3 normal) {
    if (!ed.world) return ENTITY_NULL;
    Entity entity = Decal_Place(ed.world, "", at, normal, 1, 0, 0);
    if (!entity) return ENTITY_NULL;
    begin("Create decal");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

// What shows a MistVolume: the scene's PostFx with Mist on. Its density stays 0 then, so that only the box has any
static void want_mist(void) {
    ComponentId id = World_RegisterComponent(ed.world, &CPostFxType);
    const CPostFx *now = PostFx_Find(ed.world);
    if (now && now->mist) return;
    for (Query q = World_Query(ed.world, &id, 1); now && Query_Next(&q);) {
        CPostFx *p = q.data[0];
        if (p != now) continue;
        CPostFx before = *p;
        p->mist = true;
        p->mist_density = 0;
        History_Values(q.entity, id, &before, p, sizeof *p);
        return;
    }
    Entity entity = Scene_Create(ed.world, "Post-processing", ENTITY_NULL);
    CPostFx *p = entity ? World_AddRaw(ed.world, entity, id) : NULL;
    if (!p) return;
    Reflect_SetDefaults(&CPostFxType, p);
    p->bloom = false;
    p->tonemap = TONEMAP_NONE;                                             // (the rest of the picture stays as it was)
    p->mist = true;
    p->mist_density = 0;
    SceneCmd_Created(&ed.world, entity);
}

Entity SceneEdit_CreateMistVolume(Vector3 world_pos) {
    if (!ed.world) return ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, "Mist volume", ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    CMistVolume *v = World_AddRaw(ed.world, entity, World_RegisterComponent(ed.world, &CMistVolumeType));
    if (v) {
        Reflect_SetDefaults(&CMistVolumeType, v);
        world_pos.y += v->size.y * 0.5f - v->blend;                        // thick at the ground
    }
    Scene_SetWorldPosition(ed.world, entity, world_pos);
    begin("Create mist volume");
    want_mist();
    Scene_UpdateTransforms(ed.world);
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreatePostFxArea(Vector3 world_pos) {
    if (!ed.world) return ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, "Effect area", ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    ComponentId id = World_RegisterComponent(ed.world, &CPostFxType), area = World_RegisterComponent(ed.world, &CPostFxAreaType);
    const CPostFx *now = PostFx_Find(ed.world);
    CPostFx like = now ? *now : *(const CPostFx *)CPostFxType.defaults;    // starts as the scene looks; what is changed shows inside
    CPostFxArea *a = World_AddRaw(ed.world, entity, area);
    if (a) { Reflect_SetDefaults(&CPostFxAreaType, a); world_pos.y += a->size.y * 0.5f; }
    CPostFx *p = World_AddRaw(ed.world, entity, id);
    if (p) {
        *p = like;
        if (!now) { p->bloom = false; p->tonemap = TONEMAP_NONE; }
    }
    Scene_SetWorldPosition(ed.world, entity, world_pos);
    begin("Create effect area");
    Scene_UpdateTransforms(ed.world);
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreateLightVolume(Vector3 world_pos) {
    if (!ed.world) return ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, "Light volume", ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    CLightVolume *v = World_AddRaw(ed.world, entity, World_RegisterComponent(ed.world, &CLightVolumeType));
    if (v) {
        Reflect_SetDefaults(&CLightVolumeType, v);
        world_pos.y += v->size.y * 0.5f - 0.5f;                            // what was clicked lies in the box
    }
    Scene_SetWorldPosition(ed.world, entity, world_pos);
    Scene_UpdateTransforms(ed.world);
    begin("Create light volume");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreateParticles(bool fog, Vector3 world_pos) {
    if (!ed.world) return ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, fog ? "Fog" : "Particles", ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    Scene_SetWorldPosition(ed.world, entity, world_pos);
    CParticles *p = World_AddRaw(ed.world, entity, World_RegisterComponent(ed.world, &CParticlesType));
    if (p) {
        if (fog) *p = Particles_FogPreset();
        else Reflect_SetDefaults(&CParticlesType, p);
    }
    Scene_UpdateTransforms(ed.world);
    begin(fog ? "Create fog" : "Create particles");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreateCamera(Vector3 world_pos) {
    if (!ed.world) return ENTITY_NULL;
    bool first = Scene_MainCamera(ed.world, NULL) == ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, "Camera", ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    Scene_SetWorldPosition(ed.world, entity, world_pos);
    CCamera *c = World_AddRaw(ed.world, entity, ed.ids.camera);
    if (c) c->main = first;
    begin("Create camera");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreateSprite(const char *image, Vector3 world_pos) {
    if (!ed.world) return ENTITY_NULL;
    const char *name = image && image[0] ? GetFileNameWithoutExt(image) : "Sprite";
    Entity entity = Scene_Create(ed.world, name, ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    Scene_SetWorldPosition(ed.world, entity, world_pos);
    CSprite *s = World_AddRaw(ed.world, entity, World_FindComponent(ed.world, "Sprite"));
    if (s && image && image[0]) snprintf(s->texture, sizeof s->texture, "%s", AssetDatabase_RefFor(ed.assets, image));
    begin("Create sprite");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreateTileMap(const char *tileset, const char *map, Vector3 world_pos) {
    if (!ed.world) return ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, "Tile map", ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    Scene_SetWorldPosition(ed.world, entity, (Vector3){ floorf(world_pos.x), floorf(world_pos.y), world_pos.z });
    CTileMap *m = World_AddRaw(ed.world, entity, World_FindComponent(ed.world, "TileMap"));
    if (m) {
        snprintf(m->tileset, sizeof m->tileset, "%s", tileset);
        snprintf(m->map, sizeof m->map, "%s", map);
    }
    begin("Create tile map");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreateCamera2D(Vector3 world_pos) {
    if (!ed.world) return ENTITY_NULL;
    bool first = Camera2D_Find(ed.world, NULL) == ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, "Camera 2D", ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    Scene_SetWorldPosition(ed.world, entity, world_pos);
    CCamera2D *c = World_AddRaw(ed.world, entity, World_FindComponent(ed.world, "Camera2D"));
    if (c) c->main = first;
    begin("Create 2D camera");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    return entity;
}

Entity SceneEdit_CreateTerrain(void) {
    if (!ed.world) return ENTITY_NULL;
    if (Scene_TerrainPath(ed.world, NULL)[0]) {
        Log_Error("This scene already has a terrain (one per scene for now)");
        return ENTITY_NULL;
    }
    if (ed.terrain) {
        Log_Error("This project's terrain comes from project.json (main_terrain); remove that to use a Terrain entity");
        return ENTITY_NULL;
    }
    Entity entity = Scene_Create(ed.world, "Terrain", ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    CTerrain *t = World_AddRaw(ed.world, entity, ed.ids.terrain);     // "terrain/<scene name>.terrain"
    if (t) snprintf(t->path, sizeof t->path, "terrain/%s.terrain", GetFileNameWithoutExt(scene_rel()));
    begin("Create terrain");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    end();
    Editor_SyncTerrain();
    if (ed.terrain) Viewport_FocusOn(Terrain_Center(ed.terrain));
    return entity;
}

void SceneEdit_DeleteSelected(void) {
    if (SplineView_DeleteSelectedPoint()) return;          // Delete over a spline with a point selected removes the point
    Entity roots[256];
    int n = Selection_Roots(roots, 256);
    if (!n) return;
    begin(n == 1 ? "Delete" : "Delete several");
    for (int i = 0; i < n; i++) SceneCmd_Delete(&ed.world, roots[i]);
    Selection_Clear();
    end();
}

void SceneEdit_DuplicateSelected(void) {
    Entity roots[256];
    int n = Selection_Roots(roots, 256);
    if (!n) return;
    begin("Duplicate");
    Selection_Clear();
    for (int i = 0; i < n; i++) {
        cJSON *json = Scene_ToJSON(ed.world, &roots[i], 1);
        Entity copy = ENTITY_NULL;
        if (json && Scene_FromJSON(ed.world, json, Scene_Parent(ed.world, roots[i]), &copy, 1) == 1 && copy) {
            Scene_NewIds(ed.world, copy);
            // Right after the original, not at the end of the list
            Entity next = Scene_NextSibling(ed.world, roots[i]);
            if (next && next != copy) Scene_SetParent(ed.world, copy, Scene_Parent(ed.world, roots[i]), next, false);
            SceneCmd_Created(&ed.world, copy);
            Selection_Add(copy);
        }
        cJSON_Delete(json);
    }
    end();
}

bool SceneEdit_Reparent(Entity child, Entity parent, Entity before) {
    if (!ed.world || child == parent) return false;
    if (parent && Scene_IsAncestor(ed.world, child, parent)) return false;
    begin("Reparent");
    bool ok = SceneCmd_Reparent(&ed.world, child, parent, before, true);
    end();
    return ok;
}

bool SceneEdit_MoveSelected(Entity parent, Entity before) {
    if (!ed.world) return false;
    Entity roots[256];
    int n = Selection_Roots(roots, 256);
    for (int i = 0; i < n; i++)
        if (roots[i] == parent || (parent && Scene_IsAncestor(ed.world, roots[i], parent))) return false;
    if (!n) return false;
    begin("Reparent");
    for (int i = 0; i < n; i++) if (roots[i] != before) SceneCmd_Reparent(&ed.world, roots[i], parent, before, true);
    end();
    return true;
}

void SceneEdit_Rename(Entity entity, const char *name) {
    if (!ed.world || Play_IsPlaying()) { if (ed.world) Scene_SetName(ed.world, entity, name); return; }
    if (SceneCmd_Rename(&ed.world, entity, name)) Editor_MarkDirty();
}

void SceneEdit_AddComponent(Entity entity, ComponentId c) {
    if (!ed.world || World_Has(ed.world, entity, c)) return;
    begin("Add component");
    SceneCmd_AddComponent(&ed.world, entity, c);
    void *data = World_GetRaw(ed.world, entity, c);
    const TypeInfo *t = World_ComponentType(ed.world, c);
    const CModel *m = World_GetRaw(ed.world, entity, ed.ids.model);
    if (data && t && strcmp(t->name, "Collider") == 0 && m && m->path[0]) {   // a new collider fits the model's box
        CCollider before = *(CCollider *)data, *cc = data;
        BoundingBox b = ModelCache_Bounds(ed.models, m->path);
        cc->half_extents = Vector3Scale(Vector3Subtract(b.max, b.min), 0.5f);
        cc->offset = Vector3Scale(Vector3Add(b.min, b.max), 0.5f);
        cc->radius = fmaxf(cc->half_extents.x, cc->half_extents.z);              // a capsule stands up in it
        cc->half_height = fmaxf(0.0f, cc->half_extents.y - cc->radius);
        History_Values(entity, c, &before, cc, sizeof *cc);
    }
    end();
}

void SceneEdit_RemoveComponent(Entity entity, ComponentId c) {
    if (!ed.world || !World_Has(ed.world, entity, c)) return;
    begin("Remove component");
    SceneCmd_RemoveComponent(&ed.world, entity, c);
    end();
}

// Core components every scene entity keeps (the Inspector offers no Remove for them)
bool SceneEdit_IsCore(ComponentId c) {
    return c == ed.ids.name || c == ed.ids.transform || c == ed.ids.world_transform || c == ed.ids.hierarchy;
}
