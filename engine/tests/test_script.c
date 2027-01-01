// Lua scripting: running code, calls, the world API and component views, entity scripts,
// hot reload, limits, the sandbox and the generated bindings. Runs without a window.
#include "test.h"
#include "engine/script.h"
#include "engine/scene.h"
#include "engine/terrain.h"
#include "engine/log.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DIR "test_script_tmp"

static int errors;
static char last_error[512];
static void hook(LogLevel level, const char *text, void *user) {
    (void)user;
    if (level == LOG_LEVEL_ERROR) { errors++; snprintf(last_error, sizeof last_error, "%s", text); }
}

static void put(const char *name, const char *text) {
    char path[256];
    snprintf(path, sizeof path, DIR "/%s", name);
    FILE *f = fopen(path, "wb");
    if (f) { fputs(text, f); fclose(f); }
}

static ScriptVM *vm_new(World *world) {
    ScriptVMOptions o = { 16u << 20, 5000000 };
    ScriptVM *vm = ScriptVM_Create(world, &o);
    ScriptVM_SetBaseDir(vm, DIR);
    return vm;
}

TEST(run_and_call) {
    World *world = World_Create();
    ScriptVM *vm = vm_new(world);
    CHECK(ScriptVM_RunString(vm, "function add(a, b) return a + b end\n"
                                 "function greet(s) return 'hi ' .. s, #s end", "defs"));
    double sum = 0;
    CHECK(ScriptVM_Call(vm, "add", "nn>n", 1.5, 2.0, &sum));
    CHECK_NEAR(sum, 3.5, 1e-9);
    const char *s = NULL;
    int n = 0;
    CHECK(ScriptVM_Call(vm, "greet", "s>si", "bob", &s, &n));
    CHECK(s && strcmp(s, "hi bob") == 0);
    CHECK_EQ_INT(n, 3);
    errors = 0;
    CHECK(!ScriptVM_Call(vm, "missing", ""));
    CHECK(!ScriptVM_RunString(vm, "local x = = 1", "bad"));
    CHECK(!ScriptVM_RunString(vm, "error('boom')", "thrower"));
    CHECK(strstr(last_error, "thrower:1:") != NULL);
    CHECK_EQ_INT(errors, 3);
    ScriptVM_Destroy(vm);
    World_Destroy(world);
}

TEST(world_and_views) {
    World *world = World_Create();
    ScriptVM *vm = vm_new(world);
    CHECK(ScriptVM_RunString(vm,
        "local e = world:spawn('Rock')\n"
        "local t = world:get(e, 'Transform')\n"
        "t.position = vector3(1, 2, 3)\n"
        "t.position.y = t.position.y + 5\n"
        "t.scale = {x = 2}\n"
        "world:add(e, 'Model', { path = 'rock.glb', tint = color(10, 20, 30) })\n"
        "assert(world:has(e, 'Model'))\n"
        "assert(world:name(e) == 'Rock')\n"
        "local c = world:spawn('Child', e)\n"
        "assert(world:parent(c) == e)\n"
        "assert(Scene.Parent(c) == e)\n"
        "local n = 0\n"
        "for ent, tr, m in world:each('Transform', 'Model') do n = n + 1 end\n"
        "assert(n == 1)\n"
        "rock = e", "views"));
    Entity entity = 0;
    CHECK(ScriptVM_RunString(vm, "function get_rock() return rock end", NULL));
    CHECK(ScriptVM_Call(vm, "get_rock", ">e", &entity));
    CTransform *t = World_Get(world, entity, CTransform, World_FindComponent(world, "Transform"));
    CHECK(t != NULL);
    if (t) {
        CHECK_NEAR(t->position.x, 1, 1e-6);
        CHECK_NEAR(t->position.y, 7, 1e-6);
        CHECK_NEAR(t->scale.x, 2, 1e-6);
        CHECK_NEAR(t->scale.y, 1, 1e-6);      // kept
    }
    CModel *m = World_Get(world, entity, CModel, World_FindComponent(world, "Model"));
    CHECK(m && strcmp(m->path, "rock.glb") == 0 && m->tint.g == 20);
    errors = 0;
    CHECK(!ScriptVM_RunString(vm, "world:get(rock, 'Transform').nope = 1", "badfield"));
    CHECK(!ScriptVM_RunString(vm, "world:get(rock, 'NoSuchType')", "badtype"));
    CHECK_EQ_INT(errors, 2);
    ScriptVM_Destroy(vm);
    World_Destroy(world);
}

