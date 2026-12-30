// The game runtime (game_runtime.h): scripts and physics together, as a host runs them.
// A scripted ball falls onto a static box, hears on_collision, hops once with
// Physics.impulse and sees the ground with Physics.raycast. Runs without a window.
#include "test.h"
#include "test_files.h"
#include "engine/game_runtime.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include "engine/voxelworld.h"
#include "engine/timeline.h"
#include "engine/water.h"
#include "engine/vfs.h"
#include "engine/terrain.h"
#include "engine/tilemap.h"
#include "engine/scatter.h"
#include "engine/editmesh.h"
#include "engine/gui.h"
#include "engine/navmesh.h"
#include <raylib.h>
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define DIR "test_runtime_tmp"

static const char *BALL =
    "local Ball = {}\n"
    "function Ball.start(self) self.hits = 0 end\n"
    "function Ball.on_collision(self, other)\n"
    "    self.hits = self.hits + 1\n"
    "    hits = self.hits; hit_other = other\n"
    "    if self.hits == 1 then Physics.impulse(self.entity, vector3(0, 6, 0)) end\n"
    "    local h = Physics.raycast(vector3(5, 10, 5), vector3(0, -1, 0))\n"
    "    ground_y = h and h.point.y or -1\n"
    "end\n"
    "return Ball\n";

TEST(ball_bounces_and_hears_it) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_text(DIR "/ball.lua", BALL);
    World *world = World_Create();
    SceneIds ids = Scene_Register(world);
    PhysicsIds pids = Physics_Register(world);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    Entity ground = Scene_Create(world, "ground", ENTITY_NULL);
    *(CCollider *)World_AddRaw(world, ground, pids.collider) =
        (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = { 10, 0.5f, 10 }, .layer = 1, .mask = PHYS_LAYER_ALL };
    Entity ball = Scene_Create(world, "ball", ENTITY_NULL);
    Scene_SetWorldPosition(world, ball, (Vector3){ 0, 3, 0 });
    *(CCollider *)World_AddRaw(world, ball, pids.collider) =
        (CCollider){ .shape = PHYS_SHAPE_SPHERE, .radius = 0.5f, .layer = 1, .mask = PHYS_LAYER_ALL };
    *(CRigidBody *)World_AddRaw(world, ball, pids.rigid_body) = (CRigidBody){ .mass = 1, .friction = 0.5f, .gravity_scale = 1 };
    CScript *s = World_AddRaw(world, ball, Script_Register(world));
    strcpy(s->path, "ball.lua");
    s->enabled = true;

    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = world };
    GameRuntime_Start(&h, NULL);
    CHECK(h.scripts && h.physics && h.models);
    float top_after_landing = 0;
    bool landed = false;
    for (int i = 0; i < 240; i++) {
        GameRuntime_PreUpdate(&h, 1.0f / 60);
        GameRuntime_PostUpdate(&h, 1.0f / 60);
        float y = ((CTransform *)World_GetRaw(world, ball, ids.transform))->position.y;
        if (y < 1.1f) landed = true;
        if (landed && y > top_after_landing) top_after_landing = y;
    }
    double hits = 0, ground_y = 0, other = 0;
    CHECK(ScriptVM_RunString(h.scripts, "function q() return hits, ground_y, hit_other end", "q"));
    CHECK(ScriptVM_Call(h.scripts, "q", ">nnn", &hits, &ground_y, &other));
    CHECK(hits >= 2);                                   // landed, hopped, landed again
    CHECK_NEAR(ground_y, 0.5, 1e-3);                    // the box's top
    CHECK(other == (double)ground);
    CHECK(top_after_landing > 1.5f);                    // the hop
    CHECK_NEAR(((CTransform *)World_GetRaw(world, ball, ids.transform))->position.y, 1.0, 0.05);
    GameRuntime_Stop(&h);
    World_Destroy(world);
    remove_tree(DIR);
}


// ---- helpers ----
static double run_num(GameHost *h, const char *code) {       // runs code defining q(), returns its number
    double r = 0;
    CHECK(ScriptVM_RunString(h->scripts, code, "q"));
    CHECK(ScriptVM_Call(h->scripts, "q", ">n", &r));
    return r;
}

static void frames(GameHost *h, int n) {
    for (int i = 0; i < n; i++) { GameRuntime_PreUpdate(h, 1.0f / 60); GameRuntime_PostUpdate(h, 1.0f / 60); }
}

TEST(queries_and_triggers) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_text(DIR "/zone.lua",
        "local Z = {}\n"
        "function Z.on_trigger_enter(self, other) enters = (enters or 0) + 1; who = other end\n"
        "function Z.on_trigger_exit(self, other) exits = (exits or 0) + 1 end\n"
        "return Z\n");
    World *world = World_Create();
    Scene_Register(world);
    PhysicsIds pids = Physics_Register(world);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    Entity zone = Scene_Create(world, "zone", ENTITY_NULL);
    *(CCollider *)World_AddRaw(world, zone, pids.collider) = (CCollider){
        .shape = PHYS_SHAPE_BOX, .half_extents = { 1, 1, 1 }, .is_trigger = true, .layer = 1, .mask = PHYS_LAYER_ALL };
    CScript *s = World_AddRaw(world, zone, Script_Register(world));
    strcpy(s->path, "zone.lua"); s->enabled = true;
    Entity wall = Scene_Create(world, "wall", ENTITY_NULL);
    Scene_SetWorldPosition(world, wall, (Vector3){ 0, 0, 5 });
    *(CCollider *)World_AddRaw(world, wall, pids.collider) = (CCollider){
        .shape = PHYS_SHAPE_BOX, .half_extents = { 2, 2, 0.5f }, .layer = 1, .mask = PHYS_LAYER_ALL };
    Entity mover = Scene_Create(world, "mover", ENTITY_NULL);
    Scene_SetWorldPosition(world, mover, (Vector3){ 5, 0, 0 });
    *(CCollider *)World_AddRaw(world, mover, pids.collider) = (CCollider){
        .shape = PHYS_SHAPE_SPHERE, .radius = 0.4f, .layer = 1, .mask = PHYS_LAYER_ALL };

    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = world };
    GameRuntime_Start(&h, NULL);
    frames(&h, 2);
    CHECK_NEAR(run_num(&h, "function q() return enters or 0 end"), 0, 0);
    Scene_SetWorldPosition(world, mover, (Vector3){ 0, 0, 0 });          // walks in
    frames(&h, 2);
    CHECK_NEAR(run_num(&h, "function q() return enters or 0 end"), 1, 0);
    CHECK_NEAR(run_num(&h, "function q() return who end"), (double)mover, 0);
    frames(&h, 3);
    CHECK_NEAR(run_num(&h, "function q() return enters or 0 end"), 1, 0);   // not again while inside
    Scene_SetWorldPosition(world, mover, (Vector3){ 5, 0, 0 });          // walks out
    frames(&h, 2);
    CHECK_NEAR(run_num(&h, "function q() return exits or 0 end"), 1, 0);

    // Lua queries: the ray stops at the wall (a trigger does not stop it), the overlap lists it,
    // the sweep reports a fraction
    CHECK_NEAR(run_num(&h, "function q() local h = Physics.raycast(vector3(0,0,-5), vector3(0,0,1)) return h.distance end"), 9.5, 1e-3);
    CHECK_NEAR(run_num(&h, "function q() local h = Physics.raycast(vector3(0,0,-5), vector3(0,0,1), 100, {triggers = true}) return h.distance end"), 4.0, 1e-3);
    CHECK_NEAR(run_num(&h, "function q() return #(Physics.overlap({type='sphere', center=vector3(0,0,4.6), radius=0.5})) end"), 1, 0);
    CHECK_NEAR(run_num(&h, "function q() return #(Physics.overlap({type='box', center=vector3(0,0,0), half=vector3(1,1,1)})) end"), 0, 0);
    CHECK_NEAR(run_num(&h, "function q() local h = Physics.sweep({type='sphere', center=vector3(0,0,0), radius=0.5}, vector3(0,0,10)) return h.fraction end"), 0.4, 0.02);
    CHECK_NEAR(run_num(&h, "function q() return Physics.sweep({type='capsule', a=vector3(0,0,0), b=vector3(0,1,0), radius=0.5}, vector3(0,10,0)) and 1 or 0 end"), 0, 0);
    GameRuntime_Stop(&h);
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(levels_swap_scenes_and_keep_entities) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    World *a = World_Create(); Scene_Register(a);
    Scene_Create(a, "room_a", ENTITY_NULL);
    CHECK(Scene_Save(a, DIR "/a.scene"));
    World *b = World_Create(); Scene_Register(b);
    Scene_Create(b, "room_b1", ENTITY_NULL); Scene_Create(b, "room_b2", ENTITY_NULL);
    CHECK(Scene_Save(b, DIR "/b.scene"));
    World_Destroy(a); World_Destroy(b);

    World *world = World_Create();
    Scene_Register(world);
    Physics_Register(world);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    Entity player = Scene_Create(world, "player", ENTITY_NULL);
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = world };
    GameRuntime_Start(&h, NULL);
    char code[200];
    snprintf(code, sizeof code, "function q() Level.load('a.scene', {keep = {%u}}) return 0 end", (unsigned)player);
    run_num(&h, code);
    frames(&h, 1);
    CHECK(World_IsAlive(world, player));
    int roots = 0;
    for (Entity r = Scene_FirstRoot(world); r; r = Scene_NextSibling(world, r)) roots++;
    CHECK(roots == 2);                                          // player + room_a
    run_num(&h, "function q() Level.load('b.scene') return 0 end");
    frames(&h, 1);
    roots = 0;
    for (Entity r = Scene_FirstRoot(world); r; r = Scene_NextSibling(world, r)) roots++;
    CHECK(roots == 2);                                          // room_b1 + room_b2; the player went
    CHECK(!World_IsAlive(world, player));
    CHECK_NEAR(run_num(&h, "function q() return Level.current() == 'b.scene' and 1 or 0 end"), 1, 0);   // the path as given
    CHECK_NEAR(run_num(&h, "function q() return #Level.add('a.scene') end"), 1, 0);
    CHECK(strstr(Scene_Name(world, Scene_FirstRoot(world)), "room_b") != NULL);
    GameRuntime_Stop(&h);
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(levels_can_be_parked_and_resumed) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    World *a = World_Create(); SceneIds ia = Scene_Register(a);
    Entity ra = Scene_Create(a, "map", ENTITY_NULL);
    Scene_Create(a, "city", ra);
    (void)ia;
    CHECK(Scene_Save(a, DIR "/map.scene"));
    World *b = World_Create(); Scene_Register(b);
    Scene_Create(b, "battle", ENTITY_NULL);
    CHECK(Scene_Save(b, DIR "/battle.scene"));
    World_Destroy(a); World_Destroy(b);

    World *world = World_Create();
    SceneIds ids = Scene_Register(world);
    Physics_Register(world);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    Terrain *ground = Terrain_Create(8, 1.0f);
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = world, .terrain = ground };
    GameRuntime_Start(&h, NULL);
    run_num(&h, "function q() Level.load('map.scene') return 0 end");
    frames(&h, 1);
    Entity map = Scene_FirstRoot(world);
    ((CTransform *)World_GetRaw(world, map, ids.transform))->position = (Vector3){ 3, 4, 5 };
    run_num(&h, "function q() Level.load('battle.scene', { park = 'campaign' }) return 0 end");
    frames(&h, 1);
    CHECK(strcmp(Scene_Name(world, Scene_FirstRoot(world)), "battle") == 0);
    CHECK(h.terrain == NULL);                                       // the ground went with the level, parked
    CHECK_NEAR(run_num(&h, "function q() return #Level.parked() end"), 1, 0);
    run_num(&h, "function q() Level.resume('campaign') return 0 end");
    frames(&h, 1);
    int roots = 0;
    for (Entity r = Scene_FirstRoot(world); r; r = Scene_NextSibling(world, r)) roots++;
    CHECK(roots == 1);                                              // the battle is gone, the map is back
    Entity back = Scene_FirstRoot(world);
    CHECK(strcmp(Scene_Name(world, back), "map") == 0);
    CHECK_NEAR(((CTransform *)World_GetRaw(world, back, ids.transform))->position.y, 4, 1e-5);
    CHECK(Scene_FirstChild(world, back) != ENTITY_NULL);
    CHECK(h.terrain == ground);                                     // the same ground, untouched
    CHECK_NEAR(run_num(&h, "function q() return #Level.parked() end"), 0, 0);
    GameRuntime_Stop(&h);
    Terrain_Free(h.terrain);
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(save_roundtrip_in_lua) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    World *world = World_Create();
    Scene_Register(world);
    Physics_Register(world);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = world, .in_editor = true };
    GameRuntime_Start(&h, NULL);
    CHECK_NEAR(run_num(&h,
        "function q()\n"
        "  local ok = Save.write('slot_1', { gold = 12, name = 'Ana', pos = vector3(1, 2, 3.5), bag = { 'a', 'b', n = 2 }, flag = true, big = 2^40 })\n"
        "  local t = Save.read('slot_1')\n"
        "  if not (ok and t and t.gold == 12 and t.name == 'Ana' and t.pos.z == 3.5 and t.bag[2] == 'b' and t.bag.n == 2 and t.flag and t.big == 2^40) then return 0 end\n"
        "  if math.type(t.gold) ~= 'integer' then return -1 end\n"
        "  if not Save.exists('slot_1') or Save.exists('nope') then return -2 end\n"
        "  if Save.read('nope') ~= nil then return -3 end\n"
        "  Save.write('slot_2', {})\n"
        "  local l = Save.list()\n"
        "  if #l ~= 2 or l[1] ~= 'slot_1' then return -4 end\n"
        "  if Save.write('x', { f = print }) then return -5 end\n"
        "  if pcall(Save.write, '../evil', {}) then return -6 end\n"
        "  Save.delete('slot_1')\n"
        "  return Save.exists('slot_1') and -7 or 1\n"
        "end"), 1, 0);
    GameRuntime_Stop(&h);
    World_Destroy(world);
    remove_tree(DIR);
}

static GameHost *core_start(World **out_w, Project *pr) {
    static GameHost h;
    World *world = World_Create();
    Scene_Register(world);
    Physics_Register(world);
    h = (GameHost){ .api_version = GAME_API_VERSION, .project = pr, .world = world };
    GameRuntime_Start(&h, NULL);
    *out_w = world;
    return &h;
}

