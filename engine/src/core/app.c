#include "engine/app.h"
#include "engine/log.h"
#include "engine/crash.h"
#include "engine/version.h"
#include "engine/jobs.h"
#include "engine/tasks.h"
#include "engine/profiler.h"
#include <raylib.h>
#include "rlcompat.h"
#include <signal.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static bool quit_requested;
static bool headless;
static volatile sig_atomic_t signalled;
static const AppConfig *app;
static World *world;

static void (*overlay)(void *user);
static void *overlay_user;

void App_RequestQuit(void) { quit_requested = true; }
void App_SetHeadless(bool on) { headless = on; }
bool App_IsHeadless(void) { return headless; }
void App_SetOverlay(void (*fn)(void *user), void *user) { overlay = fn; overlay_user = user; }

// ---------- Capture (app.h) ----------

static struct {
    bool   on, hide_ui, quit_at_end;
    char   dir[400];
    double step;
    int    frames, max_frames;
    int    w, h;                      // size of the pictures: wanted (EB_CAPTURE_SIZE) or that of the first one; 0: not known yet
} cap;

bool App_Capturing(void) { return cap.on; }
int  App_CaptureFrames(void) { return cap.frames; }

bool App_CaptureStart(const char *folder, float fps, float seconds, bool hide_ui) {
    if (headless || !folder || !folder[0] || strlen(folder) >= sizeof cap.dir) return false;
    if (!DirectoryExists(folder) && MakeDirectory(folder) != 0) { Log_Error("Capture: could not create folder '%s'", folder); return false; }
    if (fps < 1) fps = 1;
    if (fps > 240) fps = 240;
    cap.on = true;
    cap.hide_ui = hide_ui;
    cap.quit_at_end = false;
    cap.step = 1.0 / (double)fps;
    cap.frames = 0;
    cap.w = cap.h = 0;
    cap.max_frames = seconds > 0 ? (int)((double)seconds * (double)fps + 0.5) : 0;
    snprintf(cap.dir, sizeof cap.dir, "%s", folder);
    Log_Info("Capture: %s at %.0f pictures a second%s", folder, (double)fps, hide_ui ? ", UI hidden" : "");
    return true;
}

void App_CaptureStop(void) {
    if (!cap.on) return;
    cap.on = false;
    Log_Info("Capture: %d pictures written to %s", cap.frames, cap.dir);
}

// False while the window is not the size of the pictures yet (it takes a few frames to follow SetWindowSize, and a player
// may drag it): such frames neither advance the game nor are written, so the sequence has one size and no jumps
static bool capture_size_ok(void) { return !cap.on || cap.w <= 0 || (GetScreenWidth() == cap.w && GetScreenHeight() == cap.h); }

// Called while the frame is drawn, before it is shown (the back buffer holds exactly this frame)
static void capture_frame(void) {
    if (!capture_size_ok()) return;
    if (cap.w <= 0) { cap.w = GetScreenWidth(); cap.h = GetScreenHeight(); }
    char path[512];
    snprintf(path, sizeof path, "%s/frame_%06d.png", cap.dir, cap.frames + 1);
    Image img = LoadImageFromScreen();
    bool ok = img.data && ExportImage(img, path);
    UnloadImage(img);
    if (!ok) { Log_Error("Capture: could not write '%s'", path); App_CaptureStop(); if (cap.quit_at_end) quit_requested = true; return; }
    cap.frames++;
    if (cap.max_frames > 0 && cap.frames >= cap.max_frames) {
        App_CaptureStop();
        if (cap.quit_at_end) quit_requested = true;
    }
}

// EB_CAPTURE and friends: capture from the first frame, so any game can be filmed without code
static void capture_from_environment(void) {
    const char *dir = getenv("EB_CAPTURE");
    if (!dir || !dir[0]) return;
    const char *f = getenv("EB_CAPTURE_FPS"), *s = getenv("EB_CAPTURE_SECONDS"), *ui = getenv("EB_CAPTURE_UI"), *size = getenv("EB_CAPTURE_SIZE");
    int w = 0, h = 0;
    if (size && sscanf(size, "%dx%d", &w, &h) == 2 && w >= 64 && h >= 64) SetWindowSize(w, h);
    bool keep_ui = ui && ui[0] && ui[0] != '0';
    if (App_CaptureStart(dir, f ? (float)atof(f) : 30.0f, s ? (float)atof(s) : 0.0f, !keep_ui)) {
        cap.quit_at_end = true;
        if (w >= 64 && h >= 64) { cap.w = w; cap.h = h; }
    }
}

