// Navigation in tiles: paths across neighbouring meshes, and one mesh per world cell. No window.
#include "test.h"
#include "test_files.h"
#include "engine/navmesh.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include "engine/worldcells.h"
#include <math.h>
#include <stdio.h>

#define ROOT "/tmp/eb_navtiles_test"

typedef struct { World *w; PhysicsWorld *p; PhysicsIds ids; } Rig;

static Entity add_box(Rig *r, Vector3 pos, Vector3 half) {
    Entity entity = Scene_Create(r->w, "box", ENTITY_NULL);
    CTransform *t = World_GetRaw(r->w, entity, World_FindComponent(r->w, "Transform"));
    t->position = pos;
    CCollider *c = World_AddRaw(r->w, entity, r->ids.collider);
    *c = (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = half, .layer = 1, .mask = PHYS_LAYER_ALL };
    return entity;
}

// A floor 40 m on x and 20 m on z (x -20..20, z 0..20), top at y = 0, and optionally a wall on x = 0 with a gap for z > 15
static Rig make(bool wall) {
    Rig r = { .w = World_Create() };
    r.p = Physics_Create(r.w);
    r.ids = Physics_Register(r.w);
    Scene_Register(r.w);
    add_box(&r, (Vector3){ 0, -0.5f, 10 }, (Vector3){ 20, 0.5f, 10 });
    if (wall) add_box(&r, (Vector3){ 0, 1, 7.5f }, (Vector3){ 0.3f, 1, 7.5f });
    Scene_UpdateTransforms(r.w);
    Physics_Sync(r.p);
    return r;
}

static NavigationMesh *bake_tile(Rig *r, float x0, float x1) {
    NavigationBakeSettings s = NavBakeSettings_Default();
    s.min = (Vector3){ x0, -2, 0 };
    s.max = (Vector3){ x1, 5, 20 };
    return NavigationMesh_Bake(r->p, &s);
}

static void free_rig(Rig *r) { Physics_Destroy(r->p); World_Destroy(r->w); }

TEST(a_path_goes_from_tile_to_tile) {
    Rig r = make(false);
    NavigationMesh *left = bake_tile(&r, -20, 0), *right = bake_tile(&r, 0, 20);
    CHECK(left && right);
    NavTiles_Add(left);
    CHECK(Navigation_Ready());
    Vector3 pts[64];
    CHECK_EQ_INT(Navigation_FindPath((Vector3){ -15, 0, 10 }, (Vector3){ 15, 0, 10 }, false, pts, 64, NULL), 0);   // the other tile is not there yet
    NavTiles_Add(right);
    CHECK_EQ_INT(NavTiles_Count(), 2);
    int searched = 0;
    int n = Navigation_FindPath((Vector3){ -15, 0, 10 }, (Vector3){ 15, 0, 6 }, false, pts, 64, &searched);
    CHECK(n >= 3);
    CHECK_NEAR(pts[0].x, -15, 0.5);
    CHECK_NEAR(pts[n - 1].x, 15, 0.5);
    CHECK_NEAR(pts[n - 1].z, 6, 0.5);
    CHECK(searched > 0);
    float len = 0;
    for (int i = 1; i < n; i++) len += hypotf(pts[i].x - pts[i - 1].x, pts[i].z - pts[i - 1].z);
    CHECK(len < 30 * 1.15f);                                       // straight is 30 m: the tile crossing costs little
    CHECK(Navigation_WalkableLine((Vector3){ -15, 0, 10 }, (Vector3){ -5, 0, 12 }));
    CHECK(!Navigation_WalkableLine((Vector3){ -15, 0, 10 }, (Vector3){ 15, 0, 10 }));     // a line stays inside one tile
    Vector3 q;
    CHECK(Navigation_NearestPoint((Vector3){ 12, 1, 10 }, 0, &q) && fabsf(q.x - 12) < 1);
    // Taking a tile away: a target there cannot be reached, unless the walk may end short
    NavTiles_Remove(right);
    CHECK_EQ_INT(NavTiles_Count(), 1);
    CHECK_EQ_INT(Navigation_FindPath((Vector3){ -15, 0, 10 }, (Vector3){ 15, 0, 10 }, false, pts, 64, NULL), 0);
    n = Navigation_FindPath((Vector3){ -15, 0, 10 }, (Vector3){ 15, 0, 10 }, true, pts, 64, NULL);
    CHECK(n >= 2 && pts[n - 1].x > -3 && pts[n - 1].x < 0.5f);
    NavTiles_Clear();
    CHECK(!Navigation_Ready());
    free_rig(&r);
}

