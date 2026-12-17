#include "app/editor.h"
#include "undo/scene_cmd.h"
#include "engine/prefab.h"
#include "engine/savefile.h"
#include "engine/log.h"
#include "cJSON.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

// Prefabs in the editor (engine/prefab.h): Save as Prefab from the Scene panel, placing one
// from the Files panel, and Apply / Revert on an instance in the Inspector. Each is one undo
// step, the prefab file it wrote included.

#define PREFAB_FOLDER "assets/prefabs"

static ComponentId prefab_id(void) { return World_FindComponent(ed.world, "Prefab"); }

// The project-relative path of a Prefab component's file
static const char *file_of(const CPrefab *p) {
    const char *rel = Asset_IsRef(p->path) ? Assets_Resolve(ed.project.root, p->path) : p->path;
    return rel ? rel : "";
}

// Prefab files are not changed while playing: Stop throws the scene's changes away
static bool refused_in_play(void) {
    if (Play_IsPlaying()) Log_Info("Stop playing first: prefab files are not changed in Play mode");
    return Play_IsPlaying();
}

bool PrefabEdit_Save(Entity e) {
    if (!ed.world || !World_IsAlive(ed.world, e) || refused_in_play()) return false;
    char name[64];
    snprintf(name, sizeof name, "%s", Scene_Name(ed.world, e)[0] ? Scene_Name(ed.world, e) : "Prefab");
    for (char *c = name; *c; c++) if (!isalnum((unsigned char)*c) && *c != '-') *c = '_';
    SaveFile_MakeFolder(Project_Path(&ed.project, PREFAB_FOLDER));
    char rel[PROJECT_PATH_MAX];
    snprintf(rel, sizeof rel, PREFAB_FOLDER "/%s" PREFAB_EXT, name);
    for (int i = 2; FileExists(Project_Path(&ed.project, rel)) && i < 1000; i++)
        snprintf(rel, sizeof rel, PREFAB_FOLDER "/%s_%d" PREFAB_EXT, name, i);
    cJSON *j = Prefab_ToJSON(ed.world, e);
    char *text = j ? cJSON_Print(j) : NULL;
    cJSON_Delete(j);
    if (!text || !SaveFileText(Project_Path(&ed.project, rel), text)) {
        Log_Error("Prefab: could not write %s", rel);
        cJSON_free(text);
        return false;
    }
    AssetDB_Poll(ed.assets);                      // gives the new file its GUID
    History_Begin("Save as prefab");
    History_File(rel, NULL, text);                // undo removes the file again
    SceneCmd_AddComponent(&ed.world, e, prefab_id());   // unless it was an instance already
    CPrefab *p = World_GetRaw(ed.world, e, prefab_id());
    if (p) {
        CPrefab before = *p;
        snprintf(p->path, sizeof p->path, "%s", AssetDB_RefFor(ed.assets, rel));
        History_Values(e, prefab_id(), &before, p, sizeof *p);
    }
    History_End();
    Editor_MarkDirty();
    cJSON_free(text);
    Files_Refresh();
    Log_Info("Saved prefab %s", rel);
    return true;
}

Entity PrefabEdit_Place(const char *rel, Vector3 at) {
    if (!ed.world) return ENTITY_NULL;
    cJSON *j = Prefab_Load(ed.project.root, rel);
    if (!j) return ENTITY_NULL;
    Entity e = Prefab_Instantiate(ed.world, j, AssetDB_RefFor(ed.assets, rel), ENTITY_NULL, at);
    cJSON_Delete(j);
    if (!e) return ENTITY_NULL;
    History_Begin("Place prefab");
    SceneCmd_Created(&ed.world, e);
    Selection_Set(e);
    History_End();
    Editor_MarkDirty();
    return e;
}

// Writes the instance as the prefab, then merges that change into every other instance.
// One undo step, the file included.
void PrefabEdit_Apply(Entity e) {
    const CPrefab *p = World_GetRaw(ed.world, e, prefab_id());
    if (!p || refused_in_play()) return;
    char rel[PROJECT_PATH_MAX];
    snprintf(rel, sizeof rel, "%s", file_of(p));
    cJSON *old = Prefab_Load(ed.project.root, rel);
    cJSON *now = Prefab_ToJSON(ed.world, e);
    char *old_text = LoadFileText(Project_Path(&ed.project, rel));
    char *new_text = now ? cJSON_Print(now) : NULL;
    if (!old || !now || !new_text) goto done;
    History_BeginWorld("Apply prefab");
    if (!SaveFileText(Project_Path(&ed.project, rel), new_text)) {
        Log_Error("Prefab: could not write %s", rel);
        History_CancelWorld();
        goto done;
    }
    Entity others[512];
    int n = 0;
    ComponentId ids[1] = { prefab_id() };
    for (Query q = World_Query(ed.world, ids, 1); Query_Next(&q) && n < 512;)
        if (q.entity != e && strcmp(file_of(q.data[0]), rel) == 0) others[n++] = q.entity;
    for (int i = 0; i < n; i++) Prefab_Update(ed.world, others[i], old, now);
    History_File(rel, old_text, new_text);
    History_EndWorld();
    Log_Info("Applied to %s (%d other instance%s updated)", rel, n, n == 1 ? "" : "s");
done:
    UnloadFileText(old_text);
    cJSON_free(new_text);
    cJSON_Delete(old);
    cJSON_Delete(now);
}

void PrefabEdit_Revert(Entity e) {
    const CPrefab *p = World_GetRaw(ed.world, e, prefab_id());
    if (!p) return;
    cJSON *base = Prefab_Load(ed.project.root, p->path);
    if (!base) return;
    History_BeginWorld("Revert prefab");
    Entity n = Prefab_Update(ed.world, e, NULL, base);
    Selection_Set(n);
    History_EndWorld();
    cJSON_Delete(base);
}
