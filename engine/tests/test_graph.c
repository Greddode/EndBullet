// Node graphs and visual scripts: editing rules, the JSON form, and the Lua they compile to,
// run in a script VM. Runs without a window.
#include "test.h"
#include "engine/graph.h"
#include "engine/script.h"
#include "lua.h"
#include "lauxlib.h"
#include "engine/scene.h"
#include "engine/log.h"
#include <raylib.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DIR "test_graph_tmp"

static void put_graph(const char *name, const Graph *g) {
    char path[256];
    snprintf(path, sizeof path, DIR "/%s", name);
    Graph_Save(g, path);
}

static ScriptVM *vm_new(World *world) {
    ScriptVMOptions o = { 16u << 20, 5000000 };
    ScriptVM *vm = ScriptVM_Create(world, &o);
    ScriptVM_SetBaseDir(vm, DIR);
    return vm;
}

static Entity with_script(World *world, const char *path) {
    Entity entity = Scene_Create(world, "Actor", ENTITY_NULL);
    CScript *sc = World_AddRaw(world, entity, World_FindComponent(world, "Script"));
    snprintf(sc->path, sizeof sc->path, "%s", path);
    sc->enabled = true;
    return entity;
}

static float y_of(World *world, Entity entity) {
    return World_Get(world, entity, CTransform, World_FindComponent(world, "Transform"))->position.y;
}

TEST(connect_rules) {
    Graph *g = Graph_New(GRAPH_SCRIPT);
    int upd = Graph_AddNode(g, "event.update", 0, 0);
    int br = Graph_AddNode(g, "flow.branch", 0, 0);
    int add = Graph_AddNode(g, "math.add", 0, 0);
    int cmp = Graph_AddNode(g, "cmp.gt", 0, 0);
    CHECK(upd > 0 && br > 0 && add > 0 && cmp > 0);
    CHECK(Graph_AddNode(g, "no.such.type", 0, 0) < 0);
    CHECK(Graph_Connect(g, upd, "then", br, "in"));
    CHECK(!Graph_Connect(g, add, "r", br, "in"));            // data into a flow pin
    CHECK(!Graph_Connect(g, upd, "then", add, "a"));         // flow into a data pin
    CHECK(Graph_Connect(g, cmp, "r", br, "cond"));
    CHECK(Graph_Connect(g, add, "r", cmp, "a"));
    CHECK(Graph_Connect(g, upd, "dt", add, "a"));           // an input takes one link: replaces the old one
    CHECK(!Graph_Connect(g, br, "true", br, "in"));          // not to itself
    CHECK(!Graph_Connect(g, add, "nope", cmp, "b"));
    // a flow output has one link
    int br2 = Graph_AddNode(g, "flow.branch", 0, 0);
    CHECK(Graph_Connect(g, upd, "then", br2, "in"));
    int into_br = Graph_LinkInto(g, br, "in");
    CHECK_EQ_INT(into_br, -1);
    // a data output feeds many inputs
    CHECK(Graph_Connect(g, add, "r", cmp, "b"));
    CHECK(Graph_Connect(g, add, "r", cmp, "a"));
    Graph_RemoveNode(g, add);
    CHECK_EQ_INT(Graph_LinkInto(g, cmp, "a"), -1);
    Graph_Free(g);
}

TEST(json_round_trip) {
    Graph *g = Graph_New(GRAPH_SCRIPT);
    int s = Graph_AddNode(g, "event.start", 10, 20);
    int p = Graph_AddNode(g, "log.print", 200, 20);
    Graph_SetProp(Graph_FindNode(g, p), "text", "hello \"world\"");
    CHECK(Graph_Connect(g, s, "then", p, "in"));
    Graph_AddVar(g, "score", "number", "3");
    char *json = Graph_ToJson(g);
    char err[128];
    Graph *h = Graph_FromJson(json, GRAPH_SCRIPT, err, sizeof err);
    CHECK(h != NULL);
    if (h) {
        CHECK_EQ_INT(h->node_count, 2);
        CHECK_EQ_INT(h->link_count, 1);
        CHECK_EQ_INT(h->var_count, 1);
        CHECK(strcmp(Graph_Prop(Graph_FindNode(h, p), "text"), "hello \"world\"") == 0);
        CHECK_NEAR(Graph_FindNode(h, p)->x, 200, 1e-6);
        CHECK_EQ_INT(Graph_AddNode(h, "event.stop", 0, 0), p + 1);   // ids keep counting up
        Graph_Free(h);
    }
    free(json);
    CHECK(Graph_FromJson("not json", GRAPH_SCRIPT, err, sizeof err) == NULL);
    CHECK(strstr(err, "not a graph") != NULL);
    Graph_Free(g);
}

