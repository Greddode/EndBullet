#include "gui/gui_internal.h"
#include "engine/accessibility.h"
#include "engine/assets.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "eb_platform.h"
#include "gui_font.h"            // the built-in font (Inter), generated from engine/fonts
#include <math.h>
#include <stdio.h>
#include <string.h>

// Drawing the UI (gui.h): fonts and pictures, loaded when first drawn and kept.

static char root[512];

void Gui_SetRoot(const char *folder) { snprintf(root, sizeof root, "%s", folder ? folder : ""); }

static const char *full_path(const char *name) {
    static char out[1024];
    const char *rel = Assets_Resolve(root, name);
    if (!rel) return NULL;
    bool absolute = rel[0] == '/' || rel[0] == '\\' || (rel[0] && rel[1] == ':');
    if (absolute || !root[0]) snprintf(out, sizeof out, "%s", rel);
    else snprintf(out, sizeof out, "%s/%s", root, rel);
    return out;
}

// ---------- Fonts ----------

#define FONT_SLOTS 48
typedef struct { char name[128]; int px; Font font; bool ok, loaded; unsigned used; } FontSlot;
static FontSlot fonts[FONT_SLOTS];
static unsigned font_clock;
static int codepoints[191];                 // Latin-1's printable ones: 32..126, 160..255

static Font load_font(const char *name, int px, bool *ok) {
    if (!codepoints[0]) {
        int n = 0;
        for (int c = 32; c <= 126; c++) codepoints[n++] = c;
        for (int c = 160; c <= 255; c++) codepoints[n++] = c;
    }
    Font f = { 0 };
    *ok = false;
    int quiet = RLC_TraceLogLevel();                // a line per size loaded would fill the log
    SetTraceLogLevel(LOG_ERROR);
    if (name[0]) {
        const char *path = full_path(name);
        size_t size = 0;
        unsigned char *data = path ? VirtualFiles_ReadFile(path, &size) : NULL;
        if (data) {
            const char *ext = strrchr(path, '.');
            f = LoadFontFromMemory(ext ? ext : ".ttf", data, (int)size, px, codepoints, 191);
            VirtualFiles_Free(data);
        }
        if (f.texture.id) *ok = true;
    }
    bool fell_back = name[0] && !f.texture.id;
    if (!f.texture.id) {
        f = LoadFontFromMemory(".ttf", gui_font, (int)gui_font_size, px, codepoints, 191);
        *ok = f.texture.id != 0;
    }
    SetTraceLogLevel(quiet);
    if (fell_back) Log_Warning("UI: could not load the font %s; using the built-in one", name);
    if (f.texture.id) SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
    return f;
}

// The font at a pixel size, or NULL before there is a window (then sizes are estimated)
static const Font *font_at(const char *name, float px_f) {
    if (!IsWindowReady()) return NULL;
    int px = (int)lroundf(px_f);
    if (px > 24) px = (px + 1) & ~1;               // big sizes in steps of 2: fewer fonts to load while resizing
    px = px < 6 ? 6 : px > 300 ? 300 : px;
    if (!name) name = "";
    FontSlot *free_slot = NULL, *oldest = &fonts[0];
    for (int i = 0; i < FONT_SLOTS; i++) {
        FontSlot *s = &fonts[i];
        if (s->loaded && s->px == px && strcmp(s->name, name) == 0) { s->used = ++font_clock; return s->ok ? &s->font : NULL; }
        if (!s->loaded && !free_slot) free_slot = s;
        if (s->used < oldest->used) oldest = s;
    }
    FontSlot *s = free_slot ? free_slot : oldest;
    if (s->loaded && s->ok) UnloadFont(s->font);
    snprintf(s->name, sizeof s->name, "%s", name);
    s->px = px;
    s->font = load_font(name, px, &s->ok);
    s->loaded = true;
    s->used = ++font_clock;
    return s->ok ? &s->font : NULL;
}

// ---------- Pictures ----------

#define TEX_SLOTS 64
typedef struct { char name[128]; Texture2D tex; bool ok, loaded; long mtime; unsigned used; } TexSlot;
static TexSlot texs[TEX_SLOTS];
static unsigned tex_clock;
static double next_check;

