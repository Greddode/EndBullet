// Script languages (script_language.h) with a very small one: a .toy file has a line for each
// function it has, "update add 2" or "stop fail". It runs next to Lua, through the same VM.
#include "test.h"
#include "test_files.h"
#include "engine/script.h"
#include "engine/script_language.h"
#include "engine/scene.h"
#include "engine/log.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DIR "test_script_language_tmp"

// ---------- The toy language ----------

#define MAX 8
typedef struct { char path[128], text[512]; } Module;
typedef struct { bool used; int module; Entity e; double total; char last_text[32]; } Object;
typedef struct { ScriptVM *vm; Module modules[MAX]; int module_count; Object objects[MAX]; } Toy;

static Toy *toy;                 // the one state there is
static int  created, destroyed;

static void *toy_create(ScriptVM *vm, const ScriptVMOptions *limits) {
    CHECK(limits && limits->memory_limit == 16u << 20);
    toy = calloc(1, sizeof *toy);
    if (toy) toy->vm = vm;
    created++;
    return toy;
}
static void toy_destroy(void *state) { free(state); toy = NULL; destroyed++; }

static bool toy_run(void *state, const char *code, const char *name) {
    char msg[128];
    if (strncmp(code, "ok", 2) == 0) return true;
    snprintf(msg, sizeof msg, "%s:1: not ok", name);
    Script_ReportError(((Toy *)state)->vm, msg);
    return false;
}

static bool toy_load(void *state, const char *path, const char *code, const char *name) {
    Toy *t = state;
    if (strstr(code, "syntax error")) return toy_run(state, "", name);
    int i = 0;
    while (i < t->module_count && strcmp(t->modules[i].path, path) != 0) i++;
    if (i == t->module_count) t->module_count++;
    snprintf(t->modules[i].path, sizeof t->modules[i].path, "%s", path);
    snprintf(t->modules[i].text, sizeof t->modules[i].text, "%s", code);
    return true;
}

static int toy_new(void *state, const char *path, Entity e) {
    Toy *t = state;
    int m = 0, i = 0;
    while (m < t->module_count && strcmp(t->modules[m].path, path) != 0) m++;
    CHECK(m < t->module_count);
    while (t->objects[i].used) i++;
    t->objects[i] = (Object){ .used = true, .module = m, .e = e };
    return i + 1;
}
static void toy_free(void *state, int instance) { ((Toy *)state)->objects[instance - 1].used = false; }

static ScriptCallResult toy_call(void *state, int instance, const char *function, const ScriptValue *args, int n) {
    Toy *t = state;
    Object *o = &t->objects[instance - 1];
    char find[64], what[16] = "";
    double x = 0;
    snprintf(find, sizeof find, "%s ", function);
    const char *line = strstr(t->modules[o->module].text, find);
    if (!line) return SCRIPT_CALL_MISSING;
    sscanf(line + strlen(find), "%15s %lf", what, &x);
    if (strcmp(what, "fail") == 0) {
        Script_ReportError(t->vm, "script.toy:7: failed on purpose");
        return SCRIPT_CALL_FAILED;
    }
    if (strcmp(what, "add") == 0) o->total += x;
    if (strcmp(what, "keep") == 0) {
        if (n && args[0].kind == SCRIPT_NUMBER) o->total = args[0].as.number;
        if (n && args[0].kind == SCRIPT_ENTITY) o->total = args[0].as.entity;
        if (n && args[0].kind == SCRIPT_STRING) snprintf(o->last_text, sizeof o->last_text, "%s", args[0].as.string);
    }
    return SCRIPT_CALL_OK;
}
static bool toy_syntax(const char *code, const char *name, char *err, size_t size) {
    if (!strstr(code, "syntax error")) return true;
    snprintf(err, size, "%s:1: bad toy", name);
    return false;
}
static size_t toy_memory(void *state) { (void)state; return sizeof(Toy); }

static const ScriptLanguage TOY = {
    .version = SCRIPT_LANGUAGE_VERSION, .name = "Toy", .extensions = ".toy;.toy2", .create = toy_create, .destroy = toy_destroy,
    .run = toy_run, .load_module = toy_load, .new_instance = toy_new, .free_instance = toy_free, .call = toy_call,
    .check_syntax = toy_syntax, .memory_used = toy_memory,
};

// ---------- Tests ----------

static World    *world;
static ScriptVM *vm;

static void begin(void) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    CHECK(Script_RegisterLanguage(&TOY));
    world = World_Create();
    ScriptVMOptions o = { 16u << 20, 1000000 };
    vm = ScriptVM_Create(world, &o);
    ScriptVM_SetBaseDir(vm, DIR);
    created = destroyed = 0;
}
static void end(void) { ScriptVM_Destroy(vm); World_Destroy(world); remove_tree(DIR); }

static Entity scripted(const char *path) {
    Entity e = Scene_Create(world, path, ENTITY_NULL);
    CScript *s = World_AddRaw(world, e, Script_Register(world));
    snprintf(s->path, sizeof s->path, "%s", path);
    s->enabled = true;
    return e;
}

