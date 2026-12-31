// Checks the sky's light, reflection probes, materials and their preview, and the effects that read depth, by their pixels (needs a display; under Xvfb it runs on software
// GL). It draws a set of small scenes into the window and looks at what comes out. Exits 1 when a check fails.
//
//   ./bench_environment [--dir tmp_folder] [--shots folder] [--time [--repeat n]] [--from scene] [--only scene,scene]      --shots: a PNG of each scene; --time: frame times;
//   --repeat: draws each frame n times and divides, to see past a screen's 60 a second
#include "engine/app.h"
#include "engine/graph.h"
#include "engine/jobs.h"
#include "engine/lighting.h"
#include "engine/light_volume.h"
#include "engine/material.h"
#include "engine/mist.h"
#include "engine/postfx.h"
#include "engine/quality.h"
#include "engine/reflection_probe.h"
#include "engine/render.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "engine/shadows.h"
#include "engine/sky.h"
#include "engine/decal.h"
#include "engine/extra_pass.h"
#include "engine/water.h"
#include "engine/grass.h"
#include "engine/scatter.h"
#include "engine/terrain.h"
#include "engine/wind.h"
#include <raylib.h>
#include "eb_platform.h"
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(RLC_HLSL)
#define HLSL true
#else
#define HLSL false
#endif

static char dir[512] = "bench_environment_tmp";
static const char *shots;
static bool timing;
static const char *only;           // --only: scene names with commas
static int repeat = 1;
static ModelCache *models;
static int frame, scene_at, failed;
static Camera3D cam;
static World *w;
static Terrain *ground;             // the scene's, if it has one

#define CHECK(ok, ...) do { if (!(ok)) { failed++; printf("  FAILED: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

// ---------- Building ----------

static void *add(Entity e, const char *type, const TypeInfo *t) {
    void *c = World_AddRaw(w, e, World_FindComponent(w, type));
    Reflect_SetDefaults(t, c);
    return c;
}

static Entity last_thing;
static CModel *thing(const char *model, const char *material, Vector3 at, Vector3 size) {
    Entity e = last_thing = Scene_Create(w, model, ENTITY_NULL);
    CTransform *t = World_GetRaw(w, e, World_FindComponent(w, "Transform"));
    t->position = at;
    t->scale = size;
    CModel *m = add(e, "Model", &CModelType);
    snprintf(m->path, sizeof m->path, "%s", model);
    snprintf(m->material, sizeof m->material, "%s", material);
    return m;
}

static const char *material(const char *name, Color c, float metallic, float roughness) {
    static char file[8][64];
    static int k;
    char path[640], *f = file[k++ & 7];
    SurfaceMaterial m;
    Material_Defaults(&m);
    m.albedo = c; m.metallic = metallic; m.roughness = roughness;
    snprintf(f, sizeof file[0], "%s.mat", name);
    snprintf(path, sizeof path, "%s/%s", dir, f);
    Material_Save(&m, path);
    return f;
}

static CLight *sun(float intensity, Vector3 to) {
    Entity e = Scene_Create(w, "Sun", ENTITY_NULL);
    CTransform *t = World_GetRaw(w, e, World_FindComponent(w, "Transform"));
    t->rotation = QuaternionFromVector3ToVector3((Vector3){ 0, 0, -1 }, Vector3Normalize(to));
    CLight *l = add(e, "Light", &CLightType);
    l->type = LIGHT_DIRECTIONAL;
    l->intensity = intensity;
    return l;
}

static CSky *sky(int mode, float light) {
    CSky *s = add(Scene_Create(w, "Sky", ENTITY_NULL), "Sky", &CSkyType);
    s->mode = mode;
    s->light = light;
    return s;
}

static void look(Vector3 from, Vector3 to, float fov) {
    cam = (Camera3D){ .position = from, .target = to, .up = { 0, 1, 0 }, .fovy = fov, .projection = CAMERA_PERSPECTIVE };
}

// ---------- Looking ----------

static unsigned char *px;
static int W, H;
static Vector3 at(Vector3 world) {                // the 3 x 3 pixels around where a point shows
    Vector2 p = GetWorldToScreen(world, cam);
    Vector3 sum = { 0 };
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++) {
            int X = (int)Clamp(p.x + (float)x, 0, (float)W - 1), Y = (int)Clamp(p.y + (float)y, 0, (float)H - 1);
            const unsigned char *c = px + ((size_t)Y * (size_t)W + (size_t)X) * 4;
            sum = Vector3Add(sum, (Vector3){ c[0], c[1], c[2] });
        }
    return Vector3Scale(sum, 1.0f / 9.0f);
}
#define RGB(v) v.x, v.y, v.z

// ---------- The scenes ----------

static void flat_build(void) {                    // no light from the sky: as it always was
    sky(SKY_COLOR, 0)->color = (Color){ 255, 0, 0, 255 };
    CLight *l = sun(0, (Vector3){ 0, -1, 0 });
    l->ambient = (Color){ 100, 100, 100, 255 };
    thing("gen:ball", material("white_matte", WHITE, 0, 1), (Vector3){ 0 }, (Vector3){ 2, 2, 2 });
    look((Vector3){ 0, 0, 5 }, (Vector3){ 0 }, 45);
}
static void flat_check(void) {
    Vector3 c = at((Vector3){ 0, 0, 1 });
    CHECK(fabsf(c.x - 100.8f) < 3 && fabsf(c.x - c.y) < 2, "flat ambient: %.0f %.0f %.0f, wanted 101", RGB(c));
}

static void even_build(void) {                    // the same light from everywhere: a white thing gives all of it back
    CSky *s = sky(SKY_COLOR, 1);
    s->color = s->ground = (Color){ 128, 128, 128, 255 };
    sun(0, (Vector3){ 0, -1, 0 })->ambient = RED;
    for (int i = 0; i < 5; i++) {
        char name[32];
        snprintf(name, sizeof name, "white_%d", i);
        thing("gen:ball", material(name, WHITE, i < 3 ? 1.0f : 0.0f, i < 3 ? (float)i * 0.5f : (float)(i - 3)), (Vector3){ (float)i * 2.2f - 4.4f, 0, 0 }, (Vector3){ 2, 2, 2 });
    }
    look((Vector3){ 0, 0, 9 }, (Vector3){ 0 }, 45);
}
static void even_check(void) {
    for (int i = 0; i < 5; i++) {
        Vector3 c = at((Vector3){ (float)i * 2.2f - 4.4f, 0, 1 });
        CHECK(c.x > 122 && c.x < 134 && fabsf(c.x - c.z) < 2, "even light, ball %d: %.0f %.0f %.0f, wanted near 128", i, RGB(c));
    }
}

static void gradient_build(void) {
    CSky *s = sky(SKY_GRADIENT, 1);
    s->color = (Color){ 0, 200, 0, 255 };
    s->top = (Color){ 0, 0, 255, 255 };
    s->ground = (Color){ 255, 0, 0, 255 };
    s->sun_glow = 0;
    sun(0, (Vector3){ 0, 0.6f, 1 });
    thing("gen:ball", material("white_matte", WHITE, 0, 1), (Vector3){ -1.5f, 0, 0 }, (Vector3){ 2, 2, 2 });
    thing("gen:ball", material("mirror", WHITE, 1, 0), (Vector3){ 1.5f, 0, 0 }, (Vector3){ 2, 2, 2 });
    look((Vector3){ 0, 0, 6 }, (Vector3){ 0 }, 50);
}
static void gradient_check(void) {
    Vector3 up = at((Vector3){ -1.5f, 0.95f, 0.3f }), down = at((Vector3){ -1.5f, -0.95f, 0.3f });
    CHECK(up.z > 90 && up.z > up.x * 2 && down.x > 110 && down.x > down.z * 2, "matte ball: %.0f %.0f %.0f above, %.0f %.0f %.0f below", RGB(up), RGB(down));
    Vector3 r_up = at((Vector3){ 1.5f, 0.7f, 0.7141f }), r_down = at((Vector3){ 1.5f, -0.7f, 0.7141f });
    CHECK(r_up.z > 200 && r_up.x < 20 && r_down.x > 200 && r_down.z < 20, "mirror ball: %.0f %.0f %.0f above, %.0f %.0f %.0f below", RGB(r_up), RGB(r_down));
    Vector3 b_top = at((Vector3){ 0, 2.7f, 0 }), b_low = at((Vector3){ 0, -2.7f, 0 });
    CHECK(b_top.z > 120 && b_low.x > 200, "background: %.0f %.0f %.0f high, %.0f %.0f %.0f low", RGB(b_top), RGB(b_low));
}

// A material's preview, drawn between the frames of a scene, which must not show it
static RenderImage preview;
static void preview_build(void) {
    gradient_build();
    material("mirror", WHITE, 1, 0);
    if (!preview.id) preview = Render_MakeTarget(64, 64, RENDER_FORMAT_RGBA8);
}
static void preview_check(void) {
    gradient_check();
    unsigned char *p = Render_ReadImage(preview);
    CHECK(p != NULL, "no preview");
    if (!p) return;
    const unsigned char *high = p + (2 * 64 + 2) * 4, *low = p + (61 * 64 + 2) * 4, *ball_high = p + (18 * 64 + 32) * 4, *ball_low = p + (48 * 64 + 32) * 4;
    CHECK(high[2] > high[0] + 30 && low[0] > low[2], "the preview's sky is not above its ground: %d %d, %d %d", high[0], high[2], low[0], low[2]);
    CHECK(ball_high[2] > ball_high[0] + 30 && ball_low[0] > ball_low[2], "the preview's mirror ball: %d %d above, %d %d below", ball_high[0], ball_high[2], ball_low[0], ball_low[2]);
    free(p);
}

static Entity probe_entity;
static void room_build(void) {                    // red wall left, green right, blue behind the camera, under a white sky
    sky(SKY_COLOR, 1)->color = WHITE;
    sun(0, (Vector3){ 0, -1, 0 });
    struct { const char *name; Color c; Vector3 at, size; } wall[] = {
        { "red", { 255, 0, 0, 255 }, { -4.1f, 0, 0 }, { 0.2f, 6, 8 } }, { "green", { 0, 255, 0, 255 }, { 4.1f, 0, 0 }, { 0.2f, 6, 8 } },
        { "blue", { 0, 0, 255, 255 }, { 0, 0, 4.1f }, { 8, 6, 0.2f } }, { "grey", { 90, 90, 90, 255 }, { 0, 0, -4.1f }, { 8, 6, 0.2f } },
        { "yellow", { 255, 255, 0, 255 }, { 0, 3.1f, 0 }, { 8, 0.2f, 8 } }, { "cyan", { 0, 255, 255, 255 }, { 0, -3.1f, 0 }, { 8, 0.2f, 8 } },
    };
    for (int i = 0; i < 6; i++) {                 // they glow, so nothing else is needed to see them
        char path[640];
        SurfaceMaterial m;
        Material_Defaults(&m);
        m.albedo = BLACK; m.roughness = 1; m.emission = wall[i].c; m.emission_strength = 1;
        snprintf(path, sizeof path, "%s/%s.mat", dir, wall[i].name);
        Material_Save(&m, path);
        thing("gen:box", TextFormat("%s.mat", wall[i].name), wall[i].at, wall[i].size);
    }
    thing("gen:ball", material("mirror", WHITE, 1, 0), (Vector3){ 0, 0, -1 }, (Vector3){ 2, 2, 2 });
    thing("gen:ball", material("white_matte", WHITE, 0, 1), (Vector3){ 2.5f, -1, -1 }, (Vector3){ 1, 1, 1 });
    probe_entity = Scene_Create(w, "Probe", ENTITY_NULL);
    CReflectionProbe *p = add(probe_entity, "ReflectionProbe", &CReflectionProbeType);
    p->size = (Vector3){ 8, 6, 8 };
    p->blend = 0;
    Scene_SetWorldPosition(w, probe_entity, (Vector3){ 0, 0, 2 });
    look((Vector3){ 0, 0, 3.8f }, (Vector3){ 0, 0, -1 }, 60);
}
static void room_check(void) {
    // Where the ray from the camera leaves the ball for each wall
    Vector3 left = at((Vector3){ -0.75f, 0, -0.34f }), right = at((Vector3){ 0.75f, 0, -0.34f }), up = at((Vector3){ 0, 0.75f, -0.34f }), down = at((Vector3){ 0, -0.75f, -0.34f }), mid = at((Vector3){ 0 });
    CHECK(left.x > 200 && left.y < 40, "the mirror's left: %.0f %.0f %.0f, wanted red", RGB(left));
    CHECK(right.y > 200 && right.x < 40, "its right: %.0f %.0f %.0f, wanted green", RGB(right));
    CHECK(up.x > 200 && up.y > 200 && up.z < 40, "its top: %.0f %.0f %.0f, wanted yellow", RGB(up));
    CHECK(down.y > 200 && down.z > 200 && down.x < 40, "its bottom: %.0f %.0f %.0f, wanted cyan", RGB(down));
    CHECK(mid.z > 200 && mid.x < 40, "its middle: %.0f %.0f %.0f, wanted blue", RGB(mid));
    Vector3 matte = at((Vector3){ 2.95f, -1, -0.78f });
    CHECK(matte.y > matte.x + 20 && matte.x < 200, "a matte ball by the green wall: %.0f %.0f %.0f", RGB(matte));
}

static void shadow_build(void) {                  // the sun from the left, a lamp over the far end; a box in the way of each
    CLight *l = sun(1, (Vector3){ 1, -1, 0 });
    l->ambient = BLACK;
    l->shadows = SHADOWS_HARD;
    l->shadow_strength = 1;
    l->color = (Color){ 255, 0, 0, 255 };
    Entity e = Scene_Create(w, "Lamp", ENTITY_NULL);
    CLight *lamp = add(e, "Light", &CLightType);
    lamp->type = LIGHT_POINT;
    lamp->color = (Color){ 0, 0, 255, 255 };
    lamp->intensity = 40;
    lamp->range = 20;
    lamp->cast_shadows = true;
    lamp->shadow_strength = 1;
    Scene_SetWorldPosition(w, e, (Vector3){ 0, 4, -3 });
    const char *white = material("white_matte", WHITE, 0, 1);
    thing("gen:box", white, (Vector3){ 0, -0.1f, 0 }, (Vector3){ 30, 0.2f, 30 });
    thing("gen:box", white, (Vector3){ 0, 1.5f, 0.5f }, (Vector3){ 1, 1, 1 });
    look((Vector3){ 0, 9, 9 }, (Vector3){ 0 }, 50);
}
static void shadow_check(void) {
    Vector3 sun_lit = at((Vector3){ -1.5f, 0, 0.5f }), sun_dark = at((Vector3){ 1.5f, 0, 0.5f });       // the box's shadow falls 1.5 m to its right
    CHECK(sun_lit.x > 120 && sun_dark.x < 20, "the sun's red light: %.0f beside the shadow, %.0f in it", sun_lit.x, sun_dark.x);
    CHECK(at((Vector3){ 1.5f, 0, -2 }).x > 120 && at((Vector3){ 1.5f, 0, 3 }).x > 120, "the sun's shadow is not where the box is");
    Vector3 lit = at((Vector3){ 2, 0, -3 }), dark = at((Vector3){ 0, 0, 3.5f });       // away from the lamp, behind the box
    CHECK(lit.z > 120 && dark.z < 20, "the lamp's blue light: %.0f under it, %.0f behind the box", lit.z, dark.z);
    CHECK(at((Vector3){ 2.5f, 0, 2.6f }).z > 60 && at((Vector3){ -2.5f, 0, 2.6f }).z > 60, "the lamp's shadow is not where the box is");
}

// Pictures for the maps: four squares, a b over c d (32 pixels each, so that filtering leaves their middles alone)
static void picture(const char *name, Color a, Color b, Color c, Color d) {
    char path[640];
    Image i = GenImageColor(64, 64, a);
    ImageDrawRectangle(&i, 32, 0, 32, 32, b);
    ImageDrawRectangle(&i, 0, 32, 32, 32, c);
    ImageDrawRectangle(&i, 32, 32, 32, 32, d);
    snprintf(path, sizeof path, "%s/%s.png", dir, name);
    ExportImage(i, path);
    UnloadImage(i);
}
#define GREY(v) ((Color){ v, v, v, 255 })
#define SET(field, name) snprintf(m.field, sizeof m.field, "%s.png", name)

// A 2 m card facing +z, its picture upright, with a material the caller fills in
static void card(const char *name, const SurfaceMaterial *m, Vector3 at) {
    char path[640];
    snprintf(path, sizeof path, "%s/%s.mat", dir, name);
    Material_Save(m, path);
    thing("gen:card", TextFormat("%s.mat", name), at, (Vector3){ 2, 2, 2 });
}
static SurfaceMaterial matte(void) {
    SurfaceMaterial m;
    Material_Defaults(&m);
    m.roughness = 1;
    return m;
}

static void bumps_build(void) {                   // squares leaning left, right, up and down; the sun from the right, then from above
    sun(1, (Vector3){ -1, -0.5f, -1 })->ambient = BLACK;
    picture("lean", (Color){ 38, 128, 218, 255 }, (Color){ 218, 128, 218, 255 }, (Color){ 128, 218, 218, 255 }, (Color){ 128, 38, 218, 255 });
    SurfaceMaterial m = matte();
    SET(normal_map, "lean");
    card("bump", &m, (Vector3){ -1.2f, 0, 0 });
    m = matte();
    SET(detail_normal_map, "lean");
    m.detail_tiling = (Vector2){ 1, 1 };
    card("fine_bump", &m, (Vector3){ 1.2f, 0, 0 });
    look((Vector3){ 0, 0, 5 }, (Vector3){ 0 }, 45);
}
static void bumps_check(void) {
    for (int i = 0; i < 2; i++) {
        float x = i ? 1.2f : -1.2f;
        float left = at((Vector3){ x - 0.5f, 0.5f, 0 }).x, right = at((Vector3){ x + 0.5f, 0.5f, 0 }).x, up = at((Vector3){ x - 0.5f, -0.5f, 0 }).x, down = at((Vector3){ x + 0.5f, -0.5f, 0 }).x;
        CHECK(right > left + 60 && up > down + 30, "%s: %.0f leaning to the light, %.0f away from it; %.0f up, %.0f down", i ? "detail bumps" : "normal map", right, left, up, down);
    }
}

// The same surface out of three kinds of pack, with pictures large enough to be compressed: plain, Unreal's, Unity's
static void packs_picture(const char *name, Color a, Color b, Color c, Color d) {
    Image i = GenImageColor(512, 512, a);
    ImageDrawRectangle(&i, 256, 0, 256, 256, b);
    ImageDrawRectangle(&i, 0, 256, 256, 256, c);
    ImageDrawRectangle(&i, 256, 256, 256, 256, d);
    ExportImage(i, TextFormat("%s/%s.png", dir, name));
    UnloadImage(i);
}
static void packs_build(void) {
    sky(SKY_COLOR, 0.4f)->color = GREY(160);
    sun(1, (Vector3){ -1, -0.5f, -1 })->ambient = BLACK;
    packs_picture("pack_n", (Color){ 38, 128, 218, 255 }, (Color){ 218, 128, 218, 255 }, (Color){ 128, 218, 218, 255 }, (Color){ 128, 38, 218, 255 });
    packs_picture("pack_n_dx", (Color){ 38, 127, 218, 255 }, (Color){ 218, 127, 218, 255 }, (Color){ 128, 37, 218, 255 }, (Color){ 128, 217, 218, 255 });
    packs_picture("pack_orm", (Color){ 255, 255, 0, 255 }, (Color){ 255, 90, 0, 255 }, (Color){ 120, 200, 255, 255 }, (Color){ 255, 60, 255, 255 });
    packs_picture("pack_mask", (Color){ 0, 255, 0, 0 }, (Color){ 0, 255, 0, 165 }, (Color){ 255, 120, 0, 55 }, (Color){ 255, 255, 0, 195 });
    packs_picture("pack_gloss", GREY(0), GREY(165), GREY(55), GREY(195));
    packs_picture("pack_metal", GREY(0), GREY(0), WHITE, WHITE);
    packs_picture("pack_ao", WHITE, WHITE, GREY(120), WHITE);
    for (int i = 0; i < 3; i++) {
        SurfaceMaterial m = matte();
        m.metallic = 1;
        SET(normal_map, i ? "pack_n_dx" : "pack_n");
        m.normal_directx = i > 0;
        if (i < 2) SET(packed_map, i ? "pack_mask" : "pack_orm");
        else { SET(roughness_map, "pack_gloss"); m.roughness_inverted = true; SET(metallic_map, "pack_metal"); SET(occlusion_map, "pack_ao"); }
        if (i == 1) m.packed_layout = PACKED_UNITY_MASK;
        card(TextFormat("pack_%d", i), &m, (Vector3){ (float)(i - 1) * 2.2f, 0, 0 });
    }
    look((Vector3){ 0, 0, 60 }, (Vector3){ 0 }, 6);        // from far, so that all three are seen from the same side
}
static void packs_check(void) {
    CHECK(Material_PicturesLeft() == 0, "%d pictures are not ready", Material_PicturesLeft());
    for (int k = 0; k < 4; k++) {
        float x = k & 1 ? 0.5f : -0.5f, y = k & 2 ? -0.5f : 0.5f;
        Vector3 c[3];
        for (int i = 0; i < 3; i++) c[i] = at((Vector3){ (float)(i - 1) * 2.2f + x, y, 0 });
        CHECK(c[0].x > 8, "square %d is black", k);
        for (int i = 1; i < 3; i++) CHECK(Vector3Distance(c[0], c[i]) < 14, "square %d: %.0f %.0f %.0f, but %.0f %.0f %.0f from pack %d", k, RGB(c[0]), RGB(c[i]), i);
    }
}

