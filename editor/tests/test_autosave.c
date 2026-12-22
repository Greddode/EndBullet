// Tests for autosave (editor/autosave.c): when a copy is due, writing and finding one,
// the two slots (a half-written copy leaves the last whole one), and discarding.
#include "test.h"
#include "test_files.h"
#include "app/autosave.h"
#include <string.h>

#define DIR "test_autosave_tmp"
#define FOLDER DIR "/" AUTOSAVE_FOLDER

TEST(clock_waits_for_the_interval_after_the_first_change) {
    AutosaveClock c;
    AutosaveClock_Init(&c, 60, 0);
    CHECK(!AutosaveClock_Due(&c, 0, false, 0));
    CHECK(!AutosaveClock_Due(&c, 100, true, 0));       // dirty, but no change since the last copy
    CHECK(!AutosaveClock_Due(&c, 100, true, 1));       // the first change: the wait starts
    CHECK(!AutosaveClock_Due(&c, 130, true, 2));       // more changes do not put it off
    CHECK(AutosaveClock_Due(&c, 160, true, 3));
    AutosaveClock_Written(&c, 3);
    CHECK(!AutosaveClock_Due(&c, 500, true, 3));       // nothing new since
    CHECK(!AutosaveClock_Due(&c, 500, true, 4));
    CHECK(AutosaveClock_Due(&c, 560, true, 4));
    AutosaveClock_Retry(&c, 560);                      // the write failed
    CHECK(!AutosaveClock_Due(&c, 600, true, 4));
    CHECK(AutosaveClock_Due(&c, 620, true, 4));
}

TEST(clock_saved_or_off) {
    AutosaveClock c;
    AutosaveClock_Init(&c, 60, 0);
    CHECK(!AutosaveClock_Due(&c, 0, true, 1));
    CHECK(!AutosaveClock_Due(&c, 30, false, 1));       // saved: nothing to keep
    CHECK(!AutosaveClock_Due(&c, 100, true, 1));
    AutosaveClock_Init(&c, 0, 0);                      // off
    CHECK(!AutosaveClock_Due(&c, 0, true, 1));
    CHECK(!AutosaveClock_Due(&c, 1e6, true, 2));
}

static World *scene_named(const char *name) {
    World *world = World_Create();
    Scene_Register(world);
    Scene_Create(world, name, ENTITY_NULL);
    return world;
}

static const char *first_name(const char *scene_file, char *out, size_t size) {
    World *world = World_Create();
    Scene_Register(world);
    out[0] = '\0';
    if (Scene_Load(world, scene_file)) snprintf(out, size, "%s", Scene_Name(world, Scene_FirstRoot(world)));
    World_Destroy(world);
    return out;
}

TEST(writes_and_finds_every_part) {
    remove_tree(DIR);
    Project project;
    CHECK(Project_Create(&project, DIR, "Autosaved"));
    Project_SetString(&project, "main_scene", "scenes/level.scene");
    snprintf(project.name, sizeof project.name, "Renamed");        // an unsaved setting
    World *world = scene_named("Hero");
    Terrain *terrain = Terrain_Create(32, 1.0f);
    Terrain_SetSample(terrain, 3, 4, 7.5f);
    AutosaveParts parts = { world, "scenes/level.scene", terrain, "terrain/level.terrain", &project };
    AutosaveInfo info;
    CHECK(!Autosave_Find(FOLDER, &info));
    CHECK(Autosave_Write(FOLDER, &parts, 1234567));
    CHECK(Autosave_Find(FOLDER, &info));
    CHECK_EQ_INT(info.time, 1234567);
    CHECK(strcmp(info.scene_rel, "scenes/level.scene") == 0);
    CHECK(strcmp(info.terrain_rel, "terrain/level.terrain") == 0);
    char name[64];
    CHECK(strcmp(first_name(info.scene_file, name, sizeof name), "Hero") == 0);
    Terrain *back = Terrain_Load(info.terrain_file);
    CHECK(back != NULL);
    if (back) CHECK_NEAR(Terrain_GetSample(back, 3, 4), 7.5, 1e-6);
    Terrain_Free(back);
    Project q;
    CHECK(Project_Open(&q, info.project_folder));
    CHECK(strcmp(q.name, "Renamed") == 0);
    CHECK(strcmp(Project_GetString(&q, "main_scene", ""), "scenes/level.scene") == 0);
    Project_Close(&q);
    Project r;                                         // the project's own file is untouched
    CHECK(Project_Open(&r, DIR));
    CHECK(strcmp(r.name, "Autosaved") == 0);
    Project_Close(&r);

    Autosave_Discard(FOLDER);
    CHECK(!Autosave_Find(FOLDER, &info));
    Terrain_Free(terrain);
    World_Destroy(world);
    Project_Close(&project);
    remove_tree(DIR);
}

TEST(slots_alternate_and_a_broken_copy_keeps_the_last) {
    remove_tree(DIR);
    World *a = scene_named("First"), *b = scene_named("Second");
    AutosaveParts parts = { .world = a, .scene_rel = "scenes/main.scene" };
    AutosaveInfo info;
    char name[64];
    CHECK(Autosave_Write(FOLDER, &parts, 1));
    CHECK(Autosave_Find(FOLDER, &info));
    int first_slot = info.slot;
    parts.world = b;
    CHECK(Autosave_Write(FOLDER, &parts, 2));
    CHECK(Autosave_Find(FOLDER, &info));
    CHECK(info.slot != first_slot);
    CHECK(strcmp(first_name(info.scene_file, name, sizeof name), "Second") == 0);
    // A crash while writing the next copy: its slot is emptied and half filled, but the
    // manifest still names the whole one
    char other[PROJECT_PATH_MAX];
    snprintf(other, sizeof other, FOLDER "/%d/scene.scene", first_slot);
    put_text(other, "{ half a sce");
    CHECK(Autosave_Find(FOLDER, &info));
    CHECK(strcmp(first_name(info.scene_file, name, sizeof name), "Second") == 0);
    // A copy missing a part it names is not offered
    remove(info.scene_file);
    CHECK(!Autosave_Find(FOLDER, &info));
    // Nor a damaged manifest
    CHECK(Autosave_Write(FOLDER, &parts, 3));
    put_text(FOLDER "/autosave.json", "not json");
    CHECK(!Autosave_Find(FOLDER, &info));
    CHECK(Autosave_Write(FOLDER, &parts, 4));            // and writing over it still works
    CHECK(Autosave_Find(FOLDER, &info));
    CHECK_EQ_INT(info.time, 4);
    World_Destroy(a);
    World_Destroy(b);
    remove_tree(DIR);
}

TEST(nothing_to_keep_is_not_a_copy) {
    remove_tree(DIR);
    AutosaveParts none = { 0 };
    AutosaveInfo info;
    CHECK(Autosave_Write(FOLDER, &none, 5));
    CHECK(!Autosave_Find(FOLDER, &info));
    remove_tree(DIR);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    RUN(clock_waits_for_the_interval_after_the_first_change);
    RUN(clock_saved_or_off);
    RUN(writes_and_finds_every_part);
    RUN(slots_alternate_and_a_broken_copy_keeps_the_last);
    RUN(nothing_to_keep_is_not_a_copy);
    return TEST_RESULT();
}
