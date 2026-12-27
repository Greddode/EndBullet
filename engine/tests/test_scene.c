#include "test.h"
#include "engine/scene.h"
#include "engine/jobs.h"
#include "cJSON.h"
#include <raymath.h>
#include <string.h>

static int child_count(const World *world, Entity entity) {
    int n = 0;
    for (Entity c = entity ? Scene_FirstChild(world, entity) : Scene_FirstRoot(world); c; c = Scene_NextSibling(world, c)) n++;
    return n;
}

TEST(tree_building) {
    World *world = World_Create();
    Entity a = Scene_Create(world, "A", ENTITY_NULL);
    Entity b = Scene_Create(world, "B", ENTITY_NULL);
    Entity c = Scene_Create(world, "C", a);
    Entity d = Scene_Create(world, "D", a);
    CHECK(Scene_FirstRoot(world) == a);
    CHECK(Scene_NextSibling(world, a) == b);
    CHECK_EQ_INT(child_count(world, ENTITY_NULL), 2);
    CHECK_EQ_INT(child_count(world, a), 2);
    CHECK(Scene_FirstChild(world, a) == c && Scene_NextSibling(world, c) == d);
    CHECK(Scene_Parent(world, d) == a);
    CHECK(strcmp(Scene_Name(world, d), "D") == 0);
    Scene_SetName(world, d, "Door");
    CHECK(strcmp(Scene_Name(world, d), "Door") == 0);

    CHECK(Scene_SetParent(world, d, a, c, false));                 // reorder: D before C
    CHECK(Scene_FirstChild(world, a) == d && Scene_NextSibling(world, d) == c);
    CHECK(!Scene_SetParent(world, a, c, ENTITY_NULL, false));      // no cycles
    CHECK(Scene_SetParent(world, c, b, ENTITY_NULL, false));
    CHECK(Scene_IsAncestor(world, b, c) && !Scene_IsAncestor(world, a, c));
    CHECK(Scene_SetParent(world, b, ENTITY_NULL, a, false));       // B becomes the first root
    CHECK(Scene_FirstRoot(world) == b);

    Scene_DestroyTree(world, b);
    CHECK(!World_IsAlive(world, b) && !World_IsAlive(world, c));
    CHECK(Scene_FirstRoot(world) == a);
    CHECK_EQ_INT(World_EntityCount(world), 2);
    World_Destroy(world);
}

TEST(transforms) {
    World *world = World_Create();
    SceneIds ids = Scene_Register(world);
    Entity p = Scene_Create(world, "Parent", ENTITY_NULL);
    Entity c = Scene_Create(world, "Child", p);
    CTransform *pt = World_GetRaw(world, p, ids.transform);
    CHECK_NEAR(pt->scale.x, 1, 0);                             // defaults
    CHECK_NEAR(pt->rotation.w, 1, 0);
    pt->position = (Vector3){ 10, 0, 0 };
    pt->rotation = QuaternionFromAxisAngle((Vector3){ 0, 1, 0 }, PI / 2);
    pt->scale = (Vector3){ 2, 2, 2 };
    ((CTransform *)World_GetRaw(world, c, ids.transform))->position = (Vector3){ 1, 0, 0 };

    Vector3 wp = Scene_WorldPosition(world, c);                    // +x turned 90° about y = -z, scaled 2
    CHECK_NEAR(wp.x, 10, 1e-4); CHECK_NEAR(wp.y, 0, 1e-4); CHECK_NEAR(wp.z, -2, 1e-4);
    Scene_UpdateTransforms(world);
    Matrix m = ((CWorldTransform *)World_GetRaw(world, c, ids.world_transform))->matrix;
    CHECK_NEAR(m.m12, 10, 1e-4); CHECK_NEAR(m.m14, -2, 1e-4);

    // keep_world: moving the child to the root leaves it where it was
    CHECK(Scene_SetParent(world, c, ENTITY_NULL, ENTITY_NULL, true));
    wp = Scene_WorldPosition(world, c);
    CHECK_NEAR(wp.x, 10, 1e-3); CHECK_NEAR(wp.z, -2, 1e-3);
    CTransform *ct = World_GetRaw(world, c, ids.transform);
    CHECK_NEAR(ct->scale.x, 2, 1e-3);

    Scene_SetWorldPosition(world, c, (Vector3){ 1, 2, 3 });
    wp = Scene_WorldPosition(world, c);
    CHECK_NEAR(wp.y, 2, 1e-4);
    World_Destroy(world);
}

