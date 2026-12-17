// The Viewport panel. The camera, picking, handles and brushes are viewport.c's; this file shows what Viewport_Render drew and puts the tool buttons over it.
#include "ui/nk_panels.h"
#include "ui/nk_shell.h"
#include "app/editor.h"
#include "app/actions.h"
#include <stdio.h>
#include "ui/nk_config.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_nuklear.h"
#include <stdio.h>
#include <string.h>

#define BAR_H 30

static RenderImage shown;              // the view with its rows turned top first, as Nuklear samples
static snk_image_t img;
static unsigned img_view;              // the sg_view img was made for
static unsigned drawn_frame;           // the shell frame the panel last drew in

void NkViewport_Render(void) {
    if (drawn_frame + 1 < NkShell_FrameNumber()) Viewport_SetArea((Rectangle){ 0 }, false);   // tab hidden or closed
    RenderImage src = Viewport_Image();
    RenderImageInfo si = Render_ImageInfo(src), di = Render_ImageInfo(shown);
    if (!si.width) return;
    if (!shown.id || di.width != si.width || di.height != si.height) {
        Render_FreeImage(shown);
        shown = Render_MakeTarget(si.width, si.height, RENDER_FORMAT_RGBA8);
    }
    // Drawn as its rows lie: they land the other way round, top first
    Render_SetTarget(shown);
    Render_DrawImage(src, (Rectangle){ 0, 0, (float)si.width, (float)si.height }, WHITE);
    Render_SetTarget((RenderImage){ 0 });
    uint32_t view = 0, smp = 0;
    if (!Render_NativeImage(shown, &view, &smp) || view == img_view) return;
    if (img_view) snk_destroy_image(img);
    img = snk_make_image(&(snk_image_desc_t){ .texture_view = { view }, .sampler = { smp } });
    img_view = view;
}

void NkViewport_Shutdown(void) {
    if (img_view) snk_destroy_image(img);
    img_view = 0;
    Render_FreeImage(shown);
    shown.id = 0;
}

static bool toggle(struct nk_context *ctx, struct nk_rect r, const char *label, bool on) {
    nk_layout_space_push(ctx, r);
    return nk_select_label(ctx, label, NK_TEXT_CENTERED, on) && !on;
}

static void text(struct nk_command_buffer *canvas, const struct nk_user_font *font, float x, float y, const char *s) {
    float w = font->width(font->userdata, font->height, s, (int)strlen(s));
    struct nk_rect r = nk_rect(x, y, w + 8, font->height + 6);
    nk_fill_rect(canvas, r, 3, nk_rgba(20, 24, 30, 150));
    nk_draw_text(canvas, nk_rect(r.x + 4, r.y + 3, w, font->height), s, (int)strlen(s), font, nk_rgba(0, 0, 0, 0), nk_rgb(235, 238, 242));
}

// The view's right-click menu: a small window at the mouse, closed by a choice or a click
// elsewhere
static bool menu_open;
static struct nk_vec2 menu_pos;
static struct nk_rect menu_rect;
static Vector3 menu_at;

// Another window's open popup (a menu) is under the mouse. Docked windows never overlap, so
// that is the only thing over the view; whether this window has focus does not matter
// (Nuklear focuses on left clicks only, and the right button flies).
static bool covered(const struct nk_context *ctx) {
    if (menu_open && nk_input_is_mouse_hovering_rect(&ctx->input, menu_rect)) return true;
    for (const struct nk_window *w = ctx->begin; w; w = w->next)
        if (w != ctx->current && w->popup.active && w->popup.win &&
            nk_input_is_mouse_hovering_rect(&ctx->input, w->popup.win->bounds)) return true;
    return false;
}


static const char *keyed(const char *label, const char *action) {
    static char text[4][64];
    static int which;
    char *t = text[which = (which + 1) & 3];
    const char *keys = Actions_KeyText(action);
    snprintf(t, sizeof text[0], keys[0] ? "%s  (%s)" : "%s", label, keys);
    return t;
}

static bool item(struct nk_context *ctx, const char *label) {
    if (!nk_button_label(ctx, label)) return false;
    menu_open = false;
    return true;
}

