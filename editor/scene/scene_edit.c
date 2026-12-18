#include "app/editor.h"
#include "engine/scatter.h"
#include "engine/lighting.h"
#include "engine/sky.h"
#include "engine/particles.h"
#include "undo/scene_cmd.h"
#include "engine/physics.h"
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
    World *w = World_Create();
    *ids = Scene_Register(w);
    Physics_Register(w);                 // Collider and RigidBody, so they load and can be added
    Play_ApplyGameTypes(w);              // the game's types, so its components load and can be added
    return w;
}

void SceneEdit_Open(void) {
    SceneEdit_Close();
    ed.world = new_world(&ed.ids);
    const char *path = Project_Path(&ed.project, scene_rel());
    if (FileExists(path)) {
        if (Scene_Load(ed.world, path)) Log_Info("Loaded scene %s (%d entities)", scene_rel(), World_EntityCount(ed.world));
    }
    MissingAssets_Report();
}

bool SceneEdit_Load(const char *path) {
    SceneIds ids;
    World *w = new_world(&ids);
    if (!Scene_Load(w, path)) { World_Destroy(w); return false; }
    SceneEdit_Close();
    ed.world = w;
    ed.ids = ids;
    MissingAssets_Report();
    return true;
}

void SceneEdit_Close(void) {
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
}

// ---------- Changes (each one undo step) ----------

// The step's commands run between begin() and end(); the selection is kept with the step
static void begin(const char *label) { History_Begin(label); }
static void end(void) { History_End(); if (!Play_IsPlaying()) Editor_MarkDirty(); }

Entity SceneEdit_Create(const char *name, Entity parent, Vector3 world_pos, const char *model) {
    if (!ed.world) return ENTITY_NULL;
    Entity e = Scene_Create(ed.world, name, parent);
    if (!e) return ENTITY_NULL;
    Scene_SetWorldPosition(ed.world, e, world_pos);
    if (model && model[0]) {
        CModel *m = World_AddRaw(ed.world, e, ed.ids.model);
        if (m) snprintf(m->path, sizeof m->path, "%s", AssetDB_RefFor(ed.assets, model));   // survives renames
    }
    begin("Create");
    SceneCmd_Created(&ed.world, e);
    Selection_Set(e);
    end();
    return e;
}

Entity SceneEdit_CreateLight(int type, Vector3 world_pos) {
    static const char *names[] = { "Sun", "Point light", "Spot light", "Area light" };
    if (!ed.world || type < LIGHT_DIRECTIONAL || type > LIGHT_AREA) return ENTITY_NULL;
    Entity e = Scene_Create(ed.world, names[type], ENTITY_NULL);
    if (!e) return ENTITY_NULL;
    Scene_SetWorldPosition(ed.world, e, world_pos);
    ComponentId id = World_RegisterComponent(ed.world, &CLightType);
    CLight *l = World_AddRaw(ed.world, e, id);
    CTransform *t = World_GetRaw(ed.world, e, ed.ids.transform);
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
    SceneCmd_Created(&ed.world, e);
    Selection_Set(e);
    end();
    return e;
}

Entity SceneEdit_CreateSky(void) {
    if (!ed.world) return ENTITY_NULL;
    Entity e = Scene_Create(ed.world, "Sky", ENTITY_NULL);
    if (!e) return ENTITY_NULL;
    CSky *s = World_AddRaw(ed.world, e, World_RegisterComponent(ed.world, &CSkyType));
    if (s) Reflect_SetDefaults(&CSkyType, s);
    Scene_UpdateTransforms(ed.world);
    begin("Create sky");
    SceneCmd_Created(&ed.world, e);
    Selection_Set(e);
    end();
    return e;
}