typedef struct { Entity target; int value; } Link;
static const FieldInfo link_fields[] = {
    REFLECT_FIELD(Link, target, FIELD_ENTITY),
    REFLECT_FIELD(Link, value, FIELD_I32),
};
static const TypeInfo LinkType = REFLECT_TYPE(Link, link_fields, NULL);

TEST(json_round_trip) {
    World *world = World_Create();
    SceneIds ids = Scene_Register(world);
    ComponentId LINK = World_RegisterComponent(world, &LinkType);
    Entity a = Scene_Create(world, "A", ENTITY_NULL);
    Entity b = Scene_Create(world, "B", a);
    Scene_Create(world, "C", a);
    ((CTransform *)World_GetRaw(world, b, ids.transform))->position = (Vector3){ 1, 2, 3 };
    Link *l = World_Add(world, b, Link, LINK);
    l->target = a; l->value = 7;
    CModel *mdl = World_Add(world, a, CModel, ids.model);
    strcpy(mdl->path, "assets/tree.glb");

    cJSON *json = Scene_ToJSON(world, NULL, 0);
    CHECK(json != NULL);
    World *v = World_Create();
    Scene_Create(v, "Already here", ENTITY_NULL);
    Entity roots[4];
    CHECK_EQ_INT(Scene_FromJSON(v, json, ENTITY_NULL, roots, 4), 1);
    cJSON_Delete(json);

    Entity a2 = roots[0];
    CHECK(strcmp(Scene_Name(v, a2), "A") == 0);
    CHECK_EQ_INT(child_count(v, a2), 2);
    CHECK_EQ_INT(child_count(v, ENTITY_NULL), 2);              // next to what was there
    Entity b2 = Scene_FirstChild(v, a2);
    CHECK(strcmp(Scene_Name(v, b2), "B") == 0);
    CHECK(strcmp(Scene_Name(v, Scene_NextSibling(v, b2)), "C") == 0);
    Vector3 p = Scene_WorldPosition(v, b2);
    CHECK_NEAR(p.z, 3, 1e-5);
    ComponentId link2 = World_FindComponent(v, "Link");        // found through the registry
    CHECK(link2 != COMPONENT_NONE);
    Link *l2 = World_GetRaw(v, b2, link2);
    CHECK(l2 && l2->target == a2 && l2->value == 7);           // reference remapped
    CModel *m2 = World_GetRaw(v, a2, World_FindComponent(v, "Model"));
    CHECK(m2 && strcmp(m2->path, "assets/tree.glb") == 0);
    World_Destroy(v);
    World_Destroy(world);
}

static char *scene_text(const World *world) {
    cJSON *json = Scene_ToJSON(world, NULL, 0);
    char *text = Scene_Text(json);
    cJSON_Delete(json);
    return text;
}

