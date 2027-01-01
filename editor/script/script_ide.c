#include "script/script_ide.h"
#include "script/lua_api.h"
#include "app/editor.h"
#include "app/prefs.h"
#include "engine/log.h"
#include "engine/script.h"
#include "ui/nk_panels.h"
#include <raylib.h>
#include "ui/nk_config.h"
#include "api_json.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The script editor's Lua help (script_ide.h). The analysis itself is lua_ide.c, which knows no windows.

#define POPUP_ROWS   10
#define MAX_ITEMS    64
#define MAX_BREAKS   256
#define INDEX_EVERY  2.0           // seconds between looks at the project's scripts for their globals

static LuaApi *api;
static bool    api_tried;

const LuaApi *ScriptIde_Api(void) {
    if (!api_tried) {
        api_tried = true;
        api = LuaApi_Parse((const char *)api_json);
        if (!api) Log_Warning("Script editor: the list of the script API is not readable, so Lua gets no completion of engine names");
    }
    return api;
}

bool ScriptIde_Enabled(const ScriptDoc *d) { return d && IsFileExtension(d->rel, ".lua;.js;.mjs;.py"); }
bool ScriptIde_Debuggable(const ScriptDoc *d) { return d && IsFileExtension(d->rel, ".lua"); }
static LuaIdeLang lang_of(const ScriptDoc *d) { return IsFileExtension(d->rel, ".py") ? LUAIDE_PYTHON : IsFileExtension(d->rel, ".js;.mjs") ? LUAIDE_JS : LUAIDE_LUA; }

// ---------- The project's globals (other scripts' names are not "unknown") ----------

typedef struct { char rel[256]; long mtime; char (*names)[64]; int n; } FileGlobals;
static FileGlobals *index_files;
static int    index_n, index_cap;
static double index_next;
static char   index_root[PROJECT_PATH_MAX];

static bool lua_file(const char *rel) { return IsFileExtension(rel, ".lua"); }

static void index_refresh(void) {
    if (!ed.has_project) { index_n = 0; return; }
    if (strcmp(index_root, ed.project.root) != 0) {
        for (int i = 0; i < index_n; i++) free(index_files[i].names);
        index_n = 0;
        snprintf(index_root, sizeof index_root, "%s", ed.project.root);
        index_next = 0;
    }
    if (GetTime() < index_next) return;
    index_next = GetTime() + INDEX_EVERY;
    for (int i = 0; i < ScriptEdit_Count(); i++) {
        const char *rel = ScriptEdit_At(i);
        if (!lua_file(rel)) continue;
        const char *path = Project_Path(&ed.project, rel);
        long mtime = GetFileModTime(path);
        FileGlobals *f = NULL;
        for (int k = 0; k < index_n; k++) if (strcmp(index_files[k].rel, rel) == 0) f = &index_files[k];
        if (f && f->mtime == mtime) continue;
        if (!f) {
            if (index_n == index_cap) { index_cap = index_cap ? index_cap * 2 : 32; index_files = realloc(index_files, (size_t)index_cap * sizeof *index_files); }
            f = &index_files[index_n++];
            memset(f, 0, sizeof *f);
            snprintf(f->rel, sizeof f->rel, "%s", rel);
        }
        f->mtime = mtime;
        free(f->names);
        f->names = NULL;
        f->n = 0;
        char *text = LoadFileText(path);
        if (!text) continue;
        LuaIdeDoc *a = LuaIde_Analyze(text, (int)strlen(text), NULL);
        f->names = malloc(256 * sizeof *f->names);
        f->n = LuaIde_Globals(a, f->names, 256);
        LuaIde_Free(a);
        UnloadFileText(text);
    }
}

// Globals defined by the project's other scripts, for the analysis of rel
static const char **extras;
static int extras_n, extras_cap;
static void collect_extras(const char *rel) {
    extras_n = 0;
    for (int i = 0; i < index_n; i++) {
        if (strcmp(index_files[i].rel, rel) == 0) continue;
        for (int k = 0; k < index_files[i].n; k++) {
            if (extras_n == extras_cap) { extras_cap = extras_cap ? extras_cap * 2 : 256; extras = realloc(extras, (size_t)extras_cap * sizeof *extras); }
            extras[extras_n++] = index_files[i].names[k];
        }
    }
}

// ---------- The analysis of the shown script ----------

static LuaIdeDoc *ana;
static const TextBuffer *ana_text;
static unsigned ana_ver;
static double   ana_cost, ana_due;
static char     ana_rel[256];
static char     note[200];

