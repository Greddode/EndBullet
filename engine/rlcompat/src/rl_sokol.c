// The sokol implementations (vendored, built without warnings flags: not ours to change),
// and the few platform calls sokol_app has no API for. They need sokol_app's private state,
// so they live in this file.
#define SOKOL_IMPL
#if !defined(SOKOL_GLCORE) && !defined(SOKOL_D3D11)
#define SOKOL_GLCORE
#endif
#if defined(_WIN32)
// raylib's ShowCursor (rl_core.c) and user32's share a name. sokol_app's calls find user32's
// by name at run time, so the linker never pulls user32's in next to ours.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
static int rlc_user32_show_cursor(BOOL show) {
    typedef int (WINAPI *ShowCursorFn)(BOOL);
    static ShowCursorFn fn;
    if (!fn) fn = (ShowCursorFn)(void *)GetProcAddress(GetModuleHandleA("user32.dll"), "ShowCursor");
    return fn ? fn(show) : 0;
}
#define ShowCursor rlc_user32_show_cursor
#endif
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_glue.h"
#include "sokol_time.h"
#include "sokol_log.h"
#include "sokol_audio.h"
#include "rl_platform.h"
#include <stdio.h>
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

#if defined(_SAPP_WIN32)
// sokol_app's window procedure has no hook for WM_GETMINMAXINFO, so ours wraps it
static struct { WNDPROC next; int w, h, max_w, max_h; } win_min;

static LRESULT CALLBACK min_size_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_GETMINMAXINFO && (win_min.w > 0 || win_min.max_w > 0)) {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        DWORD style = (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE), ex = (DWORD)GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if (win_min.w > 0) {
            RECT r = { 0, 0, win_min.w, win_min.h };          // client size to window size
            AdjustWindowRectEx(&r, style, FALSE, ex);
            mm->ptMinTrackSize.x = r.right - r.left;
            mm->ptMinTrackSize.y = r.bottom - r.top;
        }
        if (win_min.max_w > 0) {
            RECT r = { 0, 0, win_min.max_w, win_min.max_h };
            AdjustWindowRectEx(&r, style, FALSE, ex);
            mm->ptMaxTrackSize.x = r.right - r.left;
            mm->ptMaxTrackSize.y = r.bottom - r.top;
        }
        return 0;
    }
    return CallWindowProcW(win_min.next, hwnd, msg, wp, lp);
}
#endif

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
#elif defined(_SAPP_WIN32)
    if (!_sapp.win32.hwnd) return;                          // untested: no Windows build here yet
    win_min.w = w;
    win_min.h = h;
    if (!win_min.next) win_min.next = (WNDPROC)SetWindowLongPtrW(_sapp.win32.hwnd, GWLP_WNDPROC, (LONG_PTR)min_size_proc);
#else
    (void)w; (void)h;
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

// --- Window management sokol_app has no API for (rl_window.c): X11 through EWMH/Motif hints,
// Win32 through its window calls (untested: no Windows build here yet) ---

#if defined(_SAPP_LINUX)
#include <dlfcn.h>
static bool x11_ok(void) { return _sapp.x11.display && _sapp.x11.window; }

static Atom x11_atom(const char *name) { return XInternAtom(_sapp.x11.display, name, False); }

// Asks the window manager to add (1) or remove (0) up to two _NET_WM_STATE atoms
static void x11_wm_state(long action, const char *a, const char *b) {
    XEvent ev = { 0 };
    ev.xclient.type = ClientMessage;
    ev.xclient.window = _sapp.x11.window;
    ev.xclient.message_type = x11_atom("_NET_WM_STATE");
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = action;
    ev.xclient.data.l[1] = (long)x11_atom(a);
    ev.xclient.data.l[2] = b ? (long)x11_atom(b) : 0;
    ev.xclient.data.l[3] = 1;
    XSendEvent(_sapp.x11.display, DefaultRootWindow(_sapp.x11.display), False,
               SubstructureNotifyMask | SubstructureRedirectMask, &ev);
    XFlush(_sapp.x11.display);
}

