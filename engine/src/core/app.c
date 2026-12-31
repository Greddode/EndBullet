#include "engine/app.h"
#include "engine/log.h"
#include "engine/crash.h"
#include "engine/version.h"
#include "engine/jobs.h"
#include "engine/tasks.h"
#include "engine/profiler.h"
#include <raylib.h>
#include "eb_platform.h"
#include <signal.h>
#include <stdlib.h>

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
    return true;
}

static void frame(void) {
    float dt = GetFrameTime();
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
    if (overlay) overlay(overlay_user);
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

// sokol_app owns the loop and calls these (eb_platform.h)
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