TEST(lua_writes_are_stamped) {
    World *world = World_Create();
    ScriptVM *vm = vm_new(world);
    CHECK(ScriptVM_RunString(vm, "e = world:spawn('Rock')", "spawn"));
    ComponentId tid = World_FindComponent(world, "Transform");
    Entity e = 0;
    CHECK(ScriptVM_RunString(vm, "function get_e() return e end", NULL));
    CHECK(ScriptVM_Call(vm, "get_e", ">e", &e));
    uint32_t last = 0;
    World_ChangeScan(world, &last);
    uint32_t since = World_ChangeScan(world, &last);
    CHECK(!World_ChangedSince(world, e, tid, since));
    CHECK(ScriptVM_RunString(vm, "world:get(e, 'Transform').position.x = 4", "write"));
    CHECK(World_ChangedSince(world, e, tid, since));       // a write through a view is a change
    since = World_ChangeScan(world, &last);
    CHECK(World_ChangedSince(world, e, tid, since));        // (this scan reports the write)
    CHECK(ScriptVM_RunString(vm, "local x = world:get(e, 'Transform').position.x", "read"));
    since = World_ChangeScan(world, &last);
    CHECK(!World_ChangedSince(world, e, tid, since));      // reading is not
    ScriptVM_Destroy(vm);
    World_Destroy(world);
}

TEST(entity_scripts_and_reload) {
    World *world = World_Create();
    ScriptVM *vm = vm_new(world);
    put("spin.lua",
        "local Spin = {}\n"
        "function Spin.start(self) self.speed = 2; starts = (starts or 0) + 1 end\n"
        "function Spin.update(self, dt)\n"
        "  local t = self.world:get(self.entity, 'Transform')\n"
        "  t.position.y = t.position.y + self.speed * dt\n"
        "end\n"
        "function Spin.stop(self) stops = (stops or 0) + 1 end\n"
        "return Spin\n");
    Entity entity = Scene_Create(world, "Spinner", ENTITY_NULL);
    CScript *sc = World_AddRaw(world, entity, World_FindComponent(world, "Script"));
    snprintf(sc->path, sizeof sc->path, "spin.lua");
    sc->enabled = true;
    ComponentId tid = World_FindComponent(world, "Transform");
    for (int i = 0; i < 10; i++) ScriptVM_Update(vm, 0.1f);
    CHECK_EQ_INT(ScriptVM_RunningCount(vm), 1);
    CHECK_NEAR(World_Get(world, entity, CTransform, tid)->position.y, 2.0, 1e-4);

    // Hot reload: new code, same self (speed kept), reload() called
    put("spin.lua",
        "local Spin = {}\n"
        "function Spin.update(self, dt)\n"
        "  local t = self.world:get(self.entity, 'Transform')\n"
        "  t.position.y = t.position.y - self.speed * dt\n"
        "end\n"
        "function Spin.reload(self) reloads = (reloads or 0) + 1 end\n"
        "function Spin.stop(self) stops = (stops or 0) + 1 end\n"
        "return Spin\n");
    CHECK(ScriptVM_ReloadFile(vm, "spin.lua"));
    for (int i = 0; i < 5; i++) ScriptVM_Update(vm, 0.1f);
    CHECK_NEAR(World_Get(world, entity, CTransform, tid)->position.y, 1.0, 1e-4);
    int starts = 0, reloads = 0, stops = 0;
    CHECK(ScriptVM_RunString(vm, "function counts() return starts or 0, reloads or 0, stops or 0 end", NULL));
    CHECK(ScriptVM_Call(vm, "counts", ">iii", &starts, &reloads, &stops));
    CHECK_EQ_INT(starts, 1);
    CHECK_EQ_INT(reloads, 1);

    // A broken reload keeps the old code
    errors = 0;
    put("spin.lua", "return {");
    CHECK(!ScriptVM_ReloadFile(vm, "spin.lua"));
    ScriptVM_Update(vm, 0.1f);
    CHECK_NEAR(World_Get(world, entity, CTransform, tid)->position.y, 0.8, 1e-4);

    // A failing update stops that script (logged once), until reloaded
    put("bad.lua", "return { update = function(self) error('nope') end }\n");
    Entity b = Scene_Create(world, "Bad", ENTITY_NULL);
    CScript *bs = World_AddRaw(world, b, World_FindComponent(world, "Script"));
    snprintf(bs->path, sizeof bs->path, "bad.lua");
    bs->enabled = true;
    errors = 0;
    for (int i = 0; i < 5; i++) ScriptVM_Update(vm, 0.1f);
    CHECK_EQ_INT(errors, 1);
    const char *why = ScriptVM_EntityError(vm, b);          // kept with its line number
    CHECK(why && strstr(why, "bad.lua:1:") && strstr(why, "nope"));
    CHECK(ScriptVM_EntityError(vm, entity) == NULL);
    put("bad.lua", "return { update = function(self) end }\n");
    CHECK(ScriptVM_ReloadFile(vm, "bad.lua"));
    CHECK(ScriptVM_EntityError(vm, b) == NULL);

    // Disabling stops it
    World_Get(world, entity, CScript, World_FindComponent(world, "Script"))->enabled = false;
    ScriptVM_Update(vm, 0.1f);
    CHECK(ScriptVM_Call(vm, "counts", ">iii", &starts, &reloads, &stops));
    CHECK_EQ_INT(stops, 1);
    CHECK_EQ_INT(ScriptVM_RunningCount(vm), 1);
    ScriptVM_Destroy(vm);
    World_Destroy(world);
}

