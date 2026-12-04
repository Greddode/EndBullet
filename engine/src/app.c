#include "engine/app.h"
#include "engine/log.h"
#include "engine/jobs.h"
#include <raylib.h>
#ifdef EB_BACKEND_SOKOL
#include "rlcompat.h"
#endif

static bool quit_requested;
static const AppConfig *app;
static World *world;

void App_RequestQuit(void) { quit_requested = true; }

// The window is open: start the job threads and the world
static bool start(void) {
    if (app->resizable && app->min_width > 0) SetWindowMinSize(app->min_width, app->min_height);
    Jobs_Init(0);           // worker threads, one per core but this one (jobs.h)
    Log_Info("Jobs: %d worker thread%s", Jobs_WorkerCount(), Jobs_WorkerCount() == 1 ? "" : "s");
    world = World_Create();
    if (!world) {
        Log_Error("World_Create failed");
        Jobs_Shutdown();
        return false;
    }
    if (app->on_init) app->on_init(world);
    return true;
}

static void frame(void) {
    float dt = GetFrameTime();
    if (app->on_update) app->on_update(world, dt);
    World_Flush(world);

    BeginDrawing();
    ClearBackground(BLACK);
    if (app->on_draw) app->on_draw(world);
    EndDrawing();
}

static void stop(void) {
    if (!world) return;
    if (app->on_shutdown) app->on_shutdown(world);
    World_Destroy(world);
    world = NULL;
    Jobs_Shutdown();
}

static bool close_requested(void) { return !app->on_close_requested || app->on_close_requested(world); }

#ifdef EB_BACKEND_SOKOL
// sokol_app owns the loop and calls these (rlcompat.h)
static void run_init(void *u) { (void)u; if (!start()) quit_requested = true; }
static void run_frame(void *u) { (void)u; if (world) frame(); }
static void run_cleanup(void *u) { (void)u; stop(); }
static bool run_close(void *u) { (void)u; return !world || close_requested(); }
static bool run_quit(void *u) { (void)u; return quit_requested; }
#endif

int App_Run(const AppConfig *cfg) {
    app = cfg;
    if (cfg->resizable) SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(cfg->width, cfg->height, cfg->title);
    SetTargetFPS(cfg->target_fps);
    SetExitKey(KEY_NULL);   // Esc belongs to the game (closing menus); it quits with App_RequestQuit

#ifdef EB_BACKEND_SOKOL
    return RLC_Run(&(RLC_RunDesc){ .init = run_init, .frame = run_frame, .cleanup = run_cleanup,
                                   .close_requested = run_close, .should_quit = run_quit });
#else
    if (!start()) { CloseWindow(); return 1; }
    while (!quit_requested) {
        if (WindowShouldClose() && close_requested()) break;
        frame();
    }
    stop();
    CloseWindow();
    return 0;
#endif
}
