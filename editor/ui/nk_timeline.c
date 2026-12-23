// The Timeline panel: a .timeline file's tracks and keys (engine/timeline.h) along a time ruler.
// Drag the ruler to scrub: with Preview on the scene shows that moment, without changing the
// saved scene. Edits are undoable (script/timeline_edit.c) and saved with the project.
#include "ui/nk_panels.h"
#include "ui/nk_dock.h"
#include "ui/nk_shell.h"
#include "app/editor.h"
#include "assets/files.h"
#include "script/timeline_edit.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ui/nk_config.h"

#define HEAD_W  210
#define RULER_H 22
#define ROW_H   26
#define DETAIL_H 150

static const struct { const char *name; struct nk_color color; } kinds[TRACK_KIND_COUNT] = {
    { "Property", { 90, 160, 240, 255 } }, { "Event", { 240, 190, 70, 255 } }, { "Audio", { 120, 210, 130, 255 } },
    { "Animation", { 200, 120, 230, 255 } }, { "Camera cut", { 240, 120, 110, 255 } },
};

typedef enum { DRAG_NONE, DRAG_SCRUB, DRAG_KEY } Drag;
static Drag   drag;
static float  grab;                  // how far from its key's time the mouse took hold
static float  vscroll;               // rows scrolled off the top, in pixels
static double click_time;
static int    click_track = -2;
static float  click_x;
static int    field_id, last_field;  // which field is being typed or dragged: one undo step
static double last_field_time;

static float text_w(const struct nk_user_font *f, const char *s) { return f->width(f->userdata, f->height, s, (int)strlen(s)); }
static void text(struct nk_command_buffer *out, const struct nk_user_font *f, float x, float y, float w, const char *s, struct nk_color col) {
    char clipped[96];
    snprintf(clipped, sizeof clipped, "%s", s);
    size_t n = strlen(clipped);
    while (n > 1 && text_w(f, clipped) > w) clipped[--n] = 0;
    nk_draw_text(out, nk_rect(x, y, text_w(f, clipped) + 2, f->height + 2), clipped, (int)strlen(clipped), f, nk_rgba(0, 0, 0, 0), col);
}

static const char *track_label(const TimelineTrack *t, char *buf, size_t size) {
    if (t->name[0]) return t->name;
    if (t->kind == TRACK_PROPERTY) snprintf(buf, size, "%s %s", t->target[0] ? t->target : "self", t->field[0] ? t->field : "(choose a field)");
    else snprintf(buf, size, "%s", kinds[t->kind].name);
    return buf;
}

// Edits to a field join into one undo step while the same field keeps changing
static void changed(int id) {
    double now = GetTime();
    bool join = id == last_field && now - last_field_time < 1.0;
    last_field = id;
    last_field_time = now;
    TimelineEdit_Commit(join);
}

// ---------- The canvas ----------

static float time_x(const TimelineDoc *d, struct nk_rect area, float t) { return area.x + HEAD_W + (t - d->scroll) * d->scale; }
static float x_time(const TimelineDoc *d, struct nk_rect area, float x) { return d->scroll + (x - area.x - HEAD_W) / d->scale; }

static void key_shape(struct nk_command_buffer *out, int kind, float x, float y, struct nk_color fill, struct nk_color edge) {
    float r = 6;
    if (kind == TRACK_AUDIO) { nk_fill_rect(out, nk_rect(x - 5, y - 5, 10, 10), 1, fill); nk_stroke_rect(out, nk_rect(x - 5, y - 5, 10, 10), 1, 1.0f, edge); return; }
    if (kind == TRACK_EVENT) { nk_fill_circle(out, nk_rect(x - 5, y - 5, 10, 10), fill); nk_stroke_circle(out, nk_rect(x - 5, y - 5, 10, 10), 1.0f, edge); return; }
    if (kind == TRACK_CAMERA) { nk_fill_triangle(out, x - 6, y - 6, x - 6, y + 6, x + 6, y, fill); nk_stroke_triangle(out, x - 6, y - 6, x - 6, y + 6, x + 6, y, 1.0f, edge); return; }
    float pts[8] = { x, y - r, x + r, y, x, y + r, x - r, y };      // a diamond
    nk_fill_polygon(out, pts, 4, fill);
    nk_stroke_polygon(out, pts, 4, 1.0f, edge);
}

