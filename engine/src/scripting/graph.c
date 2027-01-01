// Node graphs: the data, editing, and the JSON form (graph.h). What node types exist is in
// graph_nodes.c; Lua output is in graph_lua.c.
#include "engine/graph.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GRAPH_FORMAT 1

Graph *Graph_New(GraphKind kind) {
    Graph *g = calloc(1, sizeof *g);
    if (!g) return NULL;
    g->kind = kind;
    g->next_id = 1;
    return g;
}

void Graph_Free(Graph *g) {
    if (!g) return;
    free(g->nodes);
    free(g->links);
    free(g);
}

GraphKind Graph_KindOfPath(const char *path) {
    size_t n = path ? strlen(path) : 0, e = strlen(ANIMGRAPH_EXT), s = strlen(SHADERGRAPH_EXT);
    if (n >= s && strcmp(path + n - s, SHADERGRAPH_EXT) == 0) return GRAPH_SHADER;
    return n >= e && strcmp(path + n - e, ANIMGRAPH_EXT) == 0 ? GRAPH_ANIM : GRAPH_SCRIPT;
}

// ---------- Nodes and links ----------

GraphNode *Graph_FindNode(const Graph *g, int id) {
    for (int i = 0; i < g->node_count; i++) if (g->nodes[i].id == id) return &g->nodes[i];
    return NULL;
}

static void copy(char *dst, size_t size, const char *src) { snprintf(dst, size, "%s", src ? src : ""); }

const char *Graph_Prop(const GraphNode *n, const char *key) {
    for (int i = 0; i < n->prop_count; i++) if (strcmp(n->props[i].key, key) == 0) return n->props[i].value;
    return "";
}

static void set_prop(GraphProp *props, int *count, int max, const char *key, const char *value) {
    for (int i = 0; i < *count; i++)
        if (strcmp(props[i].key, key) == 0) { copy(props[i].value, sizeof props[i].value, value); return; }
    if (*count >= max) return;
    copy(props[*count].key, sizeof props[0].key, key);
    copy(props[*count].value, sizeof props[0].value, value);
    (*count)++;
}

void Graph_SetProp(GraphNode *n, const char *key, const char *value) {
    set_prop(n->props, &n->prop_count, GRAPH_MAX_PROPS, key, value);
}

const char *Graph_LinkProp(const GraphLink *l, const char *key) {
    for (int i = 0; i < l->prop_count; i++) if (strcmp(l->props[i].key, key) == 0) return l->props[i].value;
    return "";
}

void Graph_SetLinkProp(GraphLink *l, const char *key, const char *value) {
    set_prop(l->props, &l->prop_count, 4, key, value);
}

int Graph_AddNode(Graph *g, const char *type, float x, float y) {
    GraphNodeDef d;
    if (!Graph_FindDef(g->kind, type, &d)) return -1;
    if (g->node_count == g->node_cap) {
        int cap = g->node_cap ? g->node_cap * 2 : 32;
        GraphNode *n = realloc(g->nodes, (size_t)cap * sizeof *n);
        if (!n) return -1;
        g->nodes = n;
        g->node_cap = cap;
    }
    GraphNode *n = &g->nodes[g->node_count++];
    memset(n, 0, sizeof *n);
    n->id = g->next_id++;
    copy(n->type, sizeof n->type, type);
    n->x = x;
    n->y = y;
    for (int i = 0; i < d.prop_count; i++) Graph_SetProp(n, d.props[i].key, d.props[i].value);
    return n->id;
}

void Graph_RemoveNode(Graph *g, int id) {
    for (int i = g->link_count - 1; i >= 0; i--)
        if (g->links[i].from == id || g->links[i].to == id) Graph_Disconnect(g, i);
    for (int i = 0; i < g->node_count; i++)
        if (g->nodes[i].id == id) { g->nodes[i] = g->nodes[--g->node_count]; break; }
}

void Graph_Disconnect(Graph *g, int i) {
    if (i < 0 || i >= g->link_count) return;
    memmove(&g->links[i], &g->links[i + 1], (size_t)(g->link_count - i - 1) * sizeof *g->links);   // keeps the order: it is a priority in animation graphs
    g->link_count--;
}

int Graph_LinkInto(const Graph *g, int to, const char *to_pin) {
    for (int i = 0; i < g->link_count; i++)
        if (g->links[i].to == to && strcmp(g->links[i].to_pin, to_pin) == 0) return i;
    return -1;
}

