#include "script/script_view.h"
#include "script/lua_lex.h"
#include "script/script_ide.h"
#include "app/prefs.h"
#include <raylib.h>
#include "ui/nk_config.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The script editor's text area (script_view.h). Everything is in Nuklear's units; x on a
// line is measured with the UI font, so any font works (tabs go to stops 4 spaces apart).

#define SB        10           // scrollbar thickness
#define PAD       6            // between the line numbers and the text
#define MAX_SPANS 256
#define CLICK_GAP 0.4          // seconds between the clicks of a double click

static const struct nk_user_font *font;
static float  line_h = 18, tab_px = 28;
static int    page_lines = 20;
static int    follow = 1;                  // 1: bring the cursor into view, 2: to the middle
static float  want_x = -1;                 // the x Up and Down keep (-1: take the cursor's)
static bool   dragging;
static int    drag_unit;                   // 0 characters, 1 words, 2 lines
static size_t drag_a, drag_z;              // the word or line first clicked
static double last_click, blink_from;
static int    clicks;
static struct nk_vec2 click_at;
static int    sb_drag;                     // 1 vertical, 2 horizontal
static float  sb_grab;
static bool   goto_asked;                  // Ctrl+click on a name: go to its definition
static size_t goto_at;

// Per text: the lexer state at each line's start, and the widest line (about)
static const TextBuffer *cached;
static unsigned cached_ver;
static int   *states;
static size_t states_cap;
static float  widest;

bool ScriptView_TakeGoto(size_t *offset) { if (!goto_asked) return false; goto_asked = false; *offset = goto_at; return true; }
void ScriptView_Follow(void) { if (!follow) follow = 1; }
void ScriptView_Center(void) { follow = 2; }
void ScriptView_Reset(void) { dragging = false; sb_drag = 0; want_x = -1; if (!follow) follow = 1; cached = NULL; }
int  ScriptView_PageLines(void) { return page_lines; }

static float width(const char *s, int n) { return n > 0 ? font->width(font->userdata, font->height, s, n) : 0; }
static int char_len(unsigned char c) { return c < 0xC0 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2; }

// x after s[0..n), starting at x on the same line
static float advance(float x, const char *s, int n) {
    int a = 0;
    for (int i = 0; i <= n; i++) {
        if (i < n && s[i] != '\t') continue;
        x += width(s + a, i - a);
        if (i < n) x = (floorf(x / tab_px) + 1) * tab_px;
        a = i + 1;
    }
    return x;
}

static float x_of(TextBuffer *t, size_t pos) {
    size_t ls = TextBuffer_LineStart(t, TextBuffer_LineOf(t, pos));
    return advance(0, TextBuffer_Text(t) + ls, (int)(pos - ls));
}

// The position on a line nearest to x
static size_t pos_at(TextBuffer *t, int line, float x) {
    const char *s = TextBuffer_Text(t);
    size_t p = TextBuffer_LineStart(t, line), end = TextBuffer_LineEnd(t, line);
    float cx = 0;
    while (p < end) {
        int n = char_len((unsigned char)s[p]);
        if (p + (size_t)n > end) n = (int)(end - p);
        float nx = advance(cx, s + p, n);
        if (x < (cx + nx) * 0.5f) return p;
        cx = nx;
        p += (size_t)n;
    }
    return end;
}

static int (*lex)(const char *line, int n, int state, LuaSpan *spans, int max, int *count) = LuaLex_Line;

