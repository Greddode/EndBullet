// Python (engine/languages/py) in a running game: the same engine as Lua's, from the other
// language. Needs the runtime library that the build puts into runtimes/.
#include "test.h"
#include "test_files.h"
#include "engine/game_runtime.h"
#include "engine/scene.h"
#include "engine/script.h"
#include "engine/script_language.h"
#include "engine/reflect.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

#define DIR "test_script_py_tmp"

typedef struct { float speed; int32_t lives; uint32_t bits; bool on; Vector3 aim; Color tint; char title[8]; uint32_t target; int32_t mode; float marks[3]; int32_t fixed; } Probe;
static const char *const modes[] = { "Idle", "Walk", "Run" };
static const FieldInfo probe_fields[] = {
    REFLECT_FIELD(Probe, speed, FIELD_F32), REFLECT_FIELD(Probe, lives, FIELD_I32), REFLECT_FIELD(Probe, bits, FIELD_U32),
    REFLECT_FIELD(Probe, on, FIELD_BOOL), REFLECT_FIELD(Probe, aim, FIELD_VEC3), REFLECT_FIELD(Probe, tint, FIELD_COLOR),
    REFLECT_FIELD(Probe, title, FIELD_STRING), REFLECT_FIELD(Probe, target, FIELD_ENTITY),
    REFLECT_FIELD(Probe, mode, FIELD_ENUM, .enum_names = modes, .enum_count = 3), REFLECT_FIELD(Probe, marks, FIELD_F32),
    REFLECT_FIELD(Probe, fixed, FIELD_I32, .flags = FIELD_READONLY),
};
static const Probe probe_defaults = { .speed = 5, .lives = 3, .tint = { 1, 2, 3, 255 }, .title = "hero", .marks = { 1, 2, 3 }, .fixed = 9 };
static const TypeInfo ProbeType = REFLECT_TYPE(Probe, probe_fields, &probe_defaults);

static World    *world;
static Project   project;
static GameHost  host;
static ScriptVM *vm;

static void begin(void) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    world = World_Create();
    Scene_Register(world);
    World_RegisterComponent(world, &ProbeType);
    host = (GameHost){ .api_version = GAME_API_VERSION, .project = &project, .world = world, .in_editor = true };
    GameRuntime_Start(&host, NULL);
    vm = host.scripts;
    ScriptVM_SetBaseDir(vm, DIR);
}

static void end(void) {
    GameRuntime_Stop(&host);
    World_Destroy(world);
    remove_tree(DIR);
}

// Every test file starts with these. fails runs text, so that it can try statements.
#define HELP "def eq(got, want):\n    if got != want or (got is None) != (want is None): raise Exception(f'got {got!r}, expected {want!r}')\n" \
             "def fails(code, text):\n    try:\n        exec(code)\n    except Exception as _e:\n        if text not in type(_e).__name__ + ': ' + str(_e): raise Exception(f'{code} failed with {type(_e).__name__}: {_e}, expected {text}')\n        return\n    raise Exception(f'did not fail: {code}')\n"

static bool run(const char *code) {
    static char text[16384];
    snprintf(text, sizeof text, HELP "%s", code);
    put_text(DIR "/run.py", text);
    int before = ScriptVM_ErrorCount(vm);
    return ScriptVM_RunFile(vm, "run.py") && ScriptVM_ErrorCount(vm) == before;
}

static Entity scripted(const char *path) {
    Entity e = Scene_Create(world, path, ENTITY_NULL);
    CScript *s = World_AddRaw(world, e, Script_Register(world));
    snprintf(s->path, sizeof s->path, "%s", path);
    s->enabled = true;
    return e;
}

static bool lua(const char *code) { return ScriptVM_RunString(vm, code, "check"); }

TEST(only_when_used) {
    begin();
    CHECK_EQ_INT(Script_LanguageCount(), 1);                  // a game of Lua scripts never loads it
    CHECK(Script_RuntimeLibrary(Script_RuntimeOf("a.py"))[0] != 0);
    CHECK(run("eq(1 + 1, 2)"));
    CHECK_EQ_INT(Script_LanguageCount(), 2);
    end();
}

