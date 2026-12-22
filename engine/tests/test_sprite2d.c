// Sprites and the 2D camera: the parts that need no window
#include "test.h"
#include "engine/scene.h"
#include "engine/sprite2d.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NEAR(a, b) (fabsf((float)(a) - (float)(b)) < 0.001f)

static CSprite sprite(void) {
    CSprite s;
    Reflect_SetDefaults(&CSpriteType, &s);
    return s;
}

TEST(a_sprite_is_its_picture_divided_by_pixels_per_unit) {
    CSprite s = sprite();
    s.origin = (Vector2){ 0.5f, 0 };
    SpriteQuad q = Sprite_Quad(&s, MatrixTranslate(10, 2, 0), 64, 32, 0);    // 2 x 1 units, feet at 10, 2
    CHECK(NEAR(q.pos[0].x, 9) && NEAR(q.pos[0].y, 3));                       // top left
    CHECK(NEAR(q.pos[2].x, 11) && NEAR(q.pos[2].y, 2));                      // bottom right
    CHECK(NEAR(q.uv[0].x, 0) && NEAR(q.uv[0].y, 0) && NEAR(q.uv[2].x, 1) && NEAR(q.uv[2].y, 1));
}

TEST(a_region_is_part_of_the_picture_and_flip_mirrors_it) {
    CSprite s = sprite();
    s.region = (Vector4){ 32, 0, 32, 32 };
    s.flip_x = true;
    SpriteQuad q = Sprite_Quad(&s, MatrixIdentity(), 64, 32, 0);
    CHECK(NEAR(q.pos[2].x - q.pos[0].x, 1));
    CHECK(NEAR(q.uv[0].x, 1) && NEAR(q.uv[2].x, 0.5f));
}

TEST(snap_rounds_the_position) {
    CSprite s = sprite();
    s.origin = (Vector2){ 0, 0 };
    SpriteQuad q = Sprite_Quad(&s, MatrixTranslate(0.04f, 0.1f, 0), 32, 32, 0.0625f);
    CHECK(NEAR(q.pos[1].x, 0.0625f) && NEAR(q.pos[1].y, 0.125f));
}

TEST(drawn_by_layer_then_order_then_height_then_depth) {
    CSprite low = sprite(), high = sprite();
    high.layer = 1;
    SpriteSortKey a = Sprite_SortKey(&low, MatrixTranslate(0, -5, 9), 1), b = Sprite_SortKey(&high, MatrixIdentity(), 2);
    CHECK(Sprite_Compare(&a, &b) < 0);
    low.y_sort = high.y_sort = true;
    high.layer = 0;
    a = Sprite_SortKey(&low, MatrixTranslate(0, 3, 0), 1);
    b = Sprite_SortKey(&high, MatrixTranslate(0, 1, 0), 2);
    CHECK(Sprite_Compare(&a, &b) < 0);                    // higher up is behind
    low.y_sort = high.y_sort = false;
    a = Sprite_SortKey(&low, MatrixTranslate(0, 0, -1), 1);
    b = Sprite_SortKey(&high, MatrixIdentity(), 2);
    CHECK(Sprite_Compare(&a, &b) < 0);                    // further first
}

TEST(a_main_camera2d_is_the_main_camera_and_looks_straight_on) {
    World *w = World_Create();
    SceneIds ids = Scene_Register(w);
    Entity three = Scene_Create(w, "3D", ENTITY_NULL);
    CCamera *c3 = World_AddRaw(w, three, ids.camera);
    c3->main = true;
    Entity two = Scene_Create(w, "2D", ENTITY_NULL);
    CCamera2D *c2 = World_AddRaw(w, two, World_FindComponent(w, "Camera2D"));
    c2->height = 10; c2->zoom = 2;
    CTransform *t = World_GetRaw(w, two, ids.transform);
    t->position = (Vector3){ 3, 4, 0 };
    Scene_UpdateTransforms(w);
    Camera3D cam;
    CHECK(Scene_MainCamera(w, &cam) == two);
    CHECK(cam.projection == CAMERA_ORTHOGRAPHIC && NEAR(cam.fovy, 5));
    CHECK(NEAR(cam.position.x, 3) && NEAR(cam.target.y, 4) && cam.position.z > cam.target.z);
    c2->main = false;
    CHECK(Scene_MainCamera(w, &cam) == three);
    World_DestroyEntity(w, three);
    CHECK(Scene_MainCamera(w, &cam) == two);
    World_Destroy(w);
}

TEST(pixel_snap_gives_whole_screen_pixels) {
    CCamera2D c;
    Reflect_SetDefaults(&CCamera2DType, &c);
    c.height = 10; c.pixel_snap = true; c.pixels_per_unit = 16;       // 160 art pixels tall
    Camera3D cam = Camera2D_View(&c, MatrixTranslate(1.01f, 0, 0), 1280, 720);
    CHECK(NEAR(cam.fovy, 720.0f / (4 * 16)));                          // 4 screen pixels each
    CHECK(NEAR(cam.position.x, 1));
}

TEST(a_frame_of_a_grid_is_that_part_of_the_picture) {
    CSprite s = sprite();
    s.columns = 4; s.rows = 2; s.frame = 5;                 // second row, second column
    SpriteQuad q = Sprite_Quad(&s, MatrixIdentity(), 64, 64, 0);
    CHECK(NEAR(q.uv[0].x, 0.25f) && NEAR(q.uv[0].y, 0.5f) && NEAR(q.uv[2].x, 0.5f) && NEAR(q.uv[2].y, 1));
    CHECK(NEAR(q.pos[2].x - q.pos[0].x, 0.5f));                    // 16 pixels at 32 a unit
}

