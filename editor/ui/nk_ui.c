// The UI workspace (nk_shell.h, NK_WORKSPACE_UI): the game's UI (engine/gui.h) on a preview
// of the screen, in the Viewport panel's place. Elements are scene entities: the Scene panel
// lists them and the Inspector edits them; here they are added, picked, moved and resized
// with the mouse, and anchored with Godot's presets. Each change is one undo step.
#include "ui/nk_panels.h"
#include "ui/nk_shell.h"
#include "app/editor.h"
#include "app/actions.h"
#include "undo/scene_cmd.h"
#include "engine/gui.h"
#include "engine/log.h"
#include "ui/nk_config.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define BAR_H   30
#define TOP     44          // target pixels above the preview (the toolbar)
#define MARGIN  24
#define HANDLE  5           // half a handle's size, nk units

// ---------- The preview ----------

static const struct { const char *name; int w, h; } sizes[] = {
    { "1280 x 720", 1280, 720 }, { "1920 x 1080", 1920, 1080 }, { "2560 x 1440", 2560, 1440 },
    { "1366 x 768", 1366, 768 }, { "1024 x 768", 1024, 768 }, { "800 x 600", 800, 600 },
    { "720 x 1280 (tall)", 720, 1280 }, { "Fill the view", 0, 0 },
};
#define SIZE_COUNT ((int)(sizeof sizes / sizeof sizes[0]))

static int       size_choice;
static float     user_zoom = 1;           // times the zoom that fits
static Vector2   pan;                     // target pixels
static bool      snap = true;
static float     snap_step = 8;           // canvas units
static Rectangle frame;                   // the preview screen, target pixels
static float     zoom = 1;                // target pixels per game pixel
static int       target_w, target_h;
static unsigned  drawn_frame;

static void game_size(int tw, int th, float *gw, float *gh) {
    if (sizes[size_choice].w) { *gw = (float)sizes[size_choice].w; *gh = (float)sizes[size_choice].h; return; }
    *gw = (float)tw;
    *gh = (float)(th - TOP > 16 ? th - TOP : 16);
}

static void compute_frame(int tw, int th) {
    target_w = tw; target_h = th;
    float gw, gh;
    game_size(tw, th, &gw, &gh);
    if (!sizes[size_choice].w) {                     // the whole view, one game pixel a pixel
        zoom = user_zoom;
        frame = (Rectangle){ pan.x, TOP + pan.y, gw * zoom, gh * zoom };
        return;
    }
    float aw = (float)tw - 2 * MARGIN, ah = (float)th - TOP - 2 * MARGIN;
    float fit = fminf(aw / gw, ah / gh);
    if (fit <= 0.01f) fit = 0.01f;
    zoom = fit * user_zoom;
    frame = (Rectangle){ ((float)tw - gw * zoom) * 0.5f + pan.x, TOP + MARGIN + (ah - gh * zoom) * 0.5f + pan.y, gw * zoom, gh * zoom };
}

void NkUi_Render(int w, int h) {
    Render_Clear((Color){ 30, 32, 38, 255 });
    compute_frame(w, h);
    if (!ed.world) return;
    DrawRectangleRec(frame, (Color){ 62, 70, 84, 255 });          // the screen
    float gw, gh;
    game_size(w, h, &gw, &gh);
    // The grid it snaps to, on the default canvas
    float cs = zoom * fminf(gw / 1280.0f, gh / 720.0f), step = snap_step * cs;
    if (snap && step >= 6) {
        Color line = { 255, 255, 255, 10 };
        for (float x = frame.x; x < frame.x + frame.width; x += step) DrawRectangle((int)x, (int)frame.y, 1, (int)frame.height, line);
        for (float y = frame.y; y < frame.y + frame.height; y += step) DrawRectangle((int)frame.x, (int)y, (int)frame.width, 1, line);
    }
    Gui_SetRoot(ed.project.root);
    Gui_DrawAt(ed.world, frame, zoom);
    DrawRectangleLinesEx((Rectangle){ frame.x - 1, frame.y - 1, frame.width + 2, frame.height + 2 }, 1, (Color){ 130, 140, 160, 255 });
}