static float nice_step(float scale) {
    static const float steps[] = { 0.01f, 0.02f, 0.05f, 0.1f, 0.2f, 0.5f, 1, 2, 5, 10, 30, 60, 300 };
    for (size_t i = 0; i < sizeof steps / sizeof *steps; i++) if (steps[i] * scale >= 64) return steps[i];
    return 600;
}

static void canvas(struct nk_context *ctx, TimelineDoc *d, struct nk_rect area) {
    struct nk_command_buffer *out = nk_window_get_canvas(ctx);
    const struct nk_user_font *font = ctx->style.font;
    struct nk_input *in = &ctx->input;
    struct nk_vec2 m = in->mouse.pos;
    bool over = nk_input_is_mouse_hovering_rect(in, area) && nk_window_is_hovered(ctx);
    Timeline *tl = d->tl;
    float rows_h = area.h - RULER_H;
    float content = (float)tl->track_count * ROW_H;
    if (vscroll > content - rows_h) vscroll = content - rows_h;
    if (vscroll < 0) vscroll = 0;
    if (d->scale < 8) d->scale = 8;
    if (d->scale > 2000) d->scale = 2000;

    // view: ctrl+wheel zooms about the mouse, shift+wheel (or a sideways wheel) pans, the wheel scrolls the rows
    if (over && (in->mouse.scroll_delta.y != 0 || in->mouse.scroll_delta.x != 0)) {
        bool ctrl = nk_input_is_key_down(in, NK_KEY_CTRL), shift = nk_input_is_key_down(in, NK_KEY_SHIFT);
        if (ctrl) {
            float at = x_time(d, area, m.x);
            d->scale *= powf(1.15f, in->mouse.scroll_delta.y);
            if (d->scale < 8) d->scale = 8;
            if (d->scale > 2000) d->scale = 2000;
            d->scroll = at - (m.x - area.x - HEAD_W) / d->scale;
        } else if (shift || in->mouse.scroll_delta.x != 0) d->scroll -= (in->mouse.scroll_delta.x + (shift ? in->mouse.scroll_delta.y : 0)) * 40 / d->scale;
        else vscroll -= in->mouse.scroll_delta.y * 30;
        in->mouse.scroll_delta = nk_vec2(0, 0);
    }
    if (d->scroll < -1) d->scroll = -1;

    // --- drawing ---
    nk_fill_rect(out, area, 0, nk_rgb(33, 34, 38));
    nk_fill_rect(out, nk_rect(area.x, area.y, HEAD_W, area.h), 0, nk_rgb(40, 42, 47));
    float tx0 = area.x + HEAD_W;
    struct nk_rect lane = nk_rect(tx0, area.y + RULER_H, area.w - HEAD_W, rows_h);
    for (int i = 0; i < tl->track_count; i++) {
        float y = area.y + RULER_H + (float)i * ROW_H - vscroll;
        if (y + ROW_H < area.y + RULER_H || y > area.y + area.h) continue;
        bool sel = i == d->track;
        const TimelineTrack *t = &tl->tracks[i];
        struct nk_rect row = nk_rect(area.x, y, area.w, ROW_H);
        nk_fill_rect(out, row, 0, sel ? nk_rgb(52, 58, 72) : (i & 1) ? nk_rgb(36, 37, 41) : nk_rgb(33, 34, 38));
        nk_fill_rect(out, nk_rect(area.x + 4, y + 7, 4, ROW_H - 14), 1, t->muted ? nk_rgb(90, 90, 90) : kinds[t->kind].color);
        char buf[96];
        text(out, font, area.x + 14, y + (ROW_H - font->height) / 2, HEAD_W - 40, track_label(t, buf, sizeof buf), t->muted ? nk_rgb(120, 120, 120) : nk_rgb(215, 215, 220));
        struct nk_rect mute = nk_rect(area.x + HEAD_W - 20, y + 8, 10, 10);
        nk_fill_circle(out, mute, t->muted ? nk_rgb(60, 60, 60) : nk_rgb(120, 200, 130));
        nk_stroke_circle(out, mute, 1.0f, nk_rgb(25, 26, 29));
        nk_stroke_line(out, area.x, y + ROW_H, area.x + area.w, y + ROW_H, 1, nk_rgb(26, 27, 30));
    }
    // the part after the end of the timeline
    float end_x = time_x(d, area, tl->length);
    if (end_x < tx0 + lane.w) nk_fill_rect(out, nk_rect(end_x > tx0 ? end_x : tx0, area.y + RULER_H, tx0 + lane.w - (end_x > tx0 ? end_x : tx0), rows_h), 0, nk_rgba(0, 0, 0, 70));
    // ruler and grid
    nk_fill_rect(out, nk_rect(tx0, area.y, lane.w, RULER_H), 0, nk_rgb(45, 47, 53));
    float step = nice_step(d->scale);
    for (float t = floorf(d->scroll / step) * step; time_x(d, area, t) < tx0 + lane.w; t += step) {
        float x = time_x(d, area, t);
        if (x < tx0) continue;
        nk_stroke_line(out, x, area.y + 6, x, area.y + area.h, 1, nk_rgba(255, 255, 255, 28));
        char label[24];
        snprintf(label, sizeof label, "%g", (double)(roundf(t * 1000) / 1000));
        text(out, font, x + 3, area.y + 3, 50, label, nk_rgb(170, 172, 180));
        float half = x + step * d->scale / 2;
        if (half < tx0 + lane.w) nk_stroke_line(out, half, area.y + 14, half, area.y + RULER_H, 1, nk_rgba(255, 255, 255, 60));
    }
    // the tracks' keys
    for (int i = 0; i < tl->track_count; i++) {
        float y = area.y + RULER_H + (float)i * ROW_H - vscroll + ROW_H / 2.0f;
        if (y < area.y + RULER_H - 4 || y > area.y + area.h + 4) continue;
        const TimelineTrack *t = &tl->tracks[i];
        struct nk_color col = t->muted ? nk_rgb(100, 100, 100) : kinds[t->kind].color;
        if (t->kind == TRACK_PROPERTY && t->key_count > 1) {
            float a = time_x(d, area, t->keys[0].time), b = time_x(d, area, t->keys[t->key_count - 1].time);
            if (a < tx0) a = tx0;
            if (b > tx0 + lane.w) b = tx0 + lane.w;
            if (b > a) nk_fill_rect(out, nk_rect(a, y - 2, b - a, 4), 1, nk_rgba(col.r, col.g, col.b, 70));
        }
        for (int k = 0; k < t->key_count; k++) {
            float x = time_x(d, area, t->keys[k].time);
            if (x < tx0 - 8 || x > tx0 + lane.w + 8) continue;
            bool sel = i == d->track && k == d->key;
            key_shape(out, t->kind, x, y, sel ? nk_rgb(255, 235, 140) : col, nk_rgb(20, 21, 24));
            if (t->kind != TRACK_PROPERTY && t->keys[k].text[0] && x + 10 < tx0 + lane.w)
                text(out, font, x + 9, y - font->height / 2.0f, 90, t->keys[k].text, nk_rgba(220, 220, 225, 170));
        }
    }
    // the playhead
    float px = time_x(d, area, d->time);
    if (px >= tx0 && px <= tx0 + lane.w) {
        nk_stroke_line(out, px, area.y, px, area.y + area.h, 2, nk_rgb(235, 80, 70));
        nk_fill_triangle(out, px - 6, area.y, px + 6, area.y, px, area.y + 10, nk_rgb(235, 80, 70));
    }
    nk_stroke_rect(out, area, 0, 1, nk_rgb(25, 26, 29));

    // --- input ---
    const struct nk_mouse_button *left = &in->mouse.buttons[NK_BUTTON_LEFT];
    bool pressed = over && left->clicked && left->down && NK_INBOX(left->clicked_pos.x, left->clicked_pos.y, area.x, area.y, area.w, area.h);
    bool down = nk_input_is_mouse_down(in, NK_BUTTON_LEFT);
    if (pressed) {
        float mx = left->clicked_pos.x, my = left->clicked_pos.y;
        bool in_lane = mx >= tx0;
        int hit_track = -1, hit_key = -1;
        if (my >= area.y + RULER_H) {
            int row = (int)floorf((my - area.y - RULER_H + vscroll) / ROW_H);
            if (row >= 0 && row < tl->track_count) hit_track = row;
        }
        if (my < area.y + RULER_H && in_lane) {                                  // the ruler: scrub
            drag = DRAG_SCRUB;
        } else if (hit_track >= 0 && !in_lane) {                                 // a track's name
            if (mx > area.x + HEAD_W - 26) { tl->tracks[hit_track].muted = !tl->tracks[hit_track].muted; field_id = 0; TimelineEdit_Commit(false); }
            d->track = hit_track;
            d->key = -1;
        } else if (hit_track >= 0) {
            const TimelineTrack *t = &tl->tracks[hit_track];
            for (int k = t->key_count - 1; k >= 0 && hit_key < 0; k--)
                if (fabsf(time_x(d, area, t->keys[k].time) - mx) <= 8) hit_key = k;
            d->track = hit_track;
            if (hit_key >= 0) {
                d->key = hit_key;
                drag = DRAG_KEY;
                grab = t->keys[hit_key].time - x_time(d, area, mx);
            } else {
                double now = GetTime();
                bool twice = click_track == hit_track && now - click_time < 0.4 && fabsf(click_x - mx) < 5;
                click_track = hit_track; click_time = now; click_x = mx;
                d->key = -1;
                if (twice) {                                                    // a double click adds a key there
                    d->time = fmaxf(0, roundf(x_time(d, area, mx) * 100) / 100);
                    TimelineEdit_AddKeyAtPlayhead();
                    click_track = -2;
                } else drag = DRAG_SCRUB;
            }
        }
    }
    if (drag == DRAG_SCRUB && down) {
        float t = x_time(d, area, m.x);
        d->time = fminf(fmaxf(roundf(t * 100) / 100, 0), tl->length);
        d->playing = false;
    } else if (drag == DRAG_KEY && down && d->track >= 0 && d->key >= 0) {
        TimelineTrack *t = &tl->tracks[d->track];
        float moved = fmaxf(0, roundf((x_time(d, area, m.x) + grab) * 100) / 100);
        if (moved != t->keys[d->key].time) {
            TimelineKey k = t->keys[d->key];
            k.time = moved;
            Timeline_RemoveKey(t, d->key);
            d->key = Timeline_AddKey(t, k);
            if (moved > tl->length) tl->length = ceilf(moved);
            field_id = 1000000;                                                  // one drag, one step
            changed(field_id);
        }
    }
    if (!down) drag = DRAG_NONE;
    bool typing = NkShell_TextEditing();
    if (over && !typing) {
        if (nk_input_is_key_pressed(in, NK_KEY_DEL) || nk_input_is_key_pressed(in, NK_KEY_BACKSPACE)) TimelineEdit_DeleteKey();
        if (nk_input_is_key_pressed(in, NK_KEY_LEFT)) { d->time = fmaxf(0, d->time - 0.05f); d->playing = false; }
        if (nk_input_is_key_pressed(in, NK_KEY_RIGHT)) { d->time = fminf(tl->length, d->time + 0.05f); d->playing = false; }
    }
}

