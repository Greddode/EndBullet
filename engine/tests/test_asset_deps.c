// Asset dependencies: references in scenes, prefabs and scripts, model imports, missing GUIDs.
#include "test.h"
#include "test_files.h"
#include "engine/asset_deps.h"
#include "engine/scene.h"
#include "engine/project.h"
#include <stdlib.h>
#include <raylib.h>
#include <string.h>

#define DIR  "test_asset_deps_tmp"
#define PROJ DIR "/proj"

static bool has(const char **list, int n, const char *path) {
    for (int i = 0; i < n; i++) if (strcmp(list[i], path) == 0) return true;
    return false;
}

TEST(finds_uses_both_ways) {
    remove_tree(DIR);
    put_text(PROJ "/project.json", "{\"format\": 1, \"main_scene\": \"scenes/main.scene\"}");
    put_text(PROJ "/assets/box.bin", "123456789012345678901234567890123456");
    put_text(PROJ "/assets/box.gltf",
             "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"uri\":\"box.bin\",\"byteLength\":36}],"
             "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
             "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\","
             "\"min\":[0,0,0],\"max\":[1,1,0]}],"
             "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],"
             "\"nodes\":[{\"mesh\":0}],\"scenes\":[{\"nodes\":[0]}],\"scene\":0}");
    put_text(PROJ "/assets/rock.png", "not really a png");
    put_text(PROJ "/terrain/main.terrain", "t");
    put_text(PROJ "/build/compile_commands.json", "{\"file\": \"assets/rock.png\"}");   // skipped
    AssetDatabase *database = AssetDatabase_Open(PROJ);
    CHECK(database != NULL);
    char ref[64];
    snprintf(ref, sizeof ref, "%s", AssetDatabase_RefFor(database, "assets/box.gltf"));
    CHECK(Asset_IsRef(ref));
    char scene[512];
    snprintf(scene, sizeof scene, "{\"entities\": [{\"Model\": {\"path\": \"%s\"}}, {\"Model\": {\"path\": \"%s\"}},"
             " {\"Terrain\": {\"path\": \"terrain/main.terrain\"}}, {\"Model\": {\"path\": \"guid:0123456789abcdef0123456789abcdef\"}}]}", ref, ref);
    put_text(PROJ "/scenes/main.scene", scene);
    put_text(PROJ "/scripts/hud.lua", "local t = load_texture('assets/rock.png') -- \"not/a/file.png\"\nprint(\"hello\")\n");

    AssetDependencies *d = AssetDependencies_Build(PROJ, database);
    CHECK(d != NULL);
    const char *out[8];
    int n = AssetDependencies_Uses(d, "scenes/main.scene", out, 8);
    CHECK_EQ_INT(n, 3);                                       // the model once, the terrain, a missing GUID
    CHECK(has(out, n, "assets/box.gltf"));
    CHECK(has(out, n, "terrain/main.terrain"));
    CHECK(has(out, n, "guid:0123456789abcdef0123456789abcdef"));

    n = AssetDependencies_UsedBy(d, "assets/box.gltf", out, 8);
    CHECK(n == 1 && has(out, n, "scenes/main.scene"));
    n = AssetDependencies_Uses(d, "assets/box.gltf", out, 8);          // from its import
    CHECK(n == 1 && has(out, n, "assets/box.bin"));
    n = AssetDependencies_UsedBy(d, "assets/rock.png", out, 8);        // a script, not the build folder
    CHECK(n == 1 && has(out, n, "scripts/hud.lua"));
    n = AssetDependencies_UsedBy(d, "scenes/main.scene", out, 8);
    CHECK(n == 1 && has(out, n, "project.json"));
    CHECK_EQ_INT(AssetDependencies_UsedBy(d, "assets/nothing.png", out, 8), 0);
    CHECK_EQ_INT(AssetDependencies_Uses(d, "scenes/main.scene", NULL, 0), 3);   // counting only
    CHECK_EQ_INT(AssetDependencies_EdgeCount(d), 6);

    AssetDependencies_Free(d);
    AssetDatabase_Close(database);
    remove_tree(DIR);
}

