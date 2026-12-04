#include "editor.h"
#include "engine/prefab.h"
#include "engine/savefile.h"
#include "engine/log.h"
#include "cJSON.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

// Prefabs in the editor (engine/prefab.h): Save as Prefab from the Scene panel, placing one
// from the Files panel, and Apply / Revert on an instance in the Inspector. Each is one undo
// step for the scene; writing the prefab file itself is not undone.

#define PREFAB_FOLDER "assets/prefabs"

static ComponentId prefab_id(void) { return World_FindComponent(ed.world, "Prefab"); }

// The project-relative path of a Prefab component's file
static const char *file_of(const CPrefab *p) {
    const char *rel = Asset_IsRef(p->path) ? Assets_Resolve(ed.project.root, p->path) : p->path;
    return rel ? rel : "";
}

static bool write_json(const char *rel, const cJSON *j) {
    char *text = cJSON_Print(j);
    bool ok = text && SaveFileText(Project_Path(&ed.project, rel), text);
    cJSON_free(text);
    if (!ok) Log_Error("Prefab: could not write %s", rel);
    return ok;
}

bool PrefabEdit_Save(Entity e) {
    if (!ed.world || !World_IsAlive(ed.world, e)) return false;
    char name[64];
    snprintf(name, sizeof name, "%s", Scene_Name(ed.world, e)[0] ? Scene_Name(ed.world, e) : "Prefab");
    for (char *c = name; *c; c++) if (!isalnum((unsigned char)*c) && *c != '-') *c = '_';
    SaveFile_MakeFolder(Project_Path(&ed.project, PREFAB_FOLDER));
    char rel[PROJECT_PATH_MAX];
    snprintf(rel, sizeof rel, PREFAB_FOLDER "/%s" PREFAB_EXT, name);
    for (int i = 2; FileExists(Project_Path(&ed.project, rel)) && i < 1000; i++)
        snprintf(rel, sizeof rel, PREFAB_FOLDER "/%s_%d" PREFAB_EXT, name, i);
    cJSON *j = Prefab_ToJSON(ed.world, e);
    bool ok = j && write_json(rel, j);
    cJSON_Delete(j);
    if (!ok) return false;
    AssetDB_Poll(ed.assets);                      // gives the new file its GUID
    History_BeginWorld();
    CPrefab *p = World_AddRaw(ed.world, e, prefab_id());
    if (p) snprintf(p->path, sizeof p->path, "%s", AssetDB_RefFor(ed.assets, rel));
    History_EndWorld("Save as prefab");
    FilePanel_Refresh();
    Log_Info("Saved prefab %s", rel);
    return true;
}

Entity PrefabEdit_Place(const char *rel, Vector3 at) {
    if (!ed.world) return ENTITY_NULL;
    cJSON *j = Prefab_Load(ed.project.root, rel);
    if (!j) return ENTITY_NULL;
    History_BeginWorld();
    Entity e = Prefab_Instantiate(ed.world, j, AssetDB_RefFor(ed.assets, rel), ENTITY_NULL, at);
    cJSON_Delete(j);
    if (!e) { History_CancelWorld(); return ENTITY_NULL; }
    History_EndWorld("Place prefab");
    Selection_Set(e);
    return e;
}

// Writes the instance as the prefab, then merges that change into every other instance
void PrefabEdit_Apply(Entity e) {
    const CPrefab *p = World_GetRaw(ed.world, e, prefab_id());
    if (!p) return;
    char rel[PROJECT_PATH_MAX];
    snprintf(rel, sizeof rel, "%s", file_of(p));
    cJSON *old = Prefab_Load(ed.project.root, rel);
    cJSON *now = Prefab_ToJSON(ed.world, e);
    if (!old || !now || !write_json(rel, now)) { cJSON_Delete(old); cJSON_Delete(now); return; }
    Entity others[512];
    int n = 0;
    ComponentId ids[1] = { prefab_id() };
    for (Query q = World_Query(ed.world, ids, 1); Query_Next(&q) && n < 512;)
        if (q.entity != e && strcmp(file_of(q.data[0]), rel) == 0) others[n++] = q.entity;
    if (n) {
        History_BeginWorld();
        for (int i = 0; i < n; i++) Prefab_Update(ed.world, others[i], old, now);
        History_EndWorld("Apply prefab");
    }
    Log_Info("Applied to %s (%d other instance%s updated)", rel, n, n == 1 ? "" : "s");
    cJSON_Delete(old);
    cJSON_Delete(now);
}

void PrefabEdit_Revert(Entity e) {
    const CPrefab *p = World_GetRaw(ed.world, e, prefab_id());
    if (!p) return;
    cJSON *base = Prefab_Load(ed.project.root, p->path);
    if (!base) return;
    History_BeginWorld();
    Entity n = Prefab_Update(ed.world, e, NULL, base);
    History_EndWorld("Revert prefab");
    cJSON_Delete(base);
    Selection_Set(n);
}