static const Texture2D *texture(const char *name) {
    if (!name || !name[0] || !IsWindowReady()) return NULL;
    bool check = GetTime() >= next_check;            // files changed on disk: load them again
    TexSlot *free_slot = NULL, *oldest = &texs[0];
    for (int i = 0; i < TEX_SLOTS; i++) {
        TexSlot *s = &texs[i];
        if (s->loaded && strcmp(s->name, name) == 0) {
            if (check) {
                const char *p = full_path(name);
                long t = p ? VirtualFiles_ModTime(p) : 0;
                if (t != s->mtime) { if (s->ok) UnloadTexture(s->tex); s->loaded = false; free_slot = s; break; }
            }
            s->used = ++tex_clock;
            return s->ok ? &s->tex : NULL;
        }
        if (!s->loaded && !free_slot) free_slot = s;
        if (s->used < oldest->used) oldest = s;
    }
    TexSlot *s = free_slot ? free_slot : oldest;
    if (s->loaded && s->ok) UnloadTexture(s->tex);
    snprintf(s->name, sizeof s->name, "%s", name);
    const char *p = full_path(name);
    s->ok = false;
    s->mtime = p ? VirtualFiles_ModTime(p) : 0;
    if (p && VirtualFiles_Exists(p)) {
        s->tex = LoadTexture(p);
        s->ok = s->tex.id != 0;
        if (s->ok) { GenTextureMipmaps(&s->tex); SetTextureFilter(s->tex, TEXTURE_FILTER_TRILINEAR); }
    }
    s->loaded = true;
    s->used = ++tex_clock;
    return s->ok ? &s->tex : NULL;
}

void Gui_FreeResources(void) {
    for (int i = 0; i < FONT_SLOTS; i++) if (fonts[i].loaded && fonts[i].ok) UnloadFont(fonts[i].font);
    for (int i = 0; i < TEX_SLOTS; i++) if (texs[i].loaded && texs[i].ok) UnloadTexture(texs[i].tex);
    memset(fonts, 0, sizeof fonts);
    memset(texs, 0, sizeof texs);
}

// ---------- Text ----------

#define LINE_GAP 1.2f            // line height, times the text size
#define MAX_LINES 64

typedef struct { const char *start; int len; float w; } Line;

static float measure(const Font *f, float px, const char *s, int len) {
    char buf[600];
    if (len > (int)sizeof buf - 1) len = (int)sizeof buf - 1;
    memcpy(buf, s, (size_t)len);
    buf[len] = 0;
    if (!f) {                                        // no window: an estimate
        int n = 0;
        for (int i = 0; i < len; i++) if (((unsigned char)buf[i] & 0xC0) != 0x80) n++;
        return 0.55f * px * (float)n;
    }
    return MeasureTextEx(*f, buf, px, 0).x;
}

// Splits text into lines at '\n', and at spaces to fit max_w when wrapping
static int split_lines(const Font *f, float px, const char *text, bool wrap, float max_w, Line *out) {
    int n = 0;
    const char *p = text;
    while (n < MAX_LINES) {
        const char *end = strchr(p, '\n');
        int len = end ? (int)(end - p) : (int)strlen(p);
        if (!wrap || measure(f, px, p, len) <= max_w) {
            out[n++] = (Line){ p, len, measure(f, px, p, len) };
        } else {                                     // greedy, word by word
            int start = 0;
            while (start < len && n < MAX_LINES) {
                int best = -1;
                for (int i = start; i <= len; i++) {
                    if (i < len && p[i] != ' ') continue;
                    if (measure(f, px, p + start, i - start) <= max_w || best < 0) best = i;
                    else break;
                }
                if (best <= start) {                 // one word wider than the line
                    best = start;
                    while (best < len && p[best] != ' ') best++;
                }
                out[n++] = (Line){ p + start, best - start, measure(f, px, p + start, best - start) };
                start = best;
                while (start < len && p[start] == ' ') start++;
            }
        }
        if (!end) break;
        p = end + 1;
    }
    return n;
}

static Vector2 text_size(const char *font, float size, float scale, const char *text, bool wrap, float max_w_units) {
    float px = size * scale * Accessibility_TextScale();
    const Font *f = font_at(font, px);
    Line lines[MAX_LINES];
    int n = split_lines(f, px, text, wrap, max_w_units * scale, lines);
    float w = 0;
    for (int i = 0; i < n; i++) w = fmaxf(w, lines[i].w);
    float h = n ? px + (float)(n - 1) * px * LINE_GAP : 0;
    return (Vector2){ w / scale, h / scale };
}

static void draw_line(const Font *f, const char *s, int len, Vector2 at, float px, Color c) {
    char buf[600];
    if (len > (int)sizeof buf - 1) len = (int)sizeof buf - 1;
    memcpy(buf, s, (size_t)len);
    buf[len] = 0;
    DrawTextEx(*f, buf, (Vector2){ floorf(at.x + 0.5f), floorf(at.y + 0.5f) }, px, 0, c);
}

