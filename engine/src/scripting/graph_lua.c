// Visual scripts to Lua (graph.h). The result is an entity script module (script.h): a table
// with start, update, stop and the Method functions. Each event node becomes one function;
// its flow is written as statements, and data nodes as expressions at the place they are
// used. A node's data outputs that a flow node produces (Random, a function's results) live
// in a table V in the function, and loops' variables are plain Lua locals.
#include "engine/graph.h"
#include "engine/script.h"
#include "engine/vfs.h"
#include "scripting/graph_internal.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DEPTH 64
#define MAX_MACRO_DEPTH 8

static bool trace_on;
static char trace_key[512];          // the file being compiled by Graph_CompileFile (the GraphHits key)
void Graph_SetTrace(bool on) { trace_on = on; }

typedef struct { int call, entry, depth; } MacroFrame;      // a macro being written out: its Use node, its start node, the flow depth of the Use node

typedef struct {
    const Graph *g;
    char  *s;  size_t len, cap;
    int   *lines; int line_count, line_cap;     // node of each output line
    int    node;                                // the node being written
    char  *err; size_t err_size;
    bool   failed;
    int    path[MAX_DEPTH]; int depth;          // the flow being followed (to see loops)
    bool   trace;                               // count each flow node's runs
    MacroFrame macros[MAX_MACRO_DEPTH]; int macro_depth;    // macros are written out where they are used
} Ctx;

static void fail(Ctx *c, const char *fmt, ...) {
    if (c->failed) return;
    c->failed = true;
    if (c->err && c->err_size) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(c->err, c->err_size, fmt, ap);
        va_end(ap);
    }
}

static void add(Ctx *c, const char *text) {
    size_t n = strlen(text);
    if (c->len + n + 1 > c->cap) {
        c->cap = (c->len + n + 1) * 2 + 256;
        c->s = realloc(c->s, c->cap);
    }
    memcpy(c->s + c->len, text, n + 1);
    c->len += n;
}

// A line of output at an indent, attributed to the current node
static void line(Ctx *c, int indent, const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    for (int i = 0; i < indent; i++) add(c, "  ");
    add(c, buf);
    add(c, "\n");
    if (c->line_count == c->line_cap) {
        c->line_cap = c->line_cap ? c->line_cap * 2 : 128;
        c->lines = realloc(c->lines, (size_t)c->line_cap * sizeof *c->lines);
    }
    c->lines[c->line_count++] = c->node;
}

void Graph_FreeLineMap(GraphLineMap *m) { free(m->node); m->node = NULL; m->count = 0; }

// ---------- Literals ----------

static bool is_number(const char *s) {
    char *end;
    if (!s[0]) return false;
    strtod(s, &end);
    return *end == 0;
}

static void lua_quote(const char *s, char *out, size_t size) {
    size_t n = 0;
    if (size < 3) return;
    out[n++] = '"';
    for (; *s && n + 3 < size; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch == '"' || ch == '\\') { out[n++] = '\\'; out[n++] = (char)ch; }
        else if (ch == '\n') { out[n++] = '\\'; out[n++] = 'n'; }
        else if (ch == '\r' || ch < 32) { /* dropped */ }
        else out[n++] = (char)ch;
    }
    out[n++] = '"';
    out[n] = 0;
}

// a Lua name from any text: letters, digits and '_'
static void lua_ident(const char *s, char *out, size_t size) {
    size_t n = 0;
    for (; *s && n + 1 < size; s++) out[n++] = isalnum((unsigned char)*s) ? *s : '_';
    out[n] = 0;
    if (!n) snprintf(out, size, "_");
}

// letters, digits, '_' and '.' only: a name that cannot carry code
static void lua_name(const char *s, char *out, size_t size) {
    size_t n = 0;
    for (; *s && n + 1 < size; s++) if (isalnum((unsigned char)*s) || *s == '_' || *s == '.') out[n++] = *s;
    out[n] = 0;
    if (!n) snprintf(out, size, "_");
}

static void lua_number(const char *s, char *out, size_t size) {
    if (!is_number(s)) { snprintf(out, size, "0"); return; }
    if (s[0] == '-') snprintf(out, size, "(%s)", s);
    else snprintf(out, size, "%s", s);
}

// ---------- Expressions ----------

typedef struct { const GraphNode *n; GraphNodeDef d; } NodeInfo;

