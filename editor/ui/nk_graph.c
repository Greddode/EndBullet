// The Graph panel: a node canvas for visual scripts (.vcode) and animation graphs
// (.animgraph) and shader graphs (.shadergraph), drawn from engine/graph.h's node descriptions, so it knows nothing about
// what a graph means. The canvas is the same for both; the node list and the properties
// shown come from the graph's kind.
//
//   drag a node: move it (shift-click adds to the selection; shift-drag on empty space
//   boxes nodes)   drag from a pin to another pin: link them   drag empty space or use the
//   wheel: pan   right-click empty space: add a node (type to search)   Delete: remove the
//   selected nodes or link   right-click a node: its menu
//   Each node's properties and unconnected input values are edited in the side column.
//   Ctrl+wheel (or the - + Fit buttons) zooms the view. Text keeps its size, so below 60%
//   only the node's shape and title show.
//   F9 or a click on the dot at a node's left edge sets a breakpoint: Play pauses after the
//   frame the node ran in, and the node shows the values its inputs had.
//   Ctrl+C / Ctrl+X / Ctrl+V / Ctrl+D copy, cut, paste and duplicate the selected nodes (and the
//   wires among them; the clipboard holds text, so a group can go to another graph or a chat).
//   Drop a wire on empty space: a menu of the nodes that fit that pin, already connected.
//   Right-click a wire: add a reroute point. A comment box (drag its title to move it with
//   what is inside, drag its corner to resize) groups nodes. Nodes that cannot work (a call to
//   a function that is gone, a wire to a pin that is gone) are red with a "!": hover for why.
#include "ui/nk_panels.h"
#include "ui/nk_shell.h"
#include "ui/nk_dock.h"
#include "ui/nk_config.h"
#include "app/editor.h"
#include "script/graph_edit.h"
#include "engine/graph.h"
#include "engine/material.h"
#include "assets/material_preview.h"
#include "assets/files.h"
#include "scene/inspector.h"
#include "engine/log.h"
#include "engine/script.h"
#include "lua.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define NODE_W    214.0f
#define HEAD_H    24.0f
#define PIN_ROW   22.0f
#define PROP_ROW  17.0f
#define PIN_R     6.0f
#define SIDE_W    270.0f
#define MAX_VIEW  512
#define ZOOM_MIN  0.25f
#define ZOOM_MAX  1.5f

typedef struct {
    int           id;
    GraphNodeDef  def;
    struct nk_rect r;
    int           in_pin[GRAPH_MAX_PINS], in_n;      // def pin indexes
    int           out_pin[GRAPH_MAX_PINS], out_n;
    int           prop_rows;
    bool          small;                             // a reroute point
    bool          comment;                           // a comment box
} NodeView;

static uintptr_t last_commit_field;      // the field the last commit came from (0: not a field)
static double    last_commit_time;
static NodeView views[MAX_VIEW];
static int      view_n;
static int      active = -1;
static float    Z = 1.0f;                 // the zoom of the graph being drawn
static float    zoom_step;                // a zoom button pressed (a factor; 0: none) or 99: fit

typedef enum { DRAG_NONE, DRAG_NODES, DRAG_PAN, DRAG_LINK, DRAG_BOX, DRAG_RESIZE } DragKind;
static DragKind drag;
static bool     drag_moved;
static struct nk_vec2 box_from;
static struct { int node; char pin[24]; bool output; } link_from;     // a link being drawn
static bool     menu_was_open;
static char     search[48];
static struct nk_vec2 menu_at;           // where the add menu was opened, in graph coordinates
#define TRACE_IDS 1024
static int    trace_seen[TRACE_IDS];     // each node's run count when last looked at
static double trace_ran[TRACE_IDS];      // when it last changed (GetTime), for the highlight
static char   trace_doc[256];            // the graph those belong to
static float ran_glow(int id);
static struct nk_vec2 last_m;            // the mouse last frame, for drags
static float    menu_y;                  // ...and on screen (the menu stays inside the panel)
static int      menu_node;               // the node a right-click landed on (0: empty space)
static int      menu_link = -1;          // ...or the wire (index)
static struct nk_vec2 press_pos;         // where the left button went down
static int      resize_id;               // the comment box being resized
static int      carry[256], carry_n;     // nodes inside a comment box that is being dragged
// A wire dropped on empty space: the menu that opens lists the nodes with a pin that fits, and joins the new node to it
static struct { bool active; int node; char pin[24]; bool output; char kind; } pending;

// ---------- Colours ----------

static struct nk_color pin_color(char kind) {
    switch (kind) {
    case '>': return nk_rgb(235, 235, 235);
    case 'n': return nk_rgb(120, 205, 130);
    case 'b': return nk_rgb(235, 105, 105);
    case 's': return nk_rgb(225, 125, 225);
    case 'e': return nk_rgb(105, 205, 235);
    case '2': return nk_rgb(170, 225, 90);
    case '3': return nk_rgb(240, 212, 95);
    case 't': return nk_rgb(240, 160, 70);
    case 'L': return nk_rgb(110, 160, 245);
    case 'M': return nk_rgb(90, 215, 200);
    case 'S': return nk_rgb(245, 150, 110);
    default:  return nk_rgb(175, 175, 175);
    }
}

static struct nk_color head_color(const GraphNodeDef *d) {
    static const struct { const char *cat; struct nk_color c; } table[] = {
        { "Events", { 170, 65, 65, 255 } },   { "Flow", { 85, 110, 165, 255 } },     { "Variables", { 190, 125, 55, 255 } },
        { "Values", { 75, 150, 115, 255 } },  { "Math", { 80, 140, 95, 255 } },      { "Logic", { 140, 95, 165, 255 } },
        { "Vector", { 180, 160, 65, 255 } },  { "Entity", { 65, 140, 180, 255 } },   { "Other", { 115, 115, 115, 255 } },
        { "Result", { 170, 65, 65, 255 } },   { "Material", { 190, 125, 55, 255 } }, { "Input", { 65, 140, 180, 255 } },
        { "Coordinates", { 120, 150, 60, 255 } }, { "Pattern", { 140, 95, 165, 255 } }, { "Colour", { 180, 90, 130, 255 } },
        { "States", { 190, 130, 55, 255 } },   { "Functions", { 60, 130, 150, 255 } }, { "Macros", { 125, 90, 170, 255 } },
        { "Collections", { 70, 110, 190, 255 } },
    };
    for (size_t i = 0; i < sizeof table / sizeof *table; i++) if (strcmp(table[i].cat, d->category) == 0) return table[i].c;
    return nk_rgb(60, 95, 140);               // a function from the engine
}

// ---------- Layout ----------

static void layout_nodes(GraphDoc *doc, float ox, float oy) {
    const Graph *g = doc->graph;
    view_n = 0;
    for (int i = 0; i < g->node_count && view_n < MAX_VIEW; i++) {
        const GraphNode *n = &g->nodes[i];
        NodeView *v = &views[view_n];
        memset(v, 0, sizeof *v);
        v->id = n->id;
        if (!Graph_NodeDef(g, n, &v->def)) {                 // from a newer version: shown as a stub
            memset(&v->def, 0, sizeof v->def);
            snprintf(v->def.title, sizeof v->def.title, "? %.40s", n->type);
        }
        for (int p = 0; p < v->def.pin_count; p++) {
            if (v->def.pins[p].output) v->out_pin[v->out_n++] = p;
            else v->in_pin[v->in_n++] = p;
        }
        if (g->kind == GRAPH_SCRIPT && strncmp(n->type, "reroute", 7) == 0) {
            v->small = true;
            v->r = nk_rect(ox + n->x * Z, oy + n->y * Z, 30 * Z, 22 * Z);
            view_n++;
            continue;
        }
        if (g->kind == GRAPH_SCRIPT && strcmp(n->type, "comment") == 0) {
            float w = (float)atof(Graph_Prop(n, "w")), hh = (float)atof(Graph_Prop(n, "h"));
            v->comment = true;
            v->r = nk_rect(ox + n->x * Z, oy + n->y * Z, (w < 80 ? 320 : w) * Z, (hh < 50 ? 180 : hh) * Z);
            view_n++;
            continue;
        }
        if (g->kind == GRAPH_ANIM && Graph_Prop(n, "name")[0]) snprintf(v->def.title, sizeof v->def.title, "%.40s", Graph_Prop(n, "name"));
        for (int p = 0; p < v->def.prop_count; p++)
            if (Graph_Prop(n, v->def.props[p].key)[0] && !(g->kind == GRAPH_ANIM && strcmp(v->def.props[p].key, "name") == 0)) v->prop_rows++;
        int rows = v->in_n > v->out_n ? v->in_n : v->out_n;
        float h = HEAD_H + (float)rows * PIN_ROW + (float)v->prop_rows * PROP_ROW + 8;
        v->r = nk_rect(ox + n->x * Z, oy + n->y * Z, NODE_W * Z, h * Z);
        view_n++;
    }
}

static NodeView *view_of(int id) {
    for (int i = 0; i < view_n; i++) if (views[i].id == id) return &views[i];
    return NULL;
}

static struct nk_vec2 pin_pos(const NodeView *v, const GraphPin *p, bool output) {
    if (v->small) return nk_vec2(output ? v->r.x + v->r.w : v->r.x, v->r.y + v->r.h / 2);
    int row = 0;
    const int *list = output ? v->out_pin : v->in_pin;
    int n = output ? v->out_n : v->in_n;
    for (int i = 0; i < n; i++) if (&v->def.pins[list[i]] == p) row = i;
    return nk_vec2(output ? v->r.x + v->r.w : v->r.x, v->r.y + (HEAD_H + (float)row * PIN_ROW + PIN_ROW / 2) * Z);
}

typedef struct { int node; const GraphPin *pin; bool output; } PinHit;

