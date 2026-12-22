// Assets: GUIDs in meta files, importing, the import cache, renames, change polling, export.
#include "test.h"
#include "engine/jobs.h"
#include "test_files.h"
#include "engine/assets.h"
#include "engine/export.h"
#include "engine/pack.h"
#include "engine/project.h"
#include "engine/scene_render.h"
#include <raylib.h>
#include <stdlib.h>
#include <string.h>

#define DIR  "test_assets_tmp"
#define PROJ DIR "/proj"

static const float TRI[9] = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };

static void make_project(void) {
    remove_tree(DIR);
    put_text(PROJ "/project.json", "{\"format\": 1, \"name\": \"Assets\"}");
    put_file(PROJ "/assets/box.bin", TRI, sizeof TRI);
    put_text(PROJ "/assets/box.gltf",
             "{\"asset\":{\"version\":\"2.0\"},\"buffers\":[{\"uri\":\"box.bin\",\"byteLength\":36}],"
             "\"bufferViews\":[{\"buffer\":0,\"byteLength\":36}],"
             "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\","
             "\"min\":[0,0,0],\"max\":[1,1,0]}],"
             "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],"
             "\"nodes\":[{\"mesh\":0}],\"scenes\":[{\"nodes\":[0]}],\"scene\":0}");
    Image img = GenImageColor(4, 2, (Color){ 200, 100, 50, 255 });
    ImageDrawPixel(&img, 1, 1, (Color){ 0, 0, 0, 128 });
    ExportImage(img, PROJ "/assets/tex.png");
    UnloadImage(img);
    short samples[2205] = { 0 };
    for (int i = 0; i < 2205; i++) samples[i] = (short)((i % 50) * 400);
    Wave w = { .frameCount = 2205, .sampleRate = 22050, .sampleSize = 16, .channels = 1, .data = samples };
    ExportWave(w, PROJ "/assets/snd.wav");
    put_text(PROJ "/assets/notes.txt", "notes");
}

static char saved[8][ASSET_GUID_LEN + 1];
static void remember(AssetDatabase *database, int slot, const char *path) {
    const AssetInfo *a = AssetDatabase_FindPath(database, path);
    snprintf(saved[slot], sizeof saved[slot], "%s", a ? a->guid : "");
}

TEST(imports_every_type) {
    make_project();
    AssetDatabase *database = AssetDatabase_Open(PROJ);
    CHECK(database != NULL);
    CHECK_EQ_INT(AssetDatabase_Count(database), 5);
    CHECK_EQ_INT(AssetDatabase_ImportCount(database), 5);
    CHECK(FileExists(PROJ "/assets/tex.png.meta"));
    CHECK(FileExists(PROJ "/" ASSET_CACHE_DIR "/assets.json"));

    const AssetInfo *t = AssetDatabase_FindPath(database, "assets/tex.png");
    CHECK(t && t->type == ASSET_TEXTURE && t->imported);
    if (t) { CHECK_EQ_INT(t->width, 4); CHECK_EQ_INT(t->height, 2); CHECK_EQ_INT(t->channels, 4); CHECK(t->has_alpha); }

    const AssetInfo *s = AssetDatabase_FindPath(database, "assets/snd.wav");
    CHECK(s && s->type == ASSET_AUDIO && s->imported);
    if (s) { CHECK_EQ_INT(s->sample_rate, 22050); CHECK_EQ_INT(s->frames, 2205); CHECK_NEAR(s->seconds, 0.1, 1e-4); }

    const AssetInfo *m = AssetDatabase_FindPath(database, "assets/box.gltf");
    CHECK(m && m->type == ASSET_MODEL && m->imported);
    if (m) {
        CHECK_EQ_INT(m->meshes, 1);
        CHECK_EQ_INT(m->vertices, 3);
        CHECK_EQ_INT(m->triangles, 1);
        CHECK_EQ_INT(m->dep_count, 1);
        CHECK(m->dep_count == 1 && strcmp(m->deps[0], "assets/box.bin") == 0);
    }
    const AssetInfo *d = AssetDatabase_FindPath(database, "assets/notes.txt");
    CHECK(d && d->type == ASSET_DATA);
    remember(database, 0, "assets/tex.png");
    remember(database, 1, "assets/box.gltf");
    AssetDatabase_Close(database);
}