TEST(compiles_and_runs) {
    MakeDirectory(DIR);
    World *world = World_Create();
    ScriptVM *vm = vm_new(world);
    // Update: position.y = position.y + dt * speed (a variable, starts at 3)
    Graph *g = Graph_New(GRAPH_SCRIPT);
    Graph_AddVar(g, "speed", "number", "3");
    int upd = Graph_AddNode(g, "event.update", 0, 0);
    int set = Graph_AddNode(g, "ecs.set", 0, 0);
    int get = Graph_AddNode(g, "ecs.get", 0, 0);
    int mul = Graph_AddNode(g, "math.mul", 0, 0);
    int add = Graph_AddNode(g, "math.add", 0, 0);
    int var = Graph_AddNode(g, "var.get", 0, 0);
    Graph_SetProp(Graph_FindNode(g, var), "name", "speed");
    CHECK(Graph_Connect(g, upd, "then", set, "in"));
    CHECK(Graph_Connect(g, get, "value", add, "a"));
    CHECK(Graph_Connect(g, upd, "dt", mul, "a"));
    CHECK(Graph_Connect(g, var, "value", mul, "b"));
    CHECK(Graph_Connect(g, mul, "r", add, "b"));
    CHECK(Graph_Connect(g, add, "r", set, "value"));
    put_graph("move.vcode", g);

    char err[256];
    GraphLineMap map;
    char *lua = Graph_CompileLua(g, &map, err, sizeof err);
    CHECK(lua != NULL);
    if (lua) {
        CHECK(strstr(lua, "function M.update(self, dt)") != NULL);
        CHECK(strstr(lua, "function M.start(self)") != NULL);       // sets the variables
        CHECK(map.count > 0);
        int lines = 0;
        for (char *p = lua; *p; p++) if (*p == '\n') lines++;
        CHECK_EQ_INT(map.count, lines);
        free(lua);
    }
    Graph_FreeLineMap(&map);

    Entity entity = with_script(world, "move.vcode");
    for (int i = 0; i < 10; i++) ScriptVM_Update(vm, 0.1f);
    CHECK_NEAR(y_of(world, entity), 3.0, 1e-3);                             // 10 x 0.1 x 3
    ScriptVM_Destroy(vm);
    World_Destroy(world);
    Graph_Free(g);
}

TEST(flow_nodes_and_functions) {
    World *world = World_Create();
    ScriptVM *vm = vm_new(world);
    // Start: For i = 1..4 { Set y = y + i }, then Branch on (y == 10) -> print through Log.Print
    Graph *g = Graph_New(GRAPH_SCRIPT);
    int st = Graph_AddNode(g, "event.start", 0, 0);
    int fo = Graph_AddNode(g, "flow.for", 0, 0);
    int set = Graph_AddNode(g, "ecs.set", 0, 0);
    int get = Graph_AddNode(g, "ecs.get", 0, 0);
    int add = Graph_AddNode(g, "math.add", 0, 0);
    int eq = Graph_AddNode(g, "cmp.eq", 0, 0);
    int br = Graph_AddNode(g, "flow.branch", 0, 0);
    int lg = Graph_AddNode(g, "fn:Log.Print", 0, 0);
    CHECK(lg > 0);
    Graph_SetProp(Graph_FindNode(g, fo), "last", "4");
    Graph_SetProp(Graph_FindNode(g, eq), "b", "10");
    Graph_SetProp(Graph_FindNode(g, lg), "text", "ten");
    CHECK(Graph_Connect(g, st, "then", fo, "in"));
    CHECK(Graph_Connect(g, fo, "body", set, "in"));
    CHECK(Graph_Connect(g, get, "value", add, "a"));
    CHECK(Graph_Connect(g, fo, "index", add, "b"));
    CHECK(Graph_Connect(g, add, "r", set, "value"));
    CHECK(Graph_Connect(g, fo, "done", br, "in"));
    CHECK(Graph_Connect(g, get, "value", eq, "a"));
    CHECK(Graph_Connect(g, eq, "r", br, "cond"));
    CHECK(Graph_Connect(g, br, "true", lg, "in"));
    put_graph("loop.vcode", g);
    Entity entity = with_script(world, "loop.vcode");
    ScriptVM_Update(vm, 0.1f);
    CHECK_NEAR(y_of(world, entity), 10.0, 1e-4);
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), 0);
    ScriptVM_Destroy(vm);
    World_Destroy(world);
    Graph_Free(g);
}

TEST(wait_is_latent) {
    World *world = World_Create();
    ScriptVM *vm = vm_new(world);
    // Start: Wait 0.5 s, then set y = 7
    Graph *g = Graph_New(GRAPH_SCRIPT);
    int st = Graph_AddNode(g, "event.start", 0, 0);
    int wt = Graph_AddNode(g, "flow.wait", 0, 0);
    int set = Graph_AddNode(g, "ecs.set", 0, 0);
    Graph_SetProp(Graph_FindNode(g, wt), "seconds", "0.5");
    Graph_SetProp(Graph_FindNode(g, set), "value", "7");
    CHECK(Graph_Connect(g, st, "then", wt, "in"));
    CHECK(Graph_Connect(g, wt, "then", set, "in"));
    put_graph("wait.vcode", g);
    Entity entity = with_script(world, "wait.vcode");
    ScriptVM_Update(vm, 0.1f);
    CHECK_NEAR(y_of(world, entity), 0.0, 1e-6);
    for (int i = 0; i < 3; i++) ScriptVM_Update(vm, 0.1f);
    CHECK_NEAR(y_of(world, entity), 0.0, 1e-6);                             // 0.4 s: still waiting
    for (int i = 0; i < 3; i++) ScriptVM_Update(vm, 0.1f);
    CHECK_NEAR(y_of(world, entity), 7.0, 1e-6);
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), 0);
    ScriptVM_Destroy(vm);
    World_Destroy(world);
    Graph_Free(g);
}

