// Tests for entity deltas (editor/entity_delta.c): structure changes on a scene, undone
// and redone from only the entities they touched.
#include "test.h"
#include "undo/entity_delta.h"
#include "engine/scene.h"
#include <string.h>

static World *w;
static SceneIds ids;
static Entity root, a, b, c;

static void fresh(void) {
    if (w) World_Destroy(w);
    w = World_Create();
    ids = Scene_Register(w);
    root = Scene_Create(w, "Root", ENTITY_NULL);
    a = Scene_Create(w, "A", root);
    b = Scene_Create(w, "B", root);
    c = Scene_Create(w, "C", a);
    for (int i = 0; i < 20; i++) Scene_Create(w, "Other", ENTITY_NULL);   // untouched ones
}

static bool equal(const World *x, const World *y) {
    EntityDelta *d = EntityDelta_Diff(x, y);
    bool eq = d && EntityDelta_IsEmpty(d);
    EntityDelta_Free(d);
    return eq;
}

// Runs a change, checks the delta holds only `touched` entities, and that undo and redo
// give the World before and after it.
static void check_round_trip(void (*change)(void), int touched) {
    World *before = World_Clone(w);
    change();
    World *after = World_Clone(w);
    EntityDelta *d = EntityDelta_Diff(before, w);
    CHECK(d != NULL);
    CHECK_EQ_INT(EntityDelta_Count(d), touched);
    EntityDelta_Apply(w, d, true);
    CHECK(equal(before, w));
    EntityDelta_Apply(w, d, false);
    CHECK(equal(after, w));
    EntityDelta_Apply(w, d, true);
    CHECK(equal(before, w));
    EntityDelta_Free(d);
    World_Destroy(before);
    World_Destroy(after);
}

static void delete_tree(void) { Scene_DestroyTree(w, a); }               // a and c; root's links
static void reparent(void) { Scene_SetParent(w, b, a, ENTITY_NULL, true); }
static void create_two(void) { Scene_Create(w, "New", c); Scene_Create(w, "New2", ENTITY_NULL); }
static void add_remove(void) { World_AddRaw(w, b, ids.camera); World_Remove(w, c, ids.name); }
static void nothing(void) {}

TEST(delete_tree_round_trip) { fresh(); check_round_trip(delete_tree, 4); }   // a, c, root, b (sibling link)
TEST(reparent_round_trip) { fresh(); check_round_trip(reparent, 4); }          // b, a, c (sibling link), root (its last child)
TEST(create_round_trip) { fresh(); check_round_trip(create_two, 4); }      // the two, c, the last top-level one
TEST(components_round_trip) { fresh(); check_round_trip(add_remove, 2); }
TEST(no_change_is_empty) { fresh(); check_round_trip(nothing, 0); }

TEST(handles_survive_delete_undo) {
    fresh();
    World *before = World_Clone(w);
    Scene_DestroyTree(w, a);
    Entity reused = Scene_Create(w, "Reuses a slot", ENTITY_NULL);     // takes a freed slot
    EntityDelta *d = EntityDelta_Diff(before, w);
    EntityDelta_Apply(w, d, true);
    CHECK(World_IsAlive(w, a) && World_IsAlive(w, c));
    CHECK(!World_IsAlive(w, reused));
    CHECK(Scene_Parent(w, c) == a);
    CHECK(strcmp(World_Get(w, a, CName, ids.name)->text, "A") == 0);
    EntityDelta_Apply(w, d, false);
    CHECK(!World_IsAlive(w, a) && World_IsAlive(w, reused));
    EntityDelta_Free(d);
    World_Destroy(before);
}

int main(void) {
    RUN(delete_tree_round_trip);
    RUN(reparent_round_trip);
    RUN(create_round_trip);
    RUN(components_round_trip);
    RUN(no_change_is_empty);
    RUN(handles_survive_delete_undo);
    World_Destroy(w);
    return TEST_RESULT();
}