TEST(values) {
    begin();
    CHECK(lua("function echo(...) return ... end "
              "function kind(v) return math.type(v) or type(v) end "
              "function text(v) if type(v) ~= 'table' then return tostring(v) end local n = {} for k in pairs(v) do n[#n + 1] = tostring(k) .. '=' .. text(v[k]) end table.sort(n) return '{' .. table.concat(n, ',') .. '}' end "
              "function make(what) return load('return ' .. what)() end "
              "shared = { list = { 'a', 'b' }, n = 1, sub = { x = 1 }, twice = function(x) return x * 2 end }"));
    CHECK(run("eq(Lua.kind(1), 'integer'); eq(Lua.kind(1.5), 'float'); eq(Lua.kind(1.0), 'float'); eq(Lua.kind(2 ** 53), 'integer')\n"
              "eq(Lua.kind(None), 'nil'); eq(Lua.kind('x'), 'string'); eq(Lua.kind(True), 'boolean'); eq(Lua.kind({}), 'table'); eq(Lua.kind(lambda: 1), 'function')\n"));
    CHECK(run("eq(Lua.echo(), None); eq(Lua.echo(5), 5); eq(Lua.echo(1, 'b'), (1, 'b')); eq(Lua.echo('hé 日'), 'hé 日')\n"
              "eq(len(Lua.echo('a\\x00b')), 3); eq(Lua.echo(float('nan')) != Lua.echo(float('nan')), True); eq(Lua.echo(float('inf')), float('inf'))\n"
              "eq(Lua.make('math.maxinteger'), 9223372036854775807); eq(Lua.make('1 << 40'), 2 ** 40)\n"));
    // Lists count from 0 here and from 1 there; everything else keeps its names
    CHECK(run("eq(Lua.text([10, 20]), '{1=10,2=20}'); eq(Lua.text((10, 20)), '{1=10,2=20}'); eq(Lua.text({'a': 1, 'b': {'c': [True]}}), '{a=1,b={c={1=true}}}')\n"
              "eq(Lua.text({7: 'x'}), '{7=x}'); eq(Lua.text([1, None, 3]), '{1=1,3=3}'); eq(Lua.text({'a': None}), '{}')\n"
              "eq(Lua.make('{1, 2, {3}}'), [1, 2, [3]]); eq(Lua.make('{a = 1, b = {c = {}}}'), {'a': 1, 'b': {'c': []}}); eq(Lua.make('{[5] = 1}'), {5: 1})\n"
              "t = Lua.make('{a = 1, b = {c = 2}}'); eq(t.a, 1); eq(t.b.c, 2); eq(t['a'], 1); eq(t.nope, None); t.d = 4; eq(t['d'], 4); eq(sorted(t.keys()), ['a', 'b', 'd']); eq(isinstance(t, dict), True)\n"
              "eq(t.get('zz', 3), 3); eq(len(t), 3); eq('a' in t, True); eq(sorted([k for k in t]), ['a', 'b', 'd']); fails('t[\"zz\"]', 'KeyError')\n"
              "eq(Lua.make('{x = 1, y = 2, z = 3}'), vector3(1, 2, 3)); eq(isinstance(Lua.make('{x = 1, y = 2}'), Vector2), True)\n"));
    CHECK(run("a = {}; a['a'] = a\nfails('Lua.echo(a)', 'contain itself'); fails(\"Lua.make('(function() local t = {} t.t = t return t end)()')\", 'contain itself')\n"
              "fails('Lua.echo({1, 2})', 'set'); fails('Lua.echo(object())', 'object')\n"
              "eq(len(Lua.echo(1, 2, 3)), 3)\n"));
    // What Lua has: live, not copied
    CHECK(run("s = Lua.shared; eq(s.n, 1); s.n = 7; eq(Lua.shared is s, True); eq(s.twice(4), 8); s.sub.x = 5; s.list.append('c'); eq(len(s.list), 3); eq(s.list[0], 'a'); eq(s.list[-1], 'c')\n"
              "eq([x + x for x in s.list], ['aa', 'bb', 'cc']); eq(list(s.list), ['a', 'b', 'c']); eq(s.list.pop(), 'c'); eq(repr(s.list), \"['a', 'b']\"); eq(str(s.sub), \"{'x': 5}\")\n"
              "eq(sorted(list(s)), ['list', 'n', 'sub', 'twice']); eq('n' in s, True); eq('nope' in s, False); del s.n; eq(s.n, None)\n"
              "s.fresh = []; eq(len(s.fresh), 0); s.fresh.extend([1, 2]); eq(list(s.fresh), [1, 2]); eq(2 in s.fresh, True); s.fresh.insert(0, 9); eq(list(s.fresh), [9, 1, 2]); s.fresh.remove(9); eq(s.fresh.index(2), 1)\n"
              "s.map = {}; s.map[40] = 'e'; eq(s.map[40], 'e'); eq(dict(s.sub.items()), {'x': 5}); fails('s.list[5]', 'IndexError')\n"));
    CHECK(lua("assert(shared.n == nil and shared.sub.x == 5 and #shared.list == 2 and shared.fresh[1] == 1 and shared.map[40] == 'e')"));
    end();
}

