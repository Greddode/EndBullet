// Scenes read in slices (Scene_LoadBegin/Step/End) and the loading screen's state (loading.h).
#include "test.h"
#include "engine/loading.h"
#include "engine/scene.h"
#include "engine/ecs.h"
#include "engine/assets.h"
#include "engine/savefile.h"
#include <stdio.h>

#define FILE_NAME "loading_test.scene"
#define ENTITIES 3000

static void make_scene(void) {
    World *w = World_Create();
    SceneIds ids = Scene_Register(w);
    for (int i = 0; i < ENTITIES; i++) {
        char name[32];
        snprintf(name, sizeof name, "Thing %d", i);
        Entity e = Scene_Create(w, name, ENTITY_NULL);
        CTransform *t = World_Get(w, e, CTransform, ids.transform);
        if (t) t->position.x = (float)i;
    }
    CHECK(Scene_Save(w, FILE_NAME));
    World_Destroy(w);
}

TEST(sliced_load_matches_plain_load) {
    make_scene();
    World *plain = World_Create();
    Scene_Register(plain);
    CHECK(Scene_Load(plain, FILE_NAME));

    World *sliced = World_Create();
    Scene_Register(sliced);
    SceneLoad *l = Scene_LoadBegin(sliced, FILE_NAME);
    CHECK(l != NULL);
    CHECK_NEAR(Scene_LoadProgress(l), 0.0, 0.0001);
    int steps = 0;
    float last = 0;
    bool monotonic = true;
    while (!Scene_LoadStep(l, 0.0)) {          // a zero budget: one entity a step
        float p = Scene_LoadProgress(l);
        if (p < last) monotonic = false;
        last = p;
        steps++;
        CHECK(steps < 100000);
    }
    CHECK(steps > 10);                          // it really was in slices
    CHECK(monotonic);
    CHECK_NEAR(Scene_LoadProgress(l), 1.0, 0.0001);
    CHECK_EQ_INT(Scene_LoadEntities(l), World_EntityCount(plain));
    int roots = 0;
    CHECK(Scene_LoadEnd(l, &roots));
    CHECK_EQ_INT(roots, ENTITIES);
    CHECK_EQ_INT(World_EntityCount(sliced), World_EntityCount(plain));
    World_Destroy(plain);
    World_Destroy(sliced);
}

TEST(end_finishes_what_is_left) {
    World *w = World_Create();
    Scene_Register(w);
    SceneLoad *l = Scene_LoadBegin(w, FILE_NAME);
    Scene_LoadStep(l, 0.0);
    CHECK(Scene_LoadEnd(l, NULL));
    CHECK_EQ_INT(World_EntityCount(w), ENTITIES);
    World_Destroy(w);
}

TEST(cancel_and_missing_file) {
    World *w = World_Create();
    Scene_Register(w);
    SceneLoad *l = Scene_LoadBegin(w, FILE_NAME);
    Scene_LoadStep(l, 0.0);
    Scene_LoadCancel(l);                        // no leak, no crash
    l = Scene_LoadBegin(w, "no_such_file.scene");
    CHECK(Scene_LoadStep(l, -1));               // nothing to read: done at once
    CHECK(!Scene_LoadEnd(l, NULL));
    CHECK(!Scene_Load(w, "no_such_file.scene"));
    World_Destroy(w);
}

TEST(loading_state) {
    Loading_ResetStyle();
    CHECK(!Loading_Active());
    Loading_Begin("Forest");
    CHECK(Loading_Active());
    Loading_Update(0.4f, "Reading");
    Loading_Update(0.2f, "Reading more");       // it never goes back
    CHECK_NEAR(Loading_Progress(), 0.4, 0.0001);
    CHECK(Loading_Detail()[0] == 'R');
    Loading_Update(5.0f, NULL);                 // clamped
    CHECK_NEAR(Loading_Progress(), 1.0, 0.0001);
    Loading_End();
    CHECK(!Loading_Active());
    Loading_Draw(100, 100, 0.016f);             // not active: draws nothing, needs no window
}

TEST(assets_open_on_a_thread) {
    SaveFile_MakeFolder("loading_proj/assets");
    for (int i = 0; i < 40; i++) {
        char path[128];
        snprintf(path, sizeof path, "loading_proj/assets/f%d.txt", i);
        SaveFileText(path, "data");
    }
    AssetDatabase *plain = AssetDatabase_Open("loading_proj");
    CHECK(plain != NULL);
    AssetOpen *o = AssetDatabase_OpenAsync("loading_proj");
    CHECK(o != NULL);
    float f = 0;
    for (int i = 0; i < 100000 && !AssetDatabase_OpenProgress(o, &f); i++) CHECK(f >= 0 && f <= 1);
    AssetDatabase *threaded = AssetDatabase_OpenFinish(o);
    CHECK(threaded != NULL);
    CHECK_EQ_INT(AssetDatabase_Count(threaded), AssetDatabase_Count(plain));
    AssetDatabase_Close(threaded);
    AssetDatabase_Close(plain);
}

int main(void) {
    RUN(assets_open_on_a_thread);
    RUN(sliced_load_matches_plain_load);
    RUN(end_finishes_what_is_left);
    RUN(cancel_and_missing_file);
    RUN(loading_state);
    remove(FILE_NAME);
    return TEST_RESULT();
}
