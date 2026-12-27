#include "gui/gui_internal.h"
#include "engine/accessibility.h"
#include "engine/scene.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// ScrollBox, ListBox, Dropdown and Tabs (gui.h): their lines, scroll bars, drawing and
// pointer input. Layout of a ScrollBox's and a Tabs' children is gui.c's.

// ---------- Lines of text ("a\nb\nc") ----------

int GuiLines_Count(const char *s) {
    if (!s || !s[0]) return 0;
    int n = 1;
    for (; *s; s++) if (*s == '\n' && s[1]) n++;
    return n;
}

bool GuiLines_Get(const char *s, int i, char *out, size_t cap) {
    if (out && cap) out[0] = 0;
    if (!s || i < 0) return false;
    for (int k = 0; k < i; k++) { s = strchr(s, '\n'); if (!s) return false; s++; }
    if (!*s) return false;
    const char *end = strchr(s, '\n');
    size_t len = end ? (size_t)(end - s) : strlen(s);
    if (out && cap) { if (len >= cap) len = cap - 1; memcpy(out, s, len); out[len] = 0; }
    return true;
}

void GuiLines_Set(char *lines, size_t cap, const char *const *items, int n) {
    size_t at = 0;
    lines[0] = 0;
    for (int i = 0; i < n; i++) {
        size_t len = strlen(items[i]);
        if (at + len + (i ? 1 : 0) >= cap) break;
        if (i) lines[at++] = '\n';
        memcpy(lines + at, items[i], len);
        at += len;
        lines[at] = 0;
    }
}

// ---------- State ----------

static Entity open_dd, sb_entity, hover_e;
static int    sb_axis;                  // 0 none, 1 vertical, 2 horizontal
static float  sb_off;                   // where on the grab it was taken, pixels
static int    hover_row = -1;
static const World *state_world;

void GuiWidgets_Reset(void) { open_dd = sb_entity = hover_e = ENTITY_NULL; sb_axis = 0; hover_row = -1; }
bool GuiWidgets_Open(void) { return open_dd != ENTITY_NULL; }