static void maps_build(void) {
    sky(SKY_COLOR, 1)->color = GREY(128);
    sun(0, (Vector3){ 0, -1, 0 })->ambient = BLACK;
    picture("dark_left", BLACK, WHITE, BLACK, WHITE);
    picture("colours", (Color){ 255, 0, 0, 255 }, (Color){ 0, 255, 0, 255 }, (Color){ 0, 0, 255, 255 }, WHITE);
    picture("packed", (Color){ 0, 255, 0, 255 }, (Color){ 255, 255, 0, 255 }, (Color){ 255, 255, 255, 255 }, (Color){ 255, 0, 255, 255 });
    SurfaceMaterial m = matte();
    SET(occlusion_map, "dark_left");
    card("occlusion", &m, (Vector3){ -3.3f, 0, 0 });
    m = matte();
    m.albedo = BLACK; m.emission = WHITE; m.emission_strength = 1;
    SET(emission_map, "colours");
    card("emission", &m, (Vector3){ -1.1f, 0, 0 });
    m = matte();
    m.albedo = GREY(100);
    m.detail_tiling = (Vector2){ 1, 1 };
    SET(detail_map, "dark_left");
    card("detail", &m, (Vector3){ 1.1f, 0, 0 });
    m = matte();
    SET(packed_map, "packed");
    m.metallic = 1;
    card("packed", &m, (Vector3){ 3.3f, 0, 0 });
    look((Vector3){ 0, 0, 7 }, (Vector3){ 0 }, 45);
}
static void maps_check(void) {
    float dark = at((Vector3){ -3.8f, 0, 0 }).x, open = at((Vector3){ -2.8f, 0, 0 }).x;
    CHECK(dark < 12 && open > 115, "occlusion map: %.0f in the crease, %.0f outside", dark, open);
    Vector3 r = at((Vector3){ -1.6f, 0.5f, 0 }), g = at((Vector3){ -0.6f, 0.5f, 0 }), b = at((Vector3){ -1.6f, -0.5f, 0 });
    CHECK(r.x > 240 && r.y < 20 && g.y > 240 && g.x < 20 && b.z > 240 && b.x < 20, "emission map: %.0f %.0f %.0f, %.0f %.0f %.0f, %.0f %.0f %.0f", RGB(r), RGB(g), RGB(b));
    float low = at((Vector3){ 0.6f, 0, 0 }).x, high = at((Vector3){ 1.6f, 0, 0 }).x;
    CHECK(low < 12 && high > 90, "detail map: %.0f under black, %.0f under white", low, high);
    float hid = at((Vector3){ 2.8f, 0.5f, 0 }).x, seen = at((Vector3){ 3.8f, 0.5f, 0 }).x;
    CHECK(hid < 12 && seen > 115, "packed map's occlusion: %.0f and %.0f", hid, seen);
}

static void metal_build(void) {                   // lit by the sun alone: metal has no colour of its own to show, matte things do
    sun(1, (Vector3){ -1, 0, -1 })->ambient = BLACK;
    picture("dark_left", BLACK, WHITE, BLACK, WHITE);
    picture("packed", (Color){ 0, 255, 0, 255 }, (Color){ 255, 255, 0, 255 }, (Color){ 255, 255, 255, 255 }, (Color){ 255, 0, 255, 255 });
    SurfaceMaterial m = matte();
    m.metallic = 1; m.roughness = 0.3f;
    SET(metallic_map, "dark_left");
    card("metal", &m, (Vector3){ -1.2f, 0, 0 });
    m = matte();
    m.metallic = 1;
    SET(packed_map, "packed");
    card("packed", &m, (Vector3){ 1.2f, 0, 0 });
    look((Vector3){ 0, 0, 5 }, (Vector3){ 0 }, 45);
}
static void metal_check(void) {
    float plain = at((Vector3){ -1.7f, 0, 0 }).x, metal = at((Vector3){ -0.7f, 0, 0 }).x;
    CHECK(plain > 130 && metal < 60, "metallic map: %.0f where black, %.0f where white", plain, metal);
    plain = at((Vector3){ 1.7f, 0.5f, 0 }).x; metal = at((Vector3){ 1.7f, -0.5f, 0 }).x;
    CHECK(plain > 130 && metal < 60, "packed map's metal: %.0f where black, %.0f where white and smooth", plain, metal);
}

static void relief_build(void) {                  // a height map that is black all over: the picture lies 0.2 m below the card
    sun(0, (Vector3){ 0, -1, 0 })->ambient = BLACK;
    picture("colours", (Color){ 255, 0, 0, 255 }, (Color){ 0, 255, 0, 255 }, (Color){ 0, 0, 255, 255 }, WHITE);
    picture("deep", BLACK, BLACK, BLACK, BLACK);
    SurfaceMaterial m = matte();
    m.albedo = BLACK; m.emission = WHITE; m.emission_strength = 1; m.height_depth = 0.2f;
    SET(emission_map, "colours");
    SET(height_map, "deep");
    card("relief", &m, (Vector3){ 0 });
    look((Vector3){ 40, 40, 40 }, (Vector3){ 0 }, 3);
}
static void relief_check(void) {                  // seen along (-1, -1, -1), its middle shows 0.2 m up and to the right
    Vector3 a = at((Vector3){ 0.12f, 0.28f, 0 }), b = at((Vector3){ 0.28f, 0.28f, 0 }), c = at((Vector3){ 0.12f, 0.12f, 0 }), d = at((Vector3){ 0.28f, 0.12f, 0 });
    CHECK(a.x > 200 && a.y < 50 && b.y > 200 && b.x < 50 && c.z > 200 && c.x < 50 && d.x > 200 && d.y > 200 && d.z > 200,
          "relief: %.0f %.0f %.0f, %.0f %.0f %.0f, %.0f %.0f %.0f, %.0f %.0f %.0f around the middle, wanted red, green, blue, white", RGB(a), RGB(b), RGB(c), RGB(d));
}

static void coat_build(void) {                    // black and rough, with and without a clear layer; the sun from the camera
    sun(1, (Vector3){ 0, 0, -1 })->ambient = BLACK;
    SurfaceMaterial m = matte();
    m.albedo = BLACK; m.clear_coat_roughness = 0.2f;
    for (int i = 0; i < 2; i++) {
        char path[640];
        m.clear_coat = (float)i;
        snprintf(path, sizeof path, "%s/coat_%d.mat", dir, i);
        Material_Save(&m, path);
        thing("gen:ball", TextFormat("coat_%d.mat", i), (Vector3){ (float)i * 2.2f - 1.1f, 0, 0 }, (Vector3){ 2, 2, 2 });
    }
    look((Vector3){ 0, 0, 20 }, (Vector3){ 0 }, 12);
}
static void coat_check(void) {
    float plain = at((Vector3){ -1.1f, 0, 1 }).x, coat = at((Vector3){ 1.1f, 0, 1 }).x, beside = at((Vector3){ 1.6f, 0, 0.866f }).x;
    CHECK(plain < 15 && coat > 180 && beside < 15, "clear coat: highlight %.0f, %.0f without the coat, %.0f beside it", coat, plain, beside);
}


static void grain_ball(const char *name, SurfaceMaterial m, float x, float y) {
    char path[640];
    snprintf(path, sizeof path, "%s/%s.mat", dir, name);
    Material_Save(&m, path);
    thing("gen:ball", TextFormat("%s.mat", name), (Vector3){ x, y, 0 }, (Vector3){ 2, 2, 2 });
}
static void grain_build(void) {                   // the sun from the camera. Top row: a plain metal ball, a brushed one, black cloth without and with sheen. Bottom: a plain, a very reflective, and a not at all reflective non-metal in a white sky
    sun(1, (Vector3){ 0, 0, -1 })->ambient = (Color){ 200, 200, 200, 255 };
    SurfaceMaterial m = matte();
    m.albedo = (Color){ 90, 90, 90, 255 }; m.metallic = 1; m.roughness = 0.3f; m.specular_aa = 0;
    grain_ball("grain_iso", m, -3.3f, 1.2f);
    m.anisotropy = 0.9f;
    grain_ball("grain_brushed", m, -1.1f, 1.2f);
    m = matte();
    m.albedo = BLACK; m.roughness = 0.8f;
    grain_ball("grain_cloth", m, 1.1f, 1.2f);
    m.sheen = 1; m.sheen_roughness = 0.4f;
    grain_ball("grain_velvet", m, 3.3f, 1.2f);
    m = matte();
    m.albedo = BLACK; m.roughness = 0.1f;
    grain_ball("grain_plain", m, -3.3f, -1.2f);
    m.ior = 2.4f;
    grain_ball("grain_bright", m, -1.1f, -1.2f);
    m.ior = 1.0f;
    grain_ball("grain_dull", m, 1.1f, -1.2f);
    look((Vector3){ 0, 0, 30 }, (Vector3){ 0 }, 17);
}
static float grain_lum(Vector3 p) { Vector3 c = at(p); return (c.x + c.y + c.z) / 3.0f; }
static void grain_check(void) {
    const float r = 0.7f, z = sqrtf(1 - r * r);                    // well away from the highlight: a stretched one reaches out here
    float iso = grain_lum((Vector3){ -3.3f + r, 1.2f, z }) + grain_lum((Vector3){ -3.3f, 1.2f + r, z });
    float brushed = grain_lum((Vector3){ -1.1f + r, 1.2f, z }) + grain_lum((Vector3){ -1.1f, 1.2f + r, z });
    CHECK(brushed > iso + 30, "grain: well away from the highlight the plain ball is %.0f, the brushed one %.0f", iso, brushed);
    const float s = sinf(1.2f), c = cosf(1.2f);                       // near the edge, where it turns away
    float plain = grain_lum((Vector3){ 1.1f + s, 1.2f, c }), velvet = grain_lum((Vector3){ 3.3f + s, 1.2f, c });
    CHECK(velvet > plain + 25, "sheen: the rim is %.0f with it, %.0f without", velvet, plain);
    float p = grain_lum((Vector3){ -3.3f, -1.2f + 0.7f, sqrtf(1 - 0.49f) }), b = grain_lum((Vector3){ -1.1f, -1.2f + 0.7f, sqrtf(1 - 0.49f) }), d = grain_lum((Vector3){ 1.1f, -1.2f + 0.7f, sqrtf(1 - 0.49f) });
    CHECK(b > p * 2.5f && p > d + 2, "index of refraction: the sky in the ball is %.0f at 1.5, %.0f at 2.4, %.0f at 1", p, b, d);
}

static void leaf_build(void) {                    // the sun behind two cards, shadows on
    CLight *l = sun(1, (Vector3){ 0, 0, 1 });
    l->ambient = BLACK;
    l->shadows = SHADOWS_HARD;
    l->shadow_strength = 1;
    for (int i = 0; i < 2; i++) {
        SurfaceMaterial m = matte();
        m.double_sided = true;
        m.translucency = (float)i;
        card(i ? "leaf" : "board", &m, (Vector3){ (float)i * 2.2f - 1.1f, 0, 0 });
    }
    look((Vector3){ 0, 0, 5 }, (Vector3){ 0 }, 45);
}
static void leaf_check(void) {
    float board = at((Vector3){ -1.1f, 0, 0 }).x, leaf = at((Vector3){ 1.1f, 0, 0 }).x;
    CHECK(board < 10 && leaf > 200, "lit from behind: %.0f with translucency, %.0f without", leaf, board);
}

static float bake_detail;
static void turn(CModel *m, Vector3 axis, float degrees);
// Bakes a box of light around a place, there and then
static CLightVolume *bake(const char *name, Vector3 at, Vector3 size, float spacing) {
    Entity e = Scene_Create(w, "Volume", ENTITY_NULL);
    CLightVolume *v = add(e, "LightVolume", &CLightVolumeType);
    v->size = size;
    v->spacing = spacing;
    v->detail = bake_detail;
    Scene_SetWorldPosition(w, e, at);
    Scene_UpdateTransforms(w);
    char path[640];
    snprintf(path, sizeof path, "%s/%s.light", dir, name);
    LightBake *b = LightBake_Start(w, models, NULL, e);
    CHECK(b != NULL, "the bake does not start");
    double t = GetTime();
    while (LightBake_Step(b, 100) < 1) {}
    if (timing) printf("%s: baked %d triangles in %.2f s\n", name, LightBake_Triangles(b), GetTime() - t);
    CHECK(LightBake_Finish(b, path), "cannot write %s", path);
    LightBake_Free(b);
    snprintf(v->data, sizeof v->data, "%s.light", name);
    return v;
}

static void walls(const char *left, const char *rest) {      // a closed room, 8 x 6 x 8 m inside; the camera's side is seen through from outside
    thing("gen:box", left, (Vector3){ -4.5f, 0, 0 }, (Vector3){ 1, 8, 10 });
    thing("gen:box", rest, (Vector3){ 4.5f, 0, 0 }, (Vector3){ 1, 8, 10 });
    thing("gen:box", rest, (Vector3){ 0, 0, 4.5f }, (Vector3){ 8, 8, 1 });
    thing("gen:box", rest, (Vector3){ 0, 0, -4.5f }, (Vector3){ 8, 8, 1 });
    thing("gen:box", rest, (Vector3){ 0, 3.5f, 0 }, (Vector3){ 8, 1, 8 });
    thing("gen:box", rest, (Vector3){ 0, -3.5f, 0 }, (Vector3){ 8, 1, 8 });
}

static void closed_build(void) {                  // a bright even sky; a shut room beside an open place, both baked
    CSky *s = sky(SKY_COLOR, 1);
    s->color = s->ground = GREY(128);
    sun(0, (Vector3){ 0, -1, 0 })->ambient = RED;
    const char *white = material("white_matte", WHITE, 0, 1), *mirror = material("mirror", WHITE, 1, 0);
    walls(white, white);
    thing("gen:ball", white, (Vector3){ -1.2f, 0, 0 }, (Vector3){ 2, 2, 2 });
    thing("gen:ball", mirror, (Vector3){ 1.2f, 0, 0 }, (Vector3){ 2, 2, 2 });
    bake("closed", (Vector3){ 0 }, (Vector3){ 9, 7, 9 }, 1);
    look((Vector3){ 0, 0, 3.9f }, (Vector3){ 0 }, 60);
}
static void closed_check(void) {
    Vector3 c = at((Vector3){ -1.2f, 0, 1 }), m = at((Vector3){ 1.2f, 0, 1 }), wall = at((Vector3){ 0, 1.6f, -4 });
    CHECK(c.x < 6 && m.x < 6 && wall.x < 6, "in a shut room: matte %.0f, mirror %.0f, wall %.0f, wanted dark", c.x, m.x, wall.x);
}

static void open_build(void) {                    // the same light from everywhere, baked: white gives all of it back
    even_build();
    bake("open", (Vector3){ 0 }, (Vector3){ 14, 4, 4 }, 0.5f);
}
static void open_check(void) {
    Vector3 c = at((Vector3){ 2.2f, 0, 1 }), d = at((Vector3){ 4.4f, 0, 1 }), m = at((Vector3){ -4.4f, 0, 1 });
    CHECK(c.x > 112 && c.x < 134 && d.x > 112 && d.x < 134 && fabsf(c.x - c.y) < 4, "baked in the open: %.0f %.0f, wanted near 128", c.x, d.x);
    CHECK(m.x > 100 && m.x < 134, "its mirror: %.0f", m.x);
}

static void lamp_build(void) {                    // a baked lamp in a shut room with one red wall, a post in its way
    sun(0, (Vector3){ 0, -1, 0 })->ambient = BLACK;
    const char *white = material("pale_matte", (Color){ 200, 200, 200, 255 }, 0, 1), *red = material("red_matte", (Color){ 230, 0, 0, 255 }, 0, 1);
    walls(red, white);
    thing("gen:ball", white, (Vector3){ -2.6f, -1.5f, 0 }, (Vector3){ 1, 1, 1 });
    thing("gen:box", white, (Vector3){ 1.5f, -1.5f, 0 }, (Vector3){ 1, 3, 1 });
    Entity e = Scene_Create(w, "Lamp", ENTITY_NULL);
    CLight *l = add(e, "Light", &CLightType);
    l->type = LIGHT_POINT;
    l->color = WHITE;
    l->intensity = 2;
    l->range = 20;
    l->baked = true;
    Scene_SetWorldPosition(w, e, (Vector3){ -0.8f, 0, 0 });
    bake("lamp", (Vector3){ 0 }, (Vector3){ 9, 7, 9 }, 0.5f);
    look((Vector3){ 0, 1.5f, 3.9f }, (Vector3){ 0, -1.2f, 0 }, 75);
}
static void lamp_check(void) {
    CHECK(Lighting_Count() == 0, "%d lamps are still drawn", Lighting_Count());
    Vector3 lit = at((Vector3){ 0, -3, 0 }), dark = at((Vector3){ 3, -3, 0 }), ball = at((Vector3){ -2.95f, -1.5f, 0.35f });
    CHECK(lit.x > 60 && dark.x > 3 && lit.x > dark.x * 1.8f, "a baked lamp: floor %.0f under it, %.0f behind the post", lit.x, dark.x);
    CHECK(ball.x > ball.y * 1.15f && ball.y > 5, "a white ball by the red wall: %.0f %.0f %.0f", RGB(ball));
}

static void sharp_build(void) {                   // the same, with fine light on the surfaces
    bake_detail = 0.05f;
    lamp_build();
    bake_detail = 0;
}
static void sharp_check(void) {
    // The post's shadow on the floor, 3 m from the middle, ends at z = 1.06
    const Vector3 in = at((Vector3){ 3, -3, 0.85f }), out = at((Vector3){ 3, -3, 1.3f }), lit = at((Vector3){ 0, -3, 0 }), wall = at((Vector3){ -1, 0.5f, -4 });
    CHECK(out.x > in.x * 1.3f, "the edge of a baked shadow: %.0f inside, %.0f half a metre on", in.x, out.x);
    CHECK(lit.x > 60 && wall.x > 60, "in the light: floor %.0f, wall %.0f", lit.x, wall.x);
}

