// Terrain overlays and decals (terrain.h) in a window: a 1024 x 1024 overlay refreshed a slice a frame and 40
// decals, over hills. Prints what the frame costs and takes a picture. Needs a display.
//
//   ./bench_overlay [--frames 240] [--shot out.png] [--plain]      (--plain: no overlay, no decals)
#include "engine/app.h"
#include "engine/render.h"
#include "engine/terrain.h"
#include <raylib.h>
#include "eb_platform.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Terrain *terrain;
static int frames = 240, frame;
static const char *shot;
static bool plain;
static double update_ms, draw_ms, worst_update;
static float values[1024 * 32];

static void on_init(World *w) {
    (void)w;
    terrain = Terrain_Create(256, 1.0f);
    for (int i = 0; i < 40; i++) {
        TerrainBrush b = { TERRAIN_BRUSH_RAISE, { (float)(rand() % 256), (float)(rand() % 256) }, 18 + (float)(rand() % 30), 6, 1, 0, 0 };
        for (int k = 0; k < 20; k++) Terrain_ApplyBrush(terrain, &b, 0.1f);
    }
    if (plain) return;
    Terrain_SetOverlay(terrain, 0, 1024, 1024, 0, 0, 256, 256);
    Color ramp[3] = { { 40, 60, 255, 0 }, { 80, 200, 255, 150 }, { 255, 255, 140, 200 } };
    Terrain_SetOverlayRamp(terrain, 0, ramp, 3, 0, 1);
}

static void fill_slice(int row0) {              // 32 rows of a moving wave
    for (int r = 0; r < 32; r++)
        for (int x = 0; x < 1024; x++) {
            float fx = (float)x / 1024, fz = (float)(row0 + r) / 1024;
            values[r * 1024 + x] = 0.5f + 0.5f * sinf(fx * 18 + (float)frame * 0.05f) * cosf(fz * 14);
        }
}

static void on_update(World *w, float dt) {
    (void)w; (void)dt;
    if (plain) return;
    double a = GetTime();
    int row0 = (frame * 32) % 1024;
    fill_slice(row0);
    Terrain_UpdateOverlay(terrain, 0, 0, row0, 1024, 32, values);
    TerrainDecal d[40];
    for (int i = 0; i < 40; i++) {
        float t = (float)frame * 0.01f + (float)i;
        d[i] = (TerrainDecal){ { 128 + 90 * cosf(t * 0.7f + (float)i), 128 + 90 * sinf(t * 0.5f + (float)i * 2) }, { 3 + (float)(i % 4), 3 + (float)(i % 4) },
                               t, i % 4, (Color[]){ { 255, 240, 80, 230 }, { 80, 255, 120, 230 }, { 255, 90, 90, 220 }, { 120, 200, 255, 230 } }[i % 4], 0.25f };
    }
    Terrain_SetDecals(terrain, d, 40);
    double ms = (GetTime() - a) * 1000;
    update_ms += ms;
    if (ms > worst_update) worst_update = ms;
}

static void on_draw(World *w) {
    (void)w;
    Vector3 eye = { 128, 70, 20 }, target = { 128, 0, 150 };
    Render_Clear((Color){ 160, 190, 220, 255 });
    Render_SetView(MatrixLookAt(eye, target, (Vector3){ 0, 1, 0 }));
    Render_SetProjection(MatrixPerspective(60 * DEG2RAD, (double)GetScreenWidth() / GetScreenHeight(), 0.1, 2000.0));
    RenderState st = Render_GetState(), deep = st;
    deep.depth_test = true;
    Render_SetState(deep);
    double a = GetTime();
    Terrain_Draw(terrain, eye);
    draw_ms += (GetTime() - a) * 1000;
    Render_SetState(st);
    if (shot && frame == 100) TakeScreenshot(shot);
    if (++frame >= frames) App_RequestQuit();
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) frames = atoi(argv[++i]);
        else if (strcmp(argv[i], "--shot") == 0 && i + 1 < argc) shot = argv[++i];
        else if (strcmp(argv[i], "--plain") == 0) plain = true;
        else { printf("Unknown option %s (see the top of bench_overlay.c)\n", argv[i]); return 1; }
    }
    AppConfig cfg = { .title = "EndBullet overlay bench", .width = 1280, .height = 720, .on_init = on_init, .on_update = on_update, .on_draw = on_draw };
    App_Run(&cfg);
    printf("%d frames: slice + decals %.3f ms (worst %.3f), Terrain_Draw %.3f ms a frame on average\n", frame, update_ms / frame, worst_update, draw_ms / frame);
    Terrain_Free(terrain);
    Terrain_UnloadShared();
    return 0;
}