// ---------- Changes ----------

static ComponentId control_id(void) { return World_FindComponent(ed.world, "Control"); }
static CControl *control_of(Entity e) {
    ComponentId id = control_id();
    return e && id != COMPONENT_NONE ? World_GetRaw(ed.world, e, id) : NULL;
}
static bool is_canvas(Entity e) { return e && World_Has(ed.world, e, World_FindComponent(ed.world, "Canvas")); }

// One undo step: the Control before and after a change
static void record(Entity e, const CControl *before, const char *label) {
    CControl *c = control_of(e);
    if (!c || memcmp(before, c, sizeof *c) == 0) return;
    History_Begin(label);
    History_Values(e, control_id(), before, c, sizeof *c);
    History_End();
    Editor_MarkDirty();
}

// Where new elements go: the selected element or canvas, else the first canvas, else a new one
static Entity parent_for_new(bool *made_canvas) {
    *made_canvas = false;
    Entity s = Selection_Primary();
    if (s && (control_of(s) || is_canvas(s))) return s;
    ComponentId cv = World_FindComponent(ed.world, "Canvas");
    if (cv != COMPONENT_NONE)
        for (Query q = World_Query(ed.world, &cv, 1); Query_Next(&q);) return q.entity;
    *made_canvas = true;
    return ENTITY_NULL;
}

void NkUi_Add(int kind) {                     // a GuiKind, or -1 for a Canvas
    if (!ed.world || Play_IsPlaying()) return;
    char label[48];
    snprintf(label, sizeof label, "Add %s", kind < 0 ? "Canvas" : Gui_KindName((GuiKind)kind));
    History_Begin(label);
    Entity e;
    if (kind < 0) {
        e = Gui_CreateCanvas(ed.world, "UI", ENTITY_NULL);
        if (e) SceneCmd_Created(&ed.world, e);
    } else {
        bool make_canvas;
        Entity parent = parent_for_new(&make_canvas);
        if (make_canvas) {
            parent = Gui_CreateCanvas(ed.world, "UI", ENTITY_NULL);
            if (parent) SceneCmd_Created(&ed.world, parent);
        }
        e = Gui_Create(ed.world, (GuiKind)kind, NULL, parent);
        if (e) SceneCmd_Created(&ed.world, e);
    }
    if (e) Selection_Set(e);
    History_End();
    Editor_MarkDirty();
    if (!e) Log_Warning("UI: the scene is full");
}

static void apply_preset(Entity e, GuiPreset p) {
    CControl *c = control_of(e);
    if (!c || Gui_InContainer(ed.world, e)) return;
    CControl before = *c;
    Gui_SetPreset(c, p, Gui_ParentRect(ed.world, e), 0);
    record(e, &before, "Anchor preset");
}

static void nudge(float dx, float dy) {
    Entity e = Selection_Primary();
    CControl *c = control_of(e);
    if (!c || Gui_InContainer(ed.world, e) || Play_IsPlaying()) return;
    CControl before = *c;
    c->offset_left += dx; c->offset_right += dx;
    c->offset_top += dy; c->offset_bottom += dy;
    record(e, &before, "Nudge UI element");
}
void NkUi_NudgeLeft(void)  { nudge(-1, 0); }
void NkUi_NudgeRight(void) { nudge(1, 0); }
void NkUi_NudgeUp(void)    { nudge(0, -1); }
void NkUi_NudgeDown(void)  { nudge(0, 1); }
void NkUi_NudgeLeftFar(void)  { nudge(-10, 0); }
void NkUi_NudgeRightFar(void) { nudge(10, 0); }
void NkUi_NudgeUpFar(void)    { nudge(0, -10); }
void NkUi_NudgeDownFar(void)  { nudge(0, 10); }

// ---------- Mouse ----------

static bool     hovered_view;
static unsigned hovered_frame;
bool NkUi_Hovered(void) { return hovered_view && hovered_frame + 1 >= NkShell_FrameNumber() && NkShell_Workspace() == NK_WORKSPACE_UI; }