static bool pin_at(struct nk_vec2 m, PinHit *hit) {
    for (int i = view_n - 1; i >= 0; i--) {
        const NodeView *v = &views[i];
        for (int k = 0; k < v->def.pin_count; k++) {
            const GraphPin *p = &v->def.pins[k];
            struct nk_vec2 c = pin_pos(v, p, p->output);
            if (fabsf(m.x - c.x) < (PIN_R + 5) * Z && fabsf(m.y - c.y) < PIN_ROW * Z / 2) { hit->node = v->id; hit->pin = p; hit->output = p->output; return true; }
        }
    }
    return false;
}

static int node_at(struct nk_vec2 m) {
    for (int i = view_n - 1; i >= 0; i--)
        if (!views[i].comment && NK_INBOX(m.x, m.y, views[i].r.x, views[i].r.y, views[i].r.w, views[i].r.h)) return views[i].id;
    for (int i = view_n - 1; i >= 0; i--)            // a comment box is taken by its title bar only: what is inside it is free
        if (views[i].comment && NK_INBOX(m.x, m.y, views[i].r.x, views[i].r.y, views[i].r.w, HEAD_H * Z)) return views[i].id;
    return 0;
}

static int resize_handle_at(struct nk_vec2 m) {
    for (int i = view_n - 1; i >= 0; i--)
        if (views[i].comment && NK_INBOX(m.x, m.y, views[i].r.x + views[i].r.w - 18, views[i].r.y + views[i].r.h - 18, 18, 18)) return views[i].id;
    return 0;
}

// The kind of value a data pin carries. A reroute point takes the kind of what feeds it.
static char data_kind(const Graph *g, int node, const char *pin, int depth) {
    const GraphNode *n = Graph_FindNode(g, node);
    GraphNodeDef d;
    if (!n || !Graph_NodeDef(g, n, &d)) return 'a';
    const GraphPin *p = Graph_DefPin(&d, pin);
    if (!p) return 'a';
    if (strncmp(n->type, "reroute", 7) == 0 && p->kind == 'a' && depth < 16) {
        int li = Graph_LinkInto(g, node, "in");
        if (li >= 0) return data_kind(g, g->links[li].from, g->links[li].from_pin, depth + 1);
    }
    return p->kind;
}

// ---------- Links ----------

static void link_curve(struct nk_vec2 a, struct nk_vec2 b, struct nk_vec2 c[4]) {
    float d = fabsf(b.x - a.x) * 0.5f;
    if (d < 40) d = 40;
    c[0] = a;
    c[1] = nk_vec2(a.x + d, a.y);
    c[2] = nk_vec2(b.x - d, b.y);
    c[3] = b;
}

static struct nk_vec2 bezier(const struct nk_vec2 c[4], float t) {
    float u = 1 - t;
    return nk_vec2(u * u * u * c[0].x + 3 * u * u * t * c[1].x + 3 * u * t * t * c[2].x + t * t * t * c[3].x,
                   u * u * u * c[0].y + 3 * u * u * t * c[1].y + 3 * u * t * t * c[2].y + t * t * t * c[3].y);
}

static bool link_ends(const Graph *g, const GraphLink *l, struct nk_vec2 *a, struct nk_vec2 *b, char *kind) {
    const NodeView *vf = view_of(l->from), *vt = view_of(l->to);
    if (!vf || !vt) return false;
    const GraphPin *pf = Graph_DefPin(&vf->def, l->from_pin), *pt = Graph_DefPin(&vt->def, l->to_pin);
    if (!pf || !pt) return false;
    *a = pin_pos(vf, pf, true);
    *b = pin_pos(vt, pt, false);
    *kind = pf->kind == 'a' && vf->small ? data_kind(g, l->from, l->from_pin, 0) : pf->kind;
    return true;
}

static int link_at(const GraphDoc *doc, struct nk_vec2 m) {
    for (int i = doc->graph->link_count - 1; i >= 0; i--) {
        struct nk_vec2 a, b, c[4];
        char kind;
        if (!link_ends(doc->graph, &doc->graph->links[i], &a, &b, &kind)) continue;
        link_curve(a, b, c);
        for (int s = 0; s <= 24; s++) {
            struct nk_vec2 p = bezier(c, (float)s / 24.0f);
            if (fabsf(p.x - m.x) < 6 && fabsf(p.y - m.y) < 6) return i;
        }
    }
    return -1;
}

// ---------- Drawing ----------

static float text_w(const struct nk_user_font *f, const char *s) { return f->width(f->userdata, f->height, s, (int)strlen(s)); }

static void text(struct nk_command_buffer *out, const struct nk_user_font *f, float x, float y, float w, const char *s,
                 struct nk_color col, bool right) {
    char clipped[96];
    snprintf(clipped, sizeof clipped, "%s", s);
    size_t n = strlen(clipped);
    while (n > 1 && text_w(f, clipped) > w) clipped[--n] = 0;
    float tw = text_w(f, clipped);
    nk_draw_text(out, nk_rect(right ? x + w - tw : x, y, tw + 2, f->height + 2), clipped, (int)strlen(clipped), f, nk_rgba(0, 0, 0, 0), col);
}

static void draw_grid(struct nk_command_buffer *out, struct nk_rect r, float ox, float oy) {
    nk_fill_rect(out, r, 0, nk_rgb(33, 34, 38));
    const float step = 40 * Z;
    struct nk_color minor = nk_rgb(41, 42, 47), major = nk_rgb(49, 50, 56);
    float x0 = r.x + fmodf(ox - r.x, step);
    if (x0 > r.x) x0 -= step;
    for (float x = x0; x < r.x + r.w; x += step) {
        bool big = fabsf(fmodf(x - ox, step * 5)) < 1;
        nk_stroke_line(out, x, r.y, x, r.y + r.h, 1, big ? major : minor);
    }
    float y0 = r.y + fmodf(oy - r.y, step);
    if (y0 > r.y) y0 -= step;
    for (float y = y0; y < r.y + r.h; y += step) {
        bool big = fabsf(fmodf(y - oy, step * 5)) < 1;
        nk_stroke_line(out, r.x, y, r.x + r.w, y, 1, big ? major : minor);
    }
}

static void draw_link(struct nk_command_buffer *out, struct nk_vec2 a, struct nk_vec2 b, struct nk_color col, float w) {
    struct nk_vec2 c[4];
    link_curve(a, b, c);
    nk_stroke_curve(out, c[0].x, c[0].y, c[1].x, c[1].y, c[2].x, c[2].y, c[3].x, c[3].y, w, col);
}

// The dot at a node's left edge, where a click sets or clears its breakpoint
static struct nk_rect break_dot(const NodeView *v) {
    float r = 5.5f * (Z < 0.6f ? 0.6f : Z);
    return nk_rect(v->r.x - r - 3, v->r.y + HEAD_H * Z / 2 - r, r * 2, r * 2);
}

static bool break_dot_at(struct nk_vec2 m, int *node) {
    for (int i = view_n - 1; i >= 0; i--) {
        if (views[i].small || views[i].comment) continue;
        struct nk_rect d = break_dot(&views[i]);
        if (NK_INBOX(m.x, m.y, d.x - 2, d.y - 2, d.w + 4, d.h + 4)) { *node = views[i].id; return true; }
    }
    return false;
}