static void analyze_now(ScriptDoc *d) {
    double t0 = GetTime();
    LuaIde_Free(ana);
    collect_extras(d->rel);
    bool addon = strstr(d->rel, "addons/") || strstr(d->rel, "addons\\");      // an add-on's script uses the editor's functions: no names to check
    ana = LuaIde_AnalyzeLang(TextBuffer_Text(d->text), (int)TextBuffer_Length(d->text), addon ? NULL : ScriptIde_Api(), extras, extras_n, lang_of(d));
    ana_text = d->text;
    ana_ver = TextBuffer_Version(d->text);
    snprintf(ana_rel, sizeof ana_rel, "%s", d->rel);
    ana_cost = GetTime() - t0;
}

static LuaIdeDoc *fresh(ScriptDoc *d) {
    if (!ScriptIde_Enabled(d)) return NULL;
    if (!ana || ana_text != d->text || ana_ver != TextBuffer_Version(d->text)) analyze_now(d);
    return ana;
}

static struct { bool open; int start; LuaIdeItem items[MAX_ITEMS]; int n, sel, top; } pop;
static struct nk_rect pop_rect, tip_rect;

static void breaks_follow(ScriptDoc *d);

void ScriptIde_Frame(ScriptDoc *d) {
    index_refresh();
    if (!ScriptIde_Enabled(d)) { LuaIde_Free(ana); ana = NULL; ana_text = NULL; pop.open = false; return; }
    if (ana_text != d->text) { pop.open = false; note[0] = 0; analyze_now(d); breaks_follow(d); return; }
    if (ana_ver == TextBuffer_Version(d->text)) return;
    breaks_follow(d);
    // a slow analysis is not redone at every key
    if (ana_cost > 0.008 && GetTime() < ana_due) return;
    ana_due = GetTime() + 0.3;
    analyze_now(d);
}

int ScriptIde_DiagCount(void) { return LuaIde_DiagCount(ana); }
const LuaIdeDiag *ScriptIde_Diag(int i) { return LuaIde_Diag(ana, i); }
const char *ScriptIde_Note(void) { return note; }

// ---------- Completion ----------

bool ScriptIde_PopupOpen(void) { return pop.open; }
void ScriptIde_ClosePopup(void) { pop.open = false; pop_rect = nk_rect(0, 0, 0, 0); }

static bool ident(char c) { return isalnum((unsigned char)c) || c == '_'; }

static void refresh_popup(ScriptDoc *d) {
    LuaIdeDoc *a = fresh(d);
    size_t cur = TextBuffer_Cursor(d->text);
    int start = 0;
    pop.n = a ? LuaIde_Complete(a, (int)cur, pop.items, MAX_ITEMS, &start) : 0;
    bool same = pop.n == 1 && strlen(pop.items[0].label) == cur - (size_t)start;      // all typed already
    if (pop.n == 0 || same) { ScriptIde_ClosePopup(); return; }
    if (!pop.open || pop.start != start) { pop.sel = 0; pop.top = 0; }
    pop.open = true;
    pop.start = start;
    if (pop.sel >= pop.n) pop.sel = pop.n - 1;
}

void ScriptIde_Complete(ScriptDoc *d) { if (ScriptIde_Enabled(d)) refresh_popup(d); }

static void accept(ScriptDoc *d) {
    if (!pop.open || pop.sel >= pop.n) return;
    size_t cur = TextBuffer_Cursor(d->text);
    TextBuffer_Replace(d->text, (size_t)pop.start, cur, pop.items[pop.sel].label);
    TextBuffer_SetCursor(d->text, (size_t)pop.start + strlen(pop.items[pop.sel].label), false);
    ScriptIde_ClosePopup();
}

bool ScriptIde_PopupKeys(ScriptDoc *d) {
    if (!pop.open) return false;
    if (IsKeyPressed(KEY_ESCAPE)) { ScriptIde_ClosePopup(); return true; }
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressedRepeat(KEY_DOWN)) { pop.sel = (pop.sel + 1) % pop.n; return true; }
    if (IsKeyPressed(KEY_UP) || IsKeyPressedRepeat(KEY_UP)) { pop.sel = (pop.sel + pop.n - 1) % pop.n; return true; }
    if (IsKeyPressed(KEY_PAGE_DOWN)) { pop.sel = pop.sel + POPUP_ROWS < pop.n ? pop.sel + POPUP_ROWS : pop.n - 1; return true; }
    if (IsKeyPressed(KEY_PAGE_UP)) { pop.sel = pop.sel > POPUP_ROWS ? pop.sel - POPUP_ROWS : 0; return true; }
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_TAB)) { accept(d); return true; }
    return false;
}

