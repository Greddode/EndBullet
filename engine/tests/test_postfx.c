// The PostFx component: defaults, saving, which one applies, the fog it hands the shaders,
// and the tone curves. (The GPU passes need a window; see docs in postfx.h.)
#include "test.h"
#include "engine/postfx.h"
#include "graphics/postfx_internal.h"
#include <math.h>
#include <stdlib.h>
#include "engine/scene.h"
#include "engine/sky.h"
#include "engine/terrain.h"
#include <stdio.h>
#include <string.h>

static CPostFx *add(World *world, Entity entity) {
    CPostFx *p = World_AddRaw(world, entity, World_FindComponent(world, "PostFx"));
    Reflect_SetDefaults(&CPostFxType, p);
    return p;
}

TEST(defaults_and_registration) {
    World *world = World_Create();
    Scene_Register(world);
    CHECK(World_FindComponent(world, "PostFx") != COMPONENT_NONE);
    CHECK(PostFx_Find(world) == NULL);
    Entity entity = Scene_Create(world, "Post", ENTITY_NULL);
    CPostFx *p = add(world, entity);
    CHECK(p->enabled && p->exposure == 1.0f && p->tonemap == TONEMAP_ACES && p->bloom_levels == 5);
    CHECK(!p->fog && !p->vignette);
    CHECK(PostFx_Find(world) == p);
    CHECK(PostFx_NeedsPasses(p));
    p->tonemap = TONEMAP_NONE; p->bloom = false; p->vignette = false;
    CHECK(!PostFx_NeedsPasses(p));                  // untouched picture: no passes
    p->exposure = 2.0f;
    CHECK(PostFx_NeedsPasses(p));
    p->exposure = 1.0f;
    CHECK(!p->occlusion && !p->focus && p->focus_on == ENTITY_NULL);
    p->occlusion = true;
    CHECK(PostFx_NeedsPasses(p));
    p->occlusion = false; p->focus = true;
    CHECK(PostFx_NeedsPasses(p));
    p->focus = false;
    CHECK(!PostFx_NeedsPasses(p) && !p->screen_reflections && !p->sun_rays && !p->motion_blur);
    p->screen_reflections = true;
    CHECK(PostFx_NeedsPasses(p));
    p->screen_reflections = false; p->sun_rays = true;
    CHECK(PostFx_NeedsPasses(p));
    p->sun_rays = false; p->mist = true;
    CHECK(PostFx_NeedsPasses(p));
    p->mist = false; p->motion_blur = true;
    CHECK(PostFx_NeedsPasses(p));
    p->motion_blur = false; p->antialiasing = ANTIALIAS_NONE;
    CHECK(!PostFx_NeedsPasses(p));                  // (the window's own smoothing does)
    p->antialiasing = ANTIALIAS_TEMPORAL;
    CHECK(PostFx_NeedsPasses(p));
    p->enabled = false;
    CHECK(PostFx_Find(world) == NULL);
    CHECK(!PostFx_NeedsPasses(NULL));
    World_Destroy(world);
}

TEST(main_camera_wins) {
    World *world = World_Create();
    SceneIds ids = Scene_Register(world);
    Entity a = Scene_Create(world, "A", ENTITY_NULL);
    CPostFx *pa = add(world, a);
    pa->exposure = 1.5f;
    Entity cam = Scene_Create(world, "Cam", ENTITY_NULL);
    World_AddRaw(world, cam, ids.camera);
    CPostFx *pc = add(world, cam);
    pc->exposure = 0.7f;
    Scene_UpdateTransforms(world);
    const CPostFx *got = PostFx_Find(world);
    CHECK(got && got->exposure == 0.7f);            // the camera's own
    pc->enabled = false;
    got = PostFx_Find(world);
    CHECK(got && got->exposure == 1.5f);            // else the first one that is on
    World_Destroy(world);
}

