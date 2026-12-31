#include "ui/nk_dock.h"
#include "ui/nk_palette.h"
#include "ui/nk_panels.h"
#include "ui/nk_config.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_PANELS 32
#define MAX_NODES  64
#define MAX_TABS   16
#define GAP        5          // the splitter strip between two children
#define MIN_SIZE   80         // no child gets smaller than this
#define TAB_H      24

typedef struct {
    char id[32], title[48];
    NkDockDraw draw;
    void *user;
    int leaf;                 // its tab stack, or -1 when closed
    bool no_scroll;           // draws to fit: its group has no scrollbar
} Panel;

typedef struct {
    bool used, split, vertical;
    float ratio;
    int a, b, parent;         // split: children; every node: parent (-1 at the root)
    int tabs[MAX_TABS], count, active;
    struct nk_rect r, bar;    // bar: the splitter strip
} Node;

static Panel panels[MAX_PANELS];
static int   panel_count;
static Node  nodes[MAX_NODES];
static int   root = -1;
static int   dragging = -1;   // the split whose strip is held

// Dragging a tab: pressed on one, then moved far enough; dropped on a leaf's middle it joins
// that tab stack, on an edge it splits the leaf there
enum { DROP_NONE, DROP_CENTER, DROP_LEFT, DROP_RIGHT, DROP_TOP, DROP_BOTTOM };
#define DRAG_START 6
static int  tab_pressed = -1;  // panel whose tab the mouse went down on
static bool tab_dragging;
static int  drop_leaf = -1, drop_zone;

static int node_new(int parent) {
    for (int i = 0; i < MAX_NODES; i++)
        if (!nodes[i].used) { nodes[i] = (Node){ .used = true, .parent = parent, .ratio = 0.5f }; return i; }
    return -1;
}

static int panel_find(const char *id, size_t len) {
    for (int i = 0; i < panel_count; i++)
        if (strlen(panels[i].id) == len && strncmp(panels[i].id, id, len) == 0) return i;
    return -1;
}

int NkDock_Add(const char *id, const char *title, NkDockDraw draw, void *user) {
    if (panel_count == MAX_PANELS) return -1;
    Panel *p = &panels[panel_count];
    snprintf(p->id, sizeof p->id, "%s", id);
    snprintf(p->title, sizeof p->title, "%s", title);
    p->draw = draw;
    p->user = user;
    p->leaf = -1;
    return panel_count++;
}

// ---------- The layout line ----------

static int parse(const char **s, int parent) {
    int n = node_new(parent);
    if (n < 0) return -1;
    Node *nd = &nodes[n];
    if ((**s == 'h' || **s == 'v') && isdigit((unsigned char)(*s)[1])) {   // (a panel id never looks like h0)
        nd->split = true;
        nd->vertical = **s == 'v';
        char *end;
        nd->ratio = strtof(*s + 1, &end);
        if (end == *s + 1 || *end != '(' || nd->ratio <= 0.0f || nd->ratio >= 1.0f) return -1;
        *s = end + 1;
        if ((nd->a = parse(s, n)) < 0 || **s != ',') return -1;
        (*s)++;
        if ((nd->b = parse(s, n)) < 0 || **s != ')') return -1;
        (*s)++;
        return n;
    }
    for (;;) {
        bool active = **s == '*';
        if (active) (*s)++;
        size_t len = strcspn(*s, "|,)");
        int p = panel_find(*s, len);
        if (p >= 0 && panels[p].leaf < 0 && nd->count < MAX_TABS) {     // unknown ids are dropped
            if (active) nd->active = nd->count;
            nd->tabs[nd->count++] = p;
            panels[p].leaf = n;
        }
        *s += len;
        if (**s != '|') return n;
        (*s)++;
    }
}

static int first_leaf(int n) {
    while (n >= 0 && nodes[n].split) n = nodes[n].a;
    return n;
}

static void add_tab(int leaf, int p) {
    Node *nd = &nodes[leaf];
    if (nd->count == MAX_TABS) return;
    nd->active = nd->count;
    nd->tabs[nd->count++] = p;
    panels[p].leaf = leaf;
}