static void yard_build(void) {                    // things on the ground under an even sky, in a box that is turned
    bake_detail = 0.05f;
    CSky *k = sky(SKY_COLOR, 1);
    k->color = GREY(200); k->ground = GREY(60);
    sun(0, (Vector3){ 0, -1, 0 });
    const char *white = material("yard_matte", GREY(200), 0, 1);
    thing("gen:box", white, (Vector3){ 0, -0.5f, 0 }, (Vector3){ 12, 1, 12 });
    turn(thing("gen:box", white, (Vector3){ -1.5f, 0.75f, 0 }, (Vector3){ 1.5f, 1.5f, 1.5f }), (Vector3){ 0, 1, 0 }, 25);
    thing("gen:ball", white, (Vector3){ 1, 0.7f, 0.5f }, (Vector3){ 1.4f, 1.4f, 1.4f });
    for (int i = 0; i < 5; i++) thing("gen:box", white, (Vector3){ 3.2f, 0.1f + 0.2f * (float)i, 0.8f - 0.3f * (float)i }, (Vector3){ 1.6f, 0.2f, 0.3f });
    thing("gen:box", white, (Vector3){ -1, 1, -2.5f }, (Vector3){ 8, 2, 0.2f });
    CLightVolume *v = bake("yard", (Vector3){ 0, 1, 0 }, (Vector3){ 10, 4, 8 }, 1);
    (void)v;
    bake_detail = 0;
    look((Vector3){ 1, 3.2f, 5.5f }, (Vector3){ 0.4f, 0.4f, 0 }, 55);
}
static void yard_check(void) {
    const Vector3 open_ = at((Vector3){ 0, 0, 3 }), under = at((Vector3){ 1, 0, 0.95f }), corner = at((Vector3){ 0.2f, 0.02f, -2.38f });
    CHECK(open_.x > 140 && under.x < open_.x * 0.6f && corner.x < open_.x * 0.95f, "in the open %.0f, under a ball %.0f, in a corner %.0f", open_.x, under.x, corner.x);
}

static CLight *lamp(int type, Vector3 at, Color c, float intensity, float range) {
    Entity e = Scene_Create(w, "Lamp", ENTITY_NULL);
    Scene_SetWorldPosition(w, e, at);
    CLight *l = add(e, "Light", &CLightType);
    l->type = type; l->color = c; l->intensity = intensity; l->range = range;
    return l;
}
static void down(void) {                          // the lamp made last looks at the floor
    ComponentId id = World_FindComponent(w, "Light");
    Entity last = ENTITY_NULL;
    for (Query q = World_Query(w, &id, 1); Query_Next(&q);) if (((const CLight *)q.data[0])->type != LIGHT_DIRECTIONAL && q.entity > last) last = q.entity;
    CTransform *t = World_GetRaw(w, last, World_FindComponent(w, "Transform"));
    t->rotation = QuaternionFromAxisAngle((Vector3){ 1, 0, 0 }, -PI / 2);
}

// 900 lamps over a floor far from the world's middle: each lights its own spot in its own colour
#define MANY_AT(x, z) ((Vector3){ 4003.0f + (float)(x) * 3, 0, -2997.0f - (float)(z) * 3 })
static Color many_color(int x, int z) { return (Color){ (x + z) % 3 == 0 ? 255 : 0, (x + z) % 3 == 1 ? 255 : 0, (x + z) % 3 == 2 ? 255 : 0, 255 }; }
static void many_build(void) {
    sun(0, (Vector3){ 0, -1, 0 })->ambient = BLACK;
    thing("gen:box", material("white_matte", WHITE, 0, 1), Vector3Add(MANY_AT(0, 15), (Vector3){ 0, -0.1f, 0 }), (Vector3){ 200, 0.2f, 200 });
    for (int z = 0; z < 30; z++)
        for (int x = -15; x < 15; x++) lamp(LIGHT_POINT, Vector3Add(MANY_AT(x, z), (Vector3){ 0, 1, 0 }), many_color(x + 15, z), 1, 1.8f);
    look(Vector3Add(MANY_AT(0, 0), (Vector3){ 0, 9, 9 }), Vector3Add(MANY_AT(0, 4), (Vector3){ 0, 0, 0 }), 60);
}
static void many_check(void) {
    CHECK(Lighting_Count() == 900, "%d lamps, wanted 900", Lighting_Count());
    int bad = 0, seen = 0;
    for (int z = 0; z < 12; z++)
        for (int x = -4; x <= 4; x++) {
            Vector3 c = at(MANY_AT(x, z)), dark = at(Vector3Add(MANY_AT(x, z), (Vector3){ 1.5f, 0, 1.5f }));
            Color k = many_color(x + 15, z);
            float on = k.r ? c.x : k.g ? c.y : c.z, off = c.x + c.y + c.z - on;
            seen++;
            if (on < 84 || on > 112 || off > 3 || dark.x + dark.y + dark.z > 3) { if (!bad++) printf("  %d %d: %.0f, others %.0f, between %.0f %.0f %.0f\n", x, z, on, off, RGB(dark)); }    // 255 * 0.96 * (1 - (1 / 1.8)^4)^2 / 2 = 100
        }
    CHECK(bad == 0, "%d of %d lamps do not light their spot", bad, seen);
}

// Each kind of lamp, and a shadow
static void kinds_build(void) {
    sun(0, (Vector3){ 0, -1, 0 })->ambient = BLACK;
    const char *white = material("white_matte", WHITE, 0, 1);
    thing("gen:box", white, (Vector3){ 0, -0.1f, 0 }, (Vector3){ 30, 0.2f, 30 });
    lamp(LIGHT_SPOT, (Vector3){ -4, 2, 0 }, (Color){ 255, 0, 0, 255 }, 3, 6)->spot_angle = 60;
    down();
    lamp(LIGHT_AREA, (Vector3){ 0, 1, 0 }, (Color){ 0, 255, 0, 255 }, 1, 3)->area_size = (Vector2){ 3, 1 };
    down();
    CLight *l = lamp(LIGHT_POINT, (Vector3){ 6, 2, 0 }, WHITE, 3, 8);
    l->cast_shadows = true;
    l->shadow_strength = 1;
    l->range = 4;
    thing("gen:box", white, (Vector3){ 6, 1, 0 }, (Vector3){ 1, 0.1f, 1 });
    look((Vector3){ 1, 9, 7 }, (Vector3){ 1, 0, 0 }, 60);
}
static void kinds_check(void) {
    Vector3 spot = at((Vector3){ -4, 0, 0 }), rim = at((Vector3){ -4, 0, 1.5f });
    CHECK(spot.x > 135 && spot.x < 155 && spot.y < 8 && rim.x < 3, "a spot light: %.0f %.0f %.0f in it, %.0f beside it", RGB(spot), rim.x);
    Vector3 mid = at((Vector3){ 0, 0, 0 }), end = at((Vector3){ 1.3f, 0, 0 }), off = at((Vector3){ 0, 0, 3.6f });
    CHECK(mid.y > 100 && fabsf(end.y - mid.y) < 8 && off.y < 3, "a panel: %.0f under it, %.0f at its end, %.0f far off", mid.y, end.y, off.y);
    Vector3 lit = at((Vector3){ 7.6f, 0, 0 }), dark = at((Vector3){ 6, 0, 0.8f });
    CHECK(lit.x > 50 && dark.x < 6, "a lamp's shadow: %.0f beside it, %.0f in it", lit.x, dark.x);
}

static CPostFx *mist(float density) {             // and nothing else that changes the picture
    CPostFx *p = add(Scene_Create(w, "Post", ENTITY_NULL), "PostFx", &CPostFxType);
    p->tonemap = TONEMAP_NONE;
    p->bloom = false;
    p->mist = true;
    p->mist_density = density;
    p->mist_color = WHITE;
    p->mist_glow = p->mist_height = p->mist_patches = 0;
    return p;
}
static void mist_box(Vector3 at_, Vector3 size, float density, Color c) {
    Entity e = Scene_Create(w, "Mist", ENTITY_NULL);
    Scene_SetWorldPosition(w, e, at_);
    CMistVolume *v = add(e, "MistVolume", &CMistVolumeType);
    v->size = size; v->density = density; v->color = c; v->blend = 0;
}

// Even air before a black wall 10 metres off, under a flat light: exp(-density * way) of the wall is left. A box adds red, another clears
static void mist_build(void) {
    sun(0, (Vector3){ 0, -1, 0 })->ambient = (Color){ 200, 200, 200, 255 };
    thing("gen:box", material("black", BLACK, 0, 1), (Vector3){ 0, 0, -10.5f }, (Vector3){ 40, 40, 1 });
    mist(0.1f);
    mist_box((Vector3){ 3, 0, -8 }, (Vector3){ 2, 2, 2 }, 0.5f, RED);
    mist_box((Vector3){ -3, 0, -5 }, (Vector3){ 3, 3, 10 }, -1, WHITE);
    look((Vector3){ 0 }, (Vector3){ 0, 0, -1 }, 60);
}
static void mist_check(void) {
    Vector3 mid = at((Vector3){ 0, 0, -10 }), up = at((Vector3){ 0, 4, -10 }), red = at((Vector3){ 3, 0, -8 }), clear = at((Vector3){ -3.8f, 0, -10 });
    float want = 200 * (1 - expf(-1)), slant = 200 * (1 - expf(-1.077f));
    CHECK(fabsf(mid.x - want) < 6 && fabsf(up.x - slant) < 6, "even mist: %.0f and %.0f, wanted %.0f and %.0f", mid.x, up.x, want, slant);
    CHECK(red.x > red.y * 1.25f && red.x > mid.x, "a red box: %.0f %.0f %.0f", RGB(red));
    CHECK(clear.x < mid.x * 0.75f, "a clear box: %.0f, beside it %.0f", clear.x, mid.x);
}

static void box_build(void) {                     // no mist but in a box, further off than the mist's distance
    sun(0, (Vector3){ 0, -1, 0 })->ambient = (Color){ 200, 200, 200, 255 };
    thing("gen:box", material("black", BLACK, 0, 1), (Vector3){ 0, 0, -310.5f }, (Vector3){ 400, 400, 1 });
    mist(0);
    mist_box((Vector3){ 0, 0, -300 }, (Vector3){ 60, 60, 10 }, 0.1f, WHITE);
    look((Vector3){ 0 }, (Vector3){ 0, 0, -1 }, 60);
}
static void box_check(void) {
    Vector3 in = at((Vector3){ 0, 0, -300 }), out = at((Vector3){ 60, 0, -300 });
    CHECK(fabsf(in.x - 126) < 6 && out.x < 3, "a far box: %.0f, wanted 126; beside it %.0f", in.x, out.x);
}

// A spot light's cone, and the shadow a slab leaves in it; the sun past a wall with a gap
static void cone_build(void) {
    sun(0, (Vector3){ 0, -1, 0 })->ambient = BLACK;
    thing("gen:box", material("black", BLACK, 0, 1), (Vector3){ 0, 0, -6 }, (Vector3){ 60, 60, 1 });
    CLight *l = lamp(LIGHT_SPOT, (Vector3){ 0, 3, 0 }, WHITE, 20, 12);
    l->spot_angle = 50; l->cast_shadows = true; l->shadow_strength = 1;
    down();
    thing("gen:box", material("black", BLACK, 0, 1), (Vector3){ 0.6f, 1, 0 }, (Vector3){ 1.2f, 0.1f, 3 });
    mist(0.05f);
    look((Vector3){ 0, 0, 9 }, (Vector3){ 0 }, 60);
}
static void cone_check(void) {
    Vector3 in = at((Vector3){ -0.7f, -1, 0 }), out = at((Vector3){ -3.5f, 0, 0 }), dark = at((Vector3){ 0.8f, -1, 0 });
    CHECK(in.x > 12 && out.x < in.x * 0.2f && dark.x < in.x * 0.35f, "a spot light's cone: %.0f in it, %.0f beside it, %.0f in its shadow", in.x, out.x, dark.x);
}

static void shafts_build(void) {                  // nothing to check: the picture. Trunks in low sun, mist on the ground, a lamp
    CSky *s = sky(SKY_GRADIENT, 0.4f);
    s->color = (Color){ 150, 150, 150, 255 }; s->top = (Color){ 96, 130, 176, 255 }; s->ground = (Color){ 60, 56, 48, 255 };
    CLight *l = sun(1.5f, (Vector3){ 0.35f, -0.42f, 1 });
    l->color = (Color){ 255, 214, 160, 255 }; l->shadow_distance = 120; l->shadow_strength = 1;
    thing("gen:box", material("moss", (Color){ 72, 84, 50, 255 }, 0, 0.95f), (Vector3){ 0, -0.1f, 0 }, (Vector3){ 120, 0.2f, 120 });
    const char *bark = material("bark", (Color){ 70, 54, 42, 255 }, 0, 0.9f), *leaf = material("leaves", (Color){ 60, 92, 40, 255 }, 0, 0.9f);
    for (int i = 0; i < 70; i++) {
        float a = (float)i * 2.399963f, r = 3.5f + sqrtf((float)i) * 3.2f, x = cosf(a) * r, z = sinf(a) * r - 12;
        if (fabsf(x) < 1.8f && z > -8) continue;
        thing("gen:box", bark, (Vector3){ x, 4, z }, (Vector3){ 0.5f + (float)(i % 3) * 0.12f, 8, 0.5f + (float)(i % 3) * 0.12f });
        thing("gen:ball", leaf, (Vector3){ x, 9.2f, z }, (Vector3){ 4.4f, 3.6f, 4.4f });
    }
    lamp(LIGHT_POINT, (Vector3){ 3.2f, 1.6f, 1.5f }, (Color){ 255, 150, 70, 255 }, 5, 6);
    CPostFx *p = mist(0.035f);
    p->tonemap = TONEMAP_ACES; p->mist_glow = 0.6f; p->mist_height = 6; p->mist_patches = 0.5f; p->mist_distance = 60; p->mist_light = 0.55f;
    look((Vector3){ 1.2f, 1.7f, 11 }, (Vector3){ -0.4f, 2.8f, 0 }, 62);
}
static const char *skin(const char *name, Color c, float amount, float radius) {
    static char file[4][64];
    static int k;
    char path[640], *f = file[k++ & 3];
    SurfaceMaterial m;
    Material_Defaults(&m);
    m.albedo = c; m.roughness = 0.45f; m.subsurface = amount; m.subsurface_radius = radius;
    snprintf(f, sizeof file[0], "%s.mat", name);
    snprintf(path, sizeof path, "%s/%s", dir, f);
    Material_Save(&m, path);
    return f;
}
// Two balls lit from the side, one with light under its surface: past the edge of the light it glows red, and is as bright where it is lit
static void skin_build(void) {
    sun(1, (Vector3){ 1, 0, 0 })->ambient = BLACK;
    thing("gen:ball", skin("plain", (Color){ 200, 200, 200, 255 }, 0, 1), (Vector3){ -1.2f, 1.1f, 0 }, (Vector3){ 2, 2, 2 });
    thing("gen:ball", skin("skin", (Color){ 200, 200, 200, 255 }, 1, 0.25f), (Vector3){ 1.2f, -1.1f, 0 }, (Vector3){ 2, 2, 2 });
    look((Vector3){ 0, 0, 6 }, (Vector3){ 0 }, 45);
}
static void skin_check(void) {
    float a = 80 * DEG2RAD, b = 97 * DEG2RAD;                // from the light's side to the edge and a little past it
    Vector3 edge0 = at((Vector3){ -1.2f - cosf(b), 1.1f, sinf(b) }), edge = at((Vector3){ 1.2f - cosf(b), -1.1f, sinf(b) }), lit = at((Vector3){ 1.2f - cosf(a - 0.6f), -1.1f, sinf(a - 0.6f) });
    CHECK(edge0.x < 4 && edge.x > 15 && edge.x > edge.z * 3, "past the light's edge: %.0f %.0f %.0f, without %.0f", RGB(edge), edge0.x);
    Vector3 lit0 = at((Vector3){ -1.2f - cosf(a - 0.6f), 1.1f, sinf(a - 0.6f) });
    CHECK(lit.y > lit0.y * 0.9f && lit.x < lit0.x * 1.35f && lit.x >= lit.z, "in the light: %.0f %.0f %.0f", RGB(lit));
}

static void heads_build(void) {                   // nothing to check: the picture. The same head without and with it
    sky(SKY_COLOR, 0)->color = (Color){ 26, 28, 34, 255 };
    CLight *l = sun(1.15f, (Vector3){ 0.9f, -0.35f, -0.35f });
    l->ambient = (Color){ 26, 30, 40, 255 }; l->shadows = SHADOWS_OFF;
    Color c = { 224, 172, 146, 255 };
    thing("gen:head", skin("head_plain", c, 0, 1), (Vector3){ -0.1f, 0, 0 }, (Vector3){ 1, 1, 1 });
    thing("gen:head", skin("head_skin", c, 1, 0.012f), (Vector3){ 0.1f, 0, 0 }, (Vector3){ 1, 1, 1 });
    look((Vector3){ 0, 0.01f, 0.72f }, (Vector3){ 0, 0, 0 }, 23);
}
static void town_build(void) {                    // nothing to check: the picture. A town at night, a lamp at every corner
    CSky *s = sky(SKY_GRADIENT, 0.25f);
    s->color = (Color){ 34, 40, 66, 255 }; s->top = (Color){ 6, 8, 20, 255 }; s->ground = (Color){ 8, 8, 12, 255 };
    sun(0.05f, (Vector3){ -0.5f, -0.6f, -0.6f });
    thing("gen:box", material("wet_street", (Color){ 70, 70, 76, 255 }, 0, 0.3f), (Vector3){ 0, -0.1f, -45 }, (Vector3){ 130, 0.2f, 130 });
    const char *wall = material("plaster", (Color){ 170, 160, 148, 255 }, 0, 0.9f);
    static const Color tone[4] = { { 255, 170, 90, 255 }, { 255, 205, 140, 255 }, { 110, 170, 255, 255 }, { 255, 90, 130, 255 } };
    for (int z = 0; z < 14; z++)
        for (int x = -7; x < 7; x++) {
            Vector3 c = { (float)x * 8 + 4, 0, -(float)z * 8 };
            float high = 2.5f + (float)((x * 7 + z * 5 + 70) % 5) * 1.1f;
            thing("gen:box", wall, Vector3Add(c, (Vector3){ 0, high / 2, 0 }), (Vector3){ 4.5f, high, 4.5f });
            for (int k = 0; k < 4; k++) lamp(LIGHT_POINT, Vector3Add(c, (Vector3){ k & 1 ? 2.8f : -2.8f, 1.6f, k & 2 ? 2.8f : -2.8f }), tone[(x * 3 + z + k / 2 + 21) % 4], 7, 6);
        }
    look((Vector3){ 0, 13, 17 }, (Vector3){ 1, 0, -14 }, 55);
}
static void show_build(void) {                    // nothing to check: the picture
    CSky *s = sky(SKY_GRADIENT, 1);
    s->color = (Color){ 186, 204, 222, 255 };
    CLight *l = sun(1.1f, (Vector3){ -0.5f, -0.55f, -0.6f });
    l->shadow_distance = 40;
    thing("gen:box", material("floor", (Color){ 120, 116, 110, 255 }, 0, 0.35f), (Vector3){ 0, -0.1f, 0 }, (Vector3){ 40, 0.2f, 40 });
    for (int i = 0; i < 6; i++) {
        char name[2][32];
        snprintf(name[0], 32, "gold_%d", i);
        snprintf(name[1], 32, "red_%d", i);
        thing("gen:ball", material(name[0], (Color){ 255, 200, 100, 255 }, 1, (float)i * 0.2f), (Vector3){ (float)i * 1.2f - 3, 1.6f, -0.6f }, (Vector3){ 1, 1, 1 });
        thing("gen:ball", material(name[1], (Color){ 190, 40, 30, 255 }, 0, (float)i * 0.2f), (Vector3){ (float)i * 1.2f - 3, 0.5f, 0.4f }, (Vector3){ 1, 1, 1 });
    }
    look((Vector3){ 0, 1.9f, 6.5f }, (Vector3){ 0, 0.9f, 0 }, 45);
}
static void show_check(void) {}

static CPostFx *post(void) {                      // changes nothing until something is switched on
    CPostFx *p = add(Scene_Create(w, "Post", ENTITY_NULL), "PostFx", &CPostFxType);
    p->tonemap = TONEMAP_NONE;
    p->bloom = false;
    return p;
}