typedef enum { DRAG_NONE, DRAG_MOVE, DRAG_RESIZE, DRAG_PAN } DragKind;
static DragKind  drag;
static int       drag_handle;                 // 0..7: TL, T, TR, R, BR, B, BL, L
static Entity    drag_entity;
static CControl  drag_before;
static Vector2   drag_start;                  // target pixels
static bool      drag_moved;

// The 8 handles around r (target pixels), in nk units from the area's corner
static Vector2 handle_at(Rectangle r, int i) {
    float xs[3] = { r.x, r.x + r.width * 0.5f, r.x + r.width }, ys[3] = { r.y, r.y + r.height * 0.5f, r.y + r.height };
    static const int hx[8] = { 0, 1, 2, 2, 2, 1, 0, 0 }, hy[8] = { 0, 0, 0, 1, 2, 2, 2, 1 };
    return (Vector2){ xs[hx[i]], ys[hy[i]] };
}

static float snapped(float v) { return snap && snap_step > 0 ? roundf(v / snap_step) * snap_step : v; }

static void drag_update(Vector2 m) {
    CControl *c = control_of(drag_entity);
    if (!c) { drag = DRAG_NONE; return; }
    float s = Gui_Scale(ed.world, drag_entity);
    if (s <= 0) return;
    Vector2 d = { (m.x - drag_start.x) / s, (m.y - drag_start.y) / s };
    if (!drag_moved && fabsf(m.x - drag_start.x) + fabsf(m.y - drag_start.y) < 3) return;
    drag_moved = true;
    Rectangle parent = Gui_ParentRect(ed.world, drag_entity);
    Rectangle r0 = Gui_AnchoredRect(&drag_before, parent);
    float l = r0.x, t = r0.y, r = r0.x + r0.width, b = r0.y + r0.height;
    if (drag == DRAG_MOVE) {
        float nl = snapped(l + d.x), nt = snapped(t + d.y);
        r += nl - l; b += nt - t; l = nl; t = nt;
    } else {
        int h = drag_handle;
        if (h == 0 || h == 6 || h == 7) l = fminf(snapped(l + d.x), r - 1);
        if (h == 2 || h == 3 || h == 4) r = fmaxf(snapped(r + d.x), l + 1);
        if (h == 0 || h == 1 || h == 2) t = fminf(snapped(t + d.y), b - 1);
        if (h == 4 || h == 5 || h == 6) b = fmaxf(snapped(b + d.y), t + 1);
    }
    *c = drag_before;
    Gui_SetRect(c, (Rectangle){ l, t, r - l, b - t }, parent);
}

static void drag_end(bool keep) {
    CControl *c = control_of(drag_entity);
    if (c && !keep) *c = drag_before;
    if (c && keep && drag_moved) record(drag_entity, &drag_before, drag == DRAG_MOVE ? "Move UI element" : "Resize UI element");
    drag = DRAG_NONE;
    drag_entity = ENTITY_NULL;
}

static void zoom_at(Vector2 m, float factor) {
    float before = zoom;
    Vector2 game = { (m.x - frame.x) / before, (m.y - frame.y) / before };
    user_zoom = fminf(fmaxf(user_zoom * factor, 0.1f), 16.0f);
    compute_frame(target_w, target_h);
    pan.x += m.x - (frame.x + game.x * zoom);
    pan.y += m.y - (frame.y + game.y * zoom);
    compute_frame(target_w, target_h);
}