TEST(fog_reaches_the_shaders) {
    World *world = World_Create();
    Scene_Register(world);
    Terrain_SetFog((Color){ 255, 0, 0, 255 }, 0.5f);
    Terrain_SetFogStart(9.0f);
    PostFx_ApplyFog(world);                              // no PostFx: the caller's colour and density stay
    float d; Vector3 c;
    Terrain_GetFog(&c, &d);
    CHECK_NEAR(d, 0.5, 1e-6); CHECK_NEAR(c.x, 1.0, 1e-6);
    Entity entity = Scene_Create(world, "Post", ENTITY_NULL);
    CPostFx *p = add(world, entity);
    PostFx_ApplyFog(world);                              // fog off: no change, and no start distance
    Terrain_GetFog(&c, &d);
    CHECK_NEAR(d, 0.5, 1e-6);
    CHECK_NEAR(Terrain_FogStart(), 0, 0);
    p->fog = true; p->fog_sky_color = false; p->fog_color = (Color){ 0, 255, 0, 255 };
    p->fog_density = 0.01f; p->fog_start = 25;
    PostFx_ApplyFog(world);
    Terrain_GetFog(&c, &d);
    CHECK_NEAR(d, 0.01, 1e-6); CHECK_NEAR(c.y, 1.0, 1e-6); CHECK_NEAR(c.x, 0, 1e-6);
    CHECK_NEAR(Terrain_FogStart(), 25, 0);
    Entity s = Scene_Create(world, "Sky", ENTITY_NULL);
    CSky *sky = World_AddRaw(world, s, World_FindComponent(world, "Sky"));
    Reflect_SetDefaults(&CSkyType, sky);
    sky->color = (Color){ 0, 0, 255, 255 };
    p->fog_sky_color = true;
    PostFx_ApplyFog(world);
    Terrain_GetFog(&c, &d);
    CHECK_NEAR(c.z, 1.0, 1e-6);                     // the sky's colour
    Terrain_SetFog((Color){ 150, 182, 214, 255 }, 0); Terrain_SetFogStart(0);
    World_Destroy(world);
}

TEST(tone_curves) {
    CHECK_NEAR(PostFx_Tonemap(TONEMAP_NONE, 0.37f), 0.37, 1e-6);
    CHECK_NEAR(PostFx_Tonemap(TONEMAP_NONE, 3.0f), 3.0, 1e-6);
    for (int k = TONEMAP_REINHARD; k <= TONEMAP_FILMIC; k++) {
        CHECK_NEAR(PostFx_Tonemap(k, 0.0f), 0.0, 0.01);
        float prev = -1;
        for (float x = 0; x <= 16.0f; x += 0.25f) {         // rises, and stays within 0..1 (Reinhard reaches 1 at its white point)
            float y = PostFx_Tonemap(k, x);
            CHECK(y >= prev - 1e-6f);
            CHECK(y >= 0 && y <= 1.0001f * (k == TONEMAP_REINHARD ? 2.0f : 1.0f));
            prev = y;
        }
        CHECK(PostFx_Tonemap(k, 8.0f) > PostFx_Tonemap(k, 1.0f));
        CHECK(PostFx_Tonemap(k, 1.0f) < 1.0f);
    }
    CHECK_NEAR(PostFx_Tonemap(TONEMAP_REINHARD, 4.0f), 1.0, 1e-5);   // the white point
}

TEST(saved_and_loaded) {
    World *world = World_Create();
    Scene_Register(world);
    Entity entity = Scene_Create(world, "Post", ENTITY_NULL);
    CPostFx *p = add(world, entity);
    p->tonemap = TONEMAP_FILMIC; p->bloom_intensity = 1.25f; p->vignette = true; p->fog = true; p->fog_start = 40;
    const char *path = "test_postfx.scene";
    CHECK(Scene_Save(world, path));
    World *w2 = World_Create();
    Scene_Register(w2);
    CHECK(Scene_Load(w2, path));
    const CPostFx *q = PostFx_Find(w2);
    CHECK(q != NULL);
    if (q) CHECK(q->tonemap == TONEMAP_FILMIC && q->bloom_intensity == 1.25f && q->vignette && q->fog && q->fog_start == 40);
    remove(path);
    World_Destroy(w2);
    World_Destroy(world);
}

static CPostEffect *add_effect(World *world, Entity entity, int order) {
    CPostEffect *p = World_AddRaw(world, entity, World_FindComponent(world, "PostEffect"));
    Reflect_SetDefaults(&CPostEffectType, p);
    p->order = order;
    return p;
}