static bool x11_has_state(const char *name) {
    Atom type, want = x11_atom(name);
    int format;
    unsigned long n = 0, after;
    unsigned char *data = NULL;
    bool found = false;
    if (XGetWindowProperty(_sapp.x11.display, _sapp.x11.window, x11_atom("_NET_WM_STATE"), 0, 64, False, XA_ATOM,
                           &type, &format, &n, &after, &data) == Success && data) {
        for (unsigned long i = 0; i < n; i++) if (((Atom *)data)[i] == want) found = true;
        XFree(data);
    }
    return found;
}
#endif

void rlc_platform_max_size(int w, int h) {
#if defined(_SAPP_LINUX)
    if (!x11_ok()) return;
    XSizeHints *hints = XAllocSizeHints();
    long supplied = 0;
    XGetWMNormalHints(_sapp.x11.display, _sapp.x11.window, hints, &supplied);
    if (w > 0 && h > 0) { hints->flags |= PMaxSize; hints->max_width = w; hints->max_height = h; }
    else hints->flags &= ~PMaxSize;
    XSetWMNormalHints(_sapp.x11.display, _sapp.x11.window, hints);
    XFree(hints);
    XFlush(_sapp.x11.display);
#elif defined(_SAPP_WIN32)
    win_min.max_w = w;
    win_min.max_h = h;
    if (!win_min.next && _sapp.win32.hwnd) win_min.next = (WNDPROC)SetWindowLongPtrW(_sapp.win32.hwnd, GWLP_WNDPROC, (LONG_PTR)min_size_proc);
#else
    (void)w; (void)h;
#endif
}