static void mouse(Rectangle area_px, bool free) {
    Vector2 wm = GetMousePosition();
    Vector2 m = { wm.x - area_px.x, wm.y - area_px.y };            // target pixels
    if (drag == DRAG_PAN) {
        Vector2 d = GetMouseDelta();
        pan.x += d.x; pan.y += d.y;
        if (!IsMouseButtonDown(MOUSE_BUTTON_MIDDLE)) drag = DRAG_NONE;
        return;
    }
    if (drag) {
        if (IsKeyPressed(KEY_ESCAPE)) { drag_end(false); return; }
        drag_update(m);
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) drag_end(true);
        return;
    }
    if (!free || Play_IsPlaying()) return;
    float wheel = GetMouseWheelMove();
    if (wheel != 0) zoom_at(m, powf(1.15f, wheel));
    if (IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE)) { drag = DRAG_PAN; return; }
    if (!IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) return;

    Entity sel = Selection_Primary();
    float dpi = NkShell_Scale(), hs = (HANDLE + 2) * dpi;
    CControl *sc = control_of(sel);
    if (sc && !Gui_InContainer(ed.world, sel)) {                     // a handle of the selected one
        Rectangle r = Gui_ScreenRect(ed.world, sel);
        for (int i = 0; r.width > 0 && i < 8; i++) {
            Vector2 h = handle_at(r, i);
            if (fabsf(m.x - h.x) <= hs && fabsf(m.y - h.y) <= hs) {
                drag = DRAG_RESIZE; drag_handle = i; drag_entity = sel; drag_before = *sc;
                drag_start = m; drag_moved = false;
                return;
            }
        }
    }
    Entity hit = Gui_Pick(ed.world, m);
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    if (!hit) { if (!ctrl) Selection_Clear(); return; }
    // Clicking the selected one's area again keeps it (to drag it even under a child)
    Rectangle sr = sel ? Gui_ScreenRect(ed.world, sel) : (Rectangle){ 0 };
    if (sel && sel != hit && CheckCollisionPointRec(m, sr) && Scene_IsAncestor(ed.world, sel, hit) && !ctrl) hit = sel;
    if (ctrl) { Selection_Toggle(hit); return; }
    Selection_Set(hit);
    CControl *c = control_of(hit);
    if (c && !Gui_InContainer(ed.world, hit)) {
        drag = DRAG_MOVE; drag_entity = hit; drag_before = *c; drag_start = m; drag_moved = false;
    }
}

// ---------- The panel ----------

static void outline(struct nk_command_buffer *cv, struct nk_rect r, float thick, struct nk_color c) {
    nk_stroke_rect(cv, r, 0, thick, c);
}

static struct nk_rect to_nk(struct nk_rect area, Rectangle r, float dpi) {
    return nk_rect(area.x + r.x / dpi, area.y + r.y / dpi, r.width / dpi, r.height / dpi);
}

static void label_at(struct nk_command_buffer *cv, const struct nk_user_font *font, float x, float y, const char *s, struct nk_color bg) {
    float w = font->width(font->userdata, font->height, s, (int)strlen(s));
    struct nk_rect r = nk_rect(x, y, w + 8, font->height + 4);
    nk_fill_rect(cv, r, 3, bg);
    nk_draw_text(cv, nk_rect(r.x + 4, r.y + 2, w, font->height), s, (int)strlen(s), font, nk_rgba(0, 0, 0, 0), nk_rgb(240, 242, 246));
}

static void anchor_pin(struct nk_command_buffer *cv, float x, float y, float sx, float sy, struct nk_color c) {
    // A small triangle pointing away from the element (sx, sy: -1 left/up, 1 right/down)
    float k = 7;
    nk_fill_triangle(cv, x, y, x + sx * k, y, x, y + sy * k, c);
}

