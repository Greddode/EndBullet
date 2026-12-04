// The sokol implementations (vendored, built without warnings flags: not ours to change),
// and the few platform calls sokol_app has no API for. They need sokol_app's private state,
// so they live in this file.
#define SOKOL_IMPL
#if !defined(SOKOL_GLCORE) && !defined(SOKOL_D3D11)
#define SOKOL_GLCORE
#endif
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_glue.h"
#include "sokol_time.h"
#include "sokol_log.h"
// (not rl_internal.h: raylib.h's Font and the X11 headers' Font collide)
void rlc_platform_warp_mouse(int x, int y);
void rlc_platform_min_size(int w, int h);
float rlc_platform_window_scale(void);

// Moves the system cursor to a point in the window (raylib SetMousePosition)
void rlc_platform_warp_mouse(int x, int y) {
#if defined(_SAPP_LINUX)
    if (!_sapp.x11.display || !_sapp.x11.window) return;
    XWarpPointer(_sapp.x11.display, None, _sapp.x11.window, 0, 0, 0, 0, x, y);
    XFlush(_sapp.x11.display);
#elif defined(_SAPP_WIN32)
    POINT p = { x, y };
    if (!_sapp.win32.hwnd) return;
    ClientToScreen(_sapp.win32.hwnd, &p);
    SetCursorPos(p.x, p.y);
#else
    (void)x; (void)y;
#endif
}

// The smallest size the player may resize the window to (raylib SetWindowMinSize)
void rlc_platform_min_size(int w, int h) {
#if defined(_SAPP_LINUX)
    if (!_sapp.x11.display || !_sapp.x11.window) return;
    XSizeHints *hints = XAllocSizeHints();
    long supplied = 0;
    XGetWMNormalHints(_sapp.x11.display, _sapp.x11.window, hints, &supplied);
    hints->flags |= PMinSize;
    hints->min_width = w;
    hints->min_height = h;
    XSetWMNormalHints(_sapp.x11.display, _sapp.x11.window, hints);
    XFree(hints);
#else
    (void)w; (void)h;       // Windows: needs WM_GETMINMAXINFO in sokol's window procedure (to do)
#endif
}

// How much sokol_app will enlarge the window it opens (the desktop's scale, as sokol reads it
// before opening it). raylib sizes windows in pixels, so RLC_Run asks for size / scale.
float rlc_platform_window_scale(void) {
#if defined(_SAPP_LINUX)
    float dpi = 96.0f;
    Display *d = XOpenDisplay(NULL);
    if (!d) return 1.0f;
    XrmInitialize();
    char *rms = XResourceManagerString(d);
    XrmDatabase db = rms ? XrmGetStringDatabase(rms) : NULL;
    if (db) {
        XrmValue value;
        char *type = NULL;
        if (XrmGetResource(db, "Xft.dpi", "Xft.Dpi", &type, &value) && type && strcmp(type, "String") == 0)
            dpi = (float)atof(value.addr);
        XrmDestroyDatabase(db);
    }
    XCloseDisplay(d);
    return dpi > 0 ? dpi / 96.0f : 1.0f;
#elif defined(_SAPP_WIN32)
    SetProcessDPIAware();                 // untested: no Windows build here yet
    HDC dc = GetDC(NULL);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(NULL, dc);
    return dpi > 0 ? dpi / 96.0f : 1.0f;
#else
    return 1.0f;
#endif
}