static void draw_node(struct nk_command_buffer *out, const struct nk_user_font *f, const GraphDoc *doc, const NodeView *v) {
    const GraphNode *n = Graph_FindNode(doc->graph, v->id);
    const char *issue = GraphEdit_IssueAt(doc, v->id);
    bool sel = GraphEdit_IsSelected(doc, v->id), bad = doc->error_node == v->id || issue != NULL;
    const GraphBreak *brk = GraphEdit_Break();
    bool stopped = brk && brk->node == v->id && strcmp(brk->rel, doc->rel) == 0;
    bool labels = Z >= 0.6f, titled = Z >= 0.4f;
    float hh = HEAD_H * Z, pr = PIN_R * Z, row = PIN_ROW * Z;
    struct nk_rect r = v->r;
    float round = 5 * Z;
    nk_fill_rect(out, nk_rect(r.x + 3, r.y + 3, r.w, r.h), round, nk_rgba(0, 0, 0, 70));
    nk_fill_rect(out, r, round, nk_rgb(52, 54, 60));
    nk_fill_rect(out, nk_rect(r.x, r.y, r.w, hh), round, head_color(&v->def));
    nk_fill_rect(out, nk_rect(r.x, r.y + hh - round, r.w, round), 0, head_color(&v->def));
    float glow = ran_glow(v->id);
    if (glow > 0) nk_stroke_rect(out, nk_rect(r.x - 3, r.y - 3, r.w + 6, r.h + 6), 7, 3.0f, nk_rgba(110, 230, 140, (nk_byte)(255 * glow)));
    if (stopped) nk_stroke_rect(out, nk_rect(r.x - 4, r.y - 4, r.w + 8, r.h + 8), 8, 3.0f, nk_rgb(250, 140, 40));
    nk_stroke_rect(out, r, round, sel || bad ? 2.0f : 1.0f, bad ? nk_rgb(235, 80, 70) : sel ? nk_rgb(250, 200, 80) : nk_rgb(25, 26, 29));
    struct nk_rect dot = break_dot(v);
    if (GraphEdit_HasBreakpoint(doc, v->id)) nk_fill_circle(out, dot, nk_rgb(225, 55, 55));
    else if (sel && doc->graph->kind == GRAPH_SCRIPT) nk_stroke_circle(out, dot, 1.0f, nk_rgb(150, 70, 70));
    if (titled) text(out, f, r.x + 8 * Z, r.y + (hh - f->height) / 2, r.w - (issue ? 34 : 16) * Z, v->def.title, nk_rgb(245, 245, 245), false);
    if (issue) {                                                        // a badge: hover the node to read why
        float br = 8 * Z;
        nk_fill_circle(out, nk_rect(r.x + r.w - 2 * br - 6 * Z, r.y + hh / 2 - br, br * 2, br * 2), nk_rgb(235, 80, 70));
        if (titled) text(out, f, r.x + r.w - br - 6 * Z - text_w(f, "!") / 2, r.y + (hh - f->height) / 2, 12, "!", nk_rgb(255, 255, 255), false);
    }
    if (!labels) {                                                       // zoomed out: the pins as dots, no text
        for (int i = 0; i < v->def.pin_count; i++) {
            const GraphPin *p = &v->def.pins[i];
            struct nk_vec2 c = pin_pos(v, p, p->output);
            nk_fill_circle(out, nk_rect(c.x - pr, c.y - pr, pr * 2, pr * 2), pin_color(p->kind));
        }
        return;
    }
    float half = r.w / 2;
    for (int i = 0; i < v->in_n; i++) {
        const GraphPin *p = &v->def.pins[v->in_pin[i]];
        struct nk_vec2 c = pin_pos(v, p, false);
        bool linked = Graph_LinkInto(doc->graph, v->id, p->name) >= 0;
        struct nk_color col = pin_color(p->kind);
        if (p->kind == '>') {                                          // a flow pin: a small arrow
            nk_fill_triangle(out, c.x - 5 * Z, c.y - 6 * Z, c.x - 5 * Z, c.y + 6 * Z, c.x + 6 * Z, c.y, linked ? col : nk_rgb(120, 120, 120));
        } else {
            nk_fill_circle(out, nk_rect(c.x - pr, c.y - pr, pr * 2, pr * 2), linked ? col : nk_rgb(52, 54, 60));
            nk_stroke_circle(out, nk_rect(c.x - pr, c.y - pr, pr * 2, pr * 2), 1.5f, col);
        }
        bool flow_only = p->kind == '>';
        const char *label = (flow_only || p->kind == 't') && strcmp(p->name, "in") == 0 ? "" : p->name;
        text(out, f, c.x + 12 * Z, c.y - f->height / 2, half - 14 * Z, label, nk_rgb(205, 205, 205), false);
        const char *typed = n && !linked && p->kind != '>' && p->kind != 't' ? Graph_Prop(n, p->name) : "";
        float lw = text_w(f, label);
        if (stopped) {                                                 // what the input held when it ran
            for (int k = 0; k < brk->count; k++)
                if (!brk->is_var[k] && strcmp(brk->name[k], p->name) == 0) {
                    text(out, f, c.x + 22 * Z + lw, c.y - f->height / 2, half - 26 * Z - lw, brk->value[k], nk_rgb(250, 170, 70), false);
                    typed = "";
                }
        }
        if (!typed[0] && !linked && doc->graph->kind == GRAPH_SHADER)      // what it is when left alone
            text(out, f, c.x + 18 * Z + lw, c.y - f->height / 2, half - 22 * Z - lw, p->fallback, nk_rgb(120, 125, 135), false);
        if (typed[0]) text(out, f, c.x + 18 * Z + lw, c.y - f->height / 2, half - 22 * Z - lw, typed, nk_rgb(150, 190, 235), false);
    }
    for (int i = 0; i < v->out_n; i++) {
        const GraphPin *p = &v->def.pins[v->out_pin[i]];
        struct nk_vec2 c = pin_pos(v, p, true);
        bool linked = false;
        for (int k = 0; k < doc->graph->link_count && !linked; k++)
            linked = doc->graph->links[k].from == v->id && strcmp(doc->graph->links[k].from_pin, p->name) == 0;
        struct nk_color col = pin_color(p->kind);
        if (p->kind == '>') nk_fill_triangle(out, c.x - 6 * Z, c.y - 6 * Z, c.x - 6 * Z, c.y + 6 * Z, c.x + 5 * Z, c.y, linked ? col : nk_rgb(120, 120, 120));
        else {
            nk_fill_circle(out, nk_rect(c.x - pr, c.y - pr, pr * 2, pr * 2), linked ? col : nk_rgb(52, 54, 60));
            nk_stroke_circle(out, nk_rect(c.x - pr, c.y - pr, pr * 2, pr * 2), 1.5f, col);
        }
        const char *label = p->kind == '>' && strcmp(p->name, "then") == 0 ? "" : strcmp(p->name, "out") == 0 && p->kind == 't' ? "" : p->name;
        text(out, f, c.x - half, c.y - f->height / 2, half - 14 * Z, label, nk_rgb(205, 205, 205), true);
        if (stopped) {                                                 // an event's own values (dt, other)
            for (int k = 0; k < brk->count; k++)
                if (!brk->is_var[k] && strcmp(brk->name[k], p->name) == 0 && p->kind != '>')
                    text(out, f, c.x - half, c.y - f->height / 2, half - 16 * Z - text_w(f, label), brk->value[k], nk_rgb(250, 170, 70), true);
        }
    }
    // properties, one line each, under the pins
    float y = r.y + hh + (float)(v->in_n > v->out_n ? v->in_n : v->out_n) * row + 2 * Z;
    for (int p = 0; p < v->def.prop_count && n; p++) {
        const char *val = Graph_Prop(n, v->def.props[p].key);
        if (!val[0] || (doc->graph->kind == GRAPH_ANIM && strcmp(v->def.props[p].key, "name") == 0)) continue;
        char line[120];
        snprintf(line, sizeof line, "%s: %s", v->def.props[p].key, val);
        text(out, f, r.x + 8 * Z, y, r.w - 16 * Z, line, nk_rgb(150, 190, 235), false);
        y += PROP_ROW * Z;
    }
}

// A reroute point: a dot on a wire
static void draw_reroute(struct nk_command_buffer *out, const GraphDoc *doc, const NodeView *v) {
    const GraphNode *n = Graph_FindNode(doc->graph, v->id);
    bool flow = n && strcmp(n->type, "reroute.flow") == 0;
    char kind = flow ? '>' : data_kind(doc->graph, v->id, "out", 0);
    float r = 7 * Z;
    struct nk_vec2 c = nk_vec2(v->r.x + v->r.w / 2, v->r.y + v->r.h / 2);
    bool sel = GraphEdit_IsSelected(doc, v->id);
    nk_fill_circle(out, nk_rect(c.x - r, c.y - r, r * 2, r * 2), pin_color(kind));
    nk_stroke_circle(out, nk_rect(c.x - r, c.y - r, r * 2, r * 2), sel ? 2.5f : 1.5f, sel ? nk_rgb(250, 200, 80) : nk_rgb(25, 26, 29));
    float glow = ran_glow(v->id);
    if (glow > 0) nk_stroke_circle(out, nk_rect(c.x - r - 3, c.y - r - 3, r * 2 + 6, r * 2 + 6), 3.0f, nk_rgba(110, 230, 140, (nk_byte)(255 * glow)));
}

// A comment box: a tinted area with a title bar, behind the nodes it holds
static void draw_comment(struct nk_command_buffer *out, const struct nk_user_font *f, const GraphDoc *doc, const NodeView *v) {
    const GraphNode *n = Graph_FindNode(doc->graph, v->id);
    bool sel = GraphEdit_IsSelected(doc, v->id);
    struct nk_rect r = v->r;
    float hh = HEAD_H * Z;
    nk_fill_rect(out, r, 4 * Z, nk_rgba(230, 190, 90, 26));
    nk_fill_rect(out, nk_rect(r.x, r.y, r.w, hh), 4 * Z, nk_rgba(230, 190, 90, 120));
    nk_stroke_rect(out, r, 4 * Z, sel ? 2.0f : 1.0f, sel ? nk_rgb(250, 200, 80) : nk_rgba(230, 190, 90, 150));
    if (Z >= 0.4f && n) text(out, f, r.x + 8 * Z, r.y + (hh - f->height) / 2, r.w - 16 * Z, Graph_Prop(n, "text"), nk_rgb(250, 240, 210), false);
    nk_fill_triangle(out, r.x + r.w - 3, r.y + r.h - 16, r.x + r.w - 3, r.y + r.h - 3, r.x + r.w - 16, r.y + r.h - 3, nk_rgba(230, 190, 90, 200));
}

// ---------- The add menu ----------

// The first pin of d that the pending wire can join: (an input for a wire from an output ...)
static const GraphPin *pending_pin(const GraphNodeDef *d) {
    for (int i = 0; i < d->pin_count; i++) {
        const GraphPin *p = &d->pins[i];
        if (p->output == pending.output) continue;
        if (pending.output ? Graph_PinsFit(pending.kind, p->kind) : Graph_PinsFit(p->kind, pending.kind)) return p;
    }
    return NULL;
}

static bool matches(const GraphNodeDef *d, const char *query) {
    if (!query[0]) return true;
    char hay[160];
    snprintf(hay, sizeof hay, "%s %s %s", d->title, d->category, d->type);
    for (char *p = hay; *p; p++) if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + 32);
    char q[48];
    snprintf(q, sizeof q, "%s", query);
    for (char *p = q; *p; p++) if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + 32);
    return strstr(hay, q) != NULL;
}

// Links a node just made to the pin a drag started from, when they fit
static void add_user_node(GraphDoc *doc, const GraphUserDef *u, struct nk_vec2 at) {
    int id = Graph_AddNode(doc->graph, u->type, at.x, at.y);
    if (id < 0) return;
    Graph_SetProp(Graph_FindNode(doc->graph, id), u->prop, u->name);
    if (pending.active) {
        GraphNodeDef d;
        const GraphPin *p = Graph_NodeDef(doc->graph, Graph_FindNode(doc->graph, id), &d) ? pending_pin(&d) : NULL;
        if (p && pending.output) Graph_Connect(doc->graph, pending.node, pending.pin, id, p->name);
        else if (p) Graph_Connect(doc->graph, id, p->name, pending.node, pending.pin);
        pending.active = false;
    }
    GraphEdit_Select(doc, id, false);
    GraphEdit_Commit(doc, false);
}

