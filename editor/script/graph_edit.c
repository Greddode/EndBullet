#include "script/graph_edit.h"
#include "undo/command.h"
#include "app/editor.h"
#include "assets/material_preview.h"
#include "engine/log.h"
#include "engine/material.h"
#include "engine/script.h"
#include "lua.h"
#include "lauxlib.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The open graphs (graph_edit.h): loading and saving, undo as snapshots of the graph's
// text, and the compile check of visual scripts.

#if defined(RLC_HLSL)
    #define SHADER_HLSL true
#else
    #define SHADER_HLSL false
#endif

static GraphDoc docs[GRAPH_DOCS_MAX];
static int count;
static double next_poll;

int GraphEdit_Count(void) { return count; }
GraphDoc *GraphEdit_At(int i) { return i >= 0 && i < count ? &docs[i] : NULL; }

int GraphEdit_Find(const char *rel) {
    for (int i = 0; i < count; i++) if (strcmp(docs[i].rel, rel) == 0) return i;
    return -1;
}

static char *dup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

static const char *full_path(const GraphDoc *d) { return Project_Path(&ed.project, d->rel); }

const char *GraphEdit_IssueAt(const GraphDoc *d, int node) {
    for (int i = 0; i < d->issue_count; i++) if (d->issues[i].node == node) return d->issues[i].message;
    return NULL;
}

void GraphEdit_WarnBeforePlay(void) {
    for (int i = 0; i < count; i++) {
        const GraphDoc *d = &docs[i];
        if (d->graph->kind != GRAPH_SCRIPT) continue;
        for (int k = 0; k < d->issue_count; k++) Log_Warning("Graph %s, node %d: %s", d->rel, d->issues[k].node, d->issues[k].message);
        if (d->error[0]) Log_Warning("Graph %s does not compile: %s", d->rel, d->error);
    }
}

void GraphEdit_Copy(GraphDoc *d, bool cut) {
    if (!d->selected_count) return;
    char *json = Graph_CopyNodes(d->graph, d->selected, d->selected_count);
    if (!json) return;
    SetClipboardText(json);
    free(json);
    if (cut) GraphEdit_DeleteSelected(d);
}

void GraphEdit_Paste(GraphDoc *d, float x, float y) {
    const char *text = GetClipboardText();
    int ids[GRAPH_SELECT_MAX];
    if (!text || text[0] != '{') return;
    // the group lands with its top left corner at (x, y)
    char *copy = malloc(strlen(text) + 1);
    if (!copy) return;
    strcpy(copy, text);
    Graph *probe = Graph_FromJson(copy, d->graph->kind, NULL, 0);
    float min_x = 1e9f, min_y = 1e9f;
    for (int i = 0; probe && i < probe->node_count; i++) {
        if (probe->nodes[i].x < min_x) min_x = probe->nodes[i].x;
        if (probe->nodes[i].y < min_y) min_y = probe->nodes[i].y;
    }
    Graph_Free(probe);
    int n = Graph_PasteNodes(d->graph, copy, min_x < 1e8f ? x - min_x : 0, min_y < 1e8f ? y - min_y : 0, ids, GRAPH_SELECT_MAX);
    free(copy);
    if (!n) return;
    d->selected_count = 0;
    for (int i = 0; i < n; i++) GraphEdit_Select(d, ids[i], true);
    GraphEdit_Commit(d, false);
}

void GraphEdit_Recheck(GraphDoc *d) {
    d->error[0] = 0;
    d->error_node = 0;
    d->issue_count = d->graph->kind == GRAPH_SCRIPT ? Graph_Validate(d->graph, d->issues, 32) : 0;
    if (d->graph->kind == GRAPH_ANIM) return;
    if (d->graph->kind == GRAPH_SHADER) {
        char *text = Graph_CompileShader(d->graph, SHADER_HLSL, d->error, sizeof d->error);
        if (text && (!d->shader || strcmp(text, d->shader) != 0)) {
            free(d->shader);
            d->shader = text;
            d->shader_at = GetTime();
        } else free(text);
    } else free(Graph_CompileLua(d->graph, NULL, d->error, sizeof d->error));
    if (!d->error[0]) return;
    if (sscanf(d->error, "node %d", &d->error_node) != 1) d->error_node = 0;
}