TEST(functions) {
    begin();
    CHECK(lua("function call(f, ...) return f(...) end function try(f) local ok, e = pcall(f) return tostring(e) end "
              "function keep(f) kept = f end function same(f) return kept == f end "
              "Dog = {} Dog.__index = Dog function Dog.new(n) return setmetatable({ name = n, plain = function(x) return x end }, Dog) end function Dog:bark(s) return self.name .. s end "
              "function in_coroutine(f) return coroutine.wrap(function() local x = f(1) coroutine.yield(x) end)() end"));
    CHECK(run("eq(Lua.call(lambda a, b: a + b, 2, 3), 5); eq(Lua.call(lambda t: t.x, {'x': 4, 'q': 1}), 4); eq(Lua.call(lambda: [1, 2]), [1, 2]); eq(Lua.call(lambda: None), None); eq(Lua.call(lambda: (1, 2)), [1, 2])\n"
              "f = lambda: 1\nLua.keep(f); eq(Lua.same(f), True); eq(Lua.same(lambda: 1), False); eq(Lua.kept(), 1)\n"
              "d = Lua.Dog.new('Rex'); eq(d.bark('!'), 'Rex!'); eq(d.plain(3), 3); eq(d.name, 'Rex'); bark = d.bark; eq(bark('?'), 'Rex?')\n"
              "eq(Lua.in_coroutine(lambda x: Lua.call(lambda y: y + 1, x)), 2)\n"
              "def mine(): raise ValueError('mine')\n"
              "def none(): None.x\n"
              "eq(Lua.try_ if False else 1, 1); trying = Lua['try']; eq(trying(mine).endswith('mine'), True); eq(trying(none).startswith('run.py:'), True)\n"
              "fails('Lua.call(mine)', 'mine'); fails(\"Lua.error('from Lua')\", 'from Lua')\n"));
    // Several results are a tuple; parameters go by position or by name
    CHECK(run("inv = Inventory.new(4); eq(inv.add('gem', 3), 0); eq(inv.count('gem'), 3); eq(inv.size, 4); eq(inv.get(1).item, 'gem'); inv.money = 50; eq(inv.to_table().money, 50)\n"
              "ok, why = Shop.new({}).buy(inv, 'sword'); eq(ok, False); eq(type(why), str)\n"
              "r = Random.new(5); r2 = Random.new(5); eq(r.int(1, 100), r2.int(1, 100)); eq(sorted(Random.shuffle([1, 2, 3])), [1, 2, 3])\n"
              "fails('world.name()', 'TypeError'); fails('world.name(1, 2, 3)', 'TypeError'); fails('world.name(what=1)', 'TypeError')\n"));
    // An event handler outlives the script that added it, until the game drops it
    CHECK(run("import builtins\nheard = []\n"
              "h = Events.on('door', lambda id, info: heard.append([id, info.open])); Events.emit('door', 3, {'open': True}); eq(heard, [[3, True]])\n"
              "Events.off(h); Events.emit('door', 4, {'open': True}); eq(len(heard), 1)\n"
              "class Ear:\n    def hear(self, n): heard.append(n)\n"
              "ear = Ear(); h = Events.on('tick', ear.hear); Events.emit('tick', 1); Events.off(h); Events.emit('tick', 2); eq(heard[1:], [1]); Events.on('tick', lambda n: setattr(Lua, 'ticked', n))\n"));
    CHECK(lua("collectgarbage() collectgarbage() Events.emit('tick', 8) assert(ticked == 8)"));
    CHECK(run("eq(Key.W, 87); eq(callable(Physics.raycast), True); eq(callable(Input.KeyDown), True)\nfrom endbullet import Physics as P, vector3 as v\nimport endbullet\neq(P is Physics, True); eq(endbullet.world is world, True); eq(v(1).x, 1)\n"));
    end();
}