void ScriptIde_AfterKeys(ScriptDoc *d, bool typed, bool edited) {
    if (!ScriptIde_Enabled(d)) return;
    size_t cur = TextBuffer_Cursor(d->text);
    const char *s = TextBuffer_Text(d->text);
    if (pop.open) {
        (void)edited;
        refresh_popup(d);
        return;
    }
    if (!typed || cur == 0) return;
    char c = s[cur - 1];
    bool dot = c == '.' || c == ':';
    if (c == '.' && cur > 1 && s[cur - 2] == '.') return;                  // the .. operator
    if (dot || (ident(c) && !isdigit((unsigned char)c))) {
        size_t b = cur;
        while (b > 0 && ident(s[b - 1])) b--;
        if (!dot && b < cur && isdigit((unsigned char)s[b])) return;
        refresh_popup(d);
    }
}

bool ScriptIde_PopupHit(float x, float y) {
    struct nk_rect r = pop_rect;
    if (pop.open && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return true;
    return false;
}

// ---------- Drawing ----------

static struct nk_color shade(struct nk_color c, int d) {
    int r = c.r + d, g = c.g + d, b = c.b + d;
    return nk_rgb(r < 0 ? 0 : r > 255 ? 255 : r, g < 0 ? 0 : g > 255 ? 255 : g, b < 0 ? 0 : b > 255 ? 255 : b);
}

static float text_w(const struct nk_user_font *f, const char *s, int n) { return n > 0 ? f->width(f->userdata, f->height, s, n) : 0; }

static void text_at(struct nk_command_buffer *cv, const struct nk_user_font *f, float x, float y, const char *s, int n, struct nk_color c) {
    if (n > 0) nk_draw_text(cv, nk_rect(x, y, text_w(f, s, n) + 1, f->height), s, n, f, nk_rgba(0, 0, 0, 0), c);
}

// Wrapped text in a box, returns its height
static float wrapped(struct nk_command_buffer *cv, const struct nk_user_font *f, struct nk_rect r, const char *s, struct nk_color c, bool draw) {
    float y = r.y;
    int len = (int)strlen(s), a = 0;
    while (a < len) {
        int z = a, last_space = -1;
        while (z < len && s[z] != '\n' && text_w(f, s + a, z - a + 1) <= r.w) { if (s[z] == ' ') last_space = z; z++; }
        if (z < len && s[z] != '\n' && last_space > a) z = last_space;
        if (z == a) z = a + 1;                      // a word wider than the box: one letter at least
        if (draw) text_at(cv, f, r.x, y, s + a, z - a, c);
        y += f->height + 2;
        a = z < len && (s[z] == ' ' || s[z] == '\n') ? z + 1 : z;
    }
    return y - r.y;
}

static struct nk_rect place(struct nk_rect clip, float w, float h, float x, float top, float bottom, bool prefer_below) {
    float px = x;
    if (px + w > clip.x + clip.w - 4) px = clip.x + clip.w - 4 - w;
    if (px < clip.x + 2) px = clip.x + 2;
    float below = bottom + 2, above = top - h - 2;
    bool fits_below = below + h <= clip.y + clip.h, fits_above = above >= clip.y;
    float py = (prefer_below ? (fits_below || !fits_above) : (!fits_above && fits_below)) ? below : above;
    return nk_rect(px, py, w, h);
}

static const char *kind_tag(LuaIdeItemKind k) {
    switch (k) {
        case LUAIDE_ITEM_KEYWORD: return "kw";
        case LUAIDE_ITEM_VARIABLE: return "var";
        case LUAIDE_ITEM_FUNCTION: return "fn";
        case LUAIDE_ITEM_MODULE: return "mod";
        case LUAIDE_ITEM_FIELD: return "field";
        default: return "const";
    }
}

void ScriptIde_DrawOverlay(struct nk_context *ctx, ScriptDoc *d, struct nk_rect clip, float x, float top, float bottom, float line_h, int hover_offset) {
    (void)line_h;
    tip_rect = nk_rect(0, 0, 0, 0);
    if (!ScriptIde_Enabled(d) || !ana) return;
    const struct nk_user_font *f = ctx->style.font;
    struct nk_command_buffer *cv = nk_window_get_canvas(ctx);
    struct nk_rect old = cv->clip;
    bool light = Prefs()->theme == THEME_LIGHT;
    struct nk_color win = ctx->style.window.fixed_background.data.color;
    struct nk_color bg = shade(win, light ? 6 : 16), border = shade(win, light ? -50 : 60);
    struct nk_color txt = ctx->style.text.color, dim = light ? nk_rgb(110, 110, 120) : nk_rgb(150, 152, 160);
    struct nk_color accent = light ? nk_rgb(30, 100, 210) : nk_rgb(120, 180, 255);
    nk_push_scissor(cv, clip);
    float pad = 6, row = f->height + 6;

    if (pop.open && pop.n > 0) {
        // the list: label, a tag, the detail of the chosen one below
        float w = 0;
        for (int i = 0; i < pop.n; i++) { float lw = text_w(f, pop.items[i].label, (int)strlen(pop.items[i].label)); if (lw > w) w = lw; }
        w = w + 70 + 2 * pad;
        if (w < 200) w = 200;
        int rows = pop.n < POPUP_ROWS ? pop.n : POPUP_ROWS;
        float detail_h = 0;
        const LuaIdeItem *sel = &pop.items[pop.sel];
        float dw = w > 420 ? w : 420;
        if (sel->detail[0] || sel->doc) {
            struct nk_rect r = nk_rect(0, 0, dw - 2 * pad, 0);
            detail_h = pad * 2;
            if (sel->detail[0]) detail_h += wrapped(cv, f, r, sel->detail, txt, false);
            if (sel->doc) detail_h += wrapped(cv, f, r, sel->doc, txt, false);
        }
        w = dw;
        float h = (float)rows * row + detail_h + 4;
        struct nk_rect r = place(clip, w, h, x, top, bottom, true);
        pop_rect = r;
        nk_fill_rect(cv, r, 3, bg);
        nk_stroke_rect(cv, r, 3, 1, border);
        if (pop.sel < pop.top) pop.top = pop.sel;
        if (pop.sel >= pop.top + rows) pop.top = pop.sel - rows + 1;
        // the mouse: a click picks, the wheel scrolls
        const struct nk_input *in = &ctx->input;
        if (nk_input_is_mouse_hovering_rect(in, r)) {
            if (in->mouse.scroll_delta.y != 0) pop.top -= (int)in->mouse.scroll_delta.y * 3;
            if (pop.top < 0) pop.top = 0;
            if (pop.top > pop.n - rows) pop.top = pop.n - rows;
        }
        for (int i = 0; i < rows; i++) {
            const LuaIdeItem *it = &pop.items[pop.top + i];
            struct nk_rect rr = nk_rect(r.x + 2, r.y + 2 + (float)i * row, r.w - 4, row);
            bool chosen = pop.top + i == pop.sel;
            bool hot = nk_input_is_mouse_hovering_rect(in, rr);
            if (chosen) nk_fill_rect(cv, rr, 2, light ? nk_rgba(40, 110, 210, 60) : nk_rgba(86, 146, 224, 90));
            else if (hot) nk_fill_rect(cv, rr, 2, light ? nk_rgba(0, 0, 0, 16) : nk_rgba(255, 255, 255, 16));
            if (hot && in->mouse.buttons[NK_BUTTON_LEFT].clicked && in->mouse.buttons[NK_BUTTON_LEFT].down) { pop.sel = pop.top + i; accept(d); return; }
            text_at(cv, f, rr.x + pad, rr.y + 3, it->label, (int)strlen(it->label), it->kind == LUAIDE_ITEM_KEYWORD ? dim : txt);
            const char *tag = kind_tag(it->kind);
            text_at(cv, f, rr.x + rr.w - pad - text_w(f, tag, (int)strlen(tag)), rr.y + 3, tag, (int)strlen(tag), dim);
        }
        if (detail_h > 0) {
            float y = r.y + 2 + (float)rows * row + pad;
            nk_stroke_line(cv, r.x + 2, y - pad * 0.5f, r.x + r.w - 2, y - pad * 0.5f, 1, border);
            struct nk_rect tr = nk_rect(r.x + pad, y, w - 2 * pad, 0);
            if (sel->detail[0]) y += wrapped(cv, f, (struct nk_rect){ tr.x, y, tr.w, 0 }, sel->detail, accent, true);
            if (sel->doc) wrapped(cv, f, (struct nk_rect){ tr.x, y, tr.w, 0 }, sel->doc, dim, true);
        }
        nk_push_scissor(cv, old);
        return;
    }
    pop_rect = nk_rect(0, 0, 0, 0);

    // the call being typed
    char sig[320];
    int active = 0;
    const char *doc = NULL;
    if (LuaIde_Signature(ana, (int)TextBuffer_Cursor(d->text), sig, sizeof sig, &active, &doc)) {
        // the text cut at the active parameter
        int open = 0, depth = 0, from = -1, to = -1, idx = 0;
        while (sig[open] && sig[open] != '(') open++;
        for (int i = open + 1; sig[i]; i++) {
            char c = sig[i];
            if (idx == active && from < 0 && c != ' ') from = i;
            if (c == '(' || c == '[' || c == '{') depth++;
            else if (c == ')' && depth == 0) { if (from >= 0 && to < 0) to = i; break; }
            else if (c == ')' || c == ']' || c == '}') depth--;
            else if (c == ',' && depth == 0) { if (idx == active && from >= 0) { to = i; break; } idx++; }
        }
        if (from >= 0 && to < 0) to = (int)strlen(sig);
        int n = (int)strlen(sig);
        float w = text_w(f, sig, n) + 2 * pad;
        float dh = 0, dw = w < 360 ? 360 : w;
        if (doc) dh = wrapped(cv, f, nk_rect(0, 0, dw - 2 * pad, 0), doc, txt, false) + 2;
        struct nk_rect r = place(clip, dw, row + dh, x, top, bottom, false);
        tip_rect = r;
        nk_fill_rect(cv, r, 3, bg);
        nk_stroke_rect(cv, r, 3, 1, border);
        float tx = r.x + pad, ty = r.y + 3;
        if (from >= 0) {
            text_at(cv, f, tx, ty, sig, from, txt);
            float ax = tx + text_w(f, sig, from);
            float aw = text_w(f, sig + from, to - from);
            nk_fill_rect(cv, nk_rect(ax - 1, ty - 1, aw + 2, f->height + 2), 2, light ? nk_rgba(40, 110, 210, 50) : nk_rgba(86, 146, 224, 80));
            text_at(cv, f, ax, ty, sig + from, to - from, accent);
            text_at(cv, f, ax + aw, ty, sig + to, n - to, txt);
        } else text_at(cv, f, tx, ty, sig, n, txt);
        if (doc) wrapped(cv, f, nk_rect(r.x + pad, r.y + row, dw - 2 * pad, 0), doc, dim, true);
    } else if (hover_offset >= 0) {
        // a warning under the mouse
        for (int i = 0; i < LuaIde_DiagCount(ana); i++) {
            const LuaIdeDiag *g = LuaIde_Diag(ana, i);
            if (hover_offset < g->offset || hover_offset > g->offset + g->len) continue;
            float w = text_w(f, g->message, (int)strlen(g->message)) + 2 * pad;
            if (w > 460) w = 460;
            float h = wrapped(cv, f, nk_rect(0, 0, w - 2 * pad, 0), g->message, txt, false) + 8;
            struct nk_rect r = place(clip, w, h, x, top, bottom, true);
            tip_rect = r;
            nk_fill_rect(cv, r, 3, bg);
            nk_stroke_rect(cv, r, 3, 1, g->severity == LUAIDE_WARNING ? nk_rgb(220, 170, 60) : border);
            wrapped(cv, f, nk_rect(r.x + pad, r.y + 4, w - 2 * pad, 0), g->message, txt, true);
            break;
        }
    }
    nk_push_scissor(cv, old);
}

// ---------- Names ----------

static int line_of(const char *text, int offset) {
    int line = 1;
    for (int i = 0; i < offset && text[i]; i++) if (text[i] == '\n') line++;
    return line;
}
static int col_of(const char *text, int offset) {       // 1-based, in bytes
    int c = 1;
    for (int i = offset; i > 0 && text[i - 1] != '\n'; i--) c++;
    return c;
}

bool ScriptIde_NameAt(ScriptDoc *d, size_t offset, char *name, int size) {
    LuaIdeDoc *a = fresh(d);
    return a && LuaIde_NameAt(a, (int)offset, name, size, NULL);
}

// The text of a project script: what is open in the editor, else the file
static char *script_text(const char *rel, bool *opened) {
    int i = ScriptDocs_Find(rel);
    *opened = i >= 0;
    if (i >= 0) { const char *t = TextBuffer_Text(ScriptDocs_At(i)->text); char *c = malloc(strlen(t) + 1); if (c) strcpy(c, t); return c; }
    char *t = LoadFileText(Project_Path(&ed.project, rel));
    if (!t) return NULL;
    char *c = malloc(strlen(t) + 1);
    if (c) strcpy(c, t);
    UnloadFileText(t);
    return c;
}

bool ScriptIde_Definition(ScriptDoc *d, size_t offset, char *rel, int size, int *line, int *col) {
    note[0] = 0;
    LuaIdeDoc *a = fresh(d);
    if (!a) return false;
    char name[64];
    bool global = false;
    if (!LuaIde_NameAt(a, (int)offset, name, sizeof name, &global)) { snprintf(note, sizeof note, "Put the cursor on a name first"); return false; }
    int def;
    if (LuaIde_Definition(a, (int)offset, &def)) {
        rel[0] = 0;
        *line = line_of(TextBuffer_Text(d->text), def);
        *col = col_of(TextBuffer_Text(d->text), def);
        return true;
    }
    if (global && ScriptIde_Debuggable(d)) {
        for (int i = 0; i < index_n; i++) {
            if (strcmp(index_files[i].rel, d->rel) == 0) continue;
            bool has = false;
            for (int k = 0; k < index_files[i].n; k++) if (strcmp(index_files[i].names[k], name) == 0) has = true;
            if (!has) continue;
            bool opened;
            char *text = script_text(index_files[i].rel, &opened);
            if (!text) continue;
            LuaIdeDoc *o = LuaIde_Analyze(text, (int)strlen(text), NULL);
            bool found = LuaIde_GlobalDefinition(o, name, &def);
            if (found) { snprintf(rel, (size_t)size, "%s", index_files[i].rel); *line = line_of(text, def); *col = col_of(text, def); }
            LuaIde_Free(o);
            free(text);
            if (found) return true;
        }
    }
    snprintf(note, sizeof note, "'%s' is built in (Lua or the engine): there is no script to show", name);
    return false;
}

int ScriptIde_Uses(ScriptDoc *d, size_t offset, ScriptIdeSpot *out, int max) {
    note[0] = 0;
    LuaIdeDoc *a = fresh(d);
    if (!a) return 0;
    char name[64];
    bool global = false;
    if (!LuaIde_NameAt(a, (int)offset, name, sizeof name, &global)) { snprintf(note, sizeof note, "Put the cursor on a name first"); return 0; }
    int n = 0;
    LuaIdeSpan spans[512];
    #define ADD_SPANS(relname, textp, count) do { \
        for (int k = 0; k < (count) && n < max; k++) { \
            ScriptIdeSpot *o = &out[n++]; \
            snprintf(o->rel, sizeof o->rel, "%s", relname); \
            o->line = line_of(textp, spans[k].offset); \
            int ls = spans[k].offset; while (ls > 0 && (textp)[ls - 1] != '\n') ls--; \
            o->col = spans[k].offset - ls + 1; \
            while ((textp)[ls] == ' ' || (textp)[ls] == '\t') ls++; \
            int le = ls; while ((textp)[le] && (textp)[le] != '\n' && le - ls < (int)sizeof o->text - 1) le++; \
            snprintf(o->text, sizeof o->text, "%.*s", le - ls, (textp) + ls); \
        } } while (0)
    if (!global) {
        int c = LuaIde_Uses(a, (int)offset, spans, 512);
        ADD_SPANS(d->rel, TextBuffer_Text(d->text), c);
        return n;
    }
    int c = LuaIde_GlobalUses(a, name, spans, 512);
    ADD_SPANS(d->rel, TextBuffer_Text(d->text), c);
    for (int i = 0; i < index_n && n < max; i++) {
        if (strcmp(index_files[i].rel, d->rel) == 0) continue;
        bool opened;
        char *text = script_text(index_files[i].rel, &opened);
        if (!text) continue;
        LuaIdeDoc *o = LuaIde_Analyze(text, (int)strlen(text), NULL);
        c = LuaIde_GlobalUses(o, name, spans, 512);
        ADD_SPANS(index_files[i].rel, text, c);
        LuaIde_Free(o);
        free(text);
    }
    #undef ADD_SPANS
    return n;
}

