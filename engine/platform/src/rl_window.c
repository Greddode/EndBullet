// Window state, monitors and the window icon (raylib rcore's window functions) on sokol_app
// and the platform calls in rl_sokol.c. Focus, minimizing, resizing and the cursor entering
// or leaving come from sokol's events (rl_core.c passes them here). Borderless windowed mode
// is sokol's fullscreen, which is borderless on both X11 and Win32.
#include "rl_internal.h"
#include "rl_platform.h"
#include "eb_platform.h"
#include "sokol_app.h"
#include <stdlib.h>
#include <string.h>

#define MAX_MONITORS 16

static struct {
    bool unfocused, minimized, hidden, resized, cursor_out, topmost, undecorated, always_run;
    float opacity;
    int max_w, max_h;
    bool warned_wait, warned_frame;
} W = { .opacity = 1.0f };

void rlc_window_event(const void *ev) {
    const sapp_event *e = ev;
    switch (e->type) {
    case SAPP_EVENTTYPE_FOCUSED: W.unfocused = false; break;
    case SAPP_EVENTTYPE_UNFOCUSED: W.unfocused = true; break;
    case SAPP_EVENTTYPE_ICONIFIED: W.minimized = true; break;
    case SAPP_EVENTTYPE_RESTORED: W.minimized = false; break;
    case SAPP_EVENTTYPE_RESIZED: W.resized = true; break;
    case SAPP_EVENTTYPE_MOUSE_ENTER: W.cursor_out = false; break;
    case SAPP_EVENTTYPE_MOUSE_LEAVE: W.cursor_out = true; break;
    default: break;
    }
}

void rlc_window_frame_end(void) { W.resized = false; }

// The flags InitWindow saw (SetConfigFlags) that can be applied once the window is open
void rlc_window_opened(unsigned flags) {
    if (W.max_w > 0) rlc_platform_max_size(W.max_w, W.max_h);
    SetWindowState(flags & (FLAG_FULLSCREEN_MODE | FLAG_BORDERLESS_WINDOWED_MODE | FLAG_WINDOW_UNDECORATED | FLAG_WINDOW_HIDDEN |
                            FLAG_WINDOW_MINIMIZED | FLAG_WINDOW_MAXIMIZED | FLAG_WINDOW_UNFOCUSED | FLAG_WINDOW_TOPMOST |
                            FLAG_WINDOW_ALWAYS_RUN));
}

// --- State ---

bool IsWindowFullscreen(void) { return sapp_isvalid() && sapp_is_fullscreen(); }
bool IsWindowHidden(void) { return W.hidden; }
bool IsWindowMinimized(void) { return W.minimized; }
bool IsWindowMaximized(void) { return IsWindowReady() && rlc_platform_maximized(); }
bool IsWindowFocused(void) { return !W.unfocused; }
bool IsWindowResized(void) { return W.resized; }
bool IsCursorOnScreen(void) { return !W.cursor_out; }

bool IsWindowState(unsigned int flag) {
    unsigned state = rlc_config_flags() & (FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI |
                                           FLAG_WINDOW_TRANSPARENT | FLAG_WINDOW_MOUSE_PASSTHROUGH | FLAG_INTERLACED_HINT);
    if (IsWindowFullscreen()) state |= FLAG_FULLSCREEN_MODE | FLAG_BORDERLESS_WINDOWED_MODE;
    if (W.hidden) state |= FLAG_WINDOW_HIDDEN;
    if (W.minimized) state |= FLAG_WINDOW_MINIMIZED;
    if (IsWindowMaximized()) state |= FLAG_WINDOW_MAXIMIZED;
    if (W.unfocused) state |= FLAG_WINDOW_UNFOCUSED;
    if (W.topmost) state |= FLAG_WINDOW_TOPMOST;
    if (W.undecorated) state |= FLAG_WINDOW_UNDECORATED;
    if (W.always_run) state |= FLAG_WINDOW_ALWAYS_RUN;
    return (state & flag) == flag;
}

// Flags sokol fixes when it opens the window
#define OPEN_ONLY (FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI | \
                   FLAG_WINDOW_TRANSPARENT | FLAG_WINDOW_MOUSE_PASSTHROUGH | FLAG_INTERLACED_HINT)