static void crease_build(void) {                  // a floor, a wall and a box in flat light: only occlusion can darken anything
    sun(0, (Vector3){ 0, -1, 0 })->ambient = (Color){ 200, 200, 200, 255 };
    const char *white = material("white_matte", WHITE, 0, 1);
    char path[640];
    SurfaceMaterial glass;
    Material_Defaults(&glass);
    glass.albedo = (Color){ 0, 0, 0, 255 }; glass.emission = (Color){ 0, 200, 0, 255 }; glass.emission_strength = 1; glass.blend = MATERIAL_TRANSPARENT; glass.roughness = 1;
    snprintf(path, sizeof path, "%s/pane.mat", dir);
    Material_Save(&glass, path);
    thing("gen:box", white, (Vector3){ 0, -0.5f, 0 }, (Vector3){ 40, 1, 12 });
    thing("gen:box", white, (Vector3){ 0, 3, -6 }, (Vector3){ 40, 8, 1 });
    thing("gen:box", white, (Vector3){ 2, 0.5f, 0 }, (Vector3){ 1, 1, 1 });
    thing("gen:box", white, (Vector3){ 5, 2, 1 }, (Vector3){ 1, 3, 3 });      // its side shows, near the picture's edge
    thing("gen:card", "pane.mat", (Vector3){ -2.5f, 0.5f, -5 }, (Vector3){ 1.5f, 2, 1 });     // in front of the corner of floor and wall
    CPostFx *p = post();
    p->occlusion = true;
    look((Vector3){ 0, 2.5f, 7 }, (Vector3){ 0, 0.5f, -2 }, 50);
}
static void crease_check(void) {
    Vector3 open = at((Vector3){ 0, 0, 1 }), corner = at((Vector3){ 0, 0.03f, -5.47f }), wall = at((Vector3){ 0, 2, -5.5f });
    Vector3 foot = at((Vector3){ 2, 0, 0.55f }), top = at((Vector3){ 2, 1, 0 }), edge = at((Vector3){ 2, 0.97f, 0.5f }), pane = at((Vector3){ -2.5f, 0.02f, -5 });
    CHECK(open.x > 193 && wall.x > 193 && top.x > 193, "open places: floor %.0f, wall %.0f, box %.0f, wanted near 200", open.x, wall.x, top.x);
    CHECK(corner.x < 150 && corner.x > 40, "the corner: %.0f, wanted well under 200", corner.x);
    CHECK(foot.x < 175, "the foot of the box: %.0f, wanted under 175", foot.x);
    CHECK(edge.x > 180, "the box's free edge: %.0f, wanted near 200", edge.x);
    Vector3 side = at((Vector3){ 4.5f, 2, 2.35f });
    CHECK(side.x > 193, "a box's side by its free edge: %.0f, wanted near 200", side.x);
    CHECK(pane.y > 190, "a see-through pane over the corner: %.0f %.0f %.0f, wanted 200 of green", RGB(pane));
}

static void stripes(const char *name, Vector3 at_, float size) {     // black and white bars, standing
    static unsigned char bars[64 * 64 * 4];
    for (int i = 0; i < 64 * 64; i++) memset(bars + i * 4, (i % 64) / 4 & 1 ? 255 : 0, 3), bars[i * 4 + 3] = 255;
    char path[640];
    snprintf(path, sizeof path, "%s/bars.png", dir);
    Image img = { bars, 64, 64, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
    ExportImage(img, path);
    SurfaceMaterial m;
    Material_Defaults(&m);
    m.roughness = 1;
    snprintf(m.albedo_map, sizeof m.albedo_map, "bars.png");
    snprintf(path, sizeof path, "%s/%s", dir, name);
    Material_Save(&m, path);
    thing("gen:card", name, at_, (Vector3){ size, size, size });
}
static float contrast(Vector3 middle, float half) {     // between the lightest and darkest pixel along a line
    float lo = 255, hi = 0;
    for (int i = 0; i <= 60; i++) {
        float v = at(Vector3Add(middle, (Vector3){ half * ((float)i / 30.0f - 1), 0, 0 })).x;
        lo = fminf(lo, v); hi = fmaxf(hi, v);
    }
    return hi - lo;
}
static size_t scratch_in_use;
static Entity focus_target;
static size_t scratch_in_use;
static void focus_build(void) {                   // bars near, in focus and far, each as big on the screen
    sun(0, (Vector3){ 0, -1, 0 })->ambient = WHITE;
    stripes("bars.mat", (Vector3){ -0.9f, 0, -2 }, 0.7f);
    stripes("bars.mat", (Vector3){ 0, 0, -8 }, 2.8f);
    stripes("bars.mat", (Vector3){ 18, 0, -40 }, 14);
    CPostFx *p = post();
    p->focus = true;
    p->focus_distance = 2;                        // (the entity wins)
    p->focus_range = 2; p->focus_falloff = 3; p->focus_blur = 24;
    focus_target = Scene_Create(w, "Target", ENTITY_NULL);
    p->focus_on = focus_target;
    Scene_SetWorldPosition(w, focus_target, (Vector3){ 1, 1, -8 });
    look((Vector3){ 0 }, (Vector3){ 0, 0, -1 }, 50);
}
static void focus_check(void) {
    float near = contrast((Vector3){ -0.9f, 0, -2 }, 0.2f), mid = contrast((Vector3){ 0, 0, -8 }, 0.8f), far = contrast((Vector3){ 18, 0, -40 }, 4);
    CHECK(mid > 235, "bars in focus: contrast %.0f, wanted 255", mid);
    CHECK(near < 90, "bars too near: contrast %.0f, wanted a blur", near);
    CHECK(far < 90, "bars too far: contrast %.0f, wanted a blur", far);
    scratch_in_use = PostFx_ScratchBytes();
    CHECK(scratch_in_use > 0, "depth of field used no scratch images");
}

// Nothing switched on, for long enough that the scratch images the scene before it used are given back
static void idle_build(void) {
    sun(0, (Vector3){ 0, -1, 0 })->ambient = WHITE;
    thing("gen:card", material("white_matte", WHITE, 0, 1), (Vector3){ 0, 0, -4 }, (Vector3){ 2, 2, 1 });
    look((Vector3){ 0 }, (Vector3){ 0, 0, -1 }, 50);
}
static void idle_check(void) {
    CHECK(scratch_in_use > 0, "the scene before held no scratch images to give back");
    CHECK(PostFx_ScratchBytes() == 0, "%zu bytes of scratch images still held after 100 frames of nothing", PostFx_ScratchBytes());
}

static void depth_build(void) {                   // a Custom effect that shows the distance; an arm in front
    sun(0, (Vector3){ 0, -1, 0 })->ambient = WHITE;
    const char *white = material("white_matte", WHITE, 0, 1);
    thing("gen:card", white, (Vector3){ -3, 0, -5 }, (Vector3){ 2, 2, 1 });
    thing("gen:card", white, (Vector3){ 4, 0, -10 }, (Vector3){ 4, 4, 1 });
    Entity arm = Scene_Create(w, "Arm", ENTITY_NULL);
    CModel *m = add(arm, "Model", &CModelType);
    snprintf(m->path, sizeof m->path, "gen:card");
    snprintf(m->material, sizeof m->material, "%s", white);
    CTransform *t = World_GetRaw(w, arm, World_FindComponent(w, "Transform"));
    t->position = (Vector3){ 0, -0.3f, -1 };
    t->scale = (Vector3){ 0.3f, 0.3f, 0.3f };
    CViewModel *v = add(arm, "ViewModel", &CViewModelType);
    v->fov = 60;
    char path[640];
    snprintf(path, sizeof path, "%s/depth.postfx", dir);
    SaveFileText(path, "float4 effect(float2 uv) { float d = scene_depth(uv); return float4(d / 20.0, d > 1000.0 ? 1.0 : 0.0, S0(uv).b, 1.0); }\n");
    CPostEffect *e = add(Scene_Create(w, "Effect", ENTITY_NULL), "PostEffect", &CPostEffectType);
    e->kind = POSTEFFECT_CUSTOM;
    snprintf(e->shader, sizeof e->shader, "depth.postfx");
    look((Vector3){ 0 }, (Vector3){ 0, 0, -1 }, 60);
}
static void depth_check(void) {
    Vector3 a = at((Vector3){ -3, 0, -5 }), b = at((Vector3){ 4, 0, -10 }), back = at((Vector3){ 0, 2, -5 }), arm = at((Vector3){ 0, -0.3f, -1 });
    CHECK(fabsf(a.x - 63.75f) < 2 && a.y < 2, "a card 5 m away: %.0f, wanted 64", a.x);
    CHECK(fabsf(b.x - 127.5f) < 2 && b.y < 2, "a card 10 m away: %.0f, wanted 128", b.x);
    CHECK(back.x > 250 && back.y > 250, "the background: %.0f %.0f %.0f, wanted far", RGB(back));
    CHECK(arm.x < 2 && arm.z > 240, "first-person arms: %.0f %.0f %.0f, wanted distance 0", RGB(arm));
}

static void glow(const char *name, Color c, Vector3 at_, Vector3 size) {      // a box of one plain colour, whatever the light
    SurfaceMaterial m;
    Material_Defaults(&m);
    m.albedo = BLACK; m.roughness = 1; m.emission = c; m.emission_strength = 1;
    Material_Save(&m, TextFormat("%s/%s", dir, name));
    thing("gen:box", name, at_, size);
}
static void mirror_build(void) {                  // a mirror floor and a half rough one, with nothing but the screen to reflect
    sun(0, (Vector3){ 0, -1, 0 })->ambient = BLACK;
    thing("gen:box", material("mirror", WHITE, 1, 0), (Vector3){ -5, -0.5f, 0 }, (Vector3){ 10, 1, 20 });
    thing("gen:box", material("brushed", WHITE, 1, 0.35f), (Vector3){ 5, -0.5f, 0 }, (Vector3){ 10, 1, 20 });
    glow("glow_red.mat", (Color){ 255, 0, 0, 255 }, (Vector3){ -2, 1, -2 }, (Vector3){ 1.5f, 2, 0.5f });
    glow("glow_green.mat", (Color){ 0, 255, 0, 255 }, (Vector3){ 2, 1, -2 }, (Vector3){ 1.5f, 2, 0.5f });
    post()->screen_reflections = true;
    look((Vector3){ 0, 2, 6 }, (Vector3){ 0, 0.3f, -2 }, 50);
}
static void mirror_check(void) {
    // The floor shows a point where the line from the eye to the point's image below the floor meets it
    Vector3 eye = cam.position, low = { -2, -1, -1.75f }, high = { -2, -3.2f, -1.75f };
    Vector3 hit = at(Vector3Lerp(eye, low, eye.y / (eye.y - low.y))), miss = at(Vector3Lerp(eye, high, eye.y / (eye.y - high.y)));
    CHECK(hit.x > 235 && hit.y < 12, "the red box in the floor: %.0f %.0f %.0f", RGB(hit));
    CHECK(miss.x < 40, "above it in the floor: %.0f %.0f %.0f, wanted dark", RGB(miss));
    low.x = high.x = 2;
    Vector3 rough = at(Vector3Lerp(eye, low, eye.y / (eye.y - low.y)));
    CHECK(rough.y > 90 && rough.x < 12, "the green box in the brushed floor: %.0f %.0f %.0f", RGB(rough));
    Vector3 front = at((Vector3){ -2, 1, -1.75f });
    CHECK(front.x > 250 && front.y < 5, "the red box itself: %.0f %.0f %.0f", RGB(front));
}

static void rays_build(void) {                    // the sun low behind a wall
    sun(1, (Vector3){ 0, -0.05f, 1 })->ambient = BLACK;
    glow("black.mat", BLACK, (Vector3){ 2.2f, 0, -5 }, (Vector3){ 4, 1.5f, 0.2f });
    CPostFx *p = post();
    p->sun_rays = true;
    p->sun_rays_intensity = 1;
    look((Vector3){ 0 }, (Vector3){ 0, 0, -1 }, 60);
}
static void rays_check(void) {
    Vector3 near = at((Vector3){ 0.25f, 0.2f, -4.9f }), far = at((Vector3){ 4, -0.6f, -4.9f }), sky_ = at((Vector3){ 0, 0.25f, -5 });
    CHECK(near.x > 25 && near.x > far.x + 15, "light over the wall: %.0f by the sun, %.0f far from it", near.x, far.x);
    CHECK(sky_.x > 120, "the sky at the sun: %.0f", sky_.x);
}

static Entity mover_entity;
static void move_step(int n) {                    // 0.25 m a frame past a still copy
    CTransform *t = World_GetRaw(w, mover_entity, World_FindComponent(w, "Transform"));
    t->position.x = -2 + 0.25f * (float)(n % 4);
    Scene_UpdateTransforms(w);
}
static void moving_build(void) {
    sun(0, (Vector3){ 0, -1, 0 })->ambient = WHITE;
    stripes("bars.mat", (Vector3){ 1.6f, 0, -5 }, 2);
    stripes("bars.mat", (Vector3){ -2, 0, -5 }, 2);
    ComponentId id = World_FindComponent(w, "Model");
    for (Query q = World_Query(w, &id, 1); Query_Next(&q);) if (((CTransform *)World_GetRaw(w, q.entity, World_FindComponent(w, "Transform")))->position.x < 0) mover_entity = q.entity;
    CPostFx *p = post();
    p->motion_blur = true;
    p->motion_blur_amount = 1;
    look((Vector3){ 0 }, (Vector3){ 0, 0, -1 }, 50);
}
static void moving_check(void) {
    float x = ((CTransform *)World_GetRaw(w, mover_entity, World_FindComponent(w, "Transform")))->position.x;
    float still = contrast((Vector3){ 1.6f, 0, -5 }, 0.8f), moves = contrast((Vector3){ x, 0, -5 }, 0.5f);
    CHECK(still > 235, "still bars: contrast %.0f, wanted 255", still);
    CHECK(moves < 110, "moving bars: contrast %.0f, wanted a smear", moves);
}
static void turn_step(int n) { cam.target = (Vector3){ sinf(0.04f * (float)n), 0, -cosf(0.04f * (float)n) }; }
static void turning_build(void) {
    moving_build();
    mover_entity = ENTITY_NULL;
}
static void turning_check(void) {
    float bars = contrast((Vector3){ 1.6f, 0, -5 }, 0.6f);
    CHECK(bars < 200, "bars while the camera turns: contrast %.0f, wanted a smear", bars);
}

// Smooth edges: a white card a little out of true, on black. In each row the bright pixels add up to where its edge is; a jagged edge
// jumps by whole pixels, so those places lie up to half a pixel off a straight line
static CPostFx *slanted(int antialiasing) {
    sun(0, (Vector3){ 0, -1, 0 })->ambient = WHITE;
    CModel *m = thing("gen:box", material("white", WHITE, 0, 1), (Vector3){ 0, 0, -5 }, (Vector3){ 2, 3, 0.1f });
    (void)m;
    ComponentId id = World_FindComponent(w, "Model");
    for (Query q = World_Query(w, &id, 1); Query_Next(&q);)
        ((CTransform *)World_GetRaw(w, q.entity, World_FindComponent(w, "Transform")))->rotation = QuaternionFromAxisAngle((Vector3){ 0, 0, 1 }, 0.09f);
    look((Vector3){ 0 }, (Vector3){ 0, 0, -1 }, 50);
    CPostFx *p = post();
    p->antialiasing = antialiasing;
    return p;
}
static float raggedness(void) {
    int y0 = H / 2 - 100, n = 200;
    double sx = 0, sy = 0, sxx = 0, sxy = 0, at_[200];
    for (int i = 0; i < n; i++) {
        double sum = 0;
        for (int x = W / 2; x < W; x++) sum += (px[((size_t)(y0 + i) * (size_t)W + (size_t)x) * 4] - px[((size_t)(y0 + i) * (size_t)W + (size_t)W - 1) * 4]) / 230.0;
        at_[i] = sum; sx += i; sy += sum; sxx += (double)i * i; sxy += i * sum;
    }
    double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx), base = (sy - slope * sx) / n, off = 0;
    for (int i = 0; i < n; i++) off += (at_[i] - base - slope * i) * (at_[i] - base - slope * i);
    return (float)sqrt(off / n);
}
static void jagged_build(void) { slanted(ANTIALIAS_NONE); }
static void jagged_check(void) { float r = raggedness(); CHECK(r > 0.2f, "without smoothing: %.2f pixels off, wanted about 0.29", r); }
static void edges_build(void) { slanted(ANTIALIAS_EDGES); }
static void edges_check(void) { float r = raggedness(); CHECK(r < 0.13f, "Edges: %.2f pixels off a straight line", r); }
static void frames_build(void) { slanted(ANTIALIAS_TEMPORAL); }
static void frames_check(void) { float r = raggedness(); CHECK(r < 0.13f, "Temporal: %.2f pixels off a straight line", r); }
// Temporal must not leave a trail behind what moves, nor smear when the camera turns
static void trail_build(void) {
    moving_build();
    ComponentId id = World_FindComponent(w, "PostFx");
    for (Query q = World_Query(w, &id, 1); Query_Next(&q);) { ((CPostFx *)q.data[0])->motion_blur = false; ((CPostFx *)q.data[0])->antialiasing = ANTIALIAS_TEMPORAL; }
}
static void trail_check(void) {
    float x = ((CTransform *)World_GetRaw(w, mover_entity, World_FindComponent(w, "Transform")))->position.x;
    float still = contrast((Vector3){ 1.6f, 0, -5 }, 0.8f), moves = contrast((Vector3){ x, 0, -5 }, 0.5f);
    CHECK(still > 235 && moves > 215, "Temporal: contrast of still bars %.0f, of moving ones %.0f", still, moves);
    Vector3 left = at((Vector3){ x - 1.12f, 0, -5 });
    CHECK(left.x < 40, "Temporal: a trail of %.0f behind what moved", left.x);
}
static void spin_build(void) { trail_build(); mover_entity = ENTITY_NULL; }
static void spin_check(void) {
    float bars = contrast((Vector3){ 1.6f, 0, -5 }, 0.6f);
    CHECK(bars > 215, "Temporal while the camera turns: contrast %.0f", bars);
}

// Automatic exposure brings a dark wall and a bright one to the same brightness, as far as it may
static CPostFx *wall(unsigned char light) {
    sun(0, (Vector3){ 0, -1, 0 })->ambient = (Color){ light, light, light, 255 };
    thing("gen:box", material("white_matte", WHITE, 0, 1), (Vector3){ 0, 0, -5 }, (Vector3){ 40, 40, 1 });
    look((Vector3){ 0 }, (Vector3){ 0, 0, -1 }, 60);
    CPostFx *p = post();
    p->auto_exposure = true;
    p->auto_exposure_max = 4;
    p->auto_exposure_min = 0.5f;
    return p;
}
static void dim_build(void) { wall(50); }
static void bright_build(void) { wall(170); }
static void night_build(void) { wall(8); }
static void dim_check(void) { Vector3 c = at((Vector3){ 1, 0, -4.5f }); CHECK(fabsf(c.x - 102) < 6, "after adapting: %.0f, wanted 102", c.x); }
static void night_check(void) { Vector3 c = at((Vector3){ 1, 0, -4.5f }); CHECK(fabsf(c.x - 32) < 5, "no brighter than it may: %.0f, wanted 32", c.x); }

// A colour table that swaps red and green, and an effect area that is half-way in
static void table_build(void) {
    SaveFileText(TextFormat("%s/swap.cube", dir), "TITLE \"swap\"\nLUT_3D_SIZE 2\n0 0 0\n0 1 0\n1 0 0\n1 1 0\n0 0 1\n0 1 1\n1 0 1\n1 1 1\n");
    CPostFx *p = wall(255);
    p->auto_exposure = false;
    snprintf(p->lut, sizeof p->lut, "swap.cube");
    thing("gen:box", material("orange", (Color){ 200, 100, 40, 255 }, 0, 1), (Vector3){ 0, 0, -4 }, (Vector3){ 2, 2, 1 });
}
static void table_check(void) {
    Vector3 c = at((Vector3){ 0, 0, -3.5f }), white = at((Vector3){ 3, 0, -4.5f });
    CHECK(fabsf(c.x - 100) < 5 && fabsf(c.y - 200) < 5 && fabsf(c.z - 40) < 5 && white.x > 250, "red and green swapped: %.0f %.0f %.0f", RGB(c));
}
static void area_build(void) {
    CPostFx *p = wall(100);
    p->auto_exposure = false;
    Entity e = Scene_Create(w, "Area", ENTITY_NULL);
    Scene_SetWorldPosition(w, e, (Vector3){ 4, 0, 0 });
    CPostFxArea *a = add(e, "PostFxArea", &CPostFxAreaType);
    a->size = (Vector3){ 10, 10, 10 };
    a->blend = 2;                                 // the eye is a metre inside
    p = add(e, "PostFx", &CPostFxType);
    p->tonemap = TONEMAP_NONE;
    p->bloom = false;
    p->exposure = 2;
    CPostEffect *g = add(e, "PostEffect", &CPostEffectType);
    g->tint = (Color){ 255, 0, 255, 255 };
}
static void area_check(void) {
    Vector3 c = at((Vector3){ 1, 0, -4.5f });
    CHECK(fabsf(c.x - 150) < 5 && fabsf(c.y - 75) < 5, "half-way into an area: %.0f %.0f %.0f, wanted 150 75 150", RGB(c));
}