static void apply_spans(TextBuffer *t, const LuaIdeSpan *spans, int count, const char *new_name) {
    TextBuffer_BeginStep(t);
    for (int i = count - 1; i >= 0; i--) TextBuffer_Replace(t, (size_t)spans[i].offset, (size_t)(spans[i].offset + spans[i].len), new_name);
    TextBuffer_EndStep(t);
}

int ScriptIde_Rename(ScriptDoc *d, size_t offset, const char *new_name, char *error, int error_size) {
    LuaIdeDoc *a = fresh(d);
    if (!a || !ScriptIde_Debuggable(d)) { snprintf(error, (size_t)error_size, "Renaming works in Lua scripts only"); return 0; }
    char name[64];
    bool global = false;
    int count = 0;
    if (!LuaIde_NameAt(a, (int)offset, name, sizeof name, &global)) { snprintf(error, (size_t)error_size, "Put the cursor on a name first"); return 0; }
    char *checked = LuaIde_Rename(a, TextBuffer_Text(d->text), (int)TextBuffer_Length(d->text), (int)offset, new_name, &count, error, error_size);
    if (!checked) return 0;
    free(checked);
    LuaIdeSpan spans[4096];
    int n = LuaIde_Uses(a, (int)offset, spans, 4096);
    int total = n;
    // a global of the project: the other scripts that use it
    int opened_n = 0;
    if (global) {
        for (int i = 0; i < index_n; i++) {
            if (strcmp(index_files[i].rel, d->rel) == 0) continue;
            bool uses = false;
            for (int k = 0; k < index_files[i].n; k++) if (strcmp(index_files[i].names[k], name) == 0) uses = true;
            bool was_open;
            char *text = script_text(index_files[i].rel, &was_open);
            if (!text) continue;
            LuaIdeDoc *o = LuaIde_Analyze(text, (int)strlen(text), NULL);
            LuaIdeSpan os[4096];
            int c = LuaIde_GlobalUses(o, name, os, 4096);
            (void)uses;
            if (c > 0) {
                int di = ScriptDocs_Open(index_files[i].rel);
                if (di >= 0) {
                    apply_spans(ScriptDocs_At(di)->text, os, c, new_name);
                    opened_n++;
                    total += c;
                }
            }
            LuaIde_Free(o);
            free(text);
        }
    }
    apply_spans(d->text, spans, n, new_name);
    snprintf(note, sizeof note, "Renamed %d place%s%s", total, total == 1 ? "" : "s", opened_n ? " (other scripts are open with the change, not saved)" : "");
    return total;
}