static void set_state(unsigned flags, bool on) {
    if (!IsWindowReady()) { TRACELOG(LOG_WARNING, "WINDOW: The window is not open yet: use SetConfigFlags"); return; }
    if (flags & OPEN_ONLY) TRACELOG(LOG_WARNING, "WINDOW: Flags 0x%x can only be set before InitWindow (SetConfigFlags)", flags & OPEN_ONLY);
    if ((flags & (FLAG_FULLSCREEN_MODE | FLAG_BORDERLESS_WINDOWED_MODE)) && IsWindowFullscreen() != on) sapp_toggle_fullscreen();
    if (flags & FLAG_WINDOW_UNDECORATED) { W.undecorated = on; rlc_platform_decorated(!on); }
    if (flags & FLAG_WINDOW_TOPMOST) { W.topmost = on; rlc_platform_topmost(on); }
    if (flags & FLAG_WINDOW_ALWAYS_RUN) W.always_run = on;      // sokol keeps running frames when minimized
    if (flags & FLAG_WINDOW_HIDDEN) { W.hidden = on; rlc_platform_window(on ? RLC_WIN_HIDE : RLC_WIN_SHOW); }
    if (flags & FLAG_WINDOW_MAXIMIZED) rlc_platform_window(on ? RLC_WIN_MAXIMIZE : RLC_WIN_RESTORE);
    if (flags & FLAG_WINDOW_MINIMIZED) rlc_platform_window(on ? RLC_WIN_MINIMIZE : RLC_WIN_RESTORE);
    if ((flags & FLAG_WINDOW_UNFOCUSED) && !on) rlc_platform_window(RLC_WIN_FOCUS);
}

void SetWindowState(unsigned int flags) { if (flags) set_state(flags, true); }
void ClearWindowState(unsigned int flags) { if (flags) set_state(flags, false); }

void ToggleFullscreen(void) { if (IsWindowReady()) sapp_toggle_fullscreen(); }
void ToggleBorderlessWindowed(void) { ToggleFullscreen(); }
void MaximizeWindow(void) { if (IsWindowReady()) rlc_platform_window(RLC_WIN_MAXIMIZE); }
void MinimizeWindow(void) { if (IsWindowReady()) rlc_platform_window(RLC_WIN_MINIMIZE); }
void RestoreWindow(void) { if (IsWindowReady()) rlc_platform_window(RLC_WIN_RESTORE); }
void SetWindowFocused(void) { if (IsWindowReady()) rlc_platform_window(RLC_WIN_FOCUS); }

void SetWindowOpacity(float opacity) {
    W.opacity = opacity < 0 ? 0 : opacity > 1 ? 1 : opacity;
    if (IsWindowReady()) rlc_platform_opacity(W.opacity);
}

void SetWindowMaxSize(int width, int height) {
    W.max_w = width;
    W.max_h = height;
    if (IsWindowReady()) rlc_platform_max_size(width, height);
}

void SetWindowSize(int width, int height) {
    if (IsWindowReady()) rlc_platform_set_size(width, height);
    else rlc_core_size(width, height);
}

void SetWindowPosition(int x, int y) { if (IsWindowReady()) rlc_platform_set_position(x, y); }

Vector2 GetWindowPosition(void) {
    int x = 0, y = 0;
    if (IsWindowReady()) rlc_platform_get_position(&x, &y);
    return (Vector2){ (float)x, (float)y };
}

void *GetWindowHandle(void) { return IsWindowReady() ? rlc_platform_handle() : NULL; }

// --- Icon ---

