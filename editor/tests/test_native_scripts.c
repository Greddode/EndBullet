// C++ scripts from beginning to end: a project's files are built as the editor builds them
// (editor/script/native_scripts.c), and run in a game (engine/src/scripting/script_native.c,
// engine/languages/cpp), which takes up what is built while it runs.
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

#define CHECK_EQ_STR(a, b) CHECK(strcmp(a, b) == 0)
#define DIR "test_native_scripts_tmp"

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
static void put(const char *rel, const char *text) { put_text(TextFormat(DIR "/%s", rel), text); }

// ---------- The scripts ----------

static const char values_cpp[] =
    "#include <endbullet.hpp>\n"
    "#include \"shared.hpp\"\n"
    "using namespace eb;\n"
    "struct Item : EntityScript {\n"
    "    void start() override {\n"
    "        // Values there and back\n"
    "        check(Lua.call(\"echo\", 5).as<int>() == 5, \"integer\");\n"
    "        check(Lua.call(\"kind\", 5) == \"integer\" && Lua.call(\"kind\", 1.5) == \"float\" && Lua.call(\"kind\", nil) == \"nil\", \"kinds\");\n"
    "        check(Lua.call(\"echo\", \"h\\xc3\\xa9\").as<std::string>() == \"h\\xc3\\xa9\", \"text\");\n"
    "        check(Lua.call(\"echo\", std::string(\"a\\0b\", 3)).as<std::string>().size() == 3, \"text with a zero\");\n"
    "        check(Lua.call(\"echo\", Vector3{ 1, 2, 3 }).as<Vector3>() == Vector3{ 1, 2, 3 }, \"vector\");\n"
    "        check(Lua.call(\"echo\", std::vector<int>{ 4, 5, 6 }).as<std::vector<int>>() == std::vector<int>{ 4, 5, 6 }, \"list\");\n"
    "        Value t = Value::table({ { \"a\", 1 }, { \"list\", Value::list({ 1, \"two\", true }) } });\n"
    "        check(Lua.call(\"echo\", t) == t, \"table\");\n"
    "        check(Lua.call(\"echo\", t)[\"list\"][1] == \"two\" && t[\"nope\"].is_nil() && t[\"list\"].size() == 3, \"parts of a table\");\n"
    "        Value copy = t; copy.set(\"a\", 2); check(t[\"a\"] == 1 && copy[\"a\"] == 2, \"copies are copies\");\n"
    "        fails([&] { t[\"a\"].as<std::string>(); }, \"expected a text\");\n"
    "        // What Lua has is live\n"
    "        Object shared = Lua[\"shared\"].as<Object>();\n"
    "        shared.set(\"n\", 7); check(Lua[\"shared\"][\"n\"] == 7, \"live\"); check(shared.call(\"twice\", 4) == 8, \"call\");\n"
    "        check(shared == Lua[\"shared\"].as<Object>(), \"same object\");\n"
    "        // The engine's functions\n"
    "        fails([] { world.position(no_entity); }, \"\");\n"
    "        Entity child = world.spawn(\"child\", entity);\n"
    "        check(world.parent(child) == entity && world.parent(entity) == no_entity, \"parent\");\n"
    "        world.set_position(child, { 1, 2, 3 }); check(world.position(child) == Vector3{ 1, 2, 3 }, \"position\");\n"
    "        check(world.children(entity) == std::vector<Entity>{ child }, \"children\");\n"
    "        check(!Physics::raycast({ 0, 50, 0 }, { 0, 1, 0 }, 10, { .triggers = true }), \"no hit\");\n"
    "        world.add<Collider>(child); world.set_position(child, { 0, 0, 0 });\n"
    "        Random::seed(5); int64_t a = Random::int_(1, 1000000); Random::seed(5); check(a == Random::int_(1, 1000000), \"random\");\n"
    "        RandomStream dice = Random::new_(3); check(dice.int_(2, 2) == 2 && !dice.state().empty(), \"stream\");\n"
    "        auto [x, y, floor] = Grid::to_cell({ 0, 0, 0 }); check(x == 0 && y == 0 && floor == 0, \"several results\");\n"
    "        InventoryObject bag = Inventory::new_(4, { .name = \"bag\" });\n"
    "        check(bag.size() == 4 && bag.name() == \"bag\" && !bag.get(1), \"class fields\"); bag.set_money(2.5); check(bag.money() == 2.5, \"set field\");\n"
    "        check(Key::W == int64_t('W') && Lua.call(\"echo\", Key::W) == Key::W, \"constants\");\n"
    "        // Events, with functions of every kind\n"
    "        Events::on(\"hit\", [this](Entity who, double much) { check(who == entity, \"who\"); total += much; });\n"
    "        Events::emit(\"hit\", entity, 2); Events::emit(\"hit\", entity, 3.5); check(total == 5.5, \"events\");\n"
    "        int64_t handle = Events::on(\"off\", [this] { total = 0; }); Events::off(handle); Events::emit(\"off\"); check(total == 5.5, \"off\");\n"
    "        Function other = [this] { total = 1; }; Events::on(\"off\", other); Events::emit(\"off\"); check(total == 1, \"a function of its own\");\n"
    "        check(Lua.call(\"apply\", [](int x) { return x * 3; }, 5) == 15, \"a function's result\");\n"
    "        fails([] { Lua.call(\"apply\", [](int) { throw std::runtime_error(\"mine\"); }, 5); }, \"mine\");\n"
    "        fails([] { Lua.call(\"nope\"); }, \"no function called nope\");\n"
    "        // Components\n"
    "        Probe &p = world.add<Probe>(entity);\n"
    "        check(p.speed == 5 && p.lives == 3 && p.tint == Color{ 1, 2, 3 } && p.title == \"hero\" && p.marks[2] == 3, \"defaults\");\n"
    "        p.title = \"much too long\"; check(p.title == \"much to\", \"cut off\"); p.mode = Probe::Mode::Run; p.target = child; p.aim += Vector3{ 0, 1, 0 };\n"
    "        check(Lua.call(\"mode_of\", entity) == \"Run\", \"seen from Lua\");\n"
    "        check(!world.get<Light>(entity) && world.has<Probe>(entity) && world.count<Probe>() == 1 && !world.get<Probe>(no_entity), \"get\");\n"
    "        world.add(child, Probe{ .speed = 9, .lives = 1 }); double sum = 0; int n = 0;\n"
    "        for (auto [e, probe, transform] : world.each<Probe, Transform>()) { sum += probe.speed; n++; world.remove<Probe>(e); }\n"
    "        check(n == 2 && sum == 14 && world.count<Probe>() == 0, \"each\");\n"
    "        Lua.set(\"done\", true);\n"
    "    }\n"
    "    double total = 0;\n"
    "};\n"
    "EB_ENTITY_SCRIPT(Item)\n";