TEST(reopening_uses_the_cache) {
    AssetDatabase *database = AssetDatabase_Open(PROJ);
    CHECK_EQ_INT(AssetDatabase_Count(database), 5);
    CHECK_EQ_INT(AssetDatabase_ImportCount(database), 0);
    const AssetInfo *t = AssetDatabase_FindPath(database, "assets/tex.png");
    CHECK(t && strcmp(t->guid, saved[0]) == 0);
    if (t) CHECK_EQ_INT(t->width, 4);                 // the import result, from the cache
    const AssetInfo *m = AssetDatabase_FindPath(database, "assets/box.gltf");
    CHECK(m && m->dep_count == 1);
    AssetDatabase_Close(database);
}

TEST(renamed_files_keep_their_guid) {
    // Renamed by another program, without its meta.
    put_text(PROJ "/assets/textures/.keep", "");     // makes the folder (dot files are not assets)
    CHECK(rename(PROJ "/assets/tex.png", PROJ "/assets/textures/stone.png") == 0);
    AssetDatabase *database = AssetDatabase_Open(PROJ);
    const AssetInfo *t = AssetDatabase_FindPath(database, "assets/textures/stone.png");
    CHECK(t && strcmp(t->guid, saved[0]) == 0);
    CHECK(!FileExists(PROJ "/assets/tex.png.meta"));
    CHECK(FileExists(PROJ "/assets/textures/stone.png.meta"));
    CHECK_EQ_INT(AssetDatabase_Count(database), 5);

    // Moved through the database.
    const AssetInfo *s = AssetDatabase_FindPath(database, "assets/snd.wav");
    char guid[ASSET_GUID_LEN + 1];
    snprintf(guid, sizeof guid, "%s", s ? s->guid : "");
    CHECK(AssetDatabase_Move(database, "assets/snd.wav", "assets/sfx/hit.wav"));
    CHECK(FileExists(PROJ "/assets/sfx/hit.wav") && FileExists(PROJ "/assets/sfx/hit.wav.meta"));
    CHECK(!FileExists(PROJ "/assets/snd.wav.meta"));
    s = AssetDatabase_FindGuid(database, guid);
    CHECK(s && strcmp(s->path, "assets/sfx/hit.wav") == 0);
    CHECK(!AssetDatabase_Move(database, "assets/sfx/hit.wav", "outside/hit.wav"));

    // References resolve to the new names.
    char ref[64];
    snprintf(ref, sizeof ref, ASSET_REF_PREFIX "%s", saved[0]);
    CHECK(Asset_IsRef(ref));
    Assets_SetCurrent(database);
    const char *p = Assets_Resolve(PROJ, ref);
    CHECK(p && strcmp(p, "assets/textures/stone.png") == 0);
    CHECK(strcmp(Assets_Resolve(PROJ, "plain/path.obj"), "plain/path.obj") == 0);
    CHECK(Assets_Resolve(PROJ, ASSET_REF_PREFIX "0123456789abcdef0123456789abcdef") == NULL);
    CHECK(strcmp(AssetDatabase_RefFor(database, "assets/textures/stone.png"), ref) == 0);
    AssetDatabase_Close(database);
    CHECK(Assets_Current() == NULL);
}

static int added, changed, removed, moved;
static int model_changed;
static void on_change(AssetEvent ev, const AssetInfo *a, void *user) {
    (void)user;
    if (ev == ASSET_ADDED) added++;
    if (ev == ASSET_CHANGED) { changed++; if (strcmp(a->path, "assets/box.gltf") == 0) model_changed++; }
    if (ev == ASSET_REMOVED) removed++;
    if (ev == ASSET_MOVED) moved++;
}

TEST(poll_sees_changes) {
    added = changed = removed = moved = model_changed = 0;
    AssetDatabase *database = AssetDatabase_Open(PROJ);
    AssetDatabase_SetCallback(database, on_change, NULL);
    CHECK_EQ_INT(AssetDatabase_Poll(database), 0);

    float more[12] = { 0, 0, 0, 2, 0, 0, 0, 2, 0, 9, 9, 9 };       // a dependency changes (new size)
    put_file(PROJ "/assets/box.bin", more, sizeof more);
    put_text(PROJ "/assets/new.txt", "new");
    remove(PROJ "/assets/notes.txt");
    remove(PROJ "/assets/notes.txt.meta");
    int n = AssetDatabase_Poll(database);
    CHECK_EQ_INT(added, 1);
    CHECK_EQ_INT(removed, 1);
    CHECK_EQ_INT(model_changed, 1);                    // reimported for its buffer
    CHECK_EQ_INT(changed, 2);                          // box.bin and box.gltf
    CHECK_EQ_INT(n, 4);
    CHECK(AssetDatabase_FindPath(database, "assets/new.txt") != NULL);
    CHECK(AssetDatabase_FindPath(database, "assets/notes.txt") == NULL);

    put_text(PROJ "/assets/bad.png", "not an image at all");
    AssetDatabase_Poll(database);
    const AssetInfo *bad = AssetDatabase_FindPath(database, "assets/bad.png");
    CHECK(bad && !bad->imported && bad->error[0]);

    // A file copied with its meta gets a GUID of its own.
    int size = 0;
    unsigned char *png = LoadFileData(PROJ "/assets/textures/stone.png", &size);
    put_file(PROJ "/assets/textures/copy.png", png, (size_t)size);
    UnloadFileData(png);
    char *meta = LoadFileText(PROJ "/assets/textures/stone.png.meta");
    CHECK(meta != NULL);
    if (meta) put_text(PROJ "/assets/textures/copy.png.meta", meta);
    UnloadFileText(meta);
    AssetDatabase_Poll(database);
    const AssetInfo *a = AssetDatabase_FindPath(database, "assets/textures/stone.png");
    const AssetInfo *b = AssetDatabase_FindPath(database, "assets/textures/copy.png");
    CHECK(a && b && strcmp(a->guid, b->guid) != 0);
    CHECK(a && strcmp(a->guid, saved[0]) == 0);      // the original keeps its GUID
    remove(PROJ "/assets/bad.png");
    remove(PROJ "/assets/bad.png.meta");
    AssetDatabase_Close(database);
}

