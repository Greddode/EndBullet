// Checks texture streaming on the graphics card (needs a display; under Xvfb it runs on software GL, and under --backend d3d11 on Windows).
// Made-up pictures only. Three flat cards with large pictures stand at different distances; the camera moves, the quality settings change,
// and the size each picture has on the card is read back. Exits 1 when a check fails.
//
//   ./bench_streaming [--dir tmp_folder]
#include "engine/app.h"
#include "engine/lighting.h"
#include "engine/material.h"
#include "engine/postfx.h"
#include "engine/quality.h"
#include "engine/render.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "assets/material_cache.h"
#include <raylib.h>
#include "rlcompat.h"
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PICTURE 2048
#define CARDS 3

static char dir[512] = "bench_streaming_tmp";
static ModelCache *models;
static World *w;
static Camera3D cam;
static int failed, phase = -1;
static double phase_began;
static GraphicsQuality quality;

#define CHECK(ok, ...) do { if (!(ok)) { failed++; printf("  FAILED: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void *add(Entity e, const char *type, const TypeInfo *t) {
    void *c = World_AddRaw(w, e, World_FindComponent(w, type));
    Reflect_SetDefaults(t, c);
    return c;
}

static const char *name_of(int i) { static char n[CARDS][32]; snprintf(n[i], sizeof n[i], "stream_%d.png", i); return n[i]; }

static int side_of(int i) {                      // the larger side of the picture on the card now
    Texture2D t = MatCache_Surface(dir, name_of(i), TEX_COLOR);
    return t.width > t.height ? t.width : t.height;
}

static void make_pictures(void) {                // made up: rings and noise, each different
    unsigned char *px = malloc((size_t)PICTURE * PICTURE * 4);
    for (int k = 0; k < CARDS; k++) {
        for (int y = 0; y < PICTURE; y++)
            for (int x = 0; x < PICTURE; x++) {
                unsigned char *p = px + ((size_t)y * PICTURE + (size_t)x) * 4;
                float r = sqrtf((float)((x - 1024) * (x - 1024) + (y - 1024) * (y - 1024)));
                int n = (int)(((unsigned)x * 73856093u ^ (unsigned)y * 19349663u ^ (unsigned)k * 83492791u) % 23u);
                p[0] = (unsigned char)(120 + 100 * sinf(r * (0.02f + 0.01f * (float)k)) + (float)n);
                p[1] = (unsigned char)(120 + 80 * cosf((float)x * 0.01f) + (float)n);
                p[2] = (unsigned char)(90 + (float)(k * 50) + (float)n);
                p[3] = 255;
            }
        ExportImage((Image){ px, PICTURE, PICTURE, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 }, TextFormat("%s/%s", dir, name_of(k)));
        SurfaceMaterial m;
        Material_Defaults(&m);
        snprintf(m.albedo_map, sizeof m.albedo_map, "%s", name_of(k));
        Material_Save(&m, TextFormat("%s/stream_%d.mat", dir, k));
    }
    free(px);
}

static void build(void) {
    w = World_Create();
    Scene_Register(w);
    Entity sun = Scene_Create(w, "Sun", ENTITY_NULL);
    CLight *l = add(sun, "Light", &CLightType);
    l->type = LIGHT_DIRECTIONAL;
    l->ambient = WHITE;
    static const float z[CARDS] = { -2, -30, -200 };        // near, middle, far
    static const float scale[CARDS] = { 3, 3, 10 };
    for (int i = 0; i < CARDS; i++) {
        Entity e = Scene_Create(w, "Card", ENTITY_NULL);
        CTransform *t = World_GetRaw(w, e, World_FindComponent(w, "Transform"));
        t->position = (Vector3){ 0, 0, z[i] };
        t->scale = (Vector3){ scale[i], scale[i], 0.05f };
        CModel *m = add(e, "Model", &CModelType);
        snprintf(m->path, sizeof m->path, "gen:box");
        snprintf(m->material, sizeof m->material, "stream_%d.mat", i);
    }
    Scene_UpdateTransforms(w);
}

static void look(float z) { cam = (Camera3D){ .position = { 0, 0, z }, .target = { 0, 0, z - 1 }, .up = { 0, 1, 0 }, .fovy = 60, .projection = CAMERA_PERSPECTIVE }; }

static size_t streamed(void) { size_t b; int n; MatCache_StreamStats(&b, &n); return b; }

