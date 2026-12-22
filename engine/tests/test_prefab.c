// Prefabs: saving, placing, and merging a changed prefab into instances with overrides.
#include "test.h"
#include "engine/prefab.h"
#include "engine/scene.h"
#include "cJSON.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

static CTransform *tf(World *world, SceneIds ids, Entity entity) { return World_GetRaw(world, entity, ids.transform); }
static CModel *model(World *world, SceneIds ids, Entity entity) { return World_GetRaw(world, entity, ids.model); }

TEST(save_place_update) {
    World *world = World_Create();
    SceneIds ids = Scene_Register(world);
    // The source: a root with a Model and two children
    Entity src = Scene_Create(world, "Tree", ENTITY_NULL);
    strcpy(((CModel *)World_AddRaw(world, src, ids.model))->path, "trunk.glb");
    Entity leaf = Scene_Create(world, "Leaves", src);
    tf(world, ids, leaf)->position = (Vector3){ 0, 2, 0 };
    Scene_Create(world, "Roots", src);
    cJSON *old = Prefab_ToJSON(world, src);
    CHECK_EQ_INT(cJSON_GetArraySize(cJSON_GetObjectItem(old, "entities")), 3);

    // Two instances
    Entity a = Prefab_Instantiate(world, old, "tree.prefab", ENTITY_NULL, (Vector3){ 10, 0, 0 });
    Entity b = Prefab_Instantiate(world, old, "tree.prefab", ENTITY_NULL, (Vector3){ 20, 0, 0 });
    CHECK(a && b);
    CHECK_NEAR(tf(world, ids, a)->position.x, 10, 1e-6);
    CHECK(strcmp(((CPrefab *)World_GetRaw(world, a, World_FindComponent(world, "Prefab")))->path, "tree.prefab") == 0);
    CHECK(strcmp(Scene_Name(world, Scene_FirstChild(world, a)), "Leaves") == 0);

    // b overrides its leaves' height and adds a child of its own
    tf(world, ids, Scene_FirstChild(world, b))->position.y = 5;
    Scene_Create(world, "Bird", b);

    // The prefab changes: a new model, leaves moved sideways
    strcpy(model(world, ids, src)->path, "oak.glb");
    tf(world, ids, leaf)->position.x = 1;
    cJSON *nw = Prefab_ToJSON(world, src);
    a = Prefab_Update(world, a, old, nw);
    b = Prefab_Update(world, b, old, nw);

    CHECK(strcmp(model(world, ids, a)->path, "oak.glb") == 0);
    CHECK(strcmp(model(world, ids, b)->path, "oak.glb") == 0);
    CHECK_NEAR(tf(world, ids, a)->position.x, 10, 1e-6);              // the root stays put
    CHECK_NEAR(tf(world, ids, b)->position.x, 20, 1e-6);
    Entity la = Scene_FirstChild(world, a), lb = Scene_FirstChild(world, b);
    CHECK_NEAR(tf(world, ids, la)->position.x, 1, 1e-6);
    CHECK_NEAR(tf(world, ids, la)->position.y, 2, 1e-6);
    CHECK_NEAR(tf(world, ids, lb)->position.x, 1, 1e-6);              // took the new x ...
    CHECK_NEAR(tf(world, ids, lb)->position.y, 5, 1e-6);              // ... and kept its own y
    Entity last = Scene_NextSibling(world, Scene_NextSibling(world, lb));
    CHECK(last && strcmp(Scene_Name(world, last), "Bird") == 0);        // its own child is kept
    CHECK(World_Has(world, b, World_FindComponent(world, "Prefab")));

    // Revert drops the overrides and the extra child
    b = Prefab_Update(world, b, NULL, nw);
    CHECK_NEAR(tf(world, ids, Scene_FirstChild(world, b))->position.y, 2, 1e-6);
    CHECK(!Scene_NextSibling(world, Scene_NextSibling(world, Scene_FirstChild(world, b))));
    CHECK_NEAR(tf(world, ids, b)->position.x, 20, 1e-6);

    cJSON_Delete(old);
    cJSON_Delete(nw);
    World_Destroy(world);
}

