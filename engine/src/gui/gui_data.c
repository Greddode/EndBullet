#include "engine/log.h"
#include "gui/gui_internal.h"
#include "engine/accessibility.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// DataTable, NodeView and LineChart (gui.h): widgets for more data than the UI could hold as
// entities or text. They draw only what is on screen. What they show is kept apart from the
// components (a store for each element, made when the game first gives it data), because the
// components are saved with the scene and the data belongs to the game.

#define CELL_BYTES   64
#define MAX_COLUMNS  64
#define MAX_WINDOW   512

typedef struct {
    Entity   e;
    // DataTable
    GuiCellFn fn;
    void    *user;
    int      first, rows, cols;       // the window of cells the game gave
    char    *cells;                   // rows * cols * CELL_BYTES
    bool     refill;                  // the rows must be given again (a sort)
    // NodeView
    GuiNode *nodes;
    int      node_n;
    GuiLink *links;
    int     *link_a, *link_b;         // the node indexes a link joins (-1: no such node)
    int      link_n;
    // LineChart
    float   *values[GUI_CHART_SERIES];
    int      count[GUI_CHART_SERIES];
    char     name[GUI_CHART_SERIES][32];
    Color    color[GUI_CHART_SERIES];
} Store;

static Store **stores;                       // one per data widget; grows as needed
static int    store_n, store_cap;
static const World *state_world;

static void free_store(Store *s) {
    free(s->cells); free(s->nodes); free(s->links); free(s->link_a); free(s->link_b);
    for (int i = 0; i < GUI_CHART_SERIES; i++) free(s->values[i]);
    free(s);
}

void GuiData_Reset(void) {
    GuiMinimap_Reset();
    for (int i = 0; i < store_n; i++) free_store(stores[i]);
    store_n = 0;
}

static Store *store_find(Entity e) {
    for (int i = 0; i < store_n; i++) if (stores[i]->e == e) return stores[i];
    return NULL;
}