bool NkDock_SetLayout(const char *line) {
    Node saved_nodes[MAX_NODES];
    int saved_leaf[MAX_PANELS];
    memcpy(saved_nodes, nodes, sizeof nodes);
    for (int i = 0; i < panel_count; i++) { saved_leaf[i] = panels[i].leaf; panels[i].leaf = -1; }
    memset(nodes, 0, sizeof nodes);
    const char *s = line;
    int r = parse(&s, -1);
    if (r < 0 || *s) {
        memcpy(nodes, saved_nodes, sizeof nodes);
        for (int i = 0; i < panel_count; i++) panels[i].leaf = saved_leaf[i];
        return false;
    }
    root = r;
    dragging = -1;
    int leaf = first_leaf(root);
    for (int i = 0; i < panel_count; i++)                 // panels the line leaves out
        if (panels[i].leaf < 0) { int active = nodes[leaf].active; add_tab(leaf, i); nodes[leaf].active = active; }
    return true;
}

static void write_node(int n, char *out, size_t size, size_t *at) {
    Node *nd = &nodes[n];
    if (nd->split) {
        *at += snprintf(out + *at, *at < size ? size - *at : 0, "%c%.2f(", nd->vertical ? 'v' : 'h', nd->ratio);
        write_node(nd->a, out, size, at);
        *at += snprintf(out + *at, *at < size ? size - *at : 0, ",");
        write_node(nd->b, out, size, at);
        *at += snprintf(out + *at, *at < size ? size - *at : 0, ")");
        return;
    }
    for (int i = 0; i < nd->count; i++)
        *at += snprintf(out + *at, *at < size ? size - *at : 0, "%s%s%s", i ? "|" : "",
                        i == nd->active && i ? "*" : "", panels[nd->tabs[i]].id);
}

void NkDock_Layout(char *out, size_t size) {
    size_t at = 0;
    if (size) out[0] = 0;
    if (root >= 0) write_node(root, out, size, &at);
    if (at >= size) out[0] = 0;          // too long to keep: the default layout comes back
}

// ---------- Opening and closing ----------

int NkDock_Count(void) { return panel_count; }
const char *NkDock_Title(int p) { return p >= 0 && p < panel_count ? panels[p].title : ""; }

void NkDock_SetTitle(int p, const char *title) {
    if (p >= 0 && p < panel_count) snprintf(panels[p].title, sizeof panels[p].title, "%s", title);
}

void NkDock_SetNoScroll(int p, bool on) { if (p >= 0 && p < panel_count) panels[p].no_scroll = on; }

const char *NkDock_Id(int p) { return p >= 0 && p < panel_count ? panels[p].id : ""; }

bool NkDock_IsOpen(int p) { return p >= 0 && p < panel_count && panels[p].leaf >= 0; }

// A leaf left with no tabs goes, and its sibling takes the parent's place
static void remove_leaf(int leaf) {
    int parent = nodes[leaf].parent;
    if (parent < 0) return;                          // the root stays, even empty
    int sib = nodes[parent].a == leaf ? nodes[parent].b : nodes[parent].a;
    int grand = nodes[parent].parent;
    nodes[sib].parent = grand;
    if (grand < 0) root = sib;
    else if (nodes[grand].a == parent) nodes[grand].a = sib;
    else nodes[grand].b = sib;
    nodes[leaf].used = nodes[parent].used = false;
    if (dragging == parent) dragging = -1;
}

void NkDock_SetOpen(int p, bool open) {
    if (p < 0 || p >= panel_count || open == NkDock_IsOpen(p)) return;
    if (open) { add_tab(first_leaf(root), p); return; }
    Node *nd = &nodes[panels[p].leaf];
    for (int i = 0; i < nd->count; i++)
        if (nd->tabs[i] == p) { memmove(&nd->tabs[i], &nd->tabs[i + 1], (size_t)(nd->count - i - 1) * sizeof(int)); nd->count--; break; }
    if (nd->active >= nd->count) nd->active = nd->count ? nd->count - 1 : 0;
    int leaf = panels[p].leaf;
    panels[p].leaf = -1;
    if (nd->count == 0) remove_leaf(leaf);
}

int NkDock_Find(const char *id) { return id ? panel_find(id, strlen(id)) : -1; }

void NkDock_Show(int p) {
    if (p < 0 || p >= panel_count) return;
    NkDock_SetOpen(p, true);
    if (!NkDock_IsOpen(p)) return;                   // no room for it
    Node *nd = &nodes[panels[p].leaf];
    for (int i = 0; i < nd->count; i++)
        if (nd->tabs[i] == p) nd->active = i;
}

