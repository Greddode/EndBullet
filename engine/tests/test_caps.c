// Things that used to stop at a fixed number: more than the old limit must work now.
// Navigation tiles (was 64), container children (256), trigger volumes (128) and what is inside
// one (32), Physics.overlap results (256) and touch pairs (1024).
#include "test.h"
#include "engine/game_runtime.h"
#include "engine/gui.h"
#include "engine/navmesh.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include "engine/vfs.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

static void frames(GameHost *h, int n) {
    for (int i = 0; i < n; i++) { GameRuntime_PreUpdate(h, 1.0f / 60); GameRuntime_PostUpdate(h, 1.0f / 60); }
}

static double run_num(GameHost *h, const char *code) {
    double r = 0;
    CHECK(ScriptVM_RunString(h->scripts, code, "q"));
    CHECK(ScriptVM_Call(h->scripts, "q", ">n", &r));
    return r;
}

TEST(a_container_holds_more_than_256_children) {
    World *world = World_Create();
    Entity canvas = Gui_CreateCanvas(world, "UI", ENTITY_NULL);
    Entity column = Gui_Create(world, GUI_KIND_COLUMN, "List", canvas);
    enum { N = 600 };
    Entity kids[N];
    for (int i = 0; i < N; i++) {
        kids[i] = Gui_Create(world, GUI_KIND_PANEL, "Row", column);
        ((CControl *)World_GetRaw(world, kids[i], World_FindComponent(world, "Control")))->min_size = (Vector2){ 10, 10 };
    }
    Gui_Layout(world, 1280, 720);
    CHECK(Gui_Rect(world, kids[N - 1]).y >= 10.0f * (N - 1));            // the last one is placed after 599 others
    CHECK(Gui_MinSize(world, column).y >= 10.0f * N);
    Entity grid = Gui_Create(world, GUI_KIND_GRID, "Grid", canvas);
    ((CContainer *)World_GetRaw(world, grid, World_FindComponent(world, "Container")))->columns = 100;   // wider than 64 columns
    Entity cells[300];
    for (int i = 0; i < 300; i++) {
        cells[i] = Gui_Create(world, GUI_KIND_PANEL, "Cell", grid);
        ((CControl *)World_GetRaw(world, cells[i], World_FindComponent(world, "Control")))->min_size = (Vector2){ 5, 5 };
    }
    Gui_Layout(world, 1280, 720);
    CHECK(Gui_Rect(world, cells[99]).x > Gui_Rect(world, cells[98]).x);     // the 100th column is there
    CHECK(Gui_Rect(world, cells[299]).y > Gui_Rect(world, cells[0]).y);     // three rows
    World_Destroy(world);
}

// 100 neighbouring tiles in a row, 10 m each: the old limit was 64
TEST(navigation_reaches_across_100_tiles) {
    World *w = World_Create();
    PhysicsWorld *p = Physics_Create(w);
    PhysicsIds ids = Physics_Register(w);
    Scene_Register(w);
    Entity floor = Scene_Create(w, "floor", ENTITY_NULL);
    CTransform *t = World_GetRaw(w, floor, World_FindComponent(w, "Transform"));
    t->position = (Vector3){ 500, -0.5f, 5 };
    *(CCollider *)World_AddRaw(w, floor, ids.collider) =
        (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = { 500, 0.5f, 5 }, .layer = 1, .mask = PHYS_LAYER_ALL };
    Scene_UpdateTransforms(w);
    Physics_Sync(p);
    int added = 0;
    for (int i = 0; i < 100; i++) {
        NavigationBakeSettings s = NavBakeSettings_Default();
        s.min = (Vector3){ i * 10.0f, -2, 0 };
        s.max = (Vector3){ i * 10.0f + 10, 5, 10 };
        NavigationMesh *m = NavigationMesh_Bake(p, &s);
        if (m && NavTiles_Add(m)) added++;
    }
    CHECK_EQ_INT(added, 100);
    CHECK_EQ_INT(NavTiles_Count(), 100);
    static Vector3 pts[4096];
    int n = Navigation_FindPath((Vector3){ 2, 0, 5 }, (Vector3){ 997, 0, 5 }, false, pts, 4096, NULL);
    CHECK(n >= 2);
    if (n >= 2) CHECK_NEAR(pts[n - 1].x, 997, 1.0);
    NavTiles_Clear();
    Physics_Destroy(p);
    World_Destroy(w);
}

static GameHost start_game(World **world, Project *pr, PhysicsIds *pids) {
    *world = World_Create();
    Scene_Register(*world);
    *pids = Physics_Register(*world);
    Script_Register(*world);
    GameHost h = { .api_version = GAME_API_VERSION, .project = pr, .world = *world };
    GameRuntime_Start(&h, NULL);
    return h;
}

// 200 trigger volumes (the old limit was 128), 40 bodies in each (the old limit was 32)
TEST(many_triggers_with_many_inside) {
    World *world;
    Project pr = { 0 };
    PhysicsIds pids;
    GameHost h = start_game(&world, &pr, &pids);
    enum { ZONES = 200, IN_EACH = 40 };
    for (int z = 0; z < ZONES; z++) {
        Entity zone = Scene_Create(world, "zone", ENTITY_NULL);
        Scene_SetWorldPosition(world, zone, (Vector3){ z * 10.0f, 0, 0 });
        *(CCollider *)World_AddRaw(world, zone, pids.collider) = (CCollider){
            .shape = PHYS_SHAPE_BOX, .half_extents = { 4, 1, 4 }, .is_trigger = true, .layer = 1, .mask = PHYS_LAYER_ALL };
        for (int i = 0; i < IN_EACH; i++) {
            Entity e = Scene_Create(world, "in", ENTITY_NULL);
            Scene_SetWorldPosition(world, e, (Vector3){ z * 10.0f - 3.5f + 0.18f * (float)i, 0, 0 });
            *(CCollider *)World_AddRaw(world, e, pids.collider) = (CCollider){
                .shape = PHYS_SHAPE_SPHERE, .radius = 0.05f, .layer = 1, .mask = PHYS_LAYER_ALL };
        }
    }
    CHECK(ScriptVM_RunString(h.scripts, "entered = 0; Events.on('trigger.enter', function() entered = entered + 1 end)", "setup"));
    frames(&h, 3);
    CHECK_NEAR(run_num(&h, "function q() return entered end"), ZONES * IN_EACH, 0);
    frames(&h, 3);
    CHECK_NEAR(run_num(&h, "function q() return entered end"), ZONES * IN_EACH, 0);       // nobody enters twice
    // and one overlap query that finds more than 256
    CHECK(run_num(&h, "function q() return #Physics.overlap({ type = 'box', half = vector3(3000, 5, 5), center = vector3(1000, 0, 0) }) end") >= ZONES * IN_EACH);
    GameRuntime_Stop(&h);
    World_Destroy(world);
}

int main(void) {
    RUN(a_container_holds_more_than_256_children);
    RUN(navigation_reaches_across_100_tiles);
    RUN(many_triggers_with_many_inside);
    return TEST_RESULT();
}