static const char shared_hpp[] =
    "#pragma once\n#include <endbullet.hpp>\n"
    "inline void check(bool ok, const char *what) { if (!ok) throw eb::Error(std::string(\"wrong: \") + what); }\n"
    "template <class F> void fails(F f, const char *text) {\n"
    "    try { f(); } catch (const std::exception &e) { if (!strstr(e.what(), text)) throw eb::Error(std::string(\"failed with \") + e.what()); return; }\n"
    "    throw eb::Error(std::string(\"did not fail: \") + text);\n}\n";

// VERSION is replaced
static const char counter_cpp[] =
    "#include <endbullet.hpp>\nusing namespace eb;\n"
    "struct Counter : EntityScript {\n"
    "    int count = 0; std::string name = \"none\"; std::vector<float> list; Vector3 home; int lost = 0;\n"
    "    void start() override { Lua.set(\"starts\", Lua[\"starts\"].as<int>(0) + 1); count = 100; Events::on(\"ping\", [this] { Lua.set(\"pinged\", Lua[\"pinged\"].as<int>(0) + VERSION); }); }\n"
    "    void update(double) override { count++; lost++; name = \"set\"; list.push_back(1.5f); home.x = 4; Lua.set(\"count\", count); Lua.set(\"seen\", Value::list({ VERSION, name, list.size(), home.x, lost })); }\n"
    "    void on_trigger_enter(Entity other) override { Lua.set(\"other\", other); }\n"
    "    void stop() override { Lua.set(\"stopped\", VERSION); }\n"
    "    EB_KEEP(count, name, list, home)\n"
    "};\nEB_ENTITY_SCRIPT(Counter)\n";

