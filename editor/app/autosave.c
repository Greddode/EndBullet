#include "app/autosave.h"
#include "engine/savefile.h"
#include "engine/log.h"
#include "cJSON.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Autosave: see autosave.h for the layout and the rules.

#define MANIFEST     "autosave.json"
#define SCENE_FILE   "scene.scene"
#define TERRAIN_FILE "terrain.terrain"

#ifdef _WIN32
// rename() will not replace a file on Windows; this does, in one step (no windows.h here:
// its names clash with the raylib API's)
__declspec(dllimport) int __stdcall MoveFileExA(const char *from, const char *to, unsigned long flags);
static bool replace_file(const char *from, const char *to) { return MoveFileExA(from, to, 1 | 8) != 0; }   // REPLACE_EXISTING | WRITE_THROUGH
#else
static bool replace_file(const char *from, const char *to) { return rename(from, to) == 0; }
#endif

// ---------- Clock ----------

void AutosaveClock_Init(AutosaveClock *c, double interval, unsigned revision) {
    *c = (AutosaveClock){ .interval = interval, .written = revision };
}

bool AutosaveClock_Due(AutosaveClock *c, double now, bool dirty, unsigned revision) {
    if (!dirty) { c->written = revision; c->pending = false; return false; }
    if (revision == c->written) return false;
    if (!c->pending) { c->pending = true; c->changed_at = now; }
    return c->interval > 0 && now - c->changed_at >= c->interval;
}

void AutosaveClock_Written(AutosaveClock *c, unsigned revision) {
    c->written = revision;
    c->pending = false;
}

void AutosaveClock_Retry(AutosaveClock *c, double now) { c->changed_at = now; }

// ---------- Files ----------

// An empty path when it does not fit, so the write fails instead of going elsewhere
static void path_in(char *out, size_t size, const char *folder, const char *name) {
    int n = snprintf(out, size, "%s/%s", folder, name);
    if (n < 0 || (size_t)n >= size) out[0] = '\0';
}

static void slot_folder(char *out, size_t size, const char *folder, int slot) {
    snprintf(out, size, "%s/%d", folder, slot);
}

static void empty_folder(const char *dir) {
    if (!DirectoryExists(dir)) return;
    FilePathList files = LoadDirectoryFiles(dir);
    for (unsigned i = 0; i < files.count; i++) remove(files.paths[i]);
    UnloadDirectoryFiles(files);
}

static const char *json_text(const cJSON *doc, const char *key) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(doc, key);
    return cJSON_IsString(v) ? v->valuestring : "";
}

// The manifest, or NULL
static cJSON *read_manifest(const char *folder) {
    char path[PROJECT_PATH_MAX + 64];
    path_in(path, sizeof path, folder, MANIFEST);
    if (!FileExists(path)) return NULL;
    char *text = LoadFileText(path);
    cJSON *doc = text ? cJSON_Parse(text) : NULL;
    UnloadFileText(text);
    if (doc && !cJSON_IsObject(doc)) { cJSON_Delete(doc); doc = NULL; }
    return doc;
}

static bool write_parts(const char *dir, const AutosaveParts *p) {
    char path[PROJECT_PATH_MAX + 64];
    if (p->world) {
        path_in(path, sizeof path, dir, SCENE_FILE);
        if (!Scene_Save(p->world, path)) return false;
    }
    if (p->terrain) {
        path_in(path, sizeof path, dir, TERRAIN_FILE);
        if (!Terrain_Save(p->terrain, path)) return false;
    }
    if (p->project && p->project->doc) {
        Project copy = *p->project;                    // the same settings, written into dir
        int n = snprintf(copy.root, sizeof copy.root, "%s", dir);
        if (n < 0 || (size_t)n >= sizeof copy.root || !Project_Save(&copy)) return false;
    }
    return true;
}

