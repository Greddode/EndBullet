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
// (not rl_gfx.h: raylib.h's Font and the X11 headers' Font collide)
void rlc_platform_warp_mouse(int x, int y);
void rlc_platform_min_size(int w, int h);
float rlc_platform_window_scale(void);
void rlc_platform_wire(bool on);
bool rlc_platform_read_texture(sg_image img, int w, int h, unsigned char *rgba);
bool rlc_platform_read_screen(int w, int h, unsigned char *rgba);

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

// --- GPU calls sokol_gfx has no API for (OpenGL; D3D11 to do) ---

void rlc_platform_wire(bool on) {
#if defined(SOKOL_GLCORE)
    glPolygonMode(GL_FRONT_AND_BACK, on ? GL_LINE : GL_FILL);
#else
    (void)on;
#endif
}

bool rlc_platform_read_texture(sg_image img, int w, int h, unsigned char *rgba) {
#if defined(SOKOL_GLCORE)
    (void)w; (void)h;
    sg_gl_image_info info = sg_gl_query_image_info(img);
    if (!info.tex[0]) return false;
    glBindTexture(GL_TEXTURE_2D, info.tex[0]);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    sg_reset_state_cache();                 // sokol's idea of the bound texture is stale now
    return glGetError() == GL_NO_ERROR;
#else
    (void)img; (void)w; (void)h; (void)rgba;
    return false;
#endif
}

// The back buffer: inside a frame, what is drawn so far; between frames, in practice the
// frame just shown (as with raylib)
bool rlc_platform_read_screen(int w, int h, unsigned char *rgba) {
#if defined(SOKOL_GLCORE)
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);      // the window (WGL and GLX)
    glReadBuffer(GL_BACK);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    sg_reset_state_cache();
    if (glGetError() != GL_NO_ERROR) return false;
    size_t row = (size_t)w * 4;             // GL reads bottom-up: flip, and make it opaque
    unsigned char *tmp = malloc(row);
    for (int y = 0; tmp && y < h / 2; y++) {
        memcpy(tmp, rgba + (size_t)y * row, row);
        memcpy(rgba + (size_t)y * row, rgba + (size_t)(h - 1 - y) * row, row);
        memcpy(rgba + (size_t)(h - 1 - y) * row, tmp, row);
    }
    free(tmp);
    for (size_t i = 3; i < (size_t)w * (size_t)h * 4; i += 4) rgba[i] = 255;
    return true;
#else
    (void)w; (void)h; (void)rgba;
    return false;
#endif
}