static void on_init(World *world) {
    (void)world;
    MakeDirectory(dir);
    make_pictures();
    models = ModelCache_Create(dir, true);
    Model box = LoadModelFromMesh(GenMeshCube(1, 1, 1));
    ModelCache_SetGenerated(models, "gen:box", &box);
    quality = *Quality_Now();
    build();
}
static void on_update(World *world, float dt) { (void)world; (void)dt; }

// One phase after another: each sets something up, and after it has had its seconds checks what the cards look like
static void next_phase(void) {
    const double t = GetTime();
    const int s0 = side_of(0), s1 = side_of(1), s2 = side_of(2);
    const size_t bytes = streamed();
    switch (phase) {
    case 0:                                                            // settled at the start: near sharp, the others small
        printf("start: near %d, middle %d, far %d, %zu KB on the card\n", s0, s1, s2, bytes / 1024);
        CHECK(s0 >= 1024, "a card 2 m away: %d, wanted 1024 or more", s0);
        CHECK(s1 <= 256, "a card 30 m away: %d, wanted small", s1);
        CHECK(s2 <= 128, "a card 200 m away: %d, wanted the smallest", s2);
        look(-194);                                                    // now the far one is near, the others behind the camera
        break;
    case 1:
        printf("walked to the far card: near %d, middle %d, far %d, %zu KB\n", s0, s1, s2, bytes / 1024);
        CHECK(s2 >= 1024, "the far card, now 6 m away: %d, wanted 1024 or more", s2);
        look(0);                                                       // back: the far one is far again, and gives its memory back
        break;
    case 2:
        printf("back, after the hold: near %d, middle %d, far %d, %zu KB\n", s0, s1, s2, bytes / 1024);
        CHECK(s0 >= 1024, "the near card again: %d", s0);
        CHECK(s2 <= 128, "the far card after it was left: %d, wanted the smallest again", s2);
        quality.texture_budget = 1;                                    // a megabyte: the near card cannot have the size it wants
        Quality_Use(&quality);
        break;
    case 3:
        printf("budget 1 MB: near %d, middle %d, far %d, %zu KB\n", s0, s1, s2, bytes / 1024);
        CHECK(bytes <= (size_t)1 << 20, "over the budget: %zu KB of 1024", bytes / 1024);
        CHECK(s0 >= 256 && s0 <= 512, "the near card under the budget: %d, wanted 256 or 512", s0);
        quality.texture_budget = 0;
        quality.texture_streaming = false;                             // streaming off: every picture in full again
        Quality_Use(&quality);
        break;
    case 4:
        printf("streaming off: near %d, middle %d, far %d, %zu KB\n", s0, s1, s2, bytes / 1024);
        CHECK(s0 == PICTURE && s1 == PICTURE && s2 == PICTURE, "pictures in full: %d %d %d", s0, s1, s2);
        App_RequestQuit();
        break;
    }
    phase++;
    phase_began = t;
}

static void on_draw(World *world) {
    (void)world;
    static const double seconds[] = { 6, 4, 12, 6, 5 };
    if (phase < 0) {
        look(0);
        phase = 0;
        phase_began = GetTime();
        Quality_Use(&quality);
    }
    PostFx_SetRoot(dir);
    ClearBackground((Color){ 20, 20, 30, 255 });
    BeginMode3D(cam);
    Scene_Lighting(w, models, NULL, cam.position);
    Scene_Draw(w, models);
    EndMode3D();
    Render_Flush();
    if (phase < 5 && GetTime() - phase_began > seconds[phase] && !MatCache_Busy()) next_phase();
}

static void on_shutdown(World *world) {
    (void)world;
    World_Destroy(w);
    ModelCache_Destroy(models);
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--dir") == 0 && i + 1 < argc) snprintf(dir, sizeof dir, "%s", argv[++i]);
        else { printf("Unknown option %s (see the top of bench_streaming.c)\n", argv[i]); return 1; }
    }
    AppConfig cfg = { .title = "EndBullet texture streaming", .width = 1280, .height = 720,
                      .on_init = on_init, .on_update = on_update, .on_draw = on_draw, .on_shutdown = on_shutdown };
    App_Run(&cfg);
    printf(failed ? "bench_streaming: %d checks FAILED\n" : "bench_streaming: all checks passed\n", failed);
    return failed ? 1 : 0;
}