static bool load_into(GraphDoc *d, bool report) {
    char err[160];
    int size = 0;
    unsigned char *data = FileExists(full_path(d)) ? LoadFileData(full_path(d), &size) : NULL;
    if (!data) { if (report) Log_Error("Graph: cannot read %s", d->rel); return false; }
    char *text = malloc((size_t)size + 1);
    if (!text) { UnloadFileData(data); return false; }
    memcpy(text, data, (size_t)size);
    text[size] = 0;
    UnloadFileData(data);
    Graph *g = Graph_FromJson(text, Graph_KindOfPath(d->rel), err, sizeof err);
    if (!g) {
        if (report) Log_Error("Graph: %s: %s", d->rel, err);
        free(text);
        return false;
    }
    free(text);
    Graph_Free(d->graph);
    d->graph = g;
    free(d->saved);
    d->saved = Graph_ToJson(g);                  // kept in the one form Graph_ToJson writes, to compare with
    free(d->committed);
    d->committed = Graph_ToJson(g);
    d->selected_count = 0;
    d->selected_link = -1;
    GraphEdit_Recheck(d);
    return true;
}

int GraphEdit_Open(const char *rel) {
    int i = GraphEdit_Find(rel);
    if (i >= 0) { docs[i].shown = true; return i; }
    if (count == GRAPH_DOCS_MAX) {                         // make room: a closed tab with nothing unsaved
        for (int k = 0; k < count; k++)
            if (!docs[k].shown && !GraphEdit_Modified(&docs[k])) {
                Graph_Free(docs[k].graph); free(docs[k].committed); free(docs[k].saved); free(docs[k].shader);
                docs[k] = docs[--count];
                break;
            }
        if (count == GRAPH_DOCS_MAX) { Log_Warning("Graph: too many graphs open (%d); close one first", GRAPH_DOCS_MAX); return -1; }
    }
    GraphDoc *d = &docs[count];
    memset(d, 0, sizeof *d);
    snprintf(d->rel, sizeof d->rel, "%s", rel);
    d->selected_link = -1;
    d->zoom = 1.0f;
    if (!load_into(d, true)) return -1;
    float min_x = 1e9f, min_y = 1e9f;                     // the view starts at the top left of what is there
    for (int k = 0; k < d->graph->node_count; k++) {
        if (d->graph->nodes[k].x < min_x) min_x = d->graph->nodes[k].x;
        if (d->graph->nodes[k].y < min_y) min_y = d->graph->nodes[k].y;
    }
    d->pan_x = d->graph->node_count ? 40 - min_x : 40;
    d->pan_y = d->graph->node_count ? 40 - min_y : 40;
    d->shown = true;
    return count++;
}

void GraphEdit_Close(int i) { if (i >= 0 && i < count) docs[i].shown = false; }

void GraphEdit_CloseAll(void) {
    for (int i = 0; i < count; i++) { Graph_Free(docs[i].graph); free(docs[i].committed); free(docs[i].saved); free(docs[i].shader); }
    count = 0;
}

bool GraphEdit_Modified(const GraphDoc *d) {
    if (!d->graph) return false;
    char *now = Graph_ToJson(d->graph);
    bool changed = !now || !d->saved || strcmp(now, d->saved) != 0;
    free(now);
    return changed;
}

bool GraphEdit_AnyModified(void) {
    for (int i = 0; i < count; i++) if (GraphEdit_Modified(&docs[i])) return true;
    return false;
}

bool GraphEdit_Save(GraphDoc *d) {
    if (!Graph_Save(d->graph, full_path(d))) return false;
    free(d->saved);
    d->saved = Graph_ToJson(d->graph);
    Log_Info("Saved %s", d->rel);
    return true;
}

bool GraphEdit_SaveAll(void) {
    bool ok = true;
    for (int i = 0; i < count; i++) if (GraphEdit_Modified(&docs[i])) ok &= GraphEdit_Save(&docs[i]);
    return ok;
}

void GraphEdit_ShowShaders(void) {
    for (int i = 0; i < count; i++) {
        GraphDoc *d = &docs[i];
        if (!d->shader || d->shader_at == 0 || GetTime() - d->shader_at < 0.25) continue;     // building takes a moment: not at every key
        d->shader_at = 0;
        if (!Material_ShowShader(ed.project.root, d->rel, d->shader) && !d->error[0])
            snprintf(d->error, sizeof d->error, "The graphics driver does not take this shader (an expression of yours?): see the Log.");
        MaterialPreview_Changed();
    }
}

