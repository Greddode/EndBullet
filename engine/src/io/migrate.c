#include "engine/migrate.h"
#include "engine/scene.h"
#include "engine/terrain.h"
#include "engine/reflect.h"
#include "engine/savefile.h"
#include "engine/bjson.h"
#include "engine/log.h"
#include "cJSON.h"
#include <raylib.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

// ---------- The steps ----------
//
// One list per kind, each step taking its "from" format to the next. Migrate_RunSteps sets
// "format" after every step, so a step only changes the layout.

static bool stamp_only(cJSON *doc) { (void)doc; return true; }

// Scene 1 -> 2. The ids of format 1 (1, 2, 3 ...) stay: from now on they belong to their
// entities. Keeping them means two people upgrading the same file get the same result.
// Numbers that are a float written out in full are shortened, as they are saved now.
static void shorten_floats(cJSON *j) {
    if (cJSON_IsNumber(j)) {
        double d = j->valuedouble;
        if (isfinite(d) && d != floor(d) && (double)(float)d == d) cJSON_SetNumberValue(j, Reflect_ShortFloat((float)d));
    }
    for (cJSON *c = j->child; c; c = c->next) shorten_floats(c);
}

static bool stable_ids(cJSON *doc) { shorten_floats(doc); return true; }

static const MigrateStep project_steps[] = {
    { 0, "adds the format number", stamp_only },
};
static const MigrateStep scene_steps[] = {
    { 0, "adds the format number", stamp_only },
    { 1, "keeps entity ids for good and shortens numbers", stable_ids },
};

static const struct {
    const char *name;
    int current;
    const MigrateStep *steps;
    int count;
} kinds[MIGRATE_KINDS] = {
    [MIGRATE_PROJECT] = { "project", PROJECT_FORMAT, project_steps, (int)(sizeof project_steps / sizeof *project_steps) },
    [MIGRATE_SCENE]   = { "scene",   SCENE_FORMAT,   scene_steps,   (int)(sizeof scene_steps / sizeof *scene_steps) },
    [MIGRATE_TERRAIN] = { "terrain", TERRAIN_FORMAT, NULL, 0 },   // binary -> JSON: Migrate_File
};

#define TERRAIN_BINARY_FORMAT 1

static bool kind_ok(MigrateKind k) { return (int)k >= 0 && k < MIGRATE_KINDS; }

int Migrate_Current(MigrateKind kind) { return kind_ok(kind) ? kinds[kind].current : 0; }
const char *Migrate_KindName(MigrateKind kind) { return kind_ok(kind) ? kinds[kind].name : "?"; }

static bool ends_with(const char *s, const char *end) {
    size_t n = strlen(s), m = strlen(end);
    return n >= m && strcmp(s + n - m, end) == 0;
}

int Migrate_KindOf(const char *path) {
    const char *name = path;
    for (const char *p = path; *p; p++) if (*p == '/' || *p == '\\') name = p + 1;
    if (strcmp(name, PROJECT_FILE) == 0) return MIGRATE_PROJECT;
    if (ends_with(name, ".scene") || ends_with(name, ".prefab")) return MIGRATE_SCENE;
    if (ends_with(name, ".terrain")) return MIGRATE_TERRAIN;
    return -1;
}

int Migrate_FormatOf(const cJSON *doc) {
    const cJSON *f = cJSON_GetObjectItemCaseSensitive(doc, "format");
    return cJSON_IsNumber(f) ? f->valueint : 0;
}

static void set_format(cJSON *doc, int format) {
    cJSON *n = cJSON_CreateNumber(format);
    if (!n) return;
    if (cJSON_GetObjectItemCaseSensitive(doc, "format")) cJSON_ReplaceItemInObjectCaseSensitive(doc, "format", n);
    else cJSON_AddItemToObject(doc, "format", n);
}

bool Migrate_RunSteps(cJSON *doc, const MigrateStep *steps, int count, int target) {
    if (!cJSON_IsObject(doc)) return false;
    for (int format = Migrate_FormatOf(doc); format < target; format++) {
        const MigrateStep *s = NULL;
        for (int i = 0; i < count && !s; i++) if (steps[i].from == format) s = &steps[i];
        if (!s) { Log_Error("Migrate: no upgrade from format %d", format); return false; }
        if (!s->run(doc)) { Log_Error("Migrate: the upgrade from format %d (%s) failed", format, s->what); return false; }
        set_format(doc, format + 1);
    }
    return true;
}

MigrateStatus Migrate_JSON(MigrateKind kind, cJSON *doc) {
    if (!kind_ok(kind) || kind == MIGRATE_TERRAIN || !cJSON_IsObject(doc)) return MIGRATE_FAILED;
    int format = Migrate_FormatOf(doc), current = kinds[kind].current;
    if (format > current) return MIGRATE_NEWER;
    if (format == current) return MIGRATE_CURRENT;
    return Migrate_RunSteps(doc, kinds[kind].steps, kinds[kind].count, current) ? MIGRATE_OLDER : MIGRATE_FAILED;
}

// ---------- Files ----------