static void add_node(GraphDoc *doc, const char *type, const char *name, struct nk_vec2 at) {
    int id = Graph_AddNode(doc->graph, type, at.x, at.y);
    if (id < 0) return;
    if (name && name[0]) Graph_SetProp(Graph_FindNode(doc->graph, id), "name", name);
    if (pending.active) {
        GraphNodeDef d;
        const GraphPin *p = Graph_NodeDef(doc->graph, Graph_FindNode(doc->graph, id), &d) ? pending_pin(&d) : NULL;
        if (p && pending.output) Graph_Connect(doc->graph, pending.node, pending.pin, id, p->name);
        else if (p) Graph_Connect(doc->graph, id, p->name, pending.node, pending.pin);
        pending.active = false;
    }
    GraphEdit_Select(doc, id, false);
    GraphEdit_Commit(doc, false);
}

// Does a node of this type (from the add menu) have a pin the pending wire can join?
static bool fits_pending(const Graph *g, const GraphNodeDef *d) {
    (void)g;
    return !pending.active || pending_pin(d) != NULL;
}

static void add_menu(struct nk_context *ctx, GraphDoc *doc, bool fresh) {
    nk_layout_row_dynamic(ctx, 24, 1);
    if (fresh) nk_edit_focus(ctx, NK_EDIT_FIELD);
    int len = (int)strlen(search);
    nk_edit_string(ctx, NK_EDIT_FIELD, search, &len, (int)sizeof search - 1, nk_filter_default);
    search[len] = 0;
    char last_cat[24] = "";
    int shown = 0;
    Graph *g = doc->graph;
    if (pending.active) nk_label_colored(ctx, "Nodes that fit this pin", NK_TEXT_LEFT, nk_rgb(150, 190, 235));
    else if (!search[0] && g->kind == GRAPH_SCRIPT) {
        const char *clip = GetClipboardText();
        if (clip && clip[0] == '{' && nk_contextual_item_label(ctx, "Paste (Ctrl+V)", NK_TEXT_LEFT)) { GraphEdit_Paste(doc, menu_at.x, menu_at.y); nk_contextual_close(ctx); }
    }
    if (g->kind == GRAPH_SCRIPT) {                                       // what this graph defines: its functions, macros and events
        GraphUserDef u;
        for (int i = 0; Graph_UserDefAt(g, i, &u); i++) {
            GraphNodeDef d = { 0 };
            GraphNode tmp = { 0 };
            snprintf(tmp.type, sizeof tmp.type, "%s", u.type);
            Graph_SetProp(&tmp, u.prop, u.name);
            if (!Graph_NodeDef(g, &tmp, &d) || !fits_pending(g, &d)) continue;
            snprintf(d.title, sizeof d.title, "%s", u.title);
            snprintf(d.category, sizeof d.category, "This graph");
            if (!matches(&d, search)) continue;
            if (strcmp(last_cat, "This graph") != 0) { nk_label_colored(ctx, "This graph", NK_TEXT_LEFT, nk_rgb(240, 180, 90)); snprintf(last_cat, sizeof last_cat, "This graph"); }
            shown++;
            if (nk_contextual_item_label(ctx, u.title, NK_TEXT_LEFT)) { add_user_node(doc, &u, menu_at); nk_contextual_close(ctx); }
        }
        GraphNodeDef vget, vset;
        Graph_FindDef(GRAPH_SCRIPT, "var.get", &vget);
        Graph_FindDef(GRAPH_SCRIPT, "var.set", &vset);
        for (int i = 0; i < g->var_count; i++) {                         // the graph's own variables
            for (int w = 0; w < 2; w++) {
                char label[96];
                snprintf(label, sizeof label, "%s %s", w ? "Set" : "Get", g->vars[i].name);
                GraphNodeDef d = w ? vset : vget;
                if (!fits_pending(g, &d)) continue;
                snprintf(d.title, sizeof d.title, "%.40s", label);
                snprintf(d.category, sizeof d.category, "Variables");
                snprintf(d.type, sizeof d.type, "var");
                if (!matches(&d, search)) continue;
                if (strcmp(last_cat, "My variables") != 0) { nk_label_colored(ctx, "My variables", NK_TEXT_LEFT, nk_rgb(240, 180, 90)); snprintf(last_cat, sizeof last_cat, "My variables"); }
                shown++;
                if (nk_contextual_item_label(ctx, label, NK_TEXT_LEFT)) { add_node(doc, w ? "var.set" : "var.get", g->vars[i].name, menu_at); nk_contextual_close(ctx); }
            }
        }
    }
    for (int i = 0; i < Graph_DefCount(g->kind); i++) {
        GraphNodeDef d;
        if (!Graph_DefAt(g->kind, i, &d) || d.per_graph || !matches(&d, search) || !fits_pending(g, &d)) continue;
        if (strcmp(d.category, last_cat) != 0) {
            nk_label_colored(ctx, d.category, NK_TEXT_LEFT, nk_rgb(240, 180, 90));
            snprintf(last_cat, sizeof last_cat, "%s", d.category);
        }
        shown++;
        if (nk_contextual_item_label(ctx, d.title, NK_TEXT_LEFT)) { add_node(doc, d.type, NULL, menu_at); nk_contextual_close(ctx); }
    }
    if (!shown) nk_label_colored(ctx, "No node matches", NK_TEXT_LEFT, nk_rgb(150, 150, 150));
}

// Right-click on a wire
static void link_menu(struct nk_context *ctx, GraphDoc *doc) {
    Graph *g = doc->graph;
    nk_layout_row_dynamic(ctx, 24, 1);
    if (menu_link < 0 || menu_link >= g->link_count) return;
    if (g->kind == GRAPH_SCRIPT && nk_contextual_item_label(ctx, "Add a reroute point", NK_TEXT_LEFT)) {
        GraphLink l = g->links[menu_link];
        GraphNode *from = Graph_FindNode(g, l.from);
        GraphNodeDef d;
        bool flow = from && Graph_NodeDef(g, from, &d) && Graph_DefPin(&d, l.from_pin) && Graph_DefPin(&d, l.from_pin)->kind == '>';
        Graph_Disconnect(g, menu_link);
        int id = Graph_AddNode(g, flow ? "reroute.flow" : "reroute", menu_at.x - 15, menu_at.y - 11);
        if (id > 0) {
            Graph_Connect(g, l.from, l.from_pin, id, flow ? "in" : "in");
            Graph_Connect(g, id, flow ? "then" : "out", l.to, l.to_pin);
            GraphEdit_Select(doc, id, false);
        }
        GraphEdit_Commit(doc, false);
        nk_contextual_close(ctx);
    }
    if (nk_contextual_item_label(ctx, "Delete wire", NK_TEXT_LEFT)) {
        Graph_Disconnect(g, menu_link);
        doc->selected_link = -1;
        GraphEdit_Commit(doc, false);
        nk_contextual_close(ctx);
    }
}

static void node_menu(struct nk_context *ctx, GraphDoc *doc) {
    nk_layout_row_dynamic(ctx, 24, 1);
    if (nk_contextual_item_label(ctx, "Delete node", NK_TEXT_LEFT)) {
        if (!GraphEdit_IsSelected(doc, menu_node)) GraphEdit_Select(doc, menu_node, false);
        GraphEdit_DeleteSelected(doc);
        nk_contextual_close(ctx);
    }
    if (doc->graph->kind == GRAPH_SCRIPT) {
        GraphDoc *cur = doc;
        bool has = GraphEdit_HasBreakpoint(cur, menu_node);
        if (nk_contextual_item_label(ctx, has ? "Clear breakpoint (F9)" : "Set breakpoint (F9)", NK_TEXT_LEFT)) {
            GraphEdit_ToggleBreakpoint(cur, menu_node);
            nk_contextual_close(ctx);
        }
    }
    if (nk_contextual_item_label(ctx, "Disconnect all", NK_TEXT_LEFT)) {
        for (int i = doc->graph->link_count - 1; i >= 0; i--)
            if (doc->graph->links[i].from == menu_node || doc->graph->links[i].to == menu_node) Graph_Disconnect(doc->graph, i);
        GraphEdit_Commit(doc, false);
        nk_contextual_close(ctx);
    }
    if (doc->graph->kind == GRAPH_SCRIPT) {
        if (nk_contextual_item_label(ctx, "Copy (Ctrl+C)", NK_TEXT_LEFT)) { GraphEdit_Copy(doc, false); nk_contextual_close(ctx); }
        if (nk_contextual_item_label(ctx, "Cut (Ctrl+X)", NK_TEXT_LEFT)) { GraphEdit_Copy(doc, true); nk_contextual_close(ctx); }
        if (doc->selected_count > 0 && nk_contextual_item_label(ctx, "Comment around the selection", NK_TEXT_LEFT)) {
            float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
            for (int i = 0; i < doc->selected_count; i++) {
                const NodeView *v = view_of(doc->selected[i]);
                const GraphNode *n = Graph_FindNode(doc->graph, doc->selected[i]);
                if (!v || !n) continue;
                if (n->x < x0) x0 = n->x;
                if (n->y < y0) y0 = n->y;
                if (n->x + v->r.w / Z > x1) x1 = n->x + v->r.w / Z;
                if (n->y + v->r.h / Z > y1) y1 = n->y + v->r.h / Z;
            }
            if (x0 < 1e8f) {
                int id = Graph_AddNode(doc->graph, "comment", x0 - 16, y0 - HEAD_H - 16);
                char w[16], h[16];
                snprintf(w, sizeof w, "%d", (int)(x1 - x0 + 32));
                snprintf(h, sizeof h, "%d", (int)(y1 - y0 + HEAD_H + 32));
                Graph_SetProp(Graph_FindNode(doc->graph, id), "w", w);
                Graph_SetProp(Graph_FindNode(doc->graph, id), "h", h);
                GraphEdit_Select(doc, id, false);
                GraphEdit_Commit(doc, false);
            }
            nk_contextual_close(ctx);
        }
    }
    if (nk_contextual_item_label(ctx, "Duplicate node", NK_TEXT_LEFT)) {
        GraphNode *n = Graph_FindNode(doc->graph, menu_node);
        if (n) {
            int id = Graph_AddNode(doc->graph, n->type, n->x + 30, n->y + 30);
            GraphNode *copy = Graph_FindNode(doc->graph, id);
            n = Graph_FindNode(doc->graph, menu_node);
            if (copy && n) for (int i = 0; i < n->prop_count; i++) Graph_SetProp(copy, n->props[i].key, n->props[i].value);
            GraphEdit_Select(doc, id, false);
            GraphEdit_Commit(doc, false);
        }
        nk_contextual_close(ctx);
    }
}