static bool info(Ctx *c, int id, NodeInfo *ni) {
    ni->n = Graph_FindNode(c->g, id);
    if (!ni->n) { fail(c, "a link goes to a node that does not exist (%d)", id); return false; }
    if (!Graph_NodeDef(c->g, ni->n, &ni->d)) { fail(c, "node %d: unknown node type '%s'", id, ni->n->type); return false; }
    return true;
}

static void expr(Ctx *c, int id, const char *pin, char *out, size_t size, int depth);

// An input pin's value: its link, what was typed on it, or its fallback
static void input_expr(Ctx *c, const NodeInfo *ni, const GraphPin *p, char *out, size_t size, int depth) {
    int li = Graph_LinkInto(c->g, ni->n->id, p->name);
    if (li >= 0) { expr(c, c->g->links[li].from, c->g->links[li].from_pin, out, size, depth + 1); return; }
    const char *typed = Graph_Prop(ni->n, p->name);
    if (typed[0]) {
        switch (p->kind) {
        case 'n': if (is_number(typed)) { lua_number(typed, out, size); return; } break;
        case 'b': if (strcmp(typed, "true") == 0 || strcmp(typed, "false") == 0) { snprintf(out, size, "%s", typed); return; } break;
        case 's': lua_quote(typed, out, size); return;
        case 'a':
            if (is_number(typed)) { lua_number(typed, out, size); return; }
            if (!strcmp(typed, "true") || !strcmp(typed, "false") || !strcmp(typed, "nil")) { snprintf(out, size, "%s", typed); return; }
            lua_quote(typed, out, size);
            return;
        case 'e': if (is_number(typed)) { lua_number(typed, out, size); return; } break;
        default: break;
        }
    }
    snprintf(out, size, "%s", p->fallback);
}

// Writes template t (one output's part) with the node's pins and properties filled in
static void expand(Ctx *c, const NodeInfo *ni, const char *t, size_t tlen, char *out, size_t size, int depth) {
    size_t n = 0;
    out[0] = 0;
    for (size_t i = 0; i < tlen && !c->failed; i++) {
        char ch = t[i];
        if (ch != '%' && ch != '$' && ch != '@') { if (n + 1 < size) { out[n++] = ch; out[n] = 0; } continue; }
        char mode = ch;                  // '$' a name, 'Q' a quoted string ($$), '#' a number ($#)
        if (ch == '$' && i + 1 < tlen && (t[i + 1] == '$' || t[i + 1] == '#')) { mode = t[i + 1] == '$' ? 'Q' : '#'; i++; }
        char name[32];
        size_t k = 0;
        while (i + 1 < tlen && (isalnum((unsigned char)t[i + 1]) || t[i + 1] == '_') && k + 1 < sizeof name) name[k++] = t[++i];
        name[k] = 0;
        char piece[512] = "";
        if (ch == '%') {
            const GraphPin *p = Graph_DefPin(&ni->d, name);
            if (p) input_expr(c, ni, p, piece, sizeof piece, depth);
        } else if (ch == '@') {
            snprintf(piece, sizeof piece, "V.n%d_%s", ni->n->id, name);
        } else if (mode == '$') {
            lua_name(Graph_Prop(ni->n, name), piece, sizeof piece);
        } else if (mode == '#') {
            lua_number(Graph_Prop(ni->n, name), piece, sizeof piece);
        } else {
            lua_quote(Graph_Prop(ni->n, name), piece, sizeof piece);
        }
        size_t pl = strlen(piece);
        if (n + pl + 1 < size) { memcpy(out + n, piece, pl + 1); n += pl; }
    }
}

