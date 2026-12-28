// JavaScript (engine/languages/js) in a running game: the same engine as Lua's, from the other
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

#define DIR "test_script_js_tmp"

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

// Every test file starts with these
#define HELP "const is = (got, want) => { const sorted = (k, v) => v && typeof v === 'object' && !Array.isArray(v) ? Object.fromEntries(Object.entries(v).sort()) : v; const a = JSON.stringify(got, sorted), b = JSON.stringify(want, sorted); if (a !== b) throw new Error(`got ${a}, expected ${b}`); };\n" \
             "const fails = (f, text) => { try { f(); } catch (e) { if (!String(e).includes(text)) throw new Error(`failed with '${e}', expected '${text}'`); return; } throw new Error(`did not fail: ${text}`); };\n"

static bool run(const char *code) {
    static char text[16384];
    snprintf(text, sizeof text, HELP "%s", code);
    put_text(DIR "/run.js", text);
    int before = ScriptVM_ErrorCount(vm);
    return ScriptVM_RunFile(vm, "run.js") && ScriptVM_ErrorCount(vm) == before;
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
    CHECK(Script_RuntimeLibrary(Script_RuntimeOf("a.js"))[0] != 0);
    CHECK(Script_RuntimeOf("a.lua") == NULL);
    CHECK(run("is(1 + 1, 2);"));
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
    CHECK(run("is(Lua.kind(1), 'integer'); is(Lua.kind(1.5), 'float'); is(Lua.kind(-0), 'float'); is(Lua.kind(2 ** 53), 'integer'); is(Lua.kind(2 ** 60), 'float');\n"
              "is(Lua.kind(12345678901234567890n & 0xffffffffffffn), 'integer'); is(Lua.kind(null), 'nil'); is(Lua.kind(undefined), 'nil');\n"
              "is(Lua.kind('x'), 'string'); is(Lua.kind(true), 'boolean'); is(Lua.kind({}), 'table'); is(Lua.kind(() => 1), 'function');"));
    CHECK(run("is(Lua.echo(), undefined); is(Lua.echo(5), 5); is(Lua.echo(1, 'b'), [1, 'b']); is(Lua.echo('h\\u00e9 \\u{1F600}'), 'h\\u00e9 \\u{1F600}');\n"
              "is(Lua.echo('a\\0b').length, 3); is(Lua.echo(NaN) !== Lua.echo(NaN), true); is(Lua.echo(Infinity) === Infinity, true);\n"
              "is(typeof Lua.make('math.maxinteger'), 'bigint'); is(Lua.make('1 << 40'), 2 ** 40);"));
    // Lists count from 0 here and from 1 there; everything else keeps its names
    CHECK(run("is(Lua.text([10, 20]), '{1=10,2=20}'); is(Lua.text({ a: 1, b: { c: [true] } }), '{a=1,b={c={1=true}}}');\n"
              "is(Lua.text({ 7: 'x' }), '{7=x}'); is(Lua.text([1, undefined, 3]), '{1=1,3=3}'); is(Lua.text({ a: undefined, b: null }), '{}');\n"
              "is(Lua.text(new Float32Array([1, 2])), '{1=1,2=2}');\n"
              "is(Lua.make('{1, 2, {3}}'), [1, 2, [3]]); is(Lua.make('{a = 1, b = {c = {}}}'), { a: 1, b: { c: [] } }); is(Lua.make('{[5] = 1}'), { 5: 1 });\n"
              "is(Array.isArray(Lua.make('{1}')), true); is(Lua.make('{1, x = 2}'), { 1: 1, x: 2 });"));
    CHECK(run("const a = {}; a.a = a; fails(() => Lua.echo(a), 'contain itself'); fails(() => Lua.make('(function() local t = {} t.t = t return t end)()'), 'contain itself');\n"
              "fails(() => Lua.echo(new Map()), 'fromEntries'); fails(() => Lua.echo(new Set()), '[...set]'); fails(() => Lua.echo(Symbol('x')), 'no value of this kind');\n"
              "fails(() => Lua.echo(Promise.resolve(1)), 'await');\n"
              "is(Lua.echo(1, 2, 3).length, 3);"));
    // What Lua has: live, not copied
    CHECK(run("const s = Lua.shared; is(s.n, 1); s.n = 7; is(Lua.shared === s, true); is(s.twice(4), 8); s.sub.x = 5; s.list.push('c'); is(s.list.length, 3); is(s.list[0], 'a');\n"
              "is(s.list.map((x) => x + x), ['aa', 'bb', 'cc']); is([...s.list], ['a', 'b', 'c']); is(s.list.pop(), 'c'); is(JSON.stringify(s.list), '[\"a\",\"b\"]');\n"
              "is(Object.keys(s).sort(), ['list', 'n', 'sub', 'twice']); is('n' in s, true); is('nope' in s, false); delete s.n; is(s.n, undefined);\n"
              "s.fresh = []; is(s.fresh.length, 0); s.fresh.push(1, 2); is([...s.fresh], [1, 2]); is(s.fresh.includes(2), true); is(s.sub.length, undefined); is(s.sub.keys, undefined);\n"
              "s.map = {}; s.map[40] = 'e'; is(s.map[40], 'e'); is({ ...s.sub }, { x: 5 });"));
    CHECK(lua("assert(shared.n == nil and shared.sub.x == 5 and #shared.list == 2 and shared.fresh[1] == 1 and shared.map[40] == 'e')"));
    end();
}