// Lens flares: the sun's shows, unless something stands before it
static void flare_scene(bool hidden) {
    sky(SKY_COLOR, 0)->color = (Color){ 30, 40, 60, 255 };
    sun(1, Vector3Negate((Vector3){ 0.25f, 0.15f, -1 }))->ambient = (Color){ 60, 60, 70, 255 };
    CPostFx *p = post();
    p->flares = true;
    p->flares_intensity = 1;
    p->flares_streak = 0.5f;
    thing("gen:box", material("black", BLACK, 0, 1), (Vector3){ -3, 0, -9 }, (Vector3){ 1, 6, 1 });
    if (hidden) thing("gen:ball", material("black", BLACK, 0, 1), (Vector3){ 2.5f, 1.5f, -10 }, (Vector3){ 1.5f, 1.5f, 1.5f });
    CLight *l = lamp(LIGHT_POINT, (Vector3){ -1.2f, 0.8f, -6 }, (Color){ 255, 170, 80, 255 }, 2, 6);
    l->flare = 1;
    look((Vector3){ 0 }, (Vector3){ 0, 0, -1 }, 50);
}
static void flare_build(void) { flare_scene(false); }
static void flare_check(void) {
    Vector3 s = at((Vector3){ 2.5f, 1.5f, -10 }), l = at((Vector3){ -1.2f, 0.8f, -6 });
    CHECK(s.x > 150 && l.x > 110 && l.x > l.z, "a flare at the sun: %.0f, at a lamp: %.0f %.0f %.0f", s.x, RGB(l));
}
static void hidden_build(void) { flare_scene(true); }
static void hidden_check(void) {
    Vector3 s = at((Vector3){ 2.5f, 1.5f, -9.25f });
    CHECK(s.x < 20, "a flare of a hidden sun: %.0f", s.x);
}

// Shader graphs: a material whose colour, glow and shape come from nodes
static Graph *graph(int *out) {
    Graph *g = Graph_New(GRAPH_SHADER);
    *out = Graph_AddNode(g, "out.surface", 600, 0);
    return g;
}
static void prop(Graph *g, int node, const char *key, const char *value) { Graph_SetProp(Graph_FindNode(g, node), key, value); }
static const char *graph_material(const char *name, Graph *g, Vector4 param0) {
    static char file[8][64];
    static int k;
    char path[640], *f = file[k++ & 7];
    snprintf(path, sizeof path, "%s/%s.shadergraph", dir, name);
    Graph_Save(g, path);
    Graph_Free(g);
    SurfaceMaterial m;
    Material_Defaults(&m);
    snprintf(m.shader, sizeof m.shader, "%s.shadergraph", name);
    m.param0 = param0;
    snprintf(m.map0, sizeof m.map0, "bars.png");
    snprintf(f, sizeof file[0], "%s.mat", name);
    snprintf(path, sizeof path, "%s/%s", dir, f);
    Material_Save(&m, path);
    return f;
}
static void nodes_build(void) {
    sun(0, (Vector3){ 0, -1, 0 })->ambient = (Color){ 200, 200, 200, 255 };
    int o, a, b;
    Graph *g = graph(&o);                                       // the material's own colour, lit
    a = Graph_AddNode(g, "mat.values", 0, 0);
    Graph_Connect(g, a, "rgb", o, "albedo");
    prop(g, o, "roughness", "1");
    thing("gen:card", graph_material("own", g, (Vector4){ 1, 0.5f, 0, 1 }), (Vector3){ -2, 0, -5 }, (Vector3){ 1, 1, 1 });
    g = graph(&o);                                              // a picture tiled, unlit
    a = Graph_AddNode(g, "uv.tile", 0, 0); b = Graph_AddNode(g, "mat.texture", 0, 0);
    prop(g, a, "tiling", "0.0625,1");                           // one bar of bars.png
    prop(g, a, "offset", "0.0625,0");
    Graph_Connect(g, a, "r", b, "uv"); Graph_Connect(g, b, "rgb", o, "albedo");
    prop(g, o, "lit", "no");
    thing("gen:card", graph_material("picture", g, (Vector4){ 0 }), (Vector3){ 0, 0, -5 }, (Vector3){ 1, 1, 1 });
    g = graph(&o);                                              // moved up 1.5 m by its nodes, glowing green
    a = Graph_AddNode(g, "mat.values", 0, 0); b = Graph_AddNode(g, "vec.make", 0, 0);
    Graph_Connect(g, a, "x", b, "y"); Graph_Connect(g, b, "xyz", o, "offset");
    prop(g, o, "albedo", "0"); prop(g, o, "emission", "0,1,0"); prop(g, o, "roughness", "1");
    thing("gen:card", graph_material("moved", g, (Vector4){ 1.5f, 0, 0, 0 }), (Vector3){ 2, 0, -5 }, (Vector3){ 1, 1, 1 });
    g = graph(&o);                                              // holes on the left half
    a = Graph_AddNode(g, "in.uv", 0, 0);
    Graph_Connect(g, a, "u", o, "opacity");
    prop(g, o, "cutoff", "0.5"); prop(g, o, "lit", "no"); prop(g, o, "albedo", "#ff0000");
    thing("gen:card", graph_material("holes", g, (Vector4){ 0 }), (Vector3){ 0, 1.5f, -5 }, (Vector3){ 1, 1, 1 });
    g = graph(&o);                                              // a picture on three sides of a box, by where it is
    a = Graph_AddNode(g, "mat.triplanar", 0, 0);
    Graph_Connect(g, a, "rgb", o, "albedo");
    prop(g, a, "scale", "0.125"); prop(g, o, "lit", "no");
    thing("gen:box", graph_material("sides", g, (Vector4){ 0 }), (Vector3){ -2, 1.5f, -5 }, (Vector3){ 1, 1, 1 });
    look((Vector3){ 0 }, (Vector3){ 0, 0, -1 }, 60);
    for (int i = 0; i < Graph_DefCount(GRAPH_SHADER); i++) {    // every node by itself builds on this machine's graphics
        GraphNodeDef d;
        Graph_DefAt(GRAPH_SHADER, i, &d);
        g = graph(&o);
        if (strcmp(d.type, "out.surface") == 0) { Graph_Free(g); continue; }
        a = Graph_AddNode(g, d.type, 0, 0);
        static const char *const into[] = { "albedo", "emission", "metallic", "roughness", "bump", "normal" };
        for (int p = 0, k = 0; p < d.pin_count; p++)
            if (d.pins[p].output) CHECK(Graph_Connect(g, a, d.pins[p].name, o, into[k++ % 6]), "%s: no link from %s", d.type, d.pins[p].name);
        char err[200], *text = Graph_CompileShader(g, HLSL, err, sizeof err);
        CHECK(text && Material_ShowShader(dir, "holes.shadergraph", text), "the node %s does not build: %s", d.type, err);
        free(text);
        Graph_Free(g);
    }
    Material_ShowShader(dir, "holes.shadergraph", NULL);
}
static void nodes_check(void) {
    Vector3 own = at((Vector3){ -2, 0, -5 }), pic = at((Vector3){ 0, 0, -5 }), was = at((Vector3){ 2, 0, -5 }), now = at((Vector3){ 2, 1.5f, -5 });
    Vector3 hole = at((Vector3){ -0.25f, 1.5f, -5 }), solid = at((Vector3){ 0.25f, 1.5f, -5 });
    CHECK(fabsf(own.x - 200) < 8 && fabsf(own.y - 100) < 8 && own.z < 8, "a colour from the material: %.0f %.0f %.0f, wanted 200 100 0", RGB(own));
    CHECK(pic.x > 248, "one white bar of a picture: %.0f, wanted 255", pic.x);
    CHECK(was.y < 60 && now.y > 240 && now.x < 8, "moved by its nodes: %.0f %.0f %.0f there, %.0f where it was", RGB(now), was.y);
    CHECK(hole.x < 40 && solid.x > 248, "holes: %.0f, solid %.0f", hole.x, solid.x);
    Vector3 white = at((Vector3){ -2.25f, 1.5f, -4.5f }), black = at((Vector3){ -1.75f, 1.5f, -4.5f });
    CHECK(fabsf(white.x - black.x) > 200, "bars laid on by place: %.0f and %.0f", white.x, black.x);
}

// Lower quality: the same scenes, at a smaller size and with less
static void small_build(void) {
    shadow_build();
    GraphicsQuality q = *Quality_Now();
    q.render_scale = 0.5f; q.shadow_size = 512; q.shadow_cascades = 1; q.shadow_distance = 0.5f;
    Quality_Use(&q);
}
static void small_check(void) {
    int sharp = 0;                                // half the size: pixels come in soft pairs, so no hard step from one to the next
    int y = H / 2;
    for (int x = 1; x < W; x++) {
        const unsigned char *a = px + ((size_t)y * (size_t)W + (size_t)x) * 4;
        if (abs(a[0] - a[-4]) > 150) sharp++;
    }
    CHECK(sharp == 0, "%d hard steps in a picture drawn at half size", sharp);
    shadow_check();
    Quality_Use(NULL);
}
static void bare_build(void) {
    shadow_build();
    GraphicsQuality q = *Quality_Now();
    q.shadow_cascades = 0; q.lamp_shadows = 0;
    Quality_Use(&q);
}
static void bare_check(void) {
    CHECK(at((Vector3){ 1.5f, 0, 0.5f }).x > 120 && at((Vector3){ 0, 0, 3.5f }).z > 20, "shadows are drawn at a level without them");
    Quality_Use(NULL);
}

// Decals: a floor, a wall and a box in flat light, painted on
static CDecal *decal(Vector3 at_, Color c, Vector3 size, int order) {
    Entity e = Scene_Create(w, "Decal", ENTITY_NULL);
    ((CTransform *)World_GetRaw(w, e, World_FindComponent(w, "Transform")))->position = at_;
    CDecal *d = add(e, "Decal", &CDecalType);
    d->color = c; d->size = size; d->order = order;
    return d;
}
static void four_colors(void) {                   // red, green over blue, and a hole; and a material of it
    static unsigned char p[32 * 32 * 4];
    for (int i = 0; i < 32 * 32; i++) {
        bool right = i % 32 >= 16, low = i / 32 >= 16;
        p[i * 4] = !right && !low ? 255 : 0; p[i * 4 + 1] = right && !low ? 255 : 0; p[i * 4 + 2] = !right && low ? 255 : 0; p[i * 4 + 3] = right && low ? 0 : 255;
    }
    char path[640];
    snprintf(path, sizeof path, "%s/four.png", dir);
    ExportImage((Image){ p, 32, 32, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 }, path);
    SurfaceMaterial m;
    Material_Defaults(&m);
    m.roughness = 1;
    snprintf(m.albedo_map, sizeof m.albedo_map, "four.png");
    snprintf(path, sizeof path, "%s/four.mat", dir);
    Material_Save(&m, path);
}
static void decals_build(void) {
    sun(0, (Vector3){ 0, -1, 0 })->ambient = (Color){ 200, 200, 200, 255 };
    const char *white = material("white_matte", WHITE, 0, 1);
    four_colors();
    thing("gen:box", white, (Vector3){ 0, -0.5f, 0 }, (Vector3){ 40, 1, 12 });
    thing("gen:box", white, (Vector3){ 0, 3, -6 }, (Vector3){ 40, 8, 1 });
    thing("gen:box", white, (Vector3){ 2, 0.5f, 1 }, (Vector3){ 1, 1, 1 })->no_decals = true;
    thing("gen:box", white, (Vector3){ 4, 0.5f, 1 }, (Vector3){ 1, 1, 1 });
    decal((Vector3){ -2, 0, 1 }, RED, (Vector3){ 1, 0.5f, 1 }, 1);
    decal((Vector3){ -1.6f, 0, 1 }, BLUE, (Vector3){ 1, 0.5f, 1 }, 0);
    decal((Vector3){ 2, 0.5f, 1 }, YELLOW, (Vector3){ 1.6f, 1.5f, 1.6f }, 0);
    decal((Vector3){ 4, 0.5f, 1 }, YELLOW, (Vector3){ 1.6f, 1.5f, 1.6f }, 0);
    decal((Vector3){ -4, 0.5f, -5.5f }, GREEN, (Vector3){ 1, 2, 1 }, 0);          // on the floor by the wall
    Decal_Place(w, "four.mat", (Vector3){ 0, 2, -5.5f }, (Vector3){ 0, 0, 1 }, 2, 0, 0);
    look((Vector3){ 0, 2.5f, 7 }, (Vector3){ 0, 0.5f, -2 }, 60);
}
static void decals_check(void) {
    Vector3 red = at((Vector3){ -2.2f, 0, 1 }), over = at((Vector3){ -1.6f, 0, 1 }), blue = at((Vector3){ -1.25f, 0, 1 }), none = at((Vector3){ -2.7f, 0, 1 });
    CHECK(red.x > 170 && red.y < 60, "a red decal on the floor: %.0f %.0f %.0f", RGB(red));
    CHECK(over.x > 170 && over.z < 80 && blue.z > 180 && blue.x < 20, "the higher order lies on top: %.0f %.0f %.0f, beside it %.0f %.0f %.0f", RGB(over), RGB(blue));
    CHECK(none.x > 193 && none.y > 193, "the floor beside it: %.0f %.0f %.0f, wanted 200", RGB(none));
    Vector3 box = at((Vector3){ 2, 1, 1 }), foot = at((Vector3){ 2, 0, 1.65f }), top = at((Vector3){ 4, 1, 1 }), side = at((Vector3){ 4, 0.5f, 1.5f });
    CHECK(box.z > 190 && foot.z < 30, "a model without decals: %.0f %.0f %.0f, the floor by it %.0f %.0f %.0f", RGB(box), RGB(foot));
    CHECK(top.z < 30 && side.z > 190, "a box's top %.0f %.0f %.0f takes it, its side %.0f %.0f %.0f does not", RGB(top), RGB(side));
    Vector3 low = at((Vector3){ -4, 0, -5.2f }), wall = at((Vector3){ -4, 0.6f, -5.5f });
    CHECK(low.x < 60 && wall.x > 193, "by the wall: floor %.0f %.0f %.0f, wall %.0f %.0f %.0f", RGB(low), RGB(wall));
    Vector3 a = at((Vector3){ -0.5f, 2.5f, -5.5f }), b = at((Vector3){ 0.5f, 2.5f, -5.5f }), c = at((Vector3){ -0.5f, 1.5f, -5.5f }), d = at((Vector3){ 0.5f, 1.5f, -5.5f });
    CHECK(a.x > 190 && a.y < 10 && b.y > 190 && b.x < 10 && c.z > 190 && c.x < 10 && d.x > 193 && d.z > 193, "a picture on the wall: %.0f %.0f %.0f, %.0f %.0f %.0f over %.0f %.0f %.0f, %.0f %.0f %.0f", RGB(a), RGB(b), RGB(c), RGB(d));
}

static const char *surface(const char *name, Color albedo, Color glow, int blend, float opacity, float roughness, float refraction, float thickness) {
    static char file[16][64];
    static int k;
    char path[640], *f = file[k++ & 15];
    SurfaceMaterial m;
    Material_Defaults(&m);
    m.albedo = albedo; m.emission = glow; m.emission_strength = 1; m.blend = blend; m.opacity = opacity; m.roughness = roughness; m.refraction = refraction; m.thickness = thickness;
    snprintf(f, sizeof file[0], "%s.mat", name);
    snprintf(path, sizeof path, "%s/%s", dir, f);
    Material_Save(&m, path);
    return f;
}
static void turn(CModel *m, Vector3 axis, float degrees) {
    ComponentId id = World_FindComponent(w, "Model"), t = World_FindComponent(w, "Transform");
    for (Query q = World_Query(w, &id, 1); Query_Next(&q);)
        if (q.data[0] == m) ((CTransform *)World_GetRaw(w, q.entity, t))->rotation = QuaternionFromAxisAngle(axis, degrees * DEG2RAD);
}

// Glass, with no light but the glow of what is behind it: the left half red, the right half green
static void glass_build(void) {
    sun(0, (Vector3){ 0, -1, 0 })->ambient = BLACK;
    thing("gen:card", surface("behind_red", BLACK, (Color){ 200, 0, 0, 255 }, MATERIAL_OPAQUE, 1, 1, 0, 0), (Vector3){ -5, 0, -4 }, (Vector3){ 10, 10, 1 });
    thing("gen:card", surface("behind_green", BLACK, (Color){ 0, 200, 0, 255 }, MATERIAL_OPAQUE, 1, 1, 0, 0), (Vector3){ 5, 0, -4 }, (Vector3){ 10, 10, 1 });
    thing("gen:card", surface("tinted", (Color){ 128, 128, 128, 255 }, BLACK, MATERIAL_TRANSPARENT, 0, 0.05f, 0.01f, 0.01f), (Vector3){ -2, 1, 0 }, (Vector3){ 1, 1, 1 });
    CModel *thick = thing("gen:card", surface("thick", WHITE, BLACK, MATERIAL_TRANSPARENT, 0, 0.05f, 1, 1), (Vector3){ 0, 1.3f, 0 }, (Vector3){ 1.4f, 1, 1 });
    thing("gen:card", surface("frosted", WHITE, BLACK, MATERIAL_TRANSPARENT, 0, 1, 0.01f, 0.01f), (Vector3){ 0, -0.5f, 0 }, (Vector3){ 1, 1, 1 });
    thing("gen:card", surface("beam", BLACK, (Color){ 0, 0, 150, 255 }, MATERIAL_ADDITIVE, 1, 1, 0, 0), (Vector3){ 2, 1, 0 }, (Vector3){ 1, 1, 1 });
    turn(thick, (Vector3){ 0, 1, 0 }, 45);
    const char *tint = surface("absorbing", WHITE, BLACK, MATERIAL_TRANSPARENT, 0.05f, 0.01f, 0.01f, 1);      // a metre of it lets half the red through
    char tint_path[640];
    snprintf(tint_path, sizeof tint_path, "%s/%s", dir, tint);
    SurfaceMaterial tm;
    Material_Load(&tm, tint_path);
    tm.absorption = (Color){ 128, 255, 255, 255 }; tm.absorption_distance = 1;
    Material_Save(&tm, tint_path);
    thing("gen:card", tint, (Vector3){ -2, -1, 0 }, (Vector3){ 1, 1, 1 });
    int o, a, b, c;                                             // a graph that shows how far away what is behind it is
    Graph *g = graph(&o);
    a = Graph_AddNode(g, "scene.behind", 0, 0); b = Graph_AddNode(g, "vec.make", 0, 0); c = Graph_AddNode(g, "math.mul", 0, 0);
    CHECK(Graph_Connect(g, a, "distance", b, "x") && Graph_Connect(g, a, "gap", b, "y") && Graph_Connect(g, b, "xyz", c, "a") && Graph_Connect(g, c, "r", o, "albedo"), "a graph's links");
    prop(g, c, "b", "0.1"); prop(g, o, "lit", "no");
    const char *far_ = graph_material("far", g, (Vector4){ 0 });
    char path[640];
    snprintf(path, sizeof path, "%s/%s", dir, far_);
    SurfaceMaterial m;
    Material_Load(&m, path);
    m.blend = MATERIAL_TRANSPARENT;
    Material_Save(&m, path);
    thing("gen:card", far_, (Vector3){ 2, -1, 0 }, (Vector3){ 1, 1, 1 });
    look((Vector3){ 0, 0, 5 }, (Vector3){ 0, 0, 0 }, 50);
}
static void glass_check(void) {
    Vector3 t = at((Vector3){ -2, 1, 0 }), thick = at((Vector3){ 0.08f, 1.3f, -0.08f }), plain = at((Vector3){ 0.08f, 0.4f, 0 }), beam = at((Vector3){ 2, 1, 0 });
    CHECK(fabsf(t.x - 100) < 6 && t.y < 6, "through grey glass: %.0f %.0f %.0f, wanted 100 0 0", RGB(t));
    CHECK(plain.y > 190 && thick.x > 190 && thick.y < 10, "thick glass shows what is further left: %.0f %.0f %.0f, beside it %.0f %.0f %.0f", RGB(thick), RGB(plain));
    Vector3 amber = at((Vector3){ -2, -1, 0 });
    CHECK(amber.x > 85 && amber.x < 108 && amber.y < 6, "through glass that absorbs half the red in a metre: %.0f %.0f %.0f, wanted 95 0 0", RGB(amber));
    Vector3 l = at((Vector3){ -0.1f, -0.5f, 0 }), r = at((Vector3){ 0.1f, -0.5f, 0 }), far = at((Vector3){ 0.45f, -0.5f, 0 });
    CHECK(l.y > 15 && r.x > 15 && l.x > l.y && r.y > r.x && far.y > 120, "frosted glass blurs: %.0f %.0f %.0f, %.0f %.0f %.0f", RGB(l), RGB(r));
    Vector3 far_ = at((Vector3){ 2, -1, 0 });
    CHECK(fabsf(far_.x - 229.5f) < 4 && fabsf(far_.y - 102) < 4, "a graph reads 9 m, and 4 m behind itself: %.0f %.0f, wanted 230 102", far_.x, far_.y);
    CHECK(beam.y > 190 && fabsf(beam.z - 150) < 8, "light added: %.0f %.0f %.0f, wanted 0 200 150", RGB(beam));
}

