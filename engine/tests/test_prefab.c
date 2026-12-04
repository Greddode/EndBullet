// Prefabs: saving, placing, and merging a changed prefab into instances with overrides.
#include "test.h"
#include "engine/prefab.h"
#include "engine/scene.h"
#include "cJSON.h"
#include <string.h>

static CTransform *tf(World *w, SceneIds ids, Entity e) { return World_GetRaw(w, e, ids.transform); }
static CModel *model(World *w, SceneIds ids, Entity e) { return World_GetRaw(w, e, ids.model); }

TEST(save_place_update) {
    World *w = World_Create();
    SceneIds ids = Scene_Register(w);
    // The source: a root with a Model and two children
    Entity src = Scene_Create(w, "Tree", ENTITY_NULL);
    strcpy(((CModel *)World_AddRaw(w, src, ids.model))->path, "trunk.glb");
    Entity leaf = Scene_Create(w, "Leaves", src);
    tf(w, ids, leaf)->position = (Vector3){ 0, 2, 0 };
    Scene_Create(w, "Roots", src);
    cJSON *old = Prefab_ToJSON(w, src);
    CHECK_EQ_INT(cJSON_GetArraySize(cJSON_GetObjectItem(old, "entities")), 3);

    // Two instances
    Entity a = Prefab_Instantiate(w, old, "tree.prefab", ENTITY_NULL, (Vector3){ 10, 0, 0 });
    Entity b = Prefab_Instantiate(w, old, "tree.prefab", ENTITY_NULL, (Vector3){ 20, 0, 0 });
    CHECK(a && b);
    CHECK_NEAR(tf(w, ids, a)->position.x, 10, 1e-6);
    CHECK(strcmp(((CPrefab *)World_GetRaw(w, a, World_FindComponent(w, "Prefab")))->path, "tree.prefab") == 0);
    CHECK(strcmp(Scene_Name(w, Scene_FirstChild(w, a)), "Leaves") == 0);

    // b overrides its leaves' height and adds a child of its own
    tf(w, ids, Scene_FirstChild(w, b))->position.y = 5;
    Scene_Create(w, "Bird", b);

    // The prefab changes: a new model, leaves moved sideways
    strcpy(model(w, ids, src)->path, "oak.glb");
    tf(w, ids, leaf)->position.x = 1;
    cJSON *nw = Prefab_ToJSON(w, src);
    a = Prefab_Update(w, a, old, nw);
    b = Prefab_Update(w, b, old, nw);

    CHECK(strcmp(model(w, ids, a)->path, "oak.glb") == 0);
    CHECK(strcmp(model(w, ids, b)->path, "oak.glb") == 0);
    CHECK_NEAR(tf(w, ids, a)->position.x, 10, 1e-6);              // the root stays put
    CHECK_NEAR(tf(w, ids, b)->position.x, 20, 1e-6);
    Entity la = Scene_FirstChild(w, a), lb = Scene_FirstChild(w, b);
    CHECK_NEAR(tf(w, ids, la)->position.x, 1, 1e-6);
    CHECK_NEAR(tf(w, ids, la)->position.y, 2, 1e-6);
    CHECK_NEAR(tf(w, ids, lb)->position.x, 1, 1e-6);              // took the new x ...
    CHECK_NEAR(tf(w, ids, lb)->position.y, 5, 1e-6);              // ... and kept its own y
    Entity last = Scene_NextSibling(w, Scene_NextSibling(w, lb));
    CHECK(last && strcmp(Scene_Name(w, last), "Bird") == 0);        // its own child is kept
    CHECK(World_Has(w, b, World_FindComponent(w, "Prefab")));

    // Revert drops the overrides and the extra child
    b = Prefab_Update(w, b, NULL, nw);
    CHECK_NEAR(tf(w, ids, Scene_FirstChild(w, b))->position.y, 2, 1e-6);
    CHECK(!Scene_NextSibling(w, Scene_NextSibling(w, Scene_FirstChild(w, b))));
    CHECK_NEAR(tf(w, ids, b)->position.x, 20, 1e-6);

    cJSON_Delete(old);
    cJSON_Delete(nw);
    World_Destroy(w);
}

int main(void) {
    RUN(save_place_update);
    return TEST_RESULT();
}
