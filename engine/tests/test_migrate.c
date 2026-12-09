// Project format numbers and migration: the step runner, upgrading in memory on load, and
// upgrading a copy of the old fixture project (fixtures/migrate/v0) on disk with backups.
#include "test.h"
#include "test_files.h"
#include "engine/migrate.h"
#include "engine/project.h"
#include "engine/scene.h"
#include "engine/terrain.h"
#include "cJSON.h"
#include <string.h>

#define FIX TEST_FIXTURES "/migrate/v0"
#define DIR "migrate_work"

static const char *fixture_files[] = {
    "project.json", "scenes/main.scene", "scenes/current.scene", "scenes/future.scene", "prefabs/tree.prefab",
};
#define FIXTURES (int)(sizeof fixture_files / sizeof *fixture_files)

static char *text_of(const char *path) { return FileExists(path) ? LoadFileText(path) : NULL; }

static bool same_text(const char *a, const char *b) {
    char *x = text_of(a), *y = text_of(b);
    bool same = x && y && strcmp(x, y) == 0;
    UnloadFileText(x);
    UnloadFileText(y);
    return same;
}

static int format_of(const char *path) {
    int f = -1;
    Migrate_CheckFile(path, (MigrateKind)Migrate_KindOf(path), &f);
    return f;
}

static float bump(int ix, int iz) { return (float)(ix % 7) * 0.5f + (float)(iz % 5); }

// The fixture project, plus an old binary terrain and files in folders the scan skips
static void make_work_project(void) {
    remove_tree(DIR);
    for (int i = 0; i < FIXTURES; i++) {
        char from[512], to[512];
        snprintf(from, sizeof from, FIX "/%s", fixture_files[i]);
        snprintf(to, sizeof to, DIR "/%s", fixture_files[i]);
        char *t = text_of(from);
        CHECK(t != NULL);
        if (t) put_text(to, t);
        UnloadFileText(t);
    }
    Terrain *t = Terrain_Create(64, 2.0f);
    for (int z = 0; z <= 64; z += 8) for (int x = 0; x <= 64; x += 4) Terrain_SetSample(t, x, z, bump(x, z));
    SaveFile *sf = SaveFile_Create();
    CHECK(Terrain_Write(t, sf));
    SaveFile_MakeFolder(DIR "/terrain");
    CHECK(SaveFile_Write(sf, DIR "/terrain/main.terrain"));
    SaveFile_Free(sf);
    Terrain_Free(t);
    put_text(DIR "/.editor/autosave/old.scene", "{ \"entities\": [] }");      // skipped folders
    put_text(DIR "/build/copy.scene", "{ \"entities\": [] }");
    put_text(DIR "/assets/notes.json", "{ }");                                 // has no format
}

// ---------- Steps ----------

static bool add_b(cJSON *d) { return cJSON_AddNumberToObject(d, "b", 2) != NULL; }
static bool rename_a(cJSON *d) {
    cJSON *a = cJSON_DetachItemFromObjectCaseSensitive(d, "a");
    if (!a) return false;
    cJSON_AddItemToObject(d, "alpha", a);
    return true;
}
static bool fail(cJSON *d) { (void)d; return false; }

TEST(steps_run_in_order) {
    static const MigrateStep steps[] = { { 1, "renames a", rename_a }, { 0, "adds b", add_b } };
    cJSON *d = cJSON_Parse("{ \"a\": 1 }");
    CHECK(Migrate_RunSteps(d, steps, 2, 2));
    CHECK_EQ_INT(Migrate_FormatOf(d), 2);
    CHECK(cJSON_GetObjectItem(d, "alpha") && !cJSON_GetObjectItem(d, "a") && cJSON_GetObjectItem(d, "b"));
    CHECK(Migrate_RunSteps(d, steps, 2, 2));                       // already there: nothing to do
    cJSON_Delete(d);

    d = cJSON_Parse("{ \"format\": 1 }");                           // starts part way
    CHECK(!Migrate_RunSteps(d, steps, 2, 2));                       // rename_a finds no "a"
    CHECK_EQ_INT(Migrate_FormatOf(d), 1);
    cJSON_Delete(d);

    d = cJSON_Parse("{ \"a\": 1 }");
    CHECK(!Migrate_RunSteps(d, steps, 2, 3));                       // no step from 2
    CHECK_EQ_INT(Migrate_FormatOf(d), 2);
    static const MigrateStep bad[] = { { 0, "fails", fail } };
    cJSON_Delete(d);
    d = cJSON_Parse("{ }");
    CHECK(!Migrate_RunSteps(d, bad, 1, 1));
    CHECK_EQ_INT(Migrate_FormatOf(d), 0);
    cJSON_Delete(d);
}