// Opens p as a tab in the same stack as 'with' (the panel the user is likely looking at), and shows it
void NkDock_ShowWith(int p, int with, bool move) {
    if (p < 0 || p >= panel_count) return;
    bool beside = with >= 0 && with < panel_count && NkDock_IsOpen(with);
    if (beside && NkDock_IsOpen(p) && move && panels[p].leaf != panels[with].leaf) NkDock_SetOpen(p, false);
    if (beside && !NkDock_IsOpen(p)) add_tab(panels[with].leaf, p);
    NkDock_Show(p);
}

// ---------- Moving a tab ----------

static void take_tab(int p) {                        // off its stack, as when closed
    NkDock_SetOpen(p, false);
}

static void drop(int p) {
    int target = drop_leaf, zone = drop_zone;
    if (target < 0 || zone == DROP_NONE) return;
    Node *t = &nodes[target];
    if (zone == DROP_CENTER) {
        if (panels[p].leaf == target) return;
        take_tab(p);
        add_tab(target, p);
        return;
    }
    if (panels[p].leaf == target && t->count == 1) return;   // nothing would be left to split
    take_tab(p);                                     // (target survives: it still has tabs)
    int old = node_new(target), nw = node_new(target);
    if (old < 0 || nw < 0) {                          // no room: put it back as a tab
        if (old >= 0) nodes[old].used = false;
        if (nw >= 0) nodes[nw].used = false;
        add_tab(target, p);
        return;
    }
    t = &nodes[target];
    memcpy(nodes[old].tabs, t->tabs, sizeof t->tabs);
    nodes[old].count = t->count;
    nodes[old].active = t->active;
    for (int i = 0; i < t->count; i++) panels[t->tabs[i]].leaf = old;
    t->count = 0;
    t->split = true;
    t->vertical = zone == DROP_TOP || zone == DROP_BOTTOM;
    t->ratio = 0.5f;
    bool first = zone == DROP_LEFT || zone == DROP_TOP;
    t->a = first ? nw : old;
    t->b = first ? old : nw;
    add_tab(nw, p);
}

// Which leaf and part of it the mouse is over
static void find_drop(struct nk_vec2 m) {
    drop_leaf = -1;
    drop_zone = DROP_NONE;
    for (int n = 0; n < MAX_NODES; n++) {
        Node *nd = &nodes[n];
        if (!nd->used || nd->split || !NK_INBOX(m.x, m.y, nd->r.x, nd->r.y, nd->r.w, nd->r.h)) continue;
        float fx = (m.x - nd->r.x) / nd->r.w, fy = (m.y - nd->r.y) / nd->r.h;
        float dl = fx, dr = 1 - fx, dt = fy, db = 1 - fy, d = dl;
        drop_zone = DROP_LEFT;
        if (dr < d) { d = dr; drop_zone = DROP_RIGHT; }
        if (dt < d) { d = dt; drop_zone = DROP_TOP; }
        if (db < d) { d = db; drop_zone = DROP_BOTTOM; }
        if (d > 0.25f) drop_zone = DROP_CENTER;
        drop_leaf = n;
        return;
    }
}

static void tab_drag(struct nk_context *ctx) {
    const struct nk_input *in = &ctx->input;
    if (tab_pressed < 0) return;
    if (in->mouse.buttons[NK_BUTTON_LEFT].down) {
        struct nk_vec2 from = in->mouse.buttons[NK_BUTTON_LEFT].clicked_pos;
        float dx = in->mouse.pos.x - from.x, dy = in->mouse.pos.y - from.y;
        if (dx * dx + dy * dy > DRAG_START * DRAG_START) tab_dragging = true;
        if (tab_dragging) find_drop(in->mouse.pos);
        return;
    }
    if (tab_dragging) drop(tab_pressed);
    tab_pressed = -1;
    tab_dragging = false;
    drop_leaf = -1;
}