TEST(export_packs_assets_and_index) {
    char scene[256];
    snprintf(scene, sizeof scene,
             "{\"format\": 1, \"entities\": [{\"id\": 1, \"components\": {\"Model\": {\"path\": \"guid:%s\"}}}]}", saved[1]);
    put_text(PROJ "/scenes/main.scene", scene);
    Project project;
    CHECK(Project_Open(&project, PROJ));
    ExportOptions opt = ExportOptions_Default();
    opt.copy_program = false;
    CHECK(Export_Project(&project, DIR "/out", NULL, &opt));
    Project_Close(&project);

    Pack *pk = Pack_Open(DIR "/out/Assets.pak");
    CHECK(pk != NULL);
    if (pk) {
        CHECK(Pack_Find(pk, ASSET_INDEX_FILE) >= 0);
        CHECK(Pack_Find(pk, "assets/box.gltf") >= 0);
        CHECK(Pack_Find(pk, "assets/box.bin") >= 0);
        CHECK(Pack_Find(pk, "assets/textures/stone.png") >= 0);
        CHECK(Pack_Find(pk, "assets/box.gltf.meta") < 0);
        CHECK(Pack_Find(pk, ".ebcache/assets.json") < 0);
        Pack_Close(pk);
    }

    // The shipped game reads the index from the pack.
    CHECK(Pack_Mount(DIR "/out/Assets.pak", DIR "/game"));
    AssetDatabase *database = AssetDatabase_Open(DIR "/game");
    CHECK(AssetDatabase_IsRuntime(database));
    CHECK_EQ_INT(AssetDatabase_Count(database), 6);
    char ref[64];
    snprintf(ref, sizeof ref, ASSET_REF_PREFIX "%s", saved[1]);
    const AssetInfo *m = AssetDatabase_FindGuid(database, ref);
    CHECK(m && strcmp(m->path, "assets/box.gltf") == 0 && m->type == ASSET_MODEL);
    AssetDatabase_Close(database);
    CHECK(strcmp(Assets_Resolve(DIR "/game", ref), "assets/box.gltf") == 0);   // opens one itself
    Assets_Shutdown();
    Pack_UnmountAll();
    remove_tree(DIR);
}

#define MODELS DIR "/models"

static const char QUAD_FBX[] =
    "; FBX 7.4.0 project file\n"
    "FBXHeaderExtension:  {\n\tFBXHeaderVersion: 1003\n\tFBXVersion: 7400\n}\n"
    "Objects:  {\n"
    "\tGeometry: 1000, \"Geometry::Quad\", \"Mesh\" {\n"
    "\t\tVertices: *12 {\n\t\t\ta: 0,0,0,1,0,0,1,1,0,0,1,0\n\t\t}\n"
    "\t\tPolygonVertexIndex: *4 {\n\t\t\ta: 0,1,2,-4\n\t\t}\n"
    "\t}\n"
    "\tModel: 2000, \"Model::Quad\", \"Mesh\" {\n\t}\n"
    "}\n"
    "Connections:  {\n\tC: \"OO\",1000,2000\n\tC: \"OO\",2000,0\n}\n";