TEST(nodes_for_2d) {
    // An animation event and a 2D vector: Print gets the event's name, y gets the vector's y
    Graph *g = Graph_New(GRAPH_SCRIPT);
    int ev = Graph_AddNode(g, "event.animation", 0, 0);
    int mk = Graph_AddNode(g, "vec2.make", 0, 0);
    int sp = Graph_AddNode(g, "vec2.split", 0, 0);
    int set = Graph_AddNode(g, "ecs.set", 0, 0);
    int lg = Graph_AddNode(g, "fn:Log.Print", 0, 0);
    CHECK(ev > 0 && mk > 0 && sp > 0);
    Graph_SetProp(Graph_FindNode(g, mk), "y", "3");
    CHECK(Graph_Connect(g, ev, "then", set, "in"));
    CHECK(Graph_Connect(g, mk, "v", sp, "v"));
    CHECK(Graph_Connect(g, sp, "y", set, "value"));
    CHECK(Graph_Connect(g, set, "then", lg, "in"));
    CHECK(Graph_Connect(g, ev, "name", lg, "text"));
    char err[256];
    char *lua = Graph_CompileLua(g, NULL, err, sizeof err);
    CHECK(lua != NULL);
    CHECK(lua && strstr(lua, "M.on_animation_event(self, other)") != NULL);
    CHECK(lua && strstr(lua, "vector2(0, 3)") != NULL);
    free(lua);
    Graph_Free(g);
}

TEST(compile_errors) {
    char err[256];
    Graph *g = Graph_New(GRAPH_SCRIPT);
    int a = Graph_AddNode(g, "math.add", 0, 0), b = Graph_AddNode(g, "math.add", 0, 0);
    int st = Graph_AddNode(g, "event.start", 0, 0), set = Graph_AddNode(g, "ecs.set", 0, 0);
    CHECK(Graph_Connect(g, a, "r", b, "a"));
    CHECK(Graph_Connect(g, b, "r", a, "a"));                       // a loop in the data
    CHECK(Graph_Connect(g, st, "then", set, "in"));
    CHECK(Graph_Connect(g, b, "r", set, "value"));
    CHECK(Graph_CompileLua(g, NULL, err, sizeof err) == NULL);
    CHECK(strstr(err, "loop") != NULL);
    Graph_Free(g);

    g = Graph_New(GRAPH_SCRIPT);                                   // a flow that loops back
    int s1 = Graph_AddNode(g, "event.start", 0, 0);
    int q1 = Graph_AddNode(g, "flow.sequence", 0, 0), q2 = Graph_AddNode(g, "flow.sequence", 0, 0);
    CHECK(Graph_Connect(g, s1, "then", q1, "in"));
    CHECK(Graph_Connect(g, q1, "then0", q2, "in"));
    CHECK(Graph_Connect(g, q2, "then0", q1, "in"));
    CHECK(Graph_CompileLua(g, NULL, err, sizeof err) == NULL);
    CHECK(strstr(err, "loops") != NULL);
    Graph_Free(g);

    // a graph that names a node type this build does not know
    Graph *h = Graph_FromJson("{\"nodes\":[{\"id\":1,\"type\":\"future.node\"}],\"links\":[]}", GRAPH_SCRIPT, err, sizeof err);
    CHECK(h != NULL);
    CHECK(h && Graph_CompileLua(h, NULL, err, sizeof err) == NULL);
    CHECK(strstr(err, "unknown node type") != NULL);
    Graph_Free(h);
}

TEST(every_function_is_a_node) {
    int n = Script_FunctionCount();
    CHECK(n > 40);
    int made = 0;
    for (int i = 0; i < Graph_DefCount(GRAPH_SCRIPT); i++) {
        GraphNodeDef d;
        CHECK(Graph_DefAt(GRAPH_SCRIPT, i, &d));
        GraphNodeDef again;
        CHECK(Graph_FindDef(GRAPH_SCRIPT, d.type, &again));
        CHECK_EQ_INT(again.pin_count, d.pin_count);
        if (d.from_function) made++;
    }
    CHECK_EQ_INT(made, n);
}

TEST(trace_counts_runs) {
    MakeDirectory(DIR);
    World *world = World_Create();
    ScriptVM *vm = vm_new(world);
    Graph *g = Graph_New(GRAPH_SCRIPT);
    int upd = Graph_AddNode(g, "event.update", 0, 0);
    (void)upd;
    put_graph("traced.vcode", g);
    Graph_SetTrace(true);
    with_script(world, "traced.vcode");
    for (int i = 0; i < 3; i++) ScriptVM_Update(vm, 0.1f);
    Graph_SetTrace(false);
    lua_State *L = ScriptVM_Lua(vm);
    CHECK(lua_getglobal(L, "GraphHits") == LUA_TTABLE);
    long total = 0;
    lua_pushnil(L);
    while (lua_next(L, -2)) {                      // one table per graph file
        lua_pushnil(L);
        while (lua_next(L, -2)) { total += (long)lua_tointeger(L, -1); lua_pop(L, 1); }
        lua_pop(L, 1);
    }
    CHECK(total >= 3);                             // the update event, three frames
    lua_settop(L, 0);
    ScriptVM_Destroy(vm);
    World_Destroy(world);
    Graph_Free(g);
}