// ---------- Breakpoints ----------

static struct { char rel[256]; int line; char text[120]; bool known; } breaks[MAX_BREAKS];   // text: the line as it was, to find it again after edits
static int break_n;
static unsigned break_version = 1;

static int break_find(const char *rel, int line) {
    for (int i = 0; i < break_n; i++) if (breaks[i].line == line && strcmp(breaks[i].rel, rel) == 0) return i;
    return -1;
}
bool ScriptIde_HasBreakpoint(const char *rel, int line) { return break_find(rel, line) >= 0; }
void ScriptIde_ToggleBreakpoint(const char *rel, int line) {
    int i = break_find(rel, line);
    break_version++;
    if (i >= 0) { breaks[i] = breaks[--break_n]; return; }
    if (break_n == MAX_BREAKS) return;
    snprintf(breaks[break_n].rel, sizeof breaks[break_n].rel, "%s", rel);
    breaks[break_n].text[0] = 0;
    breaks[break_n].known = false;
    breaks[break_n++].line = line;
}
int ScriptIde_BreakpointCount(void) { return break_n; }
bool ScriptIde_Breakpoint(int i, char *rel, int size, int *line) {
    if (i < 0 || i >= break_n) return false;
    snprintf(rel, (size_t)size, "%s", breaks[i].rel);
    *line = breaks[i].line;
    return true;
}

