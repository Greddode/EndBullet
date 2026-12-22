#include "engine/project.h"
#include "engine/savefile.h"
#include "engine/log.h"
#include "engine/vfs.h"
#include "engine/pack.h"
#include "engine/migrate.h"
#include "engine/asset_deps.h"
#include "cJSON.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void copy_str(char *dst, size_t cap, const char *src) {
    if (!src) src = "";
    snprintf(dst, cap, "%s", src);
}

static void strip_trailing_slash(char *s) {
    size_t n = strlen(s);
    while (n > 1 && (s[n - 1] == '/' || s[n - 1] == '\\')) s[--n] = '\0';
}

const char *Project_Path(const Project *project, const char *relative) {
    static char buf[4][PROJECT_PATH_MAX * 2];
    static int next;
    char *b = buf[next];
    next = (next + 1) % 4;
    snprintf(b, sizeof buf[0], "%s/%s", project->root, relative ? relative : "");
    return b;
}

static const char *json_str(cJSON *doc, const char *key, const char *fallback) {
    cJSON *v = cJSON_GetObjectItemCaseSensitive(doc, key);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : fallback;
}

static void json_set_str(cJSON *doc, const char *key, const char *value) {
    cJSON *v = cJSON_CreateString(value);
    if (!v) return;
    if (cJSON_GetObjectItemCaseSensitive(doc, key)) cJSON_ReplaceItemInObjectCaseSensitive(doc, key, v);
    else cJSON_AddItemToObject(doc, key, v);
}

static void json_set_num(cJSON *doc, const char *key, double value) {
    cJSON *v = cJSON_CreateNumber(value);
    if (!v) return;
    if (cJSON_GetObjectItemCaseSensitive(doc, key)) cJSON_ReplaceItemInObjectCaseSensitive(doc, key, v);
    else cJSON_AddItemToObject(doc, key, v);
}

bool Project_Open(Project *project, const char *folder) {
    memset(project, 0, sizeof *project);
    copy_str(project->root, sizeof project->root, folder);
    strip_trailing_slash(project->root);
    const char *path = Project_Path(project, PROJECT_FILE);
    if (!VirtualFiles_Exists(path)) return false;
    cJSON *doc = VirtualFiles_LoadJSON(path);              // text, or the binary form from an export
    if (!cJSON_IsObject(doc)) {
        Log_Error("Project: %s is not valid JSON", path);
        cJSON_Delete(doc);
        return false;
    }
    int format = Migrate_FormatOf(doc);
    MigrateStatus st = Migrate_JSON(MIGRATE_PROJECT, doc);          // older files: in memory
    if (st == MIGRATE_NEWER)
        Log_Warning("Project: %s was made by a newer engine (format %d); some settings may be ignored", path, format);
    else if (st == MIGRATE_OLDER)
        Log_Info("Project: %s is format %d; read as format %d (the file is unchanged)", path, format, PROJECT_FORMAT);
    else if (st == MIGRATE_FAILED)
        Log_Warning("Project: %s (format %d) could not be upgraded; some settings may be wrong", path, format);
    project->doc = doc;
    copy_str(project->name, sizeof project->name, json_str(doc, "name", "Untitled"));
    copy_str(project->version, sizeof project->version, json_str(doc, "version", "0.1.0"));
    copy_str(project->main_terrain, sizeof project->main_terrain, json_str(doc, "main_terrain", ""));
    Log_Info("Project: opened \"%s\" at %s", project->name, project->root);
    return true;
}

bool Project_PlayedByEditor(void) {
    const char *play = getenv("EB_PLAY");
    return play && play[0] == '1' && !Pack_MountedCount();
}