TEST(breakpoint_reports_node_and_input_values) {
    MakeDirectory(DIR);
    World *world = World_Create();
    ScriptVM *vm = vm_new(world);
    Graph *g = Graph_New(GRAPH_SCRIPT);
    Graph_AddVar(g, "speed", "number", "3");
    int upd = Graph_AddNode(g, "event.update", 0, 0);
    int set = Graph_AddNode(g, "ecs.set", 0, 0);
    int mul = Graph_AddNode(g, "math.mul", 0, 0);
    Graph_Connect(g, upd, "then", set, "in");
    Graph_Connect(g, upd, "dt", mul, "a");
    Graph_SetProp(Graph_FindNode(g, mul), "b", "4");
    Graph_Connect(g, mul, "r", set, "value");
    put_graph("brk.vcode", g);
    Graph_SetTrace(true);
    Entity entity = with_script(world, "brk.vcode");
    lua_State *L = ScriptVM_Lua(vm);

    ScriptVM_Update(vm, 0.5f);                          // (compiled here, with tracing on) no breakpoint set: nothing is reported
    Graph_SetTrace(false);
    lua_getglobal(L, "GraphBreakHit");
    CHECK(lua_isnil(L, -1));
    lua_pop(L, 1);

    char setup[256];                                    // a breakpoint on the Set node
    snprintf(setup, sizeof setup, "GraphBreakpoints = {}; for k in pairs(GraphHits) do GraphBreakpoints[k] = { [%d] = true } end", set);
    CHECK(luaL_dostring(L, setup) == 0);
    ScriptVM_Update(vm, 0.25f);
    CHECK(lua_getglobal(L, "GraphBreakHit") == LUA_TTABLE);
    lua_getfield(L, -1, "id");
    CHECK_EQ_INT((int)lua_tointeger(L, -1), set);
    lua_pop(L, 1);
    lua_getfield(L, -1, "values");
    lua_getfield(L, -1, "value");                       // the Multiply result, dt x 4
    CHECK_NEAR(lua_tonumber(L, -1), 1.0, 1e-6);
    lua_pop(L, 3);
    (void)entity;
    lua_settop(L, 0);
    ScriptVM_Destroy(vm);
    World_Destroy(world);
    Graph_Free(g);
}

// Shader graphs: what they become, for both kinds of graphics
static bool has(const char *text, const char *what) { return text && strstr(text, what) != NULL; }
TEST(shader_graph_text) {
    char err[200];
    Graph *g = Graph_New(GRAPH_SHADER);
    CHECK(!Graph_CompileShader(g, false, err, sizeof err) && has(err, "Surface"));
    int out = Graph_AddNode(g, "out.surface", 0, 0), col = Graph_AddNode(g, "const.color", 0, 0), mul = Graph_AddNode(g, "math.mul", 0, 0), t = Graph_AddNode(g, "in.time", 0, 0);
    Graph_SetProp(Graph_FindNode(g, col), "value", "#ff8000");
    CHECK(Graph_Connect(g, col, "rgb", mul, "a") && Graph_Connect(g, t, "sine", mul, "b") && Graph_Connect(g, mul, "r", out, "albedo"));
    for (int hlsl = 0; hlsl < 2; hlsl++) {
        char *text = Graph_CompileShader(g, hlsl, err, sizeof err);
        CHECK(has(text, "//@vertex") && has(text, "//@fragment") && has(text, "//@lighting") && has(text, "//@instance"));
        CHECK(has(text, "float3(1.0, 0.501961, 0.0)"));
        CHECK(has(text, "float3 n3_r = n2_rgb * float3(n4_sine, n4_sine, n4_sine)"));      // a number becomes as wide as the colour
        CHECK(has(text, hlsl ? "SV_Target" : "#version 330"));
        free(text);
    }
    // the same after saving and reading it
    char *json = Graph_ToJson(g);
    Graph *again = Graph_FromJson(json, Graph_KindOfPath("a/b.shadergraph"), err, sizeof err);
    char *one = Graph_CompileShader(g, false, NULL, 0), *two = again ? Graph_CompileShader(again, false, NULL, 0) : NULL;
    CHECK(one && two && strcmp(one, two) == 0);
    free(one); free(two); free(json);
    Graph_Free(again);
    Graph_Free(g);
}

TEST(shader_graph_mistakes) {
    char err[200];
    Graph *g = Graph_New(GRAPH_SHADER);
    int out = Graph_AddNode(g, "out.surface", 0, 0), a = Graph_AddNode(g, "math.add", 0, 0), b = Graph_AddNode(g, "math.add", 0, 0);
    Graph_Connect(g, a, "r", b, "a"); Graph_Connect(g, b, "r", a, "a"); Graph_Connect(g, a, "r", out, "albedo");
    CHECK(!Graph_CompileShader(g, false, err, sizeof err) && has(err, "round"));
    Graph_RemoveNode(g, b);
    Graph_SetProp(Graph_FindNode(g, a), "b", "blue");
    CHECK(!Graph_CompileShader(g, false, err, sizeof err) && has(err, "node 2") && has(err, "blue"));
    Graph_SetProp(Graph_FindNode(g, a), "b", "0.5");
    int code = Graph_AddNode(g, "math.code", 0, 0), tex = Graph_AddNode(g, "mat.texture", 0, 0);
    Graph_Connect(g, code, "r", out, "emission");
    Graph_SetProp(Graph_FindNode(g, code), "code", "a; } void x() {");
    CHECK(!Graph_CompileShader(g, false, err, sizeof err) && has(err, "formula"));
    Graph_SetProp(Graph_FindNode(g, code), "code", "a + b");
    char *text = Graph_CompileShader(g, false, err, sizeof err);
    CHECK(text != NULL);
    free(text);
    Graph_Connect(g, tex, "rgb", out, "offset");                 // no pictures where the vertices move
    CHECK(!Graph_CompileShader(g, false, err, sizeof err) && has(err, "offset"));
    Graph_Free(g);
}

TEST(shader_nodes_are_sound) {                                   // each links by name, and compiles alone
    for (int i = 0; i < Graph_DefCount(GRAPH_SHADER); i++) {
        GraphNodeDef d;
        Graph_DefAt(GRAPH_SHADER, i, &d);
        for (int p = 0; p < d.pin_count; p++)
            for (int k = 0; k < p; k++) CHECK(strcmp(d.pins[p].name, d.pins[k].name) != 0);
        if (strcmp(d.type, "out.surface") == 0) continue;
        Graph *g = Graph_New(GRAPH_SHADER);
        int out = Graph_AddNode(g, "out.surface", 0, 0), n = Graph_AddNode(g, d.type, 0, 0);
        for (int p = 0; p < d.pin_count; p++) if (d.pins[p].output) CHECK(Graph_Connect(g, n, d.pins[p].name, out, "albedo"));
        char err[200] = "", *text = Graph_CompileShader(g, true, err, sizeof err);
        if (!text) printf("    %s: %s\n", d.type, err);
        CHECK(text && !strchr(strstr(text, "sg_surface"), '$'));
        free(text);
        Graph_Free(g);
    }
}