TEST(a_path_uses_the_gap_in_a_wall_between_tiles) {
    Rig r = make(true);
    NavTiles_Add(bake_tile(&r, -20, 0));
    NavTiles_Add(bake_tile(&r, 0, 20));
    Vector3 pts[64];
    int n = Navigation_FindPath((Vector3){ -10, 0, 3 }, (Vector3){ 10, 0, 3 }, false, pts, 64, NULL);
    CHECK(n >= 3);
    bool through_gap = false;
    for (int i = 0; i < n; i++) if (fabsf(pts[i].x) < 1.0f && pts[i].z > 14.5f) through_gap = true;
    CHECK(through_gap);
    NavTiles_Clear();
    free_rig(&r);
}

TEST(an_agent_walks_across_tiles) {
    Rig r = make(true);
    NavTiles_Add(bake_tile(&r, -20, 0));
    NavTiles_Add(bake_tile(&r, 0, 20));
    Entity a = Scene_Create(r.w, "agent", ENTITY_NULL);
    CTransform *t = World_GetRaw(r.w, a, World_FindComponent(r.w, "Transform"));
    t->position = (Vector3){ -15, 0, 3 };
    CNavAgent *na = World_AddRaw(r.w, a, World_FindComponent(r.w, "NavAgent"));
    Reflect_SetDefaults(&CNavAgentType, na);
    CHECK(Navigation_SetTarget(r.w, a, (Vector3){ 15, 0, 3 }));
    for (int i = 0; i < 1500 && Navigation_State(r.w, a) != NAV_ARRIVED; i++) {
        Navigation_Update(r.w, 1.0f / 30, NULL);
        Scene_UpdateTransforms(r.w);
    }
    CHECK_EQ_INT(Navigation_State(r.w, a), NAV_ARRIVED);
    t = World_GetRaw(r.w, a, World_FindComponent(r.w, "Transform"));
    CHECK_NEAR(t->position.x, 15, 0.6);
    NavTiles_Clear();
    free_rig(&r);
}

TEST(each_world_cell_gets_its_own_mesh_and_agents_cross) {
    remove_tree(ROOT);
    SaveFile_MakeFolder(ROOT "/w");
    Rig r = make(false);
    Entity player = Scene_Create(r.w, "Player", ENTITY_NULL);
    ((CTransform *)World_GetRaw(r.w, player, World_FindComponent(r.w, "Transform")))->position = (Vector3){ -10, 0, 10 };
    Entity ce = Scene_Create(r.w, "Cells", ENTITY_NULL);
    CWorldCells *c = World_AddRaw(r.w, ce, World_FindComponent(r.w, "WorldCells"));
    Reflect_SetDefaults(&CWorldCellsType, c);
    snprintf(c->folder, sizeof c->folder, "w");
    c->cell_size = 20;
    snprintf(c->follow, sizeof c->follow, "Player");
    WorldCells_Reset();
    WorldCells_SetRoot(ROOT);
    WorldCells_LoadNow(r.w);
    CHECK_EQ_INT(NavTiles_Count(), 0);                               // nothing baked yet
    CHECK_EQ_INT(WorldCells_BakeNav(r.w, r.p, false), 2);            // the two cells that have floor
    CHECK_EQ_INT(NavTiles_Count(), 2);
    CHECK(FileExists(ROOT "/w/c-1_0.navmesh") && FileExists(ROOT "/w/c0_0.navmesh"));
    Vector3 pts[64];
    CHECK(Navigation_FindPath((Vector3){ -15, 0, 10 }, (Vector3){ 15, 0, 10 }, false, pts, 64, NULL) >= 2);
    CHECK_EQ_INT(WorldCells_BakeNav(r.w, r.p, false), 0);            // already there
    // A fresh game: the meshes load with their cells, and go with them
    WorldCells_Reset();
    NavTiles_Clear();
    WorldCells_LoadNow(r.w);
    CHECK_EQ_INT(NavTiles_Count(), 2);
    ((CTransform *)World_GetRaw(r.w, player, World_FindComponent(r.w, "Transform")))->position = (Vector3){ 500, 0, 500 };
    for (int i = 0; i < 200; i++) { Scene_UpdateTransforms(r.w); WorldCells_Update(r.w, ROOT, 0.016f); }
    CHECK_EQ_INT(NavTiles_Count(), 0);
    WorldCells_Reset();
    NavTiles_Clear();
    free_rig(&r);
    remove_tree(ROOT);
}

int main(void) {
    RUN(a_path_goes_from_tile_to_tile);
    RUN(a_path_uses_the_gap_in_a_wall_between_tiles);
    RUN(an_agent_walks_across_tiles);
    RUN(each_world_cell_gets_its_own_mesh_and_agents_cross);
    return TEST_RESULT();
}