TEST(functions) {
    begin();
    CHECK(lua("function call(f, ...) return f(...) end function try(f) local ok, e = pcall(f) return tostring(e) end "
              "function keep(f) kept = f end function same(f) return kept == f end "
              "Dog = {} Dog.__index = Dog function Dog.new(n) return setmetatable({ name = n, plain = function(x) return x end }, Dog) end function Dog:bark(s) return self.name .. s end "
              "function in_coroutine(f) return coroutine.wrap(function() local x = f(1) coroutine.yield(x) end)() end"));
    CHECK(run("is(Lua.call((a, b) => a + b, 2, 3), 5); is(Lua.call((t) => t.x, { x: 4 }), 4); is(Lua.call(() => [1, 2]), [1, 2]); is(Lua.call(() => {}), undefined);\n"
              "const f = () => 1; Lua.keep(f); is(Lua.same(f), true); is(Lua.same(() => 1), false); is(Lua.kept(), 1);\n"
              "const d = Lua.Dog.new('Rex'); is(d.bark('!'), 'Rex!'); is(d.plain(3), 3); is(d.name, 'Rex'); is(d.bark.call(d, '?'), 'Rex?'); is(typeof d.bark, 'function');\n"
              "is(Lua.in_coroutine((x) => Lua.call((y) => y + 1, x)), 2);\n"
              "is(Lua.try(() => { throw new Error('mine'); }).endsWith(': mine'), true); is(Lua.try(() => { null.x; }).startsWith('run.js:'), true);\n"
              "fails(() => Lua.call(() => { throw new Error('through Lua'); }), 'through Lua'); fails(() => Lua.error('from Lua'), 'from Lua');"));
    // Functions with several results always give a list of as many
    CHECK(run("const inv = Inventory.new(4); is(inv.add('gem', 3), 0); is(inv.count('gem'), 3); is(inv.size, 4); is(inv.get(1).item, 'gem'); inv.money = 50; is(inv.to_table().money, 50);\n"
              "const buy = Shop.new({}).buy(inv, 'sword'); is(buy.length, 2); is(buy[0], false); is(typeof buy[1], 'string');\n"
              "const r = Random.new(5), r2 = Random.new(5); is(r.int(1, 100), r2.int(1, 100)); is(Random.shuffle([1, 2, 3]).sort(), [1, 2, 3]);"));
    // An event handler outlives the script that added it, until the game drops it
    CHECK(run("globalThis.heard = []; const h = Events.on('door', (id, info) => { heard.push([id, info.open]); }); Events.emit('door', 3, { open: true }); is(heard, [[3, true]]);\n"
              "Events.off(h); Events.emit('door', 4, { open: true }); is(heard.length, 1); Events.on('tick', (n) => { heard.push(n); });"));
    CHECK(lua("collectgarbage() collectgarbage() Events.emit('tick', 8)"));
    CHECK(run("is(heard[1], 8); is(Key.W, 87); is(typeof Physics.raycast, 'function'); is(typeof Input.KeyDown, 'function');"));
    end();
}