bool Graph_PinsFit(char out, char in) {
    if (out == '>' || in == '>') return out == in;
    if (out == 't' || in == 't') return out == in;
    return true;                       // any data value goes to any data input: Lua converts or fails with a message
}
#define kinds_fit Graph_PinsFit

bool Graph_Connect(Graph *g, int from, const char *from_pin, int to, const char *to_pin) {
    GraphNode *a = Graph_FindNode(g, from), *b = Graph_FindNode(g, to);
    if (!a || !b || from == to) return false;
    GraphNodeDef da, db;
    if (!Graph_NodeDef(g, a, &da) || !Graph_NodeDef(g, b, &db)) return false;
    const GraphPin *po = Graph_DefPin(&da, from_pin), *pi = Graph_DefPin(&db, to_pin);
    if (!po || !pi || !po->output || pi->output || !kinds_fit(po->kind, pi->kind)) return false;
    bool one_in = pi->kind != 't' && pi->kind != '>', one_out = po->kind == '>';
    for (int i = g->link_count - 1; i >= 0; i--) {
        GraphLink *l = &g->links[i];
        if (l->from == from && l->to == to && strcmp(l->from_pin, from_pin) == 0 && strcmp(l->to_pin, to_pin) == 0) return true;   // already there
        if ((one_in && l->to == to && strcmp(l->to_pin, to_pin) == 0) ||
            (one_out && l->from == from && strcmp(l->from_pin, from_pin) == 0)) Graph_Disconnect(g, i);
    }
    if (g->link_count == g->link_cap) {
        int cap = g->link_cap ? g->link_cap * 2 : 32;
        GraphLink *n = realloc(g->links, (size_t)cap * sizeof *n);
        if (!n) return false;
        g->links = n;
        g->link_cap = cap;
    }
    GraphLink *l = &g->links[g->link_count++];
    memset(l, 0, sizeof *l);
    l->from = from;
    l->to = to;
    copy(l->from_pin, sizeof l->from_pin, from_pin);
    copy(l->to_pin, sizeof l->to_pin, to_pin);
    return true;
}

GraphVar *Graph_FindVar(Graph *g, const char *name) {
    for (int i = 0; i < g->var_count; i++) if (strcmp(g->vars[i].name, name) == 0) return &g->vars[i];
    return NULL;
}

GraphVar *Graph_AddVar(Graph *g, const char *name, const char *type, const char *value) {
    GraphVar *v = Graph_FindVar(g, name);
    if (!v) {
        if (g->var_count >= GRAPH_MAX_VARS || !name || !name[0]) return NULL;
        v = &g->vars[g->var_count++];
    }
    copy(v->name, sizeof v->name, name);
    copy(v->type, sizeof v->type, type);
    copy(v->value, sizeof v->value, value);
    return v;
}

void Graph_RemoveVar(Graph *g, const char *name) {
    for (int i = 0; i < g->var_count; i++)
        if (strcmp(g->vars[i].name, name) == 0) { memmove(&g->vars[i], &g->vars[i + 1], (size_t)(g->var_count - i - 1) * sizeof *g->vars); g->var_count--; return; }
}

// ---------- JSON ----------

static void props_to_json(cJSON *obj, const GraphProp *p, int n) {
    for (int i = 0; i < n; i++) cJSON_AddStringToObject(obj, p[i].key, p[i].value);
}

