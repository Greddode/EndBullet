// Checks the sky's light, reflection probes and materials by their pixels (needs a display; under Xvfb it runs on software
// GL). It draws a set of small scenes into the window and looks at what comes out. Exits 1 when a check fails.
//
//   ./bench_environment [--dir tmp_folder] [--shots folder] [--time]      --shots: a PNG of each scene; --time: frame times
#include "engine/app.h"
#include "engine/lighting.h"
#include "engine/material.h"
#include "engine/reflection_probe.h"
#include "engine/render.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "engine/shadows.h"
#include "engine/sky.h"
#include <raylib.h>
#include "rlcompat.h"
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char dir[512] = "bench_environment_tmp";
static const char *shots;
static bool timing;
static ModelCache *models;
static int frame, scene_at, failed;
static Camera3D cam;
static World *w;

#define CHECK(ok, ...) do { if (!(ok)) { failed++; printf("  FAILED: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

// ---------- Building ----------

static void *add(Entity e, const char *type, const TypeInfo *t) {
    void *c = World_AddRaw(w, e, World_FindComponent(w, type));
    Reflect_SetDefaults(t, c);
    return c;
}

static CModel *thing(const char *model, const char *material, Vector3 at, Vector3 size) {
    Entity e = Scene_Create(w, model, ENTITY_NULL);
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

static const struct { const char *name; void (*build)(void), (*check)(void); } scenes[] = {
    { "flat", flat_build, flat_check }, { "even", even_build, even_check }, { "gradient", gradient_build, gradient_check },
    { "room", room_build, room_check }, { "shadow", shadow_build, shadow_check }, { "show", show_build, show_check },
};
#define SCENES (int)(sizeof scenes / sizeof *scenes)
#define FRAMES 4

// ---------- Running ----------

static Model model_of(Mesh mesh) { return LoadModelFromMesh(mesh); }

static void on_init(World *world) {
    (void)world;
    MakeDirectory(dir);
    if (shots) MakeDirectory(shots);
    models = ModelCache_Create(dir, true);
    Model ball = model_of(GenMeshSphere(0.5f, 48, 48)), box = model_of(GenMeshCube(1, 1, 1));
    ModelCache_SetGenerated(models, "gen:ball", &ball);
    ModelCache_SetGenerated(models, "gen:box", &box);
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
    ClearBackground((Color){ 20, 20, 30, 255 });
    BeginMode3D(cam);
    Scene_Lighting(w, models, NULL, cam.position);
    Scene_Draw(w, models);
    EndMode3D();
    Render_Flush();
    int frames = timing ? 60 : FRAMES;
    if (++frame < frames) return;
    W = GetScreenWidth(); H = GetScreenHeight();
    px = Render_ReadScreen(W, H);
    if (timing) printf("%-10s %.2f ms a frame\n", scenes[scene_at].name, (GetTime() - began) * 1000 / frames);
    int before = failed;
    if (px) scenes[scene_at].check();
    else CHECK(false, "no pixels");
    printf("%-10s %s\n", scenes[scene_at].name, failed == before ? "ok" : "FAILED");
    if (shots) TakeScreenshot(TextFormat("%s/%s.png", shots, scenes[scene_at].name));
    free(px);
    World_Destroy(w);
    frame = 0;
    if (++scene_at == SCENES) App_RequestQuit(), scene_at = 0;
}

static void on_shutdown(World *world) {
    (void)world;
    ModelCache_Destroy(models);
    Shadows_Unload();
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--dir") == 0 && i + 1 < argc) snprintf(dir, sizeof dir, "%s", argv[++i]);
        else if (strcmp(argv[i], "--shots") == 0 && i + 1 < argc) shots = argv[++i];
        else if (strcmp(argv[i], "--time") == 0) timing = true;
        else { printf("Unknown option %s (see the top of bench_environment.c)\n", argv[i]); return 1; }
    }
    AppConfig cfg = { .title = "EndBullet environment checks", .width = 1280, .height = 720,
                      .on_init = on_init, .on_update = on_update, .on_draw = on_draw, .on_shutdown = on_shutdown };
    App_Run(&cfg);
    printf(failed ? "bench_environment: %d checks FAILED\n" : "bench_environment: all checks passed\n", failed);
    return failed ? 1 : 0;
}