// ---------- The toolbar and the details ----------

static void add_menu(struct nk_context *ctx, TimelineDoc *d) {
    if (!nk_combo_begin_label(ctx, "Add track", NkDropSize(ctx, 230, 260))) return;
    nk_layout_row_dynamic(ctx, 24, 1);
    Entity sel = Selection_Primary();
    const CName *name = sel && ed.world ? World_GetRaw(ed.world, sel, World_FindComponent(ed.world, "Name")) : NULL;
    const char *target = name ? name->text : "";
    if (name) {
        char label[96];
        snprintf(label, sizeof label, "Move %s", target);
        if (nk_combo_item_label(ctx, label, NK_TEXT_LEFT)) TimelineEdit_AddProperty(target, "Transform", "position");
        snprintf(label, sizeof label, "Rotate %s", target);
        if (nk_combo_item_label(ctx, label, NK_TEXT_LEFT)) TimelineEdit_AddProperty(target, "Transform", "rotation");
        snprintf(label, sizeof label, "Scale %s", target);
        if (nk_combo_item_label(ctx, label, NK_TEXT_LEFT)) TimelineEdit_AddProperty(target, "Transform", "scale");
    }
    if (nk_combo_item_label(ctx, "Property (choose below)", NK_TEXT_LEFT)) TimelineEdit_AddProperty(target, "Transform", "position");
    for (int k = TRACK_EVENT; k < TRACK_KIND_COUNT; k++) {
        if (!nk_combo_item_label(ctx, kinds[k].name, NK_TEXT_LEFT) || d->tl->track_count >= TIMELINE_TRACKS) continue;
        TimelineTrack *t = &d->tl->tracks[d->tl->track_count];
        memset(t, 0, sizeof *t);
        t->kind = k;
        d->track = d->tl->track_count++;
        d->key = -1;
        TimelineEdit_Commit(false);
    }
    nk_combo_end(ctx);
}