typedef struct { Entity target; } Aim;
static const FieldInfo aim_fields[] = { REFLECT_FIELD(Aim, target, FIELD_ENTITY) };
static const TypeInfo AimType = REFLECT_TYPE(Aim, aim_fields, NULL);

TEST(ids_stay_through_updates) {
    World *world = World_Create();
    Scene_Register(world);
    ComponentId AIM = World_RegisterComponent(world, &AimType);
    Entity src = Scene_Create(world, "Turret", ENTITY_NULL), gun = Scene_Create(world, "Gun", src);
    ((Aim *)World_Add(world, src, Aim, AIM))->target = gun;
    cJSON *old = Prefab_ToJSON(world, src);

    Entity a = Prefab_Instantiate(world, old, "t.prefab", ENTITY_NULL, (Vector3){ 0 });
    CHECK(Scene_Id(world, a) != Scene_Id(world, src));                       // an instance has its own
    Entity own = Scene_Create(world, "Flag", a);
    ((Aim *)World_Add(world, own, Aim, AIM))->target = a;
    uint32_t root = Scene_Id(world, a), child = Scene_Id(world, Scene_FirstChild(world, a)), flag = Scene_Id(world, own);

    Scene_Create(world, "Sight", src);                                        // the prefab grows
    cJSON *nw = Prefab_ToJSON(world, src);
    a = Prefab_Update(world, a, old, nw);
    Entity g = Scene_FirstChild(world, a), sight = Scene_NextSibling(world, g), f = Scene_NextSibling(world, sight);
    CHECK_EQ_INT(Scene_Id(world, a), root);
    CHECK_EQ_INT(Scene_Id(world, g), child);
    CHECK(strcmp(Scene_Name(world, f), "Flag") == 0);
    CHECK_EQ_INT(Scene_Id(world, f), flag);
    CHECK(Scene_Id(world, sight) && Scene_Id(world, sight) != flag);
    CHECK(strcmp(Scene_Name(world, sight), "Sight") == 0);
    CHECK(((Aim *)World_GetRaw(world, a, AIM))->target == g);                  // references follow
    CHECK(((Aim *)World_GetRaw(world, f, AIM))->target == a);

    // Writing the prefab from an instance keeps the file's ids
    cJSON *from_a = Prefab_ToJSON(world, a);
    Prefab_KeepIds(from_a, nw);
    cJSON *kept = cJSON_GetArrayItem(cJSON_GetObjectItem(from_a, "entities"), 0);
    cJSON *was = cJSON_GetArrayItem(cJSON_GetObjectItem(nw, "entities"), 0);
    CHECK(cJSON_Compare(cJSON_GetObjectItem(kept, "id"), cJSON_GetObjectItem(was, "id"), true));
    Entity b = Prefab_Instantiate(world, from_a, "t.prefab", ENTITY_NULL, (Vector3){ 0 });
    CHECK(((Aim *)World_GetRaw(world, b, AIM))->target == Scene_FirstChild(world, b));

    cJSON_Delete(from_a);
    cJSON_Delete(old);
    cJSON_Delete(nw);
    World_Destroy(world);
}