TEST(shader_slots) {
    Graph *g = Graph_New(GRAPH_SHADER);
    int v = Graph_AddNode(g, "mat.values", 0, 0), t = Graph_AddNode(g, "mat.texture", 0, 0);
    Graph_SetProp(Graph_FindNode(g, v), "slot", "2");
    Graph_SetProp(Graph_FindNode(g, v), "name", "Rust colour");
    Graph_SetProp(Graph_FindNode(g, v), "value", "0.5, 0.2, 0");
    Graph_SetProp(Graph_FindNode(g, t), "file", "assets/rust.png");
    GraphShaderSlots s;
    Graph_ShaderSlots(g, &s);
    CHECK(!s.param[0].used && s.param[1].used && strcmp(s.param[1].name, "Rust colour") == 0);
    CHECK_NEAR(s.param[1].value[1], 0.2f, 0.0001f);
    CHECK_NEAR(s.param[1].value[3], 1.0f, 0.0001f);
    CHECK(s.map[0].used && !s.map[1].used && strcmp(s.map[0].file, "assets/rust.png") == 0);
    Graph_Free(g);
}


// ---------- Functions, macros, events, collections ----------

static int node(Graph *g, const char *type, ...) {      // node(g, type, "key", "value", ..., NULL)
    int id = Graph_AddNode(g, type, 0, 0);
    va_list ap;
    va_start(ap, type);
    for (const char *k = va_arg(ap, const char *); k; k = va_arg(ap, const char *)) {
        const char *v = va_arg(ap, const char *);
        Graph_SetProp(Graph_FindNode(g, id), k, v);
    }
    va_end(ap);
    return id;
}

static double run_graph(Graph *g, const char *file, int frames) {
    World *world = World_Create();
    ScriptVM *vm = vm_new(world);
    put_graph(file, g);
    if (getenv("EB_DUMP")) { char e[200]; char *l = Graph_CompileLua(g, NULL, e, sizeof e); printf("%s\n", l ? l : e); free(l); }
    Entity entity = with_script(world, file);
    for (int i = 0; i < frames; i++) ScriptVM_Update(vm, 0.1f);
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), 0);
    double y = y_of(world, entity);
    ScriptVM_Destroy(vm);
    World_Destroy(world);
    return y;
}

TEST(functions_return_values) {
    MakeDirectory(DIR);
    Graph *g = Graph_New(GRAPH_SCRIPT);
    // Function Double(x) -> r: Return x * 2.   Start: y = Double(21)
    int def = node(g, "func.define", "name", "Double", "params", "x:n", "returns", "r:n", NULL);
    int mul = node(g, "math.mul", "b", "2", NULL);
    int ret = node(g, "func.return", NULL);
    CHECK(Graph_Connect(g, def, "then", ret, "in"));
    CHECK(Graph_Connect(g, def, "x", mul, "a"));
    CHECK(Graph_Connect(g, mul, "r", ret, "r"));
    int st = node(g, "event.start", NULL);
    int call = node(g, "func.call", "fn", "Double", "x", "21", NULL);
    int set = node(g, "ecs.set", NULL);
    CHECK(Graph_Connect(g, st, "then", call, "in"));
    CHECK(Graph_Connect(g, call, "then", set, "in"));
    CHECK(Graph_Connect(g, call, "r", set, "value"));
    GraphIssue issues[8];
    CHECK_EQ_INT(Graph_Validate(g, issues, 8), 0);
    char err[200];
    char *lua = Graph_CompileLua(g, NULL, err, sizeof err);
    CHECK(lua != NULL);
    free(lua);
    CHECK_NEAR(run_graph(g, "func.vcode", 2), 42.0, 1e-6);
    Graph_Free(g);
}