// What is under water, on it and over it, seen from above
static void layers_build(void) {
    sun(0, (Vector3){ 0, -1, 0 })->ambient = WHITE;
    Entity e = Scene_Create(w, "Water", ENTITY_NULL);
    CTransform *t = World_GetRaw(w, e, World_FindComponent(w, "Transform"));
    t->position = (Vector3){ 60, 0, 0 };
    CWater *water = add(e, "Water", &CWaterType);
    water->size = (Vector2){ 200, 200 }; water->color = BLUE; water->opacity = 1;
    Vector3 x = { 1, 0, 0 };
    turn(thing("gen:card", surface("below", GREEN, BLACK, MATERIAL_TRANSPARENT, 1, 1, 0, 0), (Vector3){ -1, -0.5f, 0 }, (Vector3){ 1, 1, 1 }), x, -90);
    turn(thing("gen:card", surface("above", RED, BLACK, MATERIAL_TRANSPARENT, 1, 1, 0, 0), (Vector3){ 1, 0.5f, 0 }, (Vector3){ 1, 1, 1 }), x, -90);
    look((Vector3){ 0, 5, 3 }, (Vector3){ 0, 0, 0 }, 50);
}
static void layers_check(void) {
    Vector3 below = at((Vector3){ -1, -0.5f, 0 }), above = at((Vector3){ 1, 0.5f, 0 });
    CHECK(below.z > 200 && below.y < 180, "under opaque water: %.0f %.0f %.0f, wanted the water", RGB(below));
    CHECK(above.x > 200 && above.z < 80, "over water: %.0f %.0f %.0f, wanted red", RGB(above));
}

static CExtraPass *pass_on(CModel *m, int mode, Color c) {
    ComponentId id = World_FindComponent(w, "Model");
    Entity e = ENTITY_NULL;
    for (Query q = World_Query(w, &id, 1); Query_Next(&q);) if (q.data[0] == m) e = q.entity;
    CExtraPass *p = add(e, "ExtraPass", &CExtraPassType);
    p->mode = mode; p->color = c;
    return p;
}
static void again_build(void) {                   // models drawn once more
    sun(0, (Vector3){ 0, -1, 0 })->ambient = (Color){ 200, 200, 200, 255 };
    const char *white = material("white_matte", WHITE, 0, 1);
    thing("gen:box", white, (Vector3){ -2, -0.5f, 0 }, (Vector3){ 3, 1, 0.2f });
    pass_on(thing("gen:ball", white, (Vector3){ -2.6f, 0, -1 }, (Vector3){ 1, 1, 1 }), EXTRA_PASS_HIDDEN, GREEN);
    pass_on(thing("gen:ball", white, (Vector3){ -1.4f, 0, -1 }, (Vector3){ 1, 1, 1 }), EXTRA_PASS_ALWAYS, BLUE);
    pass_on(thing("gen:ball", white, (Vector3){ 0.6f, 0, 0 }, (Vector3){ 2, 2, 2 }), EXTRA_PASS_OUTLINE, YELLOW)->width = 0.1f;
    pass_on(thing("gen:ball", white, (Vector3){ 2.6f, 0, 0 }, (Vector3){ 1, 1, 1 }), EXTRA_PASS_OVER, (Color){ 255, 0, 0, 128 })->width = 0.01f;
    look((Vector3){ 0, 0, 7 }, (Vector3){ 0 }, 45);
}
static void again_check(void) {
    Vector3 hid = at((Vector3){ -2.6f, -0.2f, -1 }), seen = at((Vector3){ -2.6f, 0.3f, -1 }), all = at((Vector3){ -1.4f, 0.3f, -1 }), all2 = at((Vector3){ -1.4f, -0.2f, -1 });
    CHECK(hid.x < 30 && hid.y > 200 && seen.x > 190, "behind a wall: %.0f %.0f %.0f, over it %.0f %.0f %.0f", RGB(hid), RGB(seen));
    CHECK(all.z > 220 && all.x < 20 && all2.z > 220, "over everything: %.0f %.0f %.0f", RGB(all));
    Vector3 rim = at((Vector3){ 0.6f, 1.06f, 0 }), ball = at((Vector3){ 0.6f, 0.8f, 0 }), out = at((Vector3){ 0.6f, 1.2f, 0 }), over = at((Vector3){ 2.6f, 0, 0 });
    CHECK(rim.x > 220 && rim.z < 60 && ball.z > 190 && out.x < 40, "an outline: rim %.0f %.0f %.0f, inside %.0f, outside %.0f", RGB(rim), ball.z, out.x);
    CHECK(over.x > 210 && fabsf(over.y - 100) < 12, "over its surface: %.0f %.0f %.0f, wanted 228 100 100", RGB(over));
}

static void gallery_build(void) {                 // nothing to check: the picture
    sky(SKY_GRADIENT, 1)->color = (Color){ 186, 204, 222, 255 };
    sun(1.0f, (Vector3){ -0.5f, -0.6f, -0.55f })->shadow_distance = 40;
    static unsigned char p[128 * 128 * 4];        // a splash
    for (int i = 0; i < 128 * 128; i++) {
        float x = (float)(i % 128) / 64.0f - 1, y = (float)(i / 128) / 64.0f - 1, a = atan2f(y, x), r = sqrtf(x * x + y * y);
        float edge = 0.62f + 0.16f * sinf(a * 5 + 1) + 0.1f * sinf(a * 11) + 0.07f * sinf(a * 23 + 2);
        p[i * 4] = p[i * 4 + 1] = p[i * 4 + 2] = 255;
        p[i * 4 + 3] = (unsigned char)(255 * Clamp((edge - r) * 20, 0, 1));
    }
    char path[640];
    snprintf(path, sizeof path, "%s/splash.png", dir);
    ExportImage((Image){ p, 128, 128, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 }, path);
    SurfaceMaterial m;
    Material_Defaults(&m);
    m.roughness = 0.12f;
    snprintf(m.albedo_map, sizeof m.albedo_map, "splash.png");
    snprintf(path, sizeof path, "%s/splash.mat", dir);
    Material_Save(&m, path);
    const char *stone = material("stone", (Color){ 150, 146, 138, 255 }, 0, 0.8f), *red = material("brick", (Color){ 170, 90, 70, 255 }, 0, 0.8f);
    thing("gen:box", stone, (Vector3){ 0, -0.1f, 0 }, (Vector3){ 40, 0.2f, 40 });
    thing("gen:box", red, (Vector3){ -3.2f, 1.25f, -1.6f }, (Vector3){ 3.6f, 2.5f, 0.3f });
    for (int i = 0; i < 5; i++) thing("gen:box", red, (Vector3){ 0.6f + (float)i * 0.75f, 1.0f, -3 }, (Vector3){ 0.3f, 2, 0.3f });
    const Color paint[] = { { 230, 60, 60, 255 }, { 60, 130, 230, 255 }, { 250, 200, 50, 255 } };
    for (int i = 0; i < 3; i++) {
        Decal_Place(w, "splash.mat", (Vector3){ -4.4f + (float)i * 1.1f, 1.4f, -1.45f }, (Vector3){ 0, 0, 1 }, 1.1f, (float)i * 80, 0);
        Entity e = Decal_Place(w, "splash.mat", (Vector3){ -1.6f + (float)i * 1.3f, 0, 1.6f + 0.2f * (float)(i & 1) }, (Vector3){ 0, 1, 0 }, 1.5f, (float)i * 50, 0);
        ((CDecal *)World_GetRaw(w, e, World_FindComponent(w, "Decal")))->color = paint[i];
    }
    ComponentId id = World_FindComponent(w, "Decal");
    int k = 0;
    for (Query q = World_Query(w, &id, 1); Query_Next(&q); k++) ((CDecal *)q.data[0])->color = paint[k / 2 % 3];
    thing("gen:ball", surface("lens", WHITE, BLACK, MATERIAL_TRANSPARENT, 0, 0.02f, 0.8f, 1.2f), (Vector3){ 1.2f, 0.9f, -0.6f }, (Vector3){ 1.5f, 1.5f, 1.5f });
    thing("gen:box", surface("frost", (Color){ 215, 240, 245, 255 }, BLACK, MATERIAL_TRANSPARENT, 0.1f, 0.5f, 0.2f, 0.1f), (Vector3){ 3.1f, 0.9f, -1 }, (Vector3){ 1.3f, 1.8f, 0.1f });
    pass_on(thing("gen:ball", stone, (Vector3){ -2.3f, 1.9f, -3.2f }, (Vector3){ 1.8f, 1.8f, 1.8f }), EXTRA_PASS_HIDDEN, (Color){ 80, 220, 255, 170 });
    pass_on(thing("gen:ball", material("teal", (Color){ 60, 140, 130, 255 }, 0, 0.4f), (Vector3){ -0.6f, 0.5f, 0 }, (Vector3){ 1, 1, 1 }), EXTRA_PASS_OUTLINE, (Color){ 255, 200, 60, 255 })->width = 0.04f;
    look((Vector3){ -0.4f, 1.9f, 6 }, (Vector3){ -0.4f, 0.9f, 0 }, 50);
}


// ---------- Foliage ----------

static CWind *wind(float strength) {
    CWind *c = add(Scene_Create(w, "Wind", ENTITY_NULL), "Wind", &CWindType);
    c->strength = strength; c->direction = 90; c->gusts = 0;
    return c;
}
static void lean_build(void) {                    // two poles before a wall in a storm, one of which gives way; the sun throws both on the wall
    CLight *l = sun(0.8f, (Vector3){ 0, -0.15f, -1 });
    l->ambient = (Color){ 60, 60, 60, 255 };
    l->shadows = SHADOWS_HARD;
    l->shadow_strength = 1;
    wind(2);
    for (int i = 0; i < 2; i++) {
        SurfaceMaterial m = matte();
        m.albedo = (Color){ 200, 40, 40, 255 };
        m.wind = (float)i;
        char path[640];
        snprintf(path, sizeof path, "%s/pole%d.mat", dir, i);
        Material_Save(&m, path);
        thing("gen:box", i ? "pole1.mat" : "pole0.mat", (Vector3){ (float)i * 5 - 4, 2, 0 }, (Vector3){ 0.4f, 4, 0.4f });
    }
    thing("gen:box", material("wall", WHITE, 0, 1), (Vector3){ 0, 2, -1.5f }, (Vector3){ 14, 7, 0.2f });
    look((Vector3){ 0, 2, 9 }, (Vector3){ 0, 2, 0 }, 45);
}
// How far right of its foot a pole's top is, metres: the red pixels of a row, or the dark ones of the wall
static float lean_of(float foot, float y, float z, bool shadow) {
    float sum = 0, n = 0;
    for (float x = foot - 1; x < foot + 3.6f; x += 0.05f) {
        Vector3 c = at((Vector3){ x, y, z });
        if (shadow ? c.x < 110 && c.x - c.y < 15 : c.x > c.y * 2 && c.x > 120) { sum += x; n++; }
    }
    return n > 0 ? sum / n - foot : -99;
}
static void lean_check(void) {
    float still = lean_of(-4, 3.4f, 0.2f, false), leans = lean_of(1, 3.0f, 0.2f, false), still_s = lean_of(-4, 3.6f, -1.4f, true), leans_s = lean_of(1, 2.8f, -1.4f, true);
    CHECK(fabsf(still) < 0.1f && leans > 0.4f, "in the wind: %.2f m, without: %.2f m", leans, still);
    CHECK(leans_s > 0.3f && leans_s > still_s + 0.3f, "their shadows: %.2f m and %.2f m", leans_s, still_s);
}

static const char *leaf_picture(void) {           // left half: bark. Right half: leaves with holes between them
    char path[640];
    snprintf(path, sizeof path, "%s/leaves.png", dir);
    Image im = GenImageColor(256, 128, (Color){ 96, 70, 46, 255 });
    ImageDrawRectangle(&im, 128, 0, 128, 128, (Color){ 60, 90, 30, 0 });
    SetRandomSeed(5);
    for (int i = 0; i < 60; i++) ImageDrawCircle(&im, 192 + GetRandomValue(-50, 50), 64 + GetRandomValue(-50, 50), GetRandomValue(4, 8), (Color){ (unsigned char)GetRandomValue(50, 90), (unsigned char)GetRandomValue(90, 130), 40, 255 });
    ExportImage(im, path);
    UnloadImage(im);
    SurfaceMaterial m;
    Material_Defaults(&m);
    snprintf(m.albedo_map, sizeof m.albedo_map, "leaves.png");
    m.roughness = 0.9f; m.double_sided = true; m.blend = MATERIAL_CUTOUT; m.wind = 0.5f; m.wind_flutter = 0.5f; m.translucency = 0.4f;
    snprintf(path, sizeof path, "%s/tree.mat", dir);
    Material_Save(&m, path);
    return "tree.mat";
}
static CScatter *trees(const char *name, float cards) {
    CScatter *s = add(Scene_Create(w, name, ENTITY_NULL), "Scatter", &CScatterType);
    snprintf(s->model, sizeof s->model, "gen:tree");
    snprintf(s->material, sizeof s->material, "%s", leaf_picture());
    snprintf(s->data, sizeof s->data, "%s.scatter", name);
    s->card_distance = cards;
    ScatterSet_Clear(Scatter_Get(dir, s->data));
    return s;
}
static void cards_build(void) {                   // the same tree three times: left as it is, right as a picture; turned differently
    sun(0.9f, (Vector3){ 0, -1, -0.8f })->ambient = (Color){ 90, 95, 105, 255 };
    sky(SKY_COLOR, 0)->color = (Color){ 150, 180, 220, 255 };
    wind(0);
    ScatterSet *near_ = Scatter_Get(dir, trees("near", 0)->data), *far_ = Scatter_Get(dir, trees("far", 1)->data);
    for (int i = 0; i < 3; i++) {
        ScatterSet_Add(near_, (ScatterInstance){ -20 + (float)i * 7, 0, 0, (float)i * 1.1f, 1 });
        ScatterSet_Add(far_, (ScatterInstance){ 6 + (float)i * 7, 0, 0, (float)i * 1.1f, 1 });
    }
    look((Vector3){ 0, 9, 34 }, (Vector3){ 0, 3, 0 }, 45);
}
static void cards_check(void) {
    for (int i = 0; i < 3; i++) {
        Vector3 sum[2] = { { 0, 0, 0 }, { 0, 0, 0 } };
        int n[2] = { 0, 0 }, differ = 0;
        for (float y = 0.2f; y < 6.4f; y += 0.15f)
            for (float x = -3; x < 3; x += 0.15f) {
                bool there[2];
                for (int k = 0; k < 2; k++) {
                    Vector3 c = at((Vector3){ (k ? 6 : -20) + (float)i * 7 + x, y, 0 });
                    there[k] = c.z < 165 && c.y > c.z * 0.8f && c.z < 130;
                    if (there[k]) { sum[k] = Vector3Add(sum[k], c); n[k]++; }
                }
                differ += there[0] != there[1];
            }
        Vector3 a = Vector3Scale(sum[0], 1.0f / fmaxf((float)n[0], 1)), b = Vector3Scale(sum[1], 1.0f / fmaxf((float)n[1], 1));
        CHECK(n[0] > 200 && abs(n[0] - n[1]) < n[0] / 4, "tree %d covers %d places, its picture %d (%d differ)", i, n[0], n[1], differ);
        CHECK(Vector3Distance(a, b) < 22, "tree %d is %.0f %.0f %.0f, its picture %.0f %.0f %.0f", i, RGB(a), RGB(b));
    }
}