// What git sees: ids stay with their entities, and an edit changes only its own lines
TEST(stable_ids_and_text) {
    World *w = World_Create();
    SceneIds ids = Scene_Register(w);
    ComponentId LINK = World_RegisterComponent(w, &LinkType);
    Entity a = Scene_Create(w, "A", ENTITY_NULL), b = Scene_Create(w, "B", ENTITY_NULL), c = Scene_Create(w, "C", b);
    ((Link *)World_Add(w, c, Link, LINK))->target = b;
    ((CTransform *)World_GetRaw(w, a, ids.transform))->position.x = 0.1f;
    uint32_t ia = Scene_Id(w, a), ib = Scene_Id(w, b), ic = Scene_Id(w, c);
    CHECK(ia && ib && ic && ia != ib && ib != ic && ia != ic);
    char *before = scene_text(w);
    CHECK(strstr(before, "\"position\": [0.1, 0, 0]") != NULL);
    CHECK(before[strlen(before) - 1] == '\n');

    // Loading and saving again gives the same bytes, ids and all
    World *v = World_Create();
    cJSON *json = cJSON_Parse(before);
    CHECK_EQ_INT(Scene_FromJSON(v, json, ENTITY_NULL, NULL, 0), 2);
    char *again = scene_text(v);
    CHECK(strcmp(before, again) == 0);
    cJSON_free(again);

    // Loaded a second time next to itself: the copies get ids of their own, the first keep theirs
    Entity roots[2];
    CHECK_EQ_INT(Scene_FromJSON(v, json, ENTITY_NULL, roots, 2), 2);
    cJSON_Delete(json);
    char *twice = scene_text(v);
    Entity first = Scene_FirstRoot(v);
    CHECK_EQ_INT(Scene_Id(v, first), ia);
    CHECK(Scene_Id(v, roots[0]) != ia && Scene_Id(v, roots[1]) != ib);
    Link *l = World_GetRaw(v, Scene_FirstChild(v, roots[1]), World_FindComponent(v, "Link"));
    CHECK(l && l->target == roots[1]);
    cJSON_free(twice);
    World_Destroy(v);

    // Removing the first entity leaves the others' text as it was
    Scene_DestroyTree(w, a);
    char *after = scene_text(w);
    CHECK_EQ_INT(Scene_Id(w, b), ib);
    CHECK(strstr(before, strstr(after, "\"id\"")) != NULL);
    cJSON_free(after);
    cJSON_free(before);
    World_Destroy(w);
}

// The end of a list is remembered: it has to stay right as entities are removed and moved
TEST(appending_after_removals) {
    World *w = World_Create();
    Entity p = Scene_Create(w, "p", ENTITY_NULL);
    Entity a = Scene_Create(w, "a", p), b = Scene_Create(w, "b", p), c = Scene_Create(w, "c", p);
    Scene_DestroyTree(w, c);
    Entity d = Scene_Create(w, "d", p);
    Scene_SetParent(w, d, ENTITY_NULL, ENTITY_NULL, false);          // to the roots
    Entity e = Scene_Create(w, "e", p), r = Scene_Create(w, "r", ENTITY_NULL);
    CHECK(Scene_FirstChild(w, p) == a && Scene_NextSibling(w, a) == b && Scene_NextSibling(w, b) == e);
    CHECK(!Scene_NextSibling(w, e));
    CHECK(Scene_FirstRoot(w) == p && Scene_NextSibling(w, p) == d && Scene_NextSibling(w, d) == r);
    Scene_DestroyTree(w, r);
    Entity s = Scene_Create(w, "s", ENTITY_NULL);
    CHECK(Scene_NextSibling(w, d) == s && !Scene_NextSibling(w, s));
    World_Destroy(w);
}

// The same matrices with the job threads as without them
// An entity that did not change is skipped, but whatever moved it or what it hangs on still shows
TEST(unchanged_transforms_are_skipped) {
    World *w = World_Create();
    SceneIds ids = Scene_Register(w);
    Entity root = Scene_Create(w, "root", ENTITY_NULL), mid = Scene_Create(w, "mid", root);
    Entity leaf = Scene_Create(w, "leaf", mid), other = Scene_Create(w, "other", ENTITY_NULL);
    ((CTransform *)World_GetRaw(w, mid, ids.transform))->position = (Vector3){ 1, 0, 0 };
    ((CTransform *)World_GetRaw(w, leaf, ids.transform))->position = (Vector3){ 0, 2, 0 };
    Scene_UpdateTransforms(w);
    CHECK_NEAR(Scene_WorldPosition(w, leaf).x, 1, 1e-5);
    ((CTransform *)World_GetRaw(w, root, ids.transform))->position = (Vector3){ 10, 0, 0 };   // moves what is under it
    Scene_UpdateTransforms(w);
    CHECK_NEAR(((CWorldTransform *)World_GetRaw(w, leaf, ids.world_transform))->matrix.m12, 11, 1e-5);
    ((CTransform *)World_GetRaw(w, leaf, ids.transform))->position = (Vector3){ 0, 5, 0 };    // only the leaf
    Scene_UpdateTransforms(w);
    CHECK_NEAR(((CWorldTransform *)World_GetRaw(w, leaf, ids.world_transform))->matrix.m13, 5, 1e-5);
    Scene_SetParent(w, leaf, other, ENTITY_NULL, false);                                       // a new parent, same Transform
    Scene_UpdateTransforms(w);
    CHECK_NEAR(((CWorldTransform *)World_GetRaw(w, leaf, ids.world_transform))->matrix.m12, 0, 1e-5);
    CWorldTransform *wt = World_GetRaw(w, other, ids.world_transform);      // nothing changed: the matrix is left as it is
    wt->matrix.m12 = 99;
    Scene_UpdateTransforms(w);
    CHECK_NEAR(wt->matrix.m12, 99, 1e-5);
    World_Destroy(w);
}