static void relex(TextBuffer *t) {
    if (cached == t && cached_ver == TextBuffer_Version(t)) return;
    cached = t;
    cached_ver = TextBuffer_Version(t);
    int n = TextBuffer_LineCount(t);
    if ((size_t)n > states_cap) {
        states_cap = (size_t)n + 256;
        states = realloc(states, states_cap * sizeof *states);
        if (!states) abort();
    }
    const char *s = TextBuffer_Text(t);
    LuaSpan spans[MAX_SPANS];
    int count, st = 0, longest = 0;
    size_t cols_max = 0;
    for (int l = 0; l < n; l++) {
        states[l] = st;
        size_t a = TextBuffer_LineStart(t, l), z = TextBuffer_LineEnd(t, l), cols = 0;
        st = lex(s + a, (int)(z - a), st, spans, MAX_SPANS, &count);
        for (size_t k = a; k < z; k++) cols += s[k] == '\t' ? 4 : ((unsigned char)s[k] & 0xC0) != 0x80;
        if (cols > cols_max) { cols_max = cols; longest = l; }
    }
    size_t a = TextBuffer_LineStart(t, longest);
    widest = advance(0, s + a, (int)(TextBuffer_LineEnd(t, longest) - a));
}

// ---------- Colours ----------

typedef struct {
    struct nk_color bg, gutter, number, number_cur, line, sel, caret, err_bg, err, match, kind[LUA_KIND_COUNT];
} Palette;

static struct nk_color shade(struct nk_color c, int d) {
    int r = c.r + d, g = c.g + d, b = c.b + d;
    return nk_rgb(r < 0 ? 0 : r > 255 ? 255 : r, g < 0 ? 0 : g > 255 ? 255 : g, b < 0 ? 0 : b > 255 ? 255 : b);
}

static Palette palette(const struct nk_context *ctx) {
    bool light = Prefs()->theme == THEME_LIGHT;
    struct nk_color win = ctx->style.window.fixed_background.data.color;
    Palette p;
    p.bg = shade(win, light ? 14 : -9);
    p.gutter = shade(win, light ? 4 : -4);
    p.number = light ? nk_rgb(150, 150, 158) : nk_rgb(110, 112, 120);
    p.number_cur = light ? nk_rgb(40, 40, 46) : nk_rgb(210, 210, 216);
    p.line = light ? nk_rgba(0, 0, 0, 14) : nk_rgba(255, 255, 255, 10);
    p.sel = light ? nk_rgba(40, 110, 210, 70) : nk_rgba(86, 146, 224, 90);
    p.caret = light ? nk_rgb(20, 20, 24) : nk_rgb(235, 235, 240);
    p.err_bg = light ? nk_rgba(220, 60, 50, 40) : nk_rgba(235, 80, 70, 45);
    p.err = light ? nk_rgb(200, 50, 40) : nk_rgb(240, 100, 90);
    p.match = light ? nk_rgba(230, 170, 30, 90) : nk_rgba(230, 190, 90, 70);
    p.kind[LUA_TEXT] = ctx->style.text.color;
    if (light) {
        p.kind[LUA_KEYWORD] = nk_rgb(166, 38, 164);
        p.kind[LUA_CONSTANT] = nk_rgb(152, 104, 1);
        p.kind[LUA_BUILTIN] = nk_rgb(1, 132, 188);
        p.kind[LUA_NUMBER] = nk_rgb(152, 104, 1);
        p.kind[LUA_STRING] = nk_rgb(80, 150, 70);
        p.kind[LUA_COMMENT] = nk_rgb(140, 145, 152);
        p.kind[LUA_CALL] = nk_rgb(56, 110, 230);
    } else {
        p.kind[LUA_KEYWORD] = nk_rgb(198, 120, 221);
        p.kind[LUA_CONSTANT] = nk_rgb(209, 154, 102);
        p.kind[LUA_BUILTIN] = nk_rgb(86, 182, 194);
        p.kind[LUA_NUMBER] = nk_rgb(209, 154, 102);
        p.kind[LUA_STRING] = nk_rgb(152, 195, 121);
        p.kind[LUA_COMMENT] = nk_rgb(115, 122, 134);
        p.kind[LUA_CALL] = nk_rgb(97, 175, 239);
    }
    return p;
}

// ---------- Mouse ----------

