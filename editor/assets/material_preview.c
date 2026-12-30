#include "assets/material_preview.h"
#include "app/editor.h"
#include "engine/material.h"
#include "engine/render.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_nuklear.h"
#include <stdio.h>
#include <string.h>

#define SIDE 200

static char        shown[1024];
static RenderImage img;
static snk_image_t snk;
static bool        made, dirty, asked;
static int         shape;
static float       turn;
static double      drawn_at;

void MaterialPreview_Changed(void) { dirty = true; }

void MaterialPreview_Clear(void) {
    if (made) snk_destroy_image(snk);
    Render_FreeImage(img);
    img.id = 0;
    made = false;
    shown[0] = '\0';
}

void MaterialPreview_Draw(struct nk_context *ctx, const char *rel) {
    if (strcmp(shown, rel) != 0) { snprintf(shown, sizeof shown, "%s", rel); dirty = true; }
    asked = true;
    static const char *const names[] = { "Ball", "Box", "Flat" };
    nk_layout_row_dynamic(ctx, 22, 3);
    for (int i = 0; i < 3; i++) if (nk_option_label(ctx, names[i], shape == i) && shape != i) { shape = i; dirty = true; }
    nk_layout_row_dynamic(ctx, SIDE, 1);
    struct nk_rect r;
    if (!nk_widget(&r, ctx)) return;
    float side = r.w < r.h ? r.w : r.h;
    struct nk_rect at = nk_rect(r.x + (r.w - side) * 0.5f, r.y, side, side);
    if (nk_input_has_mouse_click_down_in_rect(&ctx->input, NK_BUTTON_LEFT, at, nk_true) &&
        ctx->input.mouse.delta.x != 0) {
        turn += ctx->input.mouse.delta.x;
        dirty = true;
    }
    if (made) {
        struct nk_image pic = { .handle = snk_nkhandle(snk) };
        nk_draw_image(nk_window_get_canvas(ctx), at, &pic, nk_rgb(255, 255, 255));
    }
}

void MaterialPreview_Render(void) {
    if (!asked || !ed.models) return;
    asked = false;
    double now = GetTime();
    if (!dirty && now - drawn_at < 1.0) return;          // (a texture or the file may have changed on disk)
    if (!img.id) {
        img = Render_MakeTarget(SIDE * 2, SIDE * 2, RENDER_FORMAT_RGBA8);
        uint32_t view = 0, smp = 0;
        if (!img.id) return;
        RenderSampling s = Render_GetSampling(img);
        s.min = s.mag = RENDER_FILTER_LINEAR;
        Render_SetSampling(img, s);
        if (!Render_NativeImage(img, &view, &smp)) { Render_FreeImage(img); img.id = 0; return; }
        snk = snk_make_image(&(snk_image_desc_t){ .texture_view = { view }, .sampler = { smp } });
        made = true;
    }
    Material_DrawPreview(ed.models, shown, (MaterialPreviewShape)shape, turn, img);
    drawn_at = now;
    dirty = false;
}