static bool text_field(struct nk_context *ctx, char *text_, int size, int id) {
    char before[128];
    snprintf(before, sizeof before, "%s", text_);
    nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, text_, size, nk_filter_default);
    if (strcmp(before, text_) == 0) return false;
    changed(id);
    return true;
}

static bool animatable(const FieldInfo *f) { return Timeline_FieldWidth(f) > 0 && !(f->flags & (FIELD_HIDDEN | FIELD_READONLY)); }

static void property_details(struct nk_context *ctx, TimelineDoc *d, TimelineTrack *t) {
    Entity owner = TimelineEdit_Owner();
    nk_layout_row_template_begin(ctx, 24);
    nk_layout_row_template_push_static(ctx, 52);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_push_static(ctx, 96);
    nk_layout_row_template_end(ctx);
    nk_label(ctx, "Target", NK_TEXT_LEFT);
    text_field(ctx, t->target, sizeof t->target, 10);
    Entity sel = Selection_Primary();
    const CName *name = sel && ed.world ? World_GetRaw(ed.world, sel, World_FindComponent(ed.world, "Name")) : NULL;
    if (nk_button_label(ctx, "Use selected") && name) { snprintf(t->target, sizeof t->target, "%s", name->text); TimelineEdit_Commit(false); }
    Entity target = ed.world ? Timeline_FindTarget(ed.world, owner, t->target) : ENTITY_NULL;
    nk_layout_row_dynamic(ctx, 24, 2);
    // component: the ones the target has that hold an animatable field
    if (nk_combo_begin_label(ctx, t->component[0] ? t->component : "Component", NkDropSize(ctx, 220, 240))) {
        nk_layout_row_dynamic(ctx, 22, 1);
        ComponentId ids[64];
        int n = target ? World_EntityComponents(ed.world, target, ids, 64) : 0;
        if (n > 64) n = 64;
        for (int i = 0; i < n; i++) {
            const TypeInfo *type = World_ComponentType(ed.world, ids[i]);
            bool any = false;
            for (int f = 0; type && f < type->field_count && !any; f++) any = animatable(&type->fields[f]);
            if (!any || !nk_combo_item_label(ctx, type->name, NK_TEXT_LEFT)) continue;
            snprintf(t->component, sizeof t->component, "%s", type->name);
            t->field[0] = 0;
            TimelineEdit_Commit(false);
        }
        nk_combo_end(ctx);
    }
    ComponentId cid = t->component[0] && ed.world ? World_FindComponent(ed.world, t->component) : COMPONENT_NONE;
    const TypeInfo *type = cid == COMPONENT_NONE ? NULL : World_ComponentType(ed.world, cid);
    if (nk_combo_begin_label(ctx, t->field[0] ? t->field : "Field", NkDropSize(ctx, 220, 240))) {
        nk_layout_row_dynamic(ctx, 22, 1);
        for (int f = 0; type && f < type->field_count; f++) {
            const FieldInfo *fi = &type->fields[f];
            if (!animatable(fi) || !nk_combo_item_label(ctx, fi->name, NK_TEXT_LEFT)) continue;
            snprintf(t->field, sizeof t->field, "%s", fi->name);
            t->width = Timeline_FieldWidth(fi);
            t->name[0] = 0;
            for (int k = 0; k < t->key_count; k++) {                                  // the old numbers do not fit: the field's own value
                float now[4];
                if (Timeline_ReadField(ed.world, owner, t, now)) memcpy(t->keys[k].value, now, sizeof now);
            }
            TimelineEdit_Commit(false);
        }
        nk_combo_end(ctx);
    }
    if (!target) {
        nk_layout_row_dynamic(ctx, 20, 1);
        nk_label_colored(ctx, t->target[0] ? "No entity has that name in this scene." : "Empty target: the entity that has the Timeline.", NK_TEXT_LEFT, nk_rgb(235, 170, 80));
    }
    (void)d;
}

