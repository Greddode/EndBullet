#include "assets/material_preview.h"
#include "ui/nk_palette.h"
#include "app/editor.h"
#include "engine/material.h"
#include "engine/render.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_nuklear.h"
#include <stdio.h>
#include <string.h>

#define SIDE 200

typedef struct {
    char        shown[1024];
    RenderImage img;
    snk_image_t snk;
    bool        made, dirty, asked, moves;
    int         shape;
    float       turn;
    double      drawn_at;
} Preview;
static Preview previews[PREVIEW_PLACES];

void MaterialPreview_Changed(void) { for (int i = 0; i < PREVIEW_PLACES; i++) previews[i].dirty = true; }

void MaterialPreview_Clear(void) {
    for (int i = 0; i < PREVIEW_PLACES; i++) {
        Preview *p = &previews[i];
        if (p->made) snk_destroy_image(p->snk);
        Render_FreeImage(p->img);
        p->img.id = 0;
        p->made = false;
        p->shown[0] = '\0';
    }
}

void MaterialPreview_Draw(struct nk_context *ctx, PreviewPlace place, const char *rel, bool moves) {
    Preview *p = &previews[place];
    if (strcmp(p->shown, rel) != 0) { snprintf(p->shown, sizeof p->shown, "%s", rel); p->dirty = true; }
    p->asked = true;
    p->moves = moves;
    static const char *const names[] = { "Ball", "Box", "Flat" };
    nk_layout_row_dynamic(ctx, 22, 3);
    for (int i = 0; i < 3; i++) if (nk_option_label(ctx, names[i], p->shape == i) && p->shape != i) { p->shape = i; p->dirty = true; }
    nk_layout_row_dynamic(ctx, SIDE, 1);
    struct nk_rect r;
    if (!nk_widget(&r, ctx)) return;
    float side = r.w < r.h ? r.w : r.h;
    struct nk_rect at = nk_rect(r.x + (r.w - side) * 0.5f, r.y, side, side);
    if (nk_input_has_mouse_click_down_in_rect(&ctx->input, NK_BUTTON_LEFT, at, nk_true) &&
        ctx->input.mouse.delta.x != 0) {
        p->turn += ctx->input.mouse.delta.x;
        p->dirty = true;
    }
    if (p->made) {
        struct nk_image pic = { .handle = snk_nkhandle(p->snk) };
        nk_draw_image(nk_window_get_canvas(ctx), at, &pic, nk_rgb(255, 255, 255));
    }
}

static void render(Preview *p) {
    if (!p->asked || !ed.models) return;
    p->asked = false;
    double now = GetTime();
    if (!p->dirty && now - p->drawn_at < (p->moves ? 1.0 / 30 : 1.0)) return;          // (a texture or the file may have changed on disk)
    if (!p->img.id) {
        p->img = Render_MakeTarget(SIDE * 2, SIDE * 2, RENDER_FORMAT_RGBA8);
        uint32_t view = 0, smp = 0;
        if (!p->img.id) return;
        RenderSampling s = Render_GetSampling(p->img);
        s.min = s.mag = RENDER_FILTER_LINEAR;
        Render_SetSampling(p->img, s);
        if (!Render_NativeImage(p->img, &view, &smp)) { Render_FreeImage(p->img); p->img.id = 0; return; }
        p->snk = snk_make_image(&(snk_image_desc_t){ .texture_view = { view }, .sampler = { smp } });
        p->made = true;
    }
    Material_DrawPreview(ed.models, p->shown, (MaterialPreviewShape)p->shape, p->turn, p->img);
    p->drawn_at = now;
    p->dirty = false;
}

void MaterialPreview_Render(void) { for (int i = 0; i < PREVIEW_PLACES; i++) render(&previews[i]); }
