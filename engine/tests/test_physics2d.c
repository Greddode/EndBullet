// 2D physics: stopping, sliding, falling, triggers and rays
#include "test.h"
#include "engine/physics2d.h"
#include "engine/scene.h"
#include "engine/tilemap.h"
#include <math.h>
#include <stdio.h>

#define NEAR(a, b) (fabsf((float)(a) - (float)(b)) < 0.01f)

static World   *w;
static SceneIds ids;

static Entity box(float x, float y, float width, float height) {
    Entity e = Scene_Create(w, "box", ENTITY_NULL);
    ((CTransform *)World_GetRaw(w, e, ids.transform))->position = (Vector3){ x, y, 0 };
    CCollider2D *c = World_AddRaw(w, e, World_FindComponent(w, "Collider2D"));
    c->size = (Vector2){ width, height };
    Scene_UpdateTransforms(w);
    return e;
}

static void fresh(void) {
    TileMaps_Clear();
    Physics2D_Reset();
    w = World_Create();
    ids = Scene_Register(w);
}

TEST(a_mover_stops_at_a_wall_and_slides_along_it) {
    fresh();
    Entity player = box(0, 0, 1, 1);
    box(2, 0, 1, 10);                                        // a wall whose near face is at 1.5
    Vector2 left = Physics2D_MoveAndSlide(w, player, (Vector2){ 100, 3 }, 0.1f);   // fast: no tunnelling
    Scene_UpdateTransforms(w);
    Vector3 p = Scene_WorldPosition(w, player);
    CHECK(NEAR(p.x, 1) && NEAR(p.y, 0.3f));
    CHECK(left.x == 0 && NEAR(left.y, 3));
    World_Destroy(w);
}

typedef struct { int collisions, enters, exits; } Heard;
static void hear(Entity self, Entity other, Physics2DEvent event, void *user) {
    (void)self; (void)other;
    Heard *h = user;
    if (event == PHYSICS2D_COLLISION) h->collisions++;
    else if (event == PHYSICS2D_ENTER) h->enters++;
    else h->exits++;
}

TEST(a_dynamic_body_falls_onto_the_floor_and_reports_once) {
    fresh();
    box(0, -1, 10, 1);
    Entity ball = box(0, 1, 1, 1);
    CCollider2D *c = World_GetRaw(w, ball, World_FindComponent(w, "Collider2D"));
    c->shape = COLLIDER2D_CIRCLE;
    World_AddRaw(w, ball, World_FindComponent(w, "Body2D"));
    Heard h = { 0 };
    for (int i = 0; i < 120; i++) { Physics2D_Step(w, 1.0f / 60, hear, &h); Scene_UpdateTransforms(w); }
    CHECK(NEAR(Scene_WorldPosition(w, ball).y, 0));
    CHECK(Physics2D_OnFloor(w, ball) && h.collisions == 2);  // once to each side
    World_Destroy(w);
}

TEST(a_trigger_reports_entering_and_leaving) {
    fresh();
    Entity zone = box(5, 0, 2, 2), player = box(0, 0, 1, 1);
    ((CCollider2D *)World_GetRaw(w, zone, World_FindComponent(w, "Collider2D")))->is_trigger = true;
    CBody2D *b = World_AddRaw(w, player, World_FindComponent(w, "Body2D"));
    b->type = BODY2D_KINEMATIC;
    b->velocity = (Vector2){ 10, 0 };
    Heard h = { 0 };
    for (int i = 0; i < 60; i++) { Physics2D_Step(w, 1.0f / 60, hear, &h); Scene_UpdateTransforms(w); }
    CHECK(h.enters == 2 && h.exits == 2 && h.collisions == 0);
    World_Destroy(w);
}

TEST(solid_tiles_stop_things_and_rays) {
    fresh();
    static TileSet set;
    set = (TileSet){ .texture = "t.png", .columns = 2, .rows = 1 };
    TileSet_SetSolid(&set, 1, true);
    CHECK(TileSet_Save(&set, "test_physics2d.tileset"));
    Entity ground = Scene_Create(w, "ground", ENTITY_NULL);
    CTileMap *m = World_AddRaw(w, ground, World_FindComponent(w, "TileMap"));
    snprintf(m->tileset, sizeof m->tileset, "test_physics2d.tileset");
    snprintf(m->map, sizeof m->map, "test_physics2d_none.tilemap");
    TileMap_Fill(w, ground, -5, -2, 10, 1, 1);               // a floor whose top is at -1
    Scene_UpdateTransforms(w);
    Entity player = box(0, 1, 1, 1);
    Physics2D_MoveAndSlide(w, player, (Vector2){ 7, -30 }, 0.2f);
    Scene_UpdateTransforms(w);
    CHECK(NEAR(Scene_WorldPosition(w, player).y, -0.5f) && NEAR(Scene_WorldPosition(w, player).x, 1.4f));   // no snag between tiles
    Vector2 point = Physics2D_RaycastPoint(w, (Vector2){ -3, 3 }, (Vector2){ -3, -5 });
    CHECK(NEAR(point.y, -1));
    CHECK(Physics2D_Raycast(w, (Vector2){ -3, 1 }, (Vector2){ 3, -0.5f }) == player);
    CHECK(Physics2D_OverlapCircle(w, (Vector2){ -3, -1.2f }, 0.3f) == ground);
    CHECK(Physics2D_OverlapBox(w, (Vector2){ 0, 8 }, (Vector2){ 1, 1 }) == ENTITY_NULL);
    World_Destroy(w);
    TileMaps_Clear();
    remove("test_physics2d.tileset");
}

int main(void) {
    RUN(a_mover_stops_at_a_wall_and_slides_along_it);
    RUN(a_dynamic_body_falls_onto_the_floor_and_reports_once);
    RUN(a_trigger_reports_entering_and_leaving);
    RUN(solid_tiles_stop_things_and_rays);
    return TEST_RESULT();
}