void NkViewport_Menu(struct nk_context *ctx) {
    Vector3 at;
    if (Viewport_TakeMenuClick(&at)) {
        Vector2 m = GetMousePosition();
        float k = NkShell_Scale();
        menu_pos = nk_vec2(m.x / k, m.y / k);
        menu_at = at;
        menu_open = true;
    }
    if (!menu_open || Play_IsPlaying()) { menu_open = false; return; }
    Entity sel = Selection_Primary();
    int rows = sel ? 15 : 9;
    float row_h = 24, w = 220, h = rows * (row_h + ctx->style.window.spacing.y) + 12;
    struct nk_style_button flat = ctx->style.contextual_button;
    struct nk_style_button old = ctx->style.button;
    ctx->style.button = flat;
    ctx->style.button.text_alignment = NK_TEXT_LEFT;
    float sw = sapp_widthf() / NkShell_Scale(), sh = sapp_heightf() / NkShell_Scale();
    if (menu_pos.x + w > sw) menu_pos.x = sw - w;                 // inside the window
    if (menu_pos.y + h > sh) menu_pos.y = sh - h;
    if (nk_begin(ctx, "##viewport_menu", nk_rect(menu_pos.x, menu_pos.y, w, h), NK_WINDOW_BORDER | NK_WINDOW_NO_SCROLLBAR)) {
        menu_rect = nk_rect(menu_pos.x, menu_pos.y, w, h);
        nk_window_set_bounds(ctx, "##viewport_menu", menu_rect);
        nk_layout_row_dynamic(ctx, row_h, 1);
        if (sel) {
            if (item(ctx, keyed("Frame", "view.frame"))) Viewport_FrameSelection();
            if (item(ctx, keyed("Duplicate", "scene.duplicate"))) SceneEdit_DuplicateSelected();
            if (item(ctx, keyed("Rename", "scene.rename"))) NkScene_Rename();
            if (item(ctx, keyed("Delete", "scene.delete"))) SceneEdit_DeleteSelected();
            if (item(ctx, "Save as prefab")) PrefabEdit_Save(sel);
            if (item(ctx, keyed("Move tool", "gizmo.move"))) Gizmo_SetMode(GIZMO_MOVE);
            if (item(ctx, keyed("Rotate tool", "gizmo.rotate"))) Gizmo_SetMode(GIZMO_ROTATE);
            if (item(ctx, keyed("Scale tool", "gizmo.scale"))) Gizmo_SetMode(GIZMO_SCALE);
        }
        if (item(ctx, "Create entity here")) SceneEdit_Create("Entity", ENTITY_NULL, menu_at, NULL);
        if (item(ctx, "Create camera here")) SceneEdit_CreateCamera((Vector3){ menu_at.x, menu_at.y + 1.7f, menu_at.z });
        if (item(ctx, "Create point light here")) SceneEdit_CreateLight(1, (Vector3){ menu_at.x, menu_at.y + 2.5f, menu_at.z });
        if (item(ctx, "Create spot light here")) SceneEdit_CreateLight(2, (Vector3){ menu_at.x, menu_at.y + 4.0f, menu_at.z });
        if (item(ctx, "Create particles here")) SceneEdit_CreateParticles(false, (Vector3){ menu_at.x, menu_at.y + 1.0f, menu_at.z });
        if (item(ctx, "Create fog here")) SceneEdit_CreateParticles(true, (Vector3){ menu_at.x, menu_at.y + 2.0f, menu_at.z });
        if (item(ctx, "Create sky")) SceneEdit_CreateSky();
        if (!sel && item(ctx, keyed("Frame terrain", "view.frame_terrain"))) Editor_FrameTerrain();
        if (!sel && item(ctx, "Terrain tool")) Viewport_SetTool(TOOL_TERRAIN);
        if (!sel && item(ctx, "Tile tool")) Viewport_SetTool(TOOL_TILES);
        const struct nk_input *in = &ctx->input;
        struct nk_rect b = nk_window_get_bounds(ctx);
        bool outside = !nk_input_is_mouse_hovering_rect(in, b);
        if ((outside && (nk_input_is_mouse_pressed(in, NK_BUTTON_LEFT) || nk_input_is_mouse_pressed(in, NK_BUTTON_RIGHT) ||
                         nk_input_is_mouse_pressed(in, NK_BUTTON_MIDDLE))) || IsKeyPressed(KEY_ESCAPE))
            menu_open = false;
    }
    nk_end(ctx);
    ctx->style.button = old;
    if (menu_open) nk_window_set_focus(ctx, "##viewport_menu");
}