// ---------- Undo ----------

typedef struct { char rel[256]; char *before, *after; } GraphChange;

static void apply(const char *rel, const char *text) {
    int i = GraphEdit_Find(rel);
    if (i < 0) return;
    GraphDoc *d = &docs[i];
    Graph *g = Graph_FromJson(text, d->graph->kind, NULL, 0);
    if (!g) return;
    Graph_Free(d->graph);
    d->graph = g;
    free(d->committed);
    d->committed = dup(text);
    d->selected_count = 0;
    d->selected_link = -1;
    GraphEdit_Recheck(d);
}

static bool change_redo(void *p) { GraphChange *c = p; apply(c->rel, c->after); return true; }
static void change_undo(void *p) { GraphChange *c = p; apply(c->rel, c->before); }
static bool change_merge(void *p, const void *next) {
    GraphChange *c = p;
    const GraphChange *n = next;
    if (strcmp(c->rel, n->rel) != 0) return false;
    char *after = dup(n->after);
    if (!after) return false;
    free(c->after);
    c->after = after;
    return true;
}
static void change_free(void *p) { GraphChange *c = p; free(c->before); free(c->after); }
static long long change_bytes(const void *p) { const GraphChange *c = p; return (long long)(strlen(c->before) + strlen(c->after)); }
static const CommandType change_cmd = { "Edit graph", NULL, change_redo, change_undo, change_merge, change_free, change_bytes };

void GraphEdit_Commit(GraphDoc *d, bool join) {
    char *now = Graph_ToJson(d->graph);
    if (!now) return;
    if (d->committed && strcmp(d->committed, now) == 0) { free(now); return; }
    GraphChange c;
    snprintf(c.rel, sizeof c.rel, "%s", d->rel);
    c.before = d->committed ? d->committed : dup("{}");
    c.after = dup(now);
    d->committed = now;
    if (c.after) Command_Record(&change_cmd, &c, sizeof c, join);
    else free(c.before);
    Editor_MarkDirty();
    GraphEdit_Recheck(d);
}

// ---------- Selection ----------

bool GraphEdit_IsSelected(const GraphDoc *d, int node) {
    for (int i = 0; i < d->selected_count; i++) if (d->selected[i] == node) return true;
    return false;
}

void GraphEdit_Select(GraphDoc *d, int node, bool add) {
    d->selected_link = -1;
    if (!add) d->selected_count = 0;
    if (node <= 0 || GraphEdit_IsSelected(d, node)) return;
    if (d->selected_count < GRAPH_SELECT_MAX) d->selected[d->selected_count++] = node;
}

void GraphEdit_DeleteSelected(GraphDoc *d) {
    if (d->selected_link >= 0) Graph_Disconnect(d->graph, d->selected_link);
    d->selected_link = -1;
    for (int i = 0; i < d->selected_count; i++) Graph_RemoveNode(d->graph, d->selected[i]);
    d->selected_count = 0;
    GraphEdit_Commit(d, false);
}

// ---------- Files ----------

bool GraphEdit_New(GraphKind kind, char *rel, size_t size) {
    if (!ed.has_project) return false;
    const char *folder = "assets/graphs", *name = kind == GRAPH_ANIM ? "Animation" : kind == GRAPH_SHADER ? "Shader" : "Graph";
    const char *ext = kind == GRAPH_ANIM ? ANIMGRAPH_EXT : kind == GRAPH_SHADER ? SHADERGRAPH_EXT : GRAPH_EXT;
    MakeDirectory(Project_Path(&ed.project, "assets"));
    MakeDirectory(Project_Path(&ed.project, folder));
    for (int i = 1; i < 1000; i++) {
        if (i == 1) snprintf(rel, size, "%s/%s%s", folder, name, ext);
        else snprintf(rel, size, "%s/%s%d%s", folder, name, i, ext);
        if (!FileExists(Project_Path(&ed.project, rel))) break;
    }
    Graph *g = Graph_New(kind);
    if (!g) return false;
    if (kind == GRAPH_SCRIPT) {
        int upd = Graph_AddNode(g, "event.update", 40, 40);
        int pr = Graph_AddNode(g, "log.print", 300, 40);
        Graph_SetProp(Graph_FindNode(g, pr), "text", "Hello from a graph");
        Graph_Connect(g, upd, "then", pr, "in");
    } else if (kind == GRAPH_SHADER) {
        int colour = Graph_AddNode(g, "mat.values", 40, 40);
        int noise = Graph_AddNode(g, "pat.noise", 40, 240);
        int mix = Graph_AddNode(g, "math.lerp", 320, 40);
        int out = Graph_AddNode(g, "out.surface", 600, 40);
        Graph_SetProp(Graph_FindNode(g, colour), "name", "Colour");
        Graph_SetProp(Graph_FindNode(g, colour), "value", "0.85,0.45,0.2,1");
        Graph_SetProp(Graph_FindNode(g, noise), "position", "world");
        Graph_SetProp(Graph_FindNode(g, mix), "b", "0.1,0.1,0.12");
        Graph_Connect(g, colour, "rgb", mix, "a");
        Graph_Connect(g, noise, "value", mix, "t");
        Graph_Connect(g, mix, "r", out, "albedo");
    } else {
        int entry = Graph_AddNode(g, "anim.entry", 40, 60);
        int idle = Graph_AddNode(g, "anim.state", 300, 40);
        Graph_SetProp(Graph_FindNode(g, idle), "clip", "idle");
        Graph_Connect(g, entry, "out", idle, "in");
    }
    bool ok = Graph_Save(g, Project_Path(&ed.project, rel));
    Graph_Free(g);
    return ok;
}