// A file saved twice within a second, at the same size, still reloads once marked changed
TEST(marked_files_reload) {
    World *world = World_Create();
    ScriptVM *vm = vm_new(world);
    put("mark.lua", "value = 1\n");
    CHECK(ScriptVM_RunFile(vm, "mark.lua"));
    put("mark.lua", "value = 2\n");                      // same size; maybe the same second
    ScriptVM_MarkChanged(vm, "mark.lua");
    ScriptVM_MarkChanged(vm, "not_watched.lua");          // nothing happens
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 1);
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 0);          // once
    int value = 0;
    CHECK(ScriptVM_RunString(vm, "function get() return value end", NULL));
    CHECK(ScriptVM_Call(vm, "get", ">i", &value));
    CHECK_EQ_INT(value, 2);
    ScriptVM_Destroy(vm);
    World_Destroy(world);
}

TEST(limits_and_sandbox) {
    World *world = World_Create();
    ScriptVM *vm = vm_new(world);
    errors = 0;
    CHECK(!ScriptVM_RunString(vm, "while true do end", "loop"));
    CHECK(strstr(last_error, "instruction limit") != NULL);
    CHECK(!ScriptVM_RunString(vm, "local t = {} for i = 1, 1e9 do t[i] = ('x'):rep(1000) .. i end", "hog"));
    CHECK(ScriptVM_MemoryUsed(vm) < (16u << 20));
    CHECK(ScriptVM_RunString(vm, "assert(io == nil and package == nil and debug == nil and dofile == nil)\n"
                                 "assert(os.execute == nil and os.clock ~= nil)\n"
                                 "assert(load('return 1')() == 1)\n"
                                 "assert(Key.W == 87 and Key.SPACE == 32 and Mouse.LEFT == 0)", "sandbox"));
    // Still usable after errors
    CHECK(ScriptVM_RunString(vm, "x = 1", NULL));
    ScriptVM_Destroy(vm);
    World_Destroy(world);
}

TEST(bindings) {
    World *world = World_Create();
    ScriptVM *vm = vm_new(world);
    errors = 0;
    CHECK(!ScriptVM_RunString(vm, "Terrain.HeightAt(1, 1)", "noterrain"));
    Terrain *terrain = Terrain_Create(8, 1);
    for (int z = 0; z <= 8; z++)
        for (int x = 0; x <= 8; x++) Terrain_SetSample(terrain, x, z, 3);
    ScriptVM_SetTerrain(vm, terrain);
    CHECK(ScriptVM_RunString(vm,
        "assert(math.abs(Terrain.HeightAt(4, 4) - 3) < 1e-5)\n"
        "local hit, p = Terrain.Raycast({position = vector3(4, 10, 4), direction = vector3(0, -1, 0)}, 100)\n"
        "assert(hit and math.abs(p.y - 3) < 1e-4)\n"
        "local v = Noise.Fractal3(0.5, 0.25, 0.125, 3)\n"
        "assert(v >= -1 and v <= 1)\n"
        "Log.Print('from lua')", "bind"));
    ScriptVM_Destroy(vm);
    Terrain_Free(terrain);
    World_Destroy(world);
}

