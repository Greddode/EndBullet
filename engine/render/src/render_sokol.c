// sokol_gfx's implementation (vendored, built without warning flags: not ours to change), and
// the GPU calls it has no API for: wireframe and reading pixels back. The other sokol
// implementations are in engine/rlcompat/src/rl_sokol.c.
#if !defined(SOKOL_GLCORE) && !defined(SOKOL_D3D11)
#define SOKOL_GLCORE
#endif
#include "sokol_app.h"            // the window's render view (Direct3D 11 screen readback)
#include "render_gpu.h"           // (sokol_gfx.h's declarations)
#define SOKOL_GFX_IMPL
#include "sokol_gfx.h"
#include <stdlib.h>
#include <string.h>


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

void r_wire(bool on) { glPolygonMode(GL_FRONT_AND_BACK, on ? GL_LINE : GL_FILL); }

bool r_gpu_read_texture(sg_image img, int w, int h, unsigned char *rgba) {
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
bool r_gpu_read_screen(int w, int h, unsigned char *rgba) {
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
void r_wire(bool on) {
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

bool r_gpu_read_texture(sg_image img, int w, int h, unsigned char *rgba) {
    return read_tex2d((ID3D11Texture2D *)sg_d3d11_query_image_info(img).tex2d, w, h, rgba);
}

// What the window's render target holds: inside a frame, what is drawn so far. Between
// frames that is the last frame with MSAA on; without it, a flip swap chain may have
// discarded it.
bool r_gpu_read_screen(int w, int h, unsigned char *rgba) {
    // sokol_app dropped sapp_d3d11_get_render_view; on D3D11 acquiring the swapchain only
    // reads the current views, so a second call in a frame changes nothing
    ID3D11RenderTargetView *rtv = (ID3D11RenderTargetView *)sapp_acquire_swapchain().d3d11.render_view;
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
