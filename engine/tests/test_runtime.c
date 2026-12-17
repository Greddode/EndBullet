// The game runtime (game_runtime.h): scripts and physics together, as a host runs them.
// A scripted ball falls onto a static box, hears on_collision, hops once with
// Physics.impulse and sees the ground with Physics.raycast. Runs without a window.
#include "test.h"
#include "test_files.h"
#include "engine/game_runtime.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include "engine/vfs.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

#define DIR "test_runtime_tmp"

static const char *BALL =
    "local Ball = {}\n"
    "function Ball.start(self) self.hits = 0 end\n"
    "function Ball.on_collision(self, other)\n"
    "    self.hits = self.hits + 1\n"
    "    hits = self.hits; hit_other = other\n"
    "    if self.hits == 1 then Physics.impulse(self.entity, vec3(0, 6, 0)) end\n"
    "    local h = Physics.raycast(vec3(5, 10, 5), vec3(0, -1, 0))\n"
    "    ground_y = h and h.point.y or -1\n"
    "end\n"
    "return Ball\n";

TEST(ball_bounces_and_hears_it) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_text(DIR "/ball.lua", BALL);
    World *w = World_Create();
    SceneIds ids = Scene_Register(w);
    PhysicsIds pids = Physics_Register(w);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    Entity ground = Scene_Create(w, "ground", ENTITY_NULL);
    *(CCollider *)World_AddRaw(w, ground, pids.collider) =
        (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = { 10, 0.5f, 10 }, .layer = 1, .mask = PHYS_LAYER_ALL };
    Entity ball = Scene_Create(w, "ball", ENTITY_NULL);
    Scene_SetWorldPosition(w, ball, (Vector3){ 0, 3, 0 });
    *(CCollider *)World_AddRaw(w, ball, pids.collider) =
        (CCollider){ .shape = PHYS_SHAPE_SPHERE, .radius = 0.5f, .layer = 1, .mask = PHYS_LAYER_ALL };
    *(CRigidBody *)World_AddRaw(w, ball, pids.rigid_body) = (CRigidBody){ .mass = 1, .friction = 0.5f, .gravity_scale = 1 };
    CScript *s = World_AddRaw(w, ball, Script_Register(w));
    strcpy(s->path, "ball.lua");
    s->enabled = true;

    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = w };
    GameRuntime_Start(&h, NULL);
    CHECK(h.scripts && h.physics && h.models);
    float top_after_landing = 0;
    bool landed = false;
    for (int i = 0; i < 240; i++) {
        GameRuntime_PreUpdate(&h, 1.0f / 60);
        GameRuntime_PostUpdate(&h, 1.0f / 60);
        float y = ((CTransform *)World_GetRaw(w, ball, ids.transform))->position.y;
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
    CHECK_NEAR(((CTransform *)World_GetRaw(w, ball, ids.transform))->position.y, 1.0, 0.05);
    GameRuntime_Stop(&h);
    World_Destroy(w);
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
    World *w = World_Create();
    Scene_Register(w);
    PhysicsIds pids = Physics_Register(w);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    Entity zone = Scene_Create(w, "zone", ENTITY_NULL);
    *(CCollider *)World_AddRaw(w, zone, pids.collider) = (CCollider){
        .shape = PHYS_SHAPE_BOX, .half_extents = { 1, 1, 1 }, .is_trigger = true, .layer = 1, .mask = PHYS_LAYER_ALL };
    CScript *s = World_AddRaw(w, zone, Script_Register(w));
    strcpy(s->path, "zone.lua"); s->enabled = true;
    Entity wall = Scene_Create(w, "wall", ENTITY_NULL);
    Scene_SetWorldPosition(w, wall, (Vector3){ 0, 0, 5 });
    *(CCollider *)World_AddRaw(w, wall, pids.collider) = (CCollider){
        .shape = PHYS_SHAPE_BOX, .half_extents = { 2, 2, 0.5f }, .layer = 1, .mask = PHYS_LAYER_ALL };
    Entity mover = Scene_Create(w, "mover", ENTITY_NULL);
    Scene_SetWorldPosition(w, mover, (Vector3){ 5, 0, 0 });
    *(CCollider *)World_AddRaw(w, mover, pids.collider) = (CCollider){
        .shape = PHYS_SHAPE_SPHERE, .radius = 0.4f, .layer = 1, .mask = PHYS_LAYER_ALL };

    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = w };
    GameRuntime_Start(&h, NULL);
    frames(&h, 2);
    CHECK_NEAR(run_num(&h, "function q() return enters or 0 end"), 0, 0);
    Scene_SetWorldPosition(w, mover, (Vector3){ 0, 0, 0 });          // walks in
    frames(&h, 2);
    CHECK_NEAR(run_num(&h, "function q() return enters or 0 end"), 1, 0);
    CHECK_NEAR(run_num(&h, "function q() return who end"), (double)mover, 0);
    frames(&h, 3);
    CHECK_NEAR(run_num(&h, "function q() return enters or 0 end"), 1, 0);   // not again while inside
    Scene_SetWorldPosition(w, mover, (Vector3){ 5, 0, 0 });          // walks out
    frames(&h, 2);
    CHECK_NEAR(run_num(&h, "function q() return exits or 0 end"), 1, 0);

    // Lua queries: the ray stops at the wall (a trigger does not stop it), the overlap lists it,
    // the sweep reports a fraction
    CHECK_NEAR(run_num(&h, "function q() local h = Physics.raycast(vec3(0,0,-5), vec3(0,0,1)) return h.distance end"), 9.5, 1e-3);
    CHECK_NEAR(run_num(&h, "function q() local h = Physics.raycast(vec3(0,0,-5), vec3(0,0,1), 100, {triggers = true}) return h.distance end"), 4.0, 1e-3);
    CHECK_NEAR(run_num(&h, "function q() return #(Physics.overlap({type='sphere', center=vec3(0,0,4.6), radius=0.5})) end"), 1, 0);
    CHECK_NEAR(run_num(&h, "function q() return #(Physics.overlap({type='box', center=vec3(0,0,0), half=vec3(1,1,1)})) end"), 0, 0);
    CHECK_NEAR(run_num(&h, "function q() local h = Physics.sweep({type='sphere', center=vec3(0,0,0), radius=0.5}, vec3(0,0,10)) return h.fraction end"), 0.4, 0.02);
    CHECK_NEAR(run_num(&h, "function q() return Physics.sweep({type='capsule', a=vec3(0,0,0), b=vec3(0,1,0), radius=0.5}, vec3(0,10,0)) and 1 or 0 end"), 0, 0);
    GameRuntime_Stop(&h);
    World_Destroy(w);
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

    World *w = World_Create();
    Scene_Register(w);
    Physics_Register(w);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    Entity player = Scene_Create(w, "player", ENTITY_NULL);
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = w };
    GameRuntime_Start(&h, NULL);
    char code[200];
    snprintf(code, sizeof code, "function q() Level.load('a.scene', {keep = {%u}}) return 0 end", (unsigned)player);
    run_num(&h, code);
    frames(&h, 1);
    CHECK(World_IsAlive(w, player));
    int roots = 0;
    for (Entity r = Scene_FirstRoot(w); r; r = Scene_NextSibling(w, r)) roots++;
    CHECK(roots == 2);                                          // player + room_a
    run_num(&h, "function q() Level.load('b.scene') return 0 end");
    frames(&h, 1);
    roots = 0;
    for (Entity r = Scene_FirstRoot(w); r; r = Scene_NextSibling(w, r)) roots++;
    CHECK(roots == 2);                                          // room_b1 + room_b2; the player went
    CHECK(!World_IsAlive(w, player));
    CHECK_NEAR(run_num(&h, "function q() return #Level.add('a.scene') end"), 1, 0);
    CHECK(strstr(Scene_Name(w, Scene_FirstRoot(w)), "room_b") != NULL);
    GameRuntime_Stop(&h);
    World_Destroy(w);
    remove_tree(DIR);
}

TEST(save_roundtrip_in_lua) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    World *w = World_Create();
    Scene_Register(w);
    Physics_Register(w);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = w, .in_editor = true };
    GameRuntime_Start(&h, NULL);
    CHECK_NEAR(run_num(&h,
        "function q()\n"
        "  local ok = Save.write('slot_1', { gold = 12, name = 'Ana', pos = vec3(1, 2, 3.5), bag = { 'a', 'b', n = 2 }, flag = true, big = 2^40 })\n"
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
    World_Destroy(w);
    remove_tree(DIR);
}

int main(void) {
    RUN(ball_bounces_and_hears_it);
    RUN(queries_and_triggers);
    RUN(levels_swap_scenes_and_keep_entities);
    RUN(save_roundtrip_in_lua);
    return TEST_RESULT();
}