static void text_in(Rectangle r, const char *text, const char *font, float px, Color c, int align, int valign, bool wrap, bool shadow) {
    if (!text || !text[0] || px < 3) return;
    const Font *f = font_at(font, px);
    if (!f) return;
    Line lines[MAX_LINES];
    int n = split_lines(f, px, text, wrap, r.width, lines);
    float h = px + (float)(n - 1) * px * LINE_GAP;
    float y = valign == GUI_ALIGN_CENTER ? r.y + (r.height - h) * 0.5f : valign == GUI_ALIGN_END ? r.y + r.height - h : r.y;
    for (int i = 0; i < n; i++, y += px * LINE_GAP) {
        float x = align == GUI_ALIGN_CENTER ? r.x + (r.width - lines[i].w) * 0.5f : align == GUI_ALIGN_END ? r.x + r.width - lines[i].w : r.x;
        if (shadow) {
            float o = fmaxf(1, px / 14);
            draw_line(f, lines[i].start, lines[i].len, (Vector2){ x + o, y + o }, px, (Color){ 0, 0, 0, (unsigned char)(c.a * 0.7f) });
        }
        draw_line(f, lines[i].start, lines[i].len, (Vector2){ x, y }, px, c);
    }
}

// ---------- Content sizes ----------

Vector2 GuiDraw_ContentMin(const World *world, GuiIds *g, Entity entity, float scale) {
    if (scale <= 0) scale = 1;
    const CLabel *l = Gui_Get(world, entity, g->label);
    if (l && l->rich) {
        const CControl *c = Gui_Get(world, entity, g->control);
        Vector2 sz = GuiRich_Measure(l->font, l->size * scale * Accessibility_TextScale(), l->text, l->wrap, (l->wrap && c ? c->rect.width : 1e9f) * scale);
        return (Vector2){ l->wrap ? 0 : sz.x / scale, sz.y / scale };
    }
    if (l) {
        if (!l->wrap) return text_size(l->font, l->size, scale, l->text, false, 0);
        const CControl *c = Gui_Get(world, entity, g->control);
        Vector2 s = text_size(l->font, l->size, scale, l->text, true, c ? c->rect.width : 100);
        return (Vector2){ 0, s.y };
    }
    const CButton *b = Gui_Get(world, entity, g->button);
    if (b) {
        Vector2 s = text_size(b->font, b->size, scale, b->text, false, 0);
        return (Vector2){ s.x + 24, fmaxf(s.y, b->size) + 12 };
    }
    const CTextBox *t = Gui_Get(world, entity, g->textbox);
    if (t) return (Vector2){ t->size * 4, t->size + 12 };
    const CCheckBox *cb = Gui_Get(world, entity, g->checkbox);
    if (cb) {
        Vector2 s = text_size(cb->font, cb->size, scale, cb->text, false, 0);
        return (Vector2){ cb->size + (s.x > 0 ? 8 + s.x : 0), fmaxf(cb->size, s.y) + 4 };
    }
    if (Gui_Get(world, entity, g->slider)) return (Vector2){ 40, 16 };
    const CDropdown *dd = Gui_Get(world, entity, g->dropdown);
    if (dd) return (Vector2){ dd->size * 6 + 40, fmaxf(dd->item_height, dd->size + 14) };
    const CListBox *lbx = Gui_Get(world, entity, g->listbox);
    if (lbx) return (Vector2){ 80, lbx->item_height * 2 + 4 };
    const CTabs *tbx = Gui_Get(world, entity, g->tabs);
    if (tbx) return (Vector2){ 80, tbx->bar_height + 24 };
    const CProgressBar *pb = Gui_Get(world, entity, g->progress);
    if (pb) return (Vector2){ 40, pb->show_percent ? pb->size + 6 : 8 };
    const CImage *im = Gui_Get(world, entity, g->image);
    if (im && im->stretch == GUI_IMAGE_CENTER) {
        const Texture2D *tex = texture(im->path);
        if (tex) return (Vector2){ (float)tex->width, (float)tex->height };
    }
    return (Vector2){ 0, 0 };
}

// ---------- Elements ----------

static Color tint(Color a, Color m) {
    return (Color){ (unsigned char)(a.r * m.r / 255), (unsigned char)(a.g * m.g / 255),
                    (unsigned char)(a.b * m.b / 255), (unsigned char)(a.a * m.a / 255) };
}
static Color fade(Color c, float k) { c.a = (unsigned char)(c.a * k); return c; }

