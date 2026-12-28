// Rust scripts from beginning to end, as test_native_scripts.c does it for C++. The scripts are in tests/rust.
#include "test.h"
#include "test_files.h"
#include "script/native_scripts.h"
#include "app/toolchains.h"
#include "engine/game_runtime.h"
#include "engine/reflect.h"
#include "engine/scene.h"
#include "engine/script.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

#define DIR "test_native_rust_tmp"

typedef struct { float speed; int32_t lives; uint32_t bits; bool on; Vector3 aim; Color tint; char title[8]; uint32_t target; int32_t mode; float marks[3]; } Probe;
static const char *const modes[] = { "Idle", "Walk", "Run" };
static const FieldInfo probe_fields[] = {
    REFLECT_FIELD(Probe, speed, FIELD_F32), REFLECT_FIELD(Probe, lives, FIELD_I32), REFLECT_FIELD(Probe, bits, FIELD_U32),
    REFLECT_FIELD(Probe, on, FIELD_BOOL), REFLECT_FIELD(Probe, aim, FIELD_VEC3), REFLECT_FIELD(Probe, tint, FIELD_COLOR),
    REFLECT_FIELD(Probe, title, FIELD_STRING), REFLECT_FIELD(Probe, target, FIELD_ENTITY),
    REFLECT_FIELD(Probe, mode, FIELD_ENUM, .enum_names = modes, .enum_count = 3), REFLECT_FIELD(Probe, marks, FIELD_F32),
};
static const Probe probe_defaults = { .speed = 5, .lives = 3, .tint = { 1, 2, 3, 255 }, .title = "hero", .marks = { 1, 2, 3 } };
static const TypeInfo ProbeType = REFLECT_TYPE(Probe, probe_fields, &probe_defaults);

static char      root[1024];
static World    *world;
static Project   project;
static GameHost  host;
static ScriptVM *vm;

static void begin(void) {
    world = World_Create();
    Scene_Register(world);
    World_RegisterComponent(world, &ProbeType);
    host = (GameHost){ .api_version = GAME_API_VERSION, .project = &project, .world = world, .in_editor = true };
    GameRuntime_Start(&host, NULL);
    vm = host.scripts;
    ScriptVM_SetBaseDir(vm, root);
}

static void end(void) {
    GameRuntime_Stop(&host);
    World_Destroy(world);
}

static NativeState build(void) { NativeScripts_BuildNow(root); return NativeScripts_State(); }

static Entity scripted(const char *path) {
    Entity e = Scene_Create(world, path, ENTITY_NULL);
    CScript *s = World_AddRaw(world, e, Script_Register(world));
    snprintf(s->path, sizeof s->path, "%s", path);
    s->enabled = true;
    return e;
}

static bool lua(const char *code) { return ScriptVM_RunString(vm, code, "check"); }

// A script of tests/rust in the project, with VERSION replaced
static void put(const char *name, int version) {
    char *code = LoadFileText(TextFormat(EB_SOURCE_DIR "/editor/tests/rust/%s.rs", name));
    CHECK(code != NULL);
    if (!code) return;
    for (char *at = strstr(code, "VERSION"); at; at = strstr(at, "VERSION")) { memset(at, ' ', 7); *at = (char)('0' + version); }
    static int times = 0;                      // each a little longer: two in one second are still seen as different
    static char text[16000];
    snprintf(text, sizeof text, "%s%*s", code, ++times, "\n");
    put_text(TextFormat(DIR "/assets/scripts/%s.rs", name), text);
    UnloadFileText(code);
}

// ---------- Tests ----------

TEST(not_built_yet) {
    begin();
    Entity e = scripted("assets/scripts/counter.rs");
    ScriptVM_Update(vm, 0.1f);
    const char *error = ScriptVM_EntityError(vm, e);
    CHECK(error && strstr(error, "not built yet"));
    end();
}

TEST(values_and_functions) {
    put("shared", 1);
    put("values", 1);
    put("bad", 1);
    put_text(DIR "/assets/scripts/sub folder/type.rs", "use endbullet::prelude::*;\nstruct Type;\nimpl EntityScript for Type { fn new(_: Entity) -> Self { Lua.set(\"typed\", true); Type } }\nentity_script!(Type);\n");
    CHECK_EQ_INT(build(), NATIVE_READY);
    begin();
    CHECK(lua("function echo(...) return ... end function kind(v) return math.type(v) or type(v) end function apply(f, ...) return f(...) end\n"
              "function mode_of(e) return world:get(e, 'Probe').mode end\n"
              "shared = { n = 1, twice = function(x) return x * 2 end }"));
    Entity e = scripted("assets/scripts/values.rs"), type = scripted("assets/scripts/sub folder/type.rs");
    ScriptVM_Update(vm, 0.1f);
    const char *error = ScriptVM_EntityError(vm, e);
    if (error) printf("    %s\n", error);
    CHECK(error == NULL);
    CHECK(ScriptVM_EntityError(vm, type) == NULL);
    CHECK(lua("assert(done == true and typed == true); Events.emit('later', 2.5); Events.emit('later', 1); assert(later == 3.5)"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), 0);
    end();
}