// A menu, a dropdown or a floating window is over the mouse
static bool covered(const struct nk_context *ctx);
bool ScriptView_MouseFree(const struct nk_context *ctx) { return !covered(ctx); }

static bool covered(const struct nk_context *ctx) {
    const struct nk_input *in = &ctx->input;
    for (const struct nk_window *w = ctx->begin; w; w = w->next)
        if (w->popup.win && w->popup.active && nk_input_is_mouse_hovering_rect(in, w->popup.win->bounds)) return true;
    for (const struct nk_window *w = ctx->current ? ctx->current->next : NULL; w; w = w->next)
        if (!(w->flags & (NK_WINDOW_HIDDEN | NK_WINDOW_CLOSED | NK_WINDOW_BACKGROUND)) && nk_input_is_mouse_hovering_rect(in, w->bounds))
            return true;
    return false;
}

static bool pressed(const struct nk_input *in, enum nk_buttons b) {
    return in->mouse.buttons[b].clicked && in->mouse.buttons[b].down;
}

static bool shift_down(void) { return IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT); }

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

// A scrollbar for an offset in [0, max] over a view 'view' long: drawn, dragged, clicked
static void scrollbar(struct nk_context *ctx, struct nk_rect track, bool vertical, float view, float max,
                      float *offset, int id, bool mouse_ok) {
    if (max <= 0) return;
    const struct nk_input *in = &ctx->input;
    float len = vertical ? track.h : track.w, content = view + max;
    float thumb = fminf(len, fmaxf(24, len * view / content)), range = len - thumb;
    float start = vertical ? track.y : track.x, m = vertical ? in->mouse.pos.y : in->mouse.pos.x;
    float at = range > 0 ? range * (*offset / max) : 0;
    if (mouse_ok && pressed(in, NK_BUTTON_LEFT) && nk_input_is_mouse_hovering_rect(in, track)) {
        if (m >= start + at && m <= start + at + thumb) { sb_drag = id; sb_grab = m - (start + at); }
        else *offset = clampf(*offset + (m < start + at ? -view : view), 0, max);   // a page
    }
    if (sb_drag == id) {
        if (!in->mouse.buttons[NK_BUTTON_LEFT].down) sb_drag = 0;
        else if (range > 0) *offset = clampf((m - start - sb_grab) / range * max, 0, max);
    }
    at = range > 0 ? range * (*offset / max) : 0;
    const struct nk_style_scrollbar *st = vertical ? &ctx->style.scrollv : &ctx->style.scrollh;
    struct nk_command_buffer *cv = nk_window_get_canvas(ctx);
    nk_fill_rect(cv, track, 0, st->normal.data.color);
    struct nk_rect r = vertical ? nk_rect(track.x + 2, track.y + at, track.w - 4, thumb)
                                : nk_rect(track.x + at, track.y + 2, thumb, track.h - 4);
    bool hot = sb_drag == id || nk_input_is_mouse_hovering_rect(in, r);
    nk_fill_rect(cv, r, 3, sb_drag == id ? st->cursor_active.data.color : hot ? st->cursor_hover.data.color : st->cursor_normal.data.color);
}

// ---------- Keys ----------

static bool key(int k) { return IsKeyPressed(k) || IsKeyPressedRepeat(k); }

static void vertical(TextBuffer *t, int delta, bool extend) {
    size_t cur = TextBuffer_Cursor(t);
    int line = TextBuffer_LineOf(t, cur), n = TextBuffer_LineCount(t), to = line + delta;
    if (want_x < 0) want_x = x_of(t, cur);
    size_t pos = to < 0 ? 0 : to >= n ? TextBuffer_Length(t) : pos_at(t, to, want_x);
    TextBuffer_SetCursor(t, pos, extend);
}