TEST(variants_follow_the_base_and_keep_their_overrides) {
    World *world = World_Create();
    SceneIds ids = Scene_Register(world);
    // The base: a lamp with a Model and a child "Bulb"
    Entity src = Scene_Create(world, "Lamp", ENTITY_NULL);
    strcpy(((CModel *)World_AddRaw(world, src, ids.model))->path, "lamp.glb");
    Entity bulb = Scene_Create(world, "Bulb", src);
    tf(world, ids, bulb)->position = (Vector3){ 0, 2, 0 };
    cJSON *base = Prefab_ToJSON(world, src);

    // A variant: tinted differently, the bulb higher, and an extra child
    Entity inst = Prefab_Instantiate(world, base, "lamp.prefab", ENTITY_NULL, (Vector3){ 0 });
    tf(world, ids, Scene_FirstChild(world, inst))->position.y = 3;
    Scene_Create(world, "Shade", inst);
    cJSON *flat = Prefab_ToJSON(world, inst);
    cJSON *variant = Prefab_MakeVariant(flat, "lamp.prefab", base);
    CHECK(variant && strcmp(Prefab_VariantOf(variant), "lamp.prefab") == 0);
    CHECK(Prefab_VariantOf(base) == NULL);

    // Written to disk next to its base, loaded through Prefab_Load: the base changes, the variant follows
    const char *dir = "test_prefab_variants";
    MakeDirectory(dir);
    char text[64];
    snprintf(text, sizeof text, "%s", dir);
    cJSON_ReplaceItemInObject(base, "format", cJSON_CreateNumber(1));
    char *btxt = cJSON_Print(base), *vtxt = cJSON_Print(variant);
    CHECK(SaveFileText("test_prefab_variants/lamp.prefab", btxt));
    CHECK(SaveFileText("test_prefab_variants/lamp_red.prefab", vtxt));
    cJSON_free(btxt); cJSON_free(vtxt);
    cJSON *v1 = Prefab_Load(dir, "lamp_red.prefab");
    CHECK(v1 && !Prefab_VariantOf(v1));                           // resolved: flat
    CHECK_EQ_INT(cJSON_GetArraySize(cJSON_GetObjectItem(v1, "entities")), 3);

    strcpy(model(world, ids, src)->path, "lamp2.glb");                // the base gets a new model and a lower bulb x
    tf(world, ids, bulb)->position.x = 1;
    cJSON *nb = Prefab_ToJSON(world, src);
    btxt = cJSON_Print(nb);
    CHECK(SaveFileText("test_prefab_variants/lamp.prefab", btxt));
    cJSON_free(btxt);
    Entity v = Prefab_Spawn(world, dir, "lamp_red.prefab", ENTITY_NULL, (Vector3){ 5, 0, 0 });
    CHECK(v != ENTITY_NULL);
    CHECK(strcmp(model(world, ids, v)->path, "lamp2.glb") == 0);      // followed the base
    Entity vb = Scene_FirstChild(world, v);
    CHECK_NEAR(tf(world, ids, vb)->position.x, 1, 1e-6);              // followed
    CHECK_NEAR(tf(world, ids, vb)->position.y, 3, 1e-6);              // kept its override
    CHECK(strcmp(Scene_Name(world, Scene_NextSibling(world, vb)), "Shade") == 0);   // kept its extra child

    // A variant of a variant, then a base that has gone: it loads as it was saved
    cJSON *rflat = Prefab_ToJSON(world, v);
    tf(world, ids, Scene_FirstChild(world, v))->position.z = 7;
    cJSON *rr = Prefab_MakeVariant(Prefab_ToJSON(world, v), "lamp_red.prefab", rflat);
    char *rtxt = cJSON_Print(rr);
    CHECK(SaveFileText("test_prefab_variants/lamp_red2.prefab", rtxt));
    cJSON_free(rtxt);
    Entity v2 = Prefab_Spawn(world, dir, "lamp_red2.prefab", ENTITY_NULL, (Vector3){ 0 });
    CHECK_NEAR(tf(world, ids, Scene_FirstChild(world, v2))->position.z, 7, 1e-6);
    CHECK_NEAR(tf(world, ids, Scene_FirstChild(world, v2))->position.y, 3, 1e-6);
    remove("test_prefab_variants/lamp.prefab");
    remove("test_prefab_variants/lamp_red.prefab");
    cJSON *orphan = Prefab_Load(dir, "lamp_red2.prefab");         // its base chain is gone: loads as saved
    CHECK(orphan != NULL);
    cJSON_Delete(orphan);
    remove("test_prefab_variants/lamp_red2.prefab");
    remove(dir);
    cJSON_Delete(base); cJSON_Delete(nb); cJSON_Delete(flat); cJSON_Delete(variant); cJSON_Delete(v1);
    cJSON_Delete(rflat); cJSON_Delete(rr);
    World_Destroy(world);
}

int main(void) {
    RUN(save_place_update);
    RUN(ids_stay_through_updates);
    RUN(variants_follow_the_base_and_keep_their_overrides);
    return TEST_RESULT();
}