TEST(components) {
    begin();
    Entity e = Scene_Create(world, "e", ENTITY_NULL);
    CHECK(run("const e = world.spawn('probe'); const p = world.add(e, 'Probe', { speed: 2, aim: { y: 4 }, marks: [7] });\n"
              "is(p.speed, 2); is(p.lives, 3); is(p.aim, { x: 0, y: 4, z: 0 }); is(p.title, 'hero'); is(p.mode, 'Idle'); is(p.marks.length, 3); is([...p.marks], [7, 2, 3]); is(p.target, undefined); is(p.on, false);\n"
              "p.speed += 0.5; p.aim.x = 3; p.tint = [300, -5, 7.6]; p.title = 'much too long'; p.mode = 'Run'; p.target = e; p.marks[2] = 9; p.on = true; p.bits = 4000000000; p.aim = vector3(p.aim);\n"
              "const q = world.get(e, 'Probe'); is(q.speed, 2.5); is({ ...q.aim }, { x: 3, y: 4, z: 0 }); is(q.tint, { r: 255, g: 0, b: 8, a: 255 }); is(q.title, 'much to'); is(q.mode, 'Run'); is(q.target, e); is(q.marks[2], 9); is(q.bits, 4000000000);\n"
              "is(Object.keys(q).length, 11); is(q.marks.map((x) => x * 2), [14, 4, 18]); is(`${q}`.startsWith('Probe (entity'), true); is('speed' in q, true); is(q.nope, undefined);\n"
              "p.target = undefined; is(q.target, undefined); const { speed, aim: { x } } = q; is([speed, x], [2.5, 3]);\n"
              "const f = world.spawn('copy'); world.add(f, 'Probe', q); is(JSON.stringify(world.get(f, 'Probe')), JSON.stringify(q));"));
    CHECK(run("const e = world.spawn('probe'), p = world.add(e, 'Probe');\n"
              "fails(() => { p.nope = 1; }, \"Probe has no field 'nope'\"); fails(() => { p.speed = 'x'; }, 'expected a number'); fails(() => { p.lives = 1.5; }, 'whole number'); fails(() => { p.mode = 'Fly'; }, 'Idle, Walk, Run');\n"
              "fails(() => { p.fixed = 1; }, 'read-only'); fails(() => { p.aim = 5; }, 'expected an object'); fails(() => { p.aim = { x: 1, y: 'a' }; }, 'aim.y: expected a number'); is(p.aim.x, 0); fails(() => { p.aim.w = 1; }, \"no field 'w'\");\n"
              "fails(() => { delete p.speed; }, 'deleted'); fails(() => world.get(e, 'Nothing'), \"no component type called 'Nothing'\"); fails(() => world.get('e', 'Probe'), 'expected an entity');\n"
              "is(world.get(undefined, 'Probe'), undefined); is(world.has(e, 'Probe'), true); is(world.has(e, 'Camera'), false); fails(() => world.add(world.create(), 'Hierarchy'), 'world.spawn');"));
    CHECK(run("const e = world.spawn('probe'), p = world.add(e, 'Probe'), aim = p.aim; world.remove(e, 'Probe'); fails(() => p.speed, 'has no Probe any more'); fails(() => aim.x, 'any more');\n"
              "world.add(e, 'Probe'); is(p.speed, 5); world.destroy(e); fails(() => p.speed, 'is gone'); is(world.alive(e), false); is(world.get(e, 'Probe'), undefined);"));
    CHECK(run("for (const [e] of world.each('Probe')) world.destroy(e); const made = []; for (let i = 0; i < 5; i++) { const e = world.spawn('n' + i); made.push(e); world.add(e, 'Probe', { lives: i }); }\n"
              "const seen = []; for (const [e, p, t] of world.each('Probe', 'Transform')) { t.position.x = p.lives; seen.push(e); if (p.lives === 1) world.destroy(made[2]); if (p.lives === 3) world.spawn('more'); }\n"
              "is(seen, [made[0], made[1], made[3], made[4]]); is(world.position(made[4]).x, 4); is(world.count('Probe'), 4); is([...world.each('Probe')].length, 4); fails(() => world.each(), '1 to 8'); fails(() => world.each('What'), 'What');\n"
              "is(world.children(made[0]), []); is(world.set_parent(made[1], made[0]), true); is(world.children(made[0]), [made[1]]); is(world.parent(made[0]), undefined);"));
    CHECK(run("is(vector3(1, 2), { x: 1, y: 2, z: 0 }); is(vector3([1, 2, 3]), { x: 1, y: 2, z: 3 }); is(vector2({ x: 1 }), { x: 1, y: 0 }); is(quaternion(), { x: 0, y: 0, z: 0, w: 1 }); is(color(1, 2, 300.4), { r: 1, g: 2, b: 255, a: 255 });\n"
              "fails(() => vector3('a'), 'expected a number'); is(vector4(1, 2, 3, 4).w, 4);"));
    CHECK(World_IsAlive(world, e));
    end();
}