// The file as JSON (text or the binary form), or NULL. *is_json is false when it is
// readable but not JSON at all (an old binary terrain, say).
static cJSON *load_json(const char *path, bool *is_json) {
    int size = 0;
    unsigned char *data = LoadFileData(path, &size);
    *is_json = false;
    if (!data) return NULL;
    int i = 0;
    if (size >= 3 && memcmp(data, "\xEF\xBB\xBF", 3) == 0) i = 3;
    while (i < size && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r' || data[i] == '\n')) i++;
    cJSON *doc = NULL;
    if (BinaryJson_Is(data, (size_t)size) || (i < size && data[i] == '{')) {
        *is_json = true;
        doc = BinaryJson_Parse(data, (size_t)size);
    }
    UnloadFileData(data);
    return doc;
}

static MigrateStatus compare(int format, int current) {
    return format > current ? MIGRATE_NEWER : format < current ? MIGRATE_OLDER : MIGRATE_CURRENT;
}

MigrateStatus Migrate_CheckFile(const char *path, MigrateKind kind, int *format) {
    if (format) *format = 0;
    if (!kind_ok(kind) || !path) return MIGRATE_FAILED;
    bool is_json;
    cJSON *doc = load_json(path, &is_json);
    int f;
    if (doc && cJSON_IsObject(doc)) {
        f = Migrate_FormatOf(doc);
        cJSON_Delete(doc);
    } else {
        cJSON_Delete(doc);
        if (is_json || kind != MIGRATE_TERRAIN || !FileExists(path)) return MIGRATE_FAILED;
        SaveFile *sf = SaveFile_Load(path);           // the old binary terrain
        if (!sf) return MIGRATE_FAILED;
        SaveFile_Free(sf);
        f = TERRAIN_BINARY_FORMAT;
    }
    if (format) *format = f;
    return compare(f, kinds[kind].current);
}

static bool make_parent(const char *path) {
    char dir[PROJECT_PATH_MAX * 2];
    snprintf(dir, sizeof dir, "%s", path);
    char *a = strrchr(dir, '/'), *b = strrchr(dir, '\\');
    if (b > a) a = b;
    if (!a || a == dir) return true;
    *a = '\0';
    return SaveFile_MakeFolder(dir);
}

// Copies a file byte for byte and checks the copy reads back the same size.
static bool copy_file(const char *from, const char *to) {
    if (!FileExists(from)) return false;
    int size = 0;
    unsigned char *data = LoadFileData(from, &size);
    bool ok = make_parent(to) && SaveFileData(to, data ? data : (unsigned char *)"", size);
    UnloadFileData(data);
    if (ok && GetFileLength(to) != size) ok = false;
    if (!ok) Log_Error("Migrate: could not back up %s to %s", from, to);
    return ok;
}

static bool write_json(MigrateKind kind, const char *path, cJSON *doc) {
    char *text = kind == MIGRATE_SCENE ? Scene_Text(doc) : cJSON_Print(doc);
    if (!text) return false;
    bool ok = SaveFileText(path, text);
    cJSON_free(text);
    return ok;
}

// "a/main.terrain" -> "a/main<suffix>" (the data files Terrain_Save writes next to it)
static void terrain_sidecar(const char *path, const char *suffix, char *out, size_t cap) {
    snprintf(out, cap, "%s", path);
    char *dot = strrchr(out, '.');
    char *slash = strrchr(out, '/'), *bslash = strrchr(out, '\\');
    if (bslash > slash) slash = bslash;
    if (dot && (!slash || dot > slash + 1)) *dot = '\0';
    size_t n = strlen(out);
    snprintf(out + n, cap - n, "%s", suffix);
}

static bool upgrade_terrain(const char *path, const char *backup_path) {
    static const char *suffixes[] = { ".heights.raw", ".splat.raw", ".holes.raw" };
    for (int i = 0; i < 3; i++) {                    // data files Terrain_Save will replace
        char side[PROJECT_PATH_MAX * 2], side_backup[PROJECT_PATH_MAX * 2];
        terrain_sidecar(path, suffixes[i], side, sizeof side);
        terrain_sidecar(backup_path, suffixes[i], side_backup, sizeof side_backup);
        if (FileExists(side) && !copy_file(side, side_backup)) return false;
    }
    Terrain *terrain = Terrain_Load(path);
    if (!terrain) return false;
    bool ok = Terrain_Save(terrain, path);
    Terrain_Free(terrain);
    return ok;
}

bool Migrate_File(const char *path, MigrateKind kind, const char *backup_path) {
    int format;
    MigrateStatus st = Migrate_CheckFile(path, kind, &format);
    if (st == MIGRATE_CURRENT) return true;
    if (st == MIGRATE_NEWER) { Log_Warning("Migrate: %s was made by a newer engine (format %d); left as it is", path, format); return false; }
    if (st == MIGRATE_FAILED) { Log_Error("Migrate: cannot read %s", path); return false; }

    bool ok;
    cJSON *doc = NULL;
    if (kind == MIGRATE_TERRAIN) {
        if (format != TERRAIN_BINARY_FORMAT) { Log_Error("Migrate: %s: terrain format %d cannot be upgraded", path, format); return false; }
        ok = copy_file(path, backup_path) && upgrade_terrain(path, backup_path);
    } else {
        bool is_json;
        doc = load_json(path, &is_json);
        ok = doc && Migrate_JSON(kind, doc) == MIGRATE_OLDER;      // in memory first
        ok = ok && copy_file(path, backup_path) && write_json(kind, path, doc);
    }
    cJSON_Delete(doc);
    if (ok) Log_Info("Migrate: %s: %s format %d -> %d", path, kinds[kind].name, format, kinds[kind].current);
    else Log_Error("Migrate: could not upgrade %s (the original is in %s if it was backed up)", path, backup_path);
    return ok;
}

// ---------- Projects ----------

typedef struct {
    const Project *p;
    MigrateReport *r;
    bool upgrade, all_ok;
} Walk;

static void note(char list[][PROJECT_PATH_MAX], int n, const char *rel) {
    if (n <= MIGRATE_LIST_MAX) snprintf(list[n - 1], PROJECT_PATH_MAX, "%s", rel);
}

// <root>/.migrate-backup/<date>-<time>, made unique; "" when it cannot be made.
static void pick_backup(Walk *w) {
    char stamp[32], dir[sizeof w->r->backup];
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    if (!tm || !strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", tm)) snprintf(stamp, sizeof stamp, "backup");
    for (int i = 1; i < 100; i++) {
        char name[48];
        snprintf(name, sizeof name, i == 1 ? "%s" : "%s-%d", stamp, i);
        if (snprintf(dir, sizeof dir, "%s/%s/%s", w->p->root, MIGRATE_BACKUP_FOLDER, name) >= (int)sizeof dir) return;
        if (!DirectoryExists(dir)) {
            if (SaveFile_MakeFolder(dir)) snprintf(w->r->backup, sizeof w->r->backup, "%s", dir);
            return;
        }
    }
}

static void visit(Walk *w, const char *rel) {
    int kind = Migrate_KindOf(rel);
    if (kind < 0 || (kind == MIGRATE_PROJECT && strcmp(rel, PROJECT_FILE) != 0)) return;
    const char *full = Project_Path(w->p, rel);
    int format;
    MigrateStatus st = Migrate_CheckFile(full, (MigrateKind)kind, &format);
    MigrateReport *r = w->r;
    r->checked++;
    if (st == MIGRATE_NEWER) { r->newer++; note(r->newer_files, r->newer, rel); return; }
    if (st == MIGRATE_FAILED) {
        r->failed++;
        if (w->upgrade) Log_Warning("Migrate: cannot read %s; left as it is", rel);
        return;
    }
    if (st != MIGRATE_OLDER) return;
    r->older++;
    note(r->older_files, r->older, rel);
    if (!w->upgrade) return;
    if (!r->backup[0]) pick_backup(w);
    char backup[PROJECT_PATH_MAX * 2];
    int n = snprintf(backup, sizeof backup, "%s/%s", r->backup, rel);
    if (n > 0 && (size_t)n < sizeof backup && r->backup[0] && Migrate_File(Project_Path(w->p, rel), (MigrateKind)kind, backup)) r->upgraded++;
    else w->all_ok = false;
}

static bool skipped_folder(const char *rel, const char *name) {
    if (name[0] == '.') return true;
    return strcmp(rel, "build") == 0 || strcmp(rel, "export") == 0 || strncmp(rel, "build-", 6) == 0;
}

static void walk(Walk *w, const char *rel, int depth) {
    if (depth > 32) return;
    char dir[PROJECT_PATH_MAX * 2];
    snprintf(dir, sizeof dir, "%s", rel[0] ? Project_Path(w->p, rel) : w->p->root);
    FilePathList list = LoadDirectoryFiles(dir);
    for (unsigned i = 0; i < list.count; i++) {
        const char *name = GetFileName(list.paths[i]);
        char child[PROJECT_PATH_MAX];
        if (snprintf(child, sizeof child, "%s%s%s", rel, rel[0] ? "/" : "", name) >= (int)sizeof child) continue;
        if (IsPathFile(list.paths[i])) visit(w, child);
        else if (!skipped_folder(child, name)) walk(w, child, depth + 1);
    }
    UnloadDirectoryFiles(list);
}

static bool run(const Project *project, MigrateReport *r, bool upgrade) {
    memset(r, 0, sizeof *r);
    Walk w = { project, r, upgrade, true };
    walk(&w, "", 0);
    return w.all_ok;
}

void Migrate_Scan(const Project *project, MigrateReport *r) { run(project, r, false); }

bool Migrate_Project(const Project *project, MigrateReport *r) {
    bool ok = run(project, r, true);
    if (r->older == 0) Log_Info("Migrate: no older files to upgrade (%d checked)", r->checked);
    else Log_Info("Migrate: upgraded %d of %d older file(s); the originals are in %s", r->upgraded, r->older, r->backup);
    if (r->newer) Log_Warning("Migrate: %d %s made by a newer engine and left alone", r->newer, r->newer == 1 ? "file was" : "files were");
    return ok;
}