TEST(components) {
    begin();
    Entity e = Scene_Create(world, "e", ENTITY_NULL);
    CHECK(run("e = world.spawn('probe'); p = world.add(e, 'Probe', {'speed': 2, 'aim': {'y': 4}}, marks=[7])\n"
              "eq(p.speed, 2); eq(p.lives, 3); eq(p.aim, Vector3(0, 4, 0)); eq(p.title, 'hero'); eq(p.mode, 'Idle'); eq(len(p.marks), 3); eq(list(p.marks), [7, 2, 3]); eq(p.marks == [7, 2, 3], True); eq(p.marks[1:], [2, 3]); eq(p.target, None); eq(p.on, False)\n"
              "p.speed += 0.5; p.aim.x = 3; p.tint = [300, -5, 7.6]; p.title = 'much too long'; p.mode = 'Run'; p.target = e; p.marks[2] = 9; p.on = True; p.bits = 4000000000; p.aim = vector3(p.aim)\n"
              "q = world.get(e, 'Probe'); eq(q.speed, 2.5); eq(q.aim, (3, 4, 0)); eq(q.tint, Color(255, 0, 8, 255)); eq(q.title, 'much to'); eq(q.mode, 'Run'); eq(q.target, e); eq(q.marks[-1], 9); eq(q.bits, 4000000000)\n"
              "eq(repr(q).startswith('Probe(speed=2.5, lives=3'), True); eq(2 in q.marks, True); eq(repr(q.marks), '[7.0, 2.0, 9.0]')\n"
              "p.target = None; eq(q.target, None); x, y, z = q.aim; eq([x, y, z], [3, 4, 0])\n"
              "q.aim *= 2; eq(p.aim, [6, 8, 0]); q.aim += vector3(1, 1, 1); eq(p.aim, [7, 9, 1]); q.aim.y += 1; eq(p.aim.y, 10); keep = p.aim.copy(); p.aim.x = 0; eq(keep.x, 7)\n"
              "f = world.spawn('copy'); world.add(f, 'Probe', q); eq(repr(world.get(f, 'Probe')), repr(q))\n"));
    CHECK(run("e = world.spawn('probe'); p = world.add(e, 'Probe')\n"
              "fails('p.nope = 1', \"Probe has no field 'nope'\"); fails('p.nope', \"Probe has no field 'nope'\"); fails(\"p.speed = 'x'\", 'expected a number'); fails('p.lives = 1.5', 'whole number'); fails(\"p.mode = 'Fly'\", 'Idle, Walk, Run')\n"
              "fails('p.fixed = 1', 'read-only'); fails('p.aim = 5', 'expected a Vector3'); fails(\"p.aim = {'x': 1, 'y': 'a'}\", 'aim.y: expected a number'); eq(p.aim.x, 0); fails('p.aim.w = 1', \"no attribute 'w'\")\n"
              "fails('del p.speed', 'deleted'); fails(\"world.get(e, 'Nothing')\", \"no component type called 'Nothing'\"); fails(\"world.get('e', 'Probe')\", 'expected an entity'); fails(\"world.add(e, 'Probe', wrong=1)\", \"no field 'wrong'\")\n"
              "eq(world.get(None, 'Probe'), None); eq(world.has(e, 'Probe'), True); eq(world.has(e, 'Camera'), False); fails(\"world.add(world.create(), 'Hierarchy')\", 'world.spawn'); fails('p.marks[3]', 'IndexError'); fails('p.marks = [1, 2, 3, 4]', 'room for 3')\n"));
    CHECK(run("e = world.spawn('probe'); p = world.add(e, 'Probe'); aim = p.aim; world.remove(e, 'Probe'); fails('p.speed', 'has no Probe any more'); fails('aim.x', 'any more')\n"
              "world.add(e, 'Probe'); eq(p.speed, 5); world.destroy(e); fails('p.speed', 'is gone'); eq(world.alive(e), False); eq(world.get(e, 'Probe'), None)\n"));
    CHECK(run("for e, p in world.each('Probe'): world.destroy(e)\nmade = []\nfor i in range(5):\n    e = world.spawn('n' + str(i)); made.append(e); world.add(e, 'Probe', lives=i)\n"
              "seen = []\nfor e, p, t in world.each('Probe', 'Transform'):\n    t.position.x = p.lives; seen.append(e)\n    if p.lives == 1: world.destroy(made[2])\n    if p.lives == 3: world.spawn('more')\n"
              "eq(seen, [made[0], made[1], made[3], made[4]]); eq(world.position(made[4]).x, 4); eq(world.count('Probe'), 4); eq(len(list(world.each('Probe'))), 4); fails('world.each()', '1 to 8'); fails(\"world.each('What')\", 'What')\n"
              "eq(world.children(made[0]), []); eq(world.set_parent(made[1], made[0]), True); eq(world.children(made[0]), [made[1]]); eq(world.parent(made[0]), None)\n"));
    CHECK(World_IsAlive(world, e));
    end();
}