static void box(Rectangle r, Color fill, Color line, float border, float radius) {
    if (r.width <= 0 || r.height <= 0) return;
    float rn = radius > 0 ? fminf(1, 2 * radius / fminf(r.width, r.height)) : 0;
    if (fill.a) { if (rn > 0) DrawRectangleRounded(r, rn, 8, fill); else DrawRectangleRec(r, fill); }
    if (border > 0 && line.a) {
        if (rn > 0) DrawRectangleRoundedLinesEx(r, rn, 8, border, line);
        else DrawRectangleLinesEx(r, border, line);
    }
}

static void scissor(Rectangle r) {
    int x = (int)floorf(r.x), y = (int)floorf(r.y);
    int w = (int)ceilf(r.x + r.width) - x, h = (int)ceilf(r.y + r.height) - y;
    BeginScissorMode(x, y, w > 0 ? w : 0, h > 0 ? h : 0);
}

static Rectangle clip_and(Rectangle a, Rectangle b) {
    float l = fmaxf(a.x, b.x), t = fmaxf(a.y, b.y);
    float r = fminf(a.x + a.width, b.x + b.width), btm = fminf(a.y + a.height, b.y + b.height);
    return (Rectangle){ l, t, fmaxf(0, r - l), fmaxf(0, btm - t) };
}

// A picture cut into nine parts: the corners keep their size (times scale), the edges and the
// middle stretch. l, tp, rt, b: the corners' size in the picture, pixels.
void GuiDraw_NinePatch(const Texture2D *tex, float l, float tp, float rt, float b, Rectangle dst, float scale, Color c) {
    float tw = (float)tex->width, th = (float)tex->height;
    l = fminf(l, tw * 0.5f); rt = fminf(rt, tw * 0.5f); tp = fminf(tp, th * 0.5f); b = fminf(b, th * 0.5f);
    float dl = l * scale, dr = rt * scale, dt = tp * scale, db = b * scale;
    if (dl + dr > dst.width)  { float k = dst.width / (dl + dr);   dl *= k; dr *= k; }
    if (dt + db > dst.height) { float k = dst.height / (dt + db);  dt *= k; db *= k; }
    float sx[4] = { 0, l, tw - rt, tw }, sy[4] = { 0, tp, th - b, th };
    float dx[4] = { dst.x, dst.x + dl, dst.x + dst.width - dr, dst.x + dst.width };
    float dy[4] = { dst.y, dst.y + dt, dst.y + dst.height - db, dst.y + dst.height };
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++) {
            Rectangle src = { sx[i], sy[j], sx[i + 1] - sx[i], sy[j + 1] - sy[j] };
            Rectangle to = { dx[i], dy[j], dx[i + 1] - dx[i], dy[j + 1] - dy[j] };
            if (src.width <= 0 || src.height <= 0 || to.width <= 0 || to.height <= 0) continue;
            DrawTexturePro(*tex, src, to, (Vector2){ 0 }, 0, c);
        }
}

void GuiDraw_Style(const ThemeStyle *st, Rectangle r, Color m, float s) {
    if (st->texture[0]) {
        const Texture2D *tex = texture(st->texture);
        if (tex) {
            GuiDraw_NinePatch(tex, st->patch_left, st->patch_top, st->patch_right, st->patch_bottom, r, s, tint(st->tint, m));
            return;
        }
    }
    box(r, tint(st->fill, m), tint(st->border, m), st->border_width > 0 ? fmaxf(1, st->border_width * s) : 0, st->radius * s);
}