TEST(lua_rng_is_seeded_and_streams_are_independent) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  Random.seed(77); local a = {}; for i = 1, 5 do a[i] = Random.int(1, 1000) end\n"
        "  local st = Random.state(); local nxt = Random.int(1, 1000)\n"
        "  Random.seed(77); for i = 1, 5 do if Random.int(1, 1000) ~= a[i] then return 0 end end\n"
        "  Random.set_state(st); if Random.int(1, 1000) ~= nxt then return -1 end\n"
        "  local r1, r2 = Random.new(5), Random.new(5)\n"
        "  if r1:int(1, 100) ~= r2:int(1, 100) then return -2 end\n"
        "  Random.int(1, 10)\n"                       /* the main stream does not move r1 */
        "  if r1:int(1, 100) ~= r2:int(1, 100) then return -3 end\n"
        "  local t = {1, 2, 3, 4, 5, 6}; Random.shuffle(t); table.sort(t)\n"
        "  for i = 1, 6 do if t[i] ~= i then return -4 end end\n"
        "  if Random.pick({}) ~= nil or Random.pick({9}) ~= 9 then return -5 end\n"
        "  local d = Random.roll(3, 6, 2); if d < 5 or d > 20 then return -6 end\n"
        "  local f = Random.float(2, 3); if f < 2 or f >= 3 then return -7 end\n"
        "  return 1\n"
        "end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(lua_clock_turn_mode_and_realtime) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  Clock.set_mode('turn')\n"
        "  order = {}\n"
        "  Clock.schedule(5, function(t) order[#order + 1] = 'a' .. t end)\n"
        "  Clock.schedule(3, function(t) order[#order + 1] = 'b' .. t; if t == 3 then return 4 end end)\n"      /* runs at 3 and 7 */
        "  local n = 0\n"
        "  local id = Clock.every(2, function(t) n = n + 1; if n == 3 then return false end end)\n"
        "  Clock.advance(10)\n"
        "  if table.concat(order, ',') ~= 'b3,a5,b7' then return 0 end\n"
        "  if n ~= 3 or Clock.now() ~= 10 then return -1 end\n"
        "  if Clock.pending() ~= 0 then return -2 end\n"
        "  local c = Clock.schedule(1, function() error('x') end); Clock.cancel(c)\n"
        "  Clock.advance(5); if Clock.now() ~= 15 then return -3 end\n"
        "  local k = 0; local me; me = Clock.every(1, function() k = k + 1; if k == 2 then Clock.cancel(me) end end)\n"
        "  Clock.advance(10); if k ~= 2 then return -4 end\n"
        "  return 1\n"
        "end"), 1, 0);
    CHECK_NEAR(run_num(h, "function q() Clock.restore({ mode = 'realtime' }); ticks = 0; Clock.every(1, function() ticks = ticks + 1 end); return Clock.now() end"), 0, 0);
    frames(h, 30);                                              // half a second at 60 ticks a second
    CHECK_NEAR(run_num(h, "function q() return ticks end"), 30, 1);
    CHECK_NEAR(run_num(h, "function q() Clock.pause(true); local a = ticks; return a end"), 30, 1);
    frames(h, 30);
    CHECK_NEAR(run_num(h, "function q() return ticks end"), 30, 1);                 // paused: no more
    CHECK_NEAR(run_num(h, "function q() Clock.pause(false); Clock.set_scale(2); return Clock.ticks(1.5) end"), 90, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(lua_events_bus) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  log = {}\n"
        "  local function add(s) log[#log + 1] = s end\n"
        "  local h1 = Events.on('door.open', function(a, b) add('open' .. a .. b) end)\n"
        "  Events.on('door.*', function(a) add('any' .. a) end)\n"
        "  Events.once('door.open', function() add('once') end)\n"
        "  if Events.emit('door.open', 1, 2) ~= 3 then return 0 end\n"
        "  if Events.emit('door.open', 3, 4) ~= 2 then return -1 end\n"        /* the once handler is gone */
        "  Events.off(h1)\n"
        "  Events.emit('door.close', 5)\n"
        "  if table.concat(log, ',') ~= 'open12,any1,once,open34,any3,any5' then return -2, table.concat(log, ',') end\n"
        "  local e = world:create()\n"
        "  local n = 0\n"
        "  Events.on('ping', function() n = n + 1 end, e)\n"
        "  Events.emit('ping'); world:destroy(e); Events.emit('ping')\n"
        "  if n ~= 1 or Events.count('ping') ~= 0 then return -3 end\n"            /* an owner's handlers go with it */
        "  Events.on('later', function(x, y) got = x .. y end); got = nil\n"
        "  Events.post('later', 'a', 'b'); if got then return -4 end\n"
        "  return 1\n"
        "end"), 1, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h, "function q() return got == 'ab' and 1 or 0 end"), 1, 0);          // posted events arrive next frame
    CHECK_NEAR(run_num(h, "function q() Events.on('bad', function() error('boom') end); Events.on('bad', function() fine = true end); Events.emit('bad'); return fine and 1 or 0 end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(lua_stats_modifiers_events_and_clock_expiry) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  Clock.set_mode('turn')\n"
        "  local e = world:create()\n"
        "  Stats.define(e, 'max_hp', 20)\n"
        "  Stats.define(e, 'hp', { base = 20, min = 0, max_stat = 'max_hp' })\n"
        "  Stats.define(e, 'str', 10)\n"
        "  changes = {}\n"
        "  Events.on('stat.changed', function(ent, name, new, old) changes[#changes + 1] = name .. ':' .. old .. '>' .. new end)\n"
        "  if Stats.change(e, 'hp', -7) ~= 13 then return 0 end\n"
        "  if Stats.change(e, 'hp', 100) ~= 20 then return -1 end\n"              /* healing stops at max_hp */
        "  local ring = Stats.add_modifier(e, 'str', 'flat', 5, { source = 'ring' })\n"
        "  Stats.add_modifier(e, 'str', 'percent', 0.5, { source = 'potion', duration = 10 })\n"
        "  if Stats.get(e, 'str') ~= 22.5 then return -2 end\n"                   /* (10 + 5) * 1.5 */
        "  Clock.advance(9); if Stats.get(e, 'str') ~= 22.5 then return -3 end\n"
        "  Clock.advance(1); if Stats.get(e, 'str') ~= 15 then return -4 end\n"   /* the potion ran out at tick 10 */
        "  if Stats.remove_source(e, 'ring') ~= 1 or Stats.get(e, 'str') ~= 10 then return -5 end\n"
        "  Stats.add_modifier(e, 'max_hp', 'flat', 10, { source = 'amulet' })\n"
        "  if Stats.change(e, 'hp', 50) ~= 30 then return -6 end\n"
        "  Stats.remove_source(e, 'amulet')\n"
        "  if Stats.get(e, 'hp') ~= 20 then return -7 end\n"                      /* the cap fell and so did hp's value */
        "  if Stats.get(e, 'nope') ~= nil or Stats.get(e, 'nope', 3) ~= 3 or Stats.has(e, 'hp') ~= true then return -8 end\n"
        "  if pcall(Stats.add_modifier, e, 'str', 'bogus', 1) then return -9 end\n"
        "  local d = Stats.dump(e)\n"
        "  Stats.add_modifier(e, 'str', 'mult', 2, { source = 'x', duration = 100 })\n"
        "  local d2 = Stats.dump(e); local f = world:create(); Stats.restore(f, d2)\n"
        "  if Stats.get(f, 'str') ~= 20 or Stats.get(f, 'hp') ~= 20 or #d.mods ~= 0 then return -10 end\n"
        "  local saw = false; for _, c in ipairs(changes) do if c == 'hp:20.0>13.0' then saw = true end end\n"
        "  if not saw then return -11, table.concat(changes, ' ') end\n"
        "  return 1\n"
        "end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(lua_clock_event_jobs_survive_save_state) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  Clock.set_mode('turn')\n"
        "  fired = {}\n"
        "  Events.on('poison', function(data, tick) fired[#fired + 1] = data.dmg .. '@' .. tick end)\n"
        "  Clock.schedule(5, 'poison', { dmg = 3 })\n"
        "  Clock.every(4, 'poison', { dmg = 1 })\n"
        "  Clock.schedule(2, function() end)\n"
        "  Clock.advance(1)\n"
        "  local s = Clock.state()\n"
        "  if #s.jobs ~= 2 or s.skipped ~= 1 or s.tick ~= 1 then return 0 end\n"
        "  Clock.restore({ tick = 100, mode = 'turn', jobs = s.jobs })\n"            /* an old state, replayed later: jobs keep their due ticks */
        "  if Clock.pending() ~= 2 then return -1 end\n"
        "  return 1\n"
        "end"), 1, 0);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  Clock.restore({ tick = 0, mode = 'turn', jobs = { { id = 1, due = 5, period = 0, event = 'poison', data = { dmg = 3 } },\n"
        "                                                  { id = 2, due = 4, period = 4, event = 'poison', data = { dmg = 1 } } } })\n"
        "  fired = {}\n"
        "  Clock.advance(9)\n"
        "  return table.concat(fired, ',') == '1@4,3@5,1@8' and 1 or 0\n"
        "end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

typedef struct { char kind[24]; char id[48]; bool applied; } RefMirror;      // content.h's CContentRef

static void put_content_files(void) {
    put_text(DIR "/items.json",
        "{ \"_kinds\": { \"item\": { \"defaults\": { \"weight\": 1 }, \"required\": [\"name\"] } },\n"
        "  \"item\": { \"sword\": { \"name\": \"Sword\", \"damage\": 7, \"tags\": [\"melee\", \"iron\"] }, \"bad\": { \"damage\": 1 } } }");
    put_text(DIR "/monsters.lua",
        "return { monster = {\n"
        "  goblin = { name = 'Goblin', stats = { hp = 30, max_hp = 30, speed = { base = 4, min = 0 } } },\n"
        "  player = { name = 'Hero', stats = { hp = 50, max_hp = 50 } },\n"
        "} }\n");
}

static void put_level(const char *file, const char *name, bool with_goblin) {
    World *a = World_Create();
    Scene_Register(a);
    Scene_Create(a, name, ENTITY_NULL);
    if (with_goblin) {
        Entity g = Scene_Create(a, "goblin1", ENTITY_NULL);
        RefMirror *r = World_AddRaw(a, g, World_FindComponent(a, "ContentRef"));
        strcpy(r->kind, "monster"); strcpy(r->id, "goblin");
    }
    Scene_Save(a, file);
    World_Destroy(a);
}

TEST(content_registry_definitions_and_spawn) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_content_files();
    World *world;
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    GameHost *h = core_start(&world, &pr);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  if Content.load('items.json') ~= 1 then return 0 end\n"                         /* 'bad' lacks a name: refused */
        "  if Content.load('monsters.lua') ~= 2 then return -1 end\n"
        "  if Content.load('nope.json') ~= 0 then return -2 end\n"
        "  local s = Content.get('item', 'sword')\n"
        "  if s.damage ~= 7 or s.weight ~= 1 or s.tags[2] ~= 'iron' or s.id ~= 'sword' then return -3 end\n"   /* defaults filled in */
        "  if #Content.ids('monster') ~= 2 or Content.ids('monster')[1] ~= 'goblin' then return -4 end\n"
        "  if table.concat(Content.kinds(), ',') ~= 'item,monster' then return -5 end\n"
        "  local c = Content.copy('item', 'sword'); c.damage = 99\n"
        "  if Content.get('item', 'sword').damage ~= 7 then return -6 end\n"
        "  local g = Content.spawn('monster', 'goblin', vector3(1, 2, 3))\n"
        "  if world:name(g) ~= 'Goblin' or Stats.get(g, 'hp') ~= 30 or Stats.get(g, 'speed') ~= 4 then return -7 end\n"
        "  local p = world:position(g); if p.x ~= 1 or p.y ~= 2 or p.z ~= 3 then return -8 end\n"
        "  local k, id, def = Content.of(g); if k ~= 'monster' or id ~= 'goblin' or def.name ~= 'Goblin' then return -9 end\n"
        "  if Content.find('monster', 'goblin') ~= g or #Content.entities('monster') ~= 1 then return -10 end\n"
        "  if pcall(Content.spawn, 'monster', 'dragon') then return -11 end\n"
        "  Content.data(g).looted = true; if Content.data(g).looted ~= true then return -12 end\n"
        "  return 1\n"
        "end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(content_levels_remember_their_monsters) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_content_files();
    put_level(DIR "/cellar.scene", "cellar", true);
    put_level(DIR "/hall.scene", "hall", false);
    World *world;
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    GameHost *h = core_start(&world, &pr);
    CHECK_NEAR(run_num(h, "function q() Content.load('monsters.lua'); Level.load('cellar.scene'); return 0 end"), 0, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h,                                                                  /* a scene's content gets its stats */
        "function q() g = Content.find('monster', 'goblin'); if not g or Stats.get(g, 'hp') ~= 30 then return 0 end\n"
        "  Stats.change(g, 'hp', -25); Content.data(g).mood = 'angry'; Level.load('hall.scene'); return 1 end"), 1, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h, "function q() return #Content.entities('monster') end"), 0, 0);       // the cellar is gone
    CHECK_NEAR(run_num(h, "function q() Level.load('cellar.scene'); return 0 end"), 0, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h,                                                                  /* the goblin is as it was left */
        "function q() local e = Content.entities('monster'); if #e ~= 1 then return -#e end\n"
        "  if Stats.get(e[1], 'hp') ~= 5 or Content.data(e[1]).mood ~= 'angry' then return -9 end\n"
        "  world:destroy(e[1]); Level.load('hall.scene'); return 1 end"), 1, 0);                /* killed */
    frames(h, 1);
    CHECK_NEAR(run_num(h, "function q() Level.load('cellar.scene'); return 0 end"), 0, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h, "function q() return #Content.entities('monster') end"), 0, 0);       // and it stays dead
    CHECK_NEAR(run_num(h, "function q() Content.forget(); Level.load('hall.scene'); return 0 end"), 0, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h, "function q() Level.load('cellar.scene'); return 0 end"), 0, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h, "function q() return #Content.entities('monster') end"), 1, 0);       // a new game: it is back
    GameRuntime_Stop(h);
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(parked_levels_keep_their_content_data) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_content_files();
    put_level(DIR "/cellar.scene", "cellar", true);
    put_level(DIR "/hall.scene", "hall", false);
    World *world;
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    GameHost *h = core_start(&world, &pr);
    CHECK_NEAR(run_num(h, "function q() Content.load('monsters.lua'); Level.load('cellar.scene'); return 0 end"), 0, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h,
        "function q() g = Content.find('monster', 'goblin'); if not g then return 0 end\n"
        "  Stats.change(g, 'hp', -25); Content.data(g).mood = 'angry'; Level.load('hall.scene', { park = 'down' }); return 1 end"), 1, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h, "function q() return #Content.entities('monster') end"), 0, 0);
    CHECK_NEAR(run_num(h, "function q() Level.resume('down'); return 0 end"), 0, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h,
        "function q() local e = Content.entities('monster'); if #e ~= 1 then return -#e end\n"
        "  if Stats.get(e[1], 'hp') ~= 5 or Content.data(e[1]).mood ~= 'angry' then return -9 end\n"
        "  return 1 end"), 1, 0);                                     // exactly one goblin, as it was left
    GameRuntime_Stop(h);
    World_Destroy(world);
    remove_tree(DIR);
}

// Everything a script can hold is there again when its level is resumed, and nothing of it runs meanwhile
static const char *KEEPER =
    "local M = {}\n"
    "local module_count = 0\n"
    "function M.start(self)\n"
    "  starts = (starts or 0) + 1; module_count = module_count + 1; me = self\n"
    "  self.n = 1; self.updates = 0; self.enters = 0; self.pings = 0; self.ticks = 0; self.owned = 0\n"
    "  self.friend = world:spawn('friend'); world:add(self.friend, 'Light').intensity = 7\n"
    "  self.view = world:get(self.friend, 'Light')\n"
    "  self.loop = { name = 'loop' }; self.loop.me = self.loop\n"                      // a table that holds itself
    "  self.bag = Inventory.new(3); self.bag:set(1, 'potion', 2)\n"                    // an object with a class
    "  self.dice = Random.new(5); self.dice:int(1, 100)\n"
    "  local secret = 41; self.secret = function() secret = secret + 1; return secret end\n"
    "  self.co = coroutine.wrap(function() for i = 1, 10 do coroutine.yield(i) end end); self.co()\n"
    "  Events.on('ping', function() self.pings = self.pings + 1 end)\n"
    "  Events.on('ping', function() self.owned = self.owned + 1 end, self.friend)\n"
    "  Events.once('later', function() self.later = true end)\n"
    "  Clock.every(10, function() self.ticks = self.ticks + 1 end)\n"
    "  Clock.schedule(50, 'fifty', 'data')\n"
    "  Events.on('fifty', function(d) self.fifty = d end)\n"
    "end\n"
    "function M.update(self, dt) self.updates = self.updates + 1 end\n"
    "function M.on_trigger_enter(self, other) self.enters = self.enters + 1 end\n"
    "function M.on_trigger_exit(self, other) self.exits = (self.exits or 0) + 1 end\n"
    "function M.on_parked(self) self.parked_seen = world:alive(self.friend) and world:position(self.entity).x end\n"
    "function M.on_resumed(self) self.resumed = (self.resumed or 0) + 1; self.friend_there = world:alive(self.friend) end\n"
    "function M.stop(self) stops = (stops or 0) + 1; last_n = self.n end\n"
    "return M\n";

typedef struct { World *world; GameHost *h; Entity keeper, mover, player; } Keeping;