static bool in_rect(Rectangle r, Vector2 p) { return p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static const GuiItem *item_for(Entity entity) {
    int n;
    const GuiItem *it = Gui_Items(&n);
    for (int i = 0; i < n; i++) if (it[i].e == entity) return &it[i];
    return NULL;
}

// ---------- Scroll bars ----------

typedef struct { Rectangle track, grab; bool show; } Bar;

// view: where it shows (pixels); content / scroll: along its axis, pixels
static Bar bar_for(Rectangle view, bool vertical, float content, float scroll, float bw) {
    Bar b = { 0 };
    float len = vertical ? view.height : view.width;
    if (content <= len + 0.5f) return b;
    b.show = true;
    float range = content - len;
    float gl = fmaxf(bw * 2, len * len / content);
    float pos = (len - gl) * clampf(scroll / range, 0, 1);
    if (vertical) { b.track = (Rectangle){ view.x + view.width - bw, view.y, bw, view.height }; b.grab = (Rectangle){ b.track.x, view.y + pos, bw, gl }; }
    else          { b.track = (Rectangle){ view.x, view.y + view.height - bw, view.width, bw }; b.grab = (Rectangle){ view.x + pos, b.track.y, gl, bw }; }
    return b;
}

// What scrolls and how: the view (pixels), content (pixels), the scroll (units) and its limits
typedef struct {
    Rectangle view;
    Vector2   content;          // pixels
    float    *sx, *sy;          // units; NULL when it does not scroll that way
    float     scale, bar;       // pixels per unit; bar width in pixels
    float     step;             // units per wheel turn
} Scroller;

static bool scroller_of(const World *world, GuiIds *g, const GuiItem *it, Scroller *sc) {
    CScrollBox *sb = Gui_Get(world, it->e, g->scrollbox);
    if (sb) {
        *sc = (Scroller){ it->screen, { sb->content.x * it->scale, sb->content.y * it->scale },
                          sb->horizontal ? &sb->scroll_x : NULL, sb->vertical ? &sb->scroll_y : NULL, it->scale,
                          fmaxf(2, sb->bar_width) * it->scale, 48 };
        return true;
    }
    CListBox *lb = Gui_Get(world, it->e, g->listbox);
    if (lb) {
        float ih = lb->item_height > 4 ? lb->item_height : 4;
        *sc = (Scroller){ it->screen, { it->screen.width, (float)GuiLines_Count(lb->items) * ih * it->scale },
                          NULL, &lb->scroll_y, it->scale, 8 * it->scale, ih * 1.5f };
        return true;
    }
    return false;
}

static void clamp_scroll(Scroller *sc) {
    if (sc->sx) *sc->sx = clampf(*sc->sx, 0, fmaxf(0, (sc->content.x - sc->view.width) / sc->scale));
    if (sc->sy) *sc->sy = clampf(*sc->sy, 0, fmaxf(0, (sc->content.y - sc->view.height) / sc->scale));
}

// ---------- Tabs ----------

#define MAX_TABS 32

static int tab_rects(const CTabs *t, Rectangle r, float s, Rectangle *out) {
    int n = GuiLines_Count(t->titles);
    if (n > MAX_TABS) n = MAX_TABS;
    float x = r.x, h = fmaxf(8, t->bar_height) * s;
    for (int i = 0; i < n; i++) {
        char title[64];
        GuiLines_Get(t->titles, i, title, sizeof title);
        float tw = GuiDraw_TextWidth(t->font, t->size * s * Accessibility_TextScale(), title, (int)strlen(title)) + 28 * s;
        out[i] = (Rectangle){ x, r.y, tw, h };
        x += tw + 2 * s;
    }
    return n;
}

Rectangle GuiTabs_Content(const CTabs *t, Rectangle r) {
    float h = fmaxf(8, t->bar_height);
    return (Rectangle){ r.x, r.y + h, r.width, fmaxf(0, r.height - h) };
}

// ---------- Dropdown popup ----------

static Rectangle popup_rect(const CDropdown *d, const GuiItem *it, int *rows) {
    int n = GuiLines_Count(d->items);
    int mx = d->max_rows > 0 ? d->max_rows : 8;
    int rr = n < mx ? n : mx;
    float ih = fmaxf(4, d->item_height) * it->scale;
    float h = (float)rr * ih + 4 * it->scale;
    Rectangle scr = GuiLayout_Screen();
    float y = it->screen.y + it->screen.height + 2 * it->scale;
    if (y + h > scr.y + scr.height && it->screen.y - h - 2 * it->scale >= scr.y) y = it->screen.y - h - 2 * it->scale;
    if (rows) *rows = rr;
    return (Rectangle){ it->screen.x, y, it->screen.width, h };
}

static void dd_clamp(CDropdown *d, int rows) {
    int n = GuiLines_Count(d->items);
    d->scroll_y = clampf(d->scroll_y, 0, fmaxf(0, (float)(n - rows) * fmaxf(4, d->item_height)));
}

// ---------- Pointer ----------

static void select_item(CListBox *lb, CDropdown *d, Entity entity, int row) {
    int *sel = lb ? &lb->selected : &d->selected;
    if (*sel != row) { *sel = row; Gui_Emit(GUI_EVENT_SELECTED, entity, (float)row); }
}

bool GuiWidgets_Pointer(World *world, GuiIds *g, const GuiPointer *p, bool *wants) {
    if (world != state_world) { state_world = world; GuiWidgets_Reset(); }
    hover_e = ENTITY_NULL; hover_row = -1;
    open_dd = ENTITY_NULL;                       // the Dropdown whose 'open' is set is the open one
    if (g->dropdown != COMPONENT_NONE)
        for (Query q = World_Query(world, &g->dropdown, 1); Query_Next(&q);) {
            CDropdown *d = q.data[0];
            if (!d->open) continue;
            if (open_dd) d->open = false;        // one at a time
            else open_dd = q.entity;
        }

    // An open dropdown takes the pointer first
    if (open_dd) {
        const GuiItem *it = World_IsAlive(world, open_dd) ? item_for(open_dd) : NULL;
        CDropdown *d = it ? Gui_Get(world, open_dd, g->dropdown) : NULL;
        if (!d || !d->open) { if (d) d->open = false; open_dd = ENTITY_NULL; }
        else {
            int rows;
            Rectangle pr = popup_rect(d, it, &rows);
            bool inside = p->in_view && in_rect(pr, p->mouse);
            float ih = fmaxf(4, d->item_height) * it->scale;
            if (inside) {
                *wants = true;
                hover_e = open_dd;
                hover_row = (int)((p->mouse.y - pr.y - 2 * it->scale + d->scroll_y * it->scale) / ih);
                if (p->wheel != 0) d->scroll_y -= p->wheel * d->item_height * 1.5f;
                dd_clamp(d, rows);
            }
            if (p->press) {
                if (inside) {
                    int n = GuiLines_Count(d->items);
                    if (hover_row >= 0 && hover_row < n) select_item(NULL, d, open_dd, hover_row);
                }
                d->open = false;
                open_dd = ENTITY_NULL;
                return true;           // the click ends here, inside or out
            }
            return inside;
        }
    }

    // A scroll bar being dragged
    if (sb_axis && sb_entity && World_IsAlive(world, sb_entity)) {
        const GuiItem *it = item_for(sb_entity);
        Scroller sc;
        if (it && scroller_of(world, g, it, &sc) && p->down) {
            bool v = sb_axis == 1;
            float len = v ? sc.view.height : sc.view.width, content = v ? sc.content.y : sc.content.x;
            Bar b = bar_for(sc.view, v, content, 0, sc.bar);
            float gl = b.show ? (v ? b.grab.height : b.grab.width) : 0;
            float travel = len - gl;
            if (travel > 1) {
                float pos = (v ? p->mouse.y - sc.view.y : p->mouse.x - sc.view.x) - sb_off;
                float val = clampf(pos / travel, 0, 1) * (content - len) / sc.scale;
                if (v && sc.sy) *sc.sy = val; else if (!v && sc.sx) *sc.sx = val;
            }
            *wants = true;
            return true;
        }
        sb_axis = 0;
    } else sb_axis = 0;

    if (!p->in_view) return false;

    // Wheel and bars: the nearest scrolling element at or above what the mouse is over
    bool taken = false;
    for (Entity entity = p->target; entity; entity = Scene_Parent(world, entity)) {
        const GuiItem *it = item_for(entity);
        Scroller sc;
        if (!it || !scroller_of(world, g, it, &sc)) continue;
        clamp_scroll(&sc);
        bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        Bar vb = sc.sy ? bar_for(sc.view, true, sc.content.y, *sc.sy * sc.scale, sc.bar) : (Bar){ 0 };
        Bar hb = sc.sx ? bar_for(sc.view, false, sc.content.x, *sc.sx * sc.scale, sc.bar) : (Bar){ 0 };
        if (p->wheel != 0) {
            bool sideways = shift && hb.show;
            float *axis = sideways ? sc.sx : sc.sy;
            if (axis && (sideways ? hb.show : vb.show)) { *axis -= p->wheel * sc.step; clamp_scroll(&sc); *wants = true; break; }
        }
        if (p->press) {
            if (vb.show && in_rect(vb.track, p->mouse)) {
                if (in_rect(vb.grab, p->mouse)) { sb_entity = entity; sb_axis = 1; sb_off = p->mouse.y - vb.grab.y; }
                else *sc.sy += (p->mouse.y < vb.grab.y ? -1 : 1) * sc.view.height / sc.scale * 0.9f;
                taken = true; *wants = true; break;
            }
            if (hb.show && in_rect(hb.track, p->mouse)) {
                if (in_rect(hb.grab, p->mouse)) { sb_entity = entity; sb_axis = 2; sb_off = p->mouse.x - hb.grab.x; }
                else *sc.sx += (p->mouse.x < hb.grab.x ? -1 : 1) * sc.view.width / sc.scale * 0.9f;
                taken = true; *wants = true; break;
            }
        }
    }
    if (taken) return true;

    if (GuiData_Pointer(world, g, p)) { *wants = true; return true; }

    // The element itself
    Entity t = p->target;
    if (!t) return false;
    const GuiItem *it = item_for(t);
    if (!it) return false;
    CListBox *lb = Gui_Get(world, t, g->listbox);
    if (lb) {
        float ih = fmaxf(4, lb->item_height) * it->scale;
        int row = (int)((p->mouse.y - it->screen.y + lb->scroll_y * it->scale) / ih);
        int n = GuiLines_Count(lb->items);
        hover_e = t;
        hover_row = row >= 0 && row < n ? row : -1;
        if (p->press && hover_row >= 0) { select_item(lb, NULL, t, hover_row); return true; }
        return false;
    }
    CDropdown *d = Gui_Get(world, t, g->dropdown);
    if (d) {
        if (p->press) { d->open = !d->open; open_dd = d->open ? t : ENTITY_NULL; d->scroll_y = 0; return true; }
        return false;
    }
    CTabs *tb = Gui_Get(world, t, g->tabs);
    if (tb && p->press) {
        Rectangle rc[MAX_TABS];
        int n = tab_rects(tb, it->screen, it->scale, rc);
        for (int i = 0; i < n; i++)
            if (in_rect(rc[i], p->mouse)) {
                if (tb->current != i) { tb->current = i; Gui_Emit(GUI_EVENT_SELECTED, t, (float)i); }
                return true;
            }
    }
    return false;
}

// ---------- Drawing ----------

static const char *font_for(const char *own, const Theme *th) { return own[0] ? own : th->font; }

void GuiWidgets_Draw(const World *world, GuiIds *g, const GuiItem *it, const Theme *th) {
    Color m = it->modulate;
    float s = it->scale;
    Rectangle r = it->screen;
    GuiData_Draw(world, g, it, th);
    const CListBox *lb = Gui_Get(world, it->e, g->listbox);
    if (lb) {
        GuiDraw_Style(&th->field, r, m, s);
        float ih = fmaxf(4, lb->item_height) * s, bw = 2 * s;
        Rectangle in = { r.x + bw, r.y + bw, r.width - 2 * bw, r.height - 2 * bw };
        int n = GuiLines_Count(lb->items);
        float scroll = lb->scroll_y * s;
        bool bar = (float)n * ih > in.height + 0.5f;
        GuiDraw_Scissor(GuiDraw_ClipAnd(it->clip, in));
        for (int i = (int)(scroll / ih); i < n; i++) {
            float y = in.y + (float)i * ih - scroll;
            if (y > in.y + in.height) break;
            Rectangle row = { in.x, y, in.width - (bar ? 8 * s : 0), ih };
            bool sel = i == lb->selected;
            if (sel) GuiDraw_Style(&th->item_selected, row, m, s);
            else if (hover_e == it->e && hover_row == i) GuiDraw_Style(&th->item_hover, row, m, s);
            char line[256];
            GuiLines_Get(lb->items, i, line, sizeof line);
            Rectangle tr = { row.x + 8 * s, row.y, row.width - 16 * s, row.height };
            GuiDraw_Text(tr, line, font_for(lb->font, th), lb->size * s * Accessibility_TextScale(), GuiDraw_Tint(sel ? th->text_selected : th->text, m), GUI_ALIGN_BEGIN, GUI_ALIGN_CENTER, false, false);
        }
        GuiDraw_Scissor(it->clip);
    }
    const CDropdown *d = Gui_Get(world, it->e, g->dropdown);
    if (d) {
        GuiDraw_Style(d->open ? &th->field_focus : &th->field, r, m, s);
        char line[256] = "";
        bool have = d->selected >= 0 && GuiLines_Get(d->items, d->selected, line, sizeof line);
        Rectangle tr = { r.x + 10 * s, r.y, r.width - 34 * s, r.height };
        GuiDraw_Scissor(GuiDraw_ClipAnd(it->clip, tr));
        GuiDraw_Text(tr, have ? line : d->placeholder, font_for(d->font, th), d->size * s * Accessibility_TextScale(),
                     GuiDraw_Tint(have ? th->text : th->text_dim, m), GUI_ALIGN_BEGIN, GUI_ALIGN_CENTER, false, false);
        GuiDraw_Scissor(it->clip);
        float cx = r.x + r.width - 16 * s, cy = r.y + r.height * 0.5f, a = 4.5f * s;
        Color ac = GuiDraw_Tint(th->text_dim, m);
        if (d->open) DrawTriangle((Vector2){ cx - a, cy + a * 0.5f }, (Vector2){ cx + a, cy + a * 0.5f }, (Vector2){ cx, cy - a * 0.6f }, ac);
        else         DrawTriangle((Vector2){ cx - a, cy - a * 0.5f }, (Vector2){ cx, cy + a * 0.6f }, (Vector2){ cx + a, cy - a * 0.5f }, ac);
    }
    const CTabs *tb = Gui_Get(world, it->e, g->tabs);
    if (tb) {
        float bh = fmaxf(8, tb->bar_height) * s;
        GuiDraw_Style(&th->panel, (Rectangle){ r.x, r.y + bh - s, r.width, fmaxf(0, r.height - bh + s) }, m, s);
        Rectangle rc[MAX_TABS];
        int n = tab_rects(tb, r, s, rc);
        for (int i = 0; i < n; i++) {
            bool cur = i == tb->current;
            Rectangle tr = rc[i];
            if (cur) tr.height += s;                      // the open tab joins the page
            GuiDraw_Style(cur ? &th->tab_active : &th->tab, tr, m, s);
            char title[64];
            GuiLines_Get(tb->titles, i, title, sizeof title);
            GuiDraw_Text(rc[i], title, font_for(tb->font, th), tb->size * s * Accessibility_TextScale(), GuiDraw_Tint(cur ? th->text_selected : th->text_dim, m), GUI_ALIGN_CENTER, GUI_ALIGN_CENTER, false, false);
        }
    }
}

void GuiWidgets_DrawOverlay(const World *world, GuiIds *g, const GuiItem *items, int n) {
    const Theme *th = NULL;
    Entity last = ENTITY_NULL;
    for (int i = 0; i < n; i++) {
        const GuiItem *it = &items[i];
        Scroller sc;
        if (!scroller_of(world, g, it, &sc)) continue;
        if (i == 0 || it->canvas != last) { last = it->canvas; th = GuiTheme_Of(world, g, last); if (!th) th = Gui_Theme(""); }
        clamp_scroll(&sc);
        GuiDraw_Scissor(it->clip);
        for (int axis = 0; axis < 2; axis++) {
            float *sp = axis ? sc.sx : sc.sy;
            if (!sp) continue;
            Bar b = bar_for(sc.view, !axis, axis ? sc.content.x : sc.content.y, *sp * sc.scale, sc.bar);
            if (!b.show) continue;
            GuiDraw_Style(&th->scroll_track, b.track, it->modulate, it->scale);
            GuiDraw_Style(&th->scroll_grab, b.grab, it->modulate, it->scale);
        }
    }
    if (open_dd && World_IsAlive(world, open_dd)) {
        const GuiItem *it = item_for(open_dd);
        const CDropdown *d = it ? Gui_Get(world, open_dd, g->dropdown) : NULL;
        if (d && d->open) {
            th = GuiTheme_Of(world, g, it->canvas);
            if (!th) th = Gui_Theme("");
            int rows;
            Rectangle pr = popup_rect(d, it, &rows);
            float s = it->scale, ih = fmaxf(4, d->item_height) * s, scroll = d->scroll_y * s;
            int cnt = GuiLines_Count(d->items);
            GuiDraw_Scissor(GuiLayout_Screen());
            GuiDraw_Style(&th->popup, pr, it->modulate, s);
            Rectangle in = { pr.x + 2 * s, pr.y + 2 * s, pr.width - 4 * s, pr.height - 4 * s };
            GuiDraw_Scissor(GuiDraw_ClipAnd(GuiLayout_Screen(), in));
            for (int i = (int)(scroll / ih); i < cnt; i++) {
                float y = in.y + (float)i * ih - scroll;
                if (y > in.y + in.height) break;
                Rectangle row = { in.x, y, in.width - (cnt > rows ? 8 * s : 0), ih };
                bool sel = i == d->selected;
                if (sel) GuiDraw_Style(&th->item_selected, row, it->modulate, s);
                else if (hover_e == open_dd && hover_row == i) GuiDraw_Style(&th->item_hover, row, it->modulate, s);
                char line[256];
                GuiLines_Get(d->items, i, line, sizeof line);
                Rectangle tr = { row.x + 8 * s, row.y, row.width - 16 * s, row.height };
                GuiDraw_Text(tr, line, font_for(d->font, th), d->size * s * Accessibility_TextScale(), GuiDraw_Tint(sel ? th->text_selected : th->text, it->modulate), GUI_ALIGN_BEGIN, GUI_ALIGN_CENTER, false, false);
            }
            if (cnt > rows) {
                Bar b = bar_for(in, true, (float)cnt * ih, scroll, 6 * s);
                GuiDraw_Style(&th->scroll_track, b.track, it->modulate, s);
                GuiDraw_Style(&th->scroll_grab, b.grab, it->modulate, s);
            }
        }
    }
}

// ---------- Keys (navigation, gui_nav.c) ----------

static void show_row(float *scroll, float item_h, float view_h, int row) {
    float top = (float)row * item_h;
    if (top < *scroll) *scroll = top;
    if (top + item_h > *scroll + view_h) *scroll = top + item_h - view_h;
}

bool GuiWidgets_Key(World *world, GuiIds *g, Entity entity, GuiKey key) {
    if (GuiData_Key(world, g, entity, key)) return true;
    CListBox *lb = Gui_Get(world, entity, g->listbox);
    if (lb) {
        int n = GuiLines_Count(lb->items);
        if ((key == GUI_KEY_UP || key == GUI_KEY_DOWN) && n > 0) {
            int row = lb->selected + (key == GUI_KEY_UP ? -1 : 1);
            if (lb->selected < 0) row = key == GUI_KEY_UP ? n - 1 : 0;
            if (row < 0) row = lb->wrap_select ? n - 1 : 0;
            if (row >= n) row = lb->wrap_select ? 0 : n - 1;
            select_item(lb, NULL, entity, row);
            const GuiItem *it = item_for(entity);
            float view = it ? it->screen.height / it->scale : 100;
            show_row(&lb->scroll_y, fmaxf(4, lb->item_height), view, row);
            return true;
        }
        if (key == GUI_KEY_ACCEPT && lb->selected >= 0) { Gui_Emit(GUI_EVENT_PRESSED, entity, (float)lb->selected); return true; }
        return false;
    }
    CDropdown *d = Gui_Get(world, entity, g->dropdown);
    if (d) {
        int n = GuiLines_Count(d->items);
        if (key == GUI_KEY_ACCEPT) { d->open = !d->open; open_dd = d->open ? entity : ENTITY_NULL; d->scroll_y = 0; return true; }
        if (!d->open) return false;
        if (key == GUI_KEY_CANCEL) { d->open = false; open_dd = ENTITY_NULL; return true; }
        if ((key == GUI_KEY_UP || key == GUI_KEY_DOWN) && n > 0) {
            int row = d->selected + (key == GUI_KEY_UP ? -1 : 1);
            if (d->selected < 0) row = key == GUI_KEY_UP ? n - 1 : 0;
            row = row < 0 ? 0 : row >= n ? n - 1 : row;
            select_item(NULL, d, entity, row);
            int mx = d->max_rows > 0 ? d->max_rows : 8;
            show_row(&d->scroll_y, fmaxf(4, d->item_height), (float)(n < mx ? n : mx) * fmaxf(4, d->item_height), row);
            return true;
        }
        return key == GUI_KEY_LEFT || key == GUI_KEY_RIGHT;
    }
    CTabs *tb = Gui_Get(world, entity, g->tabs);
    if (tb && (key == GUI_KEY_LEFT || key == GUI_KEY_RIGHT)) {
        int n = GuiLines_Count(tb->titles);
        int cur = tb->current + (key == GUI_KEY_LEFT ? -1 : 1);
        if (cur >= 0 && cur < n && cur != tb->current) { tb->current = cur; Gui_Emit(GUI_EVENT_SELECTED, entity, (float)cur); }
        return true;
    }
    return false;
}

void GuiWidgets_Close(void) { open_dd = ENTITY_NULL; }

void Gui_OpenDropdown(World *world, Entity entity, bool open) {
    GuiIds g = Gui_Ids(world);
    CDropdown *d = Gui_Get(world, entity, g.dropdown);
    if (!d) return;
    if (open && open_dd && open_dd != entity) { CDropdown *o = Gui_Get(world, open_dd, g.dropdown); if (o) o->open = false; }
    d->open = open;
    d->scroll_y = 0;
    open_dd = open ? entity : (open_dd == entity ? ENTITY_NULL : open_dd);
}