// A breakpoint stays on its line of code when lines are added or removed above it: the line's text is
// remembered, and after an edit the nearest line with the same text is where it goes
static void line_text(ScriptDoc *d, int line, char *out, int size) {     // line 1-based
    TextBuffer *t = d->text;
    out[0] = 0;
    if (line < 1 || line > TextBuffer_LineCount(t)) return;
    size_t a = TextBuffer_LineStart(t, line - 1), z = TextBuffer_LineEnd(t, line - 1);
    while (a < z && (TextBuffer_Text(t)[a] == ' ' || TextBuffer_Text(t)[a] == '\t')) a++;
    while (z > a && (TextBuffer_Text(t)[z - 1] == ' ' || TextBuffer_Text(t)[z - 1] == '\t' || TextBuffer_Text(t)[z - 1] == '\r')) z--;
    snprintf(out, (size_t)size, "%.*s", (int)(z - a), TextBuffer_Text(t) + a);
}

static void breaks_follow(ScriptDoc *d) {
    int lines = TextBuffer_LineCount(d->text);
    for (int i = 0; i < break_n; i++) {
        if (strcmp(breaks[i].rel, d->rel) != 0) continue;
        char now[120];
        line_text(d, breaks[i].line, now, sizeof now);
        if (!breaks[i].known) { snprintf(breaks[i].text, sizeof breaks[i].text, "%s", now); breaks[i].known = true; continue; }
        if (strcmp(now, breaks[i].text) == 0 || !breaks[i].text[0]) continue;
        for (int dist = 1; dist < 300; dist++) {
            int cand[2] = { breaks[i].line - dist, breaks[i].line + dist };
            bool moved = false;
            for (int k = 0; k < 2 && !moved; k++) {
                if (cand[k] < 1 || cand[k] > lines) continue;
                char txt[120];
                line_text(d, cand[k], txt, sizeof txt);
                if (strcmp(txt, breaks[i].text) != 0 || break_find(d->rel, cand[k]) >= 0) continue;
                breaks[i].line = cand[k];
                break_version++;
                moved = true;
            }
            if (moved) break;
        }
        if (strcmp(now, breaks[i].text) == 0) continue;
        // not found: the line itself was changed; keep the place and remember what it says now
        line_text(d, breaks[i].line, breaks[i].text, sizeof breaks[i].text);
    }
}