static Keeping keeping_start(Project *pr) {
    static GameHost h;
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_text(DIR "/keeper.lua", KEEPER);
    put_text(DIR "/player.lua", "local P = {}\nfunction P.start(self) player_starts = (player_starts or 0) + 1 end\n"
                                "function P.update(self) player_updates = (player_updates or 0) + 1 end\nreturn P\n");
    snprintf(pr->root, sizeof pr->root, "%s", DIR);
    Keeping k = { World_Create(), &h, 0, 0, 0 };
    Scene_Register(k.world);
    PhysicsIds pids = Physics_Register(k.world);
    ComponentId script = Script_Register(k.world);
    k.player = Scene_Create(k.world, "player", ENTITY_NULL);
    strcpy(((CScript *)World_AddRaw(k.world, k.player, script))->path, "player.lua");
    Scene_SetWorldPosition(k.world, k.player, (Vector3){ 90, 0, 0 });
    Entity parent = Scene_Create(k.world, "parent", ENTITY_NULL);
    k.keeper = Scene_Create(k.world, "keeper", parent);
    Scene_SetWorldPosition(k.world, k.keeper, (Vector3){ 3, 0, 0 });
    strcpy(((CScript *)World_AddRaw(k.world, k.keeper, script))->path, "keeper.lua");
    *(CCollider *)World_AddRaw(k.world, k.keeper, pids.collider) = (CCollider){
        .shape = PHYS_SHAPE_BOX, .half_extents = { 1, 1, 1 }, .is_trigger = true, .layer = 1, .mask = PHYS_LAYER_ALL };
    k.mover = Scene_Create(k.world, "mover", ENTITY_NULL);
    Scene_SetWorldPosition(k.world, k.mover, (Vector3){ 3, 0, 0 });
    *(CCollider *)World_AddRaw(k.world, k.mover, pids.collider) = (CCollider){ .shape = PHYS_SHAPE_SPHERE, .radius = 0.4f, .layer = 1, .mask = PHYS_LAYER_ALL };
    h = (GameHost){ .api_version = GAME_API_VERSION, .project = pr, .world = k.world, .in_editor = true };
    GameRuntime_Start(&h, NULL);
    CHECK(ScriptVM_RunString(h.scripts, "Clock.set_mode('turn')\nEvents.on('level.loaded', function() loaded = (loaded or 0) + 1 end)\n"
        "Events.on('level.resumed', function(name) resumed = (resumed or 0) + 1 end)\n"
        "function away(keep) Level.load('battle', { park = 'map', keep = keep, build = function() battle = world:spawn('battle') end }) end\n", "setup"));
    frames(&h, 3);
    return k;
}

TEST(parked_scripts_keep_everything) {
    Project pr = { 0 };
    Keeping k = keeping_start(&pr);
    GameHost *h = k.h;
    CHECK(ScriptVM_RunString(h->scripts, "assert(starts == 1 and me.enters == 1 and me.updates == 3)\n"
        "Clock.advance(12); assert(me.ticks == 1)\nEvents.emit('ping'); assert(me.pings == 1 and me.owned == 1)\n"
        "me.n = 99; me.other = me.friend; me.mover = world:parent(me.entity)\n"
        "Stats.define(me.friend, 'speed', 10); Stats.add_modifier(me.friend, 'speed', 'flat', 5, { duration = 30 })\n"
        "Content.data(me.friend).mood = 'calm'; first = me", "before"));
    CHECK(ScriptVM_RunString(h->scripts, "away({ world:children()[1] })", "away"));              // the player stays
    frames(h, 1);

    // In the other level: the map's entities are not there, and nothing of its scripts runs
    CHECK(!World_IsAlive(k.world, k.keeper) && World_IsParked(k.world, k.keeper) && World_IsAlive(k.world, k.player));
    CHECK_EQ_INT(ScriptVM_RunningCount(h->scripts), 1);
    CHECK(ScriptVM_RunString(h->scripts, "assert(me.parked_seen == 3 and stops == nil and me.updates == 3 and loaded == 1)\n"
        "assert(not world:alive(me.friend) and not pcall(function() return me.view.intensity end))\n"
        "Events.emit('ping'); assert(me.pings == 1 and me.owned == 1)\n"
        "Events.emit('later'); assert(me.later == nil)\n"
        "Clock.advance(1000); assert(me.ticks == 1 and me.fifty == nil)\n"
        "for i = 1, 100 do local e = world:spawn('b' .. i); assert(e ~= me.entity and e ~= me.friend) end", "during"));
    frames(h, 5);
    CHECK(ScriptVM_RunString(h->scripts, "assert(me.updates == 3 and player_starts == 1 and player_updates == 9, player_updates)\n"
        "Level.resume('map', { keep = { world:children()[1] } })", "back"));
    frames(h, 1);

    // Back: the same entities, the same table, everything in it
    CHECK(World_IsAlive(k.world, k.keeper) && World_IsAlive(k.world, k.mover) && !World_IsParked(k.world, k.keeper));
    CHECK(strcmp(Scene_Name(k.world, Scene_Parent(k.world, k.keeper)), "parent") == 0);
    CHECK(ScriptVM_RunString(h->scripts, "assert(me == first and starts == 1 and stops == nil and player_starts == 1)\n"
        "assert(me.n == 99 and me.updates == 4 and me.resumed == 1 and me.friend_there and resumed == 1 and loaded == 1)\n"
        "assert(me.loop.me == me.loop and me.bag:count('potion') == 2 and me.secret() == 42 and me.co() == 2)\n"
        "assert(world:alive(me.friend) and me.view.intensity == 7 and world:parent(me.entity) == me.mover)\n"
        "assert(Content.data(me.friend).mood == 'calm')\n"
        "Events.emit('ping'); assert(me.pings == 2 and me.owned == 2)\n"
        "Events.emit('later'); assert(me.later == true)", "after"));
    frames(h, 3);
    CHECK(ScriptVM_RunString(h->scripts, "assert(me.enters == 1 and me.exits == nil, 'what was inside is still inside')\n"
        "assert(Stats.get(me.friend, 'speed') == 15)\n"                      // 18 of its 30 ticks are left
        "Clock.advance(7); assert(me.ticks == 1); Clock.advance(1); assert(me.ticks == 2)\n"            // and 8 of the timer's 10
        "Clock.advance(21); assert(Stats.get(me.friend, 'speed') == 15); Clock.advance(1); assert(Stats.get(me.friend, 'speed') == 10)\n"
        "Clock.advance(7); assert(me.fifty == nil); Clock.advance(1); assert(me.fifty == 'data')", "time"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);

    // Again and again, with garbage collected in between
    for (int i = 0; i < 20; i++) {
        CHECK(ScriptVM_RunString(h->scripts, "away({})", "away"));
        frames(h, 2);
        CHECK(ScriptVM_RunString(h->scripts, "collectgarbage(); Level.resume('map')", "back"));
        frames(h, 2);
    }
    CHECK(ScriptVM_RunString(h->scripts, "assert(me == first and starts == 1 and me.resumed == 21 and me.secret() == 43 and me.enters == 1)\n"
        "Events.emit('ping'); assert(me.pings == 3)", "many"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);
    GameRuntime_Stop(h);
    World_Destroy(k.world);
    remove_tree(DIR);
}

// A game saved in one level while another is parked: both are back in a later session, with what their scripts held
static const char *MAP_SCRIPT =
    "local M = {}\n"
    "local Unit = {}\nUnit.__index = Unit\nfunction Unit:hurt(n) self.hp = self.hp - n; return self.hp end\n"
    "local function listen(self) Events.on('ping', function() self.pings = (self.pings or 0) + 1 end) end\n"
    "function M.start(self)\n"
    "  map_starts = (map_starts or 0) + 1; me = self; listen(self)\n"
    "  self.n = 1.5; self.text = 'a\\0b'; self.big = math.maxinteger; self.none = nil\n"
    "  self.friend = world:spawn('friend'); world:add(self.friend, 'Light').intensity = 7\n"
    "  self.view = world:get(self.friend, 'Light'); self.at = world:get(self.entity, 'Transform').position\n"
    "  self.loop = { name = 'loop' }; self.loop.me = self.loop; self.same = self.loop\n"
    "  self.unit = setmetatable({ hp = 10, of = self }, Unit); self.units = { [self.friend] = self.unit }\n"
    "  self.bag = Inventory.new(3); self.bag:set(1, 'potion', 2)\n"
    "  self.dice = Random.new(5); self.dice:int(1, 100)\n"
    "  self.sort = table.sort; self.world_again = world\n"
    "  self.def = Content.get('item', 'potion')\n"
    "  self.lost = function() end\n"
    "  self.job = Clock.schedule(50, 'fifty', { 'data' }); Clock.every(10, 'ten')\n"
    "  Clock.every(5, function() end)\n"
    "  Content.data(self.friend).unit = self.unit\n"
    "end\n"
    "function M.on_loaded(self) map_loaded = (map_loaded or 0) + 1; me = self; self.friend_there = world:alive(self.friend); listen(self) end\n"
    "function M.on_resumed(self) map_resumed = (map_resumed or 0) + 1 end\n"
    "function M.on_trigger_enter(self, other) self.enters = (self.enters or 0) + 1 end\n"
    "function M.stop(self) map_stops = (map_stops or 0) + 1 end\n"
    "return M\n";
static const char *FIGHT_SCRIPT =
    "local M = {}\nfunction M.start(self) fight_starts = (fight_starts or 0) + 1; fight = self; self.round = 3; Events.on('ping', function() end) end\n"
    "function M.update(self) fight = self; self.updates = (self.updates or 0) + 1 end\n"
    "function M.stop(self) fight_stops = (fight_stops or 0) + 1 end\nreturn M\n";
static const char *SAVED_ITEMS = "Content.define('item', 'potion', { price = 5 })\nEvents.on('game.loaded', function(slot, meta) game_loaded = meta.title end)\n";

static GameHost *session_start(Project *pr, World **world, const char *script) {
    static GameHost h;
    *world = World_Create();
    Scene_Register(*world);
    PhysicsIds pids = Physics_Register(*world);
    ComponentId id = Script_Register(*world);
    Entity e = Scene_Create(*world, "root", Scene_Create(*world, "parent", ENTITY_NULL));
    Scene_SetWorldPosition(*world, e, (Vector3){ 3, 0, 0 });
    strcpy(((CScript *)World_AddRaw(*world, e, id))->path, script);
    if (strcmp(script, "map.lua") == 0) {
        *(CCollider *)World_AddRaw(*world, e, pids.collider) = (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = { 1, 1, 1 }, .is_trigger = true, .layer = 1, .mask = PHYS_LAYER_ALL };
        Entity mover = Scene_Create(*world, "mover", ENTITY_NULL);
        Scene_SetWorldPosition(*world, mover, (Vector3){ 3, 0, 0 });
        *(CCollider *)World_AddRaw(*world, mover, pids.collider) = (CCollider){ .shape = PHYS_SHAPE_SPHERE, .radius = 0.4f, .layer = 1, .mask = PHYS_LAYER_ALL };
    }
    h = (GameHost){ .api_version = GAME_API_VERSION, .project = pr, .world = *world, .in_editor = true };
    GameRuntime_Start(&h, NULL);
    CHECK(ScriptVM_RunString(h.scripts, SAVED_ITEMS, "items"));
    return &h;
}

TEST(a_game_saved_with_a_level_parked_has_all_of_it) {
    Project pr = { 0 };
    remove_tree(DIR);
    MakeDirectory(DIR);
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    put_text(DIR "/map.lua", MAP_SCRIPT);
    put_text(DIR "/fight.lua", FIGHT_SCRIPT);
    put_text(DIR "/menu.lua", "local M = {}\nfunction M.stop() menu_stops = (menu_stops or 0) + 1 end\nreturn M\n");
    World *world;
    GameHost *h = session_start(&pr, &world, "map.lua");
    CHECK(ScriptVM_RunString(h->scripts, "Clock.set_mode('turn')", "turn"));
    frames(h, 3);
    CHECK(ScriptVM_RunString(h->scripts, "Clock.advance(12); assert(me.enters == 1)\nEvents.emit('ping')\nme.n = 2.5; me.unit:hurt(3); next_roll = nil\n"
        "world:set_position(me.friend, vector3(4, 5, 6))\n"
        "Stats.define(me.friend, 'speed', 10); Stats.add_modifier(me.friend, 'speed', 'flat', 5, { duration = 30 })\n"
        "Level.load('battle', { park = 'map', build = function() local e = world:spawn('fighter'); world:add(e, 'Script').path = 'fight.lua' end })", "away"));
    frames(h, 3);
    CHECK(ScriptVM_RunString(h->scripts, "Clock.advance(100); Clock.schedule(9, 'nine'); fight.round = 4; fight.friend = me.friend\n"
        "assert(Save.game('one', { title = 'mid-battle' })); assert(Save.info('one').level == 'battle')\n"
        "ids = { me.entity, me.friend, fight.entity }", "save"));
    double ids[3];
    for (int i = 0; i < 3; i++) { char code[64]; snprintf(code, sizeof code, "function q() return ids[%d] end", i + 1); ids[i] = run_num(h, code); }
    double roll = run_num(h, "function q() return me.dice:int(1, 1000000) end");

    // The same session goes back to it
    CHECK(ScriptVM_RunString(h->scripts, "fight.round = 50; me.n = 60; old = fight; Level.resume('map')", "go on"));
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "Clock.advance(500); assert(Save.load_game('one'))", "load"));
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "assert(fight ~= old and fight.round == 4 and fight.updates > 0 and map_loaded == nil and #Level.parked() == 1)", "loaded"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);
    GameRuntime_Stop(h);
    World_Destroy(world);

    // Another session, twice: the second time from a game saved before the map was resumed
    for (int pass = 0; pass < 2; pass++) {
        h = session_start(&pr, &world, "menu.lua");
        frames(h, 5);
        CHECK(ScriptVM_RunString(h->scripts, pass ? "assert(Save.load_game('two'))" : "assert(Save.load_game('one'))", "load"));
        frames(h, 2);
        char code[256];
        snprintf(code, sizeof code, "assert(menu_stops == 1 and fight_starts == nil and fight.round == 4 and fight.entity == %.0f and fight.friend == %.0f, 'the battle')\n"
                 "assert(game_loaded == 'mid-battle' and Level.current() == 'battle' and Level.parked()[1] == 'map' and #world:children() == 1)", ids[2], ids[1]);
        CHECK(ScriptVM_RunString(h->scripts, code, "battle"));
        CHECK(World_IsParked(world, (Entity)ids[0]) && World_IsParked(world, (Entity)ids[1]) && !World_IsAlive(world, (Entity)ids[0]));
        if (!pass) CHECK(ScriptVM_RunString(h->scripts, "assert(Save.game('two', { title = 'mid-battle' }))", "again"));
        CHECK(ScriptVM_RunString(h->scripts, "assert(me == nil and map_loaded == nil)\nEvents.on('nine', function() nine = true end)\n"
            "Clock.advance(8); assert(not nine); Clock.advance(1); assert(nine); Clock.advance(200); Level.resume('map')", "resume"));
        frames(h, 3);
        snprintf(code, sizeof code, "assert(me and me.entity == %.0f and me.friend == %.0f and map_starts == nil and map_loaded == 1 and map_resumed == 1 and fight_stops == 1)", ids[0], ids[1]);
        CHECK(ScriptVM_RunString(h->scripts, code, "map"));
        CHECK(ScriptVM_RunString(h->scripts,
            "assert(me.n == 2.5 and me.text == 'a\\0b' and me.big == math.maxinteger and math.type(me.big) == 'integer' and me.friend_there, 'plain')\n"
            "assert(me.view.intensity == 7 and me.at.x == 3, 'views')\nme.view.intensity = 8; assert(world:get(me.friend, 'Light').intensity == 8)\n"
            "assert(me.loop.me == me.loop and me.same == me.loop and me.loop.name == 'loop', 'loops')\n"
            "assert(me.unit:hurt(1) == 6 and me.unit.of == me and me.units[me.friend] == me.unit, 'classes')\n"
            "assert(Content.data(me.friend).unit == me.unit, 'shared')\n"
            "assert(me.bag:count('potion') == 2 and me.sort == table.sort and me.world_again == world and me.lost == nil, 'engine things')\n"
            "assert(me.def == Content.get('item', 'potion') and me.def.price == 5, 'definitions')\n"
            "assert(world:position(me.friend).z == 6 and world:name(world:parent(me.entity)) == 'parent' and world:name(me.friend) == 'friend', 'entities')\n"
            "assert(me.enters == 1, 'what was inside is still inside')\n"
            "assert(me.pings == 1); Events.emit('ping'); assert(me.pings == 2, 'one handler')", "variables"));
        CHECK_NEAR(run_num(h, "function q() return me.dice:int(1, 1000000) end"), roll, 0);
        CHECK(ScriptVM_RunString(h->scripts, "tens = 0; Events.on('ten', function() tens = tens + 1 end); Events.on('fifty', function(d) fifty = d[1] end)\n"
            "assert(Stats.get(me.friend, 'speed') == 15)\nClock.advance(29); assert(Stats.get(me.friend, 'speed') == 15 and tens == 3, tens)\n"
            "Clock.advance(1); assert(Stats.get(me.friend, 'speed') == 10)\n"
            "Clock.advance(7); assert(not fifty); Clock.advance(1); assert(fifty == 'data')", "time"));
        CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);
        GameRuntime_Stop(h);
        World_Destroy(world);
    }
    remove_tree(DIR);
}