static void expr(Ctx *c, int id, const char *pin, char *out, size_t size, int depth) {
    out[0] = 0;
    if (depth > MAX_DEPTH) { fail(c, "node %d: the data links loop back on themselves", id); return; }
    NodeInfo ni;
    if (!info(c, id, &ni)) return;
    const char *type = ni.n->type;
    if (strcmp(type, "event.custom") == 0 || strcmp(type, "func.define") == 0) { snprintf(out, size, "p_%s", pin); return; }
    if (strncmp(type, "event.", 6) == 0) { snprintf(out, size, "%s", strcmp(pin, "dt") == 0 ? "dt" : "other"); return; }
    if (strcmp(type, "flow.for") == 0 || strcmp(type, "flow.each") == 0 || strcmp(type, "array.each") == 0 || strcmp(type, "map.each") == 0) {
        snprintf(out, size, "n%d_%s", id, pin);
        return;
    }
    if (strcmp(type, "reroute") == 0) { input_expr(c, &ni, Graph_DefPin(&ni.d, "in"), out, size, depth + 1); return; }
    if (strcmp(type, "macro.entry") == 0) {                       // the macro's input: what the Use node was given
        if (!c->macro_depth) { fail(c, "node %d: a macro's inputs only have a value where the macro is used", id); return; }
        MacroFrame f = c->macros[--c->macro_depth];
        NodeInfo use;
        const GraphPin *p = NULL;
        if (info(c, f.call, &use)) p = Graph_DefPin(&use.d, pin);
        if (p) input_expr(c, &use, p, out, size, depth + 1);
        c->macros[c->macro_depth++] = f;
        return;
    }
    if (strcmp(type, "struct.make") == 0) {
        size_t l = (size_t)snprintf(out, size, "{ ");
        for (int i = 0; i < ni.d.pin_count && l + 140 < size; i++) {
            const GraphPin *p = &ni.d.pins[i];
            if (p->output) continue;
            char e[120];
            input_expr(c, &ni, p, e, sizeof e, depth + 1);
            l += (size_t)snprintf(out + l, size - l, "[\"%s\"] = %s, ", p->name, e);
        }
        snprintf(out + l, size - l, "}");
        return;
    }
    if (strcmp(type, "struct.break") == 0) {
        char e[200];
        input_expr(c, &ni, Graph_DefPin(&ni.d, "s"), e, sizeof e, depth + 1);
        snprintf(out, size, "(%s)[\"%s\"]", e, pin);
        return;
    }
    const char *tmpl = GraphNode_Template(type);
    bool is_fn = strncmp(type, "fn:", 3) == 0;
    if (!tmpl && !is_fn) { fail(c, "node %d: '%s' has no value to give", id, type); return; }
    if (is_fn || tmpl[0] == '!' || tmpl[0] == '#') { snprintf(out, size, "V.n%d_%s", id, pin); return; }   // a flow node's result
    // pure node: the part of the template for this output pin
    int which = 0, idx = 0;
    for (int i = 0; i < ni.d.pin_count; i++) {
        if (!ni.d.pins[i].output || ni.d.pins[i].kind == '>') continue;
        if (strcmp(ni.d.pins[i].name, pin) == 0) which = idx;
        idx++;
    }
    const char *start = tmpl;
    for (int w = 0; w < which; w++) { const char *bar = strchr(start, '|'); if (!bar) break; start = bar + 1; }
    const char *end = strchr(start, '|');
    expand(c, &ni, start, end ? (size_t)(end - start) : strlen(start), out, size, depth + 1);
}

// ---------- Flow ----------

static void chain(Ctx *c, int node, const char *pin, int indent);

// With tracing on: a call that stops the editor's Play on this node when it has a breakpoint,
// handing over what its data inputs hold (B is written at the top of the module)
static void emit_break(Ctx *c, const NodeInfo *ni, int id, int indent, const char *event_param) {
    char vals[2048];
    size_t l = 0;
    vals[0] = 0;
    if (event_param && event_param[0]) l = (size_t)snprintf(vals, sizeof vals, "[\"%s\"] = %s, ", event_param, event_param);
    for (int i = 0; i < ni->d.pin_count && !c->failed; i++) {
        const GraphPin *p = &ni->d.pins[i];
        char e[512];
        if (p->output || p->kind == '>' || p->kind == 't' || l + 600 >= sizeof vals) continue;
        input_expr(c, ni, p, e, sizeof e, 0);
        l += (size_t)snprintf(vals + l, sizeof vals - l, "[\"%s\"] = %s, ", p->name, e);
    }
    line(c, indent, "B(self, %d, function() return { %s} end)", id, vals);
}

static int next_of(const Graph *g, int node, const char *pin) {
    for (int i = 0; i < g->link_count; i++)
        if (g->links[i].from == node && strcmp(g->links[i].from_pin, pin) == 0) return g->links[i].to;
    return 0;
}

static void follow(Ctx *c, int node, const char *pin, int indent) {
    int next = next_of(c->g, node, pin);
    if (!next) return;
    if (c->depth >= MAX_DEPTH) { fail(c, "node %d: the flow is too long or loops back (use While or For to repeat)", next); return; }
    for (int i = 0; i < c->depth; i++)
        if (c->path[i] == next) { fail(c, "node %d: the flow loops back (use While or For to repeat)", next); return; }
    c->path[c->depth++] = next;
    chain(c, next, "", indent);
    c->depth--;
}