static void draw_image(const CImage *im, Rectangle r, Rectangle clip, Color m, float scale) {
    const Texture2D *tex = texture(im->path);
    Color c = tint(im->tint, m);
    if (!tex) {                                       // a missing picture shows where it would be
        if (im->path[0]) {
            DrawRectangleRec(r, fade((Color){ 200, 60, 160, 255 }, 0.25f * m.a / 255.0f));
            DrawRectangleLinesEx(r, 1, fade((Color){ 230, 80, 190, 255 }, m.a / 255.0f));
        }
        return;
    }
    float tw = (float)tex->width, th = (float)tex->height;
    Rectangle src = { 0, 0, tw, th }, dst = r;
    switch (im->stretch) {
    case GUI_IMAGE_KEEP_ASPECT: {
        float k = fminf(r.width / tw, r.height / th);
        dst = (Rectangle){ r.x + (r.width - tw * k) * 0.5f, r.y + (r.height - th * k) * 0.5f, tw * k, th * k };
        break;
    }
    case GUI_IMAGE_COVER: {
        float k = fmaxf(r.width / tw, r.height / th);
        float sw = r.width / k, sh = r.height / k;
        src = (Rectangle){ (tw - sw) * 0.5f, (th - sh) * 0.5f, sw, sh };
        break;
    }
    case GUI_IMAGE_TILE: {
        scissor(clip_and(clip, r));
        float w = tw * scale, h = th * scale;
        if (w < 1 || h < 1) break;
        for (float y = r.y; y < r.y + r.height; y += h)
            for (float x = r.x; x < r.x + r.width; x += w)
                DrawTexturePro(*tex, src, (Rectangle){ x, y, w, h }, (Vector2){ 0 }, 0, c);
        scissor(clip);
        return;
    }
    case GUI_IMAGE_CENTER:
        dst = (Rectangle){ r.x + (r.width - tw * scale) * 0.5f, r.y + (r.height - th * scale) * 0.5f, tw * scale, th * scale };
        break;
    case GUI_IMAGE_NINE_PATCH:
        GuiDraw_NinePatch(tex, im->patch_left, im->patch_top, im->patch_right, im->patch_bottom, r, scale, c);
        return;
    default: break;
    }
    DrawTexturePro(*tex, src, dst, (Vector2){ 0 }, 0, c);
}

// The player's high-contrast option: white on black with yellow marks
static const Theme *contrast_theme(void) {
    static Theme t;
    static bool made;
    if (made) return &t;
    made = true;
    Theme_Defaults(&t);
    Color black = { 0, 0, 0, 255 }, white = { 255, 255, 255, 255 }, yellow = { 255, 230, 0, 255 };
    t.text = t.text_selected = white;
    t.text_dim = (Color){ 210, 210, 210, 255 };
    t.accent = yellow;
    ThemeStyle *plain[] = { &t.panel, &t.popup, &t.button, &t.button_disabled, &t.field, &t.check_box, &t.slider_track, &t.progress_back, &t.tab, &t.scroll_track };
    for (size_t i = 0; i < sizeof plain / sizeof *plain; i++) { plain[i]->fill = black; plain[i]->border = white; plain[i]->border_width = 2; }
    t.button_disabled.border = (Color){ 130, 130, 130, 255 };
    ThemeStyle *lit[] = { &t.button_hover, &t.button_pressed, &t.field_focus, &t.item_hover, &t.item_selected, &t.tab_active };
    for (size_t i = 0; i < sizeof lit / sizeof *lit; i++) { lit[i]->fill = (Color){ 0, 0, 120, 255 }; lit[i]->border = yellow; lit[i]->border_width = 3; }
    t.slider_fill.fill = t.slider_grab.fill = t.progress_fill.fill = t.scroll_grab.fill = yellow;
    t.progress_fill.fill = (Color){ 0, 90, 200, 255 };       // the percentage is white on it
    t.focus.border = yellow;
    t.focus.border_width = 4;
    return &t;
}

const Theme *GuiTheme_Of(const World *world, GuiIds *g, Entity canvas) {
    if (Accessibility_HighContrast()) return contrast_theme();
    const CCanvas *cv = canvas ? Gui_Get(world, canvas, g->canvas) : NULL;
    return cv && cv->theme[0] ? Gui_Theme(cv->theme) : NULL;
}

// A widget's box for a state: the theme's, with the widget's own colours / shape where its
// Style says so (and the widget's own fields entirely when there is no theme)
typedef struct { const Theme *th; bool colors, font, boxes; } Look;

static Look look_of(const World *world, GuiIds *g, const GuiItem *it, const Theme *th) {
    if (Accessibility_HighContrast()) return (Look){ th, true, false, true };   // the game's own colours give way
    const CStyle *st = Gui_Get(world, it->e, g->style);
    return (Look){ th, th && !(st && st->own_colors), th && !(st && st->own_font), th && !(st && st->own_boxes) };
}

static ThemeStyle resolve(const Look *lk, const ThemeStyle *themed, Color own_fill, Color own_border, float own_bw, float own_radius) {
    ThemeStyle s = { .tint = { 255, 255, 255, 255 } };
    if (themed) s = *themed;
    if (!lk->colors) { s.fill = own_fill; s.border = own_border; }
    if (!lk->boxes)  { s.border_width = own_bw; s.radius = own_radius; s.texture[0] = 0; }
    return s;
}