bool GraphEdit_ExportLua(GraphDoc *d, char *rel, size_t size) {
    if (d->graph->kind != GRAPH_SCRIPT) return false;
    char err[256];
    char *code = Graph_CompileLua(d->graph, NULL, err, sizeof err);
    if (!code) { Log_Error("Graph: %s: %s", d->rel, err); return false; }
    snprintf(rel, size, "%s", d->rel);
    char *dot = strrchr(rel, '.');
    if (dot) strcpy(dot, ".lua");
    FILE *f = fopen(Project_Path(&ed.project, rel), "wb");
    bool ok = f && fputs(code, f) >= 0;
    if (f && fclose(f) != 0) ok = false;
    free(code);
    if (ok) Log_Info("Wrote %s", rel);
    return ok;
}

void GraphEdit_Moved(const char *from, const char *to) {
    size_t n = strlen(from);
    for (int i = 0; i < count; i++) {
        if (strncmp(docs[i].rel, from, n) != 0 || (docs[i].rel[n] != 0 && docs[i].rel[n] != '/')) continue;
        char moved[256];
        snprintf(moved, sizeof moved, "%s%s", to, docs[i].rel + n);
        snprintf(docs[i].rel, sizeof docs[i].rel, "%s", moved);
    }
}

void GraphEdit_Poll(void) {
    if (GetTime() < next_poll) return;
    next_poll = GetTime() + 1.0;
    for (int i = 0; i < count; i++) {
        GraphDoc *d = &docs[i];
        if (!FileExists(full_path(d)) || GraphEdit_Modified(d)) continue;     // edited here: ours wins until saved
        int size = 0;
        unsigned char *data = LoadFileData(full_path(d), &size);
        if (!data) continue;
        char *text = malloc((size_t)size + 1);
        if (text) { memcpy(text, data, (size_t)size); text[size] = 0; }
        UnloadFileData(data);
        Graph *g = text ? Graph_FromJson(text, d->graph->kind, NULL, 0) : NULL;
        char *canon = g ? Graph_ToJson(g) : NULL;
        bool same = !canon || (d->saved && strcmp(canon, d->saved) == 0);
        free(canon);
        Graph_Free(g);
        free(text);
        if (!same) load_into(d, false);
    }
}

// ---------- Breakpoints ----------

static GraphBreak hit;
static bool       hit_valid;

bool GraphEdit_HasBreakpoint(const GraphDoc *d, int node) {
    for (int i = 0; i < d->breakpoint_count; i++) if (d->breakpoints[i] == node) return true;
    return false;
}

void GraphEdit_ToggleBreakpoint(GraphDoc *d, int node) {
    for (int i = 0; i < d->breakpoint_count; i++)
        if (d->breakpoints[i] == node) { d->breakpoints[i] = d->breakpoints[--d->breakpoint_count]; return; }
    if (d->breakpoint_count < GRAPH_BREAK_MAX) d->breakpoints[d->breakpoint_count++] = node;
    else Log_Warning("Graph: at most %d breakpoints per graph", GRAPH_BREAK_MAX);
}