// ---------- What ran ----------

// While the game plays, compiled scripts count each flow node's runs (graph.h Graph_SetTrace):
// a node whose count moved glows for a moment
static void trace_update(const GraphDoc *doc) {
    if (strcmp(trace_doc, doc->rel) != 0) {
        snprintf(trace_doc, sizeof trace_doc, "%s", doc->rel);
        memset(trace_seen, 0, sizeof trace_seen);
        memset(trace_ran, 0, sizeof trace_ran);
    }
    struct ScriptVM *vm = Play_IsPlaying() ? Play_Scripts() : NULL;
    if (!vm || doc->graph->kind != GRAPH_SCRIPT) return;
    lua_State *L = ScriptVM_Lua(vm);
    int top = lua_gettop(L);
    if (lua_getglobal(L, "GraphHits") == LUA_TTABLE && lua_getfield(L, -1, Project_Path(&ed.project, doc->rel)) == LUA_TTABLE) {
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            lua_Integer id = lua_tointeger(L, -2), n = lua_tointeger(L, -1);
            if (id > 0 && id < TRACE_IDS && trace_seen[id] != (int)n) { trace_seen[id] = (int)n; trace_ran[id] = GetTime(); }
            lua_pop(L, 1);
        }
    }
    lua_settop(L, top);
}

// 0..1: how recently the node ran
static float ran_glow(int id) {
    if (id <= 0 || id >= TRACE_IDS || trace_ran[id] == 0) return 0;
    double age = GetTime() - trace_ran[id];
    return age < 0.7 ? (float)(1.0 - age / 0.7) : 0.0f;
}

// ---------- The canvas ----------

