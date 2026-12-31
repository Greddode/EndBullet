// Export: a project folder becomes a program plus one .pak that the engine reads as if it
// were the folder.
#include "test.h"
#include "test_files.h"
#include "engine/export.h"
#include "engine/pack.h"
#include "engine/vfs.h"
#include "engine/bjson.h"
#include "engine/project.h"
#include "engine/terrain.h"
#include "engine/script_language.h"
#include "cJSON.h"

#define DIR "test_export_tmp"
#ifdef _WIN32
#define EXE ".exe"                 // Export adds it to a program without an extension
#else
#define EXE ""
#endif

static void make_project(void) {
    remove_tree(DIR);
    put_text(DIR "/proj/project.json",
             "{\"format\": 1, \"name\": \"Demo\", \"game_program\": \"bin/demo\","
             " \"export_include\": [\"data\", \"credits.txt\"]}");
    put_text(DIR "/proj/bin/demo" EXE, "#!/bin/sh\necho demo\n");
    put_text(DIR "/proj/scenes/main.scene",
             "{\"format\": 1, \"entities\": [{\"id\": 1, \"components\": {\"Model\": {\"path\": \"models/rock.obj\"}}}]}");
    put_text(DIR "/proj/models/rock.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    put_text(DIR "/proj/models/unused.obj", "v 0 0 0\n");
    put_text(DIR "/proj/assets/notes.txt", "hello hello hello hello hello hello hello hello hello hello");
    put_text(DIR "/proj/assets/.hidden", "no");
    put_text(DIR "/proj/assets/old.bak", "no");
    put_text(DIR "/proj/data/table.json", "{\"a\": [1, 2, 3]}");
    put_text(DIR "/proj/credits.txt", "us");
    put_text(DIR "/proj/src/game.c", "int x;");
}

TEST(exports_a_project) {
    make_project();
    Project project;
    CHECK(Project_Open(&project, DIR "/proj"));
    ExportOptions opt = ExportOptions_Default();
    CHECK(Export_Project(&project, DIR "/out", NULL, &opt));
    CHECK(opt.error[0] == '\0');
    CHECK(FileExists(DIR "/out/demo" EXE));
    CHECK(FileExists(DIR "/out/demo.pak"));
    CHECK(FileExists(DIR "/out/demo.export.txt"));
    CHECK(!FileExists(DIR "/out/demo.pak.tmp"));

    Pack *pk = Pack_Open(DIR "/out/demo.pak");
    CHECK(pk != NULL);
    if (pk) {
        CHECK(Pack_Find(pk, "project.json") >= 0);
        CHECK(Pack_Find(pk, "scenes/main.scene") >= 0);
        CHECK(Pack_Find(pk, "models/rock.obj") >= 0);           // named by a scene
        CHECK(Pack_Find(pk, "models/unused.obj") < 0);          // not named, not under assets/
        CHECK(Pack_Find(pk, "assets/notes.txt") >= 0);
        CHECK(Pack_Find(pk, "assets/.hidden") < 0);
        CHECK(Pack_Find(pk, "assets/old.bak") < 0);
        CHECK(Pack_Find(pk, "data/table.json") >= 0);           // export_include
        CHECK(Pack_Find(pk, "credits.txt") >= 0);
        CHECK(Pack_Find(pk, "src/game.c") < 0);
        CHECK_EQ_INT(Pack_Count(pk), opt.files);
        size_t n = 0;
        unsigned char *scene = Pack_Read(pk, Pack_Find(pk, "scenes/main.scene"), &n);
        CHECK(scene && BinaryJson_Is(scene, n));                     // stored in the binary form
        Pack_Free(scene);
        Pack_Close(pk);
    }
    Project_Close(&project);

    // Mounted, the export reads like the project folder did, with the folder gone
    remove_tree(DIR "/proj");
    CHECK(Pack_Mount(DIR "/out/demo.pak", NULL));
    Project q;
    CHECK(Project_Open(&q, DIR "/out"));
    CHECK(strcmp(q.name, "Demo") == 0);
    cJSON *scene = VirtualFiles_LoadJSON(DIR "/out/scenes/main.scene");
    CHECK(cJSON_IsObject(scene));
    cJSON_Delete(scene);
    char *notes = VirtualFiles_ReadText(DIR "/out/assets/notes.txt");
    CHECK(notes && strncmp(notes, "hello", 5) == 0);
    VirtualFiles_Free(notes);
    Project_Close(&q);
    Pack_UnmountAll();
    remove_tree(DIR);
}

TEST(missing_program_fails_cleanly) {
    make_project();
    Project project;
    CHECK(Project_Open(&project, DIR "/proj"));
    ExportOptions opt = ExportOptions_Default();
    CHECK(!Export_Project(&project, DIR "/out", DIR "/proj/bin/nothing", &opt));
    CHECK(opt.error[0] != '\0');
    CHECK(!FileExists(DIR "/out/nothing.pak"));
    // Without the program, only the pack is written
    opt = ExportOptions_Default();
    opt.copy_program = false;
    CHECK(Export_Project(&project, DIR "/out", DIR "/proj/bin/nothing", &opt));
    CHECK(FileExists(DIR "/out/nothing.pak"));
    Project_Close(&project);
    remove_tree(DIR);
}

TEST(program_name_renames_program_and_pack) {
    make_project();
    Project project;
    CHECK(Project_Open(&project, DIR "/proj"));
    ExportOptions opt = ExportOptions_Default();
    snprintf(opt.program_name, sizeof opt.program_name, "My_Game");
    CHECK(Export_Project(&project, DIR "/out", NULL, &opt));
    CHECK(FileExists(DIR "/out/My_Game" EXE));
    CHECK(FileExists(DIR "/out/My_Game.pak"));
    CHECK(!FileExists(DIR "/out/demo" EXE));
    Project_Close(&project);
    remove_tree(DIR);
}

// A game ships only with the runtimes of the languages it uses
TEST(runtimes_of_used_languages_only) {
    make_project();
    Project project;
    CHECK(Project_Open(&project, DIR "/proj"));
    put_text(DIR "/proj/assets/a.lua", "return {}");
    char library[256];
    snprintf(library, sizeof library, "%s/%s", DIR "/out", Script_RuntimeFileName(Script_RuntimeAt(0)));
    ExportOptions opt = ExportOptions_Default();
    CHECK(Export_Project(&project, DIR "/out", NULL, &opt));
    CHECK(opt.runtimes[0] == '\0');
    FilePathList files = LoadDirectoryFiles(DIR "/out");
    CHECK_EQ_INT((int)files.count, 3);                           // the program, the pack and its list
    UnloadDirectoryFiles(files);

    put_text(DIR "/proj/assets/b.js", "export default {}");
    CHECK(Export_Project(&project, DIR "/out", NULL, &opt));
    CHECK(strcmp(opt.runtimes, "JavaScript") == 0);
    CHECK(FileExists(library));
    CHECK(FileExists(DIR "/out/ebscript_js-license.txt"));

    put_text(DIR "/proj/assets/c.py", "class C(EntityScript): pass");
    CHECK(Export_Project(&project, DIR "/out", NULL, &opt));
    CHECK(strcmp(opt.runtimes, "JavaScript, Python") == 0);
    CHECK(FileExists(DIR "/out/ebscript_py-license.txt"));
    remove(DIR "/proj/assets/c.py");

    remove(DIR "/proj/assets/b.js");                             // and it goes when the last script does
    CHECK(Export_Project(&project, DIR "/out", NULL, &opt));
    CHECK(opt.runtimes[0] == '\0');
    CHECK(!FileExists(library));
    CHECK(!FileExists(DIR "/out/ebscript_js-license.txt"));

    // Compiled scripts: the library of the project's build goes in, and their source does not
    put_text(DIR "/proj/assets/d.cpp", "int x;");
    put_text(DIR "/proj/assets/d.hpp", "int y;");
    CHECK(!Export_Project(&project, DIR "/out", NULL, &opt));
    CHECK(strstr(opt.error, "not built") != NULL);
    put_text(Script_NativeLibrary(Script_RuntimeOf("d.cpp"), DIR "/proj"), "a library");
    CHECK(Export_Project(&project, DIR "/out", NULL, &opt));
    CHECK(strcmp(opt.runtimes, "C++") == 0);
    snprintf(library, sizeof library, "%s/%s", DIR "/out", Script_RuntimeFileName(Script_RuntimeOf("d.cpp")));
    CHECK(FileExists(library));
    Pack *pk = Pack_Open(opt.pak_path);
    CHECK(pk && Pack_Find(pk, "assets/d.cpp") < 0 && Pack_Find(pk, "assets/d.hpp") < 0 && Pack_Find(pk, "assets/a.lua") >= 0);
    if (pk) Pack_Close(pk);
    Project_Close(&project);
    remove_tree(DIR);
}

// Pictures of materials go in compressed; on request, without the files they were made from
TEST(surfaces_are_compressed) {
    make_project();
    Image img = GenImageChecked(512, 512, 32, 32, RED, BLUE);
    CHECK(ExportImage(img, DIR "/proj/assets/wall.png"));
    CHECK(ExportImage(img, DIR "/proj/assets/sign.png"));
    UnloadImage(img);
    img = GenImageColor(64, 64, GRAY);
    CHECK(ExportImage(img, DIR "/proj/assets/small.png"));
    UnloadImage(img);
    put_text(DIR "/proj/assets/wall.mat", "{\"albedo_map\": \"assets/wall.png\", \"roughness_map\": \"assets/small.png\"}");
    put_text(DIR "/proj/assets/sign.mat", "{\"albedo_map\": \"assets/sign.png\"}");
    put_text(DIR "/proj/assets/show.lua", "UI.picture('assets/sign.png')");
    for (int lean = 0; lean < 2; lean++) {
        if (lean) put_text(DIR "/proj/project.json", "{\"format\": 1, \"name\": \"Demo\", \"game_program\": \"bin/demo\", \"export_texture_sources\": false}");
        Project project;
        CHECK(Project_Open(&project, DIR "/proj"));
        ExportOptions opt = ExportOptions_Default();
        CHECK(Export_Project(&project, DIR "/out", NULL, &opt));
        Pack *pk = Pack_Open(opt.pak_path);
        CHECK(pk != NULL);
        if (pk) {
            CHECK(Pack_Find(pk, "assets/wall.png.00.dds") >= 0 && Pack_Find(pk, "assets/sign.png.00.dds") >= 0);
            CHECK(Pack_Find(pk, "assets/small.png.02.dds") < 0 && Pack_Find(pk, "assets/small.png") >= 0);
            CHECK((Pack_Find(pk, "assets/wall.png") < 0) == (lean == 1));
            CHECK(Pack_Find(pk, "assets/sign.png") >= 0);              // a script names it too
            Pack_Close(pk);
        }
        Project_Close(&project);
    }
    remove_tree(DIR);
}

TEST(ground_layers_are_made_ready) {
    make_project();
    Image img = GenImageChecked(128, 128, 16, 16, RED, BLUE);
    CHECK(ExportImage(img, DIR "/proj/assets/soil.png"));
    UnloadImage(img);
    put_text(DIR "/proj/assets/rock.mat", "{\"albedo\": [90, 90, 90, 255], \"roughness\": 0.7}");
    MakeDirectory(DIR "/proj/terrain");
    Terrain *t = Terrain_Create(32, 1);
    Terrain_SetLayerTexture(t, 0, "assets/soil.png");
    Terrain_SetLayerTexture(t, 5, "assets/rock.mat");
    CHECK(Terrain_Save(t, DIR "/proj/terrain/more.terrain"));
    Terrain_Free(t);
    Project project;
    CHECK(Project_Open(&project, DIR "/proj"));
    ExportOptions opt = ExportOptions_Default();
    CHECK(Export_Project(&project, DIR "/out", NULL, &opt));
    Pack *pk = Pack_Open(opt.pak_path);
    CHECK(pk != NULL);
    int ground = 0;
    for (int i = 0; pk && i < Pack_Count(pk); i++) ground += strncmp(Pack_EntryPath(pk, i), "ground/", 7) == 0 && strstr(Pack_EntryPath(pk, i), "_128") != NULL;
    CHECK_EQ_INT(ground, 4);                                         // two pictures for each of the two layers
    if (pk) Pack_Close(pk);
    Project_Close(&project);
    remove_tree(DIR);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    RUN(exports_a_project);
    RUN(missing_program_fails_cleanly);
    RUN(program_name_renames_program_and_pack);
    RUN(surfaces_are_compressed);
    RUN(ground_layers_are_made_ready);
    RUN(runtimes_of_used_languages_only);
    return TEST_RESULT();
}
