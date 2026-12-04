#include "nk_shell.h"
#include "editor.h"
#include "engine/app.h"
#include "rlcompat.h"
#include "ui_font.h"
#include "nk_config.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_nuklear.h"
#include <stdio.h>

// Panels sit in fixed places for now; the docking layer (docs/plans/nuklear-editor.md)
// replaces that.
#define MENU_H   30
#define LEFT_W   300
#define BOTTOM_H 200
#define FONT_PX  15

static struct nk_context *ctx;
static struct nk_font_atlas atlas;
static sg_image font_img;
static sg_view font_view;
static sg_sampler font_smp;
static snk_image_t font_snk;
static bool show_scene = true, show_log = true, show_about;

// Inter (generated/ui_font.h), baked at the screen's pixel density; Nuklear lays text out
// at FONT_PX, so it stays sharp on high-DPI screens.
static void load_font(void) {
    float dpi = sapp_dpi_scale();
    nk_font_atlas_init_default(&atlas);
    nk_font_atlas_begin(&atlas);
    struct nk_font *font = nk_font_atlas_add_from_memory(&atlas, (void *)ui_font, ui_font_size, FONT_PX * dpi, NULL);
    int w = 0, h = 0;
    const void *pixels = nk_font_atlas_bake(&atlas, &w, &h, NK_FONT_ATLAS_RGBA32);
    font_img = sg_make_image(&(sg_image_desc){ .width = w, .height = h, .pixel_format = SG_PIXELFORMAT_RGBA8,
                                               .data = { pixels, (size_t)w * h * 4 } });
    font_view = sg_make_view(&(sg_view_desc){ .texture.image = font_img });
    font_smp = sg_make_sampler(&(sg_sampler_desc){ .min_filter = SG_FILTER_LINEAR, .mag_filter = SG_FILTER_LINEAR,
                                                   .wrap_u = SG_WRAP_CLAMP_TO_EDGE, .wrap_v = SG_WRAP_CLAMP_TO_EDGE });
    font_snk = snk_make_image(&(snk_image_desc_t){ .texture_view = font_view, .sampler = font_smp });
    nk_font_atlas_end(&atlas, snk_nkhandle(font_snk), NULL);
    nk_font_atlas_cleanup(&atlas);
    font->handle.height = FONT_PX;
}

void NkShell_Init(void) {
    snk_setup(&(snk_desc_t){ .dpi_scale = sapp_dpi_scale(), .sample_count = sapp_sample_count(),
                             .enable_set_mouse_cursor = true });   // (its default font stays: snk_shutdown expects it)
    ctx = snk_new_frame();               // a context to style; the real first frame starts later
    load_font();
    nk_style_set_font(ctx, &atlas.fonts->handle);
}

void NkShell_Event(const void *ev) { if (ctx) snk_handle_event(ev); }

static void menu_bar(float width) {
    if (!nk_begin(ctx, "menubar", nk_rect(0, 0, width, MENU_H), NK_WINDOW_NO_SCROLLBAR | NK_WINDOW_BACKGROUND)) { nk_end(ctx); return; }
    nk_menubar_begin(ctx);
    nk_layout_row_static(ctx, MENU_H - 8, 60, 3);
    if (nk_menu_begin_label(ctx, "File", NK_TEXT_LEFT, nk_vec2(180, 200))) {
        nk_layout_row_dynamic(ctx, 24, 1);
        if (nk_menu_item_label(ctx, "Save", NK_TEXT_LEFT) && ed.has_project) Editor_Save();
        if (nk_menu_item_label(ctx, "Quit", NK_TEXT_LEFT)) App_RequestQuit();
        nk_menu_end(ctx);
    }
    if (nk_menu_begin_label(ctx, "View", NK_TEXT_LEFT, nk_vec2(180, 200))) {
        nk_layout_row_dynamic(ctx, 24, 1);
        nk_checkbox_label(ctx, "Scene", &show_scene);
        nk_checkbox_label(ctx, "Log", &show_log);
        nk_menu_end(ctx);
    }
    if (nk_menu_begin_label(ctx, "Help", NK_TEXT_LEFT, nk_vec2(180, 200))) {
        nk_layout_row_dynamic(ctx, 24, 1);
        if (nk_menu_item_label(ctx, "About", NK_TEXT_LEFT)) show_about = true;
        nk_menu_end(ctx);
    }
    nk_menubar_end(ctx);
    nk_end(ctx);
}