TEST(entity_scripts) {
    begin();
    put_text(DIR "/class.js", "let made = 0;\nexport default class Mover extends EntityScript {\n  speed = 2; at = this.entity;\n  start() { made++; this.n = made; Lua.started = this.entity; }\n"
                              "  update(dt) { world.get(this.entity, 'Transform').position.x += this.speed * dt; }\n  on_hit(other) { Lua.hit = other; }\n  stop() { Lua.stopped = this.entity; }\n}\n");
    put_text(DIR "/object.js", "export default { t: 0, update(dt) { this.t += dt; Lua.t = this.t; } };\n");
    put_text(DIR "/functions.js", "export const step = 5;\nexport function start() { this.n = this.step; }\nexport function update() { this.n += 1; Lua.n = this.n; }\n");
    put_text(DIR "/plain.js", "export default class { start() { Lua.plain = this.entity; Lua.name = this.world.name(this.entity); } }\n");
    Entity a = scripted("class.js"), b = scripted("class.js");
    scripted("object.js");
    scripted("functions.js");
    Entity p = scripted("plain.js");
    ScriptVM_Update(vm, 0.5f);
    ScriptVM_Update(vm, 0.5f);
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), 0);
    CHECK_EQ_INT(ScriptVM_RunningCount(vm), 5);
    CHECK_NEAR(Scene_WorldPosition(world, a).x, 2, 1e-5);
    CHECK_NEAR(Scene_WorldPosition(world, b).x, 2, 1e-5);
    CHECK(ScriptVM_CallMethod(vm, a, "on_hit", b));
    CHECK(!ScriptVM_CallMethod(vm, a, "on_nothing", b));
    char code[256];
    World_DestroyEntity(world, b);
    ScriptVM_Update(vm, 0.5f);
    snprintf(code, sizeof code, "assert(hit == %u and stopped == %u and t == 1.5 and n == 8 and plain == %u and name == 'plain.js')", (unsigned)b, (unsigned)b, (unsigned)p);
    CHECK(lua(code));
    end();
}

