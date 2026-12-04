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
#include "sokol_audio.h"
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
static struct { WNDPROC next; int w, h; } win_min;

static LRESULT CALLBACK min_size_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_GETMINMAXINFO && win_min.w > 0) {
        RECT r = { 0, 0, win_min.w, win_min.h };              // client size to window size
        AdjustWindowRectEx(&r, (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE), FALSE, (DWORD)GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        mm->ptMinTrackSize.x = r.right - r.left;
        mm->ptMinTrackSize.y = r.bottom - r.top;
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

// --- GPU calls sokol_gfx has no API for ---

#if defined(SOKOL_GLCORE)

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
