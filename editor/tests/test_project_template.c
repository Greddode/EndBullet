// Starter files for new projects (editor/project_template.c): a project on the built-in game
// gets a Lua script and no code; one with C code gets the game folder and its build.
#include "test.h"
#include "test_files.h"
#include "app/project_template.h"

#define DIR "test_project_template_tmp"

TEST(lua_only_project_runs_on_the_builtin_game) {
    remove_tree(DIR);
    Project p;
    CHECK(Project_Create(&p, DIR "/lua", "Lua Game"));
    CHECK(ProjectTemplate_Write(&p, "blank", false));
    CHECK(FileExists(DIR "/lua/assets/scripts/spin.lua"));
    CHECK(FileExists(DIR "/lua/scenes/main.scene"));
    CHECK(FileExists(DIR "/lua/.gitignore"));
    CHECK(!FileExists(DIR "/lua/game/game.c"));
    CHECK(!FileExists(DIR "/lua/CMakeLists.txt"));
    CHECK(strcmp(Project_GetString(&p, "game_module", ""), PROJECT_BUILTIN_GAME) == 0);
    CHECK(strcmp(Project_GetString(&p, "game_program", ""), PROJECT_BUILTIN_GAME) == 0);
    Project_Close(&p);
    Project q;                                             // saved that way
    CHECK(Project_Open(&q, DIR "/lua"));
    CHECK(strcmp(Project_GetString(&q, "game_module", ""), PROJECT_BUILTIN_GAME) == 0);
    Project_Close(&q);
    remove_tree(DIR);
}

TEST(c_project_gets_its_code) {
    remove_tree(DIR);
    CHECK(ProjectTemplate_CanWriteCode());                 // the tests build in the source tree
    Project p;
    CHECK(Project_Create(&p, DIR "/c", "C Game"));
    put_text(DIR "/c/game/main.c", "// mine");               // the person's own file stays
    CHECK(ProjectTemplate_Write(&p, "blank", true));
    char *mine = LoadFileText(DIR "/c/game/main.c");
    CHECK(mine && strcmp(mine, "// mine") == 0);
    UnloadFileText(mine);
    CHECK(FileExists(DIR "/c/game/game.c"));
    CHECK(FileExists(DIR "/c/game/main.c"));
    CHECK(FileExists(DIR "/c/CMakeLists.txt"));
    CHECK(strcmp(Project_GetString(&p, "game_module", ""), "build/game/c_game_game") == 0);
    Project_Close(&p);
    remove_tree(DIR);
}

TEST(the_templates_are_found_and_each_one_writes_its_files) {
    CHECK(ProjectTemplate_Count() >= 2);
    CHECK(ProjectTemplate_Find("blank") == 0);               // the picker's first
    CHECK(ProjectTemplate_Find("third_person") > 0);
    CHECK(ProjectTemplate_Find("nope") < 0);
    for (int i = 0; i < ProjectTemplate_Count(); i++) {
        const ProjectTemplateInfo *t = ProjectTemplate_Get(i);
        CHECK(t->name[0] && t->description[0]);
        remove_tree(DIR);
        Project p;
        CHECK(Project_Create(&p, DIR "/t", "Starter"));
        CHECK(ProjectTemplate_Write(&p, t->id, false));
        CHECK(FileExists(DIR "/t/scenes/main.scene"));         // every template has a scene
        CHECK(strcmp(Project_GetString(&p, "main_scene", ""), "scenes/main.scene") == 0);
        Project_Close(&p);
    }
    remove_tree(DIR);
}

TEST(third_person_has_its_scripts_and_the_name_filled_in) {
    remove_tree(DIR);
    Project p;
    CHECK(Project_Create(&p, DIR "/tp", "Run Around"));
    CHECK(ProjectTemplate_Write(&p, "third_person", false));
    CHECK(FileExists(DIR "/tp/assets/scripts/player.lua"));
    CHECK(FileExists(DIR "/tp/assets/models/cube.obj"));
    CHECK(FileExists(DIR "/tp/assets/scripts/spin.lua"));      // the sample the guide uses
    char *lua = LoadFileText(DIR "/tp/assets/scripts/player.lua");
    CHECK(lua && strstr(lua, "Run Around") && !strstr(lua, "@NAME@"));
    UnloadFileText(lua);
    Project_Close(&p);
    remove_tree(DIR);
}

TEST(an_unknown_template_falls_back_to_the_default) {
    remove_tree(DIR);
    Project p;
    CHECK(Project_Create(&p, DIR "/u", "Odd"));
    CHECK(ProjectTemplate_Write(&p, "no_such_template", false));
    CHECK(FileExists(DIR "/u/assets/scripts/spin.lua"));
    Project_Close(&p);
    remove_tree(DIR);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    RUN(lua_only_project_runs_on_the_builtin_game);
    RUN(c_project_gets_its_code);
    RUN(the_templates_are_found_and_each_one_writes_its_files);
    RUN(third_person_has_its_scripts_and_the_name_filled_in);
    RUN(an_unknown_template_falls_back_to_the_default);
    return TEST_RESULT();
}