TEST(imports_and_reload) {
    begin();
    put_text(DIR "/lib/base.js", "export const step = 1;\n");
    put_text(DIR "/lib/steps.js", "import { step } from './base.js';\nexport const add = (x) => x + step;\n");
    put_text(DIR "/a.js", "import { add } from './lib/steps';\nexport default class { x = 0; update() { this.x = add(this.x); Lua.x = this.x; } reload() { Lua.reloaded = (Lua.reloaded ?? 0) + 1; } }\n");
    put_text(DIR "/b.js", "import { add } from 'lib/steps.js';\nexport default { update() { Lua.y = add(10); } };\n");
    scripted("a.js");
    scripted("b.js");
    ScriptVM_Update(vm, 0.1f);
    CHECK(lua("assert(x == 1 and y == 11)"));
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 0);
    put_text(DIR "/lib/base.js", "export const step = 100;\n");      // two imports away
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 1);
    ScriptVM_Update(vm, 0.1f);
    CHECK(lua("assert(x == 101 and y == 110 and reloaded == 1)"));    // what the entity knew is still there
    put_text(DIR "/a.js", "import { add } from './lib/steps';\nexport default class { update() { this.x = add(this.x) + 1000; Lua.x = this.x; } }\n");
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 1);
    ScriptVM_Update(vm, 0.1f);
    CHECK(lua("assert(x == 1201)"));
    put_text(DIR "/lib/steps.js", "export const add = (x) => { oh no\n");
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 0);
    CHECK(ScriptVM_ErrorCount(vm) >= 1);
    ScriptVM_Update(vm, 0.1f);                                         // the working version stays
    CHECK(lua("assert(x == 2301)"));
    put_text(DIR "/lib/steps.js", "export const add = (x) => x;\n");
    CHECK_EQ_INT(ScriptVM_ReloadChanged(vm), 1);
    ScriptVM_Update(vm, 0.1f);
    CHECK(lua("assert(x == 3301)"));
    int errors = ScriptVM_ErrorCount(vm);
    CHECK(!run("import '../outside.js';"));
    CHECK(!run("import './missing.js';"));
    CHECK(!run("import '/etc/passwd';"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), errors + 3);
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
    put_text(DIR "/keep.js", "export default class extends EntityScript {\n  n = 1; map = new Map();\n"
        "  start() { Lua.starts = (Lua.starts ?? 0) + 1; this.friend = world.spawn('friend'); this.light = world.add(this.friend, 'Light', { intensity: 7 });\n"
        "    this.map.set('a', this); this.next = () => ++this.n; Events.on('ping', () => { this.pings = (this.pings ?? 0) + 1; }); Events.on('look', () => { Lua.seen = [this.n, this.map.get('a') === this, world.alive(this.friend) ? this.light.intensity : 0, this.pings ?? 0, this.back ?? 0]; }); }\n"
        "  on_resumed() { this.back = this.next(); }\n}\n");
    Entity e = scripted("keep.js");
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
    put_text(DIR "/unit.js", "export class Unit { constructor(hp) { this.hp = hp; } hurt(n) { return (this.hp -= n); } }\n");
    put_text(DIR "/held.js", "import { Unit } from './unit.js';\nclass Hidden { a = 1; }\n"
        "export default class extends EntityScript {\n  n = 1; gone = 5; map = new Map(); early = () => this.n;\n"
        "  start() { Lua.starts = (Lua.starts ?? 0) + 1; this.n = 2.5; delete this.gone; this.friend = world.spawn('friend'); this.light = world.add(this.friend, 'Light', { intensity: 7 });\n"
        "    this.at = world.get(this.entity, 'Transform').position; this.unit = new Unit(10); this.unit.of = this; this.unit.self = this.unit; this.units = [this.unit, , -0, NaN, 5n, undefined, null, 'x'];\n"
        "    this.map.set(this.unit, new Set([1, 'b'])); this.when = new Date(5); this.bytes = new Float32Array([1, 2.5]); this.hidden = new Hidden(); this.sin = Math.sin;\n"
        "    this.bag = Inventory.new(3); this.bag.set(1, 'potion', 2); this.dice = Random.new(5); this.later = () => 1; this.w = world; this.listen(); }\n"
        "  listen() { Events.on('ping', () => { Lua.pings = (Lua.pings ?? 0) + this.n; }); }\n"
        "  on_loaded() { this.listen(); this.loaded = true; }\n"
        "  check() {\n"
        "    const u = this.unit, same = [this.n === 2.5, !('gone' in this), this.light.intensity === 7, this.at.x === 3, u instanceof Unit, u.of === this, u.self === u, this.units[0] === u,\n"
        "      this.units.length === 8, Object.is(this.units[2], -0), Number.isNaN(this.units[3]), this.units[4] === 5n, this.units[6] === null, this.map.get(u).has('b'), u.hurt(1) === 9,\n"
        "      this.when.getTime() === 5, this.bytes instanceof Float32Array && this.bytes[1] === 2.5, this.hidden.a === 1, this.sin === Math.sin, this.bag.count('potion') === 2,\n"
        "      this.early() === 2.5, this.later === undefined, this.w === world, world.name(this.friend) === 'friend', this.loaded];\n"
        "    Lua.checked = same.map((ok, i) => ok ? '' : String(i)).join(' ').trim(); Lua.roll = this.dice.int(1, 1000000); }\n}\n");
    put_text(DIR "/quiet.js", "export default { start() { this.call = () => 1; this.n = 4; }, check() { Lua.quiet = this.n; } };\n");
    Entity e = scripted("held.js");
    Scene_SetWorldPosition(world, e, (Vector3){ 3, 0, 0 });
    scripted("quiet.js");
    GameRuntime_PreUpdate(&host, 0.01f);
    CHECK(lua("assert(Save.game('js', nil, { whole = true }))"));
    ScriptVM_CallMethod(vm, e, "check", 0);
    CHECK(lua("first = roll; Save.load_game('js')"));
    GameRuntime_PreUpdate(&host, 0.01f);
    CHECK(World_IsAlive(world, e));
    for (Entity r = Scene_FirstRoot(world); r; r = Scene_NextSibling(world, r)) ScriptVM_CallMethod(vm, r, "check", 0);
    CHECK(lua("assert(checked == '', checked); assert(roll == first and starts == 1 and quiet == 4)\nEvents.emit('ping'); assert(pings == 2.5)"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), 0);
    end();
}