static void args_of(Ctx *c, const NodeInfo *ni, bool trim, char *out, size_t size) {
    // the data inputs in order, as call arguments; with trim, trailing ones nobody set are left out
    char parts[GRAPH_MAX_PINS][160];
    bool set[GRAPH_MAX_PINS];
    int n = 0;
    for (int i = 0; i < ni->d.pin_count; i++) {
        const GraphPin *p = &ni->d.pins[i];
        if (p->output || p->kind == '>') continue;
        input_expr(c, ni, p, parts[n], sizeof parts[n], 0);
        set[n] = Graph_LinkInto(c->g, ni->n->id, p->name) >= 0 || Graph_Prop(ni->n, p->name)[0];
        n++;
    }
    if (trim) while (n > 0 && !set[n - 1]) n--;
    out[0] = 0;
    for (int i = 0; i < n; i++) {
        size_t l = strlen(out);
        snprintf(out + l, size - l, "%s%s", i ? ", " : "", parts[i]);
    }
}

// The statement of a flow node whose output pins hold values: "V.n5_a, V.n5_b = "
static void result_targets(const NodeInfo *ni, char *out, size_t size) {
    out[0] = 0;
    for (int i = 0; i < ni->d.pin_count; i++) {
        const GraphPin *p = &ni->d.pins[i];
        if (!p->output || p->kind == '>') continue;
        size_t l = strlen(out);
        snprintf(out + l, size - l, "%sV.n%d_%s", l ? ", " : "", ni->n->id, p->name);
    }
}