static void key_details(struct nk_context *ctx, TimelineDoc *d, TimelineTrack *t, TimelineKey *k) {
    nk_layout_row_dynamic(ctx, 24, 3);
    float time = k->time;
    nk_property_float(ctx, "Time", 0, &time, 3600, 0.05f, 0.01f);
    if (time != k->time) {
        k->time = time;
        d->key = -1;
        TimelineKey moved = *k;
        Timeline_RemoveKey(t, (int)(k - t->keys));
        d->key = Timeline_AddKey(t, moved);
        if (time > d->tl->length) d->tl->length = ceilf(time);
        changed(2000);
        return;
    }
    if (t->kind == TRACK_PROPERTY) {
        static const char *const eases[] = { "linear", "step", "ease in", "ease out", "ease in-out" };
        int ease = k->ease;
        ease = nk_combo(ctx, eases, EASE_COUNT, ease, 24, NkDropSize(ctx, 150, 140));
        if (ease != k->ease) { k->ease = ease; changed(2001); }
        if (nk_button_label(ctx, "Key from scene")) {
            float now[4];
            TimelineEdit_ClearPreview();
            if (Timeline_ReadField(ed.world, TimelineEdit_Owner(), t, now)) { memcpy(k->value, now, sizeof now); TimelineEdit_Commit(false); }
        }
        static const char *const comp[] = { "X", "Y", "Z", "W" };
        static const char *const colour[] = { "R", "G", "B", "A" };
        const char *const *names = strcmp(t->field, "rotation") == 0 ? (const char *const[]){ "Pitch", "Yaw", "Roll", "" } : t->width == 4 && strstr(t->field, "olor") ? colour : comp;
        nk_layout_row_dynamic(ctx, 24, t->width > 0 && t->width < 4 ? t->width : 4);
        for (int c = 0; c < t->width && c < 4; c++) {
            float v = k->value[c];
            nk_property_float(ctx, names[c], -1e6f, &v, 1e6f, 0.1f, 0.01f);
            if (v != k->value[c]) { k->value[c] = v; changed(2010 + c); }
        }
        return;
    }
    nk_layout_row_dynamic(ctx, 24, 1);
    const char *drop = NkFiles_TakeDrop(ctx);                                        // a sound dropped from Files
    if (drop && t->kind == TRACK_AUDIO) { snprintf(k->text, sizeof k->text, "%s", drop); changed(2020); }
    text_field(ctx, k->text, sizeof k->text, 2021);
    if (t->kind == TRACK_AUDIO || t->kind == TRACK_ANIMATION) {
        nk_layout_row_dynamic(ctx, 24, 1);
        float amount = k->amount;
        nk_property_float(ctx, t->kind == TRACK_AUDIO ? "Volume" : "Fade seconds", 0, &amount, 100, 0.05f, 0.01f);
        if (amount != k->amount) { k->amount = amount; changed(2022); }
    }
    if (t->kind == TRACK_CAMERA) {
        Entity sel = Selection_Primary();
        const CName *name = sel && ed.world ? World_GetRaw(ed.world, sel, World_FindComponent(ed.world, "Name")) : NULL;
        nk_layout_row_dynamic(ctx, 24, 1);
        if (nk_button_label(ctx, "Use selected entity's camera") && name) { snprintf(k->text, sizeof k->text, "%s", name->text); TimelineEdit_Commit(false); }
    }
}