static void canvas(struct nk_context *ctx, GraphDoc *doc, struct nk_rect area) {
    struct nk_command_buffer *out = nk_window_get_canvas(ctx);
    const struct nk_user_font *font = ctx->style.font;
    Graph *g = doc->graph;
    struct nk_input *in = &ctx->input;
    struct nk_vec2 m = in->mouse.pos;
    bool over = nk_input_is_mouse_hovering_rect(in, area) && nk_window_is_hovered(ctx) && !menu_was_open;
    if (doc->zoom < ZOOM_MIN || doc->zoom > ZOOM_MAX) doc->zoom = 1.0f;

    // zoom: ctrl+wheel about the mouse, the buttons about the middle, Fit shows everything
    {
        float want = doc->zoom;
        struct nk_vec2 about = nk_vec2(area.x + area.w / 2, area.y + area.h / 2);
        bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
        if (over && ctrl && in->mouse.scroll_delta.y != 0) {
            want = doc->zoom * powf(1.12f, in->mouse.scroll_delta.y);
            about = m;
            in->mouse.scroll_delta = nk_vec2(0, 0);
        }
        if (zoom_step == 99.0f && g->node_count) {
            float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
            for (int i = 0; i < g->node_count; i++) {
                if (g->nodes[i].x < x0) x0 = g->nodes[i].x;
                if (g->nodes[i].y < y0) y0 = g->nodes[i].y;
                if (g->nodes[i].x + NODE_W > x1) x1 = g->nodes[i].x + NODE_W;
                if (g->nodes[i].y + 120 > y1) y1 = g->nodes[i].y + 120;
            }
            float fit = fminf((area.w - 80) / (x1 - x0), (area.h - 80) / (y1 - y0));
            doc->zoom = fit < ZOOM_MIN ? ZOOM_MIN : fit > 1.0f ? 1.0f : fit;
            doc->pan_x = (area.w - (x1 - x0) * doc->zoom) / 2 - x0 * doc->zoom;
            doc->pan_y = (area.h - (y1 - y0) * doc->zoom) / 2 - y0 * doc->zoom;
            want = doc->zoom;
        } else if (zoom_step > 0 && zoom_step != 99.0f) want = doc->zoom * zoom_step;
        zoom_step = 0;
        if (want != doc->zoom) {
            want = want < ZOOM_MIN ? ZOOM_MIN : want > ZOOM_MAX ? ZOOM_MAX : want;
            float gx = (about.x - area.x - doc->pan_x) / doc->zoom, gy = (about.y - area.y - doc->pan_y) / doc->zoom;
            doc->pan_x = about.x - area.x - gx * want;       // the point under 'about' stays put
            doc->pan_y = about.y - area.y - gy * want;
            doc->zoom = want;
        }
    }
    Z = doc->zoom;
    float ox = area.x + doc->pan_x, oy = area.y + doc->pan_y;

    layout_nodes(doc, ox, oy);
    trace_update(doc);
    last_commit_field = last_commit_field && !nk_input_is_mouse_down(&ctx->input, NK_BUTTON_LEFT) ? last_commit_field : 0;

    // --- input ---
    const struct nk_mouse_button *left = &in->mouse.buttons[NK_BUTTON_LEFT];     // (nk_input_mouse_clicked means released)
    bool pressed = over && left->clicked && left->down && NK_INBOX(left->clicked_pos.x, left->clicked_pos.y, area.x, area.y, area.w, area.h);
    bool down = nk_input_is_mouse_down(in, NK_BUTTON_LEFT);
    bool released = nk_input_is_mouse_released(in, NK_BUTTON_LEFT);
    bool shift = nk_input_is_key_down(in, NK_KEY_SHIFT);
    if (pressed) press_pos = m;
    if (pressed) {
        PinHit hit;
        int node;
        drag_moved = false;
        if (pin_at(m, &hit)) {
            drag = DRAG_LINK;
            link_from.node = hit.node;
            snprintf(link_from.pin, sizeof link_from.pin, "%s", hit.pin->name);
            link_from.output = hit.output;
            if (!hit.output) {                               // dragging an input off: take its link out to move it
                int li = Graph_LinkInto(g, hit.node, hit.pin->name);
                if (li >= 0 && hit.pin->kind != 't' && hit.pin->kind != '>') {
                    link_from.node = g->links[li].from;
                    snprintf(link_from.pin, sizeof link_from.pin, "%s", g->links[li].from_pin);
                    link_from.output = true;
                    Graph_Disconnect(g, li);
                    drag_moved = true;
                }
            }
        } else if (g->kind == GRAPH_SCRIPT && (node = resize_handle_at(m)) != 0) {
            GraphEdit_Select(doc, node, false);
            resize_id = node;
            drag = DRAG_RESIZE;
        } else if (g->kind == GRAPH_SCRIPT && break_dot_at(m, &node)) {
            GraphEdit_ToggleBreakpoint(doc, node);
            drag = DRAG_NONE;
        } else if ((node = node_at(m)) != 0) {
            if (shift) GraphEdit_Select(doc, node, true);
            else if (!GraphEdit_IsSelected(doc, node)) GraphEdit_Select(doc, node, false);
            drag = DRAG_NODES;
            carry_n = 0;
            const NodeView *cv = view_of(node);
            if (cv && cv->comment) {                        // a comment box takes what it holds along
                for (int i = 0; i < view_n && carry_n < 256; i++) {
                    const NodeView *o = &views[i];
                    float cx = o->r.x + o->r.w / 2, cy = o->r.y + o->r.h / 2;
                    if (o->id != node && NK_INBOX(cx, cy, cv->r.x, cv->r.y, cv->r.w, cv->r.h) && !GraphEdit_IsSelected(doc, o->id)) carry[carry_n++] = o->id;
                }
            }
        } else {
            int li = link_at(doc, m);
            if (li >= 0) { GraphEdit_Select(doc, 0, false); doc->selected_link = li; drag = DRAG_NONE; }
            else {
                if (!shift) GraphEdit_Select(doc, 0, false);
                drag = shift ? DRAG_BOX : DRAG_PAN;
                box_from = m;
            }
        }
    }
    if (drag != DRAG_NONE && down) {
        struct nk_vec2 d = nk_vec2(m.x - last_m.x, m.y - last_m.y);
        if (d.x != 0 || d.y != 0) {
            if (drag == DRAG_PAN) { doc->pan_x += d.x; doc->pan_y += d.y; }
            else if (drag == DRAG_NODES) {
                for (int i = 0; i < doc->selected_count; i++) {
                    GraphNode *n = Graph_FindNode(g, doc->selected[i]);
                    if (n) { n->x += d.x / Z; n->y += d.y / Z; }
                }
                for (int i = 0; i < carry_n; i++) {
                    GraphNode *n = Graph_FindNode(g, carry[i]);
                    if (n) { n->x += d.x / Z; n->y += d.y / Z; }
                }
                drag_moved = true;
            } else if (drag == DRAG_RESIZE) {
                GraphNode *n = Graph_FindNode(g, resize_id);
                if (n) {
                    char buf[16];
                    float w = (float)atof(Graph_Prop(n, "w")) + d.x / Z, h = (float)atof(Graph_Prop(n, "h")) + d.y / Z;
                    snprintf(buf, sizeof buf, "%d", (int)(w < 80 ? 80 : w));
                    Graph_SetProp(n, "w", buf);
                    snprintf(buf, sizeof buf, "%d", (int)(h < 50 ? 50 : h));
                    Graph_SetProp(n, "h", buf);
                    drag_moved = true;
                }
            }
        }
    }
    if (drag != DRAG_NONE && released) {
        if ((drag == DRAG_NODES || drag == DRAG_RESIZE) && drag_moved) GraphEdit_Commit(doc, false);
        else if (drag == DRAG_LINK) {
            PinHit hit;
            bool linked = false;
            if (!pin_at(m, &hit) && g->kind == GRAPH_SCRIPT && !node_at(m) && over && (fabsf(m.x - press_pos.x) > 6 || fabsf(m.y - press_pos.y) > 6)) {
                // dropped on empty space: the add menu, with only the nodes that fit, and the wire joined to the new one
                const NodeView *fv = view_of(link_from.node);
                const GraphPin *fp = fv ? Graph_DefPin(&fv->def, link_from.pin) : NULL;
                if (fp) {
                    pending.active = true;
                    pending.node = link_from.node;
                    snprintf(pending.pin, sizeof pending.pin, "%s", link_from.pin);
                    pending.output = link_from.output;
                    pending.kind = fp->kind == 'a' && fv->small ? data_kind(g, link_from.node, link_from.pin, 0) : fp->kind;
                    in->mouse.buttons[NK_BUTTON_RIGHT].down = nk_false;         // the menu opens as if it were right-clicked here
                    in->mouse.buttons[NK_BUTTON_RIGHT].clicked = 1;
                    in->mouse.buttons[NK_BUTTON_RIGHT].clicked_pos = m;
                }
            }
            if (pin_at(m, &hit) && hit.output != link_from.output) {
                if (link_from.output) linked = Graph_Connect(g, link_from.node, link_from.pin, hit.node, hit.pin->name);
                else linked = Graph_Connect(g, hit.node, hit.pin->name, link_from.node, link_from.pin);
                if (!linked) Log_Warning("Graph: those pins do not fit (flow goes to flow, data to data)");
            }
            if (linked || drag_moved) GraphEdit_Commit(doc, false);
        } else if (drag == DRAG_BOX) {
            struct nk_rect b = nk_rect(box_from.x < m.x ? box_from.x : m.x, box_from.y < m.y ? box_from.y : m.y, fabsf(m.x - box_from.x), fabsf(m.y - box_from.y));
            for (int i = 0; i < view_n; i++)
                if (views[i].r.x < b.x + b.w && views[i].r.x + views[i].r.w > b.x && views[i].r.y < b.y + b.h && views[i].r.y + views[i].r.h > b.y)
                    GraphEdit_Select(doc, views[i].id, true);
        }
        drag = DRAG_NONE;
    }
    if (drag != DRAG_NONE && !down && !released) drag = DRAG_NONE;
    if (over && !NkShell_TextEditing() && IsKeyPressed(KEY_F9) && g->kind == GRAPH_SCRIPT && doc->selected_count) {      // breakpoints on the selected nodes
        bool all_set = true;
        for (int i = 0; i < doc->selected_count; i++) all_set &= GraphEdit_HasBreakpoint(doc, doc->selected[i]);
        for (int i = 0; i < doc->selected_count; i++)
            if (GraphEdit_HasBreakpoint(doc, doc->selected[i]) == all_set) GraphEdit_ToggleBreakpoint(doc, doc->selected[i]);
    }
    if (over && !NkShell_TextEditing() && g->kind == GRAPH_SCRIPT && (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL))) {
        struct nk_vec2 here = nk_vec2((m.x - ox) / Z, (m.y - oy) / Z);
        if (IsKeyPressed(KEY_C)) GraphEdit_Copy(doc, false);
        else if (IsKeyPressed(KEY_X)) GraphEdit_Copy(doc, true);
        else if (IsKeyPressed(KEY_V)) GraphEdit_Paste(doc, here.x, here.y);
        else if (IsKeyPressed(KEY_D) && doc->selected_count) {            // duplicate: copy and paste a little to the side
            char *json = Graph_CopyNodes(g, doc->selected, doc->selected_count);
            if (json) {
                int ids[GRAPH_SELECT_MAX];
                int n = Graph_PasteNodes(g, json, 30, 30, ids, GRAPH_SELECT_MAX);
                doc->selected_count = 0;
                for (int i = 0; i < n; i++) GraphEdit_Select(doc, ids[i], true);
                if (n) GraphEdit_Commit(doc, false);
                free(json);
            }
        } else if (IsKeyPressed(KEY_A)) {
            doc->selected_count = 0;
            for (int i = 0; i < g->node_count; i++) GraphEdit_Select(doc, g->nodes[i].id, true);
        }
    }
    if (over && (in->mouse.scroll_delta.y != 0 || in->mouse.scroll_delta.x != 0)) {       // the wheel pans
        doc->pan_y += in->mouse.scroll_delta.y * 30;
        doc->pan_x += in->mouse.scroll_delta.x * 30;
    }
    bool typing = NkShell_TextEditing();
    if (over && !typing && (nk_input_is_key_pressed(in, NK_KEY_DEL) || nk_input_is_key_pressed(in, NK_KEY_BACKSPACE))
        && (doc->selected_count || doc->selected_link >= 0)) GraphEdit_DeleteSelected(doc);
    if (over && nk_input_mouse_clicked(in, NK_BUTTON_RIGHT, area)) {
        menu_node = node_at(m);
        menu_link = menu_node ? -1 : link_at(doc, m);
        if (menu_node || menu_link >= 0) pending.active = false;
        menu_at = nk_vec2((m.x - ox) / Z, (m.y - oy) / Z);
        menu_y = m.y;
        if (menu_node && !GraphEdit_IsSelected(doc, menu_node)) GraphEdit_Select(doc, menu_node, false);
        search[0] = 0;
    }

    last_m = m;

    // --- drawing ---
    struct nk_rect old_clip = out->clip;
    nk_push_scissor(out, area);
    draw_grid(out, area, ox, oy);
    for (int i = 0; i < view_n; i++) if (views[i].comment) draw_comment(out, font, doc, &views[i]);
    for (int i = 0; i < g->link_count; i++) {
        struct nk_vec2 a, b;
        char kind;
        if (!link_ends(g, &g->links[i], &a, &b, &kind)) continue;
        bool sel = doc->selected_link == i;
        draw_link(out, a, b, sel ? nk_rgb(250, 200, 80) : pin_color(kind), sel ? 3.0f : 2.0f);
        if (g->kind == GRAPH_ANIM) {                                      // a transition shows its condition
            const char *when = Graph_LinkProp(&g->links[i], "when");
            struct nk_vec2 c[4];
            link_curve(a, b, c);
            struct nk_vec2 mid = bezier(c, 0.5f);
            if (when[0]) text(out, font, mid.x - 50, mid.y - font->height - 4, 100, when, nk_rgb(240, 200, 140), false);
        }
    }
    for (int i = 0; i < view_n; i++) {
        if (views[i].comment) continue;
        if (views[i].small) draw_reroute(out, doc, &views[i]);
        else draw_node(out, font, doc, &views[i]);
    }
    if (drag == DRAG_LINK) {
        const NodeView *v = view_of(link_from.node);
        const GraphPin *p = v ? Graph_DefPin(&v->def, link_from.pin) : NULL;
        if (p) {
            struct nk_vec2 a = pin_pos(v, p, link_from.output);
            if (link_from.output) draw_link(out, a, m, pin_color(p->kind), 2.0f);
            else draw_link(out, m, a, pin_color(p->kind), 2.0f);
        }
    }
    if (drag == DRAG_BOX) {
        struct nk_rect b = nk_rect(box_from.x < m.x ? box_from.x : m.x, box_from.y < m.y ? box_from.y : m.y, fabsf(m.x - box_from.x), fabsf(m.y - box_from.y));
        nk_fill_rect(out, b, 0, nk_rgba(250, 200, 80, 30));
        nk_stroke_rect(out, b, 0, 1, nk_rgb(250, 200, 80));
    }
    nk_push_scissor(out, old_clip);

    // --- right-click menus ---
    struct nk_rect win = nk_window_get_bounds(ctx);          // a menu cannot leave its panel: it scrolls instead
    float room = win.y + win.h - menu_y - 6, want = menu_node ? 250.0f : menu_link >= 0 ? 80.0f : 380.0f;
    if (room < 80) room = 80;
    bool open = nk_contextual_begin(ctx, 0, nk_vec2(280, want < room ? want : room), area);
    if (open) {
        if (menu_node) node_menu(ctx, doc);
        else if (menu_link >= 0) link_menu(ctx, doc);
        else add_menu(ctx, doc, !menu_was_open);
        nk_contextual_end(ctx);
    }
    if (!open) pending.active = false;
    menu_was_open = open;

    // what is wrong with the node under the mouse
    if (over && !open && drag == DRAG_NONE) {
        int hover = node_at(m);
        const char *why = hover ? GraphEdit_IssueAt(doc, hover) : NULL;
        if (why) nk_tooltip(ctx, why);
    }
}

// ---------- The side column ----------

// A text field for value (edited in a copy: true when it changed, the new text in value)
static bool edit_text(struct nk_context *ctx, char *value, size_t size, nk_plugin_filter filter) {
    char buf[96];
    snprintf(buf, sizeof buf, "%.95s", value);
    int len = (int)strlen(buf);
    nk_edit_string(ctx, NK_EDIT_FIELD, buf, &len, (int)(size < sizeof buf ? size : sizeof buf) - 1, filter);
    buf[len] = 0;
    if (strcmp(buf, value) == 0) return false;
    snprintf(value, size, "%s", buf);
    return true;
}

// A label and a field in one row
static bool field_row(struct nk_context *ctx, const char *label, float label_w, char *value, size_t size, nk_plugin_filter filter) {
    nk_layout_row_template_begin(ctx, 24);
    nk_layout_row_template_push_static(ctx, label_w);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_end(ctx);
    nk_label(ctx, label, NK_TEXT_LEFT);
    return edit_text(ctx, value, size, filter);
}

// A list of pins written as "name:kind name:kind": one row each, a kind menu and a button to remove it
static bool is_spec_key(const char *k) {
    return !strcmp(k, "params") || !strcmp(k, "returns") || !strcmp(k, "inputs") || !strcmp(k, "outputs") || !strcmp(k, "fields") || !strcmp(k, "locals");
}