TEST(registering) {
    begin();
    CHECK_EQ_INT(Script_LanguageCount(), 2);
    CHECK(Script_RegisterLanguage(&TOY));                    // again: no harm
    CHECK_EQ_INT(Script_LanguageCount(), 2);
    ScriptLanguage other = TOY;
    other.extensions = ".new;.lua";
    CHECK(!Script_RegisterLanguage(&other));                 // Lua's
    other.extensions = ".new";
    other.version++;
    CHECK(!Script_RegisterLanguage(&other));
    CHECK(strcmp(Script_LanguageOf("a/b.toy2")->name, "Toy") == 0);
    CHECK(strcmp(Script_LanguageOf("a/b.lua")->name, "Lua") == 0);
    CHECK(strcmp(Script_LanguageOf("a/b.vcode")->name, "Lua") == 0);
    CHECK(Script_LanguageOf("a/b.new") == NULL);
    char err[64];
    CHECK(!Script_CheckSyntax("syntax error", "x.toy", err, sizeof err) && strcmp(err, "x.toy:1: bad toy") == 0);
    CHECK(Script_CheckSyntax("syntax error", "x.toy", NULL, 0) == false);
    CHECK(!Script_CheckSyntax("local = 1", "x.lua", err, sizeof err) && strstr(err, "x.lua:1:"));
    end();
}

TEST(next_to_lua) {
    begin();
    put_text(DIR "/a.toy", "start add 10\nupdate add 2\non_hit keep\n");
    put_text(DIR "/b.lua", "return { start = function(s) n = 0 end, update = function(s, dt) n = n + dt end, on_hit = function(s, e) hit = e end }");
    size_t lua_only = ScriptVM_MemoryUsed(vm);
    Entity b = scripted("b.lua");
    ScriptVM_Update(vm, 0.5f);
    CHECK_EQ_INT(created, 0);                                // a language is started when a file needs it
    Entity a = scripted("a.toy"), a2 = scripted("a.toy");
    ScriptVM_Update(vm, 0.5f);
    CHECK_EQ_INT(created, 1);
    CHECK(ScriptVM_MemoryUsed(vm) >= lua_only + sizeof(Toy));
    CHECK_EQ_INT(ScriptVM_RunningCount(vm), 3);
    CHECK_NEAR(toy->objects[0].total, 12, 1e-9);
    ScriptVM_Update(vm, 0.5f);
    CHECK_NEAR(toy->objects[1].total, 14, 1e-9);
    CHECK(ScriptVM_CallMethod(vm, a, "on_hit", b));
    CHECK(ScriptVM_CallMethod(vm, b, "on_hit", a));
    CHECK(!ScriptVM_CallMethod(vm, a, "on_other", b));
    int first = toy->objects[0].e == a ? 0 : 1;
    CHECK_NEAR(toy->objects[first].total, b, 1e-9);
    CHECK(ScriptVM_RunString(vm, "assert(n == 1.5 and hit)", "check"));
    World_DestroyEntity(world, a2);                          // only that one stops
    ScriptVM_Update(vm, 0.5f);
    CHECK_EQ_INT(ScriptVM_RunningCount(vm), 2);
    CHECK(toy->objects[first].used && !toy->objects[1 - first].used);
    put_text(DIR "/run.toy", "ok");
    put_text(DIR "/bad.toy", "no");
    CHECK(ScriptVM_RunFile(vm, "run.toy"));
    CHECK(!ScriptVM_RunFile(vm, "bad.toy"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), 1);
    end();
    CHECK_EQ_INT(destroyed, 1);
}

TEST(errors_and_reload) {
    begin();
    put_text(DIR "/a.toy", "update fail\n");
    put_text(DIR "/b.toy", "syntax error");
    Entity a = scripted("a.toy"), b = scripted("b.toy"), none = scripted("c.nothing");
    put_text(DIR "/c.nothing", "x");
    ScriptVM_Update(vm, 0.1f);
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), 3);
    ScriptVM_Update(vm, 0.1f);
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), 3);                // each is reported once, then left alone
    CHECK(strcmp(ScriptVM_EntityError(vm, a), "script.toy:7: failed on purpose") == 0);
    CHECK(strcmp(ScriptVM_EntityError(vm, b), "b.toy:1: not ok") == 0);
    CHECK(strstr(ScriptVM_EntityError(vm, none), ".nothing") != NULL);
    CHECK(!ScriptVM_CallMethod(vm, a, "update", b));

    toy->objects[0].total = 5;                               // the entity's own state outlives a reload
    put_text(DIR "/a.toy", "update add 1\nreload add 100\n");
    put_text(DIR "/b.toy", "start add 3\nupdate add 0\n");
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 2);
    CHECK(!ScriptVM_EntityError(vm, a) && !ScriptVM_EntityError(vm, b));
    CHECK_NEAR(toy->objects[0].total, 105, 1e-9);
    CHECK_NEAR(toy->objects[1].total, 3, 1e-9);              // its first load had failed: it starts now
    put_text(DIR "/a.toy", "a syntax error now\n");
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 0);
    ScriptVM_Update(vm, 0.1f);
    CHECK_NEAR(toy->objects[0].total, 106, 1e-9);            // the working version stays
    end();
}

int main(void) {
    RUN(registering);
    RUN(next_to_lua);
    RUN(errors_and_reload);
    return TEST_RESULT();
}