TEST(a_game_can_be_saved_whole) {
    Project pr = { 0 };
    remove_tree(DIR);
    MakeDirectory(DIR);
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    put_text(DIR "/map.lua", MAP_SCRIPT);
    World *world;
    GameHost *h = session_start(&pr, &world, "map.lua");
    frames(h, 3);
    CHECK(ScriptVM_RunString(h->scripts, "me.n = 9; assert(Save.game('usual')); assert(Save.game('whole', nil, { whole = true }))\n"
        "assert(Save.read('usual').whole == nil and Save.read('usual').version == 1 and #Save.read('whole').whole == 1)\n"
        "big = string.rep('x', 9 * 1024 * 1024); assert(Save.write('big', { big })); assert(Save.read('big')[1] == big); big = nil", "save"));
    // Entities made afterwards are gone, those destroyed are back, also when their slots are taken
    CHECK(ScriptVM_RunString(h->scripts, "me.n = 10; world:destroy(me.friend); for i = 1, 20 do world:spawn('x') end; assert(Save.load_game('whole'))", "load"));
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "assert(me.n == 9 and me.friend_there and #world:children() == 3 and map_loaded == 1 and map_resumed == nil and map_starts == 1 and map_stops == 1, #world:children())\n"
        "Events.emit('ping'); assert(me.pings == 1)\nme.n = 10; assert(Save.load_game('whole'))", "loaded"));
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "assert(me.n == 9 and map_loaded == 2)", "twice"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
    remove_tree(DIR);
}

// Ground, buildings, navigation and tile maps that were changed while the game ran, in the parked level and in the one running
static void ground_scene(const char *name, float height) {
    char path[128];
    Terrain *t = Terrain_Create(64, 1.0f);
    for (int z = 0; z <= 64; z++) for (int x = 0; x <= 64; x++) Terrain_SetSample(t, x, z, height);
    snprintf(path, sizeof path, DIR "/%s.terrain", name);
    CHECK(Terrain_Save(t, path));
    Terrain_Free(t);
    World *s = World_Create();
    Scene_Register(s);
    PhysicsIds pids = Physics_Register(s);
    Navigation_Register(s);
    ComponentId tiles = World_RegisterComponent(s, &CTileMapType);
    Entity ground = Scene_Create(s, "ground", ENTITY_NULL);
    snprintf(((CTerrain *)World_AddRaw(s, ground, World_FindComponent(s, "Terrain")))->path, 64, "%s.terrain", name);
    CNavSurface *nav = World_AddRaw(s, ground, World_FindComponent(s, "NavSurface"));
    Reflect_SetDefaults(&CNavSurfaceType, nav);
    snprintf(nav->data, sizeof nav->data, "%s.navmesh", name);
    nav->center = (Vector3){ 32, height, 32 };
    nav->size = (Vector3){ 40, 40, 40 };
    strcpy(((CScatter *)World_AddRaw(s, ground, World_RegisterComponent(s, &CScatterType)))->data, "trees.scatter");
    CTileMap *map = World_AddRaw(s, Scene_Create(s, "tiles", ENTITY_NULL), tiles);
    strcpy(map->map, "floor.tilemap");
    map->cell = 1;
    for (int i = 0; i < 2; i++) {                                               // a tower and a wall
        Entity e = Scene_Create(s, i ? "wall" : "tower", ENTITY_NULL);
        Scene_SetWorldPosition(s, e, (Vector3){ i ? 40.0f : 24.0f, height + 1, 32 });
        *(CCollider *)World_AddRaw(s, e, pids.collider) = (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = { 2, 2, 2 }, .layer = 1, .mask = PHYS_LAYER_ALL };
    }
    snprintf(path, sizeof path, DIR "/%s.scene", name);
    CHECK(Scene_Save(s, path));
    World_Destroy(s);
}

static const char *GROUND_CHECKS =
    "function find(name) for _, e in ipairs(world:children()) do if world:name(e) == name then return e end end end\n"
    "function near(a, b) return math.abs(a - b) < 0.01 end\n"
    "function map_as_left()\n"
    "  assert(near(Terrain.HeightAt(20, 20), 0) and near(Terrain.HeightAt(12, 12), -3) and near(Terrain.HeightAt(50, 12), 4), 'heights')\n"
    "  assert(Terrain.IsHole(12.5, 50.5) and Terrain.HoleCount() == holes and Terrain.LayerAt(50, 50) == 2 and Terrain.LayerAt(5, 5) == 0, 'holes and paint')\n"
    "  assert(Terrain.LayerTint(1).r == 200 and Terrain.LayerTint(1).g == 120, 'tint')\n"
    "  assert(Terrain.OverlayAt(0, 10, 10) == 7 and Terrain.OverlayAt(0, 40, 40) == 0, 'overlay')\n"
    "  assert(not find('tower') and find('wall') and find('fort'), 'buildings')\n"
    "  assert(Navigation.walkable(vector3(18, 0, 32), vector3(30, 0, 32)), 'the tower is gone')\n"
    "  assert(not Navigation.walkable(vector3(34, 0, 32), vector3(46, 0, 32)), 'the wall stands')\n"
    "  assert(not Navigation.walkable(vector3(18, 0, 24), vector3(30, 0, 24)), 'the fort stands')\n"
    "end\n"
    "function battle_as_left()\n"
    "  assert(near(Terrain.HeightAt(20, 20), 9) and near(Terrain.HeightAt(5, 5), 10) and Terrain.HoleCount() == 0, 'battle ground')\n"
    "  assert(TileMap.Get(find('tiles'), 3, -4) == 5 and TileMap.Get(find('tiles'), 0, 0) == -1, 'tiles')\n"
    "  assert(Scatter.Count(find('ground')) == 1, 'trees')\n"
    "end\n";

TEST(a_saved_game_keeps_changed_ground_buildings_and_navigation) {
    Project pr = { 0 };
    remove_tree(DIR);
    MakeDirectory(DIR);
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    ground_scene("map", 0);
    ground_scene("battle", 10);
    put_text(DIR "/menu.lua", "return {}\n");
    TileData tiles = { 0 };
    TileData_Set(&tiles, 0, 0, 1);
    CHECK(TileData_Save(&tiles, DIR "/floor.tilemap"));
    TileData_Free(&tiles);
    Scatter_FreeAll();
    ScatterSet *trees = Scatter_Get(DIR, "trees.scatter");                      // the ones that are drawn (the renderer asks with the project's folder)
    ScatterSet_Add(trees, (ScatterInstance){ 5, 0, 5, 0, 1 });
    CHECK(ScatterSet_Save(trees));
    ScatterSet_Add(trees, (ScatterInstance){ 50, 0, 50, 0, 1 });               // not saved yet, as in the editor
    World *world;
    GameHost *h = session_start(&pr, &world, "menu.lua");
    CHECK(ScriptVM_RunString(h->scripts, GROUND_CHECKS, "checks"));
    CHECK(ScriptVM_RunString(h->scripts, "Level.load('map.scene')", "map"));
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "assert(Navigation.bake()); assert(not Navigation.walkable(vector3(18, 0, 32), vector3(30, 0, 32)))\n"
        "assert(Navigation.save('map.navmesh')); \n"
        "Terrain.Raise(12, 12, 5, -3); Terrain.Flatten(50, 12, 4, 4); Terrain.CutHole(12, 50, 3, true); Terrain.Paint(50, 50, 4, 2, 1); Terrain.SetLayerTint(1, color(200, 120, 40)); holes = Terrain.HoleCount()\n"
        "assert(holes > 0)\nTerrain.SetOverlay(0, 64, 64, 0, 0, 64, 64); Terrain.PaintOverlay(0, 10, 10, 3, 7); Terrain.SetDecal(0, vector2(3, 4), vector2(1, 1), 0, 1, color(255, 0, 0), 0.2)\n"
        "world:destroy(find('tower'))\n"
        "local fort = world:spawn('fort'); world:set_position(fort, vector3(24, 1, 24)); world:add(fort, 'Collider', { shape = 'Box', half_extents = vector3(2, 2, 2) })", "battered"));
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "assert(Navigation.bake()); map_as_left(); Fog.Setup(8, 8, 0, 0, 64, 64, 1); Fog.ExploreAll(0, true); Fog.Show(1); Level.load('battle.scene', { park = 'map' })", "away"));
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "assert(Scatter.Count(find('ground')) == 2 and Scatter.Erase(find('ground'), vector3(5, 0, 5), 2) == 1)\n"
        "Terrain.Raise(20, 20, 5, -1); TileMap.Set(find('tiles'), 3, -4, 5); TileMap.Set(find('tiles'), 0, 0, -1)\n"
        "local m = Mesh.Shape('Cube'); m:DeleteFaces(1); faces = m:FaceCount(); m:Show(find('wall')); shown = world:get(find('wall'), 'Model').path\n"
        "battle_as_left(); assert(not Fog.Active()); Fog.Setup(4, 4, 0, 0, 64, 64, 2); Fog.ExploreAll(1, true); assert(Save.game('one'))", "battle"));
    char holes[64], shown[128];
    snprintf(holes, sizeof holes, "holes = %d", (int)run_num(h, "function q() return holes end"));
    CHECK_NEAR(run_num(h, "function q() return shown == '.script_meshes/mesh1.emesh' and 1 or 0 end"), 1, 0);
    snprintf(shown, sizeof shown, DIR "/.script_meshes/mesh1.emesh");
    int faces = (int)run_num(h, "function q() return faces end");
    CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);
    GameRuntime_Stop(h);
    Terrain_Free(h->terrain);
    World_Destroy(world);
    CHECK(ScatterSet_Count(trees) == 2 && ScatterSet_Dirty(trees));             // the game's changes are gone with it
    for (int pass = 0; pass < 2; pass++) {                                    // the second from a game saved before the map was resumed
        h = session_start(&pr, &world, "menu.lua");
        CHECK(ScriptVM_RunString(h->scripts, GROUND_CHECKS, "checks"));
        CHECK(ScriptVM_RunString(h->scripts, holes, "holes"));
        CHECK(EditMesh_Live(shown) == NULL);
        CHECK(ScriptVM_RunString(h->scripts, pass ? "assert(Save.load_game('two'))" : "assert(Save.load_game('one'))", "load"));
        frames(h, 2);
        CHECK(ScriptVM_RunString(h->scripts, "battle_as_left(); assert(Fog.Explored(1, 5, 5) and not Fog.Explored(0, 5, 5))", "battle"));       // each level its own fog
        CHECK(EditMesh_Live(shown) && EditMesh_Live(shown)->face_count == faces);
        CHECK(Physics_Terrain(h->physics) == h->terrain);
        if (!pass) CHECK(ScriptVM_RunString(h->scripts, "assert(Save.game('two'))", "again"));
        CHECK(ScriptVM_RunString(h->scripts, "Level.resume('map')", "resume"));
        frames(h, 2);
        CHECK(ScriptVM_RunString(h->scripts, "map_as_left(); assert(Fog.Explored(0, 5, 5) and not Fog.Explored(1, 5, 5)); assert(Save.game('three', nil, { whole = true })); Level.load('map.scene')", "map"));
        frames(h, 2);
        CHECK(ScriptVM_RunString(h->scripts, "assert(near(Terrain.HeightAt(12, 12), 0) and not Fog.Active() and Terrain.LayerTint(1).r ~= 200 and Terrain.HoleCount() == 0 and find('tower'), 'a level that is loaded is as its files')\n"
            "assert(not Navigation.walkable(vector3(18, 0, 32), vector3(30, 0, 32)))\n"
            "assert(Save.game('files', nil, { whole = true })); local d = Save.read('files').whole[1]; assert(not d.ground and not d.navigation, 'only changes are saved')\n"
            "assert(Save.load_game('three'))", "fresh"));
        frames(h, 2);
        CHECK(ScriptVM_RunString(h->scripts, "map_as_left(); assert(Fog.Explored(0, 5, 5)); assert(Save.load_game('files'))", "third"));
        frames(h, 2);
        CHECK(ScriptVM_RunString(h->scripts, "assert(near(Terrain.HeightAt(12, 12), 0) and #Level.parked() == 0 and find('tower') and not Fog.Active())", "files"));
        CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);
        GameRuntime_Stop(h);
        Terrain_Free(h->terrain);
        World_Destroy(world);
        CHECK(ScatterSet_Count(trees) == 2 && ScatterSet_Dirty(trees));
    }
    Scatter_FreeAll();
    Scatter_SetRoot(NULL);
    remove_tree(DIR);
}

// A mesh that a script made and holds in its variables
TEST(a_saved_script_keeps_its_meshes) {
    Project pr = { 0 };
    remove_tree(DIR);
    MakeDirectory(DIR);
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    put_text(DIR "/mesh.lua", "local M = {}\nfunction M.start(self) me = self; self.mesh = Mesh.Shape('Cube'); self.same = self.mesh; self.after = { 1 }; self.after_too = self.after; self.mesh:Show(self.entity) end\n"
        "function M.on_loaded(self) me = self end\nreturn M\n");
    World *world;
    GameHost *h = session_start(&pr, &world, "mesh.lua");
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "me.mesh:DeleteFaces(1); me.mesh:Show(me.entity); faces = me.mesh:FaceCount(); assert(Save.game('one', nil, { whole = true })); me.mesh:DeleteFaces(1)\n"
        "assert(Save.load_game('one'))", "save"));
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "assert(me.mesh == me.same and me.after == me.after_too and me.after[1] == 1 and me.mesh:FaceCount() == faces)\n"
        "local before = world:get(me.entity, 'Model').path; me.mesh:Show(me.entity); assert(world:get(me.entity, 'Model').path == before)\n"
        "local other = Mesh.Shape('Cube'); other:Show(me.entity); assert(world:get(me.entity, 'Model').path ~= before)", "loaded"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(a_saved_level_has_what_the_engine_knows_of_it) {
    Project pr = { 0 };
    remove_tree(DIR);
    MakeDirectory(DIR);
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    put_text(DIR "/map.lua", MAP_SCRIPT);
    World *world;
    GameHost *h = session_start(&pr, &world, "map.lua");
    Entity ground = Scene_Create(world, "ground", ENTITY_NULL), loose = World_CreateEntity(world);
    ComponentId voxel = World_FindComponent(world, "VoxelWorld"), agent = World_FindComponent(world, "NavAgent");
    CVoxelWorld *v = World_AddRaw(world, ground, voxel);
    v->generator = VOXELGEN_FLAT; v->ground_height = 10; v->water = false; v->view_chunks = 2; v->height_chunks = 2; v->depth_chunks = 1; v->background = false;
    Entity walker = Scene_Create(world, "walker", ENTITY_NULL);
    CNavAgent *a = World_AddRaw(world, walker, agent);
    a->group = 4; a->path_count = 2; a->path[1] = (Vector3){ 7, 8, 9 };
    strcpy(((CName *)World_AddRaw(world, loose, World_FindComponent(world, "Name")))->text, "loose");
    frames(h, 2);
    Navigation_SetGroupTarget(world, 4, (Vector3){ 50, 0, 60 });
    a = World_GetRaw(world, walker, agent);
    a->path_count = 2; a->path[1] = (Vector3){ 7, 8, 9 };
    VoxelWorlds_Update(world, (Vector3){ 8, 8, 8 });                // (drawing the scene does it)
    CHECK(VoxelWorld_Dig(world, ground, 4, 10, 4, 3) > 0);
    CHECK(ScriptVM_RunString(h->scripts, "Grid.setup{ cell = 1 }; brain = AI.attach(me.friend, 'patrol', { route = { { x = 0, y = 0 }, { x = 3, y = 0 } } }); brain.mem.seen = me.friend\n"
        "assert(Save.game('parts', nil, { whole = true })); state = brain.state; old = brain", "save"));
    NavGroupTarget before[4], after[4];
    int n = Navigation_ListGroups(NULL, before, 4);
    CHECK_EQ_INT(n, 1);
    CHECK(ScriptVM_RunString(h->scripts, "AI.detach(me.friend); Save.load_game('parts')", "load"));
    GameRuntime_PreUpdate(h, 0);
    CHECK_EQ_INT(Navigation_ListGroups(NULL, after, 4), 1);
    CHECK(after[0].group == 4 && after[0].target.z == before[0].target.z);
    a = World_GetRaw(world, walker, agent);
    CHECK(a && a->group == 4 && a->path[1].z == 9);
    CHECK(World_IsAlive(world, loose) && strcmp(Scene_Name(world, loose), "loose") == 0);
    CHECK(ScriptVM_RunString(h->scripts, "local b = AI.brain(me.friend); assert(b and b ~= old and b.state == state and b.mem.seen == me.friend and b.cfg.route[2].x == 3 and getmetatable(b) == getmetatable(old))", "brain"));
    frames(h, 1);
    VoxelWorlds_Update(world, (Vector3){ 8, 8, 8 });                // (drawing the scene does it)
    CHECK(!VoxelWorld_IsSolid(world, ground, 4, 10, 4) && VoxelWorld_IsSolid(world, ground, 20, 5, 20));
    CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
    remove_tree(DIR);
}