// ---------- The debugger ----------

static struct { bool active; ScriptDebugStop stop; char rel[256]; const struct ScriptVM *vm; unsigned synced; } dbg;

void ScriptIde_DebugSync(struct ScriptVM *vm) {
    if (!vm) return;
    if (dbg.vm == vm && dbg.synced == break_version) return;
    const char *scripts[MAX_BREAKS];
    int lines[MAX_BREAKS];
    for (int i = 0; i < break_n; i++) { scripts[i] = breaks[i].rel; lines[i] = breaks[i].line; }
    ScriptDebug_SetBreakpoints(vm, scripts, lines, break_n);
    dbg.vm = vm;
    dbg.synced = break_version;
}

// The project's script a loaded name stands for ("assets/x.lua", or the path with the project's folder before it)
static bool project_script(const char *loaded, char *rel, int size) {
    size_t a = strlen(loaded);
    for (int i = 0; i < ScriptEdit_Count(); i++) {
        const char *r = ScriptEdit_At(i);
        size_t b = strlen(r);
        if (b <= a && strcmp(loaded + (a - b), r) == 0 && (a == b || loaded[a - b - 1] == '/' || loaded[a - b - 1] == '\\')) { snprintf(rel, (size_t)size, "%s", r); return true; }
    }
    snprintf(rel, (size_t)size, "%s", loaded);
    return false;
}