static void details(struct nk_context *ctx, TimelineDoc *d) {
    TimelineTrack *t = d->track >= 0 && d->track < d->tl->track_count ? &d->tl->tracks[d->track] : NULL;
    if (!t) { nk_layout_row_dynamic(ctx, 40, 1); nk_label_wrap(ctx, "Add a track, then double-click its row to add keys. Drag the ruler to scrub."); return; }
    nk_layout_row_template_begin(ctx, 24);
    nk_layout_row_template_push_static(ctx, 52);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_push_static(ctx, 120);
    nk_layout_row_template_end(ctx);
    nk_label(ctx, "Name", NK_TEXT_LEFT);
    text_field(ctx, t->name, sizeof t->name, 1);
    nk_label_colored(ctx, kinds[t->kind].name, NK_TEXT_RIGHT, kinds[t->kind].color);
    if (t->kind == TRACK_PROPERTY || t->kind == TRACK_ANIMATION) {
        if (t->kind == TRACK_PROPERTY) property_details(ctx, d, t);
        else {
            nk_layout_row_dynamic(ctx, 24, 2);
            text_field(ctx, t->target, sizeof t->target, 10);
            Entity sel = Selection_Primary();
            const CName *name = sel && ed.world ? World_GetRaw(ed.world, sel, World_FindComponent(ed.world, "Name")) : NULL;
            if (nk_button_label(ctx, "Use selected") && name) { snprintf(t->target, sizeof t->target, "%s", name->text); TimelineEdit_Commit(false); }
        }
    }
    if (t->kind == TRACK_AUDIO) {
        nk_layout_row_dynamic(ctx, 24, 2);
        nk_label(ctx, "Bus (empty: sfx)", NK_TEXT_LEFT);
        text_field(ctx, t->bus, sizeof t->bus, 11);
    }
    if (d->key >= 0 && d->key < t->key_count) key_details(ctx, d, t, &t->keys[d->key]);
    else { nk_layout_row_dynamic(ctx, 22, 1); nk_label(ctx, "Click a key to edit it.", NK_TEXT_LEFT); }
}