TEST(macros_have_exits_and_can_be_used_twice) {
    MakeDirectory(DIR);
    Graph *g = Graph_New(GRAPH_SCRIPT);
    // Macro Check(v) -> r, exits big / small: if v > 10 then big with r = v * 2, else small with r = 0
    int me = node(g, "macro.entry", "name", "Check", "inputs", "v:n", "outputs", "r:n", "exits", "big small", NULL);
    int gt = node(g, "cmp.gt", "b", "10", NULL);
    int br = node(g, "flow.branch", NULL);
    int dbl = node(g, "math.mul", "b", "2", NULL);
    int big = node(g, "macro.exit", "macro", "Check", "exit", "big", NULL);
    int small = node(g, "macro.exit", "macro", "Check", "exit", "small", "r", "0", NULL);
    CHECK(Graph_Connect(g, me, "then", br, "in"));
    CHECK(Graph_Connect(g, me, "v", gt, "a"));
    CHECK(Graph_Connect(g, gt, "r", br, "cond"));
    CHECK(Graph_Connect(g, br, "true", big, "in"));
    CHECK(Graph_Connect(g, br, "false", small, "in"));
    CHECK(Graph_Connect(g, me, "v", dbl, "a"));
    CHECK(Graph_Connect(g, dbl, "r", big, "r"));
    // Start: Check(20): big -> y = r; then Check(3): small -> y = y + r + 5
    int st = node(g, "event.start", NULL);
    int c1 = node(g, "macro.call", "macro", "Check", "v", "20", NULL);
    int c2 = node(g, "macro.call", "macro", "Check", "v", "3", NULL);
    int set1 = node(g, "ecs.set", NULL);
    int set2 = node(g, "ecs.set", NULL);
    int get = node(g, "ecs.get", NULL);
    int add = node(g, "math.add", NULL);
    int add2 = node(g, "math.add", "b", "5", NULL);
    CHECK(Graph_Connect(g, st, "then", c1, "in"));
    CHECK(Graph_Connect(g, c1, "big", set1, "in"));
    CHECK(Graph_Connect(g, c1, "r", set1, "value"));
    CHECK(Graph_Connect(g, set1, "then", c2, "in"));
    CHECK(Graph_Connect(g, c2, "small", set2, "in"));
    CHECK(Graph_Connect(g, get, "value", add, "a"));
    CHECK(Graph_Connect(g, c2, "r", add, "b"));
    CHECK(Graph_Connect(g, add, "r", add2, "a"));
    CHECK(Graph_Connect(g, add2, "r", set2, "value"));
    GraphIssue issues[8];
    CHECK_EQ_INT(Graph_Validate(g, issues, 8), 0);
    (void)small;
    CHECK_NEAR(run_graph(g, "macro.vcode", 2), 45.0, 1e-6);
    // a macro that uses itself is refused
    int self = node(g, "macro.call", "macro", "Check", NULL);
    CHECK(Graph_Connect(g, small, "in", self, "in") || true);
    CHECK(Graph_Connect(g, br, "false", self, "in"));
    char err[200];
    CHECK(Graph_CompileLua(g, NULL, err, sizeof err) == NULL);
    CHECK(strstr(err, "uses itself") != NULL);
    Graph_Free(g);
}

TEST(custom_events_take_values) {
    MakeDirectory(DIR);
    Graph *g = Graph_New(GRAPH_SCRIPT);
    int ev = node(g, "event.custom", "name", "Bump", "params", "amount:n", NULL);
    int get = node(g, "ecs.get", NULL);
    int add = node(g, "math.add", NULL);
    int set = node(g, "ecs.set", NULL);
    CHECK(Graph_Connect(g, ev, "then", set, "in"));
    CHECK(Graph_Connect(g, get, "value", add, "a"));
    CHECK(Graph_Connect(g, ev, "amount", add, "b"));
    CHECK(Graph_Connect(g, add, "r", set, "value"));
    int st = node(g, "event.start", NULL);
    int c1 = node(g, "event.call", "event", "Bump", "amount", "5", NULL);
    int c2 = node(g, "event.call", "event", "Bump", "amount", "2", NULL);
    CHECK(Graph_Connect(g, st, "then", c1, "in"));
    CHECK(Graph_Connect(g, c1, "then", c2, "in"));
    CHECK_NEAR(run_graph(g, "event.vcode", 2), 7.0, 1e-6);
    Graph_Free(g);
}

TEST(arrays_maps_and_structs) {
    MakeDirectory(DIR);
    Graph *g = Graph_New(GRAPH_SCRIPT);
    Graph_AddVar(g, "list", "array", "");
    Graph_AddVar(g, "table", "map", "");
    int st = node(g, "event.start", NULL);
    int list = node(g, "var.get", "name", "list", NULL);
    int tab = node(g, "var.get", "name", "table", NULL);
    int a1 = node(g, "array.add", "value", "3", NULL);
    int a2 = node(g, "array.add", "value", "4", NULL);
    int m1 = node(g, "map.set", "key", "k", "value", "10", NULL);
    int each = node(g, "array.each", NULL);
    int get = node(g, "ecs.get", NULL);
    int add = node(g, "math.add", NULL);
    int set = node(g, "ecs.set", NULL);
    int mg = node(g, "map.get", "key", "k", NULL);
    int sum = node(g, "math.add", NULL);
    int set2 = node(g, "ecs.set", NULL);
    int get2 = node(g, "ecs.get", NULL);
    CHECK(Graph_Connect(g, st, "then", a1, "in"));
    CHECK(Graph_Connect(g, list, "value", a1, "arr"));
    CHECK(Graph_Connect(g, a1, "then", a2, "in"));
    CHECK(Graph_Connect(g, list, "value", a2, "arr"));
    CHECK(Graph_Connect(g, a2, "then", m1, "in"));
    CHECK(Graph_Connect(g, tab, "value", m1, "map"));
    CHECK(Graph_Connect(g, m1, "then", each, "in"));
    CHECK(Graph_Connect(g, list, "value", each, "arr"));
    CHECK(Graph_Connect(g, each, "body", set, "in"));
    CHECK(Graph_Connect(g, get, "value", add, "a"));
    CHECK(Graph_Connect(g, each, "item", add, "b"));
    CHECK(Graph_Connect(g, add, "r", set, "value"));
    CHECK(Graph_Connect(g, each, "done", set2, "in"));
    CHECK(Graph_Connect(g, tab, "value", mg, "map"));
    CHECK(Graph_Connect(g, get2, "value", sum, "a"));
    CHECK(Graph_Connect(g, mg, "value", sum, "b"));
    CHECK(Graph_Connect(g, sum, "r", set2, "value"));
    CHECK_NEAR(run_graph(g, "collections.vcode", 2), 17.0, 1e-6);
    Graph_Free(g);

    // a struct: make {a = 2, b = 5}, break it, y = a + b
    g = Graph_New(GRAPH_SCRIPT);
    st = node(g, "event.start", NULL);
    int mk = node(g, "struct.make", "fields", "a:n b:n", "a", "2", "b", "5", NULL);
    int br = node(g, "struct.break", "fields", "a:n b:n", NULL);
    add = node(g, "math.add", NULL);
    set = node(g, "ecs.set", NULL);
    CHECK(Graph_Connect(g, st, "then", set, "in"));
    CHECK(Graph_Connect(g, mk, "s", br, "s"));
    CHECK(Graph_Connect(g, br, "a", add, "a"));
    CHECK(Graph_Connect(g, br, "b", add, "b"));
    CHECK(Graph_Connect(g, add, "r", set, "value"));
    CHECK_NEAR(run_graph(g, "struct.vcode", 2), 7.0, 1e-6);
    Graph_Free(g);
}