// Many units with a script each: how long it takes is shown, not checked
TEST(a_big_level_can_be_saved) {
    Project pr = { 0 };
    remove_tree(DIR);
    MakeDirectory(DIR);
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    put_text(DIR "/menu.lua", "return {}\n");
    put_text(DIR "/unit.lua", "local M = {}\nfunction M.start(self) self.hp = 10; self.orders = { { x = 1, y = 2 }, { x = 3, y = 4 } }; self.target = self.entity end\nreturn M\n");
    World *world;
    GameHost *h = session_start(&pr, &world, "menu.lua");
    CHECK(ScriptVM_RunString(h->scripts, "for i = 1, 5000 do local e = world:spawn('unit' .. i); world:add(e, 'Script').path = 'unit.lua'; Stats.define(e, 'hp', i) end", "units"));
    frames(h, 1);
    double start = GetTime();
    CHECK(ScriptVM_RunString(h->scripts, "assert(Save.game('big', nil, { whole = true }))", "save"));
    double saved = GetTime();
    CHECK(ScriptVM_RunString(h->scripts, "assert(Save.load_game('big'))", "load"));
    GameRuntime_PreUpdate(h, 0);
    printf("       5000 units: saved in %.0f ms, loaded in %.0f ms, %d KB\n", (saved - start) * 1000, (GetTime() - saved) * 1000, GetFileLength(DIR "/.saves/big.sav") / 1024);
    CHECK_EQ_INT(ScriptVM_RunningCount(h->scripts), 5001);
    CHECK_NEAR(run_num(h, "function q() local n = 0; for _, e in ipairs(world:children()) do if world:name(e):find('unit') then n = n + Stats.get(e, 'hp') end end return n end"), 5000.0 * 5001 / 2, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(parked_levels_can_be_forgotten) {
    Project pr = { 0 };
    Keeping k = keeping_start(&pr);
    GameHost *h = k.h;
    CHECK(ScriptVM_RunString(h->scripts, "me.n = 7; pending = Clock.pending(); away()", "away"));
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "assert(stops == nil and Clock.pending() == pending - 2 and Clock.state().skipped == 2)\n"
        "assert(Level.discard('map') and not Level.discard('map') and #Level.parked() == 0)", "discard"));
    CHECK(!World_IsParked(k.world, k.keeper) && !World_IsAlive(k.world, k.keeper));
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "assert(stops == 1 and last_n == 7 and Clock.state().skipped == 0)\n"
        "away()", "stopped"));                                        // (the same name again: a level without scripts)
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "stay = world:spawn('stay'); Level.resume('map'); Level.discard('map')", "resume and discard"));
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "assert(world:alive(stay), 'the level that runs stays')", "stays"));
    // A game that ends with a level parked stops its scripts too
    CHECK(ScriptVM_RunString(h->scripts, "local e = world:spawn('again'); world:add(e, 'Script').path = 'keeper.lua'", "again"));
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "away()", "away"));
    frames(h, 2);
    GameRuntime_Stop(h);
    World_Destroy(k.world);
    remove_tree(DIR);
}

TEST(two_levels_with_scripts_swap) {
    Project pr = { 0 };
    Keeping k = keeping_start(&pr);
    GameHost *h = k.h;
    put_text(DIR "/side.lua", "local M = {}\nfunction M.start(self) side = self; side_starts = (side_starts or 0) + 1; self.n = 0; self.sum = function() self.n = self.n + 1; return self.n end end\n"
                              "function M.update(self) self.sum() end\nreturn M\n");
    CHECK(ScriptVM_RunString(h->scripts, "map_me = me; away()", "away"));
    frames(h, 1);
    CHECK(ScriptVM_RunString(h->scripts, "local e = world:spawn('side'); world:add(e, 'Script').path = 'side.lua'", "side"));
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "side_n = side.n; assert(side_n > 0)", "count"));
    for (int i = 0; i < 6; i++) {                                  // each goes on from where it was, the other rests
        CHECK(ScriptVM_RunString(h->scripts, i % 2 ? "was = map_me.updates; Level.resume('side', { park = 'map' })" : "was = side.n; Level.resume('map', { park = 'side' })", "swap"));
        frames(h, 2);
        CHECK(ScriptVM_RunString(h->scripts, i % 2 ? "assert(map_me.updates == was and world:alive(side.entity) and not world:alive(map_me.entity) and side.n > side_n); side_n = side.n"
                                                   : "assert(side.n == was and world:alive(map_me.entity) and not world:alive(side.entity) and #Level.parked() == 1)", "swapped"));
    }
    CHECK(ScriptVM_RunString(h->scripts, "assert(starts == 1 and side_starts == 1 and stops == nil and me == map_me)", "once"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);
    GameRuntime_Stop(h);
    World_Destroy(k.world);
    remove_tree(DIR);
}

TEST(parked_scripts_hear_of_a_reload_later) {
    Project pr = { 0 };
    Keeping k = keeping_start(&pr);
    GameHost *h = k.h;
    CHECK(ScriptVM_RunString(h->scripts, "me.n = 5; away()", "away"));
    frames(h, 2);
    put_text(DIR "/keeper.lua", "local M = {}\nfunction M.reload(self) reloads = (reloads or 0) + 1; self.alive = world:alive(self.entity) end\n"
                                "function M.update(self) self.new = self.n end\nreturn M\n");
    CHECK(ScriptVM_ReloadFile(h->scripts, "keeper.lua"));
    CHECK(ScriptVM_RunString(h->scripts, "assert(reloads == nil); Level.resume('map')", "back"));
    frames(h, 2);
    CHECK(ScriptVM_RunString(h->scripts, "assert(reloads == 1 and me.alive and me.new == 5 and starts == 1)", "reloaded"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);
    GameRuntime_Stop(h);
    World_Destroy(k.world);
    remove_tree(DIR);
}

TEST(game_save_and_load_restores_everything) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_content_files();
    put_level(DIR "/cellar.scene", "cellar", true);
    put_level(DIR "/hall.scene", "hall", false);
    World *world;
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    GameHost *h = core_start(&world, &pr);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  Content.load('monsters.lua'); Clock.set_mode('turn')\n"
        "  Level.load('cellar.scene'); return 0 end"), 0, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  local p = Content.spawn('monster', 'player', vector3(4, 0, 5))\n"
        "  Stats.change(p, 'hp', -20); Stats.add_modifier(p, 'hp', 'flat', 0, { source = 'ring' })\n"
        "  Content.data(p).gold = 12\n"
        "  Save.register('quests', { save = function() return { done = { 'rats' } } end, load = function(t) quests = t end })\n"
        "  Clock.advance(40); Random.seed(5); Random.int(1, 100); next_roll = Random.state()\n"
        "  local ok = Save.game('slot1', { title = 'Cellar' })\n"
        "  local g = Content.find('monster', 'goblin'); Stats.change(g, 'hp', -30)\n"           /* everything changes after the save */
        "  Stats.change(p, 'hp', -10); Content.data(p).gold = 0; world:set_position(p, vector3(0, 0, 0))\n"
        "  Clock.advance(100); Random.int(1, 100); Random.int(1, 100)\n"
        "  local info = Save.info('slot1')\n"
        "  if not ok or info.meta.title ~= 'Cellar' or info.level ~= 'cellar.scene' then return -1 end\n"
        "  return 1 end"), 1, 0);
    CHECK_NEAR(run_num(h, "function q() return Save.load_game('slot1') and 1 or 0 end"), 1, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  local p = Content.find('monster', 'player'); local g = Content.find('monster', 'goblin')\n"
        "  if not p or not g then return -1 end\n"
        "  if Stats.get(p, 'hp') ~= 30 or Content.data(p).gold ~= 12 then return -2 end\n"
        "  if world:position(p).x ~= 4 or world:position(p).z ~= 5 then return -3 end\n"
        "  if Stats.get(g, 'hp') ~= 30 then return -4 end\n"
        "  if #Stats.modifiers(p, 'hp') ~= 1 then return -5 end\n"
        "  if Clock.now() ~= 40 then return -6 end\n"
        "  local s = Random.state(); if s[1] ~= next_roll[1] then return -7 end\n"
        "  if not quests or quests.done[1] ~= 'rats' then return -8 end\n"
        "  if #Content.entities('monster') ~= 2 then return -9 end\n"
        "  if Save.info('nope') ~= nil or Save.load_game('nope') ~= false then return -10 end\n"
        "  return 1 end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
    remove_tree(DIR);
}

static void define_tiles(GameHost *h) {
    CHECK(ScriptVM_RunString(h->scripts,
        "Content.define('tile', 'floor', { name = 'Floor' })\n"
        "Content.define('tile', 'wall', { name = 'Wall', solid = true })\n"
        "Content.define('tile', 'rubble', { name = 'Rubble', cost = 3 })\n"
        "Content.define('tile', 'window', { name = 'Window', solid = true, opaque = false })\n"
        "Content.define('monster', 'rat', { name = 'Rat', stats = { hp = 4 } })\n", "tiles"));
}

