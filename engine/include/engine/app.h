#ifndef ENGINE_APP_H
#define ENGINE_APP_H
#include <stdbool.h>
#include "engine/ecs.h"

typedef struct {
    const char *title;
    int width, height, target_fps;
    bool integrated_gpu;            // false: ask for the dedicated GPU on laptops with two (Linux; Windows: EB_DEDICATED_GPU)
    bool resizable;                 // the player may resize the window (then min_* apply)
    int  min_width, min_height;
    void (*on_init)(World *w);
    void (*on_update)(World *w, float dt);
    void (*on_draw)(World *w);
    void (*on_shutdown)(World *w);
    // The window's close button (or Alt+F4) was pressed. Return false to keep running, e.g.
    // to ask about unsaved work first; NULL = always close. App_RequestQuit always quits.
    bool (*on_close_requested)(World *w);
    // Optional: each raw window event (a const sapp_event *), for an immediate-mode UI such
    // as the editor's. Input.h and raylib's input functions see the events as well.
    void (*on_event)(const void *sapp_event);
} AppConfig;

// Opens the window, starts the job threads (jobs.h), runs the loop, and stops both at the end.
int  App_Run(const AppConfig *cfg);
// No window, no graphics, no sound: the game's on_init, on_update and on_shutdown run in a loop paced to
// 60 updates a second (EB_TICK_RATE changes it, 5 to 240), and on_draw is never called. For a dedicated server. Call
// before App_Run; EB_HEADLESS=1 in the environment does the same. Ctrl+C or SIGTERM end the loop cleanly.
void App_SetHeadless(bool on);
bool App_IsHeadless(void);
void App_RequestQuit(void);   // the loop ends after the current frame
// Drawn after on_draw each frame, over it (NULL: nothing). The game runtime draws the UI
// (gui.h) here, so a game's own program needs no code for it.
void App_SetOverlay(void (*fn)(void *user), void *user);

#endif