TEST(vectors) {
    begin();
    CHECK(run("eq(vector3(1, 2), Vector3(1, 2, 0)); eq(vector3([1, 2, 3]), [1, 2, 3]); eq(vector2({'x': 1}), {'x': 1, 'y': 0}); eq(quaternion(), [0, 0, 0, 1]); eq(color(1, 2, 300.4), Color(1, 2, 255, 255)); eq(vector3(z=3), [0, 0, 3])\n"
              "fails(\"vector3('a')\", 'expected'); eq(vector4(1, 2, 3, 4).w, 4); fails('vector3(1, 2, 3, 4)', 'TypeError'); fails('vector3([1, 2, 3, 4])', '3 parts')\n"
              "a = vector3(1, 2, 3); b = vector3(4, 5, 6)\n"
              "eq(a + b, [5, 7, 9]); eq(b - a, [3, 3, 3]); eq(a * 2, [2, 4, 6]); eq(2 * a, [2, 4, 6]); eq(a * b, [4, 10, 18]); eq(b / 2, [2, 2.5, 3]); eq(-a, [-1, -2, -3]); eq([1, 1, 1] + a, [2, 3, 4]); eq([1, 1, 1] - a, [0, -1, -2])\n"
              "eq(a.dot(b), 32); eq(a.cross(b), [-3, 6, -3]); eq(vector2(3, 4).length(), 5); eq(vector3(0, 0, 9).normalized(), [0, 0, 1]); eq(a.lerp(b, 0.5), [2.5, 3.5, 4.5]); eq(vector2(0, 0).distance(vector2(3, 4)), 5); eq(vector3().normalized(), [0, 0, 0])\n"
              "eq(a == b, False); eq(a != b, True); eq(a == 5, False); eq(a == None, False); eq(a[0], 1); eq(a[-1], 3); eq(a['y'], 2); eq(len(a), 3); eq(repr(a), 'Vector3(1, 2, 3)'); eq(str(color(1, 2, 3)), 'Color(1, 2, 3, 255)'); a[1] = 7; eq(a.y, 7)\n"
              "fails('a + 1', 'TypeError'); fails('a + vector2(1, 1)', 'TypeError'); fails('a / 0', 'ZeroDivision'); fails('a.q', 'q'); fails('a.x = None', 'expected a number'); fails('a[3]', '3 parts'); c = color(1, 2, 3); c.r = 999; eq(c.r, 255); eq(type(c.g), int)\n"
              "h = 0.5 ** 0.5; turn = quaternion(0, h, 0, h); v = turn * vector3(1, 0, 0); eq(v.distance(vector3(0, 0, -1)) < 1e-6, True); w = (turn * turn) * vector3(1, 0, 0); eq(w.distance(vector3(-1, 0, 0)) < 1e-6, True)\n"
              "eq(isinstance(a, Vector3), True); eq(Lua.type(a), 'table'); p, q = {'x': 1, 'y': 2}; eq(p + q, 'xy')\n"));
    end();
}

TEST(entity_scripts) {
    begin();
    put_text(DIR "/class.py", "made = 0\n\nclass Helper:\n    pass\n\nclass Mover(EntityScript):\n    speed = 2\n    def __init__(self):\n        self.at = self.entity\n    def start(self):\n        global made\n        made += 1\n        self.n = made\n        Lua.started = self.entity\n"
                              "    def update(self, dt):\n        self.world.get(self.entity, 'Transform').position.x += self.speed * dt\n    def on_hit(self, other):\n        Lua.hit = other\n    def stop(self):\n        Lua.stopped = self.at\n");
    put_text(DIR "/functions.py", "step = 5\n\ndef start(self):\n    self.n = step\n\ndef update(self, dt):\n    self.n += 1\n    Lua.n = self.n\n");
    put_text(DIR "/derived.py", "from class_base import Base\n\nclass Real(Base):\n    def start(self):\n        super().start()\n        Lua.name = world.name(self.entity)\n");
    put_text(DIR "/class_base.py", "class Base(EntityScript):\n    def start(self):\n        super().start()\n        Lua.plain = self.entity\n");
    Entity a = scripted("class.py"), b = scripted("class.py");
    scripted("functions.py");
    Entity p = scripted("derived.py");
    ScriptVM_Update(vm, 0.5f);
    ScriptVM_Update(vm, 0.5f);
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), 0);
    CHECK_EQ_INT(ScriptVM_RunningCount(vm), 4);
    CHECK_NEAR(Scene_WorldPosition(world, a).x, 2, 1e-5);
    CHECK_NEAR(Scene_WorldPosition(world, b).x, 2, 1e-5);
    CHECK(ScriptVM_CallMethod(vm, a, "on_hit", b));
    CHECK(!ScriptVM_CallMethod(vm, a, "on_nothing", b));
    char code[256];
    World_DestroyEntity(world, b);
    ScriptVM_Update(vm, 0.5f);
    snprintf(code, sizeof code, "assert(hit == %u and stopped == %u and n == 8 and plain == %u and name == 'derived.py')", (unsigned)b, (unsigned)b, (unsigned)p);
    CHECK(lua(code));
    end();
}