// The client area's size
void rlc_platform_set_size(int w, int h) {
#if defined(_SAPP_LINUX)
    if (!x11_ok()) return;
    XResizeWindow(_sapp.x11.display, _sapp.x11.window, (unsigned)w, (unsigned)h);
    XFlush(_sapp.x11.display);
#elif defined(_SAPP_WIN32)
    if (!_sapp.win32.hwnd) return;
    RECT r = { 0, 0, w, h };
    AdjustWindowRectEx(&r, (DWORD)GetWindowLongPtrW(_sapp.win32.hwnd, GWL_STYLE), FALSE, (DWORD)GetWindowLongPtrW(_sapp.win32.hwnd, GWL_EXSTYLE));
    SetWindowPos(_sapp.win32.hwnd, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
#else
    (void)w; (void)h;
#endif
}

// The client area's top-left corner on the desktop
bool rlc_platform_get_position(int *x, int *y) {
#if defined(_SAPP_LINUX)
    if (!x11_ok()) return false;
    Window child;
    return XTranslateCoordinates(_sapp.x11.display, _sapp.x11.window, DefaultRootWindow(_sapp.x11.display), 0, 0, x, y, &child) != 0;
#elif defined(_SAPP_WIN32)
    POINT p = { 0, 0 };
    if (!_sapp.win32.hwnd || !ClientToScreen(_sapp.win32.hwnd, &p)) return false;
    *x = p.x;
    *y = p.y;
    return true;
#else
    (void)x; (void)y;
    return false;
#endif
}

void rlc_platform_set_position(int x, int y) {
#if defined(_SAPP_LINUX)
    if (!x11_ok()) return;
    XMoveWindow(_sapp.x11.display, _sapp.x11.window, x, y);
    XFlush(_sapp.x11.display);
#elif defined(_SAPP_WIN32)
    if (!_sapp.win32.hwnd) return;
    RECT r = { x, y, x, y };            // client corner to window corner
    AdjustWindowRectEx(&r, (DWORD)GetWindowLongPtrW(_sapp.win32.hwnd, GWL_STYLE), FALSE, (DWORD)GetWindowLongPtrW(_sapp.win32.hwnd, GWL_EXSTYLE));
    SetWindowPos(_sapp.win32.hwnd, NULL, r.left, r.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
#else
    (void)x; (void)y;
#endif
}

// RLC_WIN_*: maximize, minimize, restore, hide, show, focus
void rlc_platform_window(int what) {
#if defined(_SAPP_LINUX)
    if (!x11_ok()) return;
    Display *d = _sapp.x11.display;
    Window w = _sapp.x11.window;
    switch (what) {
    case RLC_WIN_MAXIMIZE: x11_wm_state(1, "_NET_WM_STATE_MAXIMIZED_VERT", "_NET_WM_STATE_MAXIMIZED_HORZ"); break;
    case RLC_WIN_MINIMIZE: XIconifyWindow(d, w, DefaultScreen(d)); break;
    case RLC_WIN_RESTORE:
        XMapRaised(d, w);
        x11_wm_state(0, "_NET_WM_STATE_MAXIMIZED_VERT", "_NET_WM_STATE_MAXIMIZED_HORZ");
        break;
    case RLC_WIN_HIDE: XUnmapWindow(d, w); break;
    case RLC_WIN_SHOW: XMapRaised(d, w); break;
    case RLC_WIN_FOCUS: {
        XEvent ev = { 0 };
        ev.xclient.type = ClientMessage;
        ev.xclient.window = w;
        ev.xclient.message_type = x11_atom("_NET_ACTIVE_WINDOW");
        ev.xclient.format = 32;
        ev.xclient.data.l[0] = 1;
        XSendEvent(d, DefaultRootWindow(d), False, SubstructureNotifyMask | SubstructureRedirectMask, &ev);
        XRaiseWindow(d, w);
        break;
    }
    default: break;
    }
    XFlush(d);
#elif defined(_SAPP_WIN32)
    HWND h = _sapp.win32.hwnd;
    if (!h) return;
    switch (what) {
    case RLC_WIN_MAXIMIZE: ShowWindow(h, SW_MAXIMIZE); break;
    case RLC_WIN_MINIMIZE: ShowWindow(h, SW_MINIMIZE); break;
    case RLC_WIN_RESTORE: ShowWindow(h, SW_RESTORE); break;
    case RLC_WIN_HIDE: ShowWindow(h, SW_HIDE); break;
    case RLC_WIN_SHOW: ShowWindow(h, SW_SHOW); break;
    case RLC_WIN_FOCUS: SetForegroundWindow(h); SetFocus(h); break;
    default: break;
    }
#else
    (void)what;
#endif
}

bool rlc_platform_maximized(void) {
#if defined(_SAPP_LINUX)
    return x11_ok() && x11_has_state("_NET_WM_STATE_MAXIMIZED_VERT") && x11_has_state("_NET_WM_STATE_MAXIMIZED_HORZ");
#elif defined(_SAPP_WIN32)
    return _sapp.win32.hwnd && IsZoomed(_sapp.win32.hwnd);
#else
    return false;
#endif
}

void rlc_platform_topmost(bool on) {
#if defined(_SAPP_LINUX)
    if (x11_ok()) x11_wm_state(on ? 1 : 0, "_NET_WM_STATE_ABOVE", NULL);
#elif defined(_SAPP_WIN32)
    if (_sapp.win32.hwnd) SetWindowPos(_sapp.win32.hwnd, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
#else
    (void)on;
#endif
}

void rlc_platform_decorated(bool on) {
#if defined(_SAPP_LINUX)
    if (!x11_ok()) return;
    struct { unsigned long flags, functions, decorations; long input_mode; unsigned long status; } hints = { 2, 0, on ? 1u : 0u, 0, 0 };
    Atom a = x11_atom("_MOTIF_WM_HINTS");
    XChangeProperty(_sapp.x11.display, _sapp.x11.window, a, a, 32, PropModeReplace, (unsigned char *)&hints, 5);
    XFlush(_sapp.x11.display);
#elif defined(_SAPP_WIN32)
    HWND h = _sapp.win32.hwnd;
    if (!h) return;
    LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE);
    style = on ? ((style & ~WS_POPUP) | WS_OVERLAPPEDWINDOW) : ((style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
    SetWindowLongPtrW(h, GWL_STYLE, style);
    SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
#else
    (void)on;
#endif
}

void rlc_platform_opacity(float opacity) {
#if defined(_SAPP_LINUX)
    if (!x11_ok()) return;
    unsigned long value = (unsigned long)(opacity * 4294967295.0);
    if (opacity >= 1.0f) XDeleteProperty(_sapp.x11.display, _sapp.x11.window, x11_atom("_NET_WM_WINDOW_OPACITY"));
    else XChangeProperty(_sapp.x11.display, _sapp.x11.window, x11_atom("_NET_WM_WINDOW_OPACITY"), XA_CARDINAL, 32,
                         PropModeReplace, (unsigned char *)&value, 1);
    XFlush(_sapp.x11.display);
#elif defined(_SAPP_WIN32)
    HWND h = _sapp.win32.hwnd;
    if (!h) return;
    LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (opacity >= 1.0f) SetWindowLongPtrW(h, GWL_EXSTYLE, ex & ~WS_EX_LAYERED);
    else {
        SetWindowLongPtrW(h, GWL_EXSTYLE, ex | WS_EX_LAYERED);
        SetLayeredWindowAttributes(h, 0, (BYTE)(opacity * 255.0f), LWA_ALPHA);
    }
#else
    (void)opacity;
#endif
}

void *rlc_platform_handle(void) {
#if defined(_SAPP_LINUX)
    return (void *)(uintptr_t)_sapp.x11.window;      // as raylib: the X11 Window, cast
#elif defined(_SAPP_WIN32)
    return (void *)_sapp.win32.hwnd;
#else
    return NULL;
#endif
}

// --- Monitors: XRandR 1.5 (loaded at run time, so it is no build dependency), or Win32 ---

#if defined(_SAPP_LINUX)
typedef struct { Atom name; Bool primary, automatic; int noutput, x, y, width, height, mwidth, mheight; void *outputs; } RlcXRRMonitorInfo;
typedef RlcXRRMonitorInfo *(*RlcGetMonitors)(Display *, Window, Bool, int *);
typedef void (*RlcFreeMonitors)(RlcXRRMonitorInfo *);
typedef void *(*RlcGetScreenInfo)(Display *, Window);
typedef short (*RlcConfigCurrentRate)(void *);
typedef void (*RlcFreeScreenConfigInfo)(void *);
#elif defined(_SAPP_WIN32)
typedef struct { RlcMonitor *out; int max, n; } MonEnum;
static BOOL CALLBACK mon_proc(HMONITOR m, HDC dc, LPRECT r, LPARAM lp) {
    (void)dc; (void)r;
    MonEnum *e = (MonEnum *)lp;
    if (e->n >= e->max) return FALSE;
    MONITORINFOEXA info = { .cbSize = sizeof info };
    if (!GetMonitorInfoA(m, (MONITORINFO *)&info)) return TRUE;
    RlcMonitor *o = &e->out[e->n++];
    memset(o, 0, sizeof *o);
    o->x = info.rcMonitor.left;
    o->y = info.rcMonitor.top;
    o->width = info.rcMonitor.right - info.rcMonitor.left;
    o->height = info.rcMonitor.bottom - info.rcMonitor.top;
    DEVMODEA mode = { .dmSize = sizeof mode };
    if (EnumDisplaySettingsA(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) o->refresh = (int)mode.dmDisplayFrequency;
    HDC mdc = CreateDCA(info.szDevice, NULL, NULL, NULL);
    if (mdc) { o->mm_width = GetDeviceCaps(mdc, HORZSIZE); o->mm_height = GetDeviceCaps(mdc, VERTSIZE); DeleteDC(mdc); }
    snprintf(o->name, sizeof o->name, "%s", info.szDevice);
    return TRUE;
}
#endif

int rlc_platform_monitors(RlcMonitor *out, int max) {
#if defined(_SAPP_LINUX)
    static void *lib;
    static bool tried;
    if (!_sapp.x11.display) return 0;
    if (!tried) { tried = true; lib = dlopen("libXrandr.so.2", RTLD_LAZY); if (!lib) lib = dlopen("libXrandr.so", RTLD_LAZY); }
    Display *d = _sapp.x11.display;
    Window root = DefaultRootWindow(d);
    int rate = 0;
    if (lib) {
        RlcGetScreenInfo info = (RlcGetScreenInfo)dlsym(lib, "XRRGetScreenInfo");
        RlcConfigCurrentRate cur = (RlcConfigCurrentRate)dlsym(lib, "XRRConfigCurrentRate");
        RlcFreeScreenConfigInfo freeinfo = (RlcFreeScreenConfigInfo)dlsym(lib, "XRRFreeScreenConfigInfo");
        void *conf = info ? info(d, root) : NULL;
        if (conf && cur) rate = cur(conf);
        if (conf && freeinfo) freeinfo(conf);
        RlcGetMonitors get = (RlcGetMonitors)dlsym(lib, "XRRGetMonitors");
        RlcFreeMonitors release = (RlcFreeMonitors)dlsym(lib, "XRRFreeMonitors");
        int n = 0;
        RlcXRRMonitorInfo *m = get ? get(d, root, True, &n) : NULL;
        if (m) {
            int k = 0;
            for (int i = 0; i < n && k < max; i++, k++) {
                out[k] = (RlcMonitor){ m[i].x, m[i].y, m[i].width, m[i].height, m[i].mwidth, m[i].mheight, rate, "" };
                char *name = m[i].name ? XGetAtomName(d, m[i].name) : NULL;
                snprintf(out[k].name, sizeof out[k].name, "%s", name ? name : "");
                if (name) XFree(name);
            }
            if (release) release(m);
            if (k > 0) return k;
        }
    }
    if (max < 1) return 0;                 // no XRandR: the whole X screen as one monitor
    int s = DefaultScreen(d);
    out[0] = (RlcMonitor){ 0, 0, DisplayWidth(d, s), DisplayHeight(d, s), DisplayWidthMM(d, s), DisplayHeightMM(d, s), rate, "X11 screen" };
    return 1;
#elif defined(_SAPP_WIN32)
    MonEnum e = { out, max, 0 };
    EnumDisplayMonitors(NULL, NULL, mon_proc, (LPARAM)&e);
    return e.n;
#else
    (void)out; (void)max;
    return 0;
#endif
}

// --- GPU calls sokol_gfx has no API for ---

#if defined(SOKOL_GLCORE)

#if defined(_WIN32)
// OpenGL 1.1 calls and names sokol_gfx's Windows loader leaves out: opengl32.dll exports them
#define GL_FRONT_AND_BACK 0x0408
#define GL_LINE           0x1B01
#define GL_FILL           0x1B02
#define GL_PACK_ALIGNMENT 0x0D05
__declspec(dllimport) void GL_APIENTRY glPolygonMode(GLenum face, GLenum mode);
__declspec(dllimport) void GL_APIENTRY glGetTexImage(GLenum target, GLint level, GLenum format, GLenum type, void *pixels);
__declspec(dllimport) void GL_APIENTRY glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, void *pixels);
#endif

void rlc_platform_wire(bool on) { glPolygonMode(GL_FRONT_AND_BACK, on ? GL_LINE : GL_FILL); }

bool rlc_platform_read_texture(sg_image img, int w, int h, unsigned char *rgba) {
    (void)w; (void)h;
    sg_gl_image_info info = sg_gl_query_image_info(img);
    if (!info.tex[0]) return false;
    glBindTexture(GL_TEXTURE_2D, info.tex[0]);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    sg_reset_state_cache();                 // sokol's idea of the bound texture is stale now
    return glGetError() == GL_NO_ERROR;
}

// The back buffer: inside a frame, what is drawn so far; between frames, in practice the
// frame just shown (as with raylib)
bool rlc_platform_read_screen(int w, int h, unsigned char *rgba) {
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
}

#elif defined(SOKOL_D3D11)
// Untested: no Windows build here yet. C calls COM methods through lpVtbl.

static ID3D11RasterizerState *wire_state;

// sokol sets the rasterizer state at every sg_apply_pipeline, so switching back needs nothing
void rlc_platform_wire(bool on) {
    ID3D11Device *dev = (ID3D11Device *)sg_d3d11_device();
    ID3D11DeviceContext *ctx = (ID3D11DeviceContext *)sg_d3d11_device_context();
    if (!on || !dev || !ctx) return;
    if (!wire_state) {
        D3D11_RASTERIZER_DESC d = { .FillMode = D3D11_FILL_WIREFRAME, .CullMode = D3D11_CULL_NONE,
                                    .DepthClipEnable = TRUE, .MultisampleEnable = TRUE };
        if (FAILED(dev->lpVtbl->CreateRasterizerState(dev, &d, &wire_state))) return;
    }
    ctx->lpVtbl->RSSetState(ctx, wire_state);
}

// Copies the first mip of a texture (resolving it first if multisampled) into RGBA rows,
// top row first
static bool read_tex2d(ID3D11Texture2D *src, int w, int h, unsigned char *rgba) {
    ID3D11Device *dev = (ID3D11Device *)sg_d3d11_device();
    ID3D11DeviceContext *ctx = (ID3D11DeviceContext *)sg_d3d11_device_context();
    if (!src || !dev || !ctx) return false;
    D3D11_TEXTURE2D_DESC td;
    src->lpVtbl->GetDesc(src, &td);
    if ((int)td.Width < w || (int)td.Height < h) return false;
    bool bgra = td.Format == DXGI_FORMAT_B8G8R8A8_UNORM || td.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    ID3D11Texture2D *resolved = NULL, *staging = NULL;
    ID3D11Resource *from = (ID3D11Resource *)src;
    if (td.SampleDesc.Count > 1) {
        D3D11_TEXTURE2D_DESC rd = td;
        rd.SampleDesc.Count = 1;
        rd.SampleDesc.Quality = 0;
        rd.MipLevels = 1;
        rd.BindFlags = 0;
        rd.MiscFlags = 0;
        if (FAILED(dev->lpVtbl->CreateTexture2D(dev, &rd, NULL, &resolved))) return false;
        ctx->lpVtbl->ResolveSubresource(ctx, (ID3D11Resource *)resolved, 0, (ID3D11Resource *)src, 0, td.Format);
        from = (ID3D11Resource *)resolved;
    }
    D3D11_TEXTURE2D_DESC sd = td;
    sd.MipLevels = 1;
    sd.ArraySize = 1;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    sd.MiscFlags = 0;
    bool ok = SUCCEEDED(dev->lpVtbl->CreateTexture2D(dev, &sd, NULL, &staging));
    D3D11_MAPPED_SUBRESOURCE m;
    if (ok) {
        ctx->lpVtbl->CopySubresourceRegion(ctx, (ID3D11Resource *)staging, 0, 0, 0, 0, from, 0, NULL);
        ok = SUCCEEDED(ctx->lpVtbl->Map(ctx, (ID3D11Resource *)staging, 0, D3D11_MAP_READ, 0, &m));
    }
    if (ok) {
        for (int y = 0; y < h; y++) {
            const unsigned char *row = (const unsigned char *)m.pData + (size_t)y * m.RowPitch;
            unsigned char *out = rgba + (size_t)y * (size_t)w * 4;
            memcpy(out, row, (size_t)w * 4);
            if (bgra) for (int x = 0; x < w; x++) { unsigned char t = out[x * 4]; out[x * 4] = out[x * 4 + 2]; out[x * 4 + 2] = t; }
        }
        ctx->lpVtbl->Unmap(ctx, (ID3D11Resource *)staging, 0);
    }
    if (staging) staging->lpVtbl->Release(staging);
    if (resolved) resolved->lpVtbl->Release(resolved);
    return ok;
}

bool rlc_platform_read_texture(sg_image img, int w, int h, unsigned char *rgba) {
    return read_tex2d((ID3D11Texture2D *)sg_d3d11_query_image_info(img).tex2d, w, h, rgba);
}

// What the window's render target holds: inside a frame, what is drawn so far. Between
// frames that is the last frame with MSAA on; without it, a flip swap chain may have
// discarded it.
bool rlc_platform_read_screen(int w, int h, unsigned char *rgba) {
    ID3D11RenderTargetView *rtv = (ID3D11RenderTargetView *)sapp_d3d11_get_render_view();
    if (!rtv) return false;
    ID3D11Resource *res = NULL;
    rtv->lpVtbl->GetResource(rtv, &res);
    if (!res) return false;
    bool ok = read_tex2d((ID3D11Texture2D *)res, w, h, rgba);
    res->lpVtbl->Release(res);
    for (size_t i = 3; ok && i < (size_t)w * (size_t)h * 4; i += 4) rgba[i] = 255;
    return ok;
}

#endif
