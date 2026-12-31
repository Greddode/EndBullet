// Starter files for new projects (editor/project_template.c): a project on the built-in game
// gets a Lua script and no code; one with C code gets the game folder and its build.
#include "engine/game_runtime.h"
#include "engine/graph.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include "engine/script.h"
#include "test.h"
#include "engine/version.h"
#include "test_files.h"
#include "app/project_template.h"

#define DIR "test_project_template_tmp"

TEST(lua_only_project_runs_on_the_builtin_game) {
    remove_tree(DIR);
    Project project;
    CHECK(Project_Create(&project, DIR "/lua", "Lua Game"));
    CHECK(ProjectTemplate_Write(&project, "blank", false));
    CHECK(FileExists(DIR "/lua/assets/scripts/spin.lua"));
    CHECK(FileExists(DIR "/lua/scenes/main.scene"));
    CHECK(FileExists(DIR "/lua/.gitignore"));
    CHECK(!FileExists(DIR "/lua/game/game.c"));
    CHECK(!FileExists(DIR "/lua/CMakeLists.txt"));
    CHECK(strcmp(Project_GetString(&project, "game_module", ""), PROJECT_BUILTIN_GAME) == 0);
    CHECK(strcmp(Project_GetString(&project, "game_program", ""), PROJECT_BUILTIN_GAME) == 0);
    Project_Close(&project);
    Project q;                                             // saved that way
    CHECK(Project_Open(&q, DIR "/lua"));
    CHECK(strcmp(Project_GetString(&q, "game_module", ""), PROJECT_BUILTIN_GAME) == 0);
    Project_Close(&q);
    remove_tree(DIR);
}

TEST(the_engine_source_has_a_place_and_steps_to_get_it) {
    const char *dir = ProjectTemplate_SourceDownloadFolder();
    CHECK(dir[0] != 0);
    CHECK(strstr(dir, EB_VERSION_STRING) != NULL);
    const char *help = ProjectTemplate_SourceHelp();
    CHECK(strstr(help, "engine-source.tar.gz") != NULL);
    CHECK(strstr(help, dir) != NULL);
    CHECK(strstr(help, "CMake") != NULL);
}

TEST(c_project_gets_its_code) {
    remove_tree(DIR);
    CHECK(ProjectTemplate_CanWriteCode());                 // the tests build in the source tree
    Project project;
    CHECK(Project_Create(&project, DIR "/c", "C Game"));
    put_text(DIR "/c/game/main.c", "// mine");               // the person's own file stays
    CHECK(ProjectTemplate_Write(&project, "blank", true));
    char *mine = LoadFileText(DIR "/c/game/main.c");
    CHECK(mine && strcmp(mine, "// mine") == 0);
    UnloadFileText(mine);
    CHECK(FileExists(DIR "/c/game/game.c"));
    CHECK(FileExists(DIR "/c/game/main.c"));
    CHECK(FileExists(DIR "/c/CMakeLists.txt"));
    CHECK(strcmp(Project_GetString(&project, "game_module", ""), "build/game/c_game_game") == 0);
    Project_Close(&project);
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
        Project project;
        CHECK(Project_Create(&project, DIR "/t", "Starter"));
        CHECK(ProjectTemplate_Write(&project, t->id, false));
        CHECK(FileExists(DIR "/t/scenes/main.scene"));         // every template has a scene
        CHECK(strcmp(Project_GetString(&project, "main_scene", ""), "scenes/main.scene") == 0);
        Project_Close(&project);
    }
    remove_tree(DIR);
}

