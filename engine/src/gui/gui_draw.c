#include "gui/gui_internal.h"
#include "engine/assets.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "rlcompat.h"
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
        unsigned char *data = path ? Vfs_ReadFile(path, &size) : NULL;
        if (data) {
            const char *ext = strrchr(path, '.');
            f = LoadFontFromMemory(ext ? ext : ".ttf", data, (int)size, px, codepoints, 191);
            Vfs_Free(data);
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
                long t = p ? Vfs_ModTime(p) : 0;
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
    s->mtime = p ? Vfs_ModTime(p) : 0;
    if (p && Vfs_Exists(p)) {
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
    float px = size * scale;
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

Vector2 GuiDraw_ContentMin(const World *w, GuiIds *g, Entity e, float scale) {
    if (scale <= 0) scale = 1;
    const CLabel *l = Gui_Get(w, e, g->label);
    if (l) {
        if (!l->wrap) return text_size(l->font, l->size, scale, l->text, false, 0);
        const CControl *c = Gui_Get(w, e, g->control);
        Vector2 s = text_size(l->font, l->size, scale, l->text, true, c ? c->rect.width : 100);
        return (Vector2){ 0, s.y };
    }
    const CButton *b = Gui_Get(w, e, g->button);
    if (b) {
        Vector2 s = text_size(b->font, b->size, scale, b->text, false, 0);
        return (Vector2){ s.x + 24, fmaxf(s.y, b->size) + 12 };
    }
    const CTextBox *t = Gui_Get(w, e, g->textbox);
    if (t) return (Vector2){ t->size * 4, t->size + 12 };
    const CCheckBox *cb = Gui_Get(w, e, g->checkbox);
    if (cb) {
        Vector2 s = text_size(cb->font, cb->size, scale, cb->text, false, 0);
        return (Vector2){ cb->size + (s.x > 0 ? 8 + s.x : 0), fmaxf(cb->size, s.y) + 4 };
    }
    if (Gui_Get(w, e, g->slider)) return (Vector2){ 40, 16 };
    const CProgressBar *pb = Gui_Get(w, e, g->progress);
    if (pb) return (Vector2){ 40, pb->show_percent ? pb->size + 6 : 8 };
    const CImage *im = Gui_Get(w, e, g->image);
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
    default: break;
    }
    DrawTexturePro(*tex, src, dst, (Vector2){ 0 }, 0, c);
}

static void draw_item(const World *w, GuiIds *g, const GuiItem *it) {
    Rectangle r = it->screen;
    float s = it->scale;
    Color m = it->modulate;
    if (m.a == 0) return;
    scissor(it->clip);
    const CPanel *p = Gui_Get(w, it->e, g->panel);
    if (p) box(r, tint(p->color, m), tint(p->border_color, m), p->border * s, p->radius * s);
    const CImage *im = Gui_Get(w, it->e, g->image);
    if (im) draw_image(im, r, it->clip, m, s);
    const CProgressBar *pb = Gui_Get(w, it->e, g->progress);
    if (pb) {
        float range = pb->max - pb->min, t = range != 0 ? (pb->value - pb->min) / range : 0;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        float rad = fminf(4 * s, r.height * 0.5f);
        box(r, tint(pb->back_color, m), (Color){ 0 }, 0, rad);
        if (t > 0) box((Rectangle){ r.x, r.y, r.width * t, r.height }, tint(pb->fill_color, m), (Color){ 0 }, 0, fminf(rad, r.width * t * 0.5f));
        if (pb->show_percent) {
            char pct[16];
            snprintf(pct, sizeof pct, "%d%%", (int)lroundf(t * 100));
            text_in(r, pct, "", pb->size * s, tint(pb->text_color, m), GUI_ALIGN_CENTER, GUI_ALIGN_CENTER, false, false);
        }
    }
    const CButton *b = Gui_Get(w, it->e, g->button);
    if (b) {
        Color c = b->disabled ? fade(b->color, 0.5f) : (b->held || (b->toggle && b->on)) ? b->pressed_color : b->hovered ? b->hover_color : b->color;
        box(r, tint(c, m), tint((Color){ 255, 255, 255, 28 }, m), fmaxf(1, s), b->radius * s);
        Color tc = b->disabled ? fade(b->text_color, 0.5f) : b->text_color;
        Rectangle tr = r;
        if (b->held) tr.y += fmaxf(1, s);
        text_in(tr, b->text, b->font, b->size * s, tint(tc, m), GUI_ALIGN_CENTER, GUI_ALIGN_CENTER, false, false);
    }
    const CTextBox *t = Gui_Get(w, it->e, g->textbox);
    if (t) {
        Color accent = { 110, 170, 255, 255 };
        box(r, tint(t->color, m), tint(t->focused ? accent : t->border_color, m), t->focused ? fmaxf(2, 1.5f * s) : fmaxf(1, s), 4 * s);
        float pad = 8 * s, px = t->size * s;
        Rectangle in = { r.x + pad, r.y, r.width - 2 * pad, r.height };
        const Font *f = font_at(t->font, px);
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
                draw_line(f, t->placeholder, (int)strlen(t->placeholder), (Vector2){ in.x, y }, px, tint(fade(t->text_color, 0.45f), m));
            }
            int caret_bytes = t->focused ? GuiInput_Caret() : (int)strlen(t->text);
            if (t->secret) {                         // its caret, counted in stars
                int n = 0;
                for (int i = 0; i < caret_bytes && t->text[i]; i++) if (((unsigned char)t->text[i] & 0xC0) != 0x80) n++;
                caret_bytes = n;
            }
            float cx = measure(f, px, shown, caret_bytes);
            float shift = cx > in.width - 2 ? cx - (in.width - 2) : 0;   // keep the caret in sight
            if (shown[0]) draw_line(f, shown, (int)strlen(shown), (Vector2){ in.x - shift, y }, px, tint(t->text_color, m));
            if (t->focused && fmodf(GuiInput_Blink(), 1.0f) < 0.55f)
                DrawRectangleRec((Rectangle){ floorf(in.x - shift + cx + 0.5f), y, fmaxf(1, s * 1.2f), px }, tint(t->text_color, m));
            scissor(it->clip);
        }
    }
    const CCheckBox *cb = Gui_Get(w, it->e, g->checkbox);
    if (cb) {
        float k = cb->disabled ? 0.5f : 1;
        float bs = cb->size * s;
        Rectangle br = { r.x, r.y + (r.height - bs) * 0.5f, bs, bs };
        box(br, tint(fade(cb->box_color, k), m), tint(fade((Color){ 255, 255, 255, 70 }, k), m), fmaxf(1, s), 3 * s);
        if (cb->checked) {
            float in = bs * 0.24f;
            box((Rectangle){ br.x + in, br.y + in, bs - 2 * in, bs - 2 * in }, tint(fade(cb->check_color, k), m), (Color){ 0 }, 0, 2 * s);
        }
        Rectangle tr = { br.x + bs + 8 * s, r.y, r.width - bs - 8 * s, r.height };
        text_in(tr, cb->text, cb->font, cb->size * s, tint(fade(cb->text_color, k), m), GUI_ALIGN_BEGIN, GUI_ALIGN_CENTER, false, false);
    }
    const CSlider *sl = Gui_Get(w, it->e, g->slider);
    if (sl) {
        float k = sl->disabled ? 0.5f : 1;
        float grab = r.height * 0.5f, th = fmaxf(3, r.height * 0.25f);
        float range = sl->max - sl->min, t01 = range != 0 ? (sl->value - sl->min) / range : 0;
        t01 = t01 < 0 ? 0 : t01 > 1 ? 1 : t01;
        Rectangle track = { r.x + grab, r.y + (r.height - th) * 0.5f, fmaxf(0, r.width - 2 * grab), th };
        box(track, tint(fade(sl->track_color, k), m), (Color){ 0 }, 0, th * 0.5f);
        box((Rectangle){ track.x, track.y, track.width * t01, th }, tint(fade(sl->fill_color, k), m), (Color){ 0 }, 0, th * 0.5f);
        DrawCircleV((Vector2){ track.x + track.width * t01, r.y + r.height * 0.5f }, grab * 0.8f, tint(fade(sl->grab_color, k), m));
    }
    const CLabel *l = Gui_Get(w, it->e, g->label);
    if (l) text_in(r, l->text, l->font, l->size * s, tint(l->color, m), l->align, l->valign, l->wrap, l->shadow);
}

void Gui_DrawAt(World *w, Rectangle screen, float zoom) {
    if (screen.width < 16 || screen.height < 16) return;       // no room yet (a view still opening)
    Gui_LayoutAt(w, screen, zoom);
    GuiIds g = Gui_Ids(w);
    int n;
    const GuiItem *items = Gui_Items(&n);
    for (int i = 0; i < n; i++) draw_item(w, &g, &items[i]);
    if (n) EndScissorMode();
}

void Gui_Draw(World *w, int width, int height) {
    Gui_DrawAt(w, (Rectangle){ 0, 0, (float)width, (float)height }, 1);
}