Entity SceneEdit_CreateParticles(bool fog, Vector3 world_pos) {
    if (!ed.world) return ENTITY_NULL;
    Entity e = Scene_Create(ed.world, fog ? "Fog" : "Particles", ENTITY_NULL);
    if (!e) return ENTITY_NULL;
    Scene_SetWorldPosition(ed.world, e, world_pos);
    CParticles *p = World_AddRaw(ed.world, e, World_RegisterComponent(ed.world, &CParticlesType));
    if (p) {
        if (fog) *p = Particles_FogPreset();
        else Reflect_SetDefaults(&CParticlesType, p);
    }
    Scene_UpdateTransforms(ed.world);
    begin(fog ? "Create fog" : "Create particles");
    SceneCmd_Created(&ed.world, e);
    Selection_Set(e);
    end();
    return e;
}

Entity SceneEdit_CreateCamera(Vector3 world_pos) {
    if (!ed.world) return ENTITY_NULL;
    bool first = Scene_MainCamera(ed.world, NULL) == ENTITY_NULL;
    Entity e = Scene_Create(ed.world, "Camera", ENTITY_NULL);
    if (!e) return ENTITY_NULL;
    Scene_SetWorldPosition(ed.world, e, world_pos);
    CCamera *c = World_AddRaw(ed.world, e, ed.ids.camera);
    if (c) c->main = first;
    begin("Create camera");
    SceneCmd_Created(&ed.world, e);
    Selection_Set(e);
    end();
    return e;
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
    Entity e = Scene_Create(ed.world, "Terrain", ENTITY_NULL);
    if (!e) return ENTITY_NULL;
    CTerrain *t = World_AddRaw(ed.world, e, ed.ids.terrain);     // "terrain/<scene name>.terrain"
    if (t) snprintf(t->path, sizeof t->path, "terrain/%s.terrain", GetFileNameWithoutExt(scene_rel()));
    begin("Create terrain");
    SceneCmd_Created(&ed.world, e);
    Selection_Set(e);
    end();
    Editor_SyncTerrain();
    if (ed.terrain) Viewport_FocusOn(Terrain_Center(ed.terrain));
    return e;
}

void SceneEdit_DeleteSelected(void) {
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

void SceneEdit_Rename(Entity e, const char *name) {
    if (!ed.world || Play_IsPlaying()) { if (ed.world) Scene_SetName(ed.world, e, name); return; }
    if (SceneCmd_Rename(&ed.world, e, name)) Editor_MarkDirty();
}

void SceneEdit_AddComponent(Entity e, ComponentId c) {
    if (!ed.world || World_Has(ed.world, e, c)) return;
    begin("Add component");
    SceneCmd_AddComponent(&ed.world, e, c);
    void *data = World_GetRaw(ed.world, e, c);
    const TypeInfo *t = World_ComponentType(ed.world, c);
    const CModel *m = World_GetRaw(ed.world, e, ed.ids.model);
    if (data && t && strcmp(t->name, "Collider") == 0 && m && m->path[0]) {   // a new collider fits the model's box
        CCollider before = *(CCollider *)data, *cc = data;
        BoundingBox b = ModelCache_Bounds(ed.models, m->path);
        cc->half_extents = Vector3Scale(Vector3Subtract(b.max, b.min), 0.5f);
        cc->offset = Vector3Scale(Vector3Add(b.min, b.max), 0.5f);
        cc->radius = fmaxf(cc->half_extents.x, cc->half_extents.z);              // a capsule stands up in it
        cc->half_height = fmaxf(0.0f, cc->half_extents.y - cc->radius);
        History_Values(e, c, &before, cc, sizeof *cc);
    }
    end();
}

void SceneEdit_RemoveComponent(Entity e, ComponentId c) {
    if (!ed.world || !World_Has(ed.world, e, c)) return;
    begin("Remove component");
    SceneCmd_RemoveComponent(&ed.world, e, c);
    end();
}

// Core components every scene entity keeps (the Inspector offers no Remove for them)
bool SceneEdit_IsCore(ComponentId c) {
    return c == ed.ids.name || c == ed.ids.transform || c == ed.ids.world_transform || c == ed.ids.hierarchy;
}