TEST(moved_paths) {
    char out[64];
    CHECK(AssetDependencies_MovedPath("assets/a.png", "assets/a.png", "art/b.png", out, sizeof out) && strcmp(out, "art/b.png") == 0);
    CHECK(AssetDependencies_MovedPath("assets/x/a.png", "assets/x", "assets/y", out, sizeof out) && strcmp(out, "assets/y/a.png") == 0);
    CHECK(!AssetDependencies_MovedPath("assets/xy/a.png", "assets/x", "assets/y", out, sizeof out));   // not a folder boundary
    CHECK(!AssetDependencies_MovedPath("other.png", "assets/a.png", "b.png", out, sizeof out));

    int n;
    char *t = AssetDependencies_ReplaceInText("{\"a\": \"assets/x/a.png\", \"b\": \"assets/xy.png\", \"c\": \"say \\\"assets/x\\\"\"}\n"
                                      "x = 'assets/x' .. \"assets/x\"", "assets/x", "art", &n);
    CHECK(t != NULL);
    CHECK_EQ_INT(n, 3);
    if (t) CHECK(strcmp(t, "{\"a\": \"art/a.png\", \"b\": \"assets/xy.png\", \"c\": \"say \\\"assets/x\\\"\"}\n"
                           "x = 'art' .. \"art\"") == 0);
    free(t);
    CHECK(AssetDependencies_ReplaceInText("\"nothing\" here", "assets/x", "art", &n) == NULL && n == 0);
}

TEST(retargets_files_scenes_and_project) {
    remove_tree(DIR);
    put_text(PROJ "/project.json", "{\"format\": 1, \"name\": \"P\", \"main_terrain\": \"terrain/t.terrain\", \"main_scene\": \"scenes/main.scene\"}");
    put_text(PROJ "/terrain/t.terrain", "t");
    put_text(PROJ "/scripts/a.lua", "return 1");
    put_text(PROJ "/scenes/main.scene", "{\"Script\": {\"path\": \"scripts/a.lua\"}, \"Terrain\": {\"path\": \"terrain/t.terrain\"}}");
    AssetDependencies *d = AssetDependencies_Build(PROJ, NULL);
    // the scripts folder and the scene move; the scene's new place is found
    CHECK(rename(PROJ "/scripts", PROJ "/code") == 0);
    CHECK_EQ_INT(AssetDependencies_Retarget(d, PROJ, "scripts", "code", NULL, NULL), 1);
    char *text = LoadFileText(PROJ "/scenes/main.scene");
    CHECK(text && strstr(text, "\"code/a.lua\"") && strstr(text, "\"terrain/t.terrain\""));
    UnloadFileText(text);
    AssetDependencies_Free(d);

    Project project;
    CHECK(Project_Open(&project, PROJ));
    CHECK_EQ_INT(Project_RetargetPaths(&project, "terrain", "land"), 1);
    CHECK(strcmp(project.main_terrain, "land/t.terrain") == 0);
    CHECK_EQ_INT(Project_RetargetPaths(&project, "scenes/main.scene", "scenes/start.scene"), 1);
    CHECK(strcmp(Project_GetString(&project, "main_scene", ""), "scenes/start.scene") == 0);
    CHECK(Project_Save(&project));
    Project_Close(&project);
    CHECK(Project_Open(&project, PROJ));
    CHECK(strcmp(project.main_terrain, "land/t.terrain") == 0);
    Project_Close(&project);

    World *world = World_Create();
    SceneIds ids = Scene_Register(world);
    Entity a = World_CreateEntity(world), b = World_CreateEntity(world);
    CModel *m = World_Add(world, a, CModel, ids.model);
    snprintf(m->path, sizeof m->path, "assets/old/rock.obj");
    m = World_Add(world, b, CModel, ids.model);
    snprintf(m->path, sizeof m->path, "guid:0123456789abcdef0123456789abcdef");
    CHECK_EQ_INT(Scene_RetargetPaths(world, "assets/old", "assets/new"), 1);
    CHECK(strcmp(World_Get(world, a, CModel, ids.model)->path, "assets/new/rock.obj") == 0);
    put_text(PROJ "/assets/new/rock.obj", "v 0 0 0\n");
    CHECK_EQ_INT(Scene_MissingAssets(world, PROJ, NULL, NULL), 1);   // the unknown GUID only
    snprintf(World_Get(world, a, CModel, ids.model)->path, 128, "assets/gone.obj");
    CHECK_EQ_INT(Scene_MissingAssets(world, PROJ, NULL, NULL), 2);
    CHECK(Assets_Problem(PROJ, "assets/gone.obj") && strcmp(Assets_Problem(PROJ, "assets/gone.obj"), "no such file") == 0);
    CHECK(Assets_Problem(PROJ, "assets/new/rock.obj") == NULL && Assets_Problem(PROJ, "") == NULL);
    World_Destroy(world);
    Assets_Shutdown();
    remove_tree(DIR);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    ChangeDirectory(GetApplicationDirectory());
    RUN(finds_uses_both_ways);
    RUN(moved_paths);
    RUN(retargets_files_scenes_and_project);
    return TEST_RESULT();
}
