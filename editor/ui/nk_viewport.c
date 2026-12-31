// The Viewport panel. The camera, picking, handles and brushes are viewport.c's; this file shows what Viewport_Render drew and puts the tool buttons over it.
#include "ui/nk_panels.h"
#include "ui/nk_palette.h"
#include "viewport/tile_paint.h"
#include "ui/nk_shell.h"
#include "app/editor.h"
#include "app/actions.h"
#include "app/prefs.h"
#include "addons/addons.h"
#include <stdio.h>
#include "ui/nk_config.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_nuklear.h"
#include <stdio.h>
#include <string.h>

#define BAR_H 26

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

// Tool buttons float over the 3D view: a soft dark pill, the chosen one tinted with the accent
static void tool_style(struct nk_context *ctx, struct nk_style_selectable *keep) {
    const EdPal *p = Pal();
    *keep = ctx->style.selectable;
    struct nk_style_selectable *st = &ctx->style.selectable;
    st->normal = nk_style_item_color(Pal_Alpha(p->crust, 175));
    st->hover = nk_style_item_color(Pal_Alpha(p->surface0, 225));
    st->pressed = st->hover;
    st->normal_active = st->hover_active = st->pressed_active =
        nk_style_item_color(Pal_Alpha(nk_rgb((p->accent.r + p->crust.r * 3) / 4, (p->accent.g + p->crust.g * 3) / 4, (p->accent.b + p->crust.b * 3) / 4), 235));
    st->text_normal = p->subtext; st->text_hover = p->text;
    st->rounding = 5;
}

static bool toggle(struct nk_context *ctx, struct nk_rect r, const char *label, bool on) {
    nk_layout_space_push(ctx, r);
    struct nk_style_selectable keep;
    tool_style(ctx, &keep);
    bool hit = nk_select_label(ctx, label, NK_TEXT_CENTERED, on) && !on;
    ctx->style.selectable = keep;
    return hit;
}

// A button that stays down while on: returns the new state
static bool check_button(struct nk_context *ctx, struct nk_rect r, const char *label, bool on) {
    nk_layout_space_push(ctx, r);
    struct nk_style_selectable keep;
    tool_style(ctx, &keep);
    bool now = nk_select_label(ctx, label, NK_TEXT_CENTERED, on);
    ctx->style.selectable = keep;
    return now;
}

// One of a few step sizes in a dropdown (the pref may hold any other value: it is shown as is)
static void step_combo(struct nk_context *ctx, struct nk_rect r, const char *what, const char *unit,
                       const float *presets, int n, float *value) {
    nk_layout_space_push(ctx, r);
    char label[48];
    snprintf(label, sizeof label, "%s %g%s", what, *value, unit);
    const EdPal *pl = Pal();                       // the same floating pill as the buttons beside it
    struct nk_style_combo keep = ctx->style.combo;
    ctx->style.combo.normal = nk_style_item_color(Pal_Alpha(pl->crust, 175));
    ctx->style.combo.hover = nk_style_item_color(Pal_Alpha(pl->surface0, 225));
    ctx->style.combo.active = ctx->style.combo.hover;
    ctx->style.combo.label_normal = pl->subtext; ctx->style.combo.label_hover = pl->text; ctx->style.combo.label_active = pl->text;
    ctx->style.combo.rounding = 5;
    ctx->style.combo.button.normal = ctx->style.combo.button.hover = ctx->style.combo.button.active =
        nk_style_item_color(nk_rgba(0, 0, 0, 0));
    bool open = nk_combo_begin_label(ctx, label, NkDropSize(ctx, r.w + 20, 24.0f * n + 8));
    ctx->style.combo = keep;
    if (open) {
        nk_layout_row_dynamic(ctx, 22, 1);
        for (int i = 0; i < n; i++) {
            char item[24];
            snprintf(item, sizeof item, "%g%s", presets[i], unit);
            if (nk_combo_item_label(ctx, item, NK_TEXT_LEFT)) *value = presets[i];
        }
        nk_combo_end(ctx);
    }
}

// The snapping row under the tools (gizmo.c): the toggle, the three steps, the move's grid
static void snap_row(struct nk_context *ctx, float y) {
    static const float move_steps[] = { 0.1f, 0.25f, 0.5f, 1, 2, 4, 8 };
    static const float rot_steps[] = { 1, 5, 10, 15, 30, 45, 90 };
    static const float scale_steps[] = { 0.01f, 0.05f, 0.1f, 0.25f, 0.5f };
    EditorPrefs *p = Prefs();
    char label[48];
    const char *key = Actions_KeyText("gizmo.snap");
    snprintf(label, sizeof label, key[0] ? "Snap (%s)" : "Snap", key);
    p->snap_on = check_button(ctx, nk_rect(6, y, 84, BAR_H), label, p->snap_on);
    step_combo(ctx, nk_rect(94, y, 104, BAR_H), "Move", " m", move_steps, 7, &p->snap_move);
    step_combo(ctx, nk_rect(202, y, 104, BAR_H), "Turn", "\xC2\xB0", rot_steps, 7, &p->snap_rotate);
    step_combo(ctx, nk_rect(310, y, 108, BAR_H), "Scale", "", scale_steps, 5, &p->snap_scale);
    p->snap_world_grid = check_button(ctx, nk_rect(422, y, 100, BAR_H), "World grid", p->snap_world_grid);
}