char *Graph_ToJson(const Graph *g) {
    cJSON *doc = cJSON_CreateObject();
    cJSON_AddNumberToObject(doc, "format", GRAPH_FORMAT);
    cJSON_AddStringToObject(doc, "kind", g->kind == GRAPH_ANIM ? "animation" : g->kind == GRAPH_SHADER ? "shader" : "script");
    cJSON *vars = cJSON_AddArrayToObject(doc, "variables");
    for (int i = 0; i < g->var_count; i++) {
        cJSON *v = cJSON_CreateObject();
        cJSON_AddStringToObject(v, "name", g->vars[i].name);
        cJSON_AddStringToObject(v, "type", g->vars[i].type);
        cJSON_AddStringToObject(v, "value", g->vars[i].value);
        cJSON_AddItemToArray(vars, v);
    }
    cJSON *nodes = cJSON_AddArrayToObject(doc, "nodes");
    for (int i = 0; i < g->node_count; i++) {
        const GraphNode *n = &g->nodes[i];
        cJSON *o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "id", n->id);
        cJSON_AddStringToObject(o, "type", n->type);
        cJSON_AddNumberToObject(o, "x", n->x);
        cJSON_AddNumberToObject(o, "y", n->y);
        if (n->prop_count) props_to_json(cJSON_AddObjectToObject(o, "props"), n->props, n->prop_count);
        cJSON_AddItemToArray(nodes, o);
    }
    cJSON *links = cJSON_AddArrayToObject(doc, "links");
    for (int i = 0; i < g->link_count; i++) {
        const GraphLink *l = &g->links[i];
        cJSON *o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "from", l->from);
        cJSON_AddStringToObject(o, "from_pin", l->from_pin);
        cJSON_AddNumberToObject(o, "to", l->to);
        cJSON_AddStringToObject(o, "to_pin", l->to_pin);
        if (l->prop_count) props_to_json(cJSON_AddObjectToObject(o, "props"), l->props, l->prop_count);
        cJSON_AddItemToArray(links, o);
    }
    char *text = cJSON_Print(doc);
    cJSON_Delete(doc);
    return text;
}

static const char *str(const cJSON *o, const char *key) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : "";
}
static double num(const cJSON *o, const char *key, double fallback) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsNumber(v) ? v->valuedouble : fallback;
}

static void fail(char *err, size_t size, const char *why) { if (err && size) snprintf(err, size, "%s", why); }

Graph *Graph_FromJson(const char *json, GraphKind kind, char *err, size_t err_size) {
    fail(err, err_size, "");
    cJSON *doc = json ? cJSON_Parse(json) : NULL;
    if (!cJSON_IsObject(doc)) { cJSON_Delete(doc); fail(err, err_size, "not a graph file (not JSON)"); return NULL; }
    if (num(doc, "format", 0) > GRAPH_FORMAT) { cJSON_Delete(doc); fail(err, err_size, "this graph was made by a newer version"); return NULL; }
    Graph *g = Graph_New(kind);
    if (!g) { cJSON_Delete(doc); return NULL; }
    const cJSON *v;
    cJSON_ArrayForEach(v, cJSON_GetObjectItemCaseSensitive(doc, "variables"))
        Graph_AddVar(g, str(v, "name"), str(v, "type"), str(v, "value"));
    const cJSON *n;
    cJSON_ArrayForEach(n, cJSON_GetObjectItemCaseSensitive(doc, "nodes")) {
        if (g->node_count == g->node_cap) {
            int cap = g->node_cap ? g->node_cap * 2 : 32;
            GraphNode *nn = realloc(g->nodes, (size_t)cap * sizeof *nn);
            if (!nn) break;
            g->nodes = nn;
            g->node_cap = cap;
        }
        GraphNode *gn = &g->nodes[g->node_count++];
        memset(gn, 0, sizeof *gn);
        gn->id = (int)num(n, "id", 0);
        copy(gn->type, sizeof gn->type, str(n, "type"));
        gn->x = (float)num(n, "x", 0);
        gn->y = (float)num(n, "y", 0);
        const cJSON *p;
        cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(n, "props"))
            if (cJSON_IsString(p) && p->string) Graph_SetProp(gn, p->string, p->valuestring);
        if (gn->id >= g->next_id) g->next_id = gn->id + 1;
    }
    const cJSON *l;
    cJSON_ArrayForEach(l, cJSON_GetObjectItemCaseSensitive(doc, "links")) {
        if (g->link_count == g->link_cap) {
            int cap = g->link_cap ? g->link_cap * 2 : 32;
            GraphLink *nl = realloc(g->links, (size_t)cap * sizeof *nl);
            if (!nl) break;
            g->links = nl;
            g->link_cap = cap;
        }
        GraphLink *gl = &g->links[g->link_count];
        memset(gl, 0, sizeof *gl);
        gl->from = (int)num(l, "from", 0);
        gl->to = (int)num(l, "to", 0);
        copy(gl->from_pin, sizeof gl->from_pin, str(l, "from_pin"));
        copy(gl->to_pin, sizeof gl->to_pin, str(l, "to_pin"));
        if (!Graph_FindNode(g, gl->from) || !Graph_FindNode(g, gl->to)) continue;      // a link to a node that is gone
        const cJSON *p;
        cJSON_ArrayForEach(p, cJSON_GetObjectItemCaseSensitive(l, "props"))
            if (cJSON_IsString(p) && p->string) Graph_SetLinkProp(gl, p->string, p->valuestring);
        g->link_count++;
    }
    cJSON_Delete(doc);
    return g;
}