// Where the dragged tab would go, shaded over the leaf's window
static void drop_preview(struct nk_context *ctx, int n) {
    if (!tab_dragging || drop_leaf != n) return;
    struct nk_rect r = nodes[n].r;
    switch (drop_zone) {
    case DROP_LEFT:   r.w *= 0.5f; break;
    case DROP_RIGHT:  r.x += r.w * 0.5f; r.w *= 0.5f; break;
    case DROP_TOP:    r.h *= 0.5f; break;
    case DROP_BOTTOM: r.y += r.h * 0.5f; r.h *= 0.5f; break;
    default: break;
    }
    struct nk_command_buffer *canvas = nk_window_get_canvas(ctx);
    nk_push_scissor(canvas, nodes[n].r);
    nk_fill_rect(canvas, r, 0, Pal_Alpha(Pal()->accent, 70));
    nk_stroke_rect(canvas, r, 0, 2, Pal_Alpha(Pal()->accent, 200));
}

// ---------- Each frame ----------

static void place(int n, struct nk_rect r) {
    Node *nd = &nodes[n];
    nd->r = r;
    if (!nd->split) return;
    float total = nd->vertical ? r.h : r.w;
    float first = (total - GAP) * nd->ratio;
    if (nd->vertical) {
        nd->bar = nk_rect(r.x, r.y + first, r.w, GAP);
        place(nd->a, nk_rect(r.x, r.y, r.w, first));
        place(nd->b, nk_rect(r.x, r.y + first + GAP, r.w, r.h - first - GAP));
    } else {
        nd->bar = nk_rect(r.x + first, r.y, GAP, r.h);
        place(nd->a, nk_rect(r.x, r.y, first, r.h));
        place(nd->b, nk_rect(r.x + first + GAP, r.y, r.w - first - GAP, r.h));
    }
}

// Takes or lets go of a splitter strip and moves the held one; returns the strip to show a
// resize cursor for (-1: none)
static int splitters(struct nk_context *ctx) {
    const struct nk_input *in = &ctx->input;
    bool down = in->mouse.buttons[NK_BUTTON_LEFT].down;
    if (!down) dragging = -1;
    for (int n = 0; n < MAX_NODES && dragging < 0 && down; n++)
        if (nodes[n].used && nodes[n].split && nk_input_has_mouse_click_down_in_rect(in, NK_BUTTON_LEFT, nodes[n].bar, nk_true))
            dragging = n;
    int hover = dragging;
    for (int n = 0; n < MAX_NODES && hover < 0; n++)
        if (nodes[n].used && nodes[n].split && nk_input_is_mouse_hovering_rect(in, nodes[n].bar)) hover = n;
    if (dragging < 0) return hover;
    Node *nd = &nodes[dragging];
    float total = (nd->vertical ? nd->r.h : nd->r.w) - GAP;
    float at = nd->vertical ? in->mouse.pos.y - nd->r.y : in->mouse.pos.x - nd->r.x;
    if (total <= 2 * MIN_SIZE) return hover;
    if (at < MIN_SIZE) at = MIN_SIZE;
    if (at > total - MIN_SIZE) at = total - MIN_SIZE;
    nd->ratio = at / total;
    return hover;
}

static char default_layout[256];      // for "Reset layout" (NkDock_SetDefault)

void NkDock_SetDefault(const char *line) { snprintf(default_layout, sizeof default_layout, "%s", line); }

// A tab's right-click menu: close it, bring a closed panel here, reset the layout. The choice
// is made after the tab row is drawn (it changes the stacks).
static int  menu_close = -1, menu_open_panel = -1, menu_leaf = -1;
static bool menu_reset;
static void (*after_reset)(const char *line);
void NkDock_SetResetHook(void (*hook)(const char *line)) { after_reset = hook; }

static void tab_menu(struct nk_context *ctx, int n, int p, struct nk_rect at) {
    if (!nk_contextual_begin(ctx, 0, nk_vec2(220, 60 + 26.0f * panel_count), at)) return;
    nk_layout_row_dynamic(ctx, 22, 1);
    char label[96];
    snprintf(label, sizeof label, "Close %s", panels[p].title);
    if (nk_contextual_item_label(ctx, label, NK_TEXT_LEFT)) menu_close = p;
    for (int i = 0; i < panel_count; i++) {
        if (panels[i].leaf >= 0) continue;
        snprintf(label, sizeof label, "Open %s here", panels[i].title);
        if (nk_contextual_item_label(ctx, label, NK_TEXT_LEFT)) { menu_open_panel = i; menu_leaf = n; }
    }
    if (default_layout[0] && nk_contextual_item_label(ctx, "Reset layout", NK_TEXT_LEFT)) menu_reset = true;
    nk_contextual_end(ctx);
}