TEST(errors_and_limits) {
    begin();
    CHECK_TEXT(error_of("e1.js", "export default {\n  update() {\n    this.nothing.x = 1;\n  }\n};\n"), "e1.js:3: TypeError:");
    CHECK_TEXT(error_of("e2.js", "export default {\n  update() {\n    let = ;\n"), "e2.js:3: SyntaxError:");
    CHECK_TEXT(error_of("e3.js", "\n\nthrow new Error('at once');\n"), "e3.js:3: at once");
    CHECK_TEXT(error_of("e4.js", "export default 5;\n"), "e4.js: an entity script exports a class");
    CHECK_TEXT(error_of("e5.js", "export function start() {\n  world.get(1, 'What');\n}\n"), "e5.js:2: no component type called 'What'");
    CHECK_TEXT(error_of("e6.js", "await new Promise(() => {});\nexport function start() {}\n"), "e6.js: waits");
    CHECK_TEXT(error_of("e7.js", "export default class { constructor() {\n null.x; } }\n"), "e7.js:2: TypeError:");
    CHECK_TEXT(error_of("e8.js", "export function start() { const f = () => f() + 1;\n f(); }\n"), "e8.js:");
    int errors = ScriptVM_ErrorCount(vm);
    // A promise nobody waits for says so, and the script goes on
    CHECK_TEXT(error_of("p1.js", "export async function start() { await null; throw new Error('late'); }\n"), "(no error)");
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), errors + 1);
    CHECK_TEXT(error_of("p2.js", "export async function start() { try { await Promise.reject(1); } catch (e) { Lua.caught = e; } }\n"), "(no error)");
    CHECK_EQ_INT(ScriptVM_ErrorCount(vm), errors + 1);
    CHECK(lua("assert(caught == 1)"));
    char err[256];
    CHECK(Script_CheckSyntax("import { a } from './a.js';\nexport default class {}\n", "x.js", err, sizeof err));
    CHECK(!Script_CheckSyntax("let a = 1;\nlet b = ;\n", "x.js", err, sizeof err));
    CHECK_TEXT(err, "x.js:2: SyntaxError:");
    end();

    // Limits, in a VM of its own
    remove_tree(DIR);
    MakeDirectory(DIR);
    world = World_Create();
    ScriptVMOptions o = { 32u << 20, 5000000 };
    vm = ScriptVM_Create(world, &o);
    ScriptVM_SetBaseDir(vm, DIR);
    CHECK_TEXT(error_of("l1.js", "export function update() { for (;;) {} }\n"), "l1.js:1: instruction limit reached");
    CHECK_TEXT(error_of("l2.js", "export function update() { for (;;) { try { for (;;) {} } catch (e) {} } }\n"), "l2.js:1: instruction limit reached");
    CHECK(strstr(error_of("l3.js", "export function update() { const a = []; for (let i = 0; i < 1e6; i++) a.push(new Uint8Array(1e6)); }\n"), "memory") != NULL);
    CHECK_TEXT(error_of("l4.js", "export function update() { this.n = 1; }\n"), "(no error)");
    CHECK(ScriptVM_MemoryUsed(vm) < 80u << 20);
    ScriptVM_Destroy(vm);
    World_Destroy(world);
    remove_tree(DIR);
}

int main(void) {
    RUN(only_when_used);
    RUN(values);
    RUN(functions);
    RUN(components);
    RUN(entity_scripts);
    RUN(imports_and_reload);
    RUN(parked_levels);
    RUN(saved_games);
    RUN(errors_and_limits);
    return TEST_RESULT();
}
