#include "gui/gui_internal.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Rich text for a Label (gui.h): [b] bold, [u] underline, [s] strike-through, [color=#rrggbb]
// (or #rgb, #rrggbbaa, or red, green, blue, yellow, white, black, gray, orange), [size=1.5] (times
// the label's size), [img=path] or [img=path,1.5] (a picture the height of the text, times 1.5),
// and [[ for a plain [. Everything else, including an unknown tag, is shown as written.

#define MAX_ATOMS 640
#define MAX_RICH_LINES 96
#define LINE_GAP 1.2f

typedef struct {
    int   start, len;          // a slice of the text (a word or a run of spaces)
    Color color;
    float px;
    bool  bold, under, strike, space, newline;
    const Texture2D *img;      // a picture instead of text
    float w;                   // pixels
    float x;                   // from its line's left, pixels
    int   line;
} Atom;

typedef struct { float w, h, y; } RLine;

typedef struct {
    Atom  atoms[MAX_ATOMS];
    int   n;
    RLine lines[MAX_RICH_LINES];
    int   line_n;
    float width, height;
} Rich;

typedef struct { Color color; float mul; bool bold, under, strike; } Style;

static bool named_color(const char *s, int len, Color *c) {
    static const struct { const char *n; Color c; } t[] = {
        { "red", { 230, 70, 70, 255 } }, { "green", { 90, 200, 110, 255 } }, { "blue", { 90, 150, 240, 255 } },
        { "yellow", { 245, 215, 80, 255 } }, { "white", { 255, 255, 255, 255 } }, { "black", { 0, 0, 0, 255 } },
        { "gray", { 150, 155, 165, 255 } }, { "orange", { 245, 160, 60, 255 } },
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
        if ((int)strlen(t[i].n) == len && strncmp(t[i].n, s, (size_t)len) == 0) { *c = t[i].c; return true; }
    return false;
}

static int hexv(char c) { return isdigit((unsigned char)c) ? c - '0' : tolower((unsigned char)c) - 'a' + 10; }

static bool parse_color(const char *s, int len, Color *c) {
    if (len > 0 && s[0] == '#') {
        s++; len--;
        for (int i = 0; i < len; i++) if (!isxdigit((unsigned char)s[i])) return false;
        if (len == 3) { *c = (Color){ (unsigned char)(hexv(s[0]) * 17), (unsigned char)(hexv(s[1]) * 17), (unsigned char)(hexv(s[2]) * 17), 255 }; return true; }
        if (len == 6 || len == 8) {
            *c = (Color){ (unsigned char)(hexv(s[0]) * 16 + hexv(s[1])), (unsigned char)(hexv(s[2]) * 16 + hexv(s[3])),
                          (unsigned char)(hexv(s[4]) * 16 + hexv(s[5])), len == 8 ? (unsigned char)(hexv(s[6]) * 16 + hexv(s[7])) : 255 };
            return true;
        }
        return false;
    }
    return named_color(s, len, c);
}

static void add_atom(Rich *r, Atom a) { if (r->n < MAX_ATOMS) r->atoms[r->n++] = a; }

static void parse(Rich *r, const char *text, const char *font, float px, Color base, float max_w, bool wrap) {
    Style st = { base, 1, false, false, false }, stack[8];
    int depth = 0;
    r->n = 0;
    for (int i = 0; text[i];) {
        if (text[i] == '[' && text[i + 1] == '[') {          // a plain [
            add_atom(r, (Atom){ .start = i, .len = 1, .color = st.color, .px = px * st.mul, .bold = st.bold, .under = st.under, .strike = st.strike });
            i += 2;
            continue;
        }
        if (text[i] == '[') {
            const char *close = strchr(text + i, ']');
            if (close) {
                int len = (int)(close - (text + i + 1));
                const char *tag = text + i + 1;
                bool ok = true;
                Style before = st;
                bool push = false;
                if (len == 1 && tag[0] == 'b') { push = true; st.bold = true; }
                else if (len == 2 && tag[0] == '/' && (tag[1] == 'b' || tag[1] == 'u' || tag[1] == 's')) { if (depth) st = stack[--depth]; }
                else if (len == 1 && tag[0] == 'u') { push = true; st.under = true; }
                else if (len == 1 && tag[0] == 's') { push = true; st.strike = true; }
                else if (len >= 7 && strncmp(tag, "color=", 6) == 0) { Color c; if (parse_color(tag + 6, len - 6, &c)) { push = true; st.color = c; } else ok = false; }
                else if (len == 6 && strncmp(tag, "/color", 6) == 0) { if (depth) st = stack[--depth]; }
                else if (len >= 6 && strncmp(tag, "size=", 5) == 0) { char b[16]; snprintf(b, sizeof b, "%.*s", len - 5 < 15 ? len - 5 : 15, tag + 5); float k = (float)atof(b); if (k > 0.1f && k < 20) { push = true; st.mul = k; } else ok = false; }
                else if (len == 5 && strncmp(tag, "/size", 5) == 0) { if (depth) st = stack[--depth]; }
                else if (len >= 5 && strncmp(tag, "img=", 4) == 0) {
                    char path[128] = { 0 };
                    float k = 1;
                    const char *comma = memchr(tag + 4, ',', (size_t)(len - 4));
                    int plen = comma ? (int)(comma - (tag + 4)) : len - 4;
                    snprintf(path, sizeof path, "%.*s", plen < 127 ? plen : 127, tag + 4);
                    if (comma) k = (float)atof(comma + 1);
                    if (k <= 0) k = 1;
                    const Texture2D *tex = GuiDraw_Texture(path);
                    float h = px * st.mul * k;
                    add_atom(r, (Atom){ .start = i, .len = 0, .color = st.color, .px = h, .img = tex, .w = tex ? h * (float)tex->width / (float)tex->height : h });
                }
                else ok = false;
                if (ok) {
                    if (push && depth < 8) stack[depth++] = before;
                    i += len + 2;
                    continue;
                }
            }
        }
        // plain text up to the next tag, space or newline
        int j = i;
        if (text[j] == '\n') { add_atom(r, (Atom){ .start = j, .len = 0, .newline = true, .px = px * st.mul, .color = st.color }); i++; continue; }
        if (text[j] == ' ') {
            while (text[j] == ' ') j++;
            add_atom(r, (Atom){ .start = i, .len = j - i, .color = st.color, .px = px * st.mul, .space = true, .bold = st.bold, .under = st.under, .strike = st.strike });
            i = j;
            continue;
        }
        j++;
        while (text[j] && text[j] != ' ' && text[j] != '\n' && text[j] != '[') j++;
        if (text[j] == '[' && text[j + 1] == '[') {}     // the pair is the next atom
        add_atom(r, (Atom){ .start = i, .len = j - i, .color = st.color, .px = px * st.mul, .bold = st.bold, .under = st.under, .strike = st.strike });
        i = j;
    }
    // widths
    for (int i = 0; i < r->n; i++) {
        Atom *a = &r->atoms[i];
        if (a->img || a->newline) continue;
        a->w = GuiDraw_TextWidth(font, a->px, text + a->start, a->len) + (a->bold ? a->px * 0.04f : 0);
    }
    (void)max_w; (void)wrap;
}

static void layout(Rich *r, const char *font, float max_w, bool wrap) {
    (void)font;
    r->line_n = 0;
    r->width = r->height = 0;
    float x = 0, lw = 0, lh = 0;
    int line = 0, lines_open = 1;
    r->lines[0] = (RLine){ 0 };
    for (int i = 0; i < r->n; i++) {
        Atom *a = &r->atoms[i];
        float ah = a->px * LINE_GAP;
        if (a->newline) {
            r->lines[line].w = lw; r->lines[line].h = lh > 0 ? lh : ah;
            if (line + 1 < MAX_RICH_LINES) { line++; lines_open++; r->lines[line] = (RLine){ 0 }; }
            x = lw = lh = 0;
            a->line = line - 1 >= 0 ? line - 1 : 0;
            continue;
        }
        if (wrap && !a->space && x > 0 && x + a->w > max_w && line + 1 < MAX_RICH_LINES) {
            // trim the spaces ending the line
            float trim = 0;
            for (int k = i - 1; k >= 0 && r->atoms[k].line == line && r->atoms[k].space; k--) trim += r->atoms[k].w;
            r->lines[line].w = lw - trim; r->lines[line].h = lh;
            line++; lines_open++;
            r->lines[line] = (RLine){ 0 };
            x = lw = lh = 0;
        }
        if (wrap && a->space && x == 0) { a->line = line; a->x = 0; a->w = 0; continue; }     // none at the start of a wrapped line
        a->line = line;
        a->x = x;
        x += a->w;
        lw = x;
        lh = fmaxf(lh, ah);
    }
    r->lines[line].w = lw;
    r->lines[line].h = lh > 0 ? lh : (r->n ? r->atoms[r->n - 1].px * LINE_GAP : 0);
    r->line_n = lines_open;
    float y = 0;
    for (int i = 0; i < r->line_n; i++) {
        if (r->lines[i].h <= 0) r->lines[i].h = r->n ? r->atoms[0].px * LINE_GAP : 0;
        r->lines[i].y = y;
        y += r->lines[i].h;
        r->width = fmaxf(r->width, r->lines[i].w);
    }
    r->height = y;
}

static Rich *scratch(void) { static Rich r; return &r; }

Vector2 GuiRich_Measure(const char *font, float px, const char *text, bool wrap, float max_w) {
    Rich *r = scratch();
    parse(r, text, font, px, WHITE, max_w, wrap);
    layout(r, font, max_w, wrap);
    return (Vector2){ r->width, r->height };
}

void GuiRich_Draw(Rectangle rc, const char *text, const char *font, float px, Color base, int align, int valign, bool wrap, bool shadow) {
    if (!text || !text[0] || px < 3) return;
    Rich *r = scratch();
    parse(r, text, font, px, base, rc.width, wrap);
    layout(r, font, rc.width, wrap);
    float oy = valign == GUI_ALIGN_CENTER ? rc.y + (rc.height - r->height) * 0.5f : valign == GUI_ALIGN_END ? rc.y + rc.height - r->height : rc.y;
    for (int i = 0; i < r->n; i++) {
        const Atom *a = &r->atoms[i];
        if (a->newline || a->w <= 0 || a->line >= r->line_n) continue;
        const RLine *ln = &r->lines[a->line];
        float lx = align == GUI_ALIGN_CENTER ? rc.x + (rc.width - ln->w) * 0.5f : align == GUI_ALIGN_END ? rc.x + rc.width - ln->w : rc.x;
        float x = lx + a->x, y = oy + ln->y + 0.8f * (ln->h / LINE_GAP - a->px);
        Color c = (Color){ a->color.r, a->color.g, a->color.b, (unsigned char)(a->color.a * base.a / 255) };
        if (a->img) {
            DrawTexturePro(*a->img, (Rectangle){ 0, 0, (float)a->img->width, (float)a->img->height },
                           (Rectangle){ x, y, a->w, a->px }, (Vector2){ 0 }, 0, (Color){ 255, 255, 255, c.a });
            continue;
        }
        if (a->space && (a->under || a->strike)) {
            float th = fmaxf(1, a->px / 14);
            if (a->under) DrawRectangleRec((Rectangle){ x, y + a->px * 1.02f, a->w, th }, c);
            if (a->strike) DrawRectangleRec((Rectangle){ x, y + a->px * 0.55f, a->w, th }, c);
        }
        if (a->space) continue;
        const Font *f = GuiDraw_Font(font, a->px);
        if (!f) continue;
        Vector2 at = { x, y };
        if (shadow) {
            float o = fmaxf(1, a->px / 14);
            Color sh = { 0, 0, 0, (unsigned char)(c.a * 0.7f) };
            GuiDraw_Line(f, text + a->start, a->len, (Vector2){ at.x + o, at.y + o }, a->px, sh);
        }
        GuiDraw_Line(f, text + a->start, a->len, at, a->px, c);
        if (a->bold) GuiDraw_Line(f, text + a->start, a->len, (Vector2){ at.x + a->px * 0.04f, at.y }, a->px, c);
        float th = fmaxf(1, a->px / 14);
        if (a->under) DrawRectangleRec((Rectangle){ x, at.y + a->px * 1.02f, a->w, th }, c);
        if (a->strike) DrawRectangleRec((Rectangle){ x, at.y + a->px * 0.55f, a->w, th }, c);
    }
}