bool ScriptIde_DebugPoll(struct ScriptVM *vm) {
    if (!vm || dbg.active) return false;
    ScriptDebugStop st;
    if (!ScriptDebug_TakeStop(vm, &st)) return false;
    dbg.stop = st;
    dbg.active = true;
    project_script(st.script, dbg.rel, sizeof dbg.rel);
    char msg[160];
    snprintf(msg, sizeof msg, "Stopped at line %d", st.line);
    NkScript_Open(dbg.rel, st.line, NULL);
    snprintf(note, sizeof note, "%s", msg);
    return true;
}

void ScriptIde_DebugEnd(void) { dbg.active = false; dbg.vm = NULL; }
bool ScriptIde_DebugStopped(void) { return dbg.active; }
const ScriptDebugStop *ScriptIde_DebugStop(void) { return &dbg.stop; }
int  ScriptIde_DebugLine(const char *rel) { return dbg.active && strcmp(rel, dbg.rel) == 0 ? dbg.stop.line : 0; }

void ScriptIde_DebugResume(ScriptIdeDebugAction action) {
    if (!dbg.active) return;
    struct ScriptVM *vm = Play_Scripts();
    dbg.active = false;
    note[0] = 0;
    if (vm) ScriptDebug_Step(vm, action == DEBUG_INTO ? SCRIPT_STEP_INTO : action == DEBUG_OVER ? SCRIPT_STEP_OVER : action == DEBUG_OUT ? SCRIPT_STEP_OUT : SCRIPT_STEP_NONE);
    if (Play_IsPaused()) Play_TogglePause();
}
