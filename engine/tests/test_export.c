// Export: a project folder becomes a program plus one .pak that the engine reads as if it
// were the folder.
#include "test.h"
#include "test_files.h"
#include "engine/export.h"
#include "engine/pack.h"
#include "engine/vfs.h"
#include "engine/bjson.h"
#include "engine/project.h"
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
    Project p;
    CHECK(Project_Open(&p, DIR "/proj"));
    ExportOptions opt = ExportOptions_Default();
    CHECK(Export_Project(&p, DIR "/out", NULL, &opt));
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
        CHECK(scene && BJson_Is(scene, n));                     // stored in the binary form
        Pack_Free(scene);
        Pack_Close(pk);
    }
    Project_Close(&p);

    // Mounted, the export reads like the project folder did, with the folder gone
    remove_tree(DIR "/proj");
    CHECK(Pack_Mount(DIR "/out/demo.pak", NULL));
    Project q;
    CHECK(Project_Open(&q, DIR "/out"));
    CHECK(strcmp(q.name, "Demo") == 0);
    cJSON *scene = Vfs_LoadJSON(DIR "/out/scenes/main.scene");
    CHECK(cJSON_IsObject(scene));
    cJSON_Delete(scene);
    char *notes = Vfs_ReadText(DIR "/out/assets/notes.txt");
    CHECK(notes && strncmp(notes, "hello", 5) == 0);
    Vfs_Free(notes);
    Project_Close(&q);
    Pack_UnmountAll();
    remove_tree(DIR);
}

TEST(missing_program_fails_cleanly) {
    make_project();
    Project p;
    CHECK(Project_Open(&p, DIR "/proj"));
    ExportOptions opt = ExportOptions_Default();
    CHECK(!Export_Project(&p, DIR "/out", DIR "/proj/bin/nothing", &opt));
    CHECK(opt.error[0] != '\0');
    CHECK(!FileExists(DIR "/out/nothing.pak"));
    // Without the program, only the pack is written
    opt = ExportOptions_Default();
    opt.copy_program = false;
    CHECK(Export_Project(&p, DIR "/out", DIR "/proj/bin/nothing", &opt));
    CHECK(FileExists(DIR "/out/nothing.pak"));
    Project_Close(&p);
    remove_tree(DIR);
}

TEST(program_name_renames_program_and_pack) {
    make_project();
    Project p;
    CHECK(Project_Open(&p, DIR "/proj"));
    ExportOptions opt = ExportOptions_Default();
    snprintf(opt.program_name, sizeof opt.program_name, "My_Game");
    CHECK(Export_Project(&p, DIR "/out", NULL, &opt));
    CHECK(FileExists(DIR "/out/My_Game" EXE));
    CHECK(FileExists(DIR "/out/My_Game.pak"));
    CHECK(!FileExists(DIR "/out/demo" EXE));
    Project_Close(&p);
    remove_tree(DIR);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    RUN(exports_a_project);
    RUN(missing_program_fails_cleanly);
    RUN(program_name_renames_program_and_pack);
    return TEST_RESULT();
}