static void hills(int cells, float high) {        // bare earth on the left half, the layer for grass on the right
    ground = Terrain_Create(cells, 1);
    float mid = (float)cells * 0.5f;
    for (int z = 0; z <= Terrain_Cells(ground); z++)
        for (int x = 0; x <= Terrain_Cells(ground); x++) {
            Terrain_SetSample(ground, x, z, high * (sinf((float)x * 0.07f) + cosf((float)z * 0.05f + 1)));
            Terrain_SetSplat(ground, x, z, (float)x < mid ? (Color){ 255, 0, 0, 0 } : (Color){ 0, 255, 0, 0 });
        }
    Terrain_SetLayerTint(ground, 0, (Color){ 110, 84, 60, 255 });
    Terrain_SetLayerTint(ground, 1, (Color){ 70, 74, 34, 255 });
}
static void meadow_build(void) {
    sun(0.9f, (Vector3){ -0.6f, -0.8f, 0.4f })->ambient = (Color){ 100, 105, 115, 255 };
    sky(SKY_COLOR, 0)->color = (Color){ 150, 180, 220, 255 };
    wind(0.6f);
    hills(64, 0);
    CGrass *g = add(Scene_Create(w, "Grass", ENTITY_NULL), "Grass", &CGrassType);
    g->layer = 1;
    g->color_a = (Color){ 40, 160, 30, 255 }; g->color_b = (Color){ 60, 180, 40, 255 };
    g->density = 12;
    look((Vector3){ 32, 6, 50 }, (Vector3){ 32, 0, 36 }, 50);
}
static void meadow_check(void) {
    int green[2] = { 0, 0 }, all = 0;
    for (float z = 30; z < 42; z += 0.25f)
        for (float x = 1; x < 6; x += 0.25f, all++)
            for (int k = 0; k < 2; k++) { Vector3 c = at((Vector3){ k ? 32 + x : 32 - x, 0, z }); green[k] += c.y > c.x * 1.3f && c.y > c.z * 1.3f; }
    CHECK(green[0] == 0 && green[1] > all * 6 / 10, "grass on %d of %d places where it is painted, on %d where it is not", green[1], all, green[0]);
    CHECK(Grass_Tufts() > 1000, "only %d tufts", Grass_Tufts());
}
// ---------- The ground's layers ----------
static void strips(int cells, int layers) {          // layer after layer from left to right
    ground = Terrain_Create(cells, 1);
    for (int z = 0; z <= cells; z++) for (int x = 0; x <= cells; x++) {
        TerrainWeights k = { { 0 } };
        k.w[x * layers / (cells + 1)] = 255;
        Terrain_SetWeights(ground, x, z, k);
    }
}
static const Color eight[8] = { { 200, 40, 40, 255 }, { 40, 200, 40, 255 }, { 40, 40, 200, 255 }, { 200, 200, 40, 255 }, { 200, 40, 200, 255 }, { 40, 200, 200, 255 }, { 220, 220, 220, 255 }, { 60, 60, 60, 255 } };
static void ground_material(const char *name, SurfaceMaterial m, int layer) {
    Material_Save(&m, TextFormat("%s/%s.mat", dir, name));
    Terrain_SetLayerTexture(ground, layer, TextFormat("%s.mat", name));
    Terrain_SetLayerTint(ground, layer, WHITE);
}
static void eight_build(void) {                    // six plain colours, one from a picture and one from a material
    sun(0, (Vector3){ 0, -1, 0 })->ambient = WHITE;
    strips(64, 8);
    for (int i = 0; i < 8; i++) Terrain_SetLayerTint(ground, i, eight[i]);
    picture("ground_five", eight[5], eight[5], eight[5], eight[5]);
    Terrain_SetLayerTexture(ground, 5, "ground_five.png");
    Terrain_SetLayerTint(ground, 5, WHITE);
    SurfaceMaterial m = matte();
    m.albedo = eight[2];
    ground_material("ground_two", m, 2);
    look((Vector3){ 32, 60, 32.1f }, (Vector3){ 32, 0, 32 }, 60);
}
static void eight_check(void) {
    for (int i = 0; i < 8; i++) {
        Vector3 c = at((Vector3){ 4 + (float)i * 8, 0, 32 }), k = { eight[i].r, eight[i].g, eight[i].b };
        const float light = (c.x + c.y + c.z) / (k.x + k.y + k.z);
        CHECK(light > 0.4f && Vector3Distance(c, Vector3Scale(k, light)) < 30, "layer %d is %.0f %.0f %.0f, painted %.0f %.0f %.0f", i, RGB(c), RGB(k));
    }
}
// Where red and blue ground are half and half: by height the red one's high half stands out, and the blue one's where the red is low
static void meet_build(void) {
    sun(0, (Vector3){ 0, -1, 0 })->ambient = WHITE;
    strips(16, 1);
    for (int z = 0; z <= 16; z++) for (int x = 0; x <= 16; x++) Terrain_SetWeights(ground, x, z, (TerrainWeights){ { 128, 127 } });
    picture("ground_high", WHITE, BLACK, WHITE, BLACK);
    SurfaceMaterial m = matte();
    m.albedo = (Color){ 220, 30, 30, 255 };
    SET(height_map, "ground_high");
    ground_material("ground_red", m, 0);
    m = matte();
    m.albedo = (Color){ 30, 30, 220, 255 };
    ground_material("ground_blue", m, 1);
    Terrain_SetLayerTiling(ground, 0, 0.25f);
    Terrain_SetGround(ground, (TerrainGround){ .blend = 1 });
    look((Vector3){ 8, 14, 8.1f }, (Vector3){ 8, 0, 8 }, 60);
}
static void meet_check(void) {
    Vector3 high = at((Vector3){ 9, 0, 9 }), low = at((Vector3){ 11, 0, 9 });
    CHECK(high.x > high.z * 3 && low.z > low.x * 2, "high red %.0f %.0f %.0f, low red %.0f %.0f %.0f", RGB(high), RGB(low));
}
// A slope of 80 degrees with a striped picture: the stripes stay as wide as they are
static void cliff_build(void) {
    sun(0, (Vector3){ 0, -1, 0 })->ambient = WHITE;
    strips(32, 1);
    for (int z = 0; z <= 32; z++) for (int x = 0; x <= 32; x++) Terrain_SetSample(ground, x, z, z < 16 ? 12 : z < 18 ? 12 - (float)(z - 15) * 6 + 6 : 0);
    picture("ground_stripes", WHITE, WHITE, BLACK, BLACK);
    Terrain_SetLayerTexture(ground, 0, "ground_stripes.png");
    Terrain_SetLayerTint(ground, 0, WHITE);
    Terrain_SetLayerTiling(ground, 0, 0.5f);
    Terrain_SetGround(ground, (TerrainGround){ .cliffs = 1 });
    look((Vector3){ 16, 6, 40 }, (Vector3){ 16, 6, 17 }, 40);
}
static void cliff_check(void) {
    int turns = 0;
    bool was = false;
    for (float y = 1; y < 11; y += 0.05f) {
        const bool light = at((Vector3){ 16.3f, y, 18 - y / 6 }).x > 100;
        turns += y > 1 && light != was;
        was = light;
    }
    CHECK(turns >= 8 && turns <= 12, "%d edges of stripes over 10 m of cliff, not 10", turns);
}
// Halves of a picture that lean left and right, the sun from the right
static void tilt_build(void) {
    sun(1, (Vector3){ -1, -0.6f, 0 })->ambient = BLACK;
    strips(16, 1);
    picture("ground_tilt", (Color){ 50, 128, 220, 255 }, (Color){ 206, 128, 220, 255 }, (Color){ 50, 128, 220, 255 }, (Color){ 206, 128, 220, 255 });
    SurfaceMaterial m = matte();
    SET(normal_map, "ground_tilt");
    ground_material("ground_tilt", m, 0);
    Terrain_SetLayerTiling(ground, 0, 0.25f);
    look((Vector3){ 8, 14, 8.1f }, (Vector3){ 8, 0, 8 }, 60);
}
static void tilt_check(void) {
    float left = at((Vector3){ 9, 0, 9 }).x, right = at((Vector3){ 11, 0, 9 }).x;
    CHECK(right > left * 1.5f && right > 60, "leaning to the sun %.0f, away %.0f", right, left);
}
static float knobs(float u, float v, int seed) {     // a repeating pattern of rounded stones, 0..1
    float best = 9;
    for (int j = 0; j < 5; j++) for (int i = 0; i < 5; i++) {
        const unsigned h = (unsigned)(i * 7349 + j * 9151 + seed * 3571) * 2654435761u;
        float dx = fabsf(u * 5 - ((float)i + 0.2f + (float)(h >> 24) / 430.0f)), dy = fabsf(v * 5 - ((float)j + 0.2f + (float)(h >> 16 & 255) / 430.0f));
        dx = fminf(dx, 5 - dx); dy = fminf(dy, 5 - dy);
        best = fminf(best, sqrtf(dx * dx + dy * dy) / (0.5f + (float)(h >> 8 & 255) / 900.0f));
    }
    return best < 1 ? sqrtf(1 - best * best) : 0;
}
static void stony(const char *name, Color low, Color high, int seed, float bumps, float bands, int layer) {
    enum { N = 512 };
    Image c = GenImageColor(N, N, low), n = GenImageColor(N, N, WHITE), h = GenImageColor(N, N, BLACK);
    float *e = malloc(sizeof *e * N * N);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        const float u = (float)x / N, v = (float)y / N;
        e[y * N + x] = (bands > 0 ? 0.6f * fabsf(sinf(v * PI * bands + 0.8f * sinf(u * 2 * PI))) : 0) + 0.7f * knobs(u, v, seed) + 0.3f * knobs(fmodf(u * 3, 1), fmodf(v * 3, 1), seed + 5) + 0.05f * (float)GetRandomValue(0, 100) / 100;
    }
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        const float k = Clamp(e[y * N + x], 0, 1), dx = (e[y * N + (x + 1) % N] - e[y * N + (x + N - 1) % N]) * bumps, dy = (e[(y + 1) % N * N + x] - e[(y + N - 1) % N * N + x]) * bumps;
        const Vector3 d = Vector3Normalize((Vector3){ -dx, dy, 1 });
        ImageDrawPixel(&c, x, y, ColorLerp(low, high, k));
        ImageDrawPixel(&h, x, y, GREY((unsigned char)(k * 255)));
        ImageDrawPixel(&n, x, y, (Color){ (unsigned char)(127.5f + d.x * 127), (unsigned char)(127.5f + d.y * 127), (unsigned char)(127.5f + d.z * 127), 255 });
    }
    free(e);
    ExportImage(c, TextFormat("%s/%s.png", dir, name)); ExportImage(n, TextFormat("%s/%s_n.png", dir, name)); ExportImage(h, TextFormat("%s/%s_h.png", dir, name));
    UnloadImage(c); UnloadImage(n); UnloadImage(h);
    SurfaceMaterial m = matte();
    m.roughness = 0.85f;
    snprintf(m.albedo_map, sizeof m.albedo_map, "%s.png", name);
    snprintf(m.normal_map, sizeof m.normal_map, "%s_n.png", name);
    snprintf(m.height_map, sizeof m.height_map, "%s_h.png", name);
    ground_material(name, m, layer);
}
static void valley_build(void) {                   // nothing to check: the picture
    CLight *l = sun(1.3f, (Vector3){ -0.7f, -0.45f, -0.35f });
    l->ambient = (Color){ 80, 86, 98, 255 };
    l->shadows = SHADOWS_SOFT;
    sky(SKY_GRADIENT, 0.6f);
    strips(128, 1);
    for (int z = 0; z <= 128; z++) for (int x = 0; x <= 128; x++) {
        const float path = fabsf((float)x - 64 - 9 * sinf((float)z * 0.06f)), up = Clamp((path - 14) / 5, 0, 1);
        Terrain_SetSample(ground, x, z, 11 * up * up * (3 - 2 * up) + 0.5f * sinf((float)x * 0.31f) * cosf((float)z * 0.27f));
        const float rock = Clamp((path - 12) / 4, 0, 1), dirt = Clamp((6 - path) / 5, 0, 1);
        Terrain_SetWeights(ground, x, z, (TerrainWeights){ { (unsigned char)(255 * (1 - rock) * (1 - dirt)), 0, (unsigned char)(255 * rock), 0, 0, (unsigned char)(255 * (1 - rock) * dirt) } });
    }
    stony("valley_moss", (Color){ 40, 52, 22, 255 }, (Color){ 96, 112, 48, 255 }, 1, 3, 0, 0);
    stony("valley_rock", (Color){ 66, 62, 58, 255 }, (Color){ 150, 142, 130, 255 }, 2, 6, 6, 2);
    stony("valley_path", (Color){ 74, 56, 40, 255 }, (Color){ 150, 128, 104, 255 }, 3, 5, 0, 5);
    Terrain_SetLayerTiling(ground, 2, 0.16f);
    Terrain_SetGround(ground, TERRAIN_GROUND_NEW);
    look((Vector3){ 66, Terrain_HeightAt(ground, 66, 84) + 1.9f, 84 }, (Vector3){ 57, 2.4f, 52 }, 60);
}
static CSky *real_sky(float height, float turn, float clouds, float high) {      // the sun this many degrees up
    const float up = height * DEG2RAD, t = turn * DEG2RAD;
    CLight *l = sun(1.2f, (Vector3){ -cosf(up) * sinf(t), -sinf(up), cosf(up) * cosf(t) });
    l->shadows = SHADOWS_SOFT;
    CSky *s = sky(SKY_REALISTIC, 0.55f);
    s->clouds = clouds; s->high_clouds = high;
    strips(256, 1);
    for (int z = 0; z <= 256; z++) for (int x = 0; x <= 256; x++) Terrain_SetSample(ground, x, z, 5 * sinf((float)x * 0.05f) * cosf((float)z * 0.04f));
    look((Vector3){ 128, 9, 200 }, (Vector3){ 128, 22, 140 }, 70);
    return s;
}
static void noon_build(void) { real_sky(50, 60, 0.45f, 0.5f); }
static void dusk_build(void) { real_sky(4, 15, 0.4f, 0.7f); }
static void late_build(void) { real_sky(-12, 15, 0.15f, 0)->stars = 1.5f; }
static void grey_build(void) { real_sky(40, 60, 1, 0); }
// How much of the sky before the camera is blue, and how much is bright and grey
static void sky_parts(float *blue, float *white, Vector3 *mean) {
    int n = 0, b = 0, g = 0;
    Vector3 sum = { 0 };
    for (int y = 0; y < 20; y++) for (int x = 0; x < 20; x++, n++) {
        const Vector3 c = at((Vector3){ 128 + ((float)x - 9.5f) * 8, 14 + (float)y * 3.5f, 100 });
        if (c.z > c.x + 45) b++; else if (c.x > 90 && fabsf(c.z - c.x) < 40) g++;
        sum = Vector3Add(sum, c);
    }
    *blue = (float)b / (float)n; *white = (float)g / (float)n; *mean = Vector3Scale(sum, 1.0f / (float)n);
}
static void noon_check(void) {
    float blue, white; Vector3 m;
    sky_parts(&blue, &white, &m);
    CHECK(blue > 0.15f && white > 0.2f, "a half clouded noon: %.2f blue, %.2f cloud", blue, white);
}
static void dusk_check(void) {
    const Vector3 low = Vector3Scale(Vector3Add(at((Vector3){ 85, 14, 100 }), at((Vector3){ 175, 14, 100 })), 0.5f);     // beside the sun
    CHECK(low.x > low.z + 30, "the sky near a low sun: %.0f %.0f %.0f, wanted redder than blue", RGB(low));
}
static void late_check(void) {
    float blue, white; Vector3 m;
    sky_parts(&blue, &white, &m);
    CHECK(m.x + m.y + m.z < 120, "the sky at night: %.0f %.0f %.0f, wanted dark", RGB(m));
}
static void grey_check(void) {
    float blue, white; Vector3 m;
    sky_parts(&blue, &white, &m);
    CHECK(blue < 0.1f && m.x > 60, "an overcast sky: %.2f blue, mean %.0f %.0f %.0f", blue, RGB(m));
}
static CWater *lake(float level, float clarity) {
    Entity e = Scene_Create(w, "Lake", ENTITY_NULL);
    CTransform *t = World_GetRaw(w, e, World_FindComponent(w, "Transform"));
    t->position = (Vector3){ 128, level, 128 };
    CWater *water = add(e, "Water", &CWaterType);
    water->size = (Vector2){ 900, 900 };
    water->clarity = clarity;
    return water;
}
static void shore_build(void) {
    real_sky(35, 70, 0.4f, 0.4f);
    for (int z = 0; z <= 256; z++) for (int x = 0; x <= 256; x++) {
        const float d = hypotf((float)x - 128, (float)z - 110) - 60 + 9 * sinf((float)x * 0.09f) + 5 * cosf((float)z * 0.13f);
        Terrain_SetSample(ground, x, z, Clamp(d * 0.14f, -7, 9));
        Terrain_SetSplat(ground, x, z, d > 6 ? (Color){ 255, 0, 0, 0 } : (Color){ 0, 0, 0, 255 });
    }
    lake(-0.4f, 6);
    thing("gen:box", material("post", (Color){ 130, 90, 60, 255 }, 0, 0.9f), (Vector3){ 128, -1, 158 }, (Vector3){ 1, 5, 1 });
    look((Vector3){ 128, 3.2f, 172 }, (Vector3){ 126, -0.5f, 140 }, 60);
}
static void sea_build(void) {
    real_sky(12, 20, 0.35f, 0.6f);
    for (int z = 0; z <= 256; z++) for (int x = 0; x <= 256; x++) Terrain_SetSample(ground, x, z, -30);
    CWater *water = lake(0, 12);
    water->size = (Vector2){ 6000, 6000 };
    water->waves = 1.6f; water->wave_length = 30;
    look((Vector3){ 128, 4, 200 }, (Vector3){ 128, 2.2f, 170 }, 60);
}
static void depths_build(void) {                  // white boxes with their tops 0.5 and 4 m under calm water, from above
    sun(0, (Vector3){ 0, -1, 0 })->ambient = WHITE;
    CWater *water = lake(0, 4);
    water->ripples = water->caustics = water->foam = 0;
    const char *white = material("bottom", WHITE, 0, 1);
    thing("gen:box", white, (Vector3){ -2, -1, 0 }, (Vector3){ 2, 1, 2 });
    thing("gen:box", white, (Vector3){ 2, -4.5f, 0 }, (Vector3){ 2, 1, 2 });
    look((Vector3){ 0, 8, 0.1f }, (Vector3){ 0, 0, 0 }, 50);
}
static void depths_check(void) {
    const Vector3 a = at((Vector3){ -2, -0.5f, 0 }), b = at((Vector3){ 2, -4, 0 });
    CHECK(a.y > b.y + 40 && b.z > b.x + 20, "0.5 m down %.0f %.0f %.0f, 4 m down %.0f %.0f %.0f: wanted the deeper one darker and bluer", RGB(a), RGB(b));
}
static void below_build(void) {
    shore_build();
    look((Vector3){ 128, -2.5f, 154 }, (Vector3){ 128, -1.0f, 150 }, 90);
}
static void shore_check(void) {
    const Vector3 post_ = at((Vector3){ 128, 0.6f, 158.5f }), shallow = at((Vector3){ 128, -0.4f, 166 });
    CHECK(post_.x > post_.z, "a post out of the water: %.0f %.0f %.0f, wanted its own brown", RGB(post_));
    CHECK(shallow.y > shallow.x + 15 && shallow.z > shallow.x + 15, "water: %.0f %.0f %.0f, wanted blue and green", RGB(shallow));
}
static void below_check(void) {
    const Vector3 far_ = at((Vector3){ 128, -2.5f, 100 });
    CHECK(far_.z > far_.x + 15 && far_.x + far_.y + far_.z < 420, "under water, far off: %.0f %.0f %.0f, wanted the water's colour", RGB(far_));
}
// Hills with walls, houses and 1,500 small things among them, from many places: leaving out what is hidden must not change a pixel
static void mirrored_build(void) {                // a wedge and its mirrored copies: one alone, and two drawn together
    sun(1, (Vector3){ -0.3f, -0.4f, -1 })->ambient = GREY(40);
    const char *m = material("mirrored", (Color){ 200, 120, 40, 255 }, 0, 1), *o = material("mirrored_one", (Color){ 200, 120, 40, 255 }, 0, 1);
    thing("gen:box", m, (Vector3){ -3, 0, 0 }, (Vector3){ 1.5f, 1.5f, 1.5f });
    thing("gen:box", o, (Vector3){ -1, 0, 0 }, (Vector3){ -1.5f, 1.5f, 1.5f });
    thing("gen:box", m, (Vector3){ 1, 0, 0 }, (Vector3){ -1.5f, 1.5f, 1.5f });
    thing("gen:box", m, (Vector3){ 3, 0, 0 }, (Vector3){ -1.5f, 1.5f, 1.5f });
    look((Vector3){ 0, 0, 8 }, (Vector3){ 0 }, 60);
}
static void mirrored_check(void) {
    const float a = at((Vector3){ -3, 0, 0.75f }).x, b = at((Vector3){ -1, 0, 0.75f }).x, c = at((Vector3){ 1, 0, 0.75f }).x, d = at((Vector3){ 3, 0, 0.75f }).x;
    CHECK(a > 100 && fabsf(a - b) < 4 && fabsf(a - c) < 4 && fabsf(a - d) < 4, "a box %.0f, mirrored alone %.0f, mirrored in a batch %.0f %.0f", a, b, c, d);
}
static float chance(void) { static uint32_t h = 12345; h = h * 1664525u + 1013904223u; return (float)(h >> 8) / 16777216.0f; }
static void behind_build(void) {
    sun(0.8f, (Vector3){ -0.5f, -1, -0.3f })->ambient = GREY(90);
    strips(256, 1);
    for (int z = 0; z <= 256; z++) for (int x = 0; x <= 256; x++) Terrain_SetSample(ground, x, z, 9 * sinf((float)x * 0.045f) * cosf((float)z * 0.038f));
    const char *mats[4] = { material("town_a", (Color){ 220, 60, 50, 255 }, 0, 1), material("town_b", (Color){ 240, 220, 60, 255 }, 0, 1), material("town_c", (Color){ 60, 90, 230, 255 }, 0, 1), material("town_d", GREY(200), 0, 1) };
    for (int i = 0; i < 1700; i++) {
        const float x = 40 + chance() * 176, z = 40 + chance() * 176, y = Terrain_HeightAt(ground, x, z);
        const float side = i % 7 == 0 ? -1.0f : 1.0f;                                  // some are mirrored
        const Vector3 size = i < 120 ? (Vector3){ 6 + chance() * 10, 5 + chance() * 5, 0.4f } : i < 200 ? (Vector3){ 7, 6, 7 } : (Vector3){ 0.3f + chance(), 0.3f + chance() * 1.5f, 0.3f + chance() };
        thing(i > 200 && i % 3 == 0 ? "gen:ball" : "gen:box", mats[i < 200 ? 3 : i % 3], (Vector3){ x, y + size.y * 0.4f, z }, (Vector3){ size.x * side, size.y, size.z });
        ((CTransform *)World_GetRaw(w, last_thing, World_FindComponent(w, "Transform")))->rotation = QuaternionFromAxisAngle((Vector3){ 0, 1, 0 }, chance() * 2 * PI);
    }
    look((Vector3){ 128, 2 + Terrain_HeightAt(ground, 128, 200), 200 }, (Vector3){ 128, 5, 100 }, 65);
}
static unsigned char *behind_view(bool hide) {
    Scene_SetHiding(hide);
    ClearBackground((Color){ 20, 20, 30, 255 });
    BeginMode3D(cam);
    Scene_Lighting(w, models, ground, cam.position);
    Terrain_Draw(ground, cam.position);
    Scene_Draw(w, models);
    EndMode3D();
    Render_Flush();
    return Render_ReadScreen(W, H);
}
static void behind_check(void) {
    int hidden = 0, all = 0, wrong = 0, worst = 0;
    double spent[2] = { 0 };
    for (int v = 0; v < 24; v++) {
        const float x = 60 + chance() * 136, z = 60 + chance() * 136, a = chance() * 2 * PI;
        const Vector3 from = { x, Terrain_HeightAt(ground, x, z) + 1.7f + (v % 4 == 3 ? 12.0f : 0), z };
        look(from, (Vector3){ x + sinf(a), from.y - 0.05f, z + cosf(a) }, 65);
        const double t0 = GetTime();
        unsigned char *with = behind_view(true);
        const double t1 = GetTime();
        const SceneCullStats s = Scene_CullStats();
        unsigned char *without = behind_view(false);
        spent[0] += t1 - t0; spent[1] += GetTime() - t1;
        int bad = 0;
        for (int i = 0; with && without && i < W * H; i++) bad += abs(with[i * 4] - without[i * 4]) + abs(with[i * 4 + 1] - without[i * 4 + 1]) + abs(with[i * 4 + 2] - without[i * 4 + 2]) > 30;
        if (bad > 100 && shots) {
            printf("view %d: %d pixels, from %.2f %.2f %.2f to %.2f %.2f\n", v, bad, from.x, from.y, from.z, cam.target.x, cam.target.z);
            ExportImage((Image){ with, W, H, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 }, TextFormat("%s/behind_with.png", shots));
            ExportImage((Image){ without, W, H, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 }, TextFormat("%s/behind_without.png", shots));
        }
        free(with); free(without);
        hidden += s.hidden; all += s.hidden + s.drawn; wrong += bad; if (bad > worst) worst = bad;
    }
    Scene_SetHiding(true);
    printf("behind: %d of %d models in view were hidden; %d pixels differ in 24 views, at most %d in one; %.1f ms a view, %.1f without\n", hidden, all, wrong, worst, spent[0] / 24 * 1000, spent[1] / 24 * 1000);
    CHECK(hidden * 3 > all, "only %d of %d were left out", hidden, all);
    CHECK(worst < 40, "%d pixels of a view are missing", worst);
}
static void forest_build(void) {                  // nothing to check: the picture
    CLight *l = sun(1.1f, (Vector3){ -0.6f, -0.55f, 0.35f });
    l->ambient = (Color){ 90, 95, 105, 255 };
    l->shadows = SHADOWS_SOFT;
    CSky *s = sky(SKY_GRADIENT, 0.7f);
    s->color = (Color){ 190, 205, 215, 255 };
    wind(0.8f);
    hills(256, 3);
    for (int z = 0; z <= 256; z++) for (int x = 0; x <= 256; x++) Terrain_SetSplat(ground, x, z, fabsf((float)x - 128 - 6 * sinf((float)z * 0.05f)) < 2.5f ? (Color){ 255, 0, 0, 0 } : (Color){ 0, 255, 0, 0 });
    CGrass *g = add(Scene_Create(w, "Grass", ENTITY_NULL), "Grass", &CGrassType);
    g->layer = 1; g->density = 10; g->distance = 80;
    CScatter *t = trees("forest", 45);
    t->cull_distance = 0;
    t->tint_a = (Color){ 255, 235, 170, 255 }; t->tint_b = (Color){ 170, 215, 160, 255 };
    ScatterRules r = { .density = 1.6f, .min_scale = 0.8f, .max_scale = 1.5f, .max_slope = 45, .min_spacing = 5, .seed = 3 };
    Scatter_FillRect(Scatter_Get(dir, t->data), ground, 134, 0, 256, 256, &r);
    Scatter_FillRect(Scatter_Get(dir, t->data), ground, 0, 0, 119, 256, &r);
    float y = Terrain_HeightAt(ground, 128, 190);
    look((Vector3){ 128, y + 2.2f, 190 }, (Vector3){ 125, y + 1.2f, 160 }, 55);
}