static Store *store_get(World *world, Entity e) {
    if (world != state_world) { GuiData_Reset(); state_world = world; }
    Store *s = store_find(e);
    if (s) return s;
    if (store_n == store_cap) {
        int cap = store_cap ? store_cap * 2 : 64;
        Store **grown = realloc(stores, sizeof *grown * (size_t)cap);
        if (!grown) return NULL;
        stores = grown; store_cap = cap;
    }
    s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->e = e;
    stores[store_n++] = s;
    return s;
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static bool  in_rect(Rectangle r, Vector2 p) { return p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height; }

static const GuiItem *item_for(Entity entity) {
    int n;
    const GuiItem *it = Gui_Items(&n);
    for (int i = 0; i < n; i++) if (it[i].e == entity) return &it[i];
    return NULL;
}

// ---------- What the game gives ----------

void Gui_SetTableProvider(World *world, Entity table, GuiCellFn fn, void *user) {
    Store *s = store_get(world, table);
    if (!s) return;
    s->fn = fn;
    s->user = user;
}

static void columns_warn(int asked) {
    static bool said;                                      // once is enough
    if (!said) { said = true; Log_Warning("DataTable: at most %d columns; %d were given, the rest are not shown", MAX_COLUMNS, asked); }
}

void Gui_SetTableCells(World *world, Entity table, int first, int rows, int columns, const char *const *cells) {
    Store *s = store_get(world, table);
    if (!s) return;
    if (rows < 0) rows = 0;
    if (rows > MAX_WINDOW) rows = MAX_WINDOW;
    if (columns > MAX_COLUMNS) { columns_warn(columns); columns = MAX_COLUMNS; }
    if (columns < 0) columns = 0;
    char *grown = realloc(s->cells, (size_t)(rows * columns + 1) * CELL_BYTES);
    if (!grown) return;
    s->cells = grown;
    s->first = first < 0 ? 0 : first;
    s->rows = rows;
    s->cols = columns;
    s->refill = false;
    for (int i = 0; i < rows * columns; i++) {
        const char *c = cells && cells[i] ? cells[i] : "";
        snprintf(s->cells + (size_t)i * CELL_BYTES, CELL_BYTES, "%s", c);
    }
}

void Gui_TableView(const World *world, Entity table, int *first, int *count) {
    const CDataTable *t = Gui_Get(world, table, Gui_Ids(world).datatable);
    if (first) *first = t ? t->view_first : 0;
    if (count) *count = t ? t->view_count : 0;
}

static int by_id(const void *a, const void *b) {
    int x = ((const GuiNode *)a)->id, y = ((const GuiNode *)b)->id;
    return x < y ? -1 : x > y;
}

void Gui_SetNodes(World *world, Entity view, const GuiNode *nodes, int node_count, const GuiLink *links, int link_count) {
    Store *s = store_get(world, view);
    if (!s) return;
    if (node_count < 0) node_count = 0;
    if (link_count < 0) link_count = 0;
    GuiNode *n = malloc(sizeof *n * (size_t)(node_count + 1));
    GuiLink *l = malloc(sizeof *l * (size_t)(link_count + 1));
    int *la = malloc(sizeof *la * (size_t)(link_count + 1)), *lb = malloc(sizeof *lb * (size_t)(link_count + 1));
    GuiNode *sorted = malloc(sizeof *sorted * (size_t)(node_count + 1));
    int *order = malloc(sizeof *order * (size_t)(node_count + 1));
    if (!n || !l || !la || !lb || !sorted || !order) { free(n); free(l); free(la); free(lb); free(sorted); free(order); return; }
    if (node_count) memcpy(n, nodes, sizeof *n * (size_t)node_count);
    if (link_count) memcpy(l, links, sizeof *l * (size_t)link_count);
    // Which node each link joins: the ids sorted, each carrying its place in the list
    for (int i = 0; i < node_count; i++) { sorted[i] = n[i]; sorted[i].w = (float)i; }
    qsort(sorted, (size_t)node_count, sizeof *sorted, by_id);
    for (int i = 0; i < node_count; i++) order[i] = (int)sorted[i].w;
    for (int i = 0; i < link_count; i++) {
        GuiNode key = { .id = l[i].from };
        GuiNode *f = bsearch(&key, sorted, (size_t)node_count, sizeof *sorted, by_id);
        key.id = l[i].to;
        GuiNode *t = bsearch(&key, sorted, (size_t)node_count, sizeof *sorted, by_id);
        la[i] = f ? order[f - sorted] : -1;
        lb[i] = t ? order[t - sorted] : -1;
    }
    free(sorted); free(order);
    free(s->nodes); free(s->links); free(s->link_a); free(s->link_b);
    s->nodes = n; s->links = l; s->link_a = la; s->link_b = lb;
    s->node_n = node_count; s->link_n = link_count;
}

bool Gui_SetChartSeries(World *world, Entity chart, int index, const char *name, Color color, const float *values, int count) {
    if (index < 0 || index >= GUI_CHART_SERIES || count < 0) return false;
    if (count > GUI_CHART_MAX_POINTS) count = GUI_CHART_MAX_POINTS;
    Store *s = store_get(world, chart);
    if (!s) return false;
    float *v = malloc(sizeof *v * (size_t)(count + 1));
    if (!v) return false;
    if (count) memcpy(v, values, sizeof *v * (size_t)count);
    free(s->values[index]);
    s->values[index] = v;
    s->count[index] = count;
    snprintf(s->name[index], sizeof s->name[index], "%s", name ? name : "");
    s->color[index] = color;
    return true;
}

// ---------- DataTable ----------

typedef struct { char title[96]; float width; } Column;

static int parse_columns(const char *text, Column *out) {
    int n = 0;
    for (const char *p = text; *p;) {
        if (n == MAX_COLUMNS) { columns_warn(MAX_COLUMNS + 1); break; }
        const char *end = strchr(p, '\n');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        char line[96];
        if (len >= sizeof line) len = sizeof line - 1;
        memcpy(line, p, len);
        line[len] = 0;
        char *colon = strrchr(line, ':');
        out[n].width = 100;
        if (colon) { float w = (float)atof(colon + 1); if (w >= 8) out[n].width = w; *colon = 0; }
        snprintf(out[n].title, sizeof out[n].title, "%s", line);
        n++;
        if (!end) break;
        p = end + 1;
    }
    return n;
}

static const char *cell_text(Store *s, const CDataTable *t, Entity e, int row, int col, char *buf, size_t cap) {
    buf[0] = 0;
    if (s && s->fn) { s->fn(e, row, col, buf, cap, s->user); return buf; }
    if (s && s->cells && row >= s->first && row < s->first + s->rows && col < s->cols) {
        snprintf(buf, cap, "%s", s->cells + ((size_t)(row - s->first) * (size_t)s->cols + (size_t)col) * CELL_BYTES);
    }
    (void)t;
    return buf;
}

typedef struct { Rectangle header, body, bar, grab; float row_h, content, max_scroll; } TableGeometry;

static TableGeometry table_geometry(const CDataTable *t, Rectangle r, float s) {
    TableGeometry g;
    float hh = t->header_height > 0 ? t->header_height * s : 0;
    g.row_h = fmaxf(4, t->row_height) * s;
    g.header = (Rectangle){ r.x, r.y, r.width, hh };
    g.body = (Rectangle){ r.x, r.y + hh, r.width, fmaxf(0, r.height - hh) };
    g.content = (float)(t->row_count > 0 ? t->row_count : 0) * g.row_h;
    g.max_scroll = fmaxf(0, g.content - g.body.height);
    float bw = 10 * s;
    g.bar = (Rectangle){ 0 };
    g.grab = (Rectangle){ 0 };
    if (g.max_scroll > 0) {
        g.bar = (Rectangle){ r.x + r.width - bw, g.body.y, bw, g.body.height };
        float gl = fmaxf(24 * s, g.bar.height * g.body.height / g.content);
        float pos = (g.bar.height - gl) * clampf(t->scroll_y * s / g.max_scroll, 0, 1);
        g.grab = (Rectangle){ g.bar.x, g.bar.y + pos, bw, gl };
        g.body.width -= bw;
    }
    return g;
}

static void show_row(CDataTable *t, TableGeometry *g, float s, int row) {
    float top = (float)row * g->row_h, bottom = top + g->row_h;
    float view = t->scroll_y * s;
    if (top < view) view = top;
    else if (bottom > view + g->body.height) view = bottom - g->body.height;
    t->scroll_y = clampf(view, 0, g->max_scroll) / s;
}

// ---------- Pointer ----------

static Entity drag_e;
static int    drag_kind;                // 1 table scroll bar, 2 node view pan
static float  drag_off;
static Vector2 drag_last;

static void select_row(CDataTable *t, Entity e, int row) {
    if (t->selected != row) { t->selected = row; Gui_Emit(GUI_EVENT_SELECTED, e, (float)row); }
}

// Where a graph point is on the screen
static Vector2 to_screen(const CNodeView *v, Rectangle r, float s, float gx, float gy) {
    float k = v->zoom * s;
    return (Vector2){ r.x + (gx - v->pan_x) * k, r.y + (gy - v->pan_y) * k };
}

static int node_at(const Store *st, const CNodeView *v, Rectangle r, float s, Vector2 m) {
    float k = v->zoom * s;
    float gx = (m.x - r.x) / k + v->pan_x, gy = (m.y - r.y) / k + v->pan_y;
    for (int i = st->node_n - 1; i >= 0; i--) {         // the last is on top
        const GuiNode *n = &st->nodes[i];
        if (gx >= n->x && gx < n->x + n->w && gy >= n->y && gy < n->y + n->h) return i;
    }
    return -1;
}

static void fit_nodes(const Store *st, CNodeView *v, Rectangle r, float s) {
    if (!st || !st->node_n || r.width <= 0 || r.height <= 0) return;
    float l = 1e30f, t = 1e30f, rr = -1e30f, b = -1e30f;
    for (int i = 0; i < st->node_n; i++) {
        l = fminf(l, st->nodes[i].x); t = fminf(t, st->nodes[i].y);
        rr = fmaxf(rr, st->nodes[i].x + st->nodes[i].w); b = fmaxf(b, st->nodes[i].y + st->nodes[i].h);
    }
    float margin = 24;
    float zx = r.width / s / (rr - l + 2 * margin), zy = r.height / s / (b - t + 2 * margin);
    v->zoom = clampf(fminf(zx, zy), v->min_zoom > 0 ? v->min_zoom : 0.05f, v->max_zoom > 0 ? v->max_zoom : 10);
    v->pan_x = l - margin - (r.width / s / v->zoom - (rr - l + 2 * margin)) * 0.5f;
    v->pan_y = t - margin - (r.height / s / v->zoom - (b - t + 2 * margin)) * 0.5f;
}

static void table_frame(World *world, GuiIds *g, Entity e, CDataTable *t) {
    const GuiItem *it = item_for(e);
    if (!it) return;
    TableGeometry tg = table_geometry(t, it->screen, it->scale);
    t->scroll_y = clampf(t->scroll_y * it->scale, 0, tg.max_scroll) / it->scale;
    int first = (int)(t->scroll_y * it->scale / tg.row_h);
    int count = (int)ceilf(tg.body.height / tg.row_h) + 1;
    if (first + count > t->row_count) count = t->row_count - first;
    if (count < 0) count = 0;
    Store *st = store_find(e);
    bool covered = st && (st->fn || (st->cells && first >= st->first && first + count <= st->first + st->rows));
    bool changed = first != t->view_first || count != t->view_count;
    t->view_first = first;
    t->view_count = count;
    if ((changed && !covered && count > 0) || (st && st->refill)) {
        if (st) st->refill = false;
        Gui_Emit(GUI_EVENT_VIEW, e, (float)first);
    }
    (void)world; (void)g;
}

bool GuiData_Pointer(World *world, GuiIds *g, const GuiPointer *p) {
    if (g->datatable == COMPONENT_NONE && g->nodeview == COMPONENT_NONE) return false;
    if (world != state_world) { GuiData_Reset(); state_world = world; }
    for (int i = store_n - 1; i >= 0; i--)               // the data of elements that went away
        if (!World_IsAlive(world, stores[i]->e) && !World_IsParked(world, stores[i]->e)) { free_store(stores[i]); stores[i] = stores[--store_n]; }
    if (g->datatable != COMPONENT_NONE)
        for (Query q = World_Query(world, &g->datatable, 1); Query_Next(&q);) table_frame(world, g, q.entity, q.data[0]);
    if (g->nodeview != COMPONENT_NONE)
        for (Query q = World_Query(world, &g->nodeview, 1); Query_Next(&q);) {
            CNodeView *v = q.data[0];
            const GuiItem *it = v->fit ? item_for(q.entity) : NULL;
            if (it) { fit_nodes(store_find(q.entity), v, it->screen, it->scale); v->fit = false; }
        }

    // A drag in progress
    if (GuiMinimap_Dragging()) { GuiMinimap_Drag(world, g, p); return true; }
    if (drag_e && (!World_IsAlive(world, drag_e) || !p->down)) { drag_e = ENTITY_NULL; drag_kind = 0; }
    if (drag_e) {
        const GuiItem *it = item_for(drag_e);
        if (drag_kind == 1) {
            CDataTable *t = Gui_Get(world, drag_e, g->datatable);
            if (t && it) {
                TableGeometry tg = table_geometry(t, it->screen, it->scale);
                float track = tg.bar.height - tg.grab.height;
                if (track > 0) t->scroll_y = clampf((p->mouse.y - tg.bar.y - drag_off) / track, 0, 1) * tg.max_scroll / it->scale;
            }
        } else if (drag_kind == 2) {
            CNodeView *v = Gui_Get(world, drag_e, g->nodeview);
            if (v && it) {
                float k = v->zoom * it->scale;
                v->pan_x -= (p->mouse.x - drag_last.x) / k;
                v->pan_y -= (p->mouse.y - drag_last.y) / k;
                drag_last = p->mouse;
            }
        }
        return true;
    }

    Entity e = p->target;
    if (!e || !p->in_view) return false;
    const GuiItem *it = item_for(e);
    if (!it) return false;

    CDataTable *t = Gui_Get(world, e, g->datatable);
    if (t) {
        TableGeometry tg = table_geometry(t, it->screen, it->scale);
        if (p->wheel != 0) {
            t->scroll_y = clampf(t->scroll_y * it->scale - p->wheel * t->row_height * 3 * it->scale, 0, tg.max_scroll) / it->scale;
            tg = table_geometry(t, it->screen, it->scale);
        }
        if (!p->press) return false;
        if (tg.max_scroll > 0 && in_rect(tg.bar, p->mouse)) {
            if (in_rect(tg.grab, p->mouse)) { drag_e = e; drag_kind = 1; drag_off = p->mouse.y - tg.grab.y; }
            else t->scroll_y = clampf(t->scroll_y * it->scale + (p->mouse.y < tg.grab.y ? -1 : 1) * tg.body.height * 0.9f, 0, tg.max_scroll) / it->scale;
            return true;
        }
        if (tg.header.height > 0 && in_rect(tg.header, p->mouse)) {
            if (t->sortable) {
                Column cols[MAX_COLUMNS];
                int n = parse_columns(t->columns, cols);
                float x = it->screen.x;
                for (int c = 0; c < n; c++) {
                    float w = cols[c].width * it->scale;
                    if (p->mouse.x >= x && p->mouse.x < x + w) {
                        if (t->sort_column == c) t->sort_descending = !t->sort_descending;
                        else { t->sort_column = c; t->sort_descending = false; }
                        Gui_Emit(GUI_EVENT_SORT, e, (float)c);
                        Store *st = store_find(e);
                        if (st) st->refill = true;
                        break;
                    }
                    x += w;
                }
            }
            return true;
        }
        if (in_rect(tg.body, p->mouse)) {
            int row = (int)((p->mouse.y - tg.body.y + t->scroll_y * it->scale) / tg.row_h);
            if (row >= 0 && row < t->row_count) select_row(t, e, row);
            return true;
        }
        return false;
    }

    CMinimap *mm = Gui_Get(world, e, g->minimap);
    if (mm) return GuiMinimap_Pointer(world, g, it, mm, p);

    CNodeView *v = Gui_Get(world, e, g->nodeview);
    if (v) {
        Rectangle r = it->screen;
        if (p->wheel != 0) {
            float k = v->zoom * it->scale;
            float gx = (p->mouse.x - r.x) / k + v->pan_x, gy = (p->mouse.y - r.y) / k + v->pan_y;
            v->zoom = clampf(v->zoom * powf(1.12f, p->wheel), v->min_zoom > 0 ? v->min_zoom : 0.05f, v->max_zoom > 0 ? v->max_zoom : 10);
            k = v->zoom * it->scale;
            v->pan_x = gx - (p->mouse.x - r.x) / k;
            v->pan_y = gy - (p->mouse.y - r.y) / k;
        }
        if (!p->press) return false;
        const Store *st = store_find(e);
        int hit = st ? node_at(st, v, r, it->scale, p->mouse) : -1;
        if (hit >= 0) {
            if (v->selected != st->nodes[hit].id) { v->selected = st->nodes[hit].id; Gui_Emit(GUI_EVENT_SELECTED, e, (float)v->selected); }
        } else { drag_e = e; drag_kind = 2; drag_last = p->mouse; }
        return true;
    }
    return false;
}

bool GuiData_Focusable(const World *world, GuiIds *g, Entity entity) {
    return Gui_Get(world, entity, g->datatable) || Gui_Get(world, entity, g->nodeview);
}

bool GuiData_Key(World *world, GuiIds *g, Entity entity, GuiKey key) {
    CDataTable *t = Gui_Get(world, entity, g->datatable);
    if (!t) return false;
    if ((key == GUI_KEY_UP || key == GUI_KEY_DOWN) && t->row_count > 0) {
        int row = t->selected + (key == GUI_KEY_UP ? -1 : 1);
        if (t->selected < 0) row = key == GUI_KEY_UP ? t->row_count - 1 : 0;
        row = row < 0 ? 0 : row >= t->row_count ? t->row_count - 1 : row;
        select_row(t, entity, row);
        const GuiItem *it = item_for(entity);
        if (it) { TableGeometry tg = table_geometry(t, it->screen, it->scale); show_row(t, &tg, it->scale, row); }
        return true;
    }
    if (key == GUI_KEY_ACCEPT && t->selected >= 0) { Gui_Emit(GUI_EVENT_PRESSED, entity, (float)t->selected); return true; }
    return false;
}

// ---------- Drawing ----------

static const char *font_for(const char *own, const Theme *th) { return own[0] ? own : th->font; }

static void draw_table(const World *world, const GuiItem *it, const Theme *th, const CDataTable *t) {
    Color m = it->modulate;
    float s = it->scale;
    Rectangle r = it->screen;
    Store *st = store_find(it->e);
    const char *font = font_for(t->font, th);
    float px = t->size * s * Accessibility_TextScale();
    TableGeometry tg = table_geometry(t, r, s);
    Column cols[MAX_COLUMNS];
    int nc = parse_columns(t->columns, cols);
    GuiDraw_Style(&th->field, r, m, s);
    GuiDraw_Scissor(GuiDraw_ClipAnd(it->clip, tg.body));
    int first = (int)(t->scroll_y * s / tg.row_h);
    for (int row = first; row < t->row_count; row++) {
        float y = tg.body.y + (float)row * tg.row_h - t->scroll_y * s;
        if (y > tg.body.y + tg.body.height) break;
        Rectangle rr = { tg.body.x, y, tg.body.width, tg.row_h };
        bool sel = row == t->selected;
        if (sel) GuiDraw_Style(&th->item_selected, rr, m, s);
        else if (row & 1) DrawRectangleRec(rr, GuiDraw_Tint((Color){ 255, 255, 255, 8 }, m));
        float x = tg.body.x;
        for (int c = 0; c < nc; c++) {
            float w = cols[c].width * s;
            char buf[CELL_BYTES];
            cell_text(st, t, it->e, row, c, buf, sizeof buf);
            if (buf[0] && x < tg.body.x + tg.body.width) {
                Rectangle cell = { x + 6 * s, y, w - 10 * s, tg.row_h };
                GuiDraw_Scissor(GuiDraw_ClipAnd(GuiDraw_ClipAnd(it->clip, tg.body), cell));
                GuiDraw_Text(cell, buf, font, px, GuiDraw_Tint(sel ? th->text_selected : th->text, m), GUI_ALIGN_BEGIN, GUI_ALIGN_CENTER, false, false);
                GuiDraw_Scissor(GuiDraw_ClipAnd(it->clip, tg.body));
            }
            x += w;
        }
    }
    GuiDraw_Scissor(GuiDraw_ClipAnd(it->clip, r));
    if (tg.header.height > 0) {
        GuiDraw_Style(&th->item_hover, tg.header, m, s);
        float x = r.x;
        for (int c = 0; c < nc; c++) {
            float w = cols[c].width * s;
            Rectangle cell = { x + 6 * s, tg.header.y, w - 10 * s, tg.header.height };
            char title[112];
            snprintf(title, sizeof title, "%.95s%s", cols[c].title, t->sort_column == c ? (t->sort_descending ? " v" : " ^") : "");
            GuiDraw_Scissor(GuiDraw_ClipAnd(it->clip, GuiDraw_ClipAnd(r, cell)));
            GuiDraw_Text(cell, title, font, px, GuiDraw_Tint(th->text, m), GUI_ALIGN_BEGIN, GUI_ALIGN_CENTER, false, false);
            GuiDraw_Scissor(GuiDraw_ClipAnd(it->clip, r));
            DrawRectangleRec((Rectangle){ x + w - 1, tg.header.y + 4 * s, 1, tg.header.height - 8 * s }, GuiDraw_Tint((Color){ 255, 255, 255, 40 }, m));
            x += w;
        }
    }
    if (tg.max_scroll > 0) {
        GuiDraw_Style(&th->scroll_track, tg.bar, m, s);
        GuiDraw_Style(&th->scroll_grab, tg.grab, m, s);
    }
    GuiDraw_Scissor(it->clip);
    (void)world;
}

static void draw_nodes(const World *world, const GuiItem *it, const Theme *th, const CNodeView *v) {
    Color m = it->modulate;
    float s = it->scale, k = v->zoom * s;
    Rectangle r = it->screen;
    Store *st = store_find(it->e);
    GuiDraw_Style(&th->field, r, m, s);
    GuiDraw_Scissor(GuiDraw_ClipAnd(it->clip, r));
    if (v->grid) {
        float step = 64 * k;
        while (step < 14 * s) step *= 2;                          // not a solid fill when far out
        float ox = fmodf(-v->pan_x * k, step), oy = fmodf(-v->pan_y * k, step);
        if (ox < 0) ox += step;
        if (oy < 0) oy += step;
        Color gc = GuiDraw_Tint((Color){ 255, 255, 255, 14 }, m);
        for (float x = r.x + ox; x < r.x + r.width; x += step) DrawRectangleRec((Rectangle){ x, r.y, 1, r.height }, gc);
        for (float y = r.y + oy; y < r.y + r.height; y += step) DrawRectangleRec((Rectangle){ r.x, y, r.width, 1 }, gc);
    }
    if (st) {
        Color link_default = GuiDraw_Tint(th->text_dim, m);
        float thick = fmaxf(1, 2 * k);
        for (int i = 0; i < st->link_n; i++) {
            if (st->link_a[i] < 0 || st->link_b[i] < 0) continue;
            const GuiNode *a = &st->nodes[st->link_a[i]], *b = &st->nodes[st->link_b[i]];
            Vector2 p0 = to_screen(v, r, s, a->x + a->w, a->y + a->h * 0.5f), p3 = to_screen(v, r, s, b->x, b->y + b->h * 0.5f);
            float minx = fminf(p0.x, p3.x) - 40 * k, maxx = fmaxf(p0.x, p3.x) + 40 * k, miny = fminf(p0.y, p3.y), maxy = fmaxf(p0.y, p3.y);
            if (maxx < r.x || minx > r.x + r.width || maxy < r.y || miny > r.y + r.height) continue;
            float dx = fmaxf(40 * k, fabsf(p3.x - p0.x) * 0.5f);
            Vector2 p1 = { p0.x + dx, p0.y }, p2 = { p3.x - dx, p3.y };
            Color c = st->links[i].color.a ? GuiDraw_Tint(st->links[i].color, m) : link_default;
            Vector2 prev = p0;
            int segs = (int)clampf((fabsf(p3.x - p0.x) + fabsf(p3.y - p0.y)) / (20 * s), 4, 16);    // near ones need fewer
            for (int seg = 1; seg <= segs; seg++) {
                float u = (float)seg / (float)segs, w = 1 - u;
                Vector2 q = { w * w * w * p0.x + 3 * w * w * u * p1.x + 3 * w * u * u * p2.x + u * u * u * p3.x,
                              w * w * w * p0.y + 3 * w * w * u * p1.y + 3 * w * u * u * p2.y + u * u * u * p3.y };
                DrawLineEx(prev, q, thick, c);
                prev = q;
            }
        }
        float px = fmaxf(8, 15 * k) * Accessibility_TextScale();
        for (int i = 0; i < st->node_n; i++) {
            const GuiNode *n = &st->nodes[i];
            Vector2 p = to_screen(v, r, s, n->x, n->y);
            Rectangle nr = { p.x, p.y, n->w * k, n->h * k };
            if (nr.x + nr.width < r.x || nr.x > r.x + r.width || nr.y + nr.height < r.y || nr.y > r.y + r.height) continue;
            bool sel = n->id == v->selected;
            Color fill = n->color.a ? n->color : th->panel.fill;
            GuiDraw_Box(nr, GuiDraw_Tint(fill, m), GuiDraw_Tint(sel ? th->accent : th->panel.border, m), sel ? 3 * fmaxf(s, k) : fmaxf(1, k), 6 * k);
            if (px >= 6) {
                Rectangle tr = { nr.x + 6 * k, nr.y, nr.width - 12 * k, nr.height };
                GuiDraw_Text(tr, n->text, font_for("", th), px, GuiDraw_Tint(th->text, m), GUI_ALIGN_CENTER, GUI_ALIGN_CENTER, true, false);
            }
        }
    }
    GuiDraw_Scissor(it->clip);
    (void)world;
}

static void draw_chart(const World *world, const GuiItem *it, const Theme *th, const CLineChart *c) {
    Color m = it->modulate;
    float s = it->scale;
    Rectangle r = it->screen;
    Store *st = store_find(it->e);
    GuiDraw_Style(&th->field, r, m, s);
    GuiDraw_Scissor(GuiDraw_ClipAnd(it->clip, r));
    float px = 13 * s * Accessibility_TextScale();
    float top = (c->title[0] ? 24 : 8) * s;
    Rectangle plot = { r.x + 52 * s, r.y + top, r.width - 52 * s - 12 * s, r.height - top - 10 * s };
    if (c->title[0]) GuiDraw_Text((Rectangle){ r.x, r.y + 2 * s, r.width, top }, c->title, th->font, px * 1.15f, GuiDraw_Tint(th->text, m), GUI_ALIGN_CENTER, GUI_ALIGN_CENTER, false, false);
    float lo = c->min_y, hi = c->max_y;
    int longest = 0;
    if (st) for (int i = 0; i < GUI_CHART_SERIES; i++) if (st->count[i] > longest) longest = st->count[i];
    if (st && c->auto_range) {
        lo = 1e30f; hi = -1e30f;
        for (int i = 0; i < GUI_CHART_SERIES; i++)
            for (int k = 0; k < st->count[i]; k++) { float v = st->values[i][k]; if (v == v) { lo = fminf(lo, v); hi = fmaxf(hi, v); } }
        if (lo > hi) { lo = 0; hi = 1; }
        float pad = (hi - lo) * 0.05f;
        if (pad == 0) pad = fmaxf(1, fabsf(hi) * 0.1f);
        lo -= pad; hi += pad;
    }
    if (hi <= lo) hi = lo + 1;
    int lines = c->grid_lines < 1 ? 1 : c->grid_lines;
    if (plot.width > 8 && plot.height > 8) {
        for (int i = 0; i <= lines; i++) {
            float y = plot.y + plot.height * (1 - (float)i / (float)lines);
            if (c->grid) DrawRectangleRec((Rectangle){ plot.x, y, plot.width, 1 }, GuiDraw_Tint((Color){ 255, 255, 255, 28 }, m));
            char label[32];
            snprintf(label, sizeof label, "%.4g", lo + (hi - lo) * (float)i / (float)lines);
            GuiDraw_Text((Rectangle){ r.x + 2 * s, y - 9 * s, 48 * s, 18 * s }, label, th->font, px, GuiDraw_Tint(th->text_dim, m), GUI_ALIGN_END, GUI_ALIGN_CENTER, false, false);
        }
        GuiDraw_Scissor(GuiDraw_ClipAnd(it->clip, plot));
        if (st && longest > 1) {
            float xs = plot.width / (float)(longest - 1);
            int cols = (int)plot.width + 1;
            for (int i = 0; i < GUI_CHART_SERIES; i++) {
                int n = st->count[i];
                if (n < 1) continue;
                Color col = st->color[i].a ? st->color[i] : (Color){ 90, 160, 255, 255 };
                col = GuiDraw_Tint(col, m);
                float thick = fmaxf(1, 1.6f * s);
                Vector2 prev = { 0 };
                bool have = false;
                if (n <= cols * 2) {
                    for (int k = 0; k < n; k++) {
                        float v = st->values[i][k];
                        if (v != v) { have = false; continue; }
                        Vector2 q = { plot.x + (float)k * xs, plot.y + plot.height * (1 - (v - lo) / (hi - lo)) };
                        if (have) DrawLineEx(prev, q, thick, col);
                        prev = q; have = true;
                    }
                } else {                                      // more points than pixels: each pixel column's lowest and highest
                    for (int px_i = 0; px_i < cols; px_i++) {
                        int a = (int)((double)px_i * (n - 1) / cols), b = (int)((double)(px_i + 1) * (n - 1) / cols);
                        if (b >= n) b = n - 1;
                        float vmin = 1e30f, vmax = -1e30f;
                        for (int k = a; k <= b; k++) { float v = st->values[i][k]; if (v == v) { vmin = fminf(vmin, v); vmax = fmaxf(vmax, v); } }
                        if (vmin > vmax) continue;
                        float x = plot.x + (float)px_i;
                        Vector2 q0 = { x, plot.y + plot.height * (1 - (vmin - lo) / (hi - lo)) }, q1 = { x, plot.y + plot.height * (1 - (vmax - lo) / (hi - lo)) };
                        if (have && (prev.y > q0.y + thick || prev.y < q1.y - thick)) DrawLineEx(prev, prev.y > q0.y ? q0 : q1, thick, col);   // only a jump needs joining
                        DrawLineEx(q0, q1, thick, col);
                        prev = q1; have = true;
                    }
                }
            }
        }
        GuiDraw_Scissor(GuiDraw_ClipAnd(it->clip, r));
        if (c->legend && st) {
            float y = plot.y + 4 * s;
            for (int i = 0; i < GUI_CHART_SERIES; i++) {
                if (!st->count[i] || !st->name[i][0]) continue;
                Color col = st->color[i].a ? st->color[i] : (Color){ 90, 160, 255, 255 };
                float w = GuiDraw_TextWidth(th->font, px, st->name[i], (int)strlen(st->name[i]));
                float x = plot.x + plot.width - w - 28 * s;
                DrawRectangleRec((Rectangle){ x, y + 6 * s, 14 * s, 3 * s }, GuiDraw_Tint(col, m));
                GuiDraw_Text((Rectangle){ x + 18 * s, y, w + 8 * s, 15 * s }, st->name[i], th->font, px, GuiDraw_Tint(th->text, m), GUI_ALIGN_BEGIN, GUI_ALIGN_CENTER, false, false);
                y += 16 * s;
            }
        }
    }
    GuiDraw_Scissor(it->clip);
    (void)world;
}

void GuiData_Draw(const World *world, GuiIds *g, const GuiItem *it, const Theme *th) {
    const CDataTable *t = Gui_Get(world, it->e, g->datatable);
    if (t) draw_table(world, it, th, t);
    const CNodeView *v = Gui_Get(world, it->e, g->nodeview);
    if (v) draw_nodes(world, it, th, v);
    const CLineChart *c = Gui_Get(world, it->e, g->linechart);
    if (c) draw_chart(world, it, th, c);
    const CMinimap *mm = Gui_Get(world, it->e, g->minimap);
    if (mm) GuiMinimap_Draw(world, g, it, th, mm);
}