static const char *font_of(const Look *lk, const char *own) { return lk->font && lk->th->font[0] ? lk->th->font : own; }

static void draw_item(const World *world, GuiIds *g, const GuiItem *it, const Theme *th) {
    Rectangle r = it->screen;
    float s = it->scale;
    Color m = it->modulate;
    if (m.a == 0) return;
    scissor(it->clip);
    Look lk = look_of(world, g, it, th);
    const CPanel *p = Gui_Get(world, it->e, g->panel);
    if (p) {
        ThemeStyle st = resolve(&lk, lk.th ? &lk.th->panel : NULL, p->color, p->border_color, p->border, p->radius);
        GuiDraw_Style(&st, r, m, s);
    }
    const CImage *im = Gui_Get(world, it->e, g->image);
    if (im) draw_image(im, r, it->clip, m, s);
    const CProgressBar *pb = Gui_Get(world, it->e, g->progress);
    if (pb) {
        float range = pb->max - pb->min, t = range != 0 ? (pb->value - pb->min) / range : 0;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        float rad = fminf(4 * s, r.height * 0.5f);
        ThemeStyle back = resolve(&lk, lk.th ? &lk.th->progress_back : NULL, pb->back_color, (Color){ 0 }, 0, rad / s);
        ThemeStyle fill = resolve(&lk, lk.th ? &lk.th->progress_fill : NULL, pb->fill_color, (Color){ 0 }, 0, rad / s);
        GuiDraw_Style(&back, r, m, s);
        if (t > 0) {
            Rectangle fr = { r.x, r.y, r.width * t, r.height };
            fill.radius = fminf(fill.radius, fr.width * 0.5f / s);
            GuiDraw_Style(&fill, fr, m, s);
        }
        if (pb->show_percent) {
            char pct[16];
            snprintf(pct, sizeof pct, "%d%%", (int)lroundf(t * 100));
            GuiDraw_Text(r, pct, lk.font ? lk.th->font : "", pb->size * s * Accessibility_TextScale(), tint(lk.colors ? lk.th->text : pb->text_color, m), GUI_ALIGN_CENTER, GUI_ALIGN_CENTER, false, false);
        }
    }
    const CButton *b = Gui_Get(world, it->e, g->button);
    if (b) {
        bool down = b->held || (b->toggle && b->on);
        Color own = b->disabled ? fade(b->color, 0.5f) : down ? b->pressed_color : b->hovered ? b->hover_color : b->color;
        const ThemeStyle *ts = !lk.th ? NULL : b->disabled ? &lk.th->button_disabled : down ? &lk.th->button_pressed : b->hovered ? &lk.th->button_hover : &lk.th->button;
        ThemeStyle st = resolve(&lk, ts, own, (Color){ 255, 255, 255, 28 }, 1, b->radius);
        if (!lk.th) { st = (ThemeStyle){ .fill = own, .border = { 255, 255, 255, 28 }, .border_width = 1, .radius = b->radius }; }
        GuiDraw_Style(&st, r, m, s);
        Color tc = lk.colors ? lk.th->text : b->text_color;
        if (b->disabled) tc = fade(tc, 0.5f);
        Rectangle tr = r;
        if (b->held) tr.y += fmaxf(1, s);
        GuiDraw_Text(tr, b->text, font_of(&lk, b->font), b->size * s * Accessibility_TextScale(), tint(tc, m), GUI_ALIGN_CENTER, GUI_ALIGN_CENTER, false, false);
    }
    const CTextBox *t = Gui_Get(world, it->e, g->textbox);
    if (t) {
        Color accent = lk.colors ? lk.th->accent : (Color){ 110, 170, 255, 255 };
        const ThemeStyle *ts = !lk.th ? NULL : t->focused ? &lk.th->field_focus : &lk.th->field;
        ThemeStyle st;
        if (lk.th) st = resolve(&lk, ts, t->color, t->focused ? accent : t->border_color, t->focused ? 2.0f : 1.0f, 4.0f);
        else st = (ThemeStyle){ .fill = t->color, .border = t->focused ? accent : t->border_color, .border_width = t->focused ? fmaxf(2, 1.5f) : 1, .radius = 4 };
        GuiDraw_Style(&st, r, m, s);
        Color tcol = lk.colors ? lk.th->text : t->text_color;
        float pad = 8 * s, px = t->size * s * Accessibility_TextScale();
        Rectangle in = { r.x + pad, r.y, r.width - 2 * pad, r.height };
        const Font *f = font_at(font_of(&lk, t->font), px);
        char shown[600];
        if (t->secret) {
            int n = 0;
            for (const char *c = t->text; *c && n < (int)sizeof shown - 1; c++) if (((unsigned char)*c & 0xC0) != 0x80) shown[n++] = '*';
            shown[n] = 0;
        } else snprintf(shown, sizeof shown, "%s", t->text);
        if (f) {
            scissor(clip_and(it->clip, in));
            float y = r.y + (r.height - px) * 0.5f;
            if (!shown[0] && t->placeholder[0]) {
                draw_line(f, t->placeholder, (int)strlen(t->placeholder), (Vector2){ in.x, y }, px, tint(fade(tcol, 0.45f), m));
            }
            int caret_bytes = t->focused ? GuiInput_Caret() : (int)strlen(t->text);
            if (t->secret) {                         // its caret, counted in stars
                int n = 0;
                for (int i = 0; i < caret_bytes && t->text[i]; i++) if (((unsigned char)t->text[i] & 0xC0) != 0x80) n++;
                caret_bytes = n;
            }
            float cx = measure(f, px, shown, caret_bytes);
            float shift = cx > in.width - 2 ? cx - (in.width - 2) : 0;   // keep the caret in sight
            if (shown[0]) draw_line(f, shown, (int)strlen(shown), (Vector2){ in.x - shift, y }, px, tint(tcol, m));
            if (t->focused && fmodf(GuiInput_Blink(), 1.0f) < 0.55f)
                DrawRectangleRec((Rectangle){ floorf(in.x - shift + cx + 0.5f), y, fmaxf(1, s * 1.2f), px }, tint(tcol, m));
            scissor(it->clip);
        }
    }
    const CCheckBox *cb = Gui_Get(world, it->e, g->checkbox);
    if (cb) {
        float k = cb->disabled ? 0.5f : 1;
        float bs = cb->size * s;
        Rectangle br = { r.x, r.y + (r.height - bs) * 0.5f, bs, bs };
        ThemeStyle st = resolve(&lk, lk.th ? &lk.th->check_box : NULL, cb->box_color, (Color){ 255, 255, 255, 70 }, 1, 3);
        if (!lk.th) st = (ThemeStyle){ .fill = cb->box_color, .border = { 255, 255, 255, 70 }, .border_width = 1, .radius = 3 };
        st.fill = fade(st.fill, k); st.border = fade(st.border, k);
        GuiDraw_Style(&st, br, m, s);
        if (cb->checked) {
            float in = bs * 0.24f;
            Color mark = lk.colors ? lk.th->accent : cb->check_color;
            box((Rectangle){ br.x + in, br.y + in, bs - 2 * in, bs - 2 * in }, tint(fade(mark, k), m), (Color){ 0 }, 0, 2 * s);
        }
        Rectangle tr = { br.x + bs + 8 * s, r.y, r.width - bs - 8 * s, r.height };
        GuiDraw_Text(tr, cb->text, font_of(&lk, cb->font), cb->size * s * Accessibility_TextScale(), tint(fade(lk.colors ? lk.th->text : cb->text_color, k), m), GUI_ALIGN_BEGIN, GUI_ALIGN_CENTER, false, false);
    }
    const CSlider *sl = Gui_Get(world, it->e, g->slider);
    if (sl) {
        float k = sl->disabled ? 0.5f : 1;
        float grab = r.height * 0.5f, thick = fmaxf(3, r.height * 0.25f);
        float range = sl->max - sl->min, t01 = range != 0 ? (sl->value - sl->min) / range : 0;
        t01 = t01 < 0 ? 0 : t01 > 1 ? 1 : t01;
        Rectangle track = { r.x + grab, r.y + (r.height - thick) * 0.5f, fmaxf(0, r.width - 2 * grab), thick };
        ThemeStyle tk = resolve(&lk, lk.th ? &lk.th->slider_track : NULL, sl->track_color, (Color){ 0 }, 0, thick * 0.5f / s);
        ThemeStyle fl = resolve(&lk, lk.th ? &lk.th->slider_fill : NULL, sl->fill_color, (Color){ 0 }, 0, thick * 0.5f / s);
        if (!lk.th) { tk = (ThemeStyle){ .fill = sl->track_color, .radius = thick * 0.5f / s }; fl = (ThemeStyle){ .fill = sl->fill_color, .radius = thick * 0.5f / s }; }
        tk.fill = fade(tk.fill, k); fl.fill = fade(fl.fill, k);
        GuiDraw_Style(&tk, track, m, s);
        GuiDraw_Style(&fl, (Rectangle){ track.x, track.y, track.width * t01, thick }, m, s);
        Color gc = lk.colors ? lk.th->slider_grab.fill : sl->grab_color;
        const Texture2D *gt = lk.th && lk.boxes && lk.th->slider_grab.texture[0] ? texture(lk.th->slider_grab.texture) : NULL;
        if (gt) {
            float d = grab * 1.6f;
            DrawTexturePro(*gt, (Rectangle){ 0, 0, (float)gt->width, (float)gt->height },
                           (Rectangle){ track.x + track.width * t01 - d * 0.5f, r.y + r.height * 0.5f - d * 0.5f, d, d }, (Vector2){ 0 }, 0, tint(fade(lk.th->slider_grab.tint, k), m));
        } else DrawCircleV((Vector2){ track.x + track.width * t01, r.y + r.height * 0.5f }, grab * 0.8f, tint(fade(gc, k), m));
    }
    const CLabel *l = Gui_Get(world, it->e, g->label);
    if (l) {
        Color lc = l->color;
        if (Accessibility_HighContrast()) lc = (Color){ 255, 255, 255, lc.a };
        else if (lk.th && lk.colors && lc.r == 255 && lc.g == 255 && lc.b == 255) lc = (Color){ lk.th->text.r, lk.th->text.g, lk.th->text.b, lc.a };   // a default-white label takes the theme's text colour
        const char *lf = lk.font && lk.th && lk.th->font[0] ? lk.th->font : l->font;
        if (l->rich) GuiRich_Draw(r, l->text, lf, l->size * s * Accessibility_TextScale(), tint(lc, m), l->align, l->valign, l->wrap, l->shadow);
        else GuiDraw_Text(r, l->text, lf, l->size * s * Accessibility_TextScale(), tint(lc, m), l->align, l->valign, l->wrap, l->shadow);
    }
    GuiWidgets_Draw(world, g, it, th ? th : Gui_Theme(""));
}