static void chain(Ctx *c, int id, const char *unused, int indent) {
    (void)unused;
    NodeInfo ni;
    if (!info(c, id, &ni)) return;
    const char *type = ni.n->type;
    const char *tmpl = GraphNode_Template(type);
    int saved = c->node;
    c->node = id;
    char a[512], b[512];
    if (c->trace) {
        line(c, indent, "T[%d] = (T[%d] or 0) + 1", id, id);
        emit_break(c, &ni, id, indent, NULL);
    }

    if (strcmp(type, "flow.branch") == 0) {
        input_expr(c, &ni, Graph_DefPin(&ni.d, "cond"), a, sizeof a, 0);
        line(c, indent, "if %s then", a);
        follow(c, id, "true", indent + 1);
        if (next_of(c->g, id, "false")) { c->node = id; line(c, indent, "else"); follow(c, id, "false", indent + 1); }
        c->node = id;
        line(c, indent, "end");
    } else if (strcmp(type, "flow.sequence") == 0) {
        follow(c, id, "then0", indent);
        follow(c, id, "then1", indent);
        follow(c, id, "then2", indent);
    } else if (strcmp(type, "flow.for") == 0) {
        input_expr(c, &ni, Graph_DefPin(&ni.d, "first"), a, sizeof a, 0);
        input_expr(c, &ni, Graph_DefPin(&ni.d, "last"), b, sizeof b, 0);
        line(c, indent, "for n%d_index = %s, %s do", id, a, b);
        follow(c, id, "body", indent + 1);
        c->node = id;
        line(c, indent, "end");
        follow(c, id, "done", indent);
    } else if (strcmp(type, "flow.while") == 0) {
        input_expr(c, &ni, Graph_DefPin(&ni.d, "cond"), a, sizeof a, 0);
        line(c, indent, "while %s do", a);
        follow(c, id, "body", indent + 1);
        c->node = id;
        line(c, indent, "end");
        follow(c, id, "done", indent);
    } else if (strcmp(type, "flow.each") == 0) {
        char comp[96];
        lua_quote(Graph_Prop(ni.n, "component"), comp, sizeof comp);
        line(c, indent, "for n%d_entity, n%d_component in self.world:each(%s) do", id, id, comp);
        follow(c, id, "body", indent + 1);
        c->node = id;
        line(c, indent, "end");
        follow(c, id, "done", indent);
    } else if (strcmp(type, "flow.wait") == 0) {
        input_expr(c, &ni, Graph_DefPin(&ni.d, "seconds"), a, sizeof a, 0);
        line(c, indent, "coroutine.yield(%s)", a);
        follow(c, id, "then", indent);
    } else if (strcmp(type, "call.global") == 0) {
        char fn[96];
        lua_name(Graph_Prop(ni.n, "fn"), fn, sizeof fn);
        args_of(c, &ni, true, b, sizeof b);
        line(c, indent, "V.n%d_result = %s(%s)", id, fn, b);
        follow(c, id, "then", indent);
    } else if (strncmp(type, "fn:", 3) == 0) {
        const ScriptFunction *f = GraphNode_FindFunction(type + 3);
        char targets[256];
        result_targets(&ni, targets, sizeof targets);
        args_of(c, &ni, false, b, sizeof b);
        if (f) line(c, indent, "%s%s%s.%s(%s)", targets, targets[0] ? " = " : "", f->module, f->name, b);
        follow(c, id, "then", indent);
    } else if (strcmp(type, "array.each") == 0 || strcmp(type, "map.each") == 0) {
        bool arr = type[0] == 'a';
        input_expr(c, &ni, Graph_DefPin(&ni.d, arr ? "arr" : "map"), a, sizeof a, 0);
        if (arr) line(c, indent, "for n%d_index, n%d_item in ipairs(%s) do", id, id, a);
        else line(c, indent, "for n%d_key, n%d_value in pairs(%s) do", id, id, a);
        follow(c, id, "body", indent + 1);
        c->node = id;
        line(c, indent, "end");
        follow(c, id, "done", indent);
    } else if (strcmp(type, "reroute.flow") == 0) {
        follow(c, id, "then", indent);
    } else if (strcmp(type, "func.call") == 0) {
        char fname[64], targets[256];
        lua_ident(Graph_Prop(ni.n, "fn"), fname, sizeof fname);
        if (!Graph_FindDefinition(c->g, "func.define", Graph_Prop(ni.n, "fn")) || !Graph_Prop(ni.n, "fn")[0]) {
            fail(c, "node %d: there is no function named '%s'", id, Graph_Prop(ni.n, "fn"));
        } else {
            result_targets(&ni, targets, sizeof targets);
            args_of(c, &ni, false, b, sizeof b);
            line(c, indent, "%s%sF_%s(self%s%s)", targets, targets[0] ? " = " : "", fname, b[0] ? ", " : "", b);
        }
        follow(c, id, "then", indent);
    } else if (strcmp(type, "func.return") == 0) {
        args_of(c, &ni, false, b, sizeof b);
        line(c, indent, "do return%s%s end", b[0] ? " " : "", b);
    } else if (strcmp(type, "event.call") == 0) {
        char ename[64];
        lua_ident(Graph_Prop(ni.n, "event"), ename, sizeof ename);
        if (!Graph_FindDefinition(c->g, "event.custom", Graph_Prop(ni.n, "event")) || !Graph_Prop(ni.n, "event")[0]) {
            fail(c, "node %d: there is no custom event named '%s'", id, Graph_Prop(ni.n, "event"));
        } else {
            args_of(c, &ni, false, b, sizeof b);
            line(c, indent, "M.%s(self%s%s)", ename, b[0] ? ", " : "", b);
        }
        follow(c, id, "then", indent);
    } else if (strcmp(type, "dispatch.call") == 0) {
        char key[96];
        lua_quote(Graph_Prop(ni.n, "dispatcher"), key, sizeof key);
        args_of(c, &ni, false, b, sizeof b);
        line(c, indent, "for en in pairs(((self.d or {})[%s]) or {}) do if M[en] then M[en](self%s%s) end end", key, b[0] ? ", " : "", b);
        follow(c, id, "then", indent);
    } else if (strcmp(type, "macro.call") == 0) {
        const GraphNode *m = Graph_FindDefinition(c->g, "macro.entry", Graph_Prop(ni.n, "macro"));
        if (!m || !Graph_Prop(ni.n, "macro")[0]) fail(c, "node %d: there is no macro named '%s'", id, Graph_Prop(ni.n, "macro"));
        else if (c->macro_depth >= MAX_MACRO_DEPTH) fail(c, "node %d: macros inside macros go too deep (a macro that uses itself?)", id);
        else {
            for (int i = 0; i < c->macro_depth; i++)
                if (c->macros[i].entry == m->id) { fail(c, "node %d: the macro '%s' uses itself", id, Graph_Prop(m, "name")); break; }
            if (!c->failed) {
                c->macros[c->macro_depth++] = (MacroFrame){ id, m->id, c->depth };
                follow(c, m->id, "then", indent);
                c->macro_depth--;
            }
        }
    } else if (strcmp(type, "macro.exit") == 0) {
        if (!c->macro_depth) {
            fail(c, "node %d: a macro exit that is not inside a macro", id);
        } else {
            MacroFrame f = c->macros[c->macro_depth - 1];
            for (int i = 0; i < ni.d.pin_count && !c->failed; i++) {         // the macro's values go where the Use node's outputs are read
                const GraphPin *p = &ni.d.pins[i];
                if (p->output || p->kind == '>') continue;
                input_expr(c, &ni, p, a, sizeof a, 0);
                line(c, indent, "V.n%d_%s = %s", f.call, p->name, a);
            }
            const char *exit_name = Graph_Prop(ni.n, "exit")[0] ? Graph_Prop(ni.n, "exit") : "then";
            int saved_depth = c->depth, saved_path[MAX_DEPTH];
            memcpy(saved_path, c->path, sizeof saved_path);
            c->depth = f.depth;                                              // on, as if the flow had come straight from the Use node
            c->macro_depth--;
            follow(c, f.call, exit_name, indent);
            c->macro_depth++;
            c->depth = saved_depth;
            memcpy(c->path, saved_path, sizeof saved_path);
        }
    } else if (tmpl && tmpl[0] == '!') {
        expand(c, &ni, tmpl + 1, strlen(tmpl + 1), a, sizeof a, 0);
        line(c, indent, "%s%s", a[0] == '(' ? ";" : "", a);       // (a line that starts with a bracket would join the line before it)
        follow(c, id, "then", indent);
    } else {
        fail(c, "node %d (%s) cannot be in the flow: it only gives a value", id, type);
    }
    c->node = saved;
}

