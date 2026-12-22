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

bool PrefabEdit_Save(Entity entity) {
    if (!ed.world || !World_IsAlive(ed.world, entity) || refused_in_play()) return false;
    char name[64];
    snprintf(name, sizeof name, "%s", Scene_Name(ed.world, entity)[0] ? Scene_Name(ed.world, entity) : "Prefab");
    for (char *c = name; *c; c++) if (!isalnum((unsigned char)*c) && *c != '-') *c = '_';
    SaveFile_MakeFolder(Project_Path(&ed.project, PREFAB_FOLDER));
    char rel[PROJECT_PATH_MAX];
    snprintf(rel, sizeof rel, PREFAB_FOLDER "/%s" PREFAB_EXT, name);
    for (int i = 2; FileExists(Project_Path(&ed.project, rel)) && i < 1000; i++)
        snprintf(rel, sizeof rel, PREFAB_FOLDER "/%s_%d" PREFAB_EXT, name, i);
    cJSON *j = Prefab_ToJSON(ed.world, entity);
    char *text = Scene_Text(j);
    cJSON_Delete(j);
    if (!text || !SaveFileText(Project_Path(&ed.project, rel), text)) {
        Log_Error("Prefab: could not write %s", rel);
        cJSON_free(text);
        return false;
    }
    AssetDatabase_Poll(ed.assets);                      // gives the new file its GUID
    History_Begin("Save as prefab");
    History_File(rel, NULL, text);                // undo removes the file again
    SceneCmd_AddComponent(&ed.world, entity, prefab_id());   // unless it was an instance already
    CPrefab *p = World_GetRaw(ed.world, entity, prefab_id());
    if (p) {
        CPrefab before = *p;
        snprintf(p->path, sizeof p->path, "%s", AssetDatabase_RefFor(ed.assets, rel));
        History_Values(entity, prefab_id(), &before, p, sizeof *p);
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
    Entity entity = Prefab_Instantiate(ed.world, j, AssetDatabase_RefFor(ed.assets, rel), ENTITY_NULL, at);
    cJSON_Delete(j);
    if (!entity) return ENTITY_NULL;
    History_Begin("Place prefab");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    History_End();
    Editor_MarkDirty();
    return entity;
}

// The prefab files the scene's instances use, each once (up to 64), with the entities of each kept apart
#define MAX_FILES 64
typedef struct { char rel[PROJECT_PATH_MAX]; cJSON *before, *after; } FileState;

// Writes the instance as the prefab, then merges that change into every other instance, those of
// variants of this prefab too. A variant file stays a variant: only what differs from its base is
// its own. One undo step, the file included.
void PrefabEdit_Apply(Entity entity) {
    const CPrefab *p = World_GetRaw(ed.world, entity, prefab_id());
    if (!p || refused_in_play()) return;
    char rel[PROJECT_PATH_MAX];
    snprintf(rel, sizeof rel, "%s", file_of(p));
    cJSON *raw = Prefab_LoadRaw(ed.project.root, rel), *now = Prefab_ToJSON(ed.world, entity), *out = NULL;
    char *old_text = LoadFileText(Project_Path(&ed.project, rel)), *new_text = NULL;
    static FileState files[MAX_FILES];
    int nf = 0;
    if (!raw || !now) goto done;
    Prefab_KeepIds(now, raw);                      // the file keeps its ids, whichever instance this is
    const char *of = Prefab_VariantOf(raw);
    if (of) {                                      // a variant: its base is as it is now, the instance is the variant
        cJSON *base = Prefab_Load(ed.project.root, of);
        out = base ? Prefab_MakeVariant(now, of, base) : NULL;
        cJSON_Delete(base);
        if (!out) goto done;
    } else out = cJSON_Duplicate(now, true);
    new_text = Scene_Text(out);
    if (!new_text) goto done;
    // Every file the scene's instances use, as it loads now
    Entity others[512];
    int n = 0;
    ComponentId ids[1] = { prefab_id() };
    for (Query q = World_Query(ed.world, ids, 1); Query_Next(&q) && n < 512;) {
        if (q.entity == entity) continue;
        others[n++] = q.entity;
        const char *f = file_of(q.data[0]);
        bool seen = false;
        for (int i = 0; i < nf; i++) if (strcmp(files[i].rel, f) == 0) seen = true;
        if (!seen && nf < MAX_FILES) { snprintf(files[nf].rel, sizeof files[nf].rel, "%s", f); files[nf].before = Prefab_Load(ed.project.root, f); files[nf].after = NULL; nf++; }
    }
    History_BeginWorld("Apply prefab");
    if (!SaveFileText(Project_Path(&ed.project, rel), new_text)) {
        Log_Error("Prefab: could not write %s", rel);
        History_CancelWorld();
        goto done;
    }
    for (int i = 0; i < nf; i++) files[i].after = Prefab_Load(ed.project.root, files[i].rel);
    int updated = 0;
    for (int k = 0; k < n; k++) {
        const CPrefab *op = World_GetRaw(ed.world, others[k], prefab_id());
        if (!op) continue;
        const char *f = file_of(op);
        for (int i = 0; i < nf; i++)
            if (strcmp(files[i].rel, f) == 0 && files[i].before && files[i].after && !cJSON_Compare(files[i].before, files[i].after, true)) {
                Prefab_Update(ed.world, others[k], files[i].before, files[i].after);
                updated++;
            }
    }
    History_File(rel, old_text, new_text);
    History_EndWorld();
    Log_Info("Applied to %s (%d other instance%s updated)", rel, updated, updated == 1 ? "" : "s");
done:
    for (int i = 0; i < nf; i++) { cJSON_Delete(files[i].before); cJSON_Delete(files[i].after); }
    UnloadFileText(old_text);
    cJSON_free(new_text);
    cJSON_Delete(raw);
    cJSON_Delete(now);
    cJSON_Delete(out);
}

// A new variant file of the prefab 'base_rel', holding 'resolved' (a flat prefab) as its own entities.
// Returns its project-relative path in 'out', or false.
static bool write_variant(const char *base_rel, const cJSON *resolved, char *out, size_t size, const char *hint) {
    cJSON *base = Prefab_Load(ed.project.root, base_rel);
    const char *base_ref = AssetDatabase_RefFor(ed.assets, base_rel);
    cJSON *v = base ? Prefab_MakeVariant(resolved, base_ref, base) : NULL;
    char *text = Scene_Text(v);
    cJSON_Delete(base);
    cJSON_Delete(v);
    if (!text) return false;
    char stem[64];
    snprintf(stem, sizeof stem, "%s", hint);
    for (char *c = stem; *c; c++) if (!isalnum((unsigned char)*c) && *c != '-') *c = '_';
    SaveFile_MakeFolder(Project_Path(&ed.project, PREFAB_FOLDER));
    snprintf(out, size, PREFAB_FOLDER "/%s_variant" PREFAB_EXT, stem);
    for (int i = 2; FileExists(Project_Path(&ed.project, out)) && i < 1000; i++)
        snprintf(out, size, PREFAB_FOLDER "/%s_variant_%d" PREFAB_EXT, stem, i);
    bool ok = SaveFileText(Project_Path(&ed.project, out), text);
    if (!ok) Log_Error("Prefab: could not write %s", out);
    else History_File(out, NULL, text);
    cJSON_free(text);
    return ok;
}

// Files panel: a new variant of the prefab file, with nothing overridden yet
void PrefabEdit_CreateVariant(const char *base_rel) {
    if (refused_in_play()) return;
    cJSON *flat = Prefab_Load(ed.project.root, base_rel);
    if (!flat) return;
    char out[PROJECT_PATH_MAX];
    History_Begin("Create prefab variant");
    bool ok = write_variant(base_rel, flat, out, sizeof out, GetFileNameWithoutExt(base_rel));
    History_End();
    cJSON_Delete(flat);
    if (!ok) return;
    AssetDatabase_Poll(ed.assets);
    Files_Refresh();
    Files_Reveal(out);
    Log_Info("Created variant %s of %s: place it, change it, then Apply to prefab", out, base_rel);
}

// Scene panel: the instance, with its changes, becomes a new variant of its prefab, and is an instance of that
void PrefabEdit_SaveAsVariant(Entity entity) {
    const CPrefab *p = ed.world && World_IsAlive(ed.world, entity) ? World_GetRaw(ed.world, entity, prefab_id()) : NULL;
    if (!p || refused_in_play()) { if (!p) Log_Info("Save as variant: pick an instance of a prefab"); return; }
    char base_rel[PROJECT_PATH_MAX], out[PROJECT_PATH_MAX];
    snprintf(base_rel, sizeof base_rel, "%s", file_of(p));
    cJSON *flat = Prefab_ToJSON(ed.world, entity);
    History_Begin("Save as prefab variant");
    bool ok = flat && write_variant(base_rel, flat, out, sizeof out, Scene_Name(ed.world, entity)[0] ? Scene_Name(ed.world, entity) : "Prefab");
    if (ok) {
        AssetDatabase_Poll(ed.assets);
        CPrefab *pm = World_GetRaw(ed.world, entity, prefab_id());
        CPrefab before = *pm;
        snprintf(pm->path, sizeof pm->path, "%s", AssetDatabase_RefFor(ed.assets, out));
        History_Values(entity, prefab_id(), &before, pm, sizeof *pm);
        Editor_MarkDirty();
    }
    History_End();
    cJSON_Delete(flat);
    if (ok) { Files_Refresh(); Log_Info("Saved variant %s of %s", out, base_rel); }
}

void PrefabEdit_Revert(Entity entity) {
    const CPrefab *p = World_GetRaw(ed.world, entity, prefab_id());
    if (!p) return;
    cJSON *base = Prefab_Load(ed.project.root, p->path);
    if (!base) return;
    History_BeginWorld("Revert prefab");
    Entity n = Prefab_Update(ed.world, entity, NULL, base);
    Selection_Set(n);
    History_EndWorld();
    cJSON_Delete(base);
}