TEST(grid_tiles_cells_and_queries) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    define_tiles(h);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  Grid.setup{ cell = 4 }\n"
        "  Grid.fill(0, 0, 4, 3, 'floor'); Grid.box(-1, -1, 5, 4, 'wall')\n"
        "  if Grid.get(2, 2) ~= 'floor' or Grid.get(-1, -1) ~= 'wall' or Grid.get(9, 9) ~= nil then return 0 end\n"
        "  local p = world:position(Grid.entity(3, 2))\n"
        "  if p.x ~= 12 or p.z ~= 8 then return -1 end\n"                                   /* cell size 4 */
        "  local cx, cy = Grid.to_cell(vector3(11.5, 0, 8.4)); if cx ~= 3 or cy ~= 2 then return -2 end\n"
        "  if not Grid.walkable(1, 1) or Grid.walkable(-1, 0) or Grid.walkable(50, 50) then return -3 end\n"
        "  Grid.set(2, 2, 'rubble'); if Grid.get(2, 2) ~= 'rubble' or Grid.cost(2, 2) ~= 3 or Grid.cost(1, 1) ~= 1 then return -4 end\n"
        "  if Grid.cost(-1, -1) ~= nil then return -5 end\n"
        "  if #Grid.neighbors(1, 1) ~= 4 or #Grid.neighbors(0, 0, true, true) ~= 3 then return -6 end\n"   /* corner: 2 ortho + 1 diagonal floor */
        "  if not Grid.line_of_sight(0, 0, 4, 3) then return -7 end\n"
        "  Grid.set(2, 1, 'wall'); if Grid.line_of_sight(0, 1, 4, 1) then return -8 end\n"              /* a wall blocks sight */
        "  Grid.set(2, 1, 'window'); if not Grid.line_of_sight(0, 1, 4, 1) then return -9 end\n"        /* a window does not */
        "  Grid.set(1, 0, 'floor', { rot = 1 })\n"
        "  local r = world:get(Grid.entity(1, 0), 'Transform').rotation; if math.abs(r.y - math.sin(math.pi / 4)) > 1e-4 then return -10 end\n"
        "  local x1, y1, x2, y2 = Grid.bounds(); if x1 ~= -1 or y2 ~= 4 or x2 ~= 5 then return -11 end\n"
        "  local n = #Grid.cells(); Grid.clear(1, 1); if #Grid.cells() ~= n - 1 or Grid.get(1, 1) ~= nil then return -12 end\n"
        "  world:destroy(Grid.entity(0, 0)); if Grid.get(0, 0) ~= nil then return -13 end\n"  /* destroyed from outside */
        "  Grid.clear_all(); if #Grid.cells() ~= 0 then return -14 end\n"
        "  return 1 end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(grid_text_maps_and_generated_dungeons) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_text(DIR "/cellar.map", "\n#####\n#@.r#\n#####\n");
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    World *world;
    GameHost *h = core_start(&world, &pr);
    define_tiles(h);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  local m = Grid.load_map('cellar.map', { ['#'] = 'wall', ['.'] = 'floor', ['@'] = { tile = 'floor', mark = 'start' },\n"
        "                                          r = { tile = 'floor', spawn = { 'monster', 'rat' } } })\n"
        "  if m.w ~= 5 or m.h ~= 3 or m.marks.start[1].x ~= 1 or m.marks.start[1].y ~= 1 then return 0 end\n"
        "  if #m.spawned ~= 1 or Stats.get(m.spawned[1], 'hp') ~= 4 then return -1 end\n"
        "  local p = world:position(m.spawned[1]); if p.x ~= 6 or p.z ~= 2 then return -2 end\n"      /* cell 3,1 at 2 m */
        "  if Grid.get(3, 1) ~= 'floor' or Grid.get(0, 0) ~= 'wall' then return -3 end\n"
        "  Grid.clear_all()\n"
        "  local a = Grid.generate{ seed = 9, rooms = 6 }; local b = Grid.generate{ seed = 9, rooms = 6 }\n"
        "  for y = 0, a.h - 1 do for x = 0, a.w - 1 do if a.floor[y][x] ~= b.floor[y][x] then return -4 end end end\n"   /* same seed, same dungeon */
        "  if #a.rooms < 3 or not a.start or not a.exit then return -5 end\n"
        "  Grid.build(a, { floor = 'floor', wall = 'wall' })\n"
        "  local seen, stack, count = {}, { { a.start.x, a.start.y } }, 0\n"                       /* flood fill from the start */
        "  while #stack > 0 do\n"
        "    local c = table.remove(stack); local k = c[1] * 1000 + c[2]\n"
        "    if not seen[k] and Grid.walkable(c[1], c[2]) then\n"
        "      seen[k] = true; count = count + 1\n"
        "      for _, n in ipairs(Grid.neighbors(c[1], c[2], false, true)) do stack[#stack + 1] = { n.x, n.y } end\n"
        "    end\n"
        "  end\n"
        "  local floors = 0; for y = 0, a.h - 1 do for x = 0, a.w - 1 do if a.floor[y][x] then floors = floors + 1 end end end\n"
        "  if count ~= floors then return -6 end\n"                                               /* every floor cell reachable */
        "  if not seen[a.exit.x * 1000 + a.exit.y] then return -7 end\n"
        "  return 1 end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
    remove_tree(DIR);
}

// Hand-made pieces: loaded from a .piece file, turned and stamped, and joined by the generator
TEST(pieces_stamp_turn_and_generate) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_text(DIR "/vault.piece",
        "{ \"rows\": [ \"#####\", \"#@..#\", \"##.##\" ],\n"
        "  \"legend\": { \"#\": { \"tile\": \"wall\", \"solid\": true }, \".\": \"floor\", \"@\": { \"tile\": \"floor\", \"mark\": \"chest\" } },\n"
        "  \"tags\": [\"vault\"], \"max\": 1 }\n");
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    World *world;
    GameHost *h = core_start(&world, &pr);
    define_tiles(h);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  if Pieces.load('vault.piece') ~= 'vault' then return 0 end\n"
        "  local v = Pieces.get('vault')\n"
        "  if v.w ~= 5 or v.h ~= 3 or #v.connectors ~= 1 or v.connectors[1].side ~= 'S' then return -1 end\n"   /* only the door is on the edge */
        "  local r = Grid.stamp('vault', 10, 10)\n"
        "  if r.w ~= 5 or r.h ~= 3 or Grid.get(11, 11) ~= 'floor' or Grid.get(10, 10) ~= 'wall' then return -2 end\n"
        "  if r.marks.chest[1].x ~= 11 or r.marks.chest[1].y ~= 11 then return -3 end\n"
        "  if r.connectors[1].x ~= 12 or r.connectors[1].y ~= 12 or r.connectors[1].side ~= 'S' then return -4 end\n"
        "  Grid.clear_all()\n"
        "  local t = Grid.stamp('vault', 0, 0, 1)\n"                  /* a quarter turn: 3 wide, 5 tall, the door faces E */
        "  if t.w ~= 3 or t.h ~= 5 or t.connectors[1].side ~= 'E' then return -5 end\n"
        "  local c = t.connectors[1]; if Grid.get(c.x, c.y) ~= 'floor' or c.x ~= 2 then return -6 end\n"
        "  for rot = 0, 3 do\n"                                        /* four turns come home */
        "    local tr = Pieces.turned(v, rot); local back = Pieces.turned({ w = tr.w, h = tr.h, cells = tr.cells, connectors = tr.connectors }, 4 - rot)\n"
        "    if back.w ~= 5 or back.h ~= 3 then return -7 end\n"
        "  end\n"
        "  return 1 end"), 1, 0);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  Grid.clear_all()\n"
        "  Pieces.define('hall', { rows = { '#.#', '...', '#.#' }, legend = { ['#'] = { tile = 'wall', solid = true }, ['.'] = 'floor' }, tags = { 'room' } })\n"
        "  Pieces.define('room', { rows = { '#####', '.....', '.....', '.....', '#####' }, legend = { ['#'] = { tile = 'wall', solid = true }, ['.'] = 'floor' }, tags = { 'room' } })\n"
        "  local a = Grid.generate{ seed = 5, w = 60, h = 40, pieces = { 'hall', 'room', 'vault' }, count = 8, required = { 'vault' } }\n"
        "  local b = Grid.generate{ seed = 5, w = 60, h = 40, pieces = { 'hall', 'room', 'vault' }, count = 8, required = { 'vault' } }\n"
        "  if #a.pieces ~= #b.pieces then return -1 end\n"
        "  for i, p in ipairs(a.pieces) do if p.x ~= b.pieces[i].x or p.y ~= b.pieces[i].y or p.rot ~= b.pieces[i].rot then return -2 end end\n"
        "  if #a.pieces < 5 then return -3 end\n"
        "  local vaults = 0; for _, p in ipairs(a.pieces) do if p.piece == 'vault' then vaults = vaults + 1 end end\n"
        "  if vaults ~= 1 then return -4 end\n"                       /* required once, and max = 1 */
        "  if not a.marks.chest then return -5 end\n"
        "  for i = 1, #a.pieces do for j = i + 1, #a.pieces do\n"      /* no two pieces overlap */
        "    local p, o = a.pieces[i], a.pieces[j]\n"
        "    if p.x < o.x + o.w and o.x < p.x + p.w and p.y < o.y + o.h and o.y < p.y + p.h then return -6 end\n"
        "  end end\n"
        "  Grid.build(a, { floor = 'floor', wall = 'wall' })\n"
        "  local seen, stack, count = {}, { { a.start.x, a.start.y } }, 0\n"
        "  while #stack > 0 do\n"
        "    local c = table.remove(stack); local k = c[1] * 1000 + c[2]\n"
        "    if not seen[k] and Grid.walkable(c[1], c[2]) then\n"
        "      seen[k] = true; count = count + 1\n"
        "      for _, n in ipairs(Grid.neighbors(c[1], c[2], false, true)) do stack[#stack + 1] = { n.x, n.y } end\n"
        "    end\n"
        "  end\n"
        "  local floors = 0; for y = 0, a.h - 1 do for x = 0, a.w - 1 do if a.floor[y][x] then floors = floors + 1 end end end\n"
        "  if count ~= floors then return -7 end\n"                   /* everything the generator made is reachable */
        "  return 1 end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(audio_from_lua) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  if Audio.BusVolume('music') ~= 1 then return 0 end\n"
        "  Audio.SetBusVolume('music', 0.3); if math.abs(Audio.BusVolume('music') - 0.3) > 1e-6 then return -1 end\n"
        "  Audio.SetBusMuted('sfx', true); if not Audio.BusMuted('sfx') then return -2 end\n"
        "  Audio.SetBusMuted('sfx', false); Audio.SetBusVolume('music', 1)\n"
        "  if Audio.Play('nothing.wav', 'sfx', 1) ~= 0 then return -3 end\n"
        "  if Audio.IsPlaying(0) or Audio.VoiceCount() ~= 0 or Audio.MusicPlaying() then return -4 end\n"
        "  return 1 end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(a_timeline_tells_its_script_and_a_script_starts_it) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_text(DIR "/show.timeline",
        "{ \"length\": 1, \"tracks\": [ { \"kind\": \"event\", \"keys\": [ { \"t\": 0.5, \"text\": \"half\" } ] },\n"
        "  { \"kind\": \"property\", \"target\": \"Door\", \"component\": \"Transform\", \"field\": \"position\", \"width\": 3,\n"
        "    \"keys\": [ { \"t\": 0, \"v\": [0, 0, 0] }, { \"t\": 1, \"v\": [0, 10, 0] } ] } ] }\n");
    put_text(DIR "/show.lua",
        "local Show = {}\n"
        "function Show.start(self) heard = {}; ended = 0 end\n"
        "function Show.on_timeline_event(self, name) heard[#heard + 1] = name end\n"
        "function Show.on_timeline_end(self) ended = ended + 1 end\n"
        "return Show\n");
    World *world = World_Create();
    SceneIds ids = Scene_Register(world);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    Entity door = Scene_Create(world, "Door", ENTITY_NULL);
    Entity show = Scene_Create(world, "Show", ENTITY_NULL);
    CScript *s = World_AddRaw(world, show, Script_Register(world));
    strcpy(s->path, "show.lua");
    s->enabled = true;
    CTimeline *t = World_AddRaw(world, show, World_FindComponent(world, "Timeline"));
    Reflect_SetDefaults(&CTimelineType, t);
    strcpy(t->asset, "show.timeline");
    t->playing = false;                                  // a script starts it
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = world };
    GameRuntime_Start(&h, NULL);
    frames(&h, 30);
    CHECK_NEAR(((CTransform *)World_GetRaw(world, door, ids.transform))->position.y, 0, 1e-6);
    CHECK_NEAR(run_num(&h, "function q() return #heard end"), 0, 0);
    CHECK(Timeline_Play(world, show, true));
    frames(&h, 90);
    CHECK_NEAR(((CTransform *)World_GetRaw(world, door, ids.transform))->position.y, 10, 1e-4);
    CHECK_NEAR(run_num(&h, "function q() return #heard end"), 1, 0);
    CHECK_NEAR(run_num(&h, "function q() return ended end"), 1, 0);
    GameRuntime_Stop(&h);
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(generated_levels_are_remembered_and_saved) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    define_tiles(h);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  builds = 0\n"
        "  function build(name) builds = builds + 1; Grid.fill(0, 0, 2, 2, 'floor'); Content.spawn('monster', 'rat', Grid.to_world(1, 1)) end\n"
        "  Level.load('floor_1', { build = build }); return 0 end"), 0, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  if builds ~= 1 or Level.current() ~= 'floor_1' or #Grid.cells() ~= 9 then return -1 end\n"
        "  local rat = Content.find('monster', 'rat'); Stats.change(rat, 'hp', -3)\n"
        "  Level.load('floor_2', { build = function() Grid.fill(0, 0, 0, 0, 'wall') end }); return 1 end"), 1, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h, "function q() return #Grid.cells() == 1 and Grid.get(0, 0) == 'wall' and 1 or 0 end"), 1, 0);
    CHECK_NEAR(run_num(h, "function q() Level.load('floor_1', { build = build }); return 0 end"), 0, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h,                                                            /* back: not built again, tiles and rat as left */
        "function q()\n"
        "  if builds ~= 1 or #Grid.cells() ~= 9 or Grid.get(2, 2) ~= 'floor' then return -1 end\n"
        "  if Stats.get(Content.find('monster', 'rat'), 'hp') ~= 1 then return -2 end\n"
        "  Save.game('g'); Grid.clear(2, 2); Level.load('floor_2', { build = build }); return 1 end"), 1, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h, "function q() return Save.load_game('g') and 1 or 0 end"), 1, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h,                                                            /* a saved generated level comes back whole */
        "function q()\n"
        "  if Level.current() ~= 'floor_1' or #Grid.cells() ~= 9 or Grid.get(2, 2) ~= 'floor' then return -1 end\n"
        "  if Stats.get(Content.find('monster', 'rat'), 'hp') ~= 1 then return -2 end\n"
        "  if not Grid.walkable(1, 1) then return -3 end\n"
        "  return 1 end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

static void click(GameHost *h, Entity entity) {          // a press on a UI element, handled once
    Gui_Update(h->world, h->width, h->height, 0);   // starts a fresh event list
    Gui_Emit(GUI_EVENT_PRESSED, entity, 0);
    Gui_DispatchLua(h->scripts);
}

static void define_items(GameHost *h) {
    CHECK(ScriptVM_RunString(h->scripts,
        "Content.define('item', 'potion', { name = 'Potion', stack = 5, value = 20, description = 'Heals', icon = 'potion.png' })\n"
        "Content.define('item', 'sword', { name = 'Sword', value = 100 })\n"
        "Content.define('item', 'relic', { name = 'Relic', sellable = false, value = 9 })\n", "items"));
}