void NkViewport_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    if (NkShell_Workspace() == NK_WORKSPACE_SCRIPT) {     // the script editor in its place
        Viewport_SetArea((Rectangle){ 0 }, false);
        NkScript_Panel(ctx);
        return;
    }
    if (NkShell_Workspace() == NK_WORKSPACE_UI && !Play_IsPlaying()) {   // the UI editor: its preview is the view's image
        drawn_frame = NkShell_FrameNumber();
        struct nk_rect area = nk_window_get_content_region(ctx);
        if (img_view) nk_draw_image(nk_window_get_canvas(ctx), area, &(struct nk_image){ .handle = snk_nkhandle(img) }, nk_rgb(255, 255, 255));
        float dpi = NkShell_Scale();
        Viewport_SetArea((Rectangle){ area.x * dpi, area.y * dpi, area.w * dpi, area.h * dpi }, false);   // no 3D picking
        NkUi_Panel(ctx, area, !covered(ctx));
        return;
    }
    drawn_frame = NkShell_FrameNumber();
    struct nk_rect area = nk_window_get_content_region(ctx);
    struct nk_command_buffer *canvas = nk_window_get_canvas(ctx);
    if (img_view) nk_draw_image(canvas, area, &(struct nk_image){ .handle = snk_nkhandle(img) }, nk_rgb(255, 255, 255));

    bool playing = Play_IsPlaying();
    // While playing, the buttons sit at the bottom right: games put their own text at the top
    float play_y = playing ? area.h - BAR_H - 6 : 6;
    struct nk_rect tools = playing ? nk_rect(area.w - 110 - 204, play_y, 200, BAR_H)   // Pause and Step
                                   : nk_rect(6, 6, ed.tool == TOOL_SELECT ? 544.0f : 230.0f, BAR_H);
    // Play sits at the right end, or under the tools when the view is too narrow for both
    bool below = !playing && tools.x + tools.w + 10 + 104 > area.w;
    struct nk_rect play = nk_rect(below ? 6 : area.w - 110, below ? 6.0f + BAR_H + 4 : play_y, 104, BAR_H);
    nk_layout_space_begin(ctx, NK_STATIC, play.y + BAR_H, 8);
    nk_layout_space_push(ctx, play);
    char label[48];
    const char *key = Actions_KeyText("play.toggle");             // labels show the current shortcuts
    snprintf(label, sizeof label, key[0] ? "%s (%s)" : "%s", playing ? "Stop" : "Play", key);
    if (nk_button_label(ctx, label)) Play_Toggle();
    if (playing) {
        bool paused = Play_IsPaused();
        key = Actions_KeyText("play.pause");
        snprintf(label, sizeof label, key[0] ? "%s (%s)" : "%s", paused ? "Resume" : "Pause", key);
        nk_layout_space_push(ctx, nk_rect(tools.x, play_y, 108, BAR_H));
        if (nk_button_label(ctx, label)) Play_TogglePause();
        key = Actions_KeyText("play.step");
        snprintf(label, sizeof label, key[0] ? "%s (%s)" : "%s", "Step", key);
        nk_layout_space_push(ctx, nk_rect(tools.x + 112, play_y, 88, BAR_H));
        if (nk_button_label(ctx, label)) Play_Step();
    } else {
        if (toggle(ctx, nk_rect(6, 6, 72, BAR_H), "Select", ed.tool == TOOL_SELECT)) Viewport_SetTool(TOOL_SELECT);
        if (toggle(ctx, nk_rect(82, 6, 72, BAR_H), "Terrain", ed.tool == TOOL_TERRAIN)) Viewport_SetTool(TOOL_TERRAIN);
        if (toggle(ctx, nk_rect(158, 6, 72, BAR_H), "Tiles", ed.tool == TOOL_TILES)) Viewport_SetTool(TOOL_TILES);
        if (ed.tool == TOOL_SELECT) {
            static const char *names[] = { "Move", "Rotate", "Scale" };
            static const char *ids[] = { "gizmo.move", "gizmo.rotate", "gizmo.scale" };
            for (int i = 0; i < 3; i++) {
                key = Actions_KeyText(ids[i]);
                snprintf(label, sizeof label, key[0] ? "%s (%s)" : "%s", names[i], key);
                if (toggle(ctx, nk_rect(244 + i * 100.0f, 6, 96, BAR_H), label, Gizmo_Mode() == (GizmoMode)i)) Gizmo_SetMode((GizmoMode)i);
            }
        }
    }
    nk_layout_space_end(ctx);

    // Where the mouse may act on the scene: over the view, not under a menu, not on a button
    const struct nk_input *in = &ctx->input;
    struct nk_rect play_abs = nk_rect(area.x + play.x, area.y + play.y, play.w, play.h);
    struct nk_rect tools_abs = nk_rect(area.x + tools.x, area.y + tools.y, tools.w, tools.h);
    bool free = !covered(ctx) && nk_input_is_mouse_hovering_rect(in, area) &&
                !nk_input_is_mouse_hovering_rect(in, play_abs) && !nk_input_is_mouse_hovering_rect(in, tools_abs);
    float dpi = NkShell_Scale();
    Viewport_SetArea((Rectangle){ area.x * dpi, area.y * dpi, area.w * dpi, area.h * dpi }, free);

    if (playing) {
        nk_stroke_rect(canvas, area, 0, 3, Play_IsPaused() ? nk_rgb(230, 190, 90) : nk_rgb(230, 80, 70));
        return;                                  // the game draws its own information
    }
    const struct nk_user_font *font = ctx->style.font;
    char info[160];
    Viewport_Status(info, sizeof info);
    text(canvas, font, area.x + 8, area.y + area.h - font->height - 14, info);
    if (Viewport_Hint()) text(canvas, font, area.x + 8, area.y + area.h - 2 * font->height - 24, Viewport_Hint());
}
