// Starter files for new projects (editor/project_template.c): a project on the built-in game
// gets a Lua script and no code; one with C code gets the game folder and its build.
#include "test.h"
#include "test_files.h"
#include "project_template.h"

#define DIR "test_project_template_tmp"

TEST(lua_only_project_runs_on_the_builtin_game) {
    remove_tree(DIR);
    Project p;
    CHECK(Project_Create(&p, DIR "/lua", "Lua Game"));
    CHECK(ProjectTemplate_Write(&p, false));
    CHECK(FileExists(DIR "/lua/assets/scripts/spin.lua"));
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
    CHECK(ProjectTemplate_Write(&p, true));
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

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    RUN(lua_only_project_runs_on_the_builtin_game);
    RUN(c_project_gets_its_code);
    return TEST_RESULT();
}