bool Project_Find(Project *project, const char *start_folder) {
    const char *given = getenv("EB_PROJECT");              // the editor runs the built-in game on a project
    if (given && given[0] && Project_Open(project, given)) {
        const char *scene = Project_PlayedByEditor() ? getenv("EB_SCENE") : NULL;     // as it is in the editor, not saved yet
        if (scene && scene[0]) Project_SetString(project, "main_scene", scene);
        return true;
    }
    char dir[PROJECT_PATH_MAX];
    copy_str(dir, sizeof dir, start_folder);
    strip_trailing_slash(dir);
    for (int depth = 0; depth < 16 && dir[0]; depth++) {
        if (Project_Open(project, dir)) return true;
        char *slash = strrchr(dir, '/');
        char *bslash = strrchr(dir, '\\');
        if (bslash > slash) slash = bslash;
        if (!slash) break;
        if (slash == dir) { if (dir[1] == '\0') break; dir[1] = '\0'; continue; }   // up to "/"
        *slash = '\0';
    }
    memset(project, 0, sizeof *project);
    return false;
}

bool Project_Create(Project *project, const char *folder, const char *name) {
    memset(project, 0, sizeof *project);
    copy_str(project->root, sizeof project->root, folder);
    strip_trailing_slash(project->root);
    if (FileExists(Project_Path(project, PROJECT_FILE))) {
        Log_Error("Project: %s already has a project", project->root);
        return false;
    }
    static const char *subfolders[] = { "", "assets", "scenes", "terrain" };
    for (size_t i = 0; i < sizeof subfolders / sizeof *subfolders; i++)
        if (!SaveFile_MakeFolder(Project_Path(project, subfolders[i]))) {
            Log_Error("Project: could not make folder %s", Project_Path(project, subfolders[i]));
            return false;
        }
    project->doc = cJSON_CreateObject();
    if (!project->doc) return false;
    copy_str(project->name, sizeof project->name, name && name[0] ? name : "Untitled");
    copy_str(project->version, sizeof project->version, "0.1.0");
    project->main_terrain[0] = '\0';
    if (!Project_Save(project)) { Project_Close(project); return false; }
    Log_Info("Project: created \"%s\" at %s", project->name, project->root);
    return true;
}

bool Project_Save(Project *project) {
    if (!project->doc) project->doc = cJSON_CreateObject();
    if (!project->doc) return false;
    json_set_num(project->doc, "format", PROJECT_FORMAT);
    json_set_str(project->doc, "name", project->name);
    json_set_str(project->doc, "version", project->version);
    json_set_str(project->doc, "main_terrain", project->main_terrain);
    char *text = cJSON_Print(project->doc);
    if (!text) return false;
    bool ok = SaveFileText(Project_Path(project, PROJECT_FILE), text);
    cJSON_free(text);
    if (!ok) Log_Error("Project: could not write %s", Project_Path(project, PROJECT_FILE));
    return ok;
}

void Project_Close(Project *project) {
    cJSON_Delete(project->doc);
    memset(project, 0, sizeof *project);
}

const char *Project_GetString(const Project *project, const char *key, const char *fallback) {
    return project->doc ? json_str(project->doc, key, fallback) : fallback;
}

void Project_SetString(Project *project, const char *key, const char *value) {
    if (!project->doc) project->doc = cJSON_CreateObject();
    if (project->doc) json_set_str(project->doc, key, value ? value : "");
}

int Project_RetargetPaths(Project *project, const char *from, const char *to) {
    int n = 0;
    char moved[PROJECT_PATH_MAX * 2];
    cJSON *doc = project ? project->doc : NULL;
    for (cJSON *v = doc ? doc->child : NULL; v; v = v->next) {
        if (!cJSON_IsString(v) || !v->string || !AssetDependencies_MovedPath(v->valuestring, from, to, moved, sizeof moved)) continue;
        if (cJSON_SetValuestring(v, moved)) n++;
    }
    if (project && AssetDependencies_MovedPath(project->main_terrain, from, to, moved, sizeof moved) && strlen(moved) < sizeof project->main_terrain) {
        if (strcmp(json_str(doc, "main_terrain", ""), moved) != 0) n++;   // not counted twice
        memcpy(project->main_terrain, moved, strlen(moved) + 1);
    }
    return n;
}