// ---------- The module ----------

typedef struct { char name[48]; char param[160]; int events[32]; int count; } Handler;

static int handler_for(Handler *hs, int *n, const char *name, const char *param) {
    for (int i = 0; i < *n; i++) if (strcmp(hs[i].name, name) == 0) return i;
    if (*n >= 32) return -1;
    memset(&hs[*n], 0, sizeof hs[*n]);
    snprintf(hs[*n].name, sizeof hs[*n].name, "%s", name);
    snprintf(hs[*n].param, sizeof hs[*n].param, "%s", param);
    return (*n)++;
}

static void var_init(Ctx *c, int indent) {
    const Graph *g = c->g;
    line(c, indent, "self.v = {");
    for (int i = 0; i < g->var_count; i++) {
        const GraphVar *v = &g->vars[i];
        char nm[48], val[128];
        lua_name(v->name, nm, sizeof nm);
        if (strcmp(v->type, "string") == 0) lua_quote(v->value, val, sizeof val);
        else if (strcmp(v->type, "array") == 0 || strcmp(v->type, "map") == 0 || strcmp(v->type, "struct") == 0) snprintf(val, sizeof val, "{}");
        else if (strcmp(v->type, "bool") == 0) snprintf(val, sizeof val, "%s", strcmp(v->value, "true") == 0 ? "true" : "false");
        else lua_number(v->value, val, sizeof val);
        line(c, indent + 1, "%s = %s,", nm, val);
    }
    line(c, indent, "}");
}