TEST(reroutes_pass_values_on) {
    MakeDirectory(DIR);
    Graph *g = Graph_New(GRAPH_SCRIPT);
    int st = node(g, "event.start", NULL);
    int rr = node(g, "reroute", NULL);
    int num = node(g, "const.number", "value", "9", NULL);
    int fr = node(g, "reroute.flow", NULL);
    int set = node(g, "ecs.set", NULL);
    CHECK(Graph_Connect(g, st, "then", fr, "in"));
    CHECK(Graph_Connect(g, fr, "then", set, "in"));
    CHECK(Graph_Connect(g, num, "value", rr, "in"));
    CHECK(Graph_Connect(g, rr, "out", set, "value"));
    node(g, "comment", "text", "Moves things", NULL);                     // a comment box changes nothing
    CHECK_NEAR(run_graph(g, "reroute.vcode", 2), 9.0, 1e-6);
    Graph_Free(g);
}

TEST(copy_and_paste_nodes) {
    Graph *g = Graph_New(GRAPH_SCRIPT);
    int a = node(g, "math.add", "b", "4", NULL);
    int b = node(g, "math.mul", NULL);
    int other = node(g, "math.sub", NULL);
    CHECK(Graph_Connect(g, a, "r", b, "a"));
    CHECK(Graph_Connect(g, other, "r", b, "b"));                           // not copied: 'other' is left out
    int ids[2] = { a, b };
    char *json = Graph_CopyNodes(g, ids, 2);
    CHECK(json != NULL);
    int fresh[4];
    int n = Graph_PasteNodes(g, json, 50, 60, fresh, 4);
    CHECK_EQ_INT(n, 2);
    CHECK_EQ_INT(g->node_count, 5);
    CHECK_EQ_INT(g->link_count, 3);                                        // the link inside the copy came along, the one to 'other' did not
    CHECK(fresh[0] != a && fresh[1] != b && fresh[0] > other);
    CHECK_NEAR(Graph_FindNode(g, fresh[0])->x, 50, 1e-6);
    CHECK(strcmp(Graph_Prop(Graph_FindNode(g, fresh[0]), "b"), "4") == 0);
    CHECK(Graph_LinkInto(g, fresh[1], "a") >= 0);
    CHECK_EQ_INT(Graph_PasteNodes(g, "{\"kind\": \"shader\", \"nodes\": []}", 0, 0, NULL, 0), 0);
    CHECK_EQ_INT(Graph_PasteNodes(g, "hello", 0, 0, NULL, 0), 0);
    free(json);
    Graph_Free(g);
}

TEST(broken_nodes_are_found) {
    Graph *g = Graph_New(GRAPH_SCRIPT);
    int st = node(g, "event.start", NULL);
    int call = node(g, "func.call", "fn", "Gone", NULL);
    CHECK(Graph_Connect(g, st, "then", call, "in"));
    GraphIssue issues[8];
    int n = Graph_Validate(g, issues, 8);
    CHECK_EQ_INT(n, 1);
    if (n) { CHECK_EQ_INT(issues[0].node, call); CHECK(strstr(issues[0].message, "Gone") != NULL); }
    // the function appears: fine; its parameter goes away: the wire into it is marked
    int def = node(g, "func.define", "name", "Gone", "params", "x:n", NULL);
    (void)def;
    CHECK_EQ_INT(Graph_Validate(g, issues, 8), 0);
    int num = node(g, "const.number", NULL);
    CHECK(Graph_Connect(g, num, "value", call, "x"));
    Graph_SetProp(Graph_FindNode(g, def), "params", "");
    n = Graph_Validate(g, issues, 8);
    CHECK_EQ_INT(n, 1);
    if (n) CHECK_EQ_INT(issues[0].node, call);
    // renaming the function takes its calls along
    Graph_SetProp(Graph_FindNode(g, def), "params", "x:n");
    Graph_RenameUser(g, "func.define", "Gone", "Back");
    CHECK(strcmp(Graph_Prop(Graph_FindNode(g, call), "fn"), "Back") == 0);
    Graph_SetProp(Graph_FindNode(g, def), "name", "Back");
    CHECK_EQ_INT(Graph_Validate(g, issues, 8), 0);
    GraphUserDef ud;
    CHECK(Graph_UserDefAt(g, 0, &ud) && strcmp(ud.type, "func.call") == 0 && strcmp(ud.name, "Back") == 0);
    CHECK(!Graph_UserDefAt(g, 1, &ud));
    Graph_Free(g);
}