static void scene_tree(Entity e) {
    for (; e != ENTITY_NULL; e = Scene_NextSibling(ed.world, e)) {
        const char *name = Scene_Name(ed.world, e);
        char label[96];
        snprintf(label, sizeof label, "%s", name[0] ? name : "(unnamed)");
        Entity child = Scene_FirstChild(ed.world, e);
        bool selected = Selection_Has(e);
        if (child != ENTITY_NULL) {
            if (nk_tree_element_push_id(ctx, NK_TREE_NODE, label, NK_MAXIMIZED, &selected, (int)e)) {
                scene_tree(child);
                nk_tree_element_pop(ctx);
            }
        } else {
            nk_layout_row_dynamic(ctx, 22, 1);
            nk_selectable_label(ctx, label, NK_TEXT_LEFT, &selected);
        }
        if (selected != Selection_Has(e)) Selection_Set(selected ? e : ENTITY_NULL);
    }
}

static void scene_panel(struct nk_rect r) {
    if (nk_begin(ctx, "Scene", r, NK_WINDOW_BORDER | NK_WINDOW_TITLE)) {
        nk_window_set_bounds(ctx, "Scene", r);
        if (ed.world) scene_tree(Scene_FirstRoot(ed.world));
        else { nk_layout_row_dynamic(ctx, 22, 1); nk_label(ctx, "No project open.", NK_TEXT_LEFT); }
    }
    nk_end(ctx);
}

static void log_panel(struct nk_rect r) {
    if (nk_begin(ctx, "Log", r, NK_WINDOW_BORDER | NK_WINDOW_TITLE)) {
        nk_window_set_bounds(ctx, "Log", r);
        nk_layout_row_dynamic(ctx, 18, 1);
        int n = Panels_LogCount();
        for (int age = n - 1; age >= 0; age--) {
            bool error;
            const char *line = Panels_LogLine(age, &error);
            if (error) nk_label_colored(ctx, line, NK_TEXT_LEFT, nk_rgb(240, 110, 100));
            else nk_label(ctx, line, NK_TEXT_LEFT);
        }
    }
    nk_end(ctx);
}

static void about(float width) {
    if (!show_about) return;
    if (nk_begin(ctx, "About", nk_rect(width / 2 - 160, 120, 320, 120), NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_CLOSABLE | NK_WINDOW_MOVABLE)) {
        nk_layout_row_dynamic(ctx, 22, 1);
        nk_label(ctx, EDITOR_NAME, NK_TEXT_LEFT);
        nk_label(ctx, "UI: Nuklear on sokol_gfx", NK_TEXT_LEFT);
    } else {
        show_about = false;
    }
    nk_end(ctx);
}

void NkShell_Frame(void) {
    float dpi = sapp_dpi_scale();
    float w = sapp_widthf() / dpi, h = sapp_heightf() / dpi;
    ctx = snk_new_frame();
    menu_bar(w);
    float body = h - MENU_H;
    if (show_scene) scene_panel(nk_rect(0, MENU_H, LEFT_W, show_log ? body - BOTTOM_H : body));
    if (show_log) log_panel(nk_rect(0, h - BOTTOM_H, w, BOTTOM_H));
    about(w);
    RLC_BeginScreenPass();
    snk_render(sapp_width(), sapp_height());
}

void NkShell_Shutdown(void) {
    if (!ctx) return;
    nk_font_atlas_clear(&atlas);
    snk_destroy_image(font_snk);
    sg_destroy_sampler(font_smp);
    sg_destroy_view(font_view);
    sg_destroy_image(font_img);
    snk_shutdown();
    ctx = NULL;
}