static bool spec_editor(struct nk_context *ctx, const char *label, char *value, size_t size) {
    static const char kinds[] = "nbse3aLMS";
    static const char *kind_names[] = { "number", "true/false", "text", "entity", "vector", "anything", "array", "map", "struct" };
    struct { char name[24]; char kind; } pins[12];
    int n = 0;
    bool changed = false;
    char buf[160];
    snprintf(buf, sizeof buf, "%s", value);
    for (char *tok = strtok(buf, " "); tok && n < 12; tok = strtok(NULL, " ")) {
        char *colon = strchr(tok, ':');
        if (!colon) continue;
        *colon = 0;
        snprintf(pins[n].name, sizeof pins[n].name, "%s", tok);
        pins[n].kind = colon[1] ? colon[1] : 'n';
        n++;
    }
    nk_layout_row_dynamic(ctx, 20, 1);
    nk_label_colored(ctx, label, NK_TEXT_LEFT, nk_rgb(150, 190, 235));
    for (int i = 0; i < n; i++) {
        nk_layout_row_template_begin(ctx, 24);
        nk_layout_row_template_push_dynamic(ctx);
        nk_layout_row_template_push_static(ctx, 92);
        nk_layout_row_template_push_static(ctx, 24);
        nk_layout_row_template_end(ctx);
        if (edit_text(ctx, pins[i].name, sizeof pins[i].name, nk_filter_ascii)) {
            for (char *c = pins[i].name; *c; c++) if (*c == ' ' || *c == ':' || *c == '=') *c = '_';
            changed = true;
        }
        const char *shown = "?";
        for (int k = 0; kinds[k]; k++) if (kinds[k] == pins[i].kind) shown = kind_names[k];
        if (nk_combo_begin_label(ctx, shown, nk_vec2(110, 9 * 26.0f))) {
            nk_layout_row_dynamic(ctx, 22, 1);
            for (int k = 0; kinds[k]; k++)
                if (nk_combo_item_label(ctx, kind_names[k], NK_TEXT_LEFT)) { pins[i].kind = kinds[k]; changed = true; }
            nk_combo_end(ctx);
        }
        if (nk_button_label(ctx, "x")) {
            for (int k = i; k < n - 1; k++) pins[k] = pins[k + 1];
            n--;
            changed = true;
            break;
        }
    }
    nk_layout_row_dynamic(ctx, 24, 1);
    if (nk_button_label(ctx, "Add") && n < 12) {
        snprintf(pins[n].name, sizeof pins[n].name, "pin%d", n + 1);
        pins[n++].kind = 'n';
        changed = true;
    }
    if (changed) {
        value[0] = 0;
        for (int i = 0; i < n; i++) {
            size_t l = strlen(value);
            snprintf(value + l, size - l, "%s%.23s:%c", i ? " " : "", pins[i].name, pins[i].kind);
        }
    }
    return changed;
}

// The shader on a ball, as it is now, saved or not
static void shader_side(struct nk_context *ctx, GraphDoc *doc) {
    char look[300];                                          // a material only in memory
    snprintf(look, sizeof look, "preview of %s", doc->rel);
    static char shown[300];
    static double shown_at;
    if (strcmp(shown, look) != 0 || GetTime() - shown_at > 0.25) {
        SurfaceMaterial m;
        AssetInspector_GraphMaterial(doc->graph, doc->rel, &m);
        Material_Show(ed.project.root, look, &m);
        snprintf(shown, sizeof shown, "%s", look);
        shown_at = GetTime();
    }
    bool moves = false;
    for (int i = 0; i < doc->graph->node_count && !moves; i++)
        moves = strcmp(doc->graph->nodes[i].type, "in.time") == 0 || strcmp(doc->graph->nodes[i].type, "uv.scroll") == 0;
    MaterialPreview_Draw(ctx, PREVIEW_GRAPH, look, moves);
    nk_layout_row_dynamic(ctx, 26, 1);
    if (nk_button_label(ctx, "Make a material with it")) {
        char mat[1024];
        if (GraphEdit_Save(doc) && AssetInspector_MaterialFromGraph(doc->rel, mat, sizeof mat)) { Files_Refresh(); Files_Reveal(mat); Files_Select(mat); }
    }
}

static void side(struct nk_context *ctx, GraphDoc *doc) {
    Graph *g = doc->graph;
    bool changed = false;
    uintptr_t field = 0;                 // which field changed this frame: typing in one keeps one undo step
    GraphNode *n = doc->selected_count == 1 ? Graph_FindNode(g, doc->selected[0]) : NULL;
    if (g->kind == GRAPH_SHADER) shader_side(ctx, doc);
    nk_layout_row_dynamic(ctx, 22, 1);
    if (doc->selected_link >= 0 && doc->selected_link < g->link_count) {
        GraphLink *l = &g->links[doc->selected_link];
        nk_label_colored(ctx, g->kind == GRAPH_ANIM ? "Transition" : "Link", NK_TEXT_LEFT, nk_rgb(240, 180, 90));
        if (g->kind == GRAPH_ANIM) {
            static const struct { const char *key, *label; } keys[] = { { "when", "When" }, { "fade", "Fade (s)" }, { "min_time", "After (s)" } };
            for (int i = 0; i < 3; i++) {
                char tmp[64];
                snprintf(tmp, sizeof tmp, "%s", Graph_LinkProp(l, keys[i].key));
                if (field_row(ctx, keys[i].label, 70, tmp, sizeof tmp, nk_filter_default)) {
                    Graph_SetLinkProp(l, keys[i].key, tmp);
                    changed = true;
                    field = 0x1000 + (uintptr_t)(doc->selected_link * 4 + i);
                }
            }
            nk_layout_row_dynamic(ctx, 62, 1);
            nk_label_wrap(ctx, "Terms joined with &:  speed > 0.1 & grounded   !attacking   hp <= 0. An empty condition fires once After seconds have passed. Links are tried in the order they were drawn.");
        }
        nk_layout_row_dynamic(ctx, 24, 1);
        if (nk_button_label(ctx, "Delete link")) { GraphEdit_DeleteSelected(doc); return; }
    } else if (n) {
        GraphNodeDef d;
        if (Graph_FindDef(g->kind, n->type, &d)) {
            nk_label_colored(ctx, d.title, NK_TEXT_LEFT, nk_rgb(240, 180, 90));
            bool defines = strcmp(n->type, "func.define") == 0 || strcmp(n->type, "macro.entry") == 0 || strcmp(n->type, "event.custom") == 0;
            for (int i = 0; i < d.prop_count; i++) {
                char tmp[96], old[96];
                const char *have = Graph_Prop(n, d.props[i].key);
                snprintf(tmp, sizeof tmp, "%s", have);
                snprintf(old, sizeof old, "%s", have);
                if (g->kind == GRAPH_SCRIPT && is_spec_key(d.props[i].key)) {              // pin lists get rows, not text
                    if (spec_editor(ctx, d.props[i].key, tmp, sizeof tmp)) {
                        Graph_SetProp(n, d.props[i].key, tmp);
                        changed = true;
                        field = 0;
                    }
                    continue;
                }
                if (field_row(ctx, d.props[i].key, 90, tmp, sizeof tmp, nk_filter_default)) {
                    Graph_SetProp(n, d.props[i].key, tmp);
                    if (defines && strcmp(d.props[i].key, "name") == 0) Graph_RenameUser(g, n->type, old, tmp);   // calls follow the new name
                    changed = true;
                    field = 0x2000 + (uintptr_t)(n->id * 32 + i);
                }
            }
            const char *picked = Files_Selected();
            if (g->kind == GRAPH_SHADER && strncmp(n->type, "mat.", 4) == 0 && strcmp(n->type, "mat.values") != 0 && strlen(picked) < 64 && IsFileExtension(picked, ".png;.jpg;.jpeg;.bmp;.tga")) {
                nk_layout_row_dynamic(ctx, 24, 1);
                if (nk_button_label(ctx, TextFormat("Use %s", GetFileName(picked)))) { Graph_SetProp(n, "file", picked); changed = true; field = 0; }
            }
            bool header = false;
            for (int i = 0; i < d.pin_count && g->kind != GRAPH_ANIM; i++) {                         // values for unlinked inputs
                const GraphPin *pin = &d.pins[i];
                if (pin->output || pin->kind == '>' || Graph_LinkInto(g, n->id, pin->name) >= 0) continue;
                if (!header) { nk_layout_row_dynamic(ctx, 22, 1); nk_label_colored(ctx, "Values", NK_TEXT_LEFT, nk_rgb(150, 150, 150)); header = true; }
                char tmp[96];
                snprintf(tmp, sizeof tmp, "%s", Graph_Prop(n, pin->name));
                char label[72];                                  // a shader's inputs say what they are when left empty
                if (g->kind == GRAPH_SHADER) snprintf(label, sizeof label, "%s (%s)", pin->name, pin->fallback);
                else snprintf(label, sizeof label, "%s", pin->name);
                if (field_row(ctx, label, g->kind == GRAPH_SHADER ? 150.0f : 90.0f, tmp, sizeof tmp, nk_filter_default)) {
                    Graph_SetProp(n, pin->name, tmp);
                    changed = true;
                    field = 0x2000 + (uintptr_t)(n->id * 32 + 16 + i);
                }
            }
            nk_layout_row_dynamic(ctx, 24, 1);
            if (nk_button_label(ctx, "Delete node")) { GraphEdit_DeleteSelected(doc); return; }
        }
    } else {
        nk_layout_row_dynamic(ctx, 64, 1);
        nk_label_wrap(ctx, doc->selected_count > 1 ? "Several nodes selected." : "Select a node or a link to edit it. Right-click the canvas to add a node.");
        if (doc->issue_count) {
            nk_layout_row_dynamic(ctx, 22, 1);
            nk_label_colored(ctx, "Broken nodes", NK_TEXT_LEFT, nk_rgb(240, 100, 90));
            for (int i = 0; i < doc->issue_count; i++) {
                char line[140];
                snprintf(line, sizeof line, "%d: %s", doc->issues[i].node, doc->issues[i].message);
                nk_layout_row_dynamic(ctx, 36, 1);
                if (nk_button_label(ctx, line)) GraphEdit_Select(doc, doc->issues[i].node, false);
            }
        }
    }

    // stopped at a breakpoint in this graph
    const GraphBreak *brk = GraphEdit_Break();
    if (brk && strcmp(brk->rel, doc->rel) == 0) {
        nk_layout_row_dynamic(ctx, 26, 1);
        nk_label_colored(ctx, "Paused at a breakpoint", NK_TEXT_LEFT, nk_rgb(250, 140, 40));
        for (int i = 0; i < brk->count; i++) {
            char line[110];
            snprintf(line, sizeof line, "%s%s = %s", brk->is_var[i] ? "var " : "", brk->name[i], brk->value[i]);
            nk_layout_row_dynamic(ctx, 18, 1);
            nk_label_colored(ctx, line, NK_TEXT_LEFT, nk_rgb(250, 190, 120));
        }
        nk_layout_row_dynamic(ctx, 24, 2);
        if (nk_button_label(ctx, "Resume")) Play_TogglePause();
        if (nk_button_label(ctx, "Step")) Play_Step();
    }

    if (g->kind == GRAPH_SHADER) goto done;                  // (its values are nodes: Material values, Texture)
    // variables (script) or parameters (animation)
    bool anim = g->kind == GRAPH_ANIM;
    nk_layout_row_dynamic(ctx, 26, 1);
    nk_label_colored(ctx, anim ? "Parameters" : "Variables", NK_TEXT_LEFT, nk_rgb(240, 180, 90));
    static const char *script_types[] = { "number", "string", "bool", "array", "map", "struct" }, *anim_types[] = { "float", "bool", "trigger" };
    const char **types = anim ? anim_types : script_types;
    const int type_count = anim ? 3 : 6;
    for (int i = 0; i < g->var_count; i++) {
        GraphVar *v = &g->vars[i];
        nk_layout_row_template_begin(ctx, 24);
        nk_layout_row_template_push_dynamic(ctx);
        nk_layout_row_template_push_static(ctx, 80);
        nk_layout_row_template_push_static(ctx, 46);
        nk_layout_row_template_push_static(ctx, 24);
        nk_layout_row_template_end(ctx);
        if (edit_text(ctx, v->name, sizeof v->name, nk_filter_ascii)) { changed = true; field = 0x3000 + (uintptr_t)(i * 4); }
        if (nk_combo_begin_label(ctx, v->type, nk_vec2(100, type_count * 26.0f))) {
            nk_layout_row_dynamic(ctx, 22, 1);
            for (int t = 0; t < type_count; t++)
                if (nk_combo_item_label(ctx, types[t], NK_TEXT_LEFT)) { snprintf(v->type, sizeof v->type, "%s", types[t]); changed = true; field = 0; }
            nk_combo_end(ctx);
        }
        if (edit_text(ctx, v->value, sizeof v->value, nk_filter_default)) { changed = true; field = 0x3000 + (uintptr_t)(i * 4 + 1); }
        if (nk_button_label(ctx, "x")) { Graph_RemoveVar(g, v->name); changed = true; field = 0; break; }
    }
    nk_layout_row_dynamic(ctx, 24, 1);
    if (nk_button_label(ctx, anim ? "Add parameter" : "Add variable") && g->var_count < GRAPH_MAX_VARS) {
        char name[32];
        for (int i = 1;; i++) { snprintf(name, sizeof name, "%s%d", anim ? "param" : "var", i); if (!Graph_FindVar(g, name)) break; }
        Graph_AddVar(g, name, types[0], "0");
        changed = true;
        field = 0;
    }
done:
    if (changed) {
        bool join = field && field == last_commit_field && GetTime() - last_commit_time < 3.0;
        GraphEdit_Commit(doc, join);
        last_commit_field = field;
        last_commit_time = GetTime();
    }
}