TEST(screen_points_and_box_select) {
    World *w = World_Create();
    SceneIds ids = Scene_Register(w);
    Entity cam = Scene_Create(w, "cam", ENTITY_NULL);
    CCamera *c = World_Add(w, cam, CCamera, ids.camera);
    c->fov = 60; c->main = true;
    ((CTransform *)World_GetRaw(w, cam, ids.transform))->position = (Vector3){ 0, 0, 10 };
    Entity a = Scene_Create(w, "a", ENTITY_NULL), b = Scene_Create(w, "b", ENTITY_NULL);
    World_Add(w, a, CModel, ids.model); World_Add(w, b, CModel, ids.model);
    ((CTransform *)World_GetRaw(w, b, ids.transform))->position = (Vector3){ 4, 0, 0 };
    Scene_UpdateTransforms(w);
    Vector2 s;
    CHECK(Scene_WorldToScreen(w, (Vector3){ 0, 0, 0 }, 800, 600, &s));
    CHECK_NEAR(s.x, 400, 1e-2); CHECK_NEAR(s.y, 300, 1e-2);
    CHECK(!Scene_WorldToScreen(w, (Vector3){ 0, 0, 20 }, 800, 600, &s));   // behind the camera
    Entity got[4];
    CHECK(Scene_EntitiesInRect(w, 800, 600, (Rectangle){ 350, 250, 100, 100 }, NULL, got, 4) == 1 && got[0] == a);
    CHECK(Scene_EntitiesInRect(w, 800, 600, (Rectangle){ 800, 600, -800, -600 }, "Model", got, 4) == 2);
    CHECK(Scene_EntitiesInRect(w, 800, 600, (Rectangle){ 0, 0, 10, 10 }, NULL, got, 4) == 0);
    World_Destroy(w);
}

TEST(transforms_on_threads) {
    World *w = World_Create();
    SceneIds ids = Scene_Register(w);
    enum { N = 6000 };
    static Entity made[N];
    static Matrix serial[N];
    for (int i = 0; i < N; i++) {              // one deep-ish tree under one root, and some loose roots
        Entity parent = i == 0 || i % 97 == 0 ? ENTITY_NULL : made[(i - 1) / 5];
        made[i] = Scene_Create(w, "n", parent);
        CTransform *t = World_GetRaw(w, made[i], ids.transform);
        t->position = (Vector3){ (float)(i % 7), 1, (float)(i % 3) };
        t->rotation = QuaternionFromEuler(0, (float)i * 0.1f, 0);
        t->scale = (Vector3){ 1, 1, 1 };
    }
    Scene_UpdateTransforms(w);
    for (int i = 0; i < N; i++) {
        CWorldTransform *wt = World_GetRaw(w, made[i], ids.world_transform);
        serial[i] = wt->matrix;
        memset(&wt->matrix, 0, sizeof wt->matrix);
        wt->seen_valid = false;                  // as if something else had written the matrices
    }
    Jobs_Init(3);
    Scene_UpdateTransforms(w);
    Jobs_Shutdown();
    int different = 0;
    for (int i = 0; i < N; i++) {
        const CWorldTransform *wt = World_GetRaw(w, made[i], ids.world_transform);
        if (memcmp(&wt->matrix, &serial[i], sizeof serial[i]) != 0) different++;
    }
    CHECK(different == 0);
    World_Destroy(w);
}

int main(void) {
    RUN(appending_after_removals);
    RUN(transforms_on_threads);
    RUN(tree_building);
    RUN(transforms);
    RUN(unchanged_transforms_are_skipped);
    RUN(screen_points_and_box_select);
    RUN(json_round_trip);
    RUN(stable_ids_and_text);
    return TEST_RESULT();
}