static void overlay(struct nk_context *ctx, struct nk_rect area, float dpi) {
    struct nk_command_buffer *cv = nk_window_get_canvas(ctx);
    const struct nk_user_font *font = ctx->style.font;
    char text[96];
    snprintf(text, sizeof text, "%s   %d%%", sizes[size_choice].name, (int)lroundf(zoom * 100));
    Rectangle fr = frame;
    struct nk_rect f = to_nk(area, fr, dpi);
    label_at(cv, font, f.x, f.y - font->height - 8, text, nk_rgba(20, 24, 30, 170));

    // Faint outlines of every element, so empty ones (containers, plain Controls) can be found
    ComponentId cid = control_id();
    if (cid != COMPONENT_NONE)
        for (Query q = World_Query(ed.world, &cid, 1); Query_Next(&q);) {
            Rectangle r = Gui_ScreenRect(ed.world, q.entity);
            if (r.width > 0 || r.height > 0) outline(cv, to_nk(area, r, dpi), 1, nk_rgba(255, 255, 255, 28));
        }
    Vector2 wm = GetMousePosition();
    Rectangle apx;
    Viewport_ScreenRect(&apx);
    Entity hover = drag ? ENTITY_NULL : NkUi_Hovered() ? Gui_Pick(ed.world, (Vector2){ wm.x - apx.x, wm.y - apx.y }) : ENTITY_NULL;
    if (hover && !Selection_Has(hover)) outline(cv, to_nk(area, Gui_ScreenRect(ed.world, hover), dpi), 1, nk_rgba(255, 255, 255, 140));

    for (int i = 0; i < Selection_Count(); i++) {
        Entity e = Selection_Get(i);
        CControl *c = control_of(e);
        if (!c) continue;
        Rectangle sr = Gui_ScreenRect(ed.world, e);
        if (sr.width <= 0 && sr.height <= 0) continue;
        struct nk_rect r = to_nk(area, sr, dpi);
        bool primary = e == Selection_Primary();
        outline(cv, r, 2, primary ? nk_rgb(250, 170, 60) : nk_rgb(250, 210, 120));
        if (!primary) continue;
        bool placed = Gui_InContainer(ed.world, e);
        if (!placed) {
            // Its parent's rectangle and the anchors on it
            float s = Gui_Scale(ed.world, e);
            Rectangle pr = Gui_ParentRect(ed.world, e);
            Vector2 origin = { sr.x - c->rect.x * s, sr.y - c->rect.y * s };
            Rectangle ps = { origin.x + pr.x * s, origin.y + pr.y * s, pr.width * s, pr.height * s };
            struct nk_rect pn = to_nk(area, ps, dpi);
            outline(cv, pn, 1, nk_rgba(90, 160, 255, 110));
            struct nk_color green = nk_rgb(110, 210, 120);
            float al = pn.x + c->anchor_left * pn.w, ar = pn.x + c->anchor_right * pn.w;
            float at = pn.y + c->anchor_top * pn.h, ab = pn.y + c->anchor_bottom * pn.h;
            anchor_pin(cv, al, at, -1, -1, green);
            anchor_pin(cv, ar, at, 1, -1, green);
            anchor_pin(cv, ar, ab, 1, 1, green);
            anchor_pin(cv, al, ab, -1, 1, green);
            for (int h = 0; h < 8; h++) {
                Vector2 p = handle_at(sr, h);
                struct nk_rect hr = nk_rect(area.x + p.x / dpi - HANDLE, area.y + p.y / dpi - HANDLE, 2 * HANDLE, 2 * HANDLE);
                nk_fill_rect(cv, hr, 1, nk_rgb(245, 245, 245));
                nk_stroke_rect(cv, hr, 1, 1, nk_rgb(200, 120, 30));
            }
        }
        snprintf(text, sizeof text, "%s  %.0f x %.0f%s", Scene_Name(ed.world, e), c->rect.width, c->rect.height,
                 placed ? "  (placed by its Container)" : "");
        label_at(cv, font, r.x, r.y + r.h + 6, text, nk_rgba(120, 70, 20, 200));
    }
}

static const char *size_names[SIZE_COUNT];     // for nk_combo

static const char *const add_names[] = {
    "Canvas", "Control", "Panel", "Label", "Image", "Button", "TextBox", "CheckBox", "Slider", "ProgressBar",
    "Column (container)", "Row (container)", "Grid (container)", "Center (container)", "Margin (container)",
};