TEST(syntax_check) {
    char err[256];
    CHECK(Script_CheckSyntax("return { x = 1 }", "a.lua", err, sizeof err));
    CHECK_EQ_INT(err[0], 0);
    CHECK(!Script_CheckSyntax("local x = 1\nreturn {", "scripts/a.lua", err, sizeof err));
    CHECK(strncmp(err, "scripts/a.lua:2:", 16) == 0);
    CHECK(!Script_CheckSyntax("x = = 1", NULL, NULL, 0));
}

TEST(debugger_breakpoints_and_steps) {
    World *world = World_Create();
    ScriptVM *vm = vm_new(world);
    put("dbg.lua", "function f(a)\n  local b = a * 2\n  local t = { x = 1, y = 'two' }\n  local c = b + 1\n  return c\nend\n");
    CHECK(ScriptVM_RunFile(vm, "dbg.lua"));
    double r = 0;
    ScriptDebugStop st;
    CHECK(!ScriptDebug_TakeStop(vm, &st));
    // a breakpoint: the call finishes, and the stop has the values at that line
    const char *scripts[] = { "dbg.lua" };
    int lines[] = { 4 };
    ScriptDebug_SetBreakpoints(vm, scripts, lines, 1);
    CHECK(ScriptVM_Call(vm, "f", "n>n", 2.0, &r));
    CHECK_NEAR(r, 5, 1e-9);
    CHECK(ScriptDebug_TakeStop(vm, &st));
    CHECK_EQ_INT(st.line, 4);
    CHECK(strstr(st.function, "function (line 1)") != NULL);
    CHECK_EQ_INT(st.var_count, 3);
    CHECK(strcmp(st.vars[0].name, "a") == 0 && strcmp(st.vars[0].value, "2") == 0);
    CHECK(strcmp(st.vars[1].name, "b") == 0 && strcmp(st.vars[1].value, "4") == 0);
    CHECK(strcmp(st.vars[2].name, "t") == 0 && strstr(st.vars[2].value, "x=1") && strstr(st.vars[2].value, "y=\"two\""));
    CHECK(st.stack_count >= 1);
    // while a stop waits, no more are noted; a step goes on and stops at the next line (INTO: any)
    CHECK(ScriptVM_Call(vm, "f", "n>n", 3.0, &r));
    CHECK(ScriptDebug_TakeStop(vm, &st) && st.var_count == 3 && strcmp(st.vars[0].value, "2") == 0);     // still the first stop
    ScriptDebug_Step(vm, SCRIPT_STEP_INTO);
    CHECK(!ScriptDebug_TakeStop(vm, &st));
    CHECK(ScriptVM_Call(vm, "f", "n>n", 3.0, &r));
    CHECK(ScriptDebug_TakeStop(vm, &st));
    CHECK_EQ_INT(st.line, 2);                       // the first line that runs
    CHECK(strcmp(st.vars[0].value, "3") == 0);
    // Continue (no step): goes on to the breakpoint
    ScriptDebug_Step(vm, SCRIPT_STEP_NONE);
    CHECK(ScriptVM_Call(vm, "f", "n>n", 10.0, &r));
    CHECK(ScriptDebug_TakeStop(vm, &st) && st.line == 4 && strcmp(st.vars[1].value, "20") == 0);
    // no breakpoints: nothing is noted
    ScriptDebug_Step(vm, SCRIPT_STEP_NONE);
    ScriptDebug_SetBreakpoints(vm, NULL, NULL, 0);
    CHECK(ScriptVM_Call(vm, "f", "n>n", 1.0, &r));
    CHECK(!ScriptDebug_TakeStop(vm, &st));
    ScriptVM_Destroy(vm);
    World_Destroy(world);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    Log_SetHook(hook, NULL);
    MakeDirectory(DIR);
    RUN(run_and_call);
    RUN(world_and_views);
    RUN(lua_writes_are_stamped);
    RUN(entity_scripts_and_reload);
    RUN(marked_files_reload);
    RUN(limits_and_sandbox);
    RUN(bindings);
    RUN(syntax_check);
    RUN(debugger_breakpoints_and_steps);
    remove(DIR "/dbg.lua");
    remove(DIR "/spin.lua");
    remove(DIR "/bad.lua");
    return TEST_RESULT();
}