// ---------- The panel ----------

static void tabs(struct nk_context *ctx) {
    int shown = 0;
    for (int i = 0; i < GraphEdit_Count(); i++) if (GraphEdit_At(i)->shown) shown++;
    nk_layout_row_begin(ctx, NK_STATIC, 26, shown * 2 + 10);
    for (int i = 0; i < GraphEdit_Count(); i++) {
        GraphDoc *d = GraphEdit_At(i);
        if (!d->shown) continue;
        char label[160];
        snprintf(label, sizeof label, "%s%s", GetFileName(d->rel), GraphEdit_Modified(d) ? " *" : "");
        nk_layout_row_push(ctx, 12 + (float)strlen(label) * 7.5f);
        if (nk_select_label(ctx, label, NK_TEXT_LEFT, i == active) && i != active) { active = i; menu_was_open = false; }
        nk_layout_row_push(ctx, 22);
        if (nk_button_label(ctx, "x")) {
            GraphEdit_Close(i);
            if (active == i) { active = -1; for (int k = 0; k < GraphEdit_Count(); k++) if (GraphEdit_At(k)->shown) active = k; }
        }
    }
    nk_layout_row_push(ctx, 70);
    GraphDoc *cur = GraphEdit_At(active);
    if (!cur) nk_widget_disable_begin(ctx);
    if (nk_button_label(ctx, "Save") && cur) GraphEdit_Save(cur);
    nk_layout_row_push(ctx, 90);
    bool script = cur && cur->graph->kind == GRAPH_SCRIPT;
    if (!script) nk_widget_disable_begin(ctx);
    if (nk_button_label(ctx, "Write Lua") && script) { char rel[256]; GraphEdit_ExportLua(cur, rel, sizeof rel); }
    if (!script) nk_widget_disable_end(ctx);
    if (!cur) nk_widget_disable_end(ctx);
    nk_layout_row_push(ctx, 26);
    if (nk_button_label(ctx, "-") && cur) zoom_step = 1.0f / 1.25f;
    nk_layout_row_push(ctx, 46);
    char pct[16];
    snprintf(pct, sizeof pct, "%d%%", cur ? (int)(cur->zoom * 100 + 0.5f) : 100);
    if (nk_button_label(ctx, pct) && cur) { cur->zoom = 1.0f; }
    nk_layout_row_push(ctx, 26);
    if (nk_button_label(ctx, "+") && cur) zoom_step = 1.25f;
    nk_layout_row_push(ctx, 36);
    if (nk_button_label(ctx, "Fit") && cur) zoom_step = 99.0f;
    nk_layout_row_push(ctx, 80);
    if (nk_button_label(ctx, "New script")) { char rel[256]; if (GraphEdit_New(GRAPH_SCRIPT, rel, sizeof rel)) NkGraph_Open(rel); }
    nk_layout_row_push(ctx, 96);
    if (nk_button_label(ctx, "New animation")) { char rel[256]; if (GraphEdit_New(GRAPH_ANIM, rel, sizeof rel)) NkGraph_Open(rel); }
    nk_layout_row_push(ctx, 86);
    if (nk_button_label(ctx, "New shader")) { char rel[256]; if (GraphEdit_New(GRAPH_SHADER, rel, sizeof rel)) { NkGraph_Open(rel); Files_Refresh(); } }
    nk_layout_row_end(ctx);
}

void NkGraph_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    if (!ed.has_project) { nk_layout_row_dynamic(ctx, 24, 1); nk_label(ctx, "Open a project to edit graphs.", NK_TEXT_LEFT); return; }
    GraphEdit_Poll();
    tabs(ctx);
    GraphDoc *doc = GraphEdit_At(active);
    if (!doc || !doc->shown) {
        active = -1;
        for (int k = 0; k < GraphEdit_Count(); k++) if (GraphEdit_At(k)->shown) { active = k; break; }
        doc = GraphEdit_At(active);
    }
    if (!doc) {
        nk_layout_row_dynamic(ctx, 60, 1);
        nk_label_wrap(ctx, "No graph open. Double-click a .vcode (visual script), .animgraph (animation graph) or .shadergraph (a material's shader) in the Files panel, or make one with the buttons above.");
        return;
    }
    struct nk_rect area = nk_window_get_content_region(ctx);
    float spacing = ctx->style.window.spacing.y;
    char status_text[300] = "";
    if (doc->error[0]) snprintf(status_text, sizeof status_text, "%s", doc->error);
    else if (doc->issue_count)
        snprintf(status_text, sizeof status_text, "%d broken node%s. Node %d: %s", doc->issue_count, doc->issue_count == 1 ? "" : "s", doc->issues[0].node, doc->issues[0].message);
    float status = status_text[0] ? 24.0f : 0.0f;
    float h = area.h - 26 - spacing * 3 - status - ctx->style.window.padding.y;
    if (h < 120) h = 120;
    nk_layout_row_template_begin(ctx, h);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_push_static(ctx, SIDE_W);
    nk_layout_row_template_end(ctx);
    struct nk_rect bounds;
    nk_widget(&bounds, ctx);
    if (nk_group_begin(ctx, "graph_side", NK_WINDOW_BORDER)) {
        side(ctx, doc);
        nk_group_end(ctx);
    }
    canvas(ctx, doc, bounds);
    if (status > 0) {
        nk_layout_row_dynamic(ctx, 22, 1);
        nk_label_colored(ctx, status_text, NK_TEXT_LEFT, nk_rgb(240, 100, 90));
    }
}

bool NkGraph_Open(const char *rel) {
    int i = GraphEdit_Open(rel);
    if (i < 0) return false;
    active = i;
    menu_was_open = false;
    static bool placed;                          // the first time this session it goes beside the view; after that where the user put it
    NkDock_ShowWith(NkDock_Find("graph"), NkDock_Find("viewport"), !placed);
    placed = true;
    return true;
}