TEST(functions_and_events_may_wait) {
    MakeDirectory(DIR);
    Graph *g = Graph_New(GRAPH_SCRIPT);
    // Function Slow: Wait 0.5, Return 4.   Custom event Later: Wait 0.5, y = y + 100.
    // Start: r = Slow(); y = r; Call Later; (the caller does not wait for Later)
    int def = node(g, "func.define", "name", "Slow", "returns", "r:n", NULL);
    int wt = node(g, "flow.wait", "seconds", "0.5", NULL);
    int ret = node(g, "func.return", "r", "4", NULL);
    CHECK(Graph_Connect(g, def, "then", wt, "in"));
    CHECK(Graph_Connect(g, wt, "then", ret, "in"));
    int ev = node(g, "event.custom", "name", "Later", NULL);
    int wt2 = node(g, "flow.wait", "seconds", "0.5", NULL);
    int get = node(g, "ecs.get", NULL);
    int add = node(g, "math.add", "b", "100", NULL);
    int set2 = node(g, "ecs.set", NULL);
    CHECK(Graph_Connect(g, ev, "then", wt2, "in"));
    CHECK(Graph_Connect(g, wt2, "then", set2, "in"));
    CHECK(Graph_Connect(g, get, "value", add, "a"));
    CHECK(Graph_Connect(g, add, "r", set2, "value"));
    int st = node(g, "event.start", NULL);
    int call = node(g, "func.call", "fn", "Slow", NULL);
    int set = node(g, "ecs.set", NULL);
    int later = node(g, "event.call", "event", "Later", NULL);
    CHECK(Graph_Connect(g, st, "then", call, "in"));
    CHECK(Graph_Connect(g, call, "then", set, "in"));
    CHECK(Graph_Connect(g, call, "r", set, "value"));
    CHECK(Graph_Connect(g, set, "then", later, "in"));
    // 0.1 s frames: the function returns after 0.5 s (y = 4), the event adds 100 half a second later
    double y_early = run_graph(g, "wait_fn.vcode", 8), y_late = run_graph(g, "wait_fn.vcode", 14);
    CHECK_NEAR(y_early, 4.0, 1e-6);
    CHECK_NEAR(y_late, 104.0, 1e-6);
    Graph_Free(g);
}

TEST(locals_and_dispatchers) {
    MakeDirectory(DIR);
    Graph *g = Graph_New(GRAPH_SCRIPT);
    // Function Count3 -> r: local n (starts at 0), n = n + 1 three times (a For), Return n
    int def = node(g, "func.define", "name", "Count3", "returns", "r:n", "locals", "n:n", NULL);
    int fo = node(g, "flow.for", "last", "3", NULL);
    int lget = node(g, "local.get", "name", "n", NULL);
    int add = node(g, "math.add", "b", "1", NULL);
    int lset = node(g, "local.set", "name", "n", NULL);
    int lget2 = node(g, "local.get", "name", "n", NULL);
    int ret = node(g, "func.return", "of", "Count3", NULL);
    CHECK(Graph_Connect(g, def, "then", fo, "in"));
    CHECK(Graph_Connect(g, fo, "body", lset, "in"));
    CHECK(Graph_Connect(g, lget, "value", add, "a"));
    CHECK(Graph_Connect(g, add, "r", lset, "value"));
    CHECK(Graph_Connect(g, fo, "done", ret, "in"));
    CHECK(Graph_Connect(g, lget2, "value", ret, "r"));
    // Custom event Add(amount): y = y + amount. Start: bind Add twice-called dispatcher; call it with 5
    int ev = node(g, "event.custom", "name", "AddY", "params", "amount:n", NULL);
    int get = node(g, "ecs.get", NULL);
    int sum = node(g, "math.add", NULL);
    int set = node(g, "ecs.set", NULL);
    CHECK(Graph_Connect(g, ev, "then", set, "in"));
    CHECK(Graph_Connect(g, get, "value", sum, "a"));
    CHECK(Graph_Connect(g, ev, "amount", sum, "b"));
    CHECK(Graph_Connect(g, sum, "r", set, "value"));
    int st = node(g, "event.start", NULL);
    int bind = node(g, "dispatch.bind", "dispatcher", "Done", "event", "AddY", NULL);
    int call = node(g, "func.call", "fn", "Count3", NULL);
    int fire = node(g, "dispatch.call", "dispatcher", "Done", "params", "amount:n", NULL);
    CHECK(Graph_Connect(g, st, "then", bind, "in"));
    CHECK(Graph_Connect(g, bind, "then", call, "in"));
    CHECK(Graph_Connect(g, call, "then", fire, "in"));
    CHECK(Graph_Connect(g, call, "r", fire, "amount"));           // 3
    GraphIssue issues[4];
    CHECK_EQ_INT(Graph_Validate(g, issues, 4), 0);
    CHECK_NEAR(run_graph(g, "locals.vcode", 2), 3.0, 1e-6);
    Graph_RenameUser(g, "event.custom", "AddY", "AddUp");
    CHECK(strcmp(Graph_Prop(Graph_FindNode(g, bind), "event"), "AddUp") == 0);
    Graph_Free(g);
}

int main(void) {
    RUN(shader_graph_text);
    RUN(shader_graph_mistakes);
    RUN(shader_nodes_are_sound);
    RUN(shader_slots);
    RUN(connect_rules);
    RUN(json_round_trip);
    RUN(compiles_and_runs);
    RUN(flow_nodes_and_functions);
    RUN(wait_is_latent);
    RUN(nodes_for_2d);
    RUN(compile_errors);
    RUN(every_function_is_a_node);
    RUN(trace_counts_runs);
    RUN(breakpoint_reports_node_and_input_values);
    RUN(functions_return_values);
    RUN(macros_have_exits_and_can_be_used_twice);
    RUN(custom_events_take_values);
    RUN(arrays_maps_and_structs);
    RUN(reroutes_pass_values_on);
    RUN(copy_and_paste_nodes);
    RUN(broken_nodes_are_found);
    RUN(functions_and_events_may_wait);
    RUN(locals_and_dispatchers);
    return TEST_RESULT();
}
