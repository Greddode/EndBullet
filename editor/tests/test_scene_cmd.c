// Tests for scene commands (editor/scene_cmd.c): each structure change undone and redone
// on its own, giving back the same World (same handles, same order, same bytes).
#include "test.h"
#include "undo/scene_cmd.h"
#include "undo/command.h"
#include "undo/entity_record.h"
#include "engine/scene.h"
#include <string.h>

static World *w;
static SceneIds ids;
static Entity root, a, b, c;

static void fresh(void) {
    Command_Clear();
    if (w) World_Destroy(w);
    w = World_Create();
    ids = Scene_Register(w);
    root = Scene_Create(w, "Root", ENTITY_NULL);
    a = Scene_Create(w, "A", root);
    b = Scene_Create(w, "B", root);
    c = Scene_Create(w, "C", a);
    Scene_Create(w, "Other", ENTITY_NULL);
    World_Get(w, a, CTransform, ids.transform)->position = (Vector3){ 1, 2, 3 };
    Scene_UpdateTransforms(w);
}

// Same live entities, each with the same component bytes
static bool equal(const World *x, const World *y) {
    uint32_t nx = World_SlotCount(x), ny = World_SlotCount(y);
    for (uint32_t i = 0; i < (nx > ny ? nx : ny); i++) {
        Entity ex = i < nx ? World_EntityInSlot(x, i) : ENTITY_NULL;
        Entity ey = i < ny ? World_EntityInSlot(y, i) : ENTITY_NULL;
        if (ex != ey) return false;
        if (ex && !EntityRecord_Same(x, y, ex)) return false;
    }
    return true;
}

// The change (already run as one step) undoes to `before` and redoes to what it made
static void check_round_trip(World *before) {
    World *after = World_Clone(w);
    CHECK(Command_Undo());
    CHECK(equal(before, w));
    CHECK(Command_Redo());
    CHECK(equal(after, w));
    CHECK(Command_Undo());
    CHECK(equal(before, w));
    World_Destroy(after);
    World_Destroy(before);
}

TEST(create_round_trip) {
    fresh();
    World *before = World_Clone(w);
    Entity n = Scene_Create(w, "New", a);
    Scene_Create(w, "Its child", n);
    Scene_SetParent(w, n, a, c, false);              // first under a, before c
    CHECK(SceneCmd_Created(&w, n));
    CHECK(strcmp(Command_UndoLabel(), "Create") == 0);
    check_round_trip(before);
    CHECK(!World_IsAlive(w, n));
    CHECK(Command_Redo());
    CHECK(World_IsAlive(w, n) && Scene_FirstChild(w, a) == n && Scene_NextSibling(w, n) == c);
}

TEST(delete_round_trip) {
    fresh();
    World *before = World_Clone(w);
    CHECK(SceneCmd_Delete(&w, a));                    // a and c; b becomes root's first child
    CHECK(!World_IsAlive(w, a) && !World_IsAlive(w, c));
    CHECK(Scene_FirstChild(w, root) == b);
    check_round_trip(before);
    CHECK(Scene_FirstChild(w, root) == a && Scene_NextSibling(w, a) == b && Scene_Parent(w, c) == a);
}

TEST(delete_several_in_one_step) {
    fresh();
    World *before = World_Clone(w);
    Command_Begin("Delete several");
    CHECK(SceneCmd_Delete(&w, b));
    CHECK(SceneCmd_Delete(&w, a));
    Command_End(NULL);
    CHECK_EQ_INT(Command_StepCount(), 1);
    check_round_trip(before);
}

TEST(undo_delete_after_slot_reuse) {
    fresh();
    World *before = World_Clone(w);
    CHECK(SceneCmd_Delete(&w, a));
    Entity n = Scene_Create(w, "Reuses a slot", ENTITY_NULL);
    CHECK(SceneCmd_Created(&w, n));
    CHECK(Command_Undo());                           // the new one goes, freeing the slot
    CHECK(Command_Undo());
    CHECK(equal(before, w));
    World_Destroy(before);
}