TEST(kinds_and_formats) {
    CHECK_EQ_INT(Migrate_KindOf("a/project.json"), MIGRATE_PROJECT);
    CHECK_EQ_INT(Migrate_KindOf("scenes/x.scene"), MIGRATE_SCENE);
    CHECK_EQ_INT(Migrate_KindOf("p\\tree.prefab"), MIGRATE_SCENE);
    CHECK_EQ_INT(Migrate_KindOf("terrain/main.terrain"), MIGRATE_TERRAIN);
    CHECK_EQ_INT(Migrate_KindOf("assets/data.json"), -1);
    CHECK_EQ_INT(Migrate_Current(MIGRATE_PROJECT), PROJECT_FORMAT);
    CHECK_EQ_INT(Migrate_Current(MIGRATE_SCENE), SCENE_FORMAT);
    CHECK_EQ_INT(Migrate_Current(MIGRATE_TERRAIN), TERRAIN_FORMAT);

    cJSON *d = cJSON_Parse("{ \"entities\": [] }");
    CHECK_EQ_INT(Migrate_JSON(MIGRATE_SCENE, d), MIGRATE_OLDER);
    CHECK_EQ_INT(Migrate_FormatOf(d), SCENE_FORMAT);
    CHECK_EQ_INT(Migrate_JSON(MIGRATE_SCENE, d), MIGRATE_CURRENT);
    cJSON_Delete(d);
    d = cJSON_Parse("{ \"format\": 99 }");
    CHECK_EQ_INT(Migrate_JSON(MIGRATE_PROJECT, d), MIGRATE_NEWER);
    CHECK_EQ_INT(Migrate_FormatOf(d), 99);
    CHECK_EQ_INT(Migrate_JSON(MIGRATE_TERRAIN, d), MIGRATE_FAILED);
    cJSON_Delete(d);
}

// ---------- Old files still load ----------

TEST(old_files_load) {
    Project p;
    CHECK(Project_Open(&p, FIX));
    CHECK(strcmp(p.name, "Old Project") == 0 && strcmp(p.version, "0.3.1") == 0);
    CHECK(strcmp(Project_GetString(&p, "a_setting_from_later", ""), "kept as it is") == 0);
    CHECK_EQ_INT(Migrate_FormatOf(p.doc), PROJECT_FORMAT);            // upgraded in memory
    CHECK_EQ_INT(format_of(FIX "/project.json"), 0);                  // not on disk
    Project_Close(&p);

    World *w = World_Create();
    CHECK(Scene_Load(w, FIX "/scenes/main.scene"));
    Entity cam = Scene_FirstRoot(w);
    CHECK(strcmp(Scene_Name(w, cam), "Camera") == 0);
    CHECK(strcmp(Scene_Name(w, Scene_FirstChild(w, cam)), "Lamp") == 0);
    Camera3D c;
    CHECK(Scene_MainCamera(w, &c) == cam);
    CHECK_NEAR(c.fovy, 70, 1e-4);
    World_Destroy(w);
}

// ---------- Upgrading a project on disk ----------

TEST(scan_counts) {
    make_work_project();
    Project p;
    CHECK(Project_Open(&p, DIR));
    MigrateReport r;
    Migrate_Scan(&p, &r);
    CHECK_EQ_INT(r.checked, 6);           // project, 3 scenes, prefab, terrain; not .editor or build
    CHECK_EQ_INT(r.older, 4);
    CHECK_EQ_INT(r.newer, 1);
    CHECK_EQ_INT(r.failed, 0);
    CHECK_EQ_INT(r.upgraded, 0);
    CHECK(strcmp(r.newer_files[0], "scenes/future.scene") == 0);
    CHECK(r.backup[0] == '\0' && !DirectoryExists(DIR "/" MIGRATE_BACKUP_FOLDER));
    CHECK_EQ_INT(format_of(DIR "/terrain/main.terrain"), 1);
    Project_Close(&p);
}

