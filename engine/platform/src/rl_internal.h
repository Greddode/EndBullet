#ifndef RL_INTERNAL_H
#define RL_INTERNAL_H
// Shared by the raylib compatibility layer's files (see ../README.md).
#include "raylib.h"
#include <stdint.h>

#define TRACELOG(level, ...) TraceLog(level, __VA_ARGS__)
#define MAX_FILEPATH_LENGTH 4096

static inline char tolower_ascii(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

// the line gap SetTextLineSpacing set (the text code's)
int rlc_text_line_spacing(void);

// rl_core.c: sokol's log lines go through TraceLog
void rlc_sokol_log(const char *tag, uint32_t level, uint32_t item, const char *message,
                   uint32_t line, const char *file, void *user);

// rl_gfx.c: graphics start and stop with the window; end_frame finishes a frame that did
// not reach EndDrawing
void rlc_gfx_init(void);
void rlc_gfx_shutdown(void);
void rlc_gfx_end_frame(void);

// rl_gamepad.c: polled at the start of each frame; shutdown stops rumble and closes devices
void rlc_gamepad_update(void);
void rlc_gamepad_shutdown(void);

// rl_input.c: key queue, touch and gestures (e is a const sapp_event *)
void rlc_input_event(const void *e);
void rlc_input_frame_start(void);
void rlc_input_frame_end(void);

// rl_window.c: window state from events; applies the config flags once the window opens
void rlc_window_event(const void *e);
void rlc_window_frame_end(void);
void rlc_window_opened(unsigned flags);
unsigned rlc_config_flags(void);                // rl_core.c: SetConfigFlags' flags
void rlc_core_size(int w, int h);               // rl_core.c: the size a window not yet open gets

// rl_core.c: input set by automation playback (rl_automation.c)
void rlc_core_key(int key, bool down);
void rlc_core_button(int button, bool down);
void rlc_core_mouse(float x, float y);
void rlc_core_wheel(float x, float y);
// rl_automation.c: recording from events, the frame count
void rlc_automation_event(const void *e);
void rlc_automation_frame_end(void);

// rl_sokol.c: platform calls sokol_app has no API for
void rlc_platform_warp_mouse(int x, int y);
void rlc_platform_min_size(int width, int height);
float rlc_platform_window_scale(void);

#endif