TEST(reparent_keeps_world_and_round_trips) {
    fresh();
    World *before = World_Clone(w);
    Vector3 at = Scene_WorldPosition(w, b);
    CHECK(SceneCmd_Reparent(&w, b, a, ENTITY_NULL, true));
    Scene_UpdateTransforms(w);
    CHECK(Scene_Parent(w, b) == a);
    Vector3 now = Scene_WorldPosition(w, b);
    CHECK_NEAR(now.x, at.x, 1e-4); CHECK_NEAR(now.y, at.y, 1e-4); CHECK_NEAR(now.z, at.z, 1e-4);
    check_round_trip(before);
}

TEST(reparent_several_round_trip) {
    fresh();
    World *before = World_Clone(w);
    Command_Begin("Reparent");
    CHECK(SceneCmd_Reparent(&w, a, ENTITY_NULL, ENTITY_NULL, true));
    CHECK(SceneCmd_Reparent(&w, b, ENTITY_NULL, a, true));    // before a
    Command_End(NULL);
    check_round_trip(before);
}

TEST(reparent_refused_or_unchanged_records_nothing) {
    fresh();
    CHECK(!SceneCmd_Reparent(&w, a, c, ENTITY_NULL, true));   // under its own child
    CHECK(!SceneCmd_Reparent(&w, b, root, ENTITY_NULL, true)); // already last under root
    CHECK(!Command_CanUndo());
}

TEST(add_and_remove_component_round_trip) {
    fresh();
    World *before = World_Clone(w);
    CHECK(SceneCmd_AddComponent(&w, b, ids.camera));
    CHECK(World_Has(w, b, ids.camera));
    CHECK(!SceneCmd_AddComponent(&w, b, ids.camera));        // has it already
    check_round_trip(before);

    before = World_Clone(w);
    CHECK(SceneCmd_RemoveComponent(&w, a, ids.transform));
    CHECK(!World_Has(w, a, ids.transform));
    check_round_trip(before);
    CHECK(World_Get(w, a, CTransform, ids.transform)->position.y == 2);
}

TEST(rename_round_trip) {
    fresh();
    World *before = World_Clone(w);
    CHECK(SceneCmd_Rename(&w, a, "Renamed"));
    CHECK(strcmp(Scene_Name(w, a), "Renamed") == 0);
    CHECK(!SceneCmd_Rename(&w, a, "Renamed"));
    CHECK_EQ_INT(Command_StepCount(), 1);
    check_round_trip(before);
}

TEST(mixed_steps_undo_and_redo_in_order) {
    fresh();
    World *start = World_Clone(w);
    Entity n = Scene_Create(w, "New", b);
    SceneCmd_Created(&w, n);
    SceneCmd_Reparent(&w, c, n, ENTITY_NULL, true);
    SceneCmd_AddComponent(&w, n, ids.camera);
    SceneCmd_Rename(&w, n, "Cam");
    SceneCmd_Delete(&w, a);
    SceneCmd_Delete(&w, b);                           // n and c with it
    World *end = World_Clone(w);
    CHECK_EQ_INT(Command_StepCount(), 6);
    while (Command_Undo()) {}
    CHECK(equal(start, w));
    while (Command_Redo()) {}
    CHECK(equal(end, w));
    World_Destroy(start);
    World_Destroy(end);
}

TEST(follows_a_replaced_world) {
    fresh();
    World *before = World_Clone(w);
    CHECK(SceneCmd_Delete(&w, a));
    World *copy = World_Clone(w);                    // as Play mode's Stop does
    World_Destroy(w);
    w = copy;
    CHECK(Command_Undo());
    CHECK(equal(before, w));
    World_Destroy(before);
}

int main(void) {
    RUN(create_round_trip);
    RUN(delete_round_trip);
    RUN(delete_several_in_one_step);
    RUN(undo_delete_after_slot_reuse);
    RUN(reparent_keeps_world_and_round_trips);
    RUN(reparent_several_round_trip);
    RUN(reparent_refused_or_unchanged_records_nothing);
    RUN(add_and_remove_component_round_trip);
    RUN(rename_round_trip);
    RUN(mixed_steps_undo_and_redo_in_order);
    RUN(follows_a_replaced_world);
    Command_Clear();
    World_Destroy(w);
    return TEST_RESULT();
}