void NkTimeline_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    if (!ed.has_project) { nk_layout_row_dynamic(ctx, 24, 1); nk_label(ctx, "Open a project to edit timelines.", NK_TEXT_LEFT); return; }
    TimelineEdit_Touch();
    TimelineDoc *d = TimelineEdit_Doc();
    if (!d) {
        nk_layout_row_dynamic(ctx, 60, 1);
        nk_label_wrap(ctx, "No timeline open. Double-click a .timeline file in Files, or right click there > New timeline.");
        nk_layout_row_dynamic(ctx, 26, 1);
        if (nk_button_label(ctx, "New timeline")) { char rel[256]; if (TimelineEdit_New(rel, sizeof rel)) { Files_Refresh(); Files_Reveal(rel); TimelineEdit_Open(rel); } }
        return;
    }
    nk_layout_row_begin(ctx, NK_STATIC, 26, 9);
    nk_layout_row_push(ctx, 30);
    if (nk_button_label(ctx, d->playing ? "||" : ">")) {
        d->playing = !d->playing;
        if (d->playing) { d->preview = true; if (d->time >= d->tl->length) d->time = 0; }
    }
    nk_layout_row_push(ctx, 30);
    if (nk_button_label(ctx, "|<")) { d->time = 0; d->playing = false; }
    nk_layout_row_push(ctx, 100);
    char clock[48];
    snprintf(clock, sizeof clock, "%.2f / %.2f s", (double)d->time, (double)d->tl->length);
    nk_label(ctx, clock, NK_TEXT_CENTERED);
    nk_layout_row_push(ctx, 120);
    float length = d->tl->length;
    nk_property_float(ctx, "Length", 0.1f, &length, 3600, 0.5f, 0.05f);
    if (length != d->tl->length) { d->tl->length = length; changed(3000); }
    nk_layout_row_push(ctx, 60);
    nk_bool loop = d->tl->loop;
    nk_checkbox_label(ctx, "Loop", &loop);
    if ((bool)loop != d->tl->loop) { d->tl->loop = loop; TimelineEdit_Commit(false); }
    nk_layout_row_push(ctx, 80);
    nk_bool preview = d->preview;
    nk_checkbox_label(ctx, "Preview", &preview);
    if ((bool)preview != d->preview) { d->preview = preview; if (!preview) d->record = false; }
    nk_layout_row_push(ctx, 76);
    nk_bool record = d->record;
    nk_checkbox_label(ctx, "Record", &record);
    d->record = record && d->preview;
    nk_layout_row_push(ctx, 90);
    add_menu(ctx, d);
    nk_layout_row_push(ctx, 80);
    if (nk_button_label(ctx, "Zoom fit")) {
        struct nk_rect r = nk_window_get_content_region(ctx);
        d->scroll = 0;
        d->scale = fmaxf(8, (r.w - HEAD_W - 30) / fmaxf(0.1f, d->tl->length));
    }
    nk_layout_row_end(ctx);

    nk_layout_row_begin(ctx, NK_STATIC, 24, 5);
    nk_layout_row_push(ctx, 110);
    if (nk_button_label(ctx, "Key at playhead") && d->track >= 0) TimelineEdit_AddKeyAtPlayhead();
    nk_layout_row_push(ctx, 90);
    if (nk_button_label(ctx, "Delete key") && d->key >= 0) TimelineEdit_DeleteKey();
    nk_layout_row_push(ctx, 100);
    if (nk_button_label(ctx, "Delete track") && d->track >= 0) TimelineEdit_DeleteTrack();
    nk_layout_row_push(ctx, 60);
    if (nk_button_label(ctx, "Save")) TimelineEdit_Save();
    nk_layout_row_push(ctx, 300);
    char title[300];
    snprintf(title, sizeof title, "%s%s", d->rel, TimelineEdit_Modified() ? " *" : "");
    nk_label(ctx, title, NK_TEXT_LEFT);
    nk_layout_row_end(ctx);

    struct nk_rect region = nk_window_get_content_region(ctx);
    float spacing = ctx->style.window.spacing.y;
    float detail_h = fminf(DETAIL_H, fmaxf(84, region.h * 0.3f));
    float h = region.h - 26 - 24 - detail_h - spacing * 5 - ctx->style.window.padding.y * 2;
    if (h < 90) h = 90;
    nk_layout_row_dynamic(ctx, h, 1);
    struct nk_rect bounds;
    nk_widget(&bounds, ctx);
    canvas(ctx, d, bounds);
    nk_layout_row_dynamic(ctx, detail_h, 1);
    if (nk_group_begin(ctx, "timeline_details", NK_WINDOW_BORDER)) {
        details(ctx, d);
        nk_group_end(ctx);
    }
}

bool NkTimeline_Open(const char *rel) {
    if (!TimelineEdit_Open(rel)) return false;
    static bool placed;                          // the first time this session it goes under the view (so the preview stays in sight); after that where the user put it
    NkDock_ShowWith(NkDock_Find("timeline"), NkDock_Find("log"), !placed);
    placed = true;
    return true;
}