static const char bad_cpp[] =
    "#include <endbullet.hpp>\nusing namespace eb;\n"
    "struct Bad : EntityScript {\n    void update(double) override { world.get<Transform>(entity); throw std::runtime_error(\"on purpose\"); }\n    void reload() override { Lua.set(\"reloads\", Lua[\"reloads\"].as<int>(0) + 1); }\n};\nEB_ENTITY_SCRIPT(Bad)\n";

static const char twin_cpp[] = "#include <endbullet.hpp>\nstruct Twin : eb::EntityScript {};\nEB_ENTITY_SCRIPT(Twin)\n";

static void put_counter(int version) {
    char text[4096], number[8];
    size_t n = 0;
    snprintf(number, sizeof number, "%d", version);
    for (const char *p = counter_cpp; *p;) {
        if (strncmp(p, "VERSION", 7) == 0) { n += (size_t)snprintf(text + n, sizeof text - n, "%s", number); p += 7; }
        else text[n++] = *p++;
    }
    text[n] = 0;
    put("assets/scripts/counter.cpp", text);
}

// ---------- Tests ----------

TEST(lines_of_compilers) {
    char out[200];
    NativeScripts_ShortLine("/home/me/my game", "/home/me/my game/assets/a.cpp:3:5: error: x", out, sizeof out);
    CHECK_EQ_STR(out, "assets/a.cpp:3:5: error: x");
    NativeScripts_ShortLine("C:/games/one", "C:\\games\\one\\assets\\sub\\a.cpp(3,5): error C2065: 'b\\n' (see x)", out, sizeof out);
    CHECK_EQ_STR(out, "assets/sub/a.cpp:3:5: error C2065: 'b\\n' (see x)");
    NativeScripts_ShortLine("C:/games/one", "a.cpp(12): warning C4100: y", out, sizeof out);
    CHECK_EQ_STR(out, "a.cpp:12: warning C4100: y");
    NativeScripts_ShortLine("/p", "In file included from /p/assets/a.cpp:1:", out, sizeof out);
    CHECK_EQ_STR(out, "In file included from assets/a.cpp:1:");
}

TEST(not_built_yet) {
    begin();
    Entity e = scripted("assets/scripts/counter.cpp");
    ScriptVM_Update(vm, 0.1f);
    const char *error = ScriptVM_EntityError(vm, e);
    CHECK(error && strstr(error, "not built yet"));
    end();
}

TEST(values_and_functions) {
    put("assets/scripts/shared.hpp", shared_hpp);
    put("assets/scripts/values.cpp", values_cpp);
    put("assets/scripts/bad.cpp", bad_cpp);
    put("assets/scripts/twin1.cpp", twin_cpp);
    put("assets/scripts/twin2.cpp", twin_cpp);
    put_counter(1);
    CHECK_EQ_INT(build(), NATIVE_READY);
    begin();
    CHECK(lua("function echo(...) return ... end function kind(v) return math.type(v) or type(v) end function apply(f, ...) return f(...) end\n"
              "function mode_of(e) return world:get(e, 'Probe').mode end\n"
              "shared = { n = 1, twice = function(x) return x * 2 end }"));
    Entity e = scripted("assets/scripts/values.cpp");
    ScriptVM_Update(vm, 0.1f);
    const char *error = ScriptVM_EntityError(vm, e);
    if (error) printf("    %s\n", error);
    CHECK(error == NULL);
    CHECK(lua("assert(done == true)"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), 0);
    end();
}