TEST(imports_and_reload) {
    begin();
    put_text(DIR "/lib/base.py", "step = 1\n");
    put_text(DIR "/lib/steps.py", "from .base import step\n\ndef add(x):\n    return x + step\n");
    put_text(DIR "/a.py", "from lib.steps import add\n\nclass A(EntityScript):\n    x = 0\n    def update(self, dt):\n        self.x = add(self.x)\n        Lua.x = self.x\n    def reload(self):\n        Lua.reloaded = (Lua.reloaded or 0) + 1\n");
    put_text(DIR "/b.py", "import lib.steps as steps\n\ndef update(self, dt):\n    Lua.y = steps.add(10)\n");
    scripted("a.py");
    scripted("b.py");
    ScriptVM_Update(vm, 0.1f);
    CHECK(lua("assert(x == 1 and y == 11)"));
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 0);
    put_text(DIR "/lib/base.py", "step = 100\n");              // two imports away
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 1);
    ScriptVM_Update(vm, 0.1f);
    CHECK(lua("assert(x == 101 and y == 110 and reloaded == 1)"));    // what the entity knew is still there
    put_text(DIR "/a.py", "from lib.steps import add\n\nclass A(EntityScript):\n    def update(self, dt):\n        self.x = add(self.x) + 1000\n        Lua.x = self.x\n");
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 1);
    ScriptVM_Update(vm, 0.1f);
    CHECK(lua("assert(x == 1201)"));
    put_text(DIR "/lib/steps.py", "def add(x):\n    oh no\n");
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 0);
    CHECK(ScriptVM_ErrorCount(vm) >= 1);
    ScriptVM_Update(vm, 0.1f);                                         // the working version stays
    CHECK(lua("assert(x == 2301)"));
    put_text(DIR "/lib/steps.py", "def add(x):\n    return 0\nraise ValueError('half way')\n");      // fails after it replaced add
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 0);
    ScriptVM_Update(vm, 0.1f);
    CHECK(lua("assert(x == 3401)"));
    put_text(DIR "/lib/steps.py", "def add(x):\n    return x\n");
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 1);
    ScriptVM_Update(vm, 0.1f);
    CHECK(lua("assert(x == 4401)"));
    int errors = ScriptVM_ErrorCount(vm);
    CHECK(!run("import missing"));
    CHECK(!run("import os"));
    CHECK(!run("from ..outside import x"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), errors + 3);
    CHECK(run("import math, json, random\neq(json.loads(json.dumps({'a': [1]})), {'a': [1]}); eq(math.floor(1.5), 1)\nfails('open(\"/etc/passwd\")', 'NameError')\nfails('import pickle', 'pickle')\n"));
    end();
}

static const char *error_of(const char *path, const char *code) {
    put_text(TextFormat("%s/%s", DIR, path), code);
    Entity e = scripted(path);
    ScriptVM_Update(vm, 0.1f);
    const char *s = ScriptVM_EntityError(vm, e);
    return s ? s : "(no error)";
}
#define CHECK_TEXT(got, want) do { const char *g = (got); if (strncmp(g, want, strlen(want)) != 0) printf("  got: %s\n", g); CHECK(strncmp(g, want, strlen(want)) == 0); } while (0)

TEST(parked_levels) {
    begin();
    put_text(DIR "/keep.py", "class Keep(EntityScript):\n    def start(self):\n        Lua.starts = (Lua.starts or 0) + 1\n        self.n = 1\n        self.pings = 0\n        self.back = 0\n"
        "        self.friend = world.spawn('friend')\n        self.light = world.add(self.friend, 'Light', {'intensity': 7})\n        self.kept = {'a': self}\n"
        "        Events.on('ping', self.ping)\n        Events.on('look', self.look)\n"
        "    def ping(self):\n        self.pings += 1\n"
        "    def look(self):\n        Lua.seen = [self.n, self.kept['a'] is self, self.light.intensity if world.alive(self.friend) else 0, self.pings, self.back]\n"
        "    def on_resumed(self):\n        self.n += 1\n        self.back = self.n\n");
    Entity e = scripted("keep.py");
    GameRuntime_PreUpdate(&host, 0.01f);
    CHECK(lua("Events.emit('ping'); Level.load('b', { park = 'a', build = function() end })"));
    GameRuntime_PreUpdate(&host, 0.01f);
    CHECK(!World_IsAlive(world, e));
    CHECK(lua("Events.emit('ping'); Events.emit('look'); assert(seen == nil); Level.resume('a')"));
    GameRuntime_PreUpdate(&host, 0.01f);
    CHECK(World_IsAlive(world, e));
    CHECK(lua("Events.emit('ping'); Events.emit('look'); assert(starts == 1 and seen[1] == 2 and seen[2] == true and seen[3] == 7 and seen[4] == 2 and seen[5] == 2)"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), 0);
    end();
}