void Gui_DrawAt(World *world, Rectangle screen, float zoom) {
    if (screen.width < 16 || screen.height < 16) return;       // no room yet (a view still opening)
    Gui_LayoutAt(world, screen, zoom);
    GuiIds g = Gui_Ids(world);
    int n;
    const GuiItem *items = Gui_Items(&n);
    Entity last_canvas = ENTITY_NULL;
    const Theme *th = NULL;
    for (int i = 0; i < n; i++) {
        if (i == 0 || items[i].canvas != last_canvas) { last_canvas = items[i].canvas; th = GuiTheme_Of(world, &g, last_canvas); }
        draw_item(world, &g, &items[i], th);
    }
    GuiWidgets_DrawOverlay(world, &g, items, n);
    GuiNav_DrawRing(world, &g, items, n);
    if (n) EndScissorMode();
}

void Gui_Draw(World *world, int width, int height) {
    Gui_DrawAt(world, (Rectangle){ 0, 0, (float)width, (float)height }, 1);
}

// ---------- What the other parts of the UI draw with ----------

const char *GuiDraw_FullPath(const char *name) { return full_path(name); }
double GuiDraw_Time(void) { return IsWindowReady() ? GetTime() : 0; }
Color GuiDraw_Tint(Color a, Color m) { return tint(a, m); }
Color GuiDraw_Fade(Color c, float k) { return fade(c, k); }
Rectangle GuiDraw_ClipAnd(Rectangle a, Rectangle b) { return clip_and(a, b); }
void GuiDraw_Scissor(Rectangle r) { scissor(r); }
void GuiDraw_Box(Rectangle r, Color fill, Color line, float border, float radius) { box(r, fill, line, border, radius); }
const Texture2D *GuiDraw_Texture(const char *name) { return texture(name); }
const Font *GuiDraw_Font(const char *name, float px) { return font_at(name, px); }
void GuiDraw_Line(const Font *f, const char *s, int len, Vector2 at, float px, Color c) { draw_line(f, s, len, at, px, c); }
float GuiDraw_TextWidth(const char *font, float px, const char *s, int len) { return measure(font_at(font, px), px, s, len); }
void GuiDraw_Text(Rectangle r, const char *text, const char *font, float px, Color c, int align, int valign, bool wrap, bool shadow) {
    text_in(r, text, font, px, c, align, valign, wrap, shadow);
}