// The window is open: start the job threads and the world
static bool start(void) {
    if (!headless && app->resizable && app->min_width > 0) SetWindowMinSize(app->min_width, app->min_height);
    Jobs_Init(0);           // worker threads, one per core but this one (jobs.h)
    Log_Info("Jobs: %d worker thread%s", Jobs_WorkerCount(), Jobs_WorkerCount() == 1 ? "" : "s");
    world = World_Create();
    if (!world) {
        Log_Error("World_Create failed");
        Crash_ShowError("Could not start", "The game world could not be created (out of memory?).");
        Tasks_Shutdown(); Jobs_Shutdown();
        return false;
    }
    if (app->on_init) app->on_init(world);
    if (!headless) capture_from_environment();
    return true;
}

static void frame(void) {
    float dt = cap.on ? (capture_size_ok() ? (float)cap.step : 0.0f) : GetFrameTime();    // capture: the same step every picture
    PROFILE_ZONE(z_update, "Update");
    PROFILE_ZONE(z_draw, "Draw");
    Profiler_FrameBegin();
    Profiler_Begin(z_update);
    if (app->on_update) app->on_update(world, dt);
    World_Flush(world);
    Profiler_End(z_update);

    BeginDrawing();
    ClearBackground(BLACK);
    Profiler_Begin(z_draw);
    if (app->on_draw) app->on_draw(world);
    if (overlay && !(cap.on && cap.hide_ui)) overlay(overlay_user);
    if (cap.on) capture_frame();
    Profiler_End(z_draw);
    Profiler_FrameEnd();                                    // (EndDrawing waits for the display)
    EndDrawing();
}

static void stop(void) {
    if (!world) return;
    if (app->on_shutdown) app->on_shutdown(world);
    World_Destroy(world);
    world = NULL;
    Tasks_Shutdown(); Jobs_Shutdown();
}

static double cfg_tick_rate(void) {
    const char *e = getenv("EB_TICK_RATE");
    double r = e ? atof(e) : 0;
    if (r <= 0) r = 60;
    return r < 5 ? 5 : r > 240 ? 240 : r;
}

static bool close_requested(void) { return !app->on_close_requested || app->on_close_requested(world); }

// sokol_app owns the loop and calls these (rlcompat.h)
static void run_init(void *u) { (void)u; if (!start()) quit_requested = true; }
static void run_frame(void *u) { (void)u; if (world) frame(); }
static void run_cleanup(void *u) { (void)u; stop(); }
static bool run_close(void *u) { (void)u; return !world || close_requested(); }
static bool run_quit(void *u) { (void)u; return quit_requested; }
static void run_event(const void *ev, void *u) { (void)u; if (app->on_event) app->on_event(ev); }

// ---------- No window ----------

static void on_signal(int sig) { (void)sig; signalled = 1; }

// The loop of a game with no window and no graphics (a dedicated server, a test run): the same start, update
// and shutdown as above, with no drawing, paced to EB_TICK_RATE (60 by default) by sleeping. Ctrl+C and
// SIGTERM end it cleanly.
static int run_headless(void) {
    double rate = cfg_tick_rate();
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    Log_Info("Running without a window, %.0f updates a second (Ctrl+C stops)", rate);
    if (!start()) return 1;
    double step = 1.0 / rate, last = GetTime(), deadline = last + step;
    while (!quit_requested && !signalled) {
        double now = GetTime();
        float dt = (float)(now - last);
        last = now;
        if (dt > 0.25f) dt = 0.25f;                          // after a stall (a suspended machine) do not leap
        Profiler_FrameBegin();
        if (app->on_update) app->on_update(world, dt);
        World_Flush(world);
        Profiler_FrameEnd();
        // Pace to fixed deadlines, not "step minus this frame": a sleep that overshoots (Windows rounds to about
        // 15 ms) is then made up by a shorter wait next time, so the rate holds on average.
        double spare = deadline - GetTime();
        if (spare > 0) WaitTime(spare);
        deadline += step;
        double behind = GetTime() - deadline;
        if (behind > 4 * step) deadline = GetTime() + step;       // far behind (a stall): restart, do not rush to catch up
    }
    if (signalled) Log_Info("Stopping");
    stop();
    return 0;
}

int App_Run(const AppConfig *cfg) {
    app = cfg;
    Log_Info("EndBullet engine %s", EB_VERSION_STRING);
    const char *env = getenv("EB_HEADLESS");
    if (env && env[0] && env[0] != '0') headless = true;
    if (headless) return run_headless();
    RLC_UseDedicatedGpu(!cfg->integrated_gpu);
    if (cfg->resizable) SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(cfg->width, cfg->height, cfg->title);
    SetTargetFPS(cfg->target_fps);
    SetExitKey(KEY_NULL);   // Esc belongs to the game (closing menus); it quits with App_RequestQuit

    return RLC_Run(&(RLC_RunDesc){ .init = run_init, .frame = run_frame, .cleanup = run_cleanup,
                                   .close_requested = run_close, .should_quit = run_quit, .event = run_event });
}