TEST(saved_games) {
    begin();
    put_text(DIR "/unit.py", "class Unit:\n    def __init__(self, hp):\n        self.hp = hp\n    def hurt(self, n):\n        self.hp -= n\n        return self.hp\n\ndef twice(x):\n    return 2 * x\n");
    put_text(DIR "/held.py", "from unit import Unit, twice\nclass Held(EntityScript):\n    def __init__(self):\n        self.n = 1\n        self.gone = 5\n        self.early = self.ping\n"
        "    def start(self):\n        Lua.starts = (Lua.starts or 0) + 1\n        self.n = 0.1\n        del self.gone\n        self.friend = world.spawn('friend')\n"
        "        self.light = world.add(self.friend, 'Light', {'intensity': 7})\n        self.at = world.get(self.entity, 'Transform').position\n        self.aim = vector3(1, 2, 3)\n"
        "        self.unit = Unit(10)\n        self.unit.of = self\n        self.unit.me = self.unit\n        self.units = [self.unit, None, True, 1.0, 2**62, 'x', b'ab', float('inf')]\n"
        "        self.map = {self.unit: {1, 'b'}, (1, 2): 'pair'}\n        self.pair = (self.units, self.unit)\n        self.twice = twice\n        self.kind = Unit\n        self.method = self.unit.hurt\n"
        "        self.bag = Inventory.new(3)\n        self.bag.set(1, 'potion', 2)\n        self.dice = Random.new(5)\n        self.later = lambda: 1\n        self.w = world\n        self.listen()\n"
        "    def listen(self):\n        Events.on('ping', self.ping)\n"
        "    def ping(self):\n        Lua.pings = (Lua.pings or 0) + self.n\n"
        "    def on_loaded(self):\n        self.listen()\n        self.loaded = True\n"
        "    def check(self, other):\n        u = self.unit\n"
        "        same = [self.n == 0.1, not hasattr(self, 'gone'), self.light.intensity == 7, self.at.x == 3, self.aim.z == 3, type(u) is Unit, u.of is self, u.me is u, self.units[0] is u,\n"
        "            self.units[1] is None, self.units[2] is True, type(self.units[3]) is float, self.units[4] == 2**62, self.units[6] == b'ab', self.units[7] == float('inf'), 'b' in self.map[u],\n"
        "            self.map[(1, 2)] == 'pair', self.pair[0] is self.units, self.twice(4) == 8, self.kind is Unit, self.method(1) == 9 and u.hp == 9, self.bag.count('potion') == 2,\n"
        "            not hasattr(self, 'later'), self.w is world, world.name(self.friend) == 'friend', self.loaded]\n"
        "        Lua.checked = ' '.join([str(i) for i in range(len(same)) if not same[i]])\n        Lua.roll = self.dice.int(1, 1000000)\n");
    Entity e = scripted("held.py");
    Scene_SetWorldPosition(world, e, (Vector3){ 3, 0, 0 });
    put_text(DIR "/quiet.py", "def start(self):\n    self.call = lambda: 1\n    self.n = 4\ndef check(self, other):\n    Lua.quiet = self.n\n");
    scripted("quiet.py");
    GameRuntime_PreUpdate(&host, 0.01f);
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), 0);
    CHECK(lua("assert(Save.game('py', nil, { whole = true }))"));
    CHECK(lua("first = Random.new(5):int(1, 1000000); Save.load_game('py')"));
    GameRuntime_PreUpdate(&host, 0.01f);
    CHECK(World_IsAlive(world, e));
    for (Entity r = Scene_FirstRoot(world); r; r = Scene_NextSibling(world, r)) ScriptVM_CallMethod(vm, r, "check", 0);
    CHECK(lua("assert(checked == '', checked); assert(roll == first and starts == 1 and quiet == 4)\nEvents.emit('ping'); assert(pings == 0.1)"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), 0);
    end();
}