const GraphBreak *GraphEdit_Break(void) { return hit_valid ? &hit : NULL; }
void GraphEdit_ClearBreak(void) { hit_valid = false; }

// GraphBreakpoints[<file>] = { [node] = true }, the table the compiled scripts look in
void GraphEdit_SyncBreakpoints(ScriptVM *vm) {
    if (!vm) return;
    lua_State *L = ScriptVM_Lua(vm);
    int top = lua_gettop(L);
    lua_newtable(L);
    for (int i = 0; i < count; i++) {
        if (!docs[i].breakpoint_count) continue;
        lua_newtable(L);
        for (int k = 0; k < docs[i].breakpoint_count; k++) { lua_pushboolean(L, 1); lua_rawseti(L, -2, docs[i].breakpoints[k]); }
        lua_setfield(L, -2, Project_Path(&ed.project, docs[i].rel));
    }
    lua_setglobal(L, "GraphBreakpoints");
    lua_settop(L, top);
}

// A value as the panel shows it: numbers short, vectors as (x, y, z)
static void show_value(lua_State *L, int idx, char *out, size_t size) {
    idx = lua_absindex(L, idx);
    if (lua_type(L, idx) == LUA_TNUMBER) { snprintf(out, size, "%.4g", lua_tonumber(L, idx)); return; }
    if (lua_type(L, idx) == LUA_TSTRING) { snprintf(out, size, "\"%.50s\"", lua_tostring(L, idx)); return; }
    if (lua_istable(L, idx) || lua_isuserdata(L, idx)) {
        double v[3] = { 0 };
        bool vec = true;
        static const char *f[3] = { "x", "y", "z" };
        for (int i = 0; i < 3; i++) {
            lua_getfield(L, idx, f[i]);
            if (lua_isnumber(L, -1)) v[i] = lua_tonumber(L, -1);
            else if (i < 2) vec = false;
            lua_pop(L, 1);
        }
        if (vec) { snprintf(out, size, "(%.3g, %.3g, %.3g)", v[0], v[1], v[2]); return; }
    }
    size_t n;
    const char *s = luaL_tolstring(L, idx, &n);
    snprintf(out, size, "%s", s);
    lua_pop(L, 1);
}

static void read_table(lua_State *L, int idx, bool vars) {
    idx = lua_absindex(L, idx);
    if (!lua_istable(L, idx)) return;
    lua_pushnil(L);
    while (lua_next(L, idx)) {
        if (hit.count < 32 && lua_type(L, -2) == LUA_TSTRING) {
            snprintf(hit.name[hit.count], sizeof hit.name[0], "%s", lua_tostring(L, -2));
            show_value(L, -1, hit.value[hit.count], sizeof hit.value[0]);
            hit.is_var[hit.count++] = vars;
        }
        lua_pop(L, 1);
    }
}

bool GraphEdit_PollBreak(ScriptVM *vm) {
    if (!vm) return false;
    lua_State *L = ScriptVM_Lua(vm);
    int top = lua_gettop(L);
    bool found = false;
    if (lua_getglobal(L, "GraphBreakHit") == LUA_TTABLE) {
        memset(&hit, 0, sizeof hit);
        lua_getfield(L, -1, "file");
        const char *file = lua_tostring(L, -1);
        for (int i = 0; file && i < count; i++)
            if (strcmp(file, Project_Path(&ed.project, docs[i].rel)) == 0) snprintf(hit.rel, sizeof hit.rel, "%.255s", docs[i].rel);
        lua_pop(L, 1);
        lua_getfield(L, -1, "id");
        hit.node = (int)lua_tointeger(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, -1, "values");
        read_table(L, -1, false);
        lua_pop(L, 1);
        lua_getfield(L, -1, "vars");
        read_table(L, -1, true);
        lua_pop(L, 1);
        found = hit.rel[0] && hit.node;
        hit_valid = found;
        lua_pushnil(L);
        lua_setglobal(L, "GraphBreakHit");
    }
    lua_settop(L, top);
    if (found) {
        int i = GraphEdit_Open(hit.rel);
        if (i >= 0) { docs[i].selected_count = 0; GraphEdit_Select(&docs[i], hit.node, false); }
        NkGraph_Open(hit.rel);
        Log_Info("Paused at a breakpoint in %s (node %d)", hit.rel, hit.node);
    }
    return found;
}