TEST(third_person_has_its_scripts_and_the_name_filled_in) {
    remove_tree(DIR);
    Project project;
    CHECK(Project_Create(&project, DIR "/tp", "Run Around"));
    CHECK(ProjectTemplate_Write(&project, "third_person", false));
    CHECK(FileExists(DIR "/tp/assets/scripts/player.lua"));
    CHECK(FileExists(DIR "/tp/assets/models/cube.obj"));
    CHECK(FileExists(DIR "/tp/assets/scripts/spin.lua"));      // the sample the guide uses
    CHECK(FileExists(DIR "/tp/assets/scripts/bob.vcode"));      // the visual script sample
    char err[256];
    char *compiled = Graph_CompileFile(DIR "/tp/assets/scripts/bob.vcode", err, sizeof err);
    CHECK(compiled != NULL);                                    // it opens and compiles
    free(compiled);
    char *scene = LoadFileText(DIR "/tp/scenes/main.scene");
    CHECK(scene && strstr(scene, "assets/scripts/bob.vcode"));  // and an entity runs it
    UnloadFileText(scene);
    char *lua = LoadFileText(DIR "/tp/assets/scripts/player.lua");
    CHECK(lua && strstr(lua, "Run Around") && !strstr(lua, "@NAME@"));
    UnloadFileText(lua);
    Project_Close(&project);
    remove_tree(DIR);
}

TEST(the_2d_template_copies_its_images_as_they_are) {
    remove_tree(DIR);
    Project project;
    CHECK(Project_Create(&project, DIR "/td", "Flat"));
    CHECK(ProjectTemplate_Write(&project, "two_d", false));
    Image tree = LoadImage(DIR "/td/assets/sprites/tree.png");
    CHECK(tree.width == 32 && tree.height == 48);
    UnloadImage(tree);
    Project_Close(&project);
    remove_tree(DIR);
}

// Its scripts run without an error in the engine's own runtime, playing alone
TEST(the_multiplayer_template_plays) {
    remove_tree(DIR);
    Project project;
    CHECK(Project_Create(&project, DIR "/net", "Together"));
    CHECK(ProjectTemplate_Write(&project, "multiplayer", false));
    World *w = World_Create();
    Scene_Register(w);
    Physics_Register(w);
    Script_Register(w);
    CHECK(Scene_Load(w, DIR "/net/scenes/main.scene"));
    GameHost game = { .api_version = GAME_API_VERSION, .project = &project, .world = w, .in_editor = true };
    GameRuntime_Start(&game, NULL);
    for (int i = 0; i < 30; i++) { GameRuntime_PreUpdate(&game, 1.0f / 60); GameRuntime_PostUpdate(&game, 1.0f / 60); }
    CHECK_EQ_INT((int)World_ComponentCount(w, World_FindComponent(w, "CharacterController")), 1);
    CHECK(ScriptVM_RunString(game.scripts, "Network.SendHost('throw', 0, 0, -1); Network.SendHost('throw', 'x', {}, 0)", "test"));
    CHECK_EQ_INT((int)World_ComponentCount(w, World_FindComponent(w, "RigidBody")), 1);
    CHECK_EQ_INT(ScriptVM_ErrorCount(game.scripts), 0);
    GameRuntime_Stop(&game);
    World_Destroy(w);
    Project_Close(&project);
    remove_tree(DIR);
}

TEST(an_unknown_template_falls_back_to_the_default) {
    remove_tree(DIR);
    Project project;
    CHECK(Project_Create(&project, DIR "/u", "Odd"));
    CHECK(ProjectTemplate_Write(&project, "no_such_template", false));
    CHECK(FileExists(DIR "/u/assets/scripts/spin.lua"));
    Project_Close(&project);
    remove_tree(DIR);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    RUN(lua_only_project_runs_on_the_builtin_game);
    RUN(the_engine_source_has_a_place_and_steps_to_get_it);
    RUN(c_project_gets_its_code);
    RUN(the_templates_are_found_and_each_one_writes_its_files);
    RUN(third_person_has_its_scripts_and_the_name_filled_in);
    RUN(the_2d_template_copies_its_images_as_they_are);
    RUN(the_multiplayer_template_plays);
    RUN(an_unknown_template_falls_back_to_the_default);
    return TEST_RESULT();
}
