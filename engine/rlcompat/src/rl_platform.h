#ifndef RL_PLATFORM_H
#define RL_PLATFORM_H
// Window management sokol_app has no API for (rl_sokol.c), for rl_window.c. Free of raylib's
// types, as rl_sokol.c cannot include raylib.h next to the X11 headers.
#include <stdbool.h>

enum { RLC_WIN_MAXIMIZE, RLC_WIN_MINIMIZE, RLC_WIN_RESTORE, RLC_WIN_HIDE, RLC_WIN_SHOW, RLC_WIN_FOCUS };

typedef struct {
    int x, y, width, height;            // on the desktop, in pixels
    int mm_width, mm_height;            // physical size
    int refresh;                        // Hz (X11: the screen's current rate, for every monitor)
    char name[64];
} RlcMonitor;

void rlc_platform_max_size(int w, int h);          // 0, 0: none
void rlc_platform_set_size(int w, int h);          // the client area
bool rlc_platform_get_position(int *x, int *y);    // the client area's corner on the desktop
void rlc_platform_set_position(int x, int y);
void rlc_platform_window(int what);                // RLC_WIN_*
bool rlc_platform_maximized(void);
void rlc_platform_topmost(bool on);
void rlc_platform_decorated(bool on);
void rlc_platform_opacity(float opacity);
void *rlc_platform_handle(void);                   // the HWND, or the X11 Window
int rlc_platform_monitors(RlcMonitor *out, int max);

#endif