TEST(errors_and_reload) {
    begin();
    Entity counter = scripted("assets/scripts/counter.rs"), bad = scripted("assets/scripts/bad.rs"), none = scripted("assets/scripts/shared.rs");
    ScriptVM_Update(vm, 0.1f);
    ScriptVM_Update(vm, 0.1f);
    CHECK(ScriptVM_CallMethod(vm, counter, "on_trigger_enter", bad));
    CHECK(!ScriptVM_CallMethod(vm, counter, "on_trigger_exit", bad));      // it has none
    CHECK(lua("assert(count == 102 and starts == 1 and other ~= nil); Events.emit('ping'); assert(pinged == 1)"));
    CHECK(ScriptVM_EntityError(vm, counter) == NULL);
    const char *error = ScriptVM_EntityError(vm, bad);
    CHECK(error && strcmp(error, "assets/scripts/bad.rs:8: update: on purpose") == 0);
    error = ScriptVM_EntityError(vm, none);
    CHECK(error && strstr(error, "no script in it"));
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 0);

    // One that does not compile: the old code goes on, and the error has its place
    put_text(DIR "/assets/scripts/bad.rs", "use endbullet::prelude::*;\npub fn x() { nonsense(); }\n");
    CHECK_EQ_INT(build(), NATIVE_FAILED);
    error = NativeScripts_FileError("assets/scripts/bad.rs");
    CHECK(error && strncmp(error, "assets/scripts/bad.rs:2", 23) == 0);
    CHECK(NativeScripts_FileError("assets/scripts/counter.rs") == NULL);
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 0);

    // New code: kept fields stay, others start again; so do the functions it had given
    put("bad", 2);
    put("counter", 2);
    CHECK_EQ_INT(build(), NATIVE_READY);
    CHECK(NativeScripts_FileError("assets/scripts/bad.rs") == NULL);
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 1);
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 0);
    CHECK(ScriptVM_EntityError(vm, bad) == NULL);
    CHECK(lua("assert(reloads == 1); Events.emit('ping'); assert(pinged == 3, pinged)"));
    ScriptVM_Update(vm, 0.1f);
    CHECK(lua("assert(count == 103 and starts == 2, count); assert(seen[1] == 2 and seen[2] == 'set' and seen[3] == 3 and seen[4] == 4 and seen[5] == 1)"));

    // A script that destroys its own entity runs to its end first
    CHECK(lua("leave = true"));
    ScriptVM_Update(vm, 0.1f);
    ScriptVM_Update(vm, 0.1f);
    CHECK(!World_IsAlive(world, counter));
    CHECK(lua("assert(left == 104 and stopped == 104, stopped)"));
    end();
}

TEST(parked_levels) {
    put("counter", 1);
    CHECK_EQ_INT(build(), NATIVE_READY);
    begin();
    CHECK(lua("starts = nil"));
    Entity counter = scripted("assets/scripts/counter.rs"), other = Scene_Create(world, "other", ENTITY_NULL);
    GameRuntime_PreUpdate(&host, 0.1f);
    GameRuntime_PreUpdate(&host, 0.1f);
    CHECK(lua("assert(count == 102 and starts == 1); Level.load('b', { park = 'a', build = function() end })"));
    GameRuntime_PreUpdate(&host, 0.1f);
    CHECK(!World_IsAlive(world, counter) && !World_IsAlive(world, other));
    CHECK(lua("Events.emit('ping'); assert(pinged == nil and stopped == nil); Level.resume('a')"));
    GameRuntime_PreUpdate(&host, 0.1f);
    CHECK(World_IsAlive(world, counter) && World_IsAlive(world, other));
    CHECK(lua("assert(count == 103 and starts == 1 and seen[3] == 3 and seen[5] == 3, count); Events.emit('ping'); assert(pinged == 1)"));

    // Built again while it is parked: the same rules as any new code, once it is back
    CHECK(lua("Level.load('b', { park = 'a', build = function() end })"));
    GameRuntime_PreUpdate(&host, 0.1f);
    put("counter", 2);
    CHECK_EQ_INT(build(), NATIVE_READY);
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 1);
    GameRuntime_PreUpdate(&host, 0.1f);
    CHECK(lua("assert(count == 103); Events.emit('ping'); assert(pinged == 1); Level.resume('a')"));
    GameRuntime_PreUpdate(&host, 0.1f);
    CHECK(lua("assert(count == 104 and seen[1] == 2 and seen[3] == 4 and seen[5] == 1, count); Events.emit('ping'); assert(pinged == 3, pinged)"));
    CHECK(ScriptVM_EntityError(vm, counter) == NULL);
    end();
}

// The kept fields are in a saved game too; start is not called again
TEST(saved_games) {
    put("counter", 1);
    CHECK_EQ_INT(build(), NATIVE_READY);
    begin();
    CHECK(lua("starts = nil"));
    Entity counter = scripted("assets/scripts/counter.rs");
    GameRuntime_PreUpdate(&host, 0.1f);
    GameRuntime_PreUpdate(&host, 0.1f);
    CHECK(lua("assert(count == 102 and starts == 1); assert(Save.game('native', nil, { whole = true }))"));
    GameRuntime_PreUpdate(&host, 0.1f);
    CHECK(lua("assert(count == 103); Save.load_game('native')"));
    GameRuntime_PreUpdate(&host, 0.1f);
    CHECK(World_IsAlive(world, counter));
    CHECK(lua("assert(count == 103 and starts == 1, count)"));
    CHECK(ScriptVM_EntityError(vm, counter) == NULL);
    end();
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);          // what it wrote is there if it hangs
    if (!Toolchains_Status(TOOL_RUST).found) { printf("no Rust here: left out\n"); return TEST_RESULT(); }
    remove_tree(DIR);
    MakeDirectory(DIR);
    snprintf(root, sizeof root, "%s/%s", GetWorkingDirectory(), DIR);
    for (char *c = root; *c; c++) if (*c == '\\') *c = '/';
    MakeDirectory(DIR "/assets");
    MakeDirectory(DIR "/assets/scripts");
    MakeDirectory(DIR "/assets/scripts/sub folder");
    put("counter", 1);
    RUN(not_built_yet);
    RUN(values_and_functions);
    RUN(errors_and_reload);
    RUN(parked_levels);
    RUN(saved_games);
    NativeScripts_Stop();
    remove_tree(DIR);
    return TEST_RESULT();
}
