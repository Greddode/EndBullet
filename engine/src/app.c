#include "engine/app.h"
#include "engine/log.h"
#include "engine/jobs.h"
#include <raylib.h>

static bool quit_requested;

void App_RequestQuit(void) { quit_requested = true; }

int App_Run(const AppConfig *cfg) {
    if (cfg->resizable) SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(cfg->width, cfg->height, cfg->title);
    if (cfg->resizable && cfg->min_width > 0) SetWindowMinSize(cfg->min_width, cfg->min_height);
    SetTargetFPS(cfg->target_fps);
    SetExitKey(KEY_NULL);   // Esc belongs to the game (closing menus); it quits with App_RequestQuit

    Jobs_Init(0);           // worker threads, one per core but this one (jobs.h)
    Log_Info("Jobs: %d worker thread%s", Jobs_WorkerCount(), Jobs_WorkerCount() == 1 ? "" : "s");
    World *world = World_Create();
    if (!world) {
        Log_Error("World_Create failed");
        Jobs_Shutdown();
        CloseWindow();
        return 1;
    }

    if (cfg->on_init) cfg->on_init(world);

    while (!quit_requested) {
        if (WindowShouldClose()) {
            if (!cfg->on_close_requested || cfg->on_close_requested(world)) break;
        }
        float dt = GetFrameTime();
        if (cfg->on_update) cfg->on_update(world, dt);
        World_Flush(world);

        BeginDrawing();
        ClearBackground(BLACK);
        if (cfg->on_draw) cfg->on_draw(world);
        EndDrawing();
    }

    if (cfg->on_shutdown) cfg->on_shutdown(world);
    World_Destroy(world);
    Jobs_Shutdown();
    CloseWindow();
    return 0;
}