static void toolbar(struct nk_context *ctx, struct nk_rect area) {
    nk_layout_space_begin(ctx, NK_STATIC, BAR_H + 6, 10);
    float x = 6;
    nk_layout_space_push(ctx, nk_rect(x, 6, 96, BAR_H));
    if (nk_combo_begin_label(ctx, "Add", NkDropSize(ctx, 220, 440))) {
        nk_layout_row_dynamic(ctx, 24, 1);
        for (int i = 0; i < (int)(sizeof add_names / sizeof add_names[0]); i++)
            if (nk_combo_item_label(ctx, add_names[i], NK_TEXT_LEFT)) NkUi_Add(i - 1);
        nk_combo_end(ctx);
    }
    x += 100;
    Entity sel = Selection_Primary();
    bool can_anchor = control_of(sel) && !Gui_InContainer(ed.world, sel);
    nk_layout_space_push(ctx, nk_rect(x, 6, 130, BAR_H));
    if (!can_anchor) nk_widget_disable_begin(ctx);
    if (nk_combo_begin_label(ctx, "Anchors", NkDropSize(ctx, 240, 440))) {
        nk_layout_row_dynamic(ctx, 24, 1);
        for (int p = 0; p < GUI_PRESET_COUNT; p++)
            if (nk_combo_item_label(ctx, Gui_PresetName((GuiPreset)p), NK_TEXT_LEFT)) apply_preset(sel, (GuiPreset)p);
        nk_combo_end(ctx);
    }
    if (!can_anchor) nk_widget_disable_end(ctx);
    x += 134;
    nk_layout_space_push(ctx, nk_rect(x, 6, 170, BAR_H));
    int choice = nk_combo(ctx, size_names, SIZE_COUNT, size_choice, 24, NkDropSize(ctx, 200, 260));
    if (choice != size_choice) { size_choice = choice; user_zoom = 1; pan = (Vector2){ 0 }; }
    x += 174;
    nk_layout_space_push(ctx, nk_rect(x, 6, 60, BAR_H));
    if (nk_button_label(ctx, "Fit")) { user_zoom = 1; pan = (Vector2){ 0 }; }
    x += 64;
    nk_layout_space_push(ctx, nk_rect(x, 6, 70, BAR_H));
    nk_bool on = snap;
    if (nk_checkbox_label(ctx, "Snap", &on)) snap = on;
    x += 74;
    if (area.w > x + 120) {
        nk_layout_space_push(ctx, nk_rect(x, 6, 110, BAR_H));
        nk_property_float(ctx, "#Grid:", 1, &snap_step, 128, 1, 0.5f);
    }
    nk_layout_space_end(ctx);
}

void NkUi_Panel(struct nk_context *ctx, struct nk_rect area, bool free) {
    drawn_frame = NkShell_FrameNumber();
    if (!size_names[0]) for (int i = 0; i < SIZE_COUNT; i++) size_names[i] = sizes[i].name;
    float dpi = NkShell_Scale();
    Rectangle area_px = { area.x * dpi, area.y * dpi, area.w * dpi, area.h * dpi };
    const struct nk_input *in = &ctx->input;
    struct nk_rect bar = nk_rect(area.x, area.y, area.w, BAR_H + 12);
    bool over_bar = nk_input_is_mouse_hovering_rect(in, bar);
    // A popup of this window (the toolbar's menus) over the view takes the mouse too
    const struct nk_window *win = ctx->current;
    bool popup = win->popup.active && win->popup.win && nk_input_is_mouse_hovering_rect(in, win->popup.win->bounds);
    hovered_view = free && !popup && nk_input_is_mouse_hovering_rect(in, area) && !over_bar;
    if (hovered_view) hovered_frame = NkShell_FrameNumber();
    if (!ed.world) return;

    // Lay out again for the size the view has now, so the mouse and the overlay agree
    compute_frame((int)area_px.width, (int)area_px.height);
    Gui_LayoutAt(ed.world, frame, zoom);
    mouse(area_px, hovered_view || drag);
    overlay(ctx, area, dpi);

    toolbar(ctx, area);
    const struct nk_user_font *font = ctx->style.font;
    const char *hint = Play_IsPlaying() ? "Playing: the game shows its UI in the 3D view"
        : "Click: select   Drag: move   Handles: resize   Arrows: nudge (Shift: 10)   Wheel: zoom   Middle drag: pan";
    label_at(nk_window_get_canvas(ctx), font, area.x + 8, area.y + area.h - font->height - 12, hint, nk_rgba(20, 24, 30, 160));
}