Graph *Graph_Load(const char *path, char *err, size_t err_size) {
    char *text = VirtualFiles_Exists(path) ? VirtualFiles_ReadText(path) : NULL;
    if (!text) { fail(err, err_size, "could not read the file"); return NULL; }
    Graph *g = Graph_FromJson(text, Graph_KindOfPath(path), err, err_size);
    VirtualFiles_Free(text);
    return g;
}

bool Graph_Save(const Graph *g, const char *path) {
    char *text = Graph_ToJson(g);
    if (!text) return false;
    FILE *f = fopen(path, "wb");
    bool ok = f && fputs(text, f) >= 0 && fputc('\n', f) != EOF;
    if (f && fclose(f) != 0) ok = false;
    if (!ok) Log_Error("Graph: cannot write %s", path);
    free(text);
    return ok;
}

// ---------- Copy and paste ----------

static GraphNode *append_node(Graph *g, const GraphNode *like, int id) {
    if (g->node_count == g->node_cap) {
        int cap = g->node_cap ? g->node_cap * 2 : 32;
        GraphNode *n = realloc(g->nodes, (size_t)cap * sizeof *n);
        if (!n) return NULL;
        g->nodes = n;
        g->node_cap = cap;
    }
    GraphNode *n = &g->nodes[g->node_count++];
    *n = *like;
    n->id = id;
    if (id >= g->next_id) g->next_id = id + 1;
    return n;
}

static bool append_link(Graph *g, const GraphLink *like, int from, int to) {
    if (g->link_count == g->link_cap) {
        int cap = g->link_cap ? g->link_cap * 2 : 32;
        GraphLink *n = realloc(g->links, (size_t)cap * sizeof *n);
        if (!n) return false;
        g->links = n;
        g->link_cap = cap;
    }
    GraphLink *l = &g->links[g->link_count++];
    *l = *like;
    l->from = from;
    l->to = to;
    return true;
}

char *Graph_CopyNodes(const Graph *g, const int *ids, int count) {
    Graph *t = Graph_New(g->kind);
    if (!t) return NULL;
    for (int i = 0; i < count; i++) {
        const GraphNode *n = Graph_FindNode(g, ids[i]);
        if (n && !Graph_FindNode(t, n->id)) append_node(t, n, n->id);
    }
    for (int i = 0; i < g->link_count; i++) {
        const GraphLink *l = &g->links[i];
        if (Graph_FindNode(t, l->from) && Graph_FindNode(t, l->to)) append_link(t, l, l->from, l->to);
    }
    char *json = t->node_count ? Graph_ToJson(t) : NULL;
    Graph_Free(t);
    return json;
}

int Graph_PasteNodes(Graph *g, const char *json, float dx, float dy, int *new_ids, int max) {
    if (!json || json[0] != '{') return 0;
    cJSON *doc = cJSON_Parse(json);
    const char *want = g->kind == GRAPH_ANIM ? "animation" : g->kind == GRAPH_SHADER ? "shader" : "script";
    bool ok = cJSON_IsObject(doc) && strcmp(str(doc, "kind"), want) == 0 && cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(doc, "nodes"));
    cJSON_Delete(doc);
    if (!ok) return 0;
    Graph *t = Graph_FromJson(json, g->kind, NULL, 0);
    if (!t) return 0;
    int *map = malloc((size_t)(t->node_count + 1) * 2 * sizeof *map);       // old id, new id pairs
    int added = 0;
    for (int i = 0; map && i < t->node_count; i++) {
        GraphNode *n = append_node(g, &t->nodes[i], g->next_id);
        if (!n) break;
        n->x += dx;
        n->y += dy;
        map[added * 2] = t->nodes[i].id;
        map[added * 2 + 1] = n->id;
        if (new_ids && added < max) new_ids[added] = n->id;
        added++;
    }
    for (int i = 0; map && i < t->link_count; i++) {
        int from = 0, to = 0;
        for (int k = 0; k < added; k++) {
            if (map[k * 2] == t->links[i].from) from = map[k * 2 + 1];
            if (map[k * 2] == t->links[i].to) to = map[k * 2 + 1];
        }
        if (from && to) append_link(g, &t->links[i], from, to);
    }
    free(map);
    Graph_Free(t);
    return added;
}
