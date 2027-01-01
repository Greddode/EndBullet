// What is broken in a visual script before it runs (graph.h: Graph_Validate).
#include "engine/graph.h"
#include <stdio.h>
#include <string.h>

static bool has_issue(const GraphIssue *out, int n, int node) {
    for (int i = 0; i < n; i++) if (out[i].node == node) return true;
    return false;
}

static void note(GraphIssue *out, int *n, int max, int node, const char *fmt, const char *a) {
    if (*n >= max || has_issue(out, *n, node)) return;
    out[*n].node = node;
    snprintf(out[*n].message, sizeof out[*n].message, fmt, a ? a : "");
    (*n)++;
}

// Is there another node of this type with the same name?
static bool defined_twice(const Graph *g, const GraphNode *n, const char *key) {
    const char *name = Graph_Prop(n, key);
    if (!name[0]) return false;
    for (int i = 0; i < g->node_count; i++)
        if (&g->nodes[i] != n && strcmp(g->nodes[i].type, n->type) == 0 && strcmp(Graph_Prop(&g->nodes[i], key), name) == 0) return true;
    return false;
}

int Graph_Validate(const Graph *g, GraphIssue *out, int max) {
    int n = 0;
    if (g->kind != GRAPH_SCRIPT) return 0;
    for (int i = 0; i < g->node_count; i++) {
        const GraphNode *node = &g->nodes[i];
        GraphNodeDef d;
        const char *t = node->type;
        if (!Graph_NodeDef(g, node, &d)) { note(out, &n, max, node->id, "unknown node '%s' (a newer version?)", t); continue; }
        if (strcmp(t, "func.define") == 0 || strcmp(t, "macro.entry") == 0 || strcmp(t, "event.custom") == 0) {
            if (!Graph_Prop(node, "name")[0]) note(out, &n, max, node->id, "needs a name", NULL);
            else if (defined_twice(g, node, "name")) note(out, &n, max, node->id, "another one is called '%s'", Graph_Prop(node, "name"));
        } else if (strcmp(t, "func.call") == 0) {
            if (!Graph_FindDefinition(g, "func.define", Graph_Prop(node, "fn")) || !Graph_Prop(node, "fn")[0])
                note(out, &n, max, node->id, "there is no function named '%s'", Graph_Prop(node, "fn"));
        } else if (strcmp(t, "macro.call") == 0) {
            if (!Graph_FindDefinition(g, "macro.entry", Graph_Prop(node, "macro")) || !Graph_Prop(node, "macro")[0])
                note(out, &n, max, node->id, "there is no macro named '%s'", Graph_Prop(node, "macro"));
        } else if (strcmp(t, "event.call") == 0) {
            if (!Graph_FindDefinition(g, "event.custom", Graph_Prop(node, "event")) || !Graph_Prop(node, "event")[0])
                note(out, &n, max, node->id, "there is no custom event named '%s'", Graph_Prop(node, "event"));
        } else if (strcmp(t, "dispatch.bind") == 0 || strcmp(t, "dispatch.unbind") == 0) {
            if (!Graph_FindDefinition(g, "event.custom", Graph_Prop(node, "event")) || !Graph_Prop(node, "event")[0])
                note(out, &n, max, node->id, "there is no custom event named '%s'", Graph_Prop(node, "event"));
        } else if (strcmp(t, "func.return") == 0) {
            if (!Graph_FindDefinition(g, "func.define", Graph_Prop(node, "of"))) note(out, &n, max, node->id, "choose the function this returns from (property 'of')", NULL);
        } else if (strcmp(t, "macro.exit") == 0) {
            if (!Graph_FindDefinition(g, "macro.entry", Graph_Prop(node, "macro"))) note(out, &n, max, node->id, "choose the macro this leaves (property 'macro')", NULL);
        }
    }
    for (int i = 0; i < g->link_count; i++) {             // wires to pins that are not there any more
        const GraphLink *l = &g->links[i];
        const GraphNode *a = Graph_FindNode(g, l->from), *b = Graph_FindNode(g, l->to);
        GraphNodeDef da, db;
        if (a && Graph_NodeDef(g, a, &da) && !Graph_DefPin(&da, l->from_pin)) note(out, &n, max, a->id, "a wire comes from the pin '%s', which is gone", l->from_pin);
        if (b && Graph_NodeDef(g, b, &db) && !Graph_DefPin(&db, l->to_pin)) note(out, &n, max, b->id, "a wire goes to the pin '%s', which is gone", l->to_pin);
    }
    return n;
}
