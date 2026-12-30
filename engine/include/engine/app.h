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


// CAPTURE: renders the game to a numbered picture sequence (folder/frame_000001.png, ...) at a fixed step, for video.
// Every update gets dt = 1 / fps whatever the computer manages, so a camera path, a timeline, animation, particles
// and physics play out exactly the same however heavy the scene is; the pictures then play at fps in a video editor
// (DaVinci Resolve opens a picture sequence directly; ffmpeg: ffmpeg -framerate 30 -i frame_%06d.png out.mp4). The
// game's UI (the overlay) is left out when hide_ui is set, so the footage is only the 3D picture. seconds 0: until
// the game ends or App_CaptureStop. Returns false (and does nothing) without a window, or if the folder cannot be made.
// The game's own program also starts it from the environment, with no code: EB_CAPTURE=<folder> EB_CAPTURE_FPS=30
// EB_CAPTURE_SECONDS=20 (the game then closes by itself) EB_CAPTURE_SIZE=1920x1080 EB_CAPTURE_UI=1 (keep the UI),
// EB_CAPTURE_SCALE=2 (supersampling). Without a size the pictures are the window's. See docs/capture.md.
bool App_CaptureStart(const char *folder, float fps, float seconds, bool hide_ui);
// The pictures' size (0 x 0: the window's, as it is at the first picture) and supersampling (1 to 4: each picture is drawn that
// many times as wide and as high and averaged down, which smooths edges, shimmer and thin leaves far beyond what the
// window's own smoothing does). With either set, the game is drawn into a picture of its own, not the window, so the size
// may be larger than the screen (4K on a laptop; at most 16384 pixels each way, times the supersampling) and the window
// only shows a small copy. Call it right after App_CaptureStart. EB_CAPTURE_SIZE and EB_CAPTURE_SCALE do the same.
void App_CaptureSize(int width, int height, int supersample);
void App_CaptureStop(void);
bool App_Capturing(void);
int  App_CaptureFrames(void);     // pictures written so far

#endif
