#include "editor.h"
#include "engine/physics.h"
#include <raymath.h>
#include <math.h>
#include "engine/log.h"
#include "engine/savefile.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

// The edited scene: a World loaded from the project's main scene, and the changes that can
// be made to its structure. Each change is one undo step (a copy of the World before and
// after, see history.c).

static const char *scene_rel(void) {
    return Project_GetString(&ed.project, "main_scene", DEFAULT_SCENE_PATH);
}

void SceneEdit_Open(void) {
    SceneEdit_Close();
    ed.world = World_Create();
    ed.ids = Scene_Register(ed.world);
    Physics_Register(ed.world);          // Collider and RigidBody, so they load and can be added
    Play_ApplyGameTypes(ed.world);       // the game's types, so its components load and can be added
    const char *path = Project_Path(&ed.project, scene_rel());
    if (FileExists(path)) {
        if (Scene_Load(ed.world, path)) Log_Info("Loaded scene %s (%d entities)", scene_rel(), World_EntityCount(ed.world));
    }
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

Entity SceneEdit_Create(const char *name, Entity parent, Vector3 world_pos, const char *model) {
    if (!ed.world) return ENTITY_NULL;
    History_BeginWorld();
    Entity e = Scene_Create(ed.world, name, parent);
    if (!e) { History_CancelWorld(); return ENTITY_NULL; }
    Scene_SetWorldPosition(ed.world, e, world_pos);
    if (model && model[0]) {
        CModel *m = World_AddRaw(ed.world, e, ed.ids.model);
        if (m) snprintf(m->path, sizeof m->path, "%s", AssetDB_RefFor(ed.assets, model));   // survives renames
    }
    Selection_Set(e);
    History_EndWorld("Create");
    return e;
}

Entity SceneEdit_CreateCamera(Vector3 world_pos) {
    if (!ed.world) return ENTITY_NULL;
    bool first = Scene_MainCamera(ed.world, NULL) == ENTITY_NULL;
    History_BeginWorld();
    Entity e = Scene_Create(ed.world, "Camera", ENTITY_NULL);
    if (!e) { History_CancelWorld(); return ENTITY_NULL; }
    Scene_SetWorldPosition(ed.world, e, world_pos);
    CCamera *c = World_AddRaw(ed.world, e, ed.ids.camera);
    if (c) c->main = first;
    Selection_Set(e);
    History_EndWorld("Create camera");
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
    History_BeginWorld();
    Entity e = Scene_Create(ed.world, "Terrain", ENTITY_NULL);
    if (!e) { History_CancelWorld(); return ENTITY_NULL; }
    CTerrain *t = World_AddRaw(ed.world, e, ed.ids.terrain);     // "terrain/<scene name>.terrain"
    if (t) snprintf(t->path, sizeof t->path, "terrain/%s.terrain", GetFileNameWithoutExt(scene_rel()));
    Selection_Set(e);
    History_EndWorld("Create terrain");
    Editor_SyncTerrain();
    if (ed.terrain) Viewport_FocusOn(Terrain_Center(ed.terrain));
    return e;
}

void SceneEdit_DeleteSelected(void) {
    Entity roots[256];
    int n = Selection_Roots(roots, 256);
    if (!n) return;
    History_BeginWorld();
    for (int i = 0; i < n; i++) Scene_DestroyTree(ed.world, roots[i]);
    Selection_Clear();
    History_EndWorld(n == 1 ? "Delete" : "Delete several");
}

void SceneEdit_DuplicateSelected(void) {
    Entity roots[256];
    int n = Selection_Roots(roots, 256);
    if (!n) return;
    History_BeginWorld();
    Selection_Clear();
    for (int i = 0; i < n; i++) {
        cJSON *json = Scene_ToJSON(ed.world, &roots[i], 1);
        Entity copy = ENTITY_NULL;
        if (json && Scene_FromJSON(ed.world, json, Scene_Parent(ed.world, roots[i]), &copy, 1) == 1 && copy) {
            // Right after the original, not at the end of the list
            Entity next = Scene_NextSibling(ed.world, roots[i]);
            if (next && next != copy) Scene_SetParent(ed.world, copy, Scene_Parent(ed.world, roots[i]), next, false);
            Selection_Add(copy);
        }
        cJSON_Delete(json);
    }
    History_EndWorld("Duplicate");
}

bool SceneEdit_Reparent(Entity child, Entity parent, Entity before) {
    if (!ed.world || child == parent) return false;
    if (parent && Scene_IsAncestor(ed.world, child, parent)) return false;
    History_BeginWorld();
    bool ok = Scene_SetParent(ed.world, child, parent, before, true);
    if (ok) History_EndWorld("Reparent"); else History_CancelWorld();
    return ok;
}

bool SceneEdit_MoveSelected(Entity parent, Entity before) {
    if (!ed.world) return false;
    Entity roots[256];
    int n = Selection_Roots(roots, 256);
    for (int i = 0; i < n; i++)
        if (roots[i] == parent || (parent && Scene_IsAncestor(ed.world, roots[i], parent))) return false;
    if (!n) return false;
    History_BeginWorld();
    for (int i = 0; i < n; i++) if (roots[i] != before) Scene_SetParent(ed.world, roots[i], parent, before, true);
    History_EndWorld("Reparent");
    return true;
}

void SceneEdit_Rename(Entity e, const char *name) {
    CName *n = ed.world ? World_GetRaw(ed.world, e, ed.ids.name) : NULL;
    if (!n || strcmp(n->text, name) == 0) return;
    CName before = *n;
    snprintf(n->text, sizeof n->text, "%s", name);
    History_Values(e, ed.ids.name, &before, n, sizeof *n);
}

void SceneEdit_AddComponent(Entity e, ComponentId c) {
    if (!ed.world || World_Has(ed.world, e, c)) return;
    History_BeginWorld();
    void *data = World_AddRaw(ed.world, e, c);
    const TypeInfo *t = World_ComponentType(ed.world, c);
    const CModel *m = World_GetRaw(ed.world, e, ed.ids.model);
    if (data && t && strcmp(t->name, "Collider") == 0 && m && m->path[0]) {   // a new collider fits the model's box
        CCollider *cc = data;
        BoundingBox b = ModelCache_Bounds(ed.models, m->path);
        cc->half_extents = Vector3Scale(Vector3Subtract(b.max, b.min), 0.5f);
        cc->offset = Vector3Scale(Vector3Add(b.min, b.max), 0.5f);
        cc->radius = fmaxf(cc->half_extents.x, cc->half_extents.z);              // a capsule stands up in it
        cc->half_height = fmaxf(0.0f, cc->half_extents.y - cc->radius);
    }
    History_EndWorld("Add component");
}

void SceneEdit_RemoveComponent(Entity e, ComponentId c) {
    if (!ed.world || !World_Has(ed.world, e, c)) return;
    History_BeginWorld();
    World_Remove(ed.world, e, c);
    History_EndWorld("Remove component");
}

// Core components every scene entity keeps (the Inspector offers no Remove for them)
bool SceneEdit_IsCore(ComponentId c) {
    return c == ed.ids.name || c == ed.ids.transform || c == ed.ids.world_transform || c == ed.ids.hierarchy;
}