TEST(effect_chain_is_ordered) {
    World *world = World_Create();
    Scene_Register(world);
    CHECK(World_FindComponent(world, "PostEffect") != COMPONENT_NONE);
    Entity out[16];
    CHECK(PostFx_Chain(world, out, 16) == 0);
    Entity a = Scene_Create(world, "A", ENTITY_NULL), b = Scene_Create(world, "B", ENTITY_NULL);
    Entity c = Scene_Create(world, "C", ENTITY_NULL), d = Scene_Create(world, "D", ENTITY_NULL);
    CPostEffect *ea = add_effect(world, a, 5);
    add_effect(world, b, -3);
    add_effect(world, c, 5);                              // ties: the older entity first
    CPostEffect *ed = add_effect(world, d, 0);
    CHECK(ea->enabled && ea->amount == 1.0f && ea->kind == POSTEFFECT_GRADE);
    CHECK(PostFx_Chain(world, out, 16) == 4);
    CHECK(out[0] == b && out[1] == d && out[2] == a && out[3] == c);
    ed->enabled = false;                              // switched off: left out
    CHECK(PostFx_Chain(world, out, 16) == 3);
    CHECK(out[0] == b && out[1] == a && out[2] == c);
    CHECK(PostFx_Chain(world, out, 2) == 2 && out[0] == b && out[1] == a);   // a short list keeps the first in order
    World_Destroy(world);
}

TEST(effects_without_postfx_are_a_chain) {
    World *world = World_Create();
    Scene_Register(world);
    Entity entity = Scene_Create(world, "E", ENTITY_NULL);
    CPostEffect *p = add_effect(world, entity, 0);
    p->kind = POSTEFFECT_CUSTOM;
    snprintf(p->shader, sizeof p->shader, "assets/fx/wobble.postfx");
    p->params[2] = 0.5f;
    CHECK(PostFx_Find(world) == NULL);                    // no PostFx needed
    Entity out[4];
    CHECK(PostFx_Chain(world, out, 4) == 1 && out[0] == entity);
    const char *path = "test_posteffect.scene";
    CHECK(Scene_Save(world, path));
    World *w2 = World_Create();
    Scene_Register(w2);
    CHECK(Scene_Load(w2, path));
    Entity got[4];
    CHECK(PostFx_Chain(w2, got, 4) == 1);
    ComponentId id = World_FindComponent(w2, "PostEffect");
    const CPostEffect *q = got[0] ? World_GetRaw(w2, got[0], id) : NULL;
    CHECK(q && q->kind == POSTEFFECT_CUSTOM && strcmp(q->shader, "assets/fx/wobble.postfx") == 0 && q->params[2] == 0.5f);
    remove(path);
    CHECK(strstr(PostEffect_ShaderHelp(), "float4 effect(float2 uv)") != NULL);
    World_Destroy(w2);
    World_Destroy(world);
}

// An area's look comes in with the way inside; what only one side has fades; whole changes wait for the middle
TEST(areas) {
    World *world = World_Create();
    Scene_Register(world);
    CPostFx *base = add(world, Scene_Create(world, "Post", ENTITY_NULL));
    base->exposure = 1; base->tonemap = TONEMAP_ACES; base->bloom = true; base->bloom_intensity = 0.4f;
    Entity e = Scene_Create(world, "Cave", ENTITY_NULL);
    CPostFxArea *a = World_AddRaw(world, e, World_FindComponent(world, "PostFxArea"));
    *a = (CPostFxArea){ .size = { 10, 10, 10 }, .blend = 2 };
    CPostFx *in = add(world, e);
    in->exposure = 3; in->tonemap = TONEMAP_NONE; in->bloom = false; in->vignette = true; in->vignette_intensity = 0.8f; in->auto_exposure = true;
    snprintf(in->lut, sizeof in->lut, "cave.cube");
    CPostEffect *grade = World_AddRaw(world, e, World_FindComponent(world, "PostEffect"));
    Reflect_SetDefaults(&CPostEffectType, grade);
    Scene_SetWorldPosition(world, e, (Vector3){ 100, 0, 0 });
    Scene_UpdateTransforms(world);
    base = World_GetRaw(world, (Entity)World_Query(world, &(ComponentId){ World_FindComponent(world, "PostFx") }, 1).entity, World_FindComponent(world, "PostFx"));
    CHECK(PostFx_Find(world) != NULL && PostFx_Find(world)->exposure == 1);           // never the area's

    PostLook look;
    Entity chain[4];
    PostFx_LookFrom(&(Vector3){ 0, 0, 0 });
    CHECK(postfx_look(world, &look) && look.fx.exposure == 1 && look.fx.bloom && !look.fx.vignette && look.tonemap_t == 0);
    CHECK(PostFx_AreaWeight(world, e) == 0 && PostFx_Chain(world, chain, 4) == 0);
    PostFx_LookFrom(&(Vector3){ 104, 0, 0 });                                        // a metre inside: half-way
    CHECK(postfx_look(world, &look));
    CHECK(fabsf(look.fx.exposure - 2) < 0.01f && look.fx.bloom && fabsf(look.fx.bloom_intensity - 0.2f) < 0.01f);
    CHECK(look.fx.vignette && fabsf(look.fx.vignette_intensity - 0.4f) < 0.01f);
    CHECK(look.fx.tonemap == TONEMAP_ACES && look.tonemap2 == TONEMAP_NONE && fabsf(look.tonemap_t - 0.5f) < 0.01f);
    CHECK(!look.fx.lut[0] && strcmp(look.lut2, "cave.cube") == 0 && fabsf(look.lut2_amount - 0.5f) < 0.01f);
    CHECK(look.fx.auto_exposure && fabsf(look.auto_strength - 0.5f) < 0.01f);
    CHECK(PostFx_Chain(world, chain, 4) == 1 && fabsf(PostFx_AreaWeight(world, e) - 0.5f) < 0.01f);
    PostFx_LookFrom(&(Vector3){ 100, 0, 0 });
    CHECK(postfx_look(world, &look) && look.fx.exposure == 3 && !look.fx.bloom && look.fx.tonemap == TONEMAP_NONE && look.tonemap_t == 0 && strcmp(look.fx.lut, "cave.cube") == 0);
    PostFx_LookFrom(NULL);
    World_Destroy(world);
}

