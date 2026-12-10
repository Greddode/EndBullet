// Asset dependencies: references in scenes, prefabs and scripts, model imports, missing GUIDs.
#include "test.h"
#include "test_files.h"
#include "engine/asset_deps.h"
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
    AssetDB *db = AssetDB_Open(PROJ);
    CHECK(db != NULL);
    char ref[64];
    snprintf(ref, sizeof ref, "%s", AssetDB_RefFor(db, "assets/box.gltf"));
    CHECK(Asset_IsRef(ref));
    char scene[512];
    snprintf(scene, sizeof scene, "{\"entities\": [{\"Model\": {\"path\": \"%s\"}}, {\"Model\": {\"path\": \"%s\"}},"
             " {\"Terrain\": {\"path\": \"terrain/main.terrain\"}}, {\"Model\": {\"path\": \"guid:0123456789abcdef0123456789abcdef\"}}]}", ref, ref);
    put_text(PROJ "/scenes/main.scene", scene);
    put_text(PROJ "/scripts/hud.lua", "local t = load_texture('assets/rock.png') -- \"not/a/file.png\"\nprint(\"hello\")\n");

    AssetDeps *d = AssetDeps_Build(PROJ, db);
    CHECK(d != NULL);
    const char *out[8];
    int n = AssetDeps_Uses(d, "scenes/main.scene", out, 8);
    CHECK_EQ_INT(n, 3);                                       // the model once, the terrain, a missing GUID
    CHECK(has(out, n, "assets/box.gltf"));
    CHECK(has(out, n, "terrain/main.terrain"));
    CHECK(has(out, n, "guid:0123456789abcdef0123456789abcdef"));

    n = AssetDeps_UsedBy(d, "assets/box.gltf", out, 8);
    CHECK(n == 1 && has(out, n, "scenes/main.scene"));
    n = AssetDeps_Uses(d, "assets/box.gltf", out, 8);          // from its import
    CHECK(n == 1 && has(out, n, "assets/box.bin"));
    n = AssetDeps_UsedBy(d, "assets/rock.png", out, 8);        // a script, not the build folder
    CHECK(n == 1 && has(out, n, "scripts/hud.lua"));
    n = AssetDeps_UsedBy(d, "scenes/main.scene", out, 8);
    CHECK(n == 1 && has(out, n, "project.json"));
    CHECK_EQ_INT(AssetDeps_UsedBy(d, "assets/nothing.png", out, 8), 0);
    CHECK_EQ_INT(AssetDeps_Uses(d, "scenes/main.scene", NULL, 0), 3);   // counting only
    CHECK_EQ_INT(AssetDeps_EdgeCount(d), 6);

    AssetDeps_Free(d);
    AssetDB_Close(db);
    remove_tree(DIR);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    ChangeDirectory(GetApplicationDirectory());
    RUN(finds_uses_both_ways);
    return TEST_RESULT();
}