TEST(upgrades_with_backups) {
    make_work_project();
    char *terrain_before = NULL;
    int terrain_size = 0;
    terrain_before = (char *)LoadFileData(DIR "/terrain/main.terrain", &terrain_size);
    Project p;
    CHECK(Project_Open(&p, DIR));
    MigrateReport r;
    CHECK(Migrate_Project(&p, &r));
    CHECK_EQ_INT(r.older, 4);
    CHECK_EQ_INT(r.upgraded, 4);
    CHECK(r.backup[0] != '\0' && DirectoryExists(r.backup));

    // The originals are in the backup, unchanged
    char b[1024], f[512];
    const char *older[] = { "project.json", "scenes/main.scene", "prefabs/tree.prefab" };
    for (int i = 0; i < 3; i++) {
        snprintf(b, sizeof b, "%s/%s", r.backup, older[i]);
        snprintf(f, sizeof f, FIX "/%s", older[i]);
        CHECK(same_text(b, f));
        snprintf(f, sizeof f, DIR "/%s", older[i]);
        CHECK_EQ_INT(format_of(f), Migrate_Current((MigrateKind)Migrate_KindOf(f)));
    }
    snprintf(b, sizeof b, "%s/terrain/main.terrain", r.backup);
    int size = 0;
    unsigned char *saved = LoadFileData(b, &size);
    CHECK(saved && size == terrain_size && memcmp(saved, terrain_before, (size_t)size) == 0);
    UnloadFileData(saved);
    UnloadFileData((unsigned char *)terrain_before);

    // Current and newer files are not touched or backed up
    CHECK(same_text(DIR "/scenes/future.scene", FIX "/scenes/future.scene"));
    CHECK(same_text(DIR "/scenes/current.scene", FIX "/scenes/current.scene"));
    snprintf(b, sizeof b, "%s/scenes/future.scene", r.backup);
    CHECK(!FileExists(b));

    // The upgraded files keep what they said
    Project q;
    CHECK(Project_Open(&q, DIR));
    CHECK(strcmp(q.name, "Old Project") == 0);
    CHECK(strcmp(Project_GetString(&q, "a_setting_from_later", ""), "kept as it is") == 0);
    Project_Close(&q);
    World *w = World_Create();
    CHECK(Scene_Load(w, DIR "/scenes/main.scene"));
    CHECK(strcmp(Scene_Name(w, Scene_FirstChild(w, Scene_FirstRoot(w))), "Lamp") == 0);
    World_Destroy(w);
    CHECK_EQ_INT(format_of(DIR "/terrain/main.terrain"), TERRAIN_FORMAT);
    CHECK(FileExists(DIR "/terrain/main.heights.raw") && FileExists(DIR "/terrain/main.splat.raw"));
    Terrain *t = Terrain_Load(DIR "/terrain/main.terrain");
    CHECK(t != NULL);
    if (t) {
        CHECK_EQ_INT(Terrain_Cells(t), 64);
        CHECK_NEAR(Terrain_Spacing(t), 2.0, 1e-6);
        CHECK_NEAR(Terrain_GetSample(t, 12, 16), bump(12, 16), 1e-6);
        CHECK_NEAR(Terrain_GetSample(t, 60, 40), bump(60, 40), 1e-6);
        Terrain_Free(t);
    }

    // A second run has nothing to do and makes no new backup
    MigrateReport again;
    CHECK(Migrate_Project(&p, &again));
    CHECK_EQ_INT(again.older, 0);
    CHECK_EQ_INT(again.newer, 1);
    CHECK(again.backup[0] == '\0');
    Project_Close(&p);
}

TEST(no_backup_no_change) {
    make_work_project();
    put_text(DIR "/blocker", "a file where the backup folder would go");
    CHECK(!Migrate_File(DIR "/scenes/main.scene", MIGRATE_SCENE, DIR "/blocker/main.scene"));
    CHECK(same_text(DIR "/scenes/main.scene", FIX "/scenes/main.scene"));
    CHECK(!Migrate_File(DIR "/scenes/future.scene", MIGRATE_SCENE, DIR "/backup/future.scene"));
    CHECK(!FileExists(DIR "/backup/future.scene"));
    CHECK(Migrate_File(DIR "/scenes/current.scene", MIGRATE_SCENE, DIR "/backup/current.scene"));   // nothing to do
    CHECK(!FileExists(DIR "/backup/current.scene"));
    put_text(DIR "/bad.scene", "{ not json");
    CHECK_EQ_INT(Migrate_CheckFile(DIR "/bad.scene", MIGRATE_SCENE, NULL), MIGRATE_FAILED);
    CHECK(!Migrate_File(DIR "/bad.scene", MIGRATE_SCENE, DIR "/backup/bad.scene"));
    remove_tree(DIR);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    RUN(steps_run_in_order);
    RUN(kinds_and_formats);
    RUN(old_files_load);
    RUN(scan_counts);
    RUN(upgrades_with_backups);
    RUN(no_backup_no_change);
    return TEST_RESULT();
}