static void tab_menu_apply(void) {
    if (menu_close >= 0) NkDock_SetOpen(menu_close, false);
    if (menu_open_panel >= 0 && menu_leaf >= 0 && nodes[menu_leaf].used && !nodes[menu_leaf].split) {
        add_tab(menu_leaf, menu_open_panel);
        nodes[menu_leaf].active = nodes[menu_leaf].count - 1;
    }
    if (menu_reset && NkDock_SetLayout(default_layout) && after_reset) after_reset(default_layout);
    menu_close = menu_open_panel = menu_leaf = -1;
    menu_reset = false;
}

static void leaf_window(struct nk_context *ctx, int n) {
    Node *nd = &nodes[n];
    char name[16];
    snprintf(name, sizeof name, "dock%d", n);
    nk_window_set_bounds(ctx, name, nd->r);          // before nk_begin, so a resize shows this frame
    if (nk_begin(ctx, name, nd->r, NK_WINDOW_BORDER | NK_WINDOW_NO_SCROLLBAR) && nd->count > 0) {
        const struct nk_user_font *font = ctx->style.font;
        float want[MAX_TABS], total = 0;
        for (int i = 0; i < nd->count; i++) {
            const char *title = panels[nd->tabs[i]].title;
            want[i] = font->width(font->userdata, font->height, title, (int)strlen(title)) + 24;
            total += want[i] + ctx->style.window.spacing.x;
        }
        float room = nk_window_get_content_region(ctx).w;
        float squeeze = total > room ? room / total : 1.0f;     // too many tabs: all get narrower
        nk_layout_row_begin(ctx, NK_STATIC, TAB_H, nd->count);
        for (int i = 0; i < nd->count; i++) {
            const char *title = panels[nd->tabs[i]].title;
            nk_layout_row_push(ctx, want[i] * squeeze);
            if (tab_pressed < 0 && nk_input_has_mouse_click_down_in_rect(&ctx->input, NK_BUTTON_LEFT, nk_widget_bounds(ctx), nk_true)
                && ctx->input.mouse.buttons[NK_BUTTON_LEFT].clicked)
                tab_pressed = nd->tabs[i];
            bool on = i == nd->active;
            struct nk_rect tb = nk_widget_bounds(ctx);
            struct nk_style_selectable keep = ctx->style.selectable;
            NkTabStyle(ctx);
            if (nk_selectable_label(ctx, title, NK_TEXT_CENTERED, &on) && on) nd->active = i;
            ctx->style.selectable = keep;
            if (i == nd->active)                                          // the open tab: an accent line under it
                nk_fill_rect(nk_window_get_canvas(ctx), nk_rect(tb.x + 6, tb.y + tb.h - 2, tb.w - 12, 2), 1, Pal()->accent);
            tab_menu(ctx, n, nd->tabs[i], tb);
        }
        nk_layout_row_end(ctx);
        Panel *p = &panels[nd->tabs[nd->active]];
        float body = nk_window_get_content_region(ctx).h - TAB_H - ctx->style.window.spacing.y;
        nk_layout_row_dynamic(ctx, body > 1 ? body : 1, 1);
        if (nk_group_begin_titled(ctx, p->id, "", p->no_scroll ? NK_WINDOW_NO_SCROLLBAR : 0)) {
            p->draw(ctx, p->user);
            nk_group_end(ctx);
        }
    }
    drop_preview(ctx, n);
    nk_end(ctx);
}

void NkDock_Frame(struct nk_context *ctx, float x, float y, float w, float h) {
    if (root < 0) return;
    place(root, nk_rect(x, y, w, h));
    int hover = splitters(ctx);
    tab_drag(ctx);                                   // (may change the tree)
    place(root, nk_rect(x, y, w, h));                // again, with a dragged ratio or a drop
    for (int n = 0; n < MAX_NODES; n++)
        if (nodes[n].used && !nodes[n].split) leaf_window(ctx, n);
    tab_menu_apply();
    if (hover >= 0)                                  // after the windows, which reset it
        ctx->style.cursor_active = ctx->style.cursors[nodes[hover].vertical ? NK_CURSOR_RESIZE_VERTICAL : NK_CURSOR_RESIZE_HORIZONTAL];
}