char *Graph_CompileLua(const Graph *g, GraphLineMap *map, char *err, size_t err_size) {
    if (err && err_size) err[0] = 0;
    if (map) { map->node = NULL; map->count = 0; }
    Ctx c = { .g = g, .err = err, .err_size = err_size, .trace = trace_on };
    Handler hs[32];
    int hn = 0;
    bool latent = false;
    for (int i = 0; i < g->node_count && !c.failed; i++) {
        const GraphNode *n = &g->nodes[i];
        int h = -1;
        if (strcmp(n->type, "flow.wait") == 0) latent = true;
        if (strcmp(n->type, "event.custom") == 0) {
            char nm[48], params[160] = "";
            GraphNodeDef d;
            lua_ident(Graph_Prop(n, "name"), nm, sizeof nm);
            if (!Graph_Prop(n, "name")[0]) { fail(&c, "node %d: a custom event needs a name", n->id); break; }
            if (Graph_NodeDef(g, n, &d))
                for (int p = 0; p < d.pin_count; p++)
                    if (d.pins[p].output && d.pins[p].kind != '>') {
                        size_t l = strlen(params);
                        snprintf(params + l, sizeof params - l, "%sp_%s", l ? ", " : "", d.pins[p].name);
                    }
            h = handler_for(hs, &hn, nm, params);
            if (h >= 0 && hs[h].count < 32) hs[h].events[hs[h].count++] = n->id;
            continue;
        }
        if (strcmp(n->type, "event.start") == 0) h = handler_for(hs, &hn, "start", "");
        else if (strcmp(n->type, "event.update") == 0) h = handler_for(hs, &hn, "update", "dt");
        else if (strcmp(n->type, "event.stop") == 0) h = handler_for(hs, &hn, "stop", "");
        // The clip's event or name arrives where other methods get "other"
        else if (strcmp(n->type, "event.animation") == 0) h = handler_for(hs, &hn, "on_animation_event", "other");
        else if (strcmp(n->type, "event.animation_end") == 0) h = handler_for(hs, &hn, "on_animation_end", "other");
        else if (strcmp(n->type, "event.method") == 0) {
            char nm[48];
            lua_name(Graph_Prop(n, "name"), nm, sizeof nm);
            if (strchr(nm, '.')) { c.node = n->id; fail(&c, "node %d: a method name has no dots", n->id); break; }
            h = handler_for(hs, &hn, nm, "other");
        } else {
            GraphNodeDef d;
            if (!Graph_NodeDef(g, n, &d)) { fail(&c, "node %d: unknown node type '%s'", n->id, n->type); break; }
        }
        if (h >= 0 && hs[h].count < 32) hs[h].events[hs[h].count++] = n->id;
    }
    if ((g->var_count && handler_for(hs, &hn, "start", "") < 0) || (latent && handler_for(hs, &hn, "update", "dt") < 0)) fail(&c, "too many events");
    if (!c.failed) {
        line(&c, 0, "-- Generated by EndBullet from a visual script. Edit the graph, not this file.");
        line(&c, 0, "local M = {}");
        if (c.trace) {
            char key[600];
            lua_quote(trace_key, key, sizeof key);
            line(&c, 0, "GraphHits = GraphHits or {}");
            line(&c, 0, "GraphHits[%s] = GraphHits[%s] or {}", key, key);
            line(&c, 0, "local T = GraphHits[%s]", key);
            line(&c, 0, "local function B(self, id, f)");        // a breakpoint on node id?
            line(&c, 1, "local b = GraphBreakpoints and GraphBreakpoints[%s]", key);
            line(&c, 1, "if not b or not b[id] or GraphBreakHit then return end");
            line(&c, 1, "local ok, values = pcall(f)");
            line(&c, 1, "local vars = {}");
            line(&c, 1, "for k, v in pairs(self.v or {}) do vars[k] = v end");
            line(&c, 1, "GraphBreakHit = { file = %s, id = id, values = ok and values or {}, vars = vars }", key);
            line(&c, 0, "end");
        }
        if (latent) {
            line(&c, 0, "local function run(self, f, ...)");
            line(&c, 1, "local co = coroutine.create(f)");
            line(&c, 1, "local ok, wait = coroutine.resume(co, self, ...)");
            line(&c, 1, "if not ok then error(wait, 0) end");
            line(&c, 1, "if coroutine.status(co) == \"suspended\" then");
            line(&c, 2, "self.waiting = self.waiting or {}");
            line(&c, 2, "self.waiting[#self.waiting + 1] = { co = co, t = tonumber(wait) or 0 }");
            line(&c, 1, "end");
            line(&c, 0, "end");
            line(&c, 0, "local function tick(self, dt)");
            line(&c, 1, "local list = self.waiting");
            line(&c, 1, "if not list then return end");
            line(&c, 1, "self.waiting = nil");
            line(&c, 1, "for _, w in ipairs(list) do");
            line(&c, 2, "w.t = w.t - dt");
            line(&c, 2, "if w.t > 0 then");
            line(&c, 3, "self.waiting = self.waiting or {}");
            line(&c, 3, "self.waiting[#self.waiting + 1] = w");
            line(&c, 2, "elseif w.co then");                 // (one that comes from a saved game has none)
            line(&c, 3, "local ok, wait = coroutine.resume(w.co)");
            line(&c, 3, "if not ok then error(wait, 0) end");
            line(&c, 3, "if coroutine.status(w.co) == \"suspended\" then");
            line(&c, 4, "w.t = tonumber(wait) or 0");
            line(&c, 4, "self.waiting = self.waiting or {}");
            line(&c, 4, "self.waiting[#self.waiting + 1] = w");
            line(&c, 3, "end");
            line(&c, 2, "end");
            line(&c, 1, "end");
            line(&c, 0, "end");
        }
        // Functions: declared first so that they can call each other, then written out
        {
            int defs[64], nd = 0;
            for (int i = 0; i < g->node_count; i++)
                if (strcmp(g->nodes[i].type, "func.define") == 0 && nd < 64) defs[nd++] = g->nodes[i].id;
            char names[64][64];
            for (int k = 0; k < nd && !c.failed; k++) {
                lua_ident(Graph_Prop(Graph_FindNode(g, defs[k]), "name"), names[k], sizeof names[k]);
                if (!Graph_Prop(Graph_FindNode(g, defs[k]), "name")[0]) { c.node = defs[k]; fail(&c, "node %d: a function needs a name", defs[k]); }
                for (int j = 0; j < k && !c.failed; j++)
                    if (strcmp(names[j], names[k]) == 0) { c.node = defs[k]; fail(&c, "node %d: the function '%s' is defined twice", defs[k], names[k]); }
            }
            if (nd && !c.failed) {
                // one declaration: local F_a, F_b
                char decl[2048] = "local ";
                for (int k = 0; k < nd; k++) { size_t l = strlen(decl); snprintf(decl + l, sizeof decl - l, "%sF_%s", k ? ", " : "", names[k]); }
                c.node = 0;
                line(&c, 0, "%s", decl);
            }
            for (int k = 0; k < nd && !c.failed; k++) {
                const GraphNode *def = Graph_FindNode(g, defs[k]);
                GraphNodeDef d;
                char params[256] = "";
                if (Graph_NodeDef(g, def, &d))
                    for (int p = 0; p < d.pin_count; p++)
                        if (d.pins[p].output && d.pins[p].kind != '>') {
                            size_t l = strlen(params);
                            snprintf(params + l, sizeof params - l, ", p_%s", d.pins[p].name);
                        }
                c.node = defs[k];
                line(&c, 0, "F_%s = function(self%s)", names[k], params);
                line(&c, 1, "local V = {}");
                {                                                       // local variables start at the value of their kind
                    char spec[160];
                    snprintf(spec, sizeof spec, "%s", Graph_Prop(def, "locals"));
                    for (char *tok = strtok(spec, " "); tok; tok = strtok(NULL, " ")) {
                        char *colon = strchr(tok, ':');
                        if (!colon) continue;
                        *colon = 0;
                        char nm[32];
                        lua_name(tok, nm, sizeof nm);
                        char kind = colon[1];
                        line(&c, 1, "V.lv_%s = %s", nm, kind == 'n' ? "0" : kind == 'b' ? "false" : kind == 's' ? "\"\"" : (kind == 'L' || kind == 'M' || kind == 'S') ? "{}" : "nil");
                    }
                }
                c.depth = 0;
                c.path[c.depth++] = defs[k];
                follow(&c, defs[k], "then", 1);
                c.depth = 0;
                c.node = 0;
                line(&c, 0, "end");
            }
        }
        for (int h = 0; h < hn && !c.failed; h++) {
            const Handler *hd = &hs[h];
            bool is_start = strcmp(hd->name, "start") == 0, is_update = strcmp(hd->name, "update") == 0;
            c.node = 0;
            if (latent) line(&c, 0, "local function h_%s(self%s%s)", hd->name, hd->param[0] ? ", " : "", hd->param);
            else line(&c, 0, "function M.%s(self%s%s)", hd->name, hd->param[0] ? ", " : "", hd->param);
            line(&c, 1, "local V = {}");
            if (is_start) var_init(&c, 1);
            for (int e = 0; e < hd->count && !c.failed; e++) {
                c.depth = 0;
                c.path[c.depth++] = hd->events[e];
                c.node = hd->events[e];
                if (c.trace) {
                    line(&c, 1, "T[%d] = (T[%d] or 0) + 1", hd->events[e], hd->events[e]);
                    NodeInfo ev;
                    if (info(&c, hd->events[e], &ev)) emit_break(&c, &ev, hd->events[e], 1, strchr(hd->param, ',') || !strncmp(hd->param, "p_", 2) ? NULL : hd->param);
                }
                follow(&c, hd->events[e], "then", 1);
                c.depth = 0;
            }
            c.node = 0;
            line(&c, 0, "end");
            if (latent) {
                line(&c, 0, "function M.%s(self%s%s)", hd->name, hd->param[0] ? ", " : "", hd->param);
                if (is_update) line(&c, 1, "tick(self, dt)");
                line(&c, 1, "run(self, h_%s%s%s)", hd->name, hd->param[0] ? ", " : "", hd->param);
                line(&c, 0, "end");
            }
        }
        line(&c, 0, "return M");
    }
    if (c.failed) { free(c.s); free(c.lines); return NULL; }
    if (map) { map->node = c.lines; map->count = c.line_count; } else free(c.lines);
    return c.s;
}

char *Graph_CompileFile(const char *path, char *err, size_t err_size) {
    Graph *g = Graph_Load(path, err, err_size);
    if (!g) return NULL;
    snprintf(trace_key, sizeof trace_key, "%s", path);
    char *lua = Graph_CompileLua(g, NULL, err, err_size);
    trace_key[0] = 0;
    Graph_Free(g);
    return lua;
}