static int utf8(int c, char *out) {
    if (c < 0x80) { out[0] = (char)c; return 1; }
    if (c < 0x800) { out[0] = (char)(0xC0 | (c >> 6)); out[1] = (char)(0x80 | (c & 0x3F)); return 2; }
    if (c < 0x10000) { out[0] = (char)(0xE0 | (c >> 12)); out[1] = (char)(0x80 | ((c >> 6) & 0x3F)); out[2] = (char)(0x80 | (c & 0x3F)); return 3; }
    out[0] = (char)(0xF0 | (c >> 18)); out[1] = (char)(0x80 | ((c >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((c >> 6) & 0x3F)); out[3] = (char)(0x80 | (c & 0x3F));
    return 4;
}

static void handle_keys(ScriptDoc *d) {
    TextBuffer *t = d->text;
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    bool alt = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
    bool shift = shift_down(), acted = true, keep_x = false, typed = false;
    bool popup_key = ScriptIde_PopupKeys(d);         // the completion list takes Up, Down, Enter, Tab, Escape
    if (ctrl && IsKeyPressed(KEY_SPACE)) { ScriptIde_Complete(d); return; }
    if (popup_key || alt) { if (alt) acted = false; }
    else if (key(KEY_LEFT)) TextBuffer_Move(t, ctrl ? TEXT_WORD_LEFT : TEXT_LEFT, shift);
    else if (key(KEY_RIGHT)) TextBuffer_Move(t, ctrl ? TEXT_WORD_RIGHT : TEXT_RIGHT, shift);
    else if (key(KEY_UP)) { vertical(t, -1, shift); keep_x = true; }
    else if (key(KEY_DOWN)) { vertical(t, 1, shift); keep_x = true; }
    else if (key(KEY_PAGE_UP)) { vertical(t, -page_lines, shift); d->scroll_y -= (float)page_lines * line_h; keep_x = true; }
    else if (key(KEY_PAGE_DOWN)) { vertical(t, page_lines, shift); d->scroll_y += (float)page_lines * line_h; keep_x = true; }
    else if (key(KEY_HOME)) TextBuffer_Move(t, ctrl ? TEXT_DOC_START : TEXT_HOME, shift);
    else if (key(KEY_END)) TextBuffer_Move(t, ctrl ? TEXT_DOC_END : TEXT_END, shift);
    else if (key(KEY_BACKSPACE)) TextBuffer_Backspace(t, ctrl);
    else if (key(KEY_DELETE)) TextBuffer_Delete(t, ctrl);
    else if (key(KEY_ENTER) || key(KEY_KP_ENTER)) TextBuffer_Newline(t);
    else if (key(KEY_TAB) && !ctrl) TextBuffer_Indent(t, shift);
    else acted = false;
    for (int c; (c = GetCharPressed()) > 0;) {
        if (ctrl != alt) continue;                   // a shortcut (Ctrl+Alt is AltGr: a character)
        char s[5];
        s[utf8(c, s)] = 0;
        TextBuffer_Type(t, s);
        acted = true;
        typed = true;
    }
    if (!acted) return;
    ScriptIde_AfterKeys(d, typed, !popup_key);
    if (!keep_x) want_x = -1;
    ScriptView_Follow();
    blink_from = GetTime();
}

// ---------- Drawing ----------

static void draw_run(struct nk_command_buffer *cv, float ox, float y, float right, float *x, const char *s, int n, struct nk_color c) {
    int a = 0;
    for (int i = 0; i <= n; i++) {
        if (i < n && s[i] != '\t') continue;
        float w = width(s + a, i - a);
        if (w > 0 && ox + *x < right) nk_draw_text(cv, nk_rect(ox + *x, y, w + 1, font->height), s + a, i - a, font, nk_rgba(0, 0, 0, 0), c);
        *x += w;
        if (i < n) *x = (floorf(*x / tab_px) + 1) * tab_px;
        a = i + 1;
    }
}

static struct nk_rect clip_to(struct nk_rect a, struct nk_rect b) {
    float x0 = fmaxf(a.x, b.x), y0 = fmaxf(a.y, b.y), x1 = fminf(a.x + a.w, b.x + b.w), y1 = fminf(a.y + a.h, b.y + b.h);
    return nk_rect(x0, y0, fmaxf(0, x1 - x0), fmaxf(0, y1 - y0));
}

static bool matches(const char *s, const char *needle, size_t m, bool match_case) {
    if (match_case) return memcmp(s, needle, m) == 0;
    for (size_t i = 0; i < m; i++) {
        char a = s[i], b = needle[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

bool ScriptView_Draw(struct nk_context *ctx, ScriptDoc *d, struct nk_rect r, bool keys, const ScriptViewMarks *marks) {
    font = ctx->style.font;
    TextBuffer *t = d->text;
    ScriptIde_Frame(d);
    line_h = roundf(font->height * 1.4f);
    tab_px = width("    ", 4);
    if (tab_px <= 0) tab_px = 4 * font->height * 0.5f;
    lex = IsFileExtension(d->rel, ".js;.mjs") ? JsLex_Line : IsFileExtension(d->rel, ".py") ? PyLex_Line : IsFileExtension(d->rel, ".rs") ? RustLex_Line
        : IsFileExtension(d->rel, ".cpp;.cc;.cxx;.hpp;.hh;.hxx;.h;.c;.inl") ? CppLex_Line : LuaLex_Line;
    relex(t);
    const struct nk_input *in = &ctx->input;
    int lines = TextBuffer_LineCount(t);
    char num[16];
    int digits = snprintf(num, sizeof num, "%d", lines);
    float gw = (float)(digits < 3 ? 3 : digits) * width("0", 1) + 18;
    struct nk_rect tr = nk_rect(r.x + gw, r.y, r.w - gw - SB, r.h);
    bool hbar = widest + 2 * PAD + 40 > tr.w;
    if (hbar) tr.h -= SB;
    page_lines = (int)(tr.h / line_h) - 1;
    if (page_lines < 1) page_lines = 1;

    // The mouse: presses and drags in the text and the line numbers, the wheel
    bool mouse_ok = !covered(ctx), over = mouse_ok && nk_input_is_mouse_hovering_rect(in, r);
    struct nk_rect hit = nk_rect(r.x, r.y, gw + tr.w, tr.h);
    float ox = tr.x + PAD - d->scroll_x, oy = tr.y + 2 - d->scroll_y;
    float mx = in->mouse.pos.x, my = in->mouse.pos.y;
    int mline = (int)floorf((my - oy) / line_h);
    if (mline < 0) mline = 0;
    if (mline >= lines) mline = lines - 1;
    bool any_press = over && (pressed(in, NK_BUTTON_LEFT) || pressed(in, NK_BUTTON_RIGHT));
    bool ide = ScriptIde_Enabled(d);
    bool on_popup = ScriptIde_PopupHit(mx, my);
    bool gutter_click = ScriptIde_Debuggable(d) && over && !on_popup && pressed(in, NK_BUTTON_LEFT) && mx < r.x + 16;
    bool ctrl_click = ide && over && !on_popup && pressed(in, NK_BUTTON_LEFT) && mx >= tr.x && (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL));
    if (gutter_click) ScriptIde_ToggleBreakpoint(d->rel, mline + 1);
    else if (ctrl_click) { goto_asked = true; goto_at = pos_at(t, mline, mx - ox); }
    else if (over && !on_popup && pressed(in, NK_BUTTON_LEFT) && nk_input_is_mouse_hovering_rect(in, hit)) {
        double now = GetTime();
        bool near = fabsf(mx - click_at.x) < 5 && fabsf(my - click_at.y) < 5;
        clicks = now - last_click < CLICK_GAP && near ? clicks % 3 + 1 : 1;
        last_click = now;
        click_at = nk_vec2(mx, my);
        size_t pos = pos_at(t, mline, mx - ox);
        if (mx < tr.x) clicks = 3;                    // the line numbers pick lines
        drag_unit = clicks - 1;
        if (clicks == 1) TextBuffer_SetCursor(t, pos, shift_down());
        else if (clicks == 2) TextBuffer_SelectWord(t, pos);
        else TextBuffer_SelectLine(t, mline);
        TextBuffer_Selection(t, &drag_a, &drag_z);
        if (clicks == 1) drag_a = drag_z = pos;
        dragging = true;
        want_x = -1;
        blink_from = now;
    } else if (over && !on_popup && pressed(in, NK_BUTTON_RIGHT) && nk_input_is_mouse_hovering_rect(in, hit)) {
        size_t pos = pos_at(t, mline, mx - ox), from, to;   // outside the selection: the cursor moves there
        TextBuffer_Selection(t, &from, &to);
        if (pos < from || pos > to || from == to) TextBuffer_SetCursor(t, pos, false);
    }
    if (dragging && !in->mouse.buttons[NK_BUTTON_LEFT].down) dragging = false;
    if (dragging && !pressed(in, NK_BUTTON_LEFT)) {
        if (my < tr.y) d->scroll_y -= fminf(line_h, (tr.y - my) * 0.3f + 2);              // past the edges: scroll
        else if (my > tr.y + tr.h) d->scroll_y += fminf(line_h, (my - tr.y - tr.h) * 0.3f + 2);
        if (mx > tr.x + tr.w) d->scroll_x += fminf(20, (mx - tr.x - tr.w) * 0.3f + 2);
        else if (mx < tr.x && drag_unit == 0) d->scroll_x -= fminf(20, (tr.x - mx) * 0.3f + 2);
        size_t pos = pos_at(t, mline, mx - ox);
        if (drag_unit == 0) TextBuffer_SetCursor(t, pos, true);
        else {
            size_t a, z;
            if (drag_unit == 1) { TextBuffer_SelectWord(t, pos); TextBuffer_Selection(t, &a, &z); }
            else { a = TextBuffer_LineStart(t, mline); z = mline + 1 < lines ? TextBuffer_LineStart(t, mline + 1) : TextBuffer_Length(t); }
            if (a < drag_a) TextBuffer_Select(t, drag_z, a);
            else TextBuffer_Select(t, drag_a, z > drag_z ? z : drag_z);
        }
    }
    float max_y = (float)lines * line_h > tr.h ? (float)lines * line_h - tr.h * 0.5f : 0;
    if (over && !dragging && (in->mouse.scroll_delta.y != 0 || in->mouse.scroll_delta.x != 0)) {
        float dy = in->mouse.scroll_delta.y, dx = in->mouse.scroll_delta.x;
        if (shift_down()) { dx = dy; dy = 0; }
        d->scroll_y -= dy * 3 * line_h;
        d->scroll_x -= dx * 40;
    }

    if (keys) handle_keys(d);

    // Keep the cursor in view after keys and edits
    size_t cur = TextBuffer_Cursor(t), from, to;
    TextBuffer_Selection(t, &from, &to);
    int cur_line = TextBuffer_LineOf(t, cur);
    float cx = x_of(t, cur);
    lines = TextBuffer_LineCount(t);
    if (follow) {
        float cy = (float)cur_line * line_h;
        if (follow == 2) d->scroll_y = cy - tr.h * 0.4f;
        if (cy < d->scroll_y) d->scroll_y = cy;
        if (cy + line_h + 4 > d->scroll_y + tr.h) d->scroll_y = cy + line_h + 4 - tr.h;
        if (cx < d->scroll_x + 8) d->scroll_x = fmaxf(0, cx - 40);
        if (cx > d->scroll_x + tr.w - 2 * PAD - 8) d->scroll_x = cx - tr.w + 2 * PAD + 40;
        follow = 0;
    }
    max_y = fmaxf(max_y, (float)lines * line_h > tr.h ? (float)lines * line_h - tr.h * 0.5f : 0);
    float max_x = fmaxf(0, fmaxf(widest, cx) + 2 * PAD + 40 - tr.w);
    d->scroll_y = clampf(d->scroll_y, 0, max_y);
    d->scroll_x = clampf(d->scroll_x, 0, max_x);
    ox = tr.x + PAD - d->scroll_x;
    oy = tr.y + 2 - d->scroll_y;

    // Drawing
    Palette p = palette(ctx);
    struct nk_command_buffer *cv = nk_window_get_canvas(ctx);
    struct nk_rect old = cv->clip;
    nk_fill_rect(cv, r, 0, p.bg);
    nk_fill_rect(cv, nk_rect(r.x, r.y, gw, r.h), 0, p.gutter);
    int first = (int)floorf(d->scroll_y / line_h), last = (int)ceilf((d->scroll_y + tr.h) / line_h);
    if (first < 0) first = 0;
    if (last > lines - 1) last = lines - 1;
    const char *s = TextBuffer_Text(t);
    float right = tr.x + tr.w, ty = (line_h - font->height) * 0.5f, space = width(" ", 1);
    size_t m = marks && marks->find ? strlen(marks->find) : 0;
    nk_push_scissor(cv, clip_to(tr, old));
    LuaSpan spans[MAX_SPANS];
    for (int l = first; l <= last; l++) {
        float y = oy + (float)l * line_h;
        size_t a = TextBuffer_LineStart(t, l), z = TextBuffer_LineEnd(t, l);
        if (ide && l + 1 == ScriptIde_DebugLine(d->rel)) nk_fill_rect(cv, nk_rect(tr.x, y, tr.w, line_h), 0, nk_rgba(230, 190, 60, 80));
        else if (marks && l + 1 == marks->error_line) nk_fill_rect(cv, nk_rect(tr.x, y, tr.w, line_h), 0, p.err_bg);
        else if (l == cur_line && from == to) nk_fill_rect(cv, nk_rect(tr.x, y, tr.w, line_h), 0, p.line);
        if (from < to && to >= a && from <= z) {
            size_t sa = from > a ? from : a, sz = to < z ? to : z;
            float x1 = ox + advance(0, s + a, (int)(sa - a)), x2 = ox + advance(0, s + a, (int)(sz - a)) + (to > z ? space : 0);
            if (x2 > x1) nk_fill_rect(cv, nk_rect(x1, y, x2 - x1, line_h), 0, p.sel);
        }
        if (m) {
            for (size_t k = a; k + m <= z; k++) {
                if (!matches(s + k, marks->find, m, marks->match_case)) continue;
                float x1 = ox + advance(0, s + a, (int)(k - a)), x2 = ox + advance(0, s + a, (int)(k + m - a));
                nk_fill_rect(cv, nk_rect(x1, y + 1, x2 - x1, line_h - 2), 2, p.match);
                k += m - 1;
            }
        }
        int count = 0;
        lex(s + a, (int)(z - a), states[l], spans, MAX_SPANS, &count);
        float x = 0;
        for (int k = 0; k < count && ox + x < right; k++)
            draw_run(cv, ox, y + ty, right, &x, s + a + spans[k].start, spans[k].len, p.kind[spans[k].kind]);
    }
    if (ide) {                                        // warnings: wavy lines under the names
        bool light = Prefs()->theme == THEME_LIGHT;
        for (int i = 0; i < ScriptIde_DiagCount(); i++) {
            const LuaIdeDiag *g = ScriptIde_Diag(i);
            int l = g->line - 1;
            if (l < first || l > last) continue;
            size_t a = TextBuffer_LineStart(t, l), z = TextBuffer_LineEnd(t, l), o = (size_t)g->offset, e = (size_t)(g->offset + g->len);
            if (o < a || o > z) continue;
            if (e > z) e = z;
            float x1 = ox + advance(0, s + a, (int)(o - a)), x2 = ox + advance(0, s + a, (int)(e - a)), y = oy + (float)l * line_h + line_h - 3;
            struct nk_color c = g->severity == LUAIDE_WARNING ? (light ? nk_rgb(200, 130, 0) : nk_rgb(235, 190, 70)) : (light ? nk_rgba(90, 100, 130, 150) : nk_rgba(160, 170, 200, 130));
            if (g->severity == LUAIDE_HINT) { nk_stroke_line(cv, x1, y + 1, x2, y + 1, 1, c); continue; }
            for (float xx = x1; xx < x2; xx += 2) {
                float xe = xx + 2 < x2 ? xx + 2 : x2;
                bool up = ((int)((xx - x1) / 2)) % 2 == 0;
                nk_stroke_line(cv, xx, up ? y + 1.5f : y - 0.5f, xe, up ? y - 0.5f : y + 1.5f, 1, c);
            }
        }
    }
    if (keys && fmod(GetTime() - blink_from, 1.0) < 0.6) {
        float y = oy + (float)cur_line * line_h;
        nk_fill_rect(cv, nk_rect(ox + cx - 0.5f, y + 1, 2, line_h - 2), 0, p.caret);
    }
    nk_push_scissor(cv, clip_to(nk_rect(r.x, r.y, gw, tr.h), old));
    for (int l = first; l <= last; l++) {
        float y = oy + (float)l * line_h;
        int n = snprintf(num, sizeof num, "%d", l + 1);
        float w = width(num, n);
        bool err = marks && l + 1 == marks->error_line;
        if (err) nk_fill_rect(cv, nk_rect(r.x + 3, y + 3, 4, line_h - 6), 2, p.err);
        if (ide && l + 1 == ScriptIde_DebugLine(d->rel)) nk_fill_triangle(cv, r.x + 4, y + 3, r.x + 4, y + line_h - 3, r.x + 13, y + line_h * 0.5f, nk_rgb(230, 190, 60));
        else if (ide && ScriptIde_HasBreakpoint(d->rel, l + 1)) nk_fill_circle(cv, nk_rect(r.x + 3, y + (line_h - 10) * 0.5f, 10, 10), nk_rgb(225, 70, 60));
        else if (ide && over && mx < r.x + 16 && mline == l) nk_fill_circle(cv, nk_rect(r.x + 3, y + (line_h - 10) * 0.5f, 10, 10), nk_rgba(225, 70, 60, 90));
        nk_draw_text(cv, nk_rect(r.x + gw - 8 - w, y + ty, w + 1, font->height), num, n, font, nk_rgba(0, 0, 0, 0),
                     err ? p.err : l == cur_line ? p.number_cur : p.number);
    }
    nk_push_scissor(cv, old);
    scrollbar(ctx, nk_rect(tr.x + tr.w, r.y, SB, tr.h), true, tr.h, max_y, &d->scroll_y, 1, over || sb_drag == 1);
    if (hbar) scrollbar(ctx, nk_rect(tr.x, tr.y + tr.h, tr.w, SB), false, tr.w, max_x, &d->scroll_x, 2, over || sb_drag == 2);
    if (ide) {
        int hover = -1;
        if (over && !dragging && mx >= tr.x && !on_popup) {
            size_t hp = pos_at(t, mline, mx - ox);
            if (hp < TextBuffer_LineEnd(t, mline) && mx - ox <= advance(0, s + TextBuffer_LineStart(t, mline), (int)(TextBuffer_LineEnd(t, mline) - TextBuffer_LineStart(t, mline)))) hover = (int)hp;
        }
        float cy = oy + (float)cur_line * line_h;
        ScriptIde_DrawOverlay(ctx, d, nk_rect(r.x, r.y, r.w, r.h), ox + cx, cy, cy + line_h, line_h, hover);
    }
    return any_press;
}

