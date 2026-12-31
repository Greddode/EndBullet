// Plugins (plugin.h): the per-project switch, what a project uses, what an export lists, and that a plugin that
// is off leaves its script library out while an older project still gets everything.
#include "test.h"
#include "test_files.h"
#include "engine/plugin.h"
#include "engine/project.h"
#include "engine/export.h"
#include "engine/pack.h"
#include "engine/game_runtime.h"
#include "engine/scene.h"
#include <raylib.h>
#include <string.h>

#define DIR "test_plugin_tmp"
#ifdef _WIN32
#define EXE ".exe"                 // Export adds it to a program without an extension
#else
#define EXE ""
#endif

TEST(an_older_project_has_everything_on) {
    remove_tree(DIR);
    put_text(DIR "/old/project.json", "{\"format\": 1, \"name\": \"Old\"}");
    Project p;
    CHECK(Project_Open(&p, DIR "/old"));
    CHECK(!Plugin_Listed(&p));
    for (int i = 0; i < Plugin_Count(); i++) CHECK(Plugin_Enabled(&p, Plugin_At(i)->id));
    CHECK(Plugin_Enabled(NULL, "strategy"));
    CHECK(!Plugin_Enabled(&p, "no-such-plugin"));
    Project_Close(&p);
}

TEST(the_switch_is_saved_with_the_project) {
    remove_tree(DIR);
    Project p;
    CHECK(Project_Create(&p, DIR "/sw", "Switch"));
    Plugin_Set(&p, "strategy", false);
    CHECK(Plugin_Listed(&p));
    CHECK(!Plugin_Enabled(&p, "strategy"));
    CHECK(Plugin_Enabled(&p, "inventory"));
    CHECK(Project_Save(&p));
    Project_Close(&p);
    CHECK(Project_Open(&p, DIR "/sw"));
    CHECK(!Plugin_Enabled(&p, "strategy"));
    CHECK(Plugin_Enabled(&p, "tile-grid"));
    Plugin_Set(&p, "strategy", true);
    CHECK(Plugin_Enabled(&p, "strategy"));
    Project_Close(&p);
}

TEST(detect_finds_what_a_project_uses) {
    remove_tree(DIR);
    Project p;
    CHECK(Project_Create(&p, DIR "/det", "Detect"));
    put_text(DIR "/det/assets/a.lua", "function update(self) Selection.clear() end\n");
    put_text(DIR "/det/assets/b.lua", "local ShopKeeperName = 1 \n");
    const char *used[8];
    int n = Plugin_Detect(&p, used, 8);
    CHECK_EQ_INT(n, 1);
    CHECK(n >= 1 && strcmp(used[0], "strategy") == 0);
    put_text(DIR "/det/assets/c.lua", "Shop.open(Inventory.make())\n");
    CHECK_EQ_INT(Plugin_Detect(&p, used, 8), 2);
    Project_Close(&p);
}

TEST(an_export_lists_the_plugins_the_project_uses) {
    remove_tree(DIR);
    put_text(DIR "/ex/project.json", "{\"format\": 1, \"name\": \"Ex\", \"game_program\": \"bin/ex\"}");
    put_text(DIR "/ex/bin/ex" EXE, "#!/bin/sh\n");
    put_text(DIR "/ex/assets/a.lua", "Grid.setup{}\n");
    Project p;
    CHECK(Project_Open(&p, DIR "/ex"));
    ExportOptions opt = ExportOptions_Default();
    opt.binary_json = false;
    CHECK(Export_Project(&p, DIR "/out", NULL, &opt));
    Pack *pk = Pack_Open(DIR "/out/ex.pak");
    CHECK(pk != NULL);
    if (pk) {
        size_t size = 0;
        char *text = (char *)Pack_Read(pk, Pack_Find(pk, "project.json"), &size);
        CHECK(text && strstr(text, "\"plugins\"") && strstr(text, "tile-grid"));
        CHECK(text && !strstr(text, "strategy") && !strstr(text, "inventory"));
        Pack_Free(text);
        Pack_Close(pk);
    }
    Project_Close(&p);
}

static bool has_global(GameHost *h, const char *name) {
    char code[128];
    double r = 0;
    snprintf(code, sizeof code, "function q() return %s ~= nil and 1 or 0 end", name);
    ScriptVM_RunString(h->scripts, code, "q");
    ScriptVM_Call(h->scripts, "q", ">n", &r);
    return r != 0;
}

TEST(a_plugin_that_is_off_loads_no_library) {
    remove_tree(DIR);
    put_text(DIR "/on/project.json", "{\"format\": 1, \"name\": \"On\"}");
    put_text(DIR "/part/project.json", "{\"format\": 1, \"name\": \"Part\", \"plugins\": [\"tile-grid\"]}");
    const char *dirs[] = { DIR "/on", DIR "/part" };
    for (int k = 0; k < 2; k++) {
        Project p;
        CHECK(Project_Open(&p, dirs[k]));
        static GameHost h;
        World *w = World_Create();
        Scene_Register(w);
        h = (GameHost){ .api_version = GAME_API_VERSION, .project = &p, .world = w };
        GameRuntime_Start(&h, NULL);
        CHECK(has_global(&h, "Grid"));
        CHECK(has_global(&h, "Content"));
        CHECK(has_global(&h, "Selection") == (k == 0));
        CHECK(has_global(&h, "Inventory") == (k == 0));
        GameRuntime_Stop(&h);
        World_Destroy(w);
        Project_Close(&p);
    }
}

int main(void) {
    RUN(an_older_project_has_everything_on);
    RUN(the_switch_is_saved_with_the_project);
    RUN(detect_finds_what_a_project_uses);
    RUN(an_export_lists_the_plugins_the_project_uses);
    RUN(a_plugin_that_is_off_loads_no_library);
    remove_tree(DIR);
    return TEST_RESULT();
}