TEST(inventory_stacks_transfers_and_saves) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    define_items(h);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  local inv = Inventory.new(3)\n"
        "  if inv:add('potion', 7) ~= 0 or inv:count('potion') ~= 7 or inv:get(1).n ~= 5 or inv:get(2).n ~= 2 then return 0 end\n"
        "  if inv:add('sword', 1) ~= 0 or inv:free() ~= 0 then return -1 end\n"
        "  if inv:add('sword', 1) ~= 1 then return -2 end\n"                          /* full: one did not fit */
        "  if inv:room_for('potion', 3) ~= true or inv:room_for('potion', 4) then return -3 end\n"
        "  if inv:remove('potion', 6) ~= 6 or inv:count('potion') ~= 1 then return -4 end\n"
        "  local other = Inventory.new(2)\n"
        "  if not Inventory.transfer(inv, 3, other, 2) or inv:get(3) or other:get(2).item ~= 'sword' then return -5 end\n"
        "  other:add('potion', 1)\n"                                                   /* other: potion, sword */
        "  if not Inventory.transfer(other, 1, other, 2) then return -6 end\n"         /* swap */
        "  if other:get(1).item ~= 'sword' or other:get(2).item ~= 'potion' then return -7 end\n"
        "  local t = other:to_table(); other.money = 5; local copy = Inventory.new(1); copy:load_table(t)\n"
        "  if copy.size ~= 2 or copy:count('sword') ~= 1 then return -8 end\n"
        "  local n = 0; Events.on('inventory.changed', function() n = n + 1 end); inv:add('potion', 1)\n"
        "  if n ~= 1 then return -9 end\n"
        "  local locked = Inventory.new(2, { accept = function(i, slot, item) return item ~= 'sword' end })\n"
        "  if locked:add('sword', 1) ~= 1 or locked:add('potion', 1) ~= 0 then return -10 end\n"
        "  return 1 end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(dialogue_runner_and_shop_rules) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    define_items(h);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  local log = {}\n"
        "  Dialogue.condition('rich', function(ctx) return ctx.gold >= 10 end)\n"
        "  Dialogue.action('give', function(ctx) ctx.gold = ctx.gold - 10; Dialogue.set_flag('paid', true) end)\n"
        "  Dialogue.define('inn', { start = 'a', nodes = {\n"
        "    a = { speaker = 'Host', text = 'Hello {ctx.name}, a room is 10g.', choices = {\n"
        "      { text = 'Pay', ['if'] = 'rich', ['do'] = 'give', ['goto'] = 'b' },\n"
        "      { text = 'Haggle', once = true, ['goto'] = 'a' },\n"
        "      { text = 'Leave' } } },\n"
        "    b = { text = 'Sleep well. Paid: {paid}', next = 'c' },\n"
        "    c = { text = 'Morning.' } } })\n"
        "  Events.on('dialogue.ended', function() log[#log + 1] = 'end' end)\n"
        "  local r = Dialogue.start('inn', { name = 'Ada', gold = 5 })\n"
        "  if r.text ~= 'Hello Ada, a room is 10g.' or #r.choices ~= 2 then return 0 end\n"   /* Pay hidden: too poor */
        "  r:choose(1)\n"                                                                      /* Haggle (once) -> back to a */
        "  if #r.choices ~= 1 or r.choices[1].text ~= 'Leave' then return -1 end\n"
        "  r:choose(1); if not r.done or log[1] ~= 'end' then return -2 end\n"
        "  local r2 = Dialogue.start('inn', { name = 'Bo', gold = 50 })\n"
        "  r2:choose(1)\n"                                                                      /* Pay */
        "  if r2.text ~= 'Sleep well. Paid: true' or r2.ctx.gold ~= 40 then return -3 end\n"
        "  r2:advance(); if r2.text ~= 'Morning.' or r2.done then return -4 end\n"
        "  r2:advance(); if not r2.done then return -5 end\n"
        "  local shop = Shop.new{ stock = { { item = 'potion', qty = 2 }, { item = 'sword', price = 80 } }, buy_rate = 1, sell_rate = 0.5 }\n"
        "  local inv = Inventory.new(2); inv.money = 45\n"
        "  if shop:price('potion') ~= 20 or shop:price('sword') ~= 80 or shop:price('nope') ~= nil then return -6 end\n"
        "  local ok, why = shop:buy(inv, 'sword'); if ok or why ~= 'no_money' then return -7 end\n"
        "  if not shop:buy(inv, 'potion', 2) or inv.money ~= 5 or inv:count('potion') ~= 2 then return -8 end\n"
        "  ok, why = shop:buy(inv, 'potion'); if ok or why ~= 'out_of_stock' then return -9 end\n"
        "  if shop:sell_price('potion') ~= 10 or shop:sell_price('relic') ~= nil then return -10 end\n"
        "  if not shop:sell(inv, 1, 1) or inv.money ~= 15 or inv:count('potion') ~= 1 or shop:entry('potion').qty ~= 1 then return -11 end\n"
        "  inv:add('relic', 1); ok, why = shop:sell(inv, 2); if ok or why ~= 'not_wanted' then return -12 end\n"
        "  local sv = Shop.new{ stock = { { item = 'potion', qty = 9 } } }; sv:load_table(shop:to_table())\n"
        "  if sv:entry('potion').qty ~= 1 then return -13 end\n"
        "  return 1 end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(widgets_inventory_dialogue_and_shop_screens) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    define_items(h);
    h->width = 1280; h->height = 720;
    CHECK(ScriptVM_RunString(h->scripts,
        "canvas = UI.create('Canvas', 'HUD')\n"
        "inv = Inventory.new(4); inv:add('potion', 2); inv:add('sword', 1); inv.money = 50\n"
        "tip = Widgets.tooltip(canvas)\n"
        "grid = Widgets.item_grid(canvas, inv, { columns = 2, tooltip = tip })\n"
        "box = Widgets.dialogue_box(canvas, { speed = 0 })\n"
        "Dialogue.define('t', { start = 'a', nodes = { a = { speaker = 'Sam', text = 'Hi', choices = { { text = 'Bye' } } } } })\n"
        "shop = Shop.new{ stock = { { item = 'potion', qty = 3 } } }\n"
        "screen = Widgets.shop_screen(canvas, shop, inv, tip)\n", "setup"));
    frames(h, 2);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  if UI.text(grid.counts[1]) ~= 'x2' or UI.text(grid.buttons[1]) ~= '' or world:get(grid.icons[1], 'Image').path ~= 'potion.png' or not UI.visible(grid.icons[1]) or UI.visible(grid.icons[3]) or UI.text(grid.buttons[3]) ~= '' then return 0 end\n"
        "  return 1 end"), 1, 0);
    // click slot 1 then slot 4: the stack moves, and the labels follow
    Entity b1 = 0, b4 = 0;
    CHECK(ScriptVM_RunString(h->scripts, "b1, b4 = grid.buttons[1], grid.buttons[4]", "b"));
    b1 = (Entity)run_num(h, "function q() return b1 end");
    b4 = (Entity)run_num(h, "function q() return b4 end");
    click(h, b1);
    click(h, b4);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  if inv:get(1) or inv:get(4).item ~= 'potion' then return 0 end\n"
        "  if UI.text(grid.counts[4]) ~= 'x2' or UI.text(grid.counts[1]) ~= '' or UI.text(b1) ~= '' then return -1 end\n"
        "  return 1 end"), 1, 0);
    // dialogue box: shows the node, its choice button ends it
    CHECK(ScriptVM_RunString(h->scripts, "box:show(Dialogue.start('t')); cb = box.choices[1]", "d"));
    CHECK_NEAR(run_num(h, "function q() if not UI.visible(box.root) or UI.text(box.speaker) ~= 'Sam' or not UI.visible(cb) then return 0 end return 1 end"), 1, 0);
    Entity cb = (Entity)run_num(h, "function q() return cb end");
    click(h, cb);
    CHECK_NEAR(run_num(h, "function q() if UI.visible(box.root) then return 0 end return 1 end"), 1, 0);
    // shop screen: buying a potion costs its value, selling a stack slot pays half
    CHECK(ScriptVM_RunString(h->scripts, "sb, sg = screen.buttons[1], screen.grid.buttons[4]", "s"));
    Entity sb = (Entity)run_num(h, "function q() return sb end");
    Entity sg = (Entity)run_num(h, "function q() return sg end");
    click(h, sb);
    CHECK_NEAR(run_num(h, "function q() return inv.money end"), 30, 1e-9);
    click(h, sg);
    CHECK_NEAR(run_num(h, "function q() return inv.money end"), 40, 1e-9);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(widgets_typewriter_scroll_and_tooltip) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    define_items(h);
    h->width = 1280; h->height = 720;
    CHECK(ScriptVM_RunString(h->scripts,
        "canvas = UI.create('Canvas', 'HUD')\n"
        "box = Widgets.dialogue_box(canvas, { speed = 60 })\n"
        "Dialogue.define('t', { start = 'a', nodes = { a = { speaker = 'Sam', text = 'Hello there', choices = { { text = 'Bye' } } } } })\n"
        "box:show(Dialogue.start('t'))\n"
        "list = Widgets.scroll_list(canvas, 10, 10, 200, 90, 30)\n"
        "for i = 1, 6 do list:add('Row ' .. i, function() picked = i end) end\n"
        "tip = Widgets.tooltip(canvas); tip.show('Hi')\n"
        "inv = Inventory.new(2); inv:add('sword', 1)\n"
        "grid = Widgets.item_grid(canvas, inv, { tooltip = tip })\n", "setup"));
    CHECK_NEAR(run_num(h, "function q() if UI.text(box.text) ~= '' or UI.visible(box.choices[1]) then return 0 end return 1 end"), 1, 0);
    frames(h, 3);                                          // 60 chars a second: 3 frames = 3 characters
    CHECK_NEAR(run_num(h, "function q() local t = UI.text(box.text); if #t < 2 or #t > 4 or UI.visible(box.choices[1]) then return -#t end return 1 end"), 1, 0);
    Entity text = (Entity)run_num(h, "function q() return box.text end");
    click(h, text);                                        // a click completes the line, and the choices appear
    CHECK_NEAR(run_num(h, "function q() if UI.text(box.text) ~= 'Hello there' or not UI.visible(box.choices[1]) then return 0 end return 1 end"), 1, 0);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  if #list.rows ~= 6 then return 0 end\n"
        "  list:scroll_to(5); frames_done = true\n"
        "  local c = world:get(list.content, 'Control')\n"
        "  if c.offset_top ~= -90 then return -1 end\n"               /* 6 rows of 30 in 90: the most it can scroll is 90 */
        "  list:scroll_to(2); if world:get(list.content, 'Control').offset_top ~= -30 then return -2 end\n"
        "  list:clear(); if #list.rows ~= 0 or world:get(list.content, 'Control').offset_top ~= 0 then return -3 end\n"
        "  return 1 end"), 1, 0);
    frames(h, 2);                                          // the frame event runs without a mouse
    CHECK_NEAR(run_num(h, "function q() tip.hide(); if UI.visible(tip.panel) then return 0 end return 1 end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(path_finding_and_reachable_cells) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    define_tiles(h);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  Grid.setup{ cell = 1 }\n"
        "  Grid.fill(0, 0, 5, 4, 'floor')\n"
        "  for y = 0, 3 do Grid.set(3, y, 'wall') end\n"                       /* a wall with a gap at y = 4 */
        "  local p, cost = Path.find(0, 0, 5, 0)\n"
        "  if not p or #p ~= 13 or cost ~= 13 or p[#p].x ~= 5 or p[#p].y ~= 0 then return 0 end\n"   /* round the wall: 4 down, 5 across, 4 up */
        "  local p2 = Path.find(0, 0, 5, 0, { diagonals = true })\n"
        "  if not p2 or #p2 >= #p then return -1 end\n"
        "  if Path.find(0, 0, 3, 1) ~= nil then return -2 end\n"               /* the goal is a wall */
        "  local pa = Path.find(0, 0, 3, 1, { adjacent = true }); if not pa or pa[#pa].x ~= 2 then return -3 end\n"
        "  Grid.set(3, 4, 'wall'); if Path.find(0, 0, 5, 0) ~= nil then return -4 end\n"   /* sealed off */
        "  Grid.set(3, 4, 'floor')\n"
        "  Grid.set(1, 0, 'rubble'); Grid.set(1, 1, 'rubble')\n"               /* cost 3: the path avoids them */
        "  local p3, c3 = Path.find(0, 0, 2, 0); if c3 ~= 4 or p3[1].y ~= 0 and p3[1].x ~= 0 then return -5 end\n"
        "  local blocked = Path.find(0, 0, 0, 2, { blocked = function(x, y) return x == 0 and y == 1 end })\n"
        "  if not blocked or #blocked ~= 4 then return -6 end\n"               /* round the blocked cell */
        "  local cells = Path.reachable(0, 0, 2); if #cells ~= 3 or cells[1].cost ~= 0 or cells[3].cost ~= 2 then return -7 end\n"   /* (0,0) (1,0 costs 3: out) (0,1) (0,2) (1,2?) ... */
        "  return 1 end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(ai_hunter_chases_and_attacks_in_turns_and_real_time) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    define_tiles(h);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  Grid.setup{ cell = 1 }\n"
        "  Grid.fill(0, 0, 10, 2, 'floor')\n"
        "  Clock.set_mode('turn')\n"
        "  local hero = Content.spawn('monster', 'rat', Grid.to_world(9, 1))\n"
        "  local rat = Content.spawn('monster', 'rat', Grid.to_world(1, 1))\n"
        "  local brain = AI.attach(rat, 'hunter', { target = hero, sight = 12, wander = false })\n"
        "  local attacks = 0; Events.on('ai.attack', function(who, target) if who == rat and target == hero then attacks = attacks + 1 end end)\n"
        "  AI.take_turns(); if brain.state ~= 'chase' then return 0 end\n"
        "  for i = 1, 7 do AI.take_turns() end\n"                               /* 8 cells apart: seven steps to be next to it */
        "  local x = Grid.to_cell(world:position(rat)); if x ~= 8 then return -x end\n"
        "  AI.take_turns(); if brain.state ~= 'attack' then return -20 end\n"
        "  AI.take_turns(); if attacks ~= 1 then return -21 end\n"
        "  Content.forget(); return 1 end"), 1, 0);
    // real time: the brain thinks every 0.25 s and walks 2 cells a second
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  Clock.set_mode('realtime')\n"
        "  for _, e in ipairs(AI.order) do AI.detach(e) end\n"
        "  local hero = Content.spawn('monster', 'rat', Grid.to_world(7, 1))\n"
        "  local rat = Content.spawn('monster', 'rat', Grid.to_world(1, 1))\n"
        "  rt = AI.attach(rat, 'hunter', { target = hero, sight = 12, wander = false, speed = 4 })\n"
        "  rat_e = rat; return 1 end"), 1, 0);
    frames(h, 130);                                    /* ~2.2 s: 4 cells a second covers the 5 steps needed */
    CHECK_NEAR(run_num(h, "function q() local x = Grid.to_cell(world:position(rat_e)); if x ~= 6 then return -x end if rt.state ~= 'attack' then return -30 end return 1 end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(ai_patrol_flee_and_ranged_behaviours) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    define_tiles(h);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  Grid.setup{ cell = 1 }\n"
        "  Grid.fill(0, 0, 12, 4, 'floor')\n"
        "  Clock.set_mode('turn')\n"
        "  local hero = Content.spawn('monster', 'rat', Grid.to_world(12, 4))\n"
        "  -- patrol: two stops, waits one think at each\n"
        "  local g = Content.spawn('monster', 'rat', Grid.to_world(0, 0))\n"
        "  local pb = AI.attach(g, 'patrol', { route = { {x = 0, y = 0}, {x = 3, y = 0} }, pause = 1 })\n"
        "  local seen = {}\n"
        "  for i = 1, 12 do AI.take_turns(); local x = Grid.to_cell(world:position(g)); seen[#seen + 1] = x end\n"
        "  local top = 0; for _, x in ipairs(seen) do top = math.max(top, x) end\n"
        "  if top ~= 3 then return -top - 1 end\n"                              /* it reached the far stop */
        "  if seen[#seen] == nil then return -50 end\n"
        "  AI.detach(g); world:destroy(g)\n"
        "  -- flee: from the hero at (12,4) a rat at (9,2) ends up farther away\n"
        "  local r = Content.spawn('monster', 'rat', Grid.to_world(10, 3))\n"
        "  local fb = AI.attach(r, 'flee', { target = hero, fear = 8 })\n"
        "  local x0, y0 = fb:cell(); local d0 = math.max(math.abs(x0 - 12), math.abs(y0 - 4))\n"
        "  for i = 1, 4 do AI.take_turns() end\n"
        "  local x1, y1 = fb:cell(); local d1 = math.max(math.abs(x1 - 12), math.abs(y1 - 4))\n"
        "  if fb.state ~= 'run' or d1 <= d0 then return -60 end\n"
        "  AI.detach(r); world:destroy(r)\n"
        "  -- ranged: an archer far away comes into range and shoots\n"
        "  local a = Content.spawn('monster', 'rat', Grid.to_world(0, 4))\n"
        "  local ab = AI.attach(a, 'ranged', { target = hero, range = 6, min_range = 2, sight = 14, flee_steps = 8 })\n"
        "  local shots = 0; Events.on('ai.shoot', function(who) if who == a then shots = shots + 1 end end)\n"
        "  for i = 1, 8 do AI.take_turns() end\n"
        "  local ax, ay = ab:cell(); local dist = math.max(math.abs(ax - 12), math.abs(ay - 4))\n"
        "  if shots < 1 or dist > 6 or dist < 2 then return -70 - shots end\n"
        "  return 1 end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(levels_can_have_their_own_terrain) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    Terrain *ta = Terrain_Create(8, 1.0f);
    Terrain *tb = Terrain_Create(8, 1.0f);
    for (int z = 0; z <= 8; z++)
        for (int x = 0; x <= 8; x++) Terrain_SetSample(tb, x, z, 5.0f);          // level b: a plateau
    CHECK(Terrain_Save(ta, DIR "/a.terrain"));
    CHECK(Terrain_Save(tb, DIR "/b.terrain"));
    Terrain_Free(ta); Terrain_Free(tb);
    const char *names[2] = { "a", "b" };
    for (int i = 0; i < 2; i++) {
        World *s = World_Create(); Scene_Register(s);
        Entity entity = Scene_Create(s, "ground", ENTITY_NULL);
        CTerrain *t = World_AddRaw(s, entity, World_FindComponent(s, "Terrain"));
        snprintf(t->path, sizeof t->path, "%s.terrain", names[i]);
        char path[128]; snprintf(path, sizeof path, DIR "/%s.scene", names[i]);
        CHECK(Scene_Save(s, path));
        World_Destroy(s);
    }
    World *world = World_Create();
    Scene_Register(world);
    Physics_Register(world);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = world };
    GameRuntime_Start(&h, NULL);
    CHECK(h.terrain == NULL);
    run_num(&h, "function q() Level.load('a.scene') return 0 end");
    frames(&h, 1);
    CHECK(h.terrain != NULL);
    CHECK_NEAR(Terrain_HeightAt(h.terrain, 4, 4), 0, 1e-4);
    run_num(&h, "function q() Level.load('b.scene') return 0 end");
    frames(&h, 1);
    CHECK(h.terrain != NULL);
    CHECK_NEAR(Terrain_HeightAt(h.terrain, 4, 4), 5, 1e-3);
    CHECK(Physics_Terrain(h.physics) == h.terrain);                              // collisions follow it
    run_num(&h, "function q() Level.load('dungeon', { build = function() end }) return 0 end");
    frames(&h, 1);
    CHECK(h.terrain == NULL);                                                    // a level made by code has no ground
    CHECK(Physics_Terrain(h.physics) == NULL);
    run_num(&h, "function q() Level.load('b.scene') return 0 end");
    frames(&h, 1);
    CHECK(h.terrain != NULL);
    GameRuntime_Stop(&h);
    Terrain_Free(h.terrain);
    World_Destroy(world);
    remove_tree(DIR);
}

// Bugs found by the feature test (bug pass, 2026-12-17)
TEST(bug_pass_regressions) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_content_files();
    put_level(DIR "/cellar.scene", "cellar", true);
    World *world;
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    GameHost *h = core_start(&world, &pr);
    CHECK_NEAR(run_num(h,                                                        /* more than 256 handlers of one event */
        "function q()\n"
        "  local n = 0\n"
        "  for i = 1, 300 do Events.on('many', function() n = n + 1 end) end\n"
        "  if Events.emit('many') ~= 300 then return 0 end\n"
        "  return n end"), 300, 0);
    CHECK_NEAR(run_num(h,                                                        /* a game saved and loaded in the start scene */
        "function q()\n"
        "  Content.load('monsters.lua')\n"
        "  local g = Content.spawn('monster', 'goblin'); Stats.change(g, 'hp', -5)\n"
        "  if not Save.game('bp_start') then return 0 end\n"
        "  world:destroy(g); Content.spawn('monster', 'player')\n"
        "  if not Save.load_game('bp_start') then return -1 end\n"
        "  if #Content.entities('monster') ~= 1 then return -2 end\n"            /* no duplicates, the later player gone */
        "  local g2 = Content.find('monster', 'goblin'); if not g2 or Stats.get(g2, 'hp') ~= 25 then return -3 end\n"
        "  return 1 end"), 1, 0);
    CHECK_NEAR(run_num(h,                                                        /* kept content entities do not come twice */
        "function q()\n"
        "  hero = Content.spawn('monster', 'player')\n"
        "  Level.load('cellar.scene', { keep = { hero } }) return 0 end"), 0, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  if not Save.game('bp_cellar') then return 0 end\n"
        "  Save.load_game('bp_cellar', { keep = { hero } }) return 1 end"), 1, 0);
    frames(h, 1);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  if #Content.entities('monster', 'player') ~= 1 then return -1 end\n"
        "  if #Content.entities('monster', 'goblin') ~= 1 then return -2 end\n"
        "  Save.delete('bp_start'); Save.delete('bp_cellar')\n"
        "  return 1 end"), 1, 0);
    CHECK_NEAR(run_num(h,                                                        /* one-line map text is text, not a file */
        "function q()\n"
        "  Content.define('tile', 'floor', { name = 'Floor' })\n"
        "  local ok, r = pcall(Grid.load_map, '..', { ['.'] = 'floor' })\n"
        "  if not ok or r.w ~= 2 or Grid.get(1, 0) ~= 'floor' then return 0 end\n"
        "  Grid.clear_all() return 1 end"), 1, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(animation_from_lua) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    World *world = World_Create();
    Scene_Register(world);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    Entity hero = Scene_Create(world, "hero", ENTITY_NULL);
    CAnimator *a = World_AddRaw(world, hero, World_FindComponent(world, "Animator"));
    Reflect_SetDefaults(&CAnimatorType, a);
    strcpy(a->clip, "idle");
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = world };
    GameRuntime_Start(&h, NULL);
    char code[256];
    snprintf(code, sizeof code, "function q()\n  local e = %u\n  if not Animator.Play(e, 'walk', 0.5) then return -1 end\n"
                                "  if Animator.Clip(e) ~= 'walk' then return -2 end\n"
                                "  if not Animator.Fading(e) then return -3 end\n  return 1 end", (unsigned)hero);
    CHECK_NEAR(run_num(&h, code), 1, 0);
    CHECK(strcmp(((CAnimator *)World_GetRaw(world, hero, World_FindComponent(world, "Animator")))->from, "idle") == 0);
    GameRuntime_Stop(&h);
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(water_from_lua) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    World *world = World_Create();
    Scene_Register(world);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    Entity lake = Scene_Create(world, "lake", ENTITY_NULL);
    CWater *wt = World_AddRaw(world, lake, World_FindComponent(world, "Water"));
    Reflect_SetDefaults(&CWaterType, wt);
    wt->size = (Vector2){ 50, 50 };
    Scene_SetWorldPosition(world, lake, (Vector3){ 25, 4, 25 });
    Scene_UpdateTransforms(world);
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = world };
    GameRuntime_Start(&h, NULL);
    CHECK_NEAR(run_num(&h, "function q() return Water.LevelAt(10, 10) end"), 4, 1e-5);
    CHECK_NEAR(run_num(&h, "function q() return Water.Depth(vector3(10, 1.5, 10)) end"), 2.5, 1e-5);
    CHECK_NEAR(run_num(&h, "function q() return Water.Contains(vector3(10, 5, 10)) and 1 or 0 end"), 0, 0);
    GameRuntime_Stop(&h);
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(lua_navigation) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    PhysicsIds pids = Physics_Register(world);
    float boxes[2][6] = { { 0, -0.5f, 0, 10, 0.5f, 10 }, { -1, 1, 0, 8.5f, 1, 0.3f } };    // a floor, and a wall with a gap at +x
    for (int i = 0; i < 2; i++) {
        Entity entity = Scene_Create(world, "b", ENTITY_NULL);
        CTransform *t = World_GetRaw(world, entity, World_FindComponent(world, "Transform"));
        t->position = (Vector3){ boxes[i][0], boxes[i][1], boxes[i][2] };
        *(CCollider *)World_AddRaw(world, entity, pids.collider) =
            (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = { boxes[i][3], boxes[i][4], boxes[i][5] }, .layer = 1, .mask = PHYS_LAYER_ALL };
    }
    Entity surf = Scene_Create(world, "nav", ENTITY_NULL);
    CNavSurface *ns = World_AddRaw(world, surf, World_FindComponent(world, "NavSurface"));
    *ns = *(const CNavSurface *)CNavSurfaceType.defaults;
    ns->size = (Vector3){ 20, 8, 20 };
    ns->center = (Vector3){ 0, 1.5f, 0 };
    Entity ag = Scene_Create(world, "agent", ENTITY_NULL);
    ((CTransform *)World_GetRaw(world, ag, World_FindComponent(world, "Transform")))->position = (Vector3){ -5, 0, -5 };
    CNavAgent *na = World_AddRaw(world, ag, World_FindComponent(world, "NavAgent"));
    *na = *(const CNavAgent *)CNavAgentType.defaults;
    na->speed = 8;
    char code[1024];
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  if Navigation.ready() then return -1 end\n"
        "  local ok, n = Navigation.bake()\n"
        "  if not ok or n < 500 or not Navigation.ready() then return -2 end\n"
        "  local p = Navigation.find(vector3(-5, 0, -5), vector3(-5, 0, 5))\n"
        "  if not p or #p < 3 then return -3 end\n"
        "  if Navigation.walkable(vector3(-5, 0, -5), vector3(-5, 0, 5)) then return -4 end\n"
        "  if not Navigation.walkable(vector3(-5, 0, -5), vector3(-5, 0, -3)) then return -5 end\n"
        "  local c = Navigation.nearest(vector3(2, 0.7, 2))\n"
        "  if not c or math.abs(c.y) > 0.05 then return -6 end\n"
        "  if Navigation.nearest(vector3(90, 0, 90)) ~= nil then return -7 end\n"
        "  return 1\n"
        "end"), 1, 0);
    snprintf(code, sizeof code,
        "function q() return Navigation.SetTarget(%d, vector3(-5, 0, 5)) and 1 or 0 end", (int)ag);
    CHECK_NEAR(run_num(h, code), 1, 0);
    frames(h, 60 * 12);
    snprintf(code, sizeof code, "function q() return Navigation.State(%d) end", (int)ag);
    CHECK_NEAR(run_num(h, code), NAV_ARRIVED, 0);
    CTransform *at = World_GetRaw(world, ag, World_FindComponent(world, "Transform"));
    CHECK_NEAR(at->position.z, 5, 0.4);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

