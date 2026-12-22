// Flies a camera over an 8 x 8 km streamed world and reports frame times, regions and memory.
// Run by hand, it needs a window:   ./bench_terrain_stream [folder]   (default: a temp folder, deleted after)
// The world (16 x 16 regions of 512 m) is made on first run, so it takes a few seconds to start.
// Writes terrain_stream_*.png: the view at some points of the flight.
#include "engine/app.h"
#include "engine/terrain.h"
#include "engine/render.h"
#include "engine/log.h"
#include "engine/savefile.h"
#include <raylib.h>
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SKY (Color){ 150, 182, 214, 255 }

static Terrain *streamed;
static char folder[512] = "bench_terrain_stream_tmp";
static char index_path[600];
static int  frame;
static double times[4096], worst;
static int  worst_frame;
static size_t peak_bytes;
static int  peak_regions;
static Vector3 eye;

static float ground(float x, float z) {
    return 60.0f * sinf(x * 0.0015f) * cosf(z * 0.0013f) + 8.0f * sinf(x * 0.02f + z * 0.013f) + 70.0f;
}

// One region at a time, so the whole world is never in memory
static void make_world(void) {
    streamed = Terrain_CreateWorld(16, 512, 1.0f);
    Terrain_StreamSettings(streamed, 0, 1, 8, false);
    snprintf(index_path, sizeof index_path, "%s/world.terrain", folder);
    SaveFile_MakeFolder(folder);
    for (int rz = 0; rz < 16; rz++)
        for (int rx = 0; rx < 16; rx++) {
            Terrain_LoadRegion(streamed, rx, rz);
            Terrain *r = Terrain_Region(streamed, rx, rz);
            for (int z = 0; z <= 512; z++)
                for (int x = 0; x <= 512; x++) {
                    float wx = (float)(rx * 512 + x), wz = (float)(rz * 512 + z), h = ground(wx, wz);
                    Terrain_SetSample(r, x, z, h);
                    Terrain_SetSplat(r, x, z, h > 125 ? (Color){ 0, 0, 255, 0 } : h > 90 ? (Color){ 0, 255, 0, 0 } : (Color){ 255, 0, 0, 0 });
                }
            Terrain_Save(streamed, index_path);
            Terrain_UnloadRegion(streamed, rx, rz);
        }
    Terrain_Free(streamed);
    streamed = Terrain_Load(index_path);
    Terrain_StreamSettings(streamed, 1, 1, 8, true);
}

static void on_init(World *world) {
    (void)world;
    make_world();
    Terrain_SetFog(SKY, 0.0006f);
}

static void on_update(World *world, float dt) {
    (void)world;
    float t = frame / 60.0f;                                   // a fixed flight, whatever the frame rate
    float d = 300.0f + t * 220.0f;                              // along the diagonal at 220 m/s
    eye = (Vector3){ d, ground(d, d * 0.8f + 400) + 40.0f, d * 0.8f + 400 };
    (void)dt;
}

static void on_draw(World *w) {
    (void)w;
    double t0 = GetTime();
    Camera3D cam = { eye, { eye.x + 400, eye.y - 50, eye.z + 320 }, { 0, 1, 0 }, 60, CAMERA_PERSPECTIVE };
    Render_Clear(SKY);
    Render_SetView(MatrixLookAt(cam.position, cam.target, cam.up));
    Render_SetProjection(MatrixPerspective(cam.fovy * DEG2RAD, (double)GetScreenWidth() / GetScreenHeight(), 0.1, 12000.0));
    RenderState st = Render_GetState(), deep = st;
    deep.depth_test = true;
    Render_SetState(deep);
    Terrain_Draw(streamed, cam.position);
    Render_SetState(st);
    double ms = (GetTime() - t0) * 1000.0;
    if (frame > 5 && frame < 4096) times[frame] = ms;               // the first frames build the world around the start
    if (frame > 5 && ms > worst) { worst = ms; worst_frame = frame; }
    TerrainStreamInfo info = Terrain_StreamInfo(streamed);
    static int last_loaded;
    if (frame > 5 && ms > 20.0) printf("  slow frame %d: %.1f ms, %d regions (was %d), %d tiles still to build, %d drawn\n", frame, ms, info.loaded, last_loaded, info.tiles_pending, Terrain_TilesDrawn());
    last_loaded = info.loaded;
    if (info.bytes > peak_bytes) peak_bytes = info.bytes;
    if (info.loaded > peak_regions) peak_regions = info.loaded;
    if (frame == 90 || frame == 600 || frame == 1500) {
        char name[64];
        snprintf(name, sizeof name, "terrain_stream_%d.png", frame);
        TakeScreenshot(name);
    }
    frame++;
    if (eye.x > 7600 || frame >= 4000) App_RequestQuit();
}

static int cmp(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }

static void on_shutdown(World *w) {
    (void)w;
    int n = frame < 4096 ? frame : 4096;
    if (n > 10) {
        qsort(times + 6, (size_t)(n - 6), sizeof *times, cmp);
        printf("%d frames. Terrain_Draw: median %.2f ms, 99th %.2f ms, worst %.2f ms (frame %d)\n", n, times[6 + (n - 6) / 2], times[6 + (n - 6) * 99 / 100], worst, worst_frame);
    }
    printf("up to %d regions in memory, %.1f MB (data and meshes, estimated)\n", peak_regions, peak_bytes / 1048576.0);
    Terrain_Free(streamed);
    Terrain_UnloadShared();
}

int main(int argc, char **argv) {
    if (argc > 1) snprintf(folder, sizeof folder, "%s", argv[1]);
    AppConfig cfg = { .title = "terrain stream bench", .width = 1280, .height = 720, .target_fps = 0,
                      .on_init = on_init, .on_update = on_update, .on_draw = on_draw, .on_shutdown = on_shutdown };
    return App_Run(&cfg);
}