void SetWindowIcons(Image *images, int count) {
    if (!IsWindowReady()) return;
    if (!images || count <= 0) { sapp_set_icon(&(sapp_icon_desc){ .sokol_default = true }); return; }
    sapp_icon_desc desc = { 0 };
    Image rgba[SAPP_MAX_ICONIMAGES] = { 0 };
    int n = 0;
    for (int i = 0; i < count && n < SAPP_MAX_ICONIMAGES; i++) {
        if (!images[i].data) continue;
        rgba[n] = ImageCopy(images[i]);
        if (rgba[n].format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) ImageFormat(&rgba[n], PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        if (!rgba[n].data || rgba[n].format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) { UnloadImage(rgba[n]); continue; }
        desc.images[n] = (sapp_image_desc){ .width = rgba[n].width, .height = rgba[n].height,
                                            .pixels = { rgba[n].data, (size_t)rgba[n].width * (size_t)rgba[n].height * 4 } };
        n++;
    }
    if (n > 0) sapp_set_icon(&desc);
    else TRACELOG(LOG_WARNING, "WINDOW: Icon image must be in R8G8B8A8 pixel format");
    for (int i = 0; i < n; i++) UnloadImage(rgba[i]);
}

void SetWindowIcon(Image image) { SetWindowIcons(&image, 1); }

// --- Monitors ---

static int monitors(RlcMonitor *m) { return IsWindowReady() ? rlc_platform_monitors(m, MAX_MONITORS) : 0; }

static bool monitor(int i, RlcMonitor *out) {
    RlcMonitor m[MAX_MONITORS];
    int n = monitors(m);
    if (i < 0 || i >= n) { TRACELOG(LOG_WARNING, "GLFW: Failed to find selected monitor"); return false; }
    *out = m[i];
    return true;
}

int GetMonitorCount(void) { RlcMonitor m[MAX_MONITORS]; return monitors(m); }

// The monitor holding the window's centre (or the nearest)
int GetCurrentMonitor(void) {
    RlcMonitor m[MAX_MONITORS];
    int n = monitors(m), best = 0;
    long best_d = -1;
    Vector2 p = GetWindowPosition();
    long cx = (long)p.x + GetScreenWidth() / 2, cy = (long)p.y + GetScreenHeight() / 2;
    for (int i = 0; i < n; i++) {
        long dx = cx < m[i].x ? m[i].x - cx : cx >= m[i].x + m[i].width ? cx - (m[i].x + m[i].width - 1) : 0;
        long dy = cy < m[i].y ? m[i].y - cy : cy >= m[i].y + m[i].height ? cy - (m[i].y + m[i].height - 1) : 0;
        long d = dx * dx + dy * dy;
        if (best_d < 0 || d < best_d) { best_d = d; best = i; }
    }
    return best;
}

Vector2 GetMonitorPosition(int i) { RlcMonitor m; return monitor(i, &m) ? (Vector2){ (float)m.x, (float)m.y } : (Vector2){ 0 }; }
int GetMonitorWidth(int i) { RlcMonitor m; return monitor(i, &m) ? m.width : 0; }
int GetMonitorHeight(int i) { RlcMonitor m; return monitor(i, &m) ? m.height : 0; }
int GetMonitorPhysicalWidth(int i) { RlcMonitor m; return monitor(i, &m) ? m.mm_width : 0; }
int GetMonitorPhysicalHeight(int i) { RlcMonitor m; return monitor(i, &m) ? m.mm_height : 0; }
int GetMonitorRefreshRate(int i) { RlcMonitor m; return monitor(i, &m) ? m.refresh : 0; }

const char *GetMonitorName(int i) {
    static char name[64];
    RlcMonitor m;
    if (!monitor(i, &m)) return "";
    memcpy(name, m.name, sizeof name);
    return name;
}

// Fullscreen moves to the monitor; a window is centred on it
void SetWindowMonitor(int i) {
    RlcMonitor m;
    if (!monitor(i, &m)) return;
    bool full = IsWindowFullscreen();
    if (full) sapp_toggle_fullscreen();
    rlc_platform_set_position(m.x + (m.width - GetScreenWidth()) / 2, m.y + (m.height - GetScreenHeight()) / 2);
    if (full) sapp_toggle_fullscreen();
}

// --- What sokol_app does not allow: it owns the loop and the event wait ---

void EnableEventWaiting(void) {
    if (!W.warned_wait) TRACELOG(LOG_WARNING, "RLCOMPAT: EnableEventWaiting is not supported: frames follow vsync");
    W.warned_wait = true;
}
void DisableEventWaiting(void) {}

void SwapScreenBuffer(void) {
    if (!W.warned_frame) TRACELOG(LOG_WARNING, "RLCOMPAT: SwapScreenBuffer and PollInputEvents are not supported: RLC_Run owns the frame");
    W.warned_frame = true;
}
void PollInputEvents(void) { SwapScreenBuffer(); }

Image GetClipboardImage(void) {
    TRACELOG(LOG_WARNING, "RLCOMPAT: GetClipboardImage is not supported: sokol's clipboard holds text only");
    return (Image){ 0 };
}