TEST(colour_tables) {
    const char *why = "";
    int n = 0;
    // 2 a side: red and green change places
    unsigned char *t = postfx_lut_cube("# made by hand\r\nTITLE \"swap\"\r\nLUT_3D_SIZE 2\r\nDOMAIN_MIN 0 0 0\r\nDOMAIN_MAX 1.0 1.0 1.0\r\n\r\n"
                                       "0 0 0\r\n0 1 0\r\n1 0 0\r\n1 1 0\r\n0 0 1\r\n0 1 1\r\n1 0 1\r\n1 1 1\r\n", &n, &why);
    CHECK(t && n == 2);
    if (t) {                                                 // the strip: blue 0 and 1 side by side, green down
        CHECK(t[4] == 0 && t[5] == 255 && t[6] == 0);        // red becomes green
        CHECK(t[2 * 4 + 2] == 255 && t[4 * 4] == 255 && t[4 * 4 + 1] == 0);
    }
    free(t);
    CHECK(!postfx_lut_cube("LUT_3D_SIZE 2\n0 0 0\n", &n, &why));
    CHECK(!postfx_lut_cube("LUT_1D_SIZE 4\n0 0 0\n", &n, &why) && strstr(why, "one-dimensional"));
    CHECK(!postfx_lut_cube("LUT_3D_SIZE 900\n", &n, &why) && !postfx_lut_cube("", &n, &why));
    CHECK(!postfx_lut_cube("LUT_3D_SIZE 2\nDOMAIN_MAX 2 2 2\n", &n, &why) && strstr(why, "0 to 1"));
    // a strip and a square of the same 4 x 4 x 4 table give the same
    static unsigned char strip[16 * 4 * 4], square[8 * 8 * 4];
    for (int b = 0; b < 4; b++) for (int g = 0; g < 4; g++) for (int r = 0; r < 4; r++) {
        unsigned char c[4] = { (unsigned char)(r * 85), (unsigned char)(g * 85), (unsigned char)(b * 85), 255 };
        memcpy(strip + (g * 16 + b * 4 + r) * 4, c, 4);
        memcpy(square + ((b / 2 * 4 + g) * 8 + b % 2 * 4 + r) * 4, c, 4);
    }
    unsigned char *x = postfx_lut_picture(strip, 16, 4, &n), *y = postfx_lut_picture(square, 8, 8, &n);
    CHECK(x && y && n == 4 && memcmp(x, y, sizeof strip) == 0 && memcmp(x, strip, sizeof strip) == 0);
    free(x); free(y);
    CHECK(!postfx_lut_picture(strip, 15, 4, &n));
}

int main(void) {
    RUN(defaults_and_registration);
    RUN(main_camera_wins);
    RUN(fog_reaches_the_shaders);
    RUN(tone_curves);
    RUN(saved_and_loaded);
    RUN(effect_chain_is_ordered);
    RUN(effects_without_postfx_are_a_chain); RUN(areas); RUN(colour_tables);
    return TEST_RESULT();
}