TEST(errors_and_limits) {
    begin();
    CHECK_TEXT(error_of("e1.py", "def update(self, dt):\n    a = 1\n    self.nothing.x = 1\n"), "e1.py:3: AttributeError:");
    CHECK_TEXT(error_of("e2.py", "def update(self, dt):\n    a = 1\n    let = ;\n"), "e2.py:3: SyntaxError:");
    CHECK_TEXT(error_of("e3.py", "\n\nraise Exception('at once')\n"), "e3.py:3: at once");
    CHECK_TEXT(error_of("e4.py", "x = 5\n"), "e4.py: an entity script");
    CHECK_TEXT(error_of("e5.py", "def start(self):\n    world.get(1, 'What')\n"), "e5.py:2: no component type called 'What'");
    CHECK_TEXT(error_of("e6.py", "class A(EntityScript):\n    pass\nclass B(EntityScript):\n    pass\n"), "e6.py: ");
    CHECK_TEXT(error_of("e7.py", "class A(EntityScript):\n    def __init__(self):\n        None.x\n"), "e7.py:3: AttributeError:");
    CHECK_TEXT(error_of("e8.py", "def start(self):\n    f = lambda: f() + 1\n    def g(): return g() + 1\n    g()\n"), "e8.py:3: ");
    CHECK_TEXT(error_of("e9.py", "class Plain:\n    def start(self):\n        pass\n"), "e9.py: an entity script extends EntityScript");
    CHECK_TEXT(error_of("e10.py", "def start(self):\n    a = []\n    a.append(a)\n    Lua.r = repr(a)\n"), "");
    CHECK_TEXT(error_of("e11.py", "def start(self):\n    exit()\n"), "e11.py:2: NameError:");
    char err[256];
    CHECK(Script_CheckSyntax("from a import b\nclass X(EntityScript):\n    pass\n", "x.py", err, sizeof err));
    CHECK(!Script_CheckSyntax("a = 1\nb = ;\n", "x.py", err, sizeof err));
    CHECK_TEXT(err, "x.py:2: SyntaxError:");
    CHECK(!Script_CheckSyntax("class A(B, C):\n    pass\n", "x.py", err, sizeof err));
    CHECK_TEXT(err, "x.py:1: SyntaxError: a class can extend only one other");
    CHECK(!Script_CheckSyntax("def f():\nreturn 1\n", "x.py", err, sizeof err));
    CHECK_TEXT(err, "x.py:2: SyntaxError:");
    end();

    // Limits, in a VM of its own
    remove_tree(DIR);
    MakeDirectory(DIR);
    world = World_Create();
    ScriptVMOptions o = { 32u << 20, 5000000 };
    vm = ScriptVM_Create(world, &o);
    ScriptVM_SetBaseDir(vm, DIR);
    CHECK_TEXT(error_of("l1.py", "def update(self, dt):\n    while True: pass\n"), "l1.py:2: instruction limit reached");
    CHECK_TEXT(error_of("l2.py", "def update(self, dt):\n    while True:\n        try:\n            while True: pass\n        except:\n            pass\n"), "l2.py:");
    CHECK(strstr(error_of("l3.py", "def update(self, dt):\n    a = []\n    for i in range(1000000): a.append('x' * 1000000 + str(i))\n"), "memory") != NULL);
    CHECK(strstr(error_of("l5.py", "def update(self, dt):\n    a = [0] * 1000000000\n"), "memory") != NULL);
    CHECK(strstr(error_of("l6.py", "def update(self, dt):\n    a = [0]\n    while True: a = a + a\n"), "memory") != NULL);
    CHECK_TEXT(error_of("l4.py", "def update(self, dt):\n    self.n = 1\n"), "(no error)");
    CHECK(ScriptVM_MemoryUsed(vm) < 80u << 20);
    ScriptVM_Destroy(vm);
    World_Destroy(world);
    remove_tree(DIR);
}

// Interpreters come and go: a game is played again and again in the editor
TEST(many_times) {
    for (int i = 0; i < 40; i++) {
        begin();
        CHECK(run("class A: pass\na = A(); a.me = a\nEvents.on('x', lambda: a)\nw = world.spawn('x')\n"));
        end();
    }
}

int main(void) {
    RUN(only_when_used);
    RUN(values);
    RUN(functions);
    RUN(components);
    RUN(vectors);
    RUN(entity_scripts);
    RUN(imports_and_reload);
    RUN(parked_levels);
    RUN(saved_games);
    RUN(errors_and_limits);
    RUN(many_times);
    return TEST_RESULT();
}