TEST(imports_obj_and_fbx) {
    remove_tree(MODELS);
    put_text(MODELS "/assets/crate.obj",
             "mtllib crate.mtl\no Crate\nv 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nvt 0 0\nusemtl wood\nf 1/1 2/1 3/1 4/1\nf -4 -3 -2\n");
    put_text(MODELS "/assets/crate.mtl", "newmtl wood\nKd 1 1 1\nmap_Kd textures/wood.png\n");
    Image img = GenImageColor(2, 2, BROWN);
    put_text(MODELS "/assets/textures/.keep", "");
    ExportImage(img, MODELS "/assets/textures/wood.png");
    UnloadImage(img);
    put_text(MODELS "/assets/broken.obj", "v 0 0 0\nf 1 2 3\n");
    put_text(MODELS "/assets/quad.fbx", QUAD_FBX);
    put_text(MODELS "/assets/broken.fbx", "; FBX 7.4.0 project file\nnot really\x01\x02");

    AssetDatabase *database = AssetDatabase_Open(MODELS);
    const AssetInfo *o = AssetDatabase_FindPath(database, "assets/crate.obj");
    CHECK(o && o->type == ASSET_MODEL && o->imported);
    if (o) {
        CHECK_EQ_INT(o->vertices, 4);
        CHECK_EQ_INT(o->triangles, 3);                 // a quad and a triangle
        CHECK_EQ_INT(o->materials, 1);
        CHECK_EQ_INT(o->dep_count, 2);
        CHECK(o->dep_count == 2 && strcmp(o->deps[0], "assets/crate.mtl") == 0 && strcmp(o->deps[1], "assets/textures/wood.png") == 0);
    }
    const AssetInfo *bo = AssetDatabase_FindPath(database, "assets/broken.obj");
    CHECK(bo && !bo->imported && bo->error[0]);
    const AssetInfo *f = AssetDatabase_FindPath(database, "assets/quad.fbx");
    CHECK(f && f->type == ASSET_MODEL && f->imported);
    if (f) { CHECK_EQ_INT(f->meshes, 1); CHECK_EQ_INT(f->vertices, 4); CHECK_EQ_INT(f->triangles, 2); }
    const AssetInfo *bf = AssetDatabase_FindPath(database, "assets/broken.fbx");
    CHECK(bf && !bf->imported && bf->error[0]);

    CHECK(o && o->error[0] == '\0');

    // A model whose material file is missing still imports, and says what is missing; it is
    // not imported again on every poll, only once the file appears.
    put_text(MODELS "/assets/lost.obj", "mtllib lost.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    AssetDatabase_Poll(database);
    const AssetInfo *lost = AssetDatabase_FindPath(database, "assets/lost.obj");
    CHECK(lost && lost->imported && strstr(lost->error, "assets/lost.mtl"));
    int imports = AssetDatabase_ImportCount(database);
    AssetDatabase_Poll(database);
    AssetDatabase_Poll(database);
    CHECK_EQ_INT(AssetDatabase_ImportCount(database), imports);
    put_text(MODELS "/assets/lost.mtl", "newmtl m\n");
    AssetDatabase_Poll(database);
    lost = AssetDatabase_FindPath(database, "assets/lost.obj");
    CHECK(lost && lost->imported && lost->error[0] == '\0');

    // A texture the .mtl names changes: the .obj is imported again.
    int before = AssetDatabase_ImportCount(database);
    img = GenImageColor(4, 4, RED);
    ExportImage(img, MODELS "/assets/textures/wood.png");
    UnloadImage(img);
    AssetDatabase_Poll(database);
    CHECK_EQ_INT(AssetDatabase_ImportCount(database) - before, 2);      // wood.png and crate.obj
    AssetDatabase_Close(database);

    // FBX bounds without a GPU (units become meters).
    ModelCache *c = ModelCache_Create(MODELS, false);
    BoundingBox b = ModelCache_Bounds(c, "assets/quad.fbx");
    CHECK(b.max.x > b.min.x && b.max.y > b.min.y);
    CHECK(fabsf(b.min.z - b.max.z) < 1e-4f);
    ModelCache_Destroy(c);
    remove_tree(MODELS);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    ChangeDirectory(GetApplicationDirectory());       // the same files wherever it is run from
    RUN(imports_every_type);
    RUN(reopening_uses_the_cache);
    RUN(renamed_files_keep_their_guid);
    RUN(poll_sees_changes);
    RUN(export_packs_assets_and_index);
    RUN(imports_obj_and_fbx);
    // Again with worker threads: imports run in parallel and must find the same
    Jobs_Init(3);
    RUN(imports_every_type);
    RUN(reopening_uses_the_cache);
    RUN(renamed_files_keep_their_guid);
    RUN(poll_sees_changes);
    RUN(imports_obj_and_fbx);
    Jobs_Shutdown();
    return TEST_RESULT();
}
