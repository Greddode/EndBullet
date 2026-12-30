#ifndef RLCOMPAT_H
#define RLCOMPAT_H
// The raylib compatibility layer's own API (see ../README.md). raylib's loop belongs to the
// caller; sokol_app's loop calls back into the program instead, so App_Run hands its loop
// body over through RLC_Run. InitWindow only records the window's settings.
#include <stdbool.h>

typedef struct {
    void (*init)(void *user);             // the window and graphics are ready
    void (*frame)(void *user);            // one loop pass: update, then BeginDrawing..EndDrawing
    void (*cleanup)(void *user);          // before the window closes
    bool (*close_requested)(void *user);  // close button or Alt+F4; false keeps running; NULL closes
    bool (*should_quit)(void *user);      // asked after each frame; true ends the loop
    void (*event)(const void *ev, void *user); // optional: each raw sapp_event, before raylib's input sees it
    void *user;
} RLC_RunDesc;

// Opens the window that InitWindow described and runs until it closes. Returns 0.
int RLC_Run(const RLC_RunDesc *desc);

// Asks for the dedicated GPU on machines with two (default on). Call before RLC_Run. Linux: NVIDIA's
// render offload, unless the environment already picks a GPU or EB_GPU=default. Windows: fixed at
// build time (CMake option EB_DEDICATED_GPU), so this changes nothing there.
void RLC_UseDedicatedGpu(bool on);
// GetScreenWidth/Height answer w x h instead of the window's (0: the window's again): a game drawn into a picture of another
// size (App_CaptureSize) then lays itself out for that picture
void RLC_SetVirtualScreen(int w, int h);

// The name of the GPU the window renders on, for the log and the editor. "" before the window opens.
const char *RLC_GpuName(void);

// Between BeginDrawing and EndDrawing: draws what raylib has batched and leaves the screen's
// pass open, so the caller can issue its own sokol_gfx draws there (an immediate-mode UI, say).
void RLC_BeginScreenPass(void);

// A texture's sokol_gfx view and sampler ids (sg_view, sg_sampler), for drawing it with
// sokol code of one's own (an immediate-mode UI's image, say). False for an unknown id.
bool RLC_TextureHandles(unsigned texture, unsigned *view, unsigned *sampler);

// The level SetTraceLogLevel set (raylib has no way to read it back), to quiet a loader and
// put it back after
int RLC_TraceLogLevel(void);

#endif