static const struct { const char *name; void (*build)(void), (*check)(void); } scenes[] = {
    { "flat", flat_build, flat_check }, { "even", even_build, even_check }, { "gradient", gradient_build, gradient_check }, { "preview", preview_build, preview_check },
    { "room", room_build, room_check }, { "shadow", shadow_build, shadow_check }, { "bumps", bumps_build, bumps_check },
    { "packs", packs_build, packs_check }, { "maps", maps_build, maps_check }, { "metal", metal_build, metal_check }, { "relief", relief_build, relief_check },
    { "coat", coat_build, coat_check }, { "grain", grain_build, grain_check }, { "leaf", leaf_build, leaf_check }, { "closed", closed_build, closed_check },
    { "open", open_build, open_check }, { "lamp", lamp_build, lamp_check }, { "sharp", sharp_build, sharp_check }, { "yard", yard_build, yard_check }, { "crease", crease_build, crease_check },
    { "focus", focus_build, focus_check }, { "idle", idle_build, idle_check }, { "depth", depth_build, depth_check }, { "mirror", mirror_build, mirror_check },
    { "rays", rays_build, rays_check }, { "moving", moving_build, moving_check }, { "turning", turning_build, turning_check }, 
    { "jagged", jagged_build, jagged_check }, { "edges", edges_build, edges_check }, { "frames", frames_build, frames_check }, { "trail", trail_build, trail_check }, { "spin", spin_build, spin_check },
    { "dim", dim_build, dim_check }, { "table", table_build, table_check }, { "bright", bright_build, dim_check }, { "area", area_build, area_check }, { "night", night_build, night_check },
    { "flare", flare_build, flare_check }, { "hidden", hidden_build, hidden_check },
    { "nodes", nodes_build, nodes_check }, { "small", small_build, small_check }, { "bare", bare_build, bare_check }, 
    { "decals", decals_build, decals_check }, { "glass", glass_build, glass_check }, { "layers", layers_build, layers_check }, { "again", again_build, again_check }, { "gallery", gallery_build, show_check },
    { "many", many_build, many_check }, { "kinds", kinds_build, kinds_check },
    { "mist", mist_build, mist_check }, { "box", box_build, box_check }, { "cone", cone_build, cone_check }, { "shafts", shafts_build, show_check },
    { "skin", skin_build, skin_check }, { "heads", heads_build, show_check },
    { "lean", lean_build, lean_check }, { "cards", cards_build, cards_check }, { "meadow", meadow_build, meadow_check }, { "forest", forest_build, show_check },
    { "eight", eight_build, eight_check }, { "meet", meet_build, meet_check }, { "cliff", cliff_build, cliff_check }, { "tilt", tilt_build, tilt_check }, { "valley", valley_build, show_check },
    { "noon", noon_build, noon_check }, { "dusk", dusk_build, dusk_check }, { "late", late_build, late_check }, { "grey", grey_build, grey_check },
    { "shore", shore_build, shore_check }, { "mirrored", mirrored_build, mirrored_check }, { "behind", behind_build, behind_check }, { "depths", depths_build, depths_check }, { "sea", sea_build, show_check }, { "below", below_build, below_check },
    { "town", town_build, show_check }, { "show", show_build, show_check },
};
#define SCENES (int)(sizeof scenes / sizeof *scenes)
static bool listed(const char *list, const char *name) {
    size_t n = strlen(name);
    for (const char *s = list; (s = strstr(s, name)); s += n) if ((s == list || s[-1] == ',') && (!s[n] || s[n] == ',')) return true;
    return false;
}
#define FRAMES 4

// ---------- Running ----------

static Mesh card_mesh(void) {                     // 1 x 1 m facing +z, v down
    Mesh m = { .vertexCount = 4, .triangleCount = 2 };
    static const float p[] = { -0.5f, 0.5f, 0, -0.5f, -0.5f, 0, 0.5f, -0.5f, 0, 0.5f, 0.5f, 0 }, n[] = { 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1 }, t[] = { 0, 0, 0, 1, 1, 1, 1, 0 };
    static const unsigned short i[] = { 0, 1, 2, 0, 2, 3 };
    m.vertices = memcpy(MemAlloc(sizeof p), p, sizeof p);
    m.normals = memcpy(MemAlloc(sizeof n), n, sizeof n);
    m.texcoords = memcpy(MemAlloc(sizeof t), t, sizeof t);
    m.indices = memcpy(MemAlloc(sizeof i), i, sizeof i);
    UploadMesh(&m, false);
    return m;
}
// A life-size head, more or less: a ball pushed out and in
static float bump_of(Vector3 d, float x, float y, float z, float wide, float high, float out) {
    float a = (d.x - x) / wide, b = (d.y - y) / high;
    return d.z * z > 0 ? out * expf(-a * a - b * b) : 0;
}
static Mesh head_mesh(void) {
    Mesh m = GenMeshSphere(1, 160, 160);
    for (int i = 0; i < m.vertexCount; i++) {
        float *p = m.vertices + i * 3;
        Vector3 d = Vector3Normalize((Vector3){ p[0], p[1], p[2] });
        float r = 0.092f + 0.028f * d.y * d.y + (d.z < 0 ? 0.012f * d.z * d.z : 0) - 0.018f * fmaxf(-d.y, 0) * fabsf(d.x);
        r += bump_of(d, 0, -0.06f, 1, 0.12f, 0.17f, 0.016f) + bump_of(d, 0, -0.17f, 1, 0.13f, 0.08f, 0.012f);                    // nose
        r += bump_of(d, 0.33f, 0.17f, 1, 0.17f, 0.10f, -0.011f) + bump_of(d, -0.33f, 0.17f, 1, 0.17f, 0.10f, -0.011f);           // eyes
        r += bump_of(d, 0.33f, 0.16f, 1, 0.11f, 0.055f, 0.007f) + bump_of(d, -0.33f, 0.16f, 1, 0.11f, 0.055f, 0.007f);
        r += bump_of(d, 0, 0.36f, 1, 0.5f, 0.08f, 0.004f) + bump_of(d, 0.42f, -0.15f, 1, 0.2f, 0.16f, 0.005f) + bump_of(d, -0.42f, -0.15f, 1, 0.2f, 0.16f, 0.005f);
        r += bump_of(d, 0, -0.42f, 1, 0.2f, 0.045f, 0.006f) + bump_of(d, 0, -0.52f, 1, 0.17f, 0.045f, 0.007f) - bump_of(d, 0, -0.47f, 1, 0.22f, 0.018f, 0.005f);   // lips
        r += bump_of(d, 0, -0.76f, 1, 0.2f, 0.1f, 0.010f);                                                                       // chin
        p[0] = d.x * r * 0.86f; p[1] = d.y * r; p[2] = d.z * r;
    }
    if (m.vertexCount < 1) return m;
    Vector3 *sum = calloc((size_t)m.vertexCount, sizeof *sum);
    for (int t = 0; t < m.triangleCount; t++) {
        int v[3];
        for (int k = 0; k < 3; k++) v[k] = m.indices ? m.indices[t * 3 + k] : t * 3 + k;
        Vector3 q[3];
        for (int k = 0; k < 3; k++) q[k] = (Vector3){ m.vertices[v[k] * 3], m.vertices[v[k] * 3 + 1], m.vertices[v[k] * 3 + 2] };
        Vector3 n = Vector3CrossProduct(Vector3Subtract(q[1], q[0]), Vector3Subtract(q[2], q[0]));
        for (int k = 0; k < 3; k++) sum[v[k]] = Vector3Add(sum[v[k]], n);
    }
    // (corners that lie in the same place share their direction)
    for (int i = 0; i < m.vertexCount; i++) {
        Vector3 n = { 0 };
        const float *a = m.vertices + i * 3;
        for (int k = 0; k < m.vertexCount; k++) {
            const float *b = m.vertices + k * 3;
            if (fabsf(a[0] - b[0]) < 1e-6f && fabsf(a[1] - b[1]) < 1e-6f && fabsf(a[2] - b[2]) < 1e-6f) n = Vector3Add(n, sum[k]);
        }
        n = Vector3Normalize(n);
        memcpy(m.normals + i * 3, &n, 12);
    }
    free(sum);
    UpdateMeshBuffer(m, 0, m.vertices, m.vertexCount * 12, 0);
    UpdateMeshBuffer(m, 2, m.normals, m.vertexCount * 12, 0);
    return m;
}
// A trunk of eight sides and a crown of leaf cards turned every way
static Mesh tree_mesh(void) {
    enum { CARDS = 170, V = 8 * 6 + CARDS * 6 };
    Mesh m = { .vertexCount = V, .triangleCount = V / 3 };
    m.vertices = MemAlloc(V * 12); m.normals = MemAlloc(V * 12); m.texcoords = MemAlloc(V * 8);
    int n = 0;
    static const float ax[6] = { 0, 1, 1, 0, 1, 0 }, ay[6] = { 0, 0, 1, 0, 1, 1 };
    for (int i = 0; i < 8; i++)
        for (int k = 0; k < 6; k++, n++) {
            float a = ((float)i + (1 - ax[k])) / 8 * 2 * PI, y = ay[k] * 4.5f, r = 0.28f - 0.2f * ay[k];
            Vector3 p = { cosf(a) * r, y, sinf(a) * r }, d = { cosf(a), 0, sinf(a) };
            memcpy(m.vertices + n * 3, &p, 12); memcpy(m.normals + n * 3, &d, 12);
            m.texcoords[n * 2] = 0.1f + 0.2f * ax[k]; m.texcoords[n * 2 + 1] = 0.5f;
        }
    SetRandomSeed(9);
    for (int i = 0; i < CARDS; i++) {
        Vector3 d = Vector3Normalize((Vector3){ (float)GetRandomValue(-100, 100), (float)GetRandomValue(-100, 100) + 0.5f, (float)GetRandomValue(-100, 100) });
        float r = 0.5f + 0.5f * (float)GetRandomValue(0, 100) / 100.0f;
        Vector3 c = { d.x * r * 1.9f, 4.2f + d.y * r * 1.7f, d.z * r * 1.9f };
        Vector3 u = Vector3Normalize(Vector3CrossProduct(d, (Vector3){ (float)GetRandomValue(-100, 100), 101, (float)GetRandomValue(-100, 100) })), v = Vector3CrossProduct(d, u);
        for (int k = 0; k < 6; k++, n++) {
            Vector3 p = Vector3Add(c, Vector3Add(Vector3Scale(u, (ax[k] - 0.5f) * 1.3f), Vector3Scale(v, (ay[k] - 0.5f) * 1.3f)));
            memcpy(m.vertices + n * 3, &p, 12); memcpy(m.normals + n * 3, &d, 12);
            m.texcoords[n * 2] = 0.5f + 0.5f * ax[k]; m.texcoords[n * 2 + 1] = ay[k];
        }
    }
    UploadMesh(&m, false);
    return m;
}
static Model model_of(Mesh mesh) { return LoadModelFromMesh(mesh); }

static void on_init(World *world) {
    (void)world;
    MakeDirectory(dir);
    if (shots) MakeDirectory(shots);
    models = ModelCache_Create(dir, true);
    Model ball = model_of(GenMeshSphere(0.5f, 48, 48)), box = model_of(GenMeshCube(1, 1, 1)), flat = model_of(card_mesh()), head = model_of(head_mesh()), tree = model_of(tree_mesh());
    ModelCache_SetGenerated(models, "gen:ball", &ball);
    ModelCache_SetGenerated(models, "gen:box", &box);
    ModelCache_SetGenerated(models, "gen:card", &flat);
    ModelCache_SetGenerated(models, "gen:head", &head);
    ModelCache_SetGenerated(models, "gen:tree", &tree);
}
static void on_update(World *world, float dt) { (void)world; (void)dt; }

static void on_draw(World *world) {
    (void)world;
    static double began;
    if (frame == 0) {
        w = World_Create();
        Scene_Register(w);
        scenes[scene_at].build();
        Scene_UpdateTransforms(w);
        began = GetTime();
    }
    if (scenes[scene_at].build == preview_build) CHECK(Material_DrawPreview(models, "mirror.mat", PREVIEW_BALL, 0, preview), "no preview drawn");
    if (scenes[scene_at].build == moving_build || scenes[scene_at].build == trail_build) move_step(frame);
    if (scenes[scene_at].build == turning_build || scenes[scene_at].build == spin_build) turn_step(frame);
    PostFx_SetRoot(dir);
    for (int again = 0; again < (timing ? repeat : 1); again++) {
    bool passes = PostFx_Begin(w);
    ClearBackground((Color){ 20, 20, 30, 255 });
    BeginMode3D(cam);
    Scene_Lighting(w, models, ground, cam.position);
    if (ground) Terrain_Draw(ground, cam.position);
    Scene_Draw(w, models);
    Scene_DrawViewModels(w, models);
    EndMode3D();
    (void)passes;
    PostFx_End();
    Render_Flush();
    }
    Material_WaitForPictures();
    int frames = timing ? 60 : scenes[scene_at].build == idle_build ? 100 : FRAMES;
    if (++frame < frames) return;
    W = GetScreenWidth(); H = GetScreenHeight();
    px = Render_ReadScreen(W, H);
    if (timing) printf("%-10s %.2f ms a frame\n", scenes[scene_at].name, (GetTime() - began) * 1000 / frames / repeat);
    int before = failed;
    if (px && timing) (void)before;               // (other frames than the checks were made for)
    else if (px) scenes[scene_at].check();
    else CHECK(false, "no pixels");
    printf("%-10s %s\n", scenes[scene_at].name, failed == before ? "ok" : "FAILED");
    if (shots) TakeScreenshot(TextFormat("%s/%s.png", shots, scenes[scene_at].name));
    free(px);
    World_Destroy(w);
    if (ground) Terrain_Free(ground);
    ground = NULL;
    frame = 0;
    scene_at++;
    while (only && scene_at < SCENES && !listed(only, scenes[scene_at].name)) scene_at++;
    if (scene_at == SCENES) App_RequestQuit(), scene_at = 0;
}

static void on_shutdown(World *world) {
    (void)world;
    ModelCache_Destroy(models);
    Shadows_Unload();
    PostFx_Unload();
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--dir") == 0 && i + 1 < argc) snprintf(dir, sizeof dir, "%s", argv[++i]);
        else if (strcmp(argv[i], "--shots") == 0 && i + 1 < argc) shots = argv[++i];
        else if (strcmp(argv[i], "--time") == 0) timing = true;
        else if (strcmp(argv[i], "--repeat") == 0 && i + 1 < argc) { repeat = atoi(argv[++i]); if (repeat < 1) repeat = 1; }
        else if (strcmp(argv[i], "--from") == 0 && i + 1 < argc) { i++; while (scene_at < SCENES - 1 && strcmp(scenes[scene_at].name, argv[i]) != 0) scene_at++; }
        else if (strcmp(argv[i], "--only") == 0 && i + 1 < argc) { only = argv[++i]; while (scene_at < SCENES - 1 && !listed(only, scenes[scene_at].name)) scene_at++; }
        else { printf("Unknown option %s (see the top of bench_environment.c)\n", argv[i]); return 1; }
    }
    AppConfig cfg = { .title = "EndBullet environment checks", .width = 1280, .height = 720,
                      .on_init = on_init, .on_update = on_update, .on_draw = on_draw, .on_shutdown = on_shutdown };
    App_Run(&cfg);
    printf(failed ? "bench_environment: %d checks FAILED\n" : "bench_environment: all checks passed\n", failed);
    return failed ? 1 : 0;
}
