// The PostFx component: defaults, saving, which one applies, the fog it hands the shaders,
// and the tone curves. (The GPU passes need a window; see docs in postfx.h.)
#include "test.h"
#include "engine/postfx.h"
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

int main(void) {
    RUN(defaults_and_registration);
    RUN(main_camera_wins);
    RUN(fog_reaches_the_shaders);
    RUN(tone_curves);
    RUN(saved_and_loaded);
    RUN(effect_chain_is_ordered);
    RUN(effects_without_postfx_are_a_chain);
    return TEST_RESULT();
}