bool Autosave_Write(const char *folder, const AutosaveParts *p, long long time) {
    if (!SaveFile_MakeFolder(folder)) return false;
    int slot = 0;
    cJSON *old = read_manifest(folder);
    if (old) {
        const cJSON *s = cJSON_GetObjectItemCaseSensitive(old, "slot");
        if (cJSON_IsNumber(s) && s->valueint == 0) slot = 1;   // the other one
        cJSON_Delete(old);
    }
    char dir[PROJECT_PATH_MAX + 64];
    slot_folder(dir, sizeof dir, folder, slot);
    empty_folder(dir);                                  // an older copy, or a half-written one
    if (!SaveFile_MakeFolder(dir) || !write_parts(dir, p)) return false;

    cJSON *doc = cJSON_CreateObject();
    if (!doc) return false;
    cJSON_AddNumberToObject(doc, "format", 1);
    cJSON_AddNumberToObject(doc, "slot", slot);
    cJSON_AddNumberToObject(doc, "time", (double)time);
    cJSON_AddStringToObject(doc, "scene", p->world && p->scene_rel ? p->scene_rel : "");
    cJSON_AddStringToObject(doc, "terrain", p->terrain && p->terrain_rel ? p->terrain_rel : "");
    cJSON_AddBoolToObject(doc, "project", p->project && p->project->doc);
    char *text = cJSON_Print(doc);
    cJSON_Delete(doc);
    if (!text) return false;
    char path[PROJECT_PATH_MAX + 64], tmp[PROJECT_PATH_MAX + 64];
    path_in(path, sizeof path, folder, MANIFEST);
    path_in(tmp, sizeof tmp, folder, MANIFEST ".tmp");
    bool ok = SaveFileText(tmp, text);
    cJSON_free(text);
    if (ok) ok = replace_file(tmp, path);
    if (!ok) remove(tmp);
    return ok;
}

bool Autosave_Find(const char *folder, AutosaveInfo *out) {
    memset(out, 0, sizeof *out);
    cJSON *doc = read_manifest(folder);
    if (!doc) return false;
    const cJSON *slot = cJSON_GetObjectItemCaseSensitive(doc, "slot");
    const cJSON *time = cJSON_GetObjectItemCaseSensitive(doc, "time");
    bool ok = cJSON_IsNumber(slot) && (slot->valueint == 0 || slot->valueint == 1);
    if (ok) {
        out->slot = slot->valueint;
        out->time = cJSON_IsNumber(time) ? (long long)time->valuedouble : 0;
        snprintf(out->scene_rel, sizeof out->scene_rel, "%s", json_text(doc, "scene"));
        snprintf(out->terrain_rel, sizeof out->terrain_rel, "%s", json_text(doc, "terrain"));
        char dir[PROJECT_PATH_MAX + 32];
        slot_folder(dir, sizeof dir, folder, out->slot);
        if (out->scene_rel[0]) path_in(out->scene_file, sizeof out->scene_file, dir, SCENE_FILE);
        if (out->terrain_rel[0]) path_in(out->terrain_file, sizeof out->terrain_file, dir, TERRAIN_FILE);
        if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(doc, "project")))
            snprintf(out->project_folder, sizeof out->project_folder, "%s", dir);
        // Every part it names must be there
        char pj[PROJECT_PATH_MAX + 64];
        path_in(pj, sizeof pj, dir, PROJECT_FILE);
        if ((out->scene_file[0] && !FileExists(out->scene_file)) ||
            (out->terrain_file[0] && !FileExists(out->terrain_file)) ||
            (out->project_folder[0] && !FileExists(pj))) ok = false;
        if (!out->scene_file[0] && !out->terrain_file[0] && !out->project_folder[0]) ok = false;   // nothing in it
    }
    cJSON_Delete(doc);
    if (!ok) memset(out, 0, sizeof *out);
    return ok;
}

void Autosave_Discard(const char *folder) {
    char path[PROJECT_PATH_MAX + 64];
    path_in(path, sizeof path, folder, MANIFEST);      // first: what is left is no longer a copy
    remove(path);
    path_in(path, sizeof path, folder, MANIFEST ".tmp");
    remove(path);
    for (int s = 0; s < 2; s++) {
        slot_folder(path, sizeof path, folder, s);
        empty_folder(path);
    }
}