TEST(errors_and_reload) {
    begin();
    Entity counter = scripted("assets/scripts/counter.cpp"), bad = scripted("assets/scripts/bad.cpp"), none = scripted("assets/scripts/none.cpp"), twin = scripted("assets/scripts/twin2.cpp");
    ScriptVM_Update(vm, 0.1f);
    ScriptVM_Update(vm, 0.1f);
    CHECK(ScriptVM_CallMethod(vm, counter, "on_trigger_enter", bad));
    CHECK(!ScriptVM_CallMethod(vm, counter, "on_trigger_exit", bad));      // it has none
    CHECK(lua("assert(count == 102 and starts == 1 and other ~= nil); Events.emit('ping'); assert(pinged == 1)"));
    CHECK(ScriptVM_EntityError(vm, counter) == NULL);
    const char *error = ScriptVM_EntityError(vm, bad);
    CHECK(error && strcmp(error, "assets/scripts/bad.cpp: update: on purpose") == 0);
    error = ScriptVM_EntityError(vm, none);
    CHECK(error && strstr(error, "no script in it"));
    error = ScriptVM_EntityError(vm, twin);
    CHECK(error && strstr(error, "twin1.cpp") && strstr(error, "twin2.cpp") && strstr(error, "a class of the same name"));
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 0);

    // One that does not compile: the old code goes on, and the error has its place
    put("assets/scripts/bad.cpp", "#include <endbullet.hpp>\nint x = nonsense;\n");
    CHECK_EQ_INT(build(), NATIVE_FAILED);
    error = NativeScripts_FileError("assets/scripts/bad.cpp");
    CHECK(error && strncmp(error, "assets/scripts/bad.cpp:2", 24) == 0);
    CHECK(NativeScripts_FileError("assets/scripts/counter.cpp") == NULL);
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 0);

    // New code: kept fields stay, others start again; so do the functions it had given
    put("assets/scripts/bad.cpp", bad_cpp);
    put("assets/scripts/none.cpp", "#include <endbullet.hpp>\nstruct None : eb::EntityScript {};\nEB_ENTITY_SCRIPT(None)\n");
    put_counter(2);
    CHECK_EQ_INT(build(), NATIVE_READY);
    CHECK(NativeScripts_FileError("assets/scripts/bad.cpp") == NULL);
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 1);
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 0);
    CHECK(ScriptVM_EntityError(vm, bad) == NULL);
    CHECK(ScriptVM_EntityError(vm, none) == NULL);                         // built by now
    CHECK(lua("assert(reloads == 1); Events.emit('ping'); assert(pinged == 3, pinged)"));
    ScriptVM_Update(vm, 0.1f);
    CHECK(lua("assert(count == 103 and starts == 2, count); assert(seen[1] == 2 and seen[2] == 'set' and seen[3] == 3 and seen[4] == 4 and seen[5] == 1)"));
    end();
}

TEST(parked_levels) {
    put_counter(1);
    CHECK_EQ_INT(build(), NATIVE_READY);
    begin();
    CHECK(lua("starts = nil"));
    Entity counter = scripted("assets/scripts/counter.cpp"), other = Scene_Create(world, "other", ENTITY_NULL);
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
    put_counter(2);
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
    put_counter(1);
    CHECK_EQ_INT(build(), NATIVE_READY);
    begin();
    CHECK(lua("starts = nil"));
    Entity counter = scripted("assets/scripts/counter.cpp");
    GameRuntime_PreUpdate(&host, 0.1f);
    GameRuntime_PreUpdate(&host, 0.1f);
    CHECK(lua("assert(count == 102 and starts == 1); assert(Save.game('native', nil, { whole = true }))"));
    GameRuntime_PreUpdate(&host, 0.1f);
    CHECK(lua("assert(count == 103); Save.load_game('native')"));
    GameRuntime_PreUpdate(&host, 0.1f);
    CHECK(World_IsAlive(world, counter));
    CHECK(lua("assert(count == 103 and starts == 1, count); assert(seen[2] == 'set', seen[2])"));
    CHECK(ScriptVM_EntityError(vm, counter) == NULL);
    end();
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);          // what it wrote is there if it hangs
    RUN(lines_of_compilers);
    if (!Toolchains_Status(TOOL_CMAKE).found || !Toolchains_Status(TOOL_COMPILER).found) { printf("no CMake or compiler here: the rest is left out\n"); return TEST_RESULT(); }
    remove_tree(DIR);
    MakeDirectory(DIR);
    snprintf(root, sizeof root, "%s/%s", GetWorkingDirectory(), DIR);
    for (char *c = root; *c; c++) if (*c == '\\') *c = '/';
    MakeDirectory(DIR "/assets");
    MakeDirectory(DIR "/assets/scripts");
    put_counter(1);
    RUN(not_built_yet);
    RUN(values_and_functions);
    RUN(errors_and_reload);
    RUN(parked_levels);
    RUN(saved_games);
    NativeScripts_Stop();
    remove_tree(DIR);
    return TEST_RESULT();
}