static void text(struct nk_command_buffer *canvas, const struct nk_user_font *font, float x, float y, const char *s) {
    float w = font->width(font->userdata, font->height, s, (int)strlen(s));
    struct nk_rect r = nk_rect(x, y, w + 8, font->height + 6);
    nk_fill_rect(canvas, r, 3, Pal_Alpha(Pal()->crust, 150));
    nk_draw_text(canvas, nk_rect(r.x + 4, r.y + 3, w, font->height), s, (int)strlen(s), font, nk_rgba(0, 0, 0, 0), Pal()->text);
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
    int rows = (sel ? 8 : 4) + 19 + Addons_MenuCount("Create");
    float row_h = 24, sw = sapp_widthf() / NkShell_Scale(), sh = sapp_heightf() / NkShell_Scale();
    int columns = (float)rows * (row_h + ctx->style.window.spacing.y) + 12 > sh ? 2 : 1;          // a low window: side by side, or its top would be cut off
    float w = 220 * (float)columns, h = (float)((rows + columns - 1) / columns) * (row_h + ctx->style.window.spacing.y) + 12;
    struct nk_style_button flat = ctx->style.contextual_button;
    struct nk_style_button old = ctx->style.button;
    ctx->style.button = flat;
    ctx->style.button.text_alignment = NK_TEXT_LEFT;
    if (menu_pos.x + w > sw) menu_pos.x = sw - w;                 // inside the window
    if (menu_pos.y + h > sh) menu_pos.y = sh - h;
    if (nk_begin(ctx, "##viewport_menu", nk_rect(menu_pos.x, menu_pos.y, w, h), NK_WINDOW_BORDER | NK_WINDOW_NO_SCROLLBAR)) {
        menu_rect = nk_rect(menu_pos.x, menu_pos.y, w, h);
        nk_window_set_bounds(ctx, "##viewport_menu", menu_rect);
        nk_layout_row_dynamic(ctx, row_h, columns);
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
        if (item(ctx, "Create sprite here")) SceneEdit_CreateSprite("", menu_at);
        if (item(ctx, "Create tile map here")) TilePaint_NewMap(menu_at);
        if (item(ctx, "Create 2D camera here")) SceneEdit_CreateCamera2D(menu_at);
        if (item(ctx, "Create camera here")) SceneEdit_CreateCamera((Vector3){ menu_at.x, menu_at.y + 1.7f, menu_at.z });
        if (item(ctx, "Create point light here")) SceneEdit_CreateLight(1, (Vector3){ menu_at.x, menu_at.y + 2.5f, menu_at.z });
        if (item(ctx, "Create spot light here")) SceneEdit_CreateLight(2, (Vector3){ menu_at.x, menu_at.y + 4.0f, menu_at.z });
        if (item(ctx, "Create particles here")) SceneEdit_CreateParticles(false, (Vector3){ menu_at.x, menu_at.y + 1.0f, menu_at.z });
        if (item(ctx, "Create fog here")) SceneEdit_CreateParticles(true, (Vector3){ menu_at.x, menu_at.y + 2.0f, menu_at.z });
        if (item(ctx, "Create spline here")) SceneEdit_CreateSpline(0, menu_at);
        if (item(ctx, "Create wall along a curve here")) SceneEdit_CreateSpline(1, menu_at);
        if (item(ctx, "Create road along a curve here")) SceneEdit_CreateSpline(2, menu_at);
        if (item(ctx, "Create pipe along a curve here")) SceneEdit_CreateSpline(3, menu_at);
        if (item(ctx, "Create decal here")) {
            Vector3 on, facing;
            Viewport_MenuSurface(&on, &facing);
            SceneEdit_CreateDecal(on, facing);
        }
        if (item(ctx, "Create reflection probe here")) SceneEdit_CreateReflectionProbe(menu_at);
        if (item(ctx, "Create baked light volume here")) SceneEdit_CreateLightVolume(menu_at);
        if (item(ctx, "Create mist volume here")) SceneEdit_CreateMistVolume(menu_at);
        if (item(ctx, "Create sky")) SceneEdit_CreateSky();
        if (item(ctx, "Create water here")) SceneEdit_CreateWater(menu_at);
        if (item(ctx, "Create post-processing")) SceneEdit_CreatePostFx();
        if (item(ctx, "Create effect area here")) SceneEdit_CreatePostFxArea(menu_at);
        if (item(ctx, "Create post effect")) SceneEdit_CreatePostEffect();
        Addons_MenuItems(ctx, "Create", item);                 // the add-ons' (addons.h)
        if (!sel && item(ctx, keyed("Frame terrain", "view.frame_terrain"))) Editor_FrameTerrain();
        if (!sel && item(ctx, "Terrain tool")) Viewport_SetTool(TOOL_TERRAIN);
        if (!sel && item(ctx, "Tile tool")) Viewport_SetTool(TOOL_TILES);
        if (!sel && item(ctx, "Voxel tool")) Viewport_SetTool(TOOL_VOXELS);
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
                                   : nk_rect(6, 6, ed.tool == TOOL_SELECT ? 586.0f : 230.0f, BAR_H);
    // Play sits at the right end, or under the tools when the view is too narrow for both
    bool below = !playing && tools.x + tools.w + 10 + 104 > area.w;
    struct nk_rect play = nk_rect(below ? 6 : area.w - 110, below ? 6.0f + BAR_H + 4 : play_y, 104, BAR_H);
    bool snap_bar = !playing && ed.tool == TOOL_SELECT;
    float snap_y = below ? 6.0f + 2 * (BAR_H + 4) : 6.0f + BAR_H + 4;
    nk_layout_space_begin(ctx, NK_STATIC, (snap_bar ? snap_y : play.y) + BAR_H + (snap_bar && TilePaint_CanStart() ? BAR_H + 4 : 0), 16);
    nk_layout_space_push(ctx, play);
    char label[48];
    const char *key = Actions_KeyText("play.toggle");             // labels show the current shortcuts
    snprintf(label, sizeof label, key[0] ? "%s (%s)" : "%s", playing || Play_InWindow() ? "Stop" : "Play", key);
    if (NkButtonTone(ctx, label, playing || Play_InWindow() ? Pal()->red : Pal()->green)) Play_Toggle();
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
        if (toggle(ctx, nk_rect(234, 6, 72, BAR_H), "Voxels", ed.tool == TOOL_VOXELS)) Viewport_SetTool(TOOL_VOXELS);
        if (ed.tool == TOOL_SELECT) {
            static const char *names[] = { "Move", "Rotate", "Scale" };
            static const char *ids[] = { "gizmo.move", "gizmo.rotate", "gizmo.scale" };
            for (int i = 0; i < 3; i++) {
                key = Actions_KeyText(ids[i]);
                snprintf(label, sizeof label, key[0] ? "%s (%s)" : "%s", names[i], key);
                if (toggle(ctx, nk_rect(320 + i * 100.0f, 6, 96, BAR_H), label, Gizmo_Mode() == (GizmoMode)i)) Gizmo_SetMode((GizmoMode)i);
            }
        }
    }
    if (snap_bar) snap_row(ctx, snap_y);
    bool paint_button = !playing && ed.tool == TOOL_SELECT && TilePaint_CanStart();
    if (paint_button) {                              // third row: under the snap settings
        bool on = check_button(ctx, nk_rect(6, snap_y + BAR_H + 4, 112, BAR_H), "Paint tiles", TilePaint_Active());
        if (on != TilePaint_Active()) { if (on) TilePaint_Start(); else TilePaint_Stop(); }
    }
    nk_layout_space_end(ctx);

    // Where the mouse may act on the scene: over the view, not under a menu, not on a button
    const struct nk_input *in = &ctx->input;
    struct nk_rect play_abs = nk_rect(area.x + play.x, area.y + play.y, play.w, play.h);
    struct nk_rect tools_abs = nk_rect(area.x + tools.x, area.y + tools.y, tools.w, snap_bar ? snap_y + BAR_H - tools.y : tools.h);
    if (snap_bar && tools.w < 530) tools_abs.w = 530;
    bool free = !covered(ctx) && nk_input_is_mouse_hovering_rect(in, area) &&
                !nk_input_is_mouse_hovering_rect(in, play_abs) && !nk_input_is_mouse_hovering_rect(in, tools_abs) &&
                !(paint_button && nk_input_is_mouse_hovering_rect(in, nk_rect(area.x + 6, area.y + snap_y + BAR_H + 4, 112, BAR_H)));
    float dpi = NkShell_Scale();
    Viewport_SetArea((Rectangle){ area.x * dpi, area.y * dpi, area.w * dpi, area.h * dpi }, free);

    if (playing) {
        nk_stroke_rect(canvas, area, 0, 3, Play_IsPaused() ? Pal()->yellow : Pal()->red);
        return;                                  // the game draws its own information
    }
    const struct nk_user_font *font = ctx->style.font;
    char info[160];
    Viewport_Status(info, sizeof info);
    text(canvas, font, area.x + 8, area.y + area.h - font->height - 14, info);
    if (Viewport_Hint()) text(canvas, font, area.x + 8, area.y + area.h - 2 * font->height - 24, Viewport_Hint());
}