typedef struct { int events, ends; char last[64]; } Heard;

static void hear(Entity e, const char *name, bool end, void *user) {
    (void)e;
    Heard *h = user;
    if (end) h->ends++; else h->events++;
    snprintf(h->last, sizeof h->last, "%s", name);
}

TEST(an_animator_steps_through_its_clip_and_reports) {
    const char *path = "test_sprite2d.sheet";
    static SpriteSheet sheet, loaded;
    sheet = (SpriteSheet){ .texture = "hero.png", .columns = 4, .rows = 1, .clip_count = 2 };
    sheet.clips[0] = (SpriteClip){ .name = "walk", .frames = { 0, 1, 2 }, .frame_count = 3, .fps = 10, .loop = true,
                                   .events = { { 1, "step" } }, .event_count = 1 };
    sheet.clips[1] = (SpriteClip){ .name = "hit", .frames = { 3, 2 }, .frame_count = 2, .fps = 10 };
    CHECK(SpriteSheet_Save(&sheet, path));
    CHECK(SpriteSheet_Load(&loaded, path));
    CHECK(loaded.clip_count == 2 && loaded.clips[0].event_count == 1 && !loaded.clips[1].loop);

    World *w = World_Create();
    Scene_Register(w);
    Entity e = Scene_Create(w, "hero", ENTITY_NULL);
    CSprite *s = World_AddRaw(w, e, World_FindComponent(w, "Sprite"));
    CSpriteAnimator *a = World_AddRaw(w, e, World_FindComponent(w, "SpriteAnimator"));
    snprintf(a->sheet, sizeof a->sheet, "%s", path);
    Heard h = { 0 };
    SpriteAnimators_Update(w, "", 0.05f, hear, &h);        // starts on the first frame
    CHECK(s->frame == 0 && s->columns == 4 && strcmp(s->texture, "hero.png") == 0);
    SpriteAnimators_Update(w, "", 0.11f, hear, &h);
    CHECK(s->frame == 1 && h.events == 1 && strcmp(h.last, "step") == 0);
    for (int i = 0; i < 3; i++) SpriteAnimators_Update(w, "", 0.1f, hear, &h);     // once round
    CHECK(s->frame == 1 && h.events == 2 && h.ends == 0);
    CHECK(SpriteAnimator_Play(w, e, "hit"));
    for (int i = 0; i < 5; i++) SpriteAnimators_Update(w, "", 0.1f, hear, &h);
    CHECK(s->frame == 2 && h.ends == 1 && SpriteAnimator_Finished(w, e));
    World_Destroy(w);
    remove(path);
}

TEST(a_camera_follows_stays_inside_its_limits_and_shakes) {
    World *w = World_Create();
    SceneIds ids = Scene_Register(w);
    Entity hero = Scene_Create(w, "hero", ENTITY_NULL), view = Scene_Create(w, "view", ENTITY_NULL);
    ((CTransform *)World_GetRaw(w, hero, ids.transform))->position = (Vector3){ 100, 2, 0 };
    CCamera2D *c = World_AddRaw(w, view, World_FindComponent(w, "Camera2D"));
    c->follow = hero; c->height = 10; c->limits = (Vector4){ -20, -5, 40, 5 };
    Scene_UpdateTransforms(w);
    Camera2D_Update(w, 0.016f);
    Scene_UpdateTransforms(w);
    CHECK(NEAR(Scene_WorldPosition(w, view).x, 100));                     // the entity goes there
    Camera3D cam = Camera2D_View(c, Scene_WorldMatrix(w, view), 1000, 500);
    CHECK(NEAR(cam.target.x, 30) && NEAR(cam.target.y, 0));              // the view stops at the edge
    Camera2D_Shake(w, view, 1, 0.5f);
    Camera2D_Update(w, 0.1f);
    CHECK(c->shake_offset.x != 0 || c->shake_offset.y != 0);
    Camera2D_Update(w, 1);
    CHECK(c->shake_offset.x == 0 && c->shake_offset.y == 0);
    CParallax *p = World_AddRaw(w, hero, World_FindComponent(w, "Parallax"));
    p->factor = (Vector2){ 0, 1 };
    Matrix m = Parallax_Apply(w, hero, MatrixIdentity(), (Vector2){ 8, 3 });
    CHECK(NEAR(m.m12, 8) && NEAR(m.m13, 0));                              // 0: fixed on screen
    World_Destroy(w);
}

int main(void) {
    RUN(a_camera_follows_stays_inside_its_limits_and_shakes);
    RUN(a_frame_of_a_grid_is_that_part_of_the_picture);
    RUN(an_animator_steps_through_its_clip_and_reports);
    RUN(a_sprite_is_its_picture_divided_by_pixels_per_unit);
    RUN(a_region_is_part_of_the_picture_and_flip_mirrors_it);
    RUN(snap_rounds_the_position);
    RUN(drawn_by_layer_then_order_then_height_then_depth);
    RUN(a_main_camera2d_is_the_main_camera_and_looks_straight_on);
    RUN(pixel_snap_gives_whole_screen_pixels);
    return TEST_RESULT();
}