// Many targets at once: the searching is spread over frames, and every agent still gets its path
TEST(paths_are_spread_over_frames) {
    World *world = World_Create();
    Scene_Register(world);
    PhysicsIds pids = Physics_Register(world);
    Entity ground = Scene_Create(world, "ground", ENTITY_NULL);
    *(CCollider *)World_AddRaw(world, ground, pids.collider) =
        (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = { 10, 0.5f, 10 }, .layer = 1, .mask = PHYS_LAYER_ALL };
    CNavSurface *ns = World_AddRaw(world, ground, World_FindComponent(world, "NavSurface"));
    *ns = *(const CNavSurface *)CNavSurfaceType.defaults;
    ns->size = (Vector3){ 20, 8, 20 };
    PhysicsWorld *physics = Physics_Create(world);
    Scene_UpdateTransforms(world);
    Physics_Sync(physics);
    NavigationMesh *mesh = NULL;
    CHECK(Navigation_BakeScene(world, physics, &mesh));
    Navigation_SetActive(mesh);
    Entity agents[5];
    for (int i = 0; i < 5; i++) {
        agents[i] = Scene_Create(world, "agent", ENTITY_NULL);
        ((CTransform *)World_GetRaw(world, agents[i], World_FindComponent(world, "Transform")))->position = (Vector3){ -5, 0.5f, (float)i };
        CNavAgent *a = World_AddRaw(world, agents[i], World_FindComponent(world, "NavAgent"));
        *a = *(const CNavAgent *)CNavAgentType.defaults;
        CHECK(Navigation_SetTarget(world, agents[i], (Vector3){ 5, 0.5f, (float)i }));
    }
    Navigation_SetPathBudget(1);                            // one search a frame
    for (int frame = 1; frame <= 5; frame++) {
        Navigation_Update(world, 1.0f / 60, NULL);
        int with_path = 0;
        for (int i = 0; i < 5; i++)
            with_path += ((CNavAgent *)World_GetRaw(world, agents[i], World_FindComponent(world, "NavAgent")))->path_count > 0;
        CHECK_EQ_INT(with_path, frame);
    }
    Navigation_SetPathBudget(15000);
    Navigation_SetActive(NULL);
    Physics_Destroy(physics);
    World_Destroy(world);
}

TEST(nav_obstacles_block_and_unblock) {
    Project pr = { 0 };
    World *world;
    GameHost *h = core_start(&world, &pr);
    PhysicsIds pids = Physics_Register(world);
    float boxes[2][6] = { { 0, -0.5f, 0, 10, 0.5f, 10 }, { -1, 1, 0, 8.5f, 1, 0.3f } };    // a floor, and a wall with a gap at +x
    for (int i = 0; i < 2; i++) {
        Entity entity = Scene_Create(world, "b", ENTITY_NULL);
        CTransform *t = World_GetRaw(world, entity, World_FindComponent(world, "Transform"));
        t->position = (Vector3){ boxes[i][0], boxes[i][1], boxes[i][2] };
        *(CCollider *)World_AddRaw(world, entity, pids.collider) =
            (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = { boxes[i][3], boxes[i][4], boxes[i][5] }, .layer = 1, .mask = PHYS_LAYER_ALL };
    }
    Entity surf = Scene_Create(world, "nav", ENTITY_NULL);
    CNavSurface *ns = World_AddRaw(world, surf, World_FindComponent(world, "NavSurface"));
    *ns = *(const CNavSurface *)CNavSurfaceType.defaults;
    ns->size = (Vector3){ 20, 8, 20 };
    ns->center = (Vector3){ 0, 1.5f, 0 };
    ns->mask = 1;
    // A crate in the gap (x 7.5..10 is open: the wall covers -9.5..7.5)
    Entity crate = Scene_Create(world, "crate", ENTITY_NULL);
    CTransform *ct = World_GetRaw(world, crate, World_FindComponent(world, "Transform"));
    ct->position = (Vector3){ 8.8f, 1, 0 };
    CNavObstacle *no = World_AddRaw(world, crate, World_FindComponent(world, "NavObstacle"));
    *no = *(const CNavObstacle *)CNavObstacleType.defaults;
    no->size = (Vector3){ 2.6f, 2, 1 };
    Entity ag = Scene_Create(world, "agent", ENTITY_NULL);
    ((CTransform *)World_GetRaw(world, ag, World_FindComponent(world, "Transform")))->position = (Vector3){ -5, 0, -5 };
    CNavAgent *na = World_AddRaw(world, ag, World_FindComponent(world, "NavAgent"));
    *na = *(const CNavAgent *)CNavAgentType.defaults;
    na->speed = 8;
    na->state = NAV_IDLE;
    char code[1024];
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  local ok = Navigation.bake()\n"
        "  if not ok then return -1 end\n"
        "  return 1\n"
        "end"), 1, 0);
    frames(h, 2);                                 // the first update builds the blocked layer
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  if not Navigation.blocked(vector3(8.8, 0, 0)) then return -1 end\n"
        "  if Navigation.blocked(vector3(-5, 0, -5)) then return -2 end\n"
        "  if Navigation.find(vector3(-5, 0, -5), vector3(-5, 0, 5)) then return -3 end\n"      // the only gap is plugged
        "  return 1\n"
        "end"), 1, 0);
    snprintf(code, sizeof code, "function q() return Navigation.SetObstacle(%d, false) and 1 or 0 end", (int)crate);
    CHECK_NEAR(run_num(h, code), 1, 0);
    frames(h, 2);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  if Navigation.blocked(vector3(8.8, 0, 0)) then return -1 end\n"
        "  if not Navigation.find(vector3(-5, 0, -5), vector3(-5, 0, 5)) then return -2 end\n"
        "  return 1\n"
        "end"), 1, 0);
    // Walking: the agent is under way when the crate moves back into the gap, so it fails instead of walking through it
    snprintf(code, sizeof code, "function q() return Navigation.SetTarget(%d, vector3(-5, 0, 5)) and 1 or 0 end", (int)ag);
    CHECK_NEAR(run_num(h, code), 1, 0);
    frames(h, 20);
    snprintf(code, sizeof code, "function q() return Navigation.SetObstacle(%d, true) and 1 or 0 end", (int)crate);
    CHECK_NEAR(run_num(h, code), 1, 0);
    frames(h, 60 * 4);
    snprintf(code, sizeof code, "function q() return Navigation.State(%d) end", (int)ag);
    CHECK_NEAR(run_num(h, code), NAV_FAILED, 0);
    CTransform *at = World_GetRaw(world, ag, World_FindComponent(world, "Transform"));
    CHECK(at->position.z < 0.2f);                 // it never crossed the wall line
    GameRuntime_Stop(h);
    World_Destroy(world);
}


// A script builds a swinging door from components: Collider, RigidBody and a Joint
TEST(joint_from_a_script) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    World *world = World_Create();
    Scene_Register(world);
    Physics_Register(world);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = world };
    GameRuntime_Start(&h, NULL);
    CHECK_NEAR(run_num(&h,
        "function q()\n"
        "  door = world:spawn('door')\n"
        "  world:set_position(door, vector3(0.5, 3, 0))\n"
        "  world:add(door, 'Collider', {shape = 'Box', half_extents = vector3(0.5, 1, 0.05)})\n"
        "  world:add(door, 'RigidBody', {mass = 20})\n"
        "  hinge = world:spawn('hinge')\n"
        "  world:set_position(hinge, vector3(0, 3, 0))\n"
        "  world:add(hinge, 'Joint', {type = 'Hinge', a = door, limit = true, angle_min = -1, angle_max = 1})\n"
        "  return 0\n"
        "end"), 0, 0);
    frames(&h, 120);
    CHECK_NEAR(run_num(&h, "function q() return world:position(door).y end"), 3, 0.03);     // the hinge holds it
    CHECK_NEAR(run_num(&h, "function q() return world:get(hinge, 'Joint').force end"), 196, 40);   // its weight
    CHECK_NEAR(run_num(&h, "function q() world:get(hinge, 'Joint').broken = true; return 0 end"), 0, 0);
    frames(&h, 60);
    CHECK(run_num(&h, "function q() return world:position(door).y end") < 2.0);             // broken: it falls
    GameRuntime_Stop(&h);
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(the_point_under_a_screen_pixel) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    World *world = World_Create();
    SceneIds ids = Scene_Register(world);
    PhysicsIds pids = Physics_Register(world);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    Entity ground = Scene_Create(world, "ground", ENTITY_NULL);
    *(CCollider *)World_AddRaw(world, ground, pids.collider) =
        (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = { 50, 0.5f, 50 }, .layer = 1, .mask = PHYS_LAYER_ALL };
    Entity crate = Scene_Create(world, "crate", ENTITY_NULL);
    Scene_SetWorldPosition(world, crate, (Vector3){ 0, 1.5f, 0 });
    *(CCollider *)World_AddRaw(world, crate, pids.collider) =
        (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = { 1, 1, 1 }, .layer = 1, .mask = PHYS_LAYER_ALL };
    Entity cam = Scene_Create(world, "camera", ENTITY_NULL);          // above and behind, looking at the crate
    Scene_SetWorldPosition(world, cam, (Vector3){ 0, 10, 10 });
    ((CTransform *)World_GetRaw(world, cam, ids.transform))->rotation = QuaternionFromEuler(-atanf(8.5f / 10), 0, 0);
    *(CCamera *)World_AddRaw(world, cam, World_FindComponent(world, "Camera")) = (CCamera){ 60.0f, true };
    Scene_UpdateTransforms(world);
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = world, .width = 1280, .height = 720 };
    GameRuntime_Start(&h, NULL);
    GameRuntime_PreUpdate(&h, 1.0f / 60);                                  // the physics world takes in the colliders
    GameRuntime_PostUpdate(&h, 1.0f / 60);
    Vector3 o, d;
    CHECK(Scene_ScreenRay(world, 1280, 720, 640, 360, &o, &d));           // the middle: straight ahead
    CHECK_NEAR(o.y, 10, 1e-3);
    CHECK(d.z < -0.5f && d.y < -0.4f && fabsf(d.x) < 1e-3f);
    // the middle of the view hits the crate, a pixel near the top the ground far away, left of it the ground
    CHECK(ScriptVM_RunString(h.scripts,
        "function q()\n"
        "  local c = Physics.pick(640, 360)\n"
        "  local far = Physics.pick(640, 10)\n"
        "  local o, d = Physics.screen_ray(640, 360)\n"
        "  return (c and c.entity and 1 or 0) + (far and far.terrain and 10 or 0) + (far and far.entity and 100 or 0) + (o and d and 1000 or 0), c and c.point.y or -1\n"
        "end", "q"));
    double code = 0, py = 0;
    CHECK(ScriptVM_Call(h.scripts, "q", ">nn", &code, &py));
    CHECK(code >= 1000 && ((int)code % 1000) / 100 >= 1);                  // a ray, an entity in the middle, a ground entity far
    CHECK(py > 0.6 && py < 2.6);                                           // on the crate (0.5 to 2.5 high), not the floor
    CHECK(ScriptVM_RunString(h.scripts, "function q2() local m = UI.mouse_position(); return m == nil and 1 or 0 end", "q2"));
    GameRuntime_Stop(&h);
    World_Destroy(world);
    remove_tree(DIR);
}

int main(void) {
    RUN(ball_bounces_and_hears_it);
    RUN(queries_and_triggers);
    RUN(joint_from_a_script);
    RUN(levels_swap_scenes_and_keep_entities);
    RUN(levels_can_have_their_own_terrain);
    RUN(save_roundtrip_in_lua);
    RUN(lua_rng_is_seeded_and_streams_are_independent);
    RUN(lua_clock_turn_mode_and_realtime);
    RUN(lua_events_bus);
    RUN(lua_stats_modifiers_events_and_clock_expiry);
    RUN(lua_clock_event_jobs_survive_save_state);
    RUN(content_registry_definitions_and_spawn);
    RUN(content_levels_remember_their_monsters);
    RUN(game_save_and_load_restores_everything);
    RUN(grid_tiles_cells_and_queries);
    RUN(grid_text_maps_and_generated_dungeons);
    RUN(pieces_stamp_turn_and_generate);
    RUN(audio_from_lua);
    RUN(a_timeline_tells_its_script_and_a_script_starts_it);
    RUN(generated_levels_are_remembered_and_saved);
    RUN(inventory_stacks_transfers_and_saves);
    RUN(dialogue_runner_and_shop_rules);
    RUN(widgets_inventory_dialogue_and_shop_screens);
    RUN(widgets_typewriter_scroll_and_tooltip);
    RUN(path_finding_and_reachable_cells);
    RUN(ai_hunter_chases_and_attacks_in_turns_and_real_time);
    RUN(ai_patrol_flee_and_ranged_behaviours);
    RUN(bug_pass_regressions);
    RUN(animation_from_lua);
    RUN(water_from_lua);
    RUN(levels_can_be_parked_and_resumed);
    RUN(parked_levels_keep_their_content_data);
    RUN(parked_scripts_keep_everything);
    RUN(a_game_saved_with_a_level_parked_has_all_of_it);
    RUN(a_game_can_be_saved_whole);
    RUN(a_saved_game_keeps_changed_ground_buildings_and_navigation);
    RUN(a_saved_script_keeps_its_meshes);
    RUN(a_saved_level_has_what_the_engine_knows_of_it);
    RUN(a_big_level_can_be_saved);
    RUN(parked_levels_can_be_forgotten);
    RUN(two_levels_with_scripts_swap);
    RUN(parked_scripts_hear_of_a_reload_later);
    RUN(lua_navigation);
    RUN(paths_are_spread_over_frames);
    RUN(nav_obstacles_block_and_unblock);
    RUN(the_point_under_a_screen_pixel);
    return TEST_RESULT();
}
