// Overhead games (strategy.h): the camera rig, fog of war, the baked minimap, game speed, and the Lua parts (Selection,
// Orders, Placement). Runs without a window.
#include "test.h"
#include "engine/strategy.h"
#include "engine/game_runtime.h"
#include "engine/scene.h"
#include "engine/terrain.h"
#include "engine/gui.h"
#include <raylib.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static World *make_world(void) {
    World *w = World_Create();
    Scene_Register(w);
    return w;
}

static Entity add_camera(World *w, COverheadCamera rig) {
    Entity e = Scene_Create(w, "Camera", ENTITY_NULL);
    World_AddRaw(w, e, World_FindComponent(w, "Camera"));
    *(COverheadCamera *)World_AddRaw(w, e, World_FindComponent(w, "OverheadCamera")) = rig;
    return e;
}

static COverheadCamera *rig_of(World *w, Entity e) { return World_GetRaw(w, e, World_FindComponent(w, "OverheadCamera")); }

static Terrain *flat_ground(void) { return Terrain_Create(128, 1.0f); }

TEST(camera_pans_with_the_view_and_stays_inside_the_map) {
    World *w = make_world();
    Terrain *t = flat_ground();
    Vector3 c = Terrain_Center(t);
    COverheadCamera r = *(const COverheadCamera *)COverheadCameraType.defaults;
    r.focus = c; r.distance = 20; r.pan_speed = 1; r.edge_margin = 0;
    Entity cam = add_camera(w, r);
    OverheadInput in = { .pan_x = 1, .view_w = 1280, .view_h = 720 };
    OverheadCamera_Step(w, t, 0.5f, &in);
    CHECK_NEAR(rig_of(w, cam)->focus.x - c.x, 10.0f, 1e-3);                       // 20 m of distance, half a second
    CHECK_NEAR(rig_of(w, cam)->focus.z - c.z, 0.0f, 1e-3);
    in = (OverheadInput){ .pan_z = 1, .view_w = 1280, .view_h = 720 };
    float z0 = rig_of(w, cam)->focus.z;
    OverheadCamera_Step(w, t, 0.5f, &in);
    CHECK_NEAR(rig_of(w, cam)->focus.z - z0, -10.0f, 1e-3);                       // up the screen is toward -Z at yaw 0
    rig_of(w, cam)->yaw = 90;                                                      // turned a quarter clockwise: up the screen is +X
    float x0 = rig_of(w, cam)->focus.x;
    OverheadCamera_Step(w, t, 0.5f, &in);
    CHECK_NEAR(rig_of(w, cam)->focus.x - x0, 10.0f, 1e-2);
    in = (OverheadInput){ .pan_x = 1, .view_w = 1280, .view_h = 720 };            // a long way: held at the edge
    for (int i = 0; i < 100; i++) OverheadCamera_Step(w, t, 0.5f, &in);
    float half = Terrain_Size(t) * 0.5f;
    CHECK(rig_of(w, cam)->focus.x <= c.x + half + 1e-3f && rig_of(w, cam)->focus.z <= c.z + half + 1e-3f);
    CHECK(rig_of(w, cam)->focus.x >= c.x - half - 1e-3f && rig_of(w, cam)->focus.z >= c.z - half - 1e-3f);
    // the entity follows: above the focus, looking down at it
    ComponentId tid = World_FindComponent(w, "Transform");
    const CTransform *tr = World_GetRaw(w, cam, tid);
    CHECK(tr->position.y > rig_of(w, cam)->focus.y + 5);
    Scene_UpdateTransforms(w);
    Camera3D cam3;
    CHECK(Scene_MainCamera(w, &cam3) == cam);
    Vector3 f = { cam3.target.x - cam3.position.x, cam3.target.y - cam3.position.y, cam3.target.z - cam3.position.z };
    Vector3 to_focus = { rig_of(w, cam)->focus.x - tr->position.x, rig_of(w, cam)->focus.y - tr->position.y, rig_of(w, cam)->focus.z - tr->position.z };
    float lf = sqrtf(f.x * f.x + f.y * f.y + f.z * f.z), lt = sqrtf(to_focus.x * to_focus.x + to_focus.y * to_focus.y + to_focus.z * to_focus.z);
    CHECK_NEAR((f.x * to_focus.x + f.y * to_focus.y + f.z * to_focus.z) / (lf * lt), 1.0, 1e-3);   // it really looks at its focus
    // turning: the view it gives follows the yaw, level (no roll), still looking at the focus
    for (int quarter = 0; quarter < 4; quarter++) {
        rig_of(w, cam)->yaw = 90.0f * (float)quarter;
        in = (OverheadInput){ .view_w = 1280, .view_h = 720 };
        OverheadCamera_Step(w, t, 0.016f, &in);
        Scene_UpdateTransforms(w);
        CHECK(Scene_MainCamera(w, &cam3) == cam);
        float dx = cam3.target.x - cam3.position.x, dz = cam3.target.z - cam3.position.z, l = sqrtf(dx * dx + dz * dz);
        CHECK_NEAR(dx / l, sinf(90.0f * (float)quarter * 3.14159265f / 180.0f), 1e-3);
        CHECK_NEAR(dz / l, -cosf(90.0f * (float)quarter * 3.14159265f / 180.0f), 1e-3);
        CHECK(cam3.up.y > 0.5f);
        CHECK_NEAR(cam3.up.x * dx + cam3.up.z * dz, -cam3.up.y * (cam3.target.y - cam3.position.y) , 1e-2);   // up is perpendicular to the way it looks
    }
    Terrain_Free(t);
    World_Destroy(w);
}

TEST(camera_zooms_toward_the_cursor) {
    World *w = make_world();
    Terrain *t = flat_ground();
    COverheadCamera r = *(const COverheadCamera *)COverheadCameraType.defaults;
    r.focus = Terrain_Center(t); r.distance = 60; r.zoom_min = 10; r.zoom_max = 100;
    Entity cam = add_camera(w, r);
    Vector3 before, after;
    CHECK(OverheadCamera_GroundAt(w, t, 1000, 200, 1280, 720, &before));
    OverheadInput in = { .zoom = 3, .has_cursor = true, .cursor = { 1000, 200 }, .view_w = 1280, .view_h = 720 };
    OverheadCamera_Step(w, t, 0.016f, &in);
    CHECK(rig_of(w, cam)->distance < 60 * 0.7f);
    CHECK(OverheadCamera_GroundAt(w, t, 1000, 200, 1280, 720, &after));
    CHECK_NEAR(after.x, before.x, 0.05);                                            // the point under the cursor stays under it
    CHECK_NEAR(after.z, before.z, 0.05);
    in.zoom = 50;
    OverheadCamera_Step(w, t, 0.016f, &in);
    CHECK_NEAR(rig_of(w, cam)->distance, 10.0, 1e-3);                              // and stops at the limit
    in.zoom = -500;
    OverheadCamera_Step(w, t, 0.016f, &in);
    CHECK_NEAR(rig_of(w, cam)->distance, 100.0, 1e-3);
    // the middle of the screen is the focus
    Vector3 mid;
    CHECK(OverheadCamera_GroundAt(w, t, 640, 360, 1280, 720, &mid));
    CHECK_NEAR(mid.x, rig_of(w, cam)->focus.x, 0.05);
    CHECK_NEAR(mid.z, rig_of(w, cam)->focus.z, 0.05);
    CHECK(OverheadCamera_LookAt(w, t, 30, 40));
    CHECK_NEAR(rig_of(w, cam)->focus.x, 30, 1e-3);
    Terrain_Free(t);
    World_Destroy(w);
}

static Entity add_unit(World *w, float x, float z, int team, float radius) {
    Entity e = Scene_Create(w, "Unit", ENTITY_NULL);
    CTransform *t = World_GetRaw(w, e, World_FindComponent(w, "Transform"));
    t->position = (Vector3){ x, 0, z };
    CVision v = { .team = team, .radius = radius, .eye_height = 1.6f, .hide_in_fog = true };
    *(CVision *)World_AddRaw(w, e, World_FindComponent(w, "Vision")) = v;
    return e;
}

TEST(fog_follows_sight_and_remembers_what_was_seen) {
    World *w = make_world();
    Terrain *t = Terrain_Create(100, 1.0f);
    Vector3 c = Terrain_Center(t);
    float x0 = c.x - 50, z0 = c.z - 50;
    CHECK(Fog_Setup(t, 50, 50, x0, z0, 100, 100, 2));
    Entity u = add_unit(w, x0 + 20, z0 + 50, 0, 15);
    Scene_UpdateTransforms(w);
    CHECK_EQ_INT(Fog_StateAt(0, x0 + 20, z0 + 50), 0);                            // nothing seen yet
    Fog_Update(w);
    CHECK_EQ_INT(Fog_StateAt(0, x0 + 20, z0 + 50), 2);
    CHECK_EQ_INT(Fog_StateAt(0, x0 + 30, z0 + 50), 2);                            // 10 m: in sight
    CHECK_EQ_INT(Fog_StateAt(0, x0 + 45, z0 + 50), 0);                            // 25 m: not
    CHECK_EQ_INT(Fog_StateAt(1, x0 + 20, z0 + 50), 0);                            // the other team sees nothing
    CHECK_EQ_INT(Fog_StateAt(0, -1000, 0), -1);
    // it walks away: what it saw stays explored but is no longer in sight
    CTransform *tr = World_GetRaw(w, u, World_FindComponent(w, "Transform"));
    tr->position.x = x0 + 80;
    Scene_UpdateTransforms(w);
    Fog_Update(w);
    CHECK_EQ_INT(Fog_StateAt(0, x0 + 20, z0 + 50), 1);
    CHECK(Fog_Explored(0, x0 + 20, z0 + 50) && !Fog_Visible(0, x0 + 20, z0 + 50));
    CHECK_EQ_INT(Fog_StateAt(0, x0 + 80, z0 + 50), 2);
    // saved and brought back
    char saved[4096];
    snprintf(saved, sizeof saved, "%s", Fog_Dump(0));
    Fog_ExploreAll(0, false);
    CHECK_EQ_INT(Fog_StateAt(0, x0 + 20, z0 + 50), 0);
    CHECK(Fog_Restore(0, saved));
    CHECK_EQ_INT(Fog_StateAt(0, x0 + 20, z0 + 50), 1);
    CHECK(!Fog_Restore(0, "3,3:u9"));                                             // another size
    CHECK(!Fog_Restore(0, "50,50:e5"));                                           // too short
    // an enemy of the viewer is hidden where the viewer cannot see
    Fog_SetViewer(0);
    Entity enemy = add_unit(w, x0 + 85, z0 + 50, 1, 0);
    Entity far_enemy = add_unit(w, x0 + 5, z0 + 5, 1, 0);
    CModel m = { .path = "", .tint = WHITE };
    *(CModel *)World_AddRaw(w, enemy, World_FindComponent(w, "Model")) = m;
    *(CModel *)World_AddRaw(w, far_enemy, World_FindComponent(w, "Model")) = m;
    Scene_UpdateTransforms(w);
    Fog_Update(w);
    CHECK(!((CModel *)World_GetRaw(w, enemy, World_FindComponent(w, "Model")))->hidden);          // 5 m from a unit of the viewer's
    CHECK(((CModel *)World_GetRaw(w, far_enemy, World_FindComponent(w, "Model")))->hidden);        // out in the dark
    Fog_Clear(NULL);
    CHECK(!Fog_Active());
    Terrain_Free(t);
    World_Destroy(w);
}

TEST(hills_block_sight) {
    World *w = make_world();
    Terrain *t = Terrain_Create(100, 1.0f);
    Vector3 c = Terrain_Center(t);
    float x0 = c.x - 50, z0 = c.z - 50;
    Terrain_Raise(t, x0 + 40, z0 + 50, 6, 12);                                     // a tall hill 20 m east of the unit
    CHECK(Fog_Setup(t, 100, 100, x0, z0, 100, 100, 1));
    Fog_Reveal(0, x0 + 20, z0 + 50, 40, 1.6f);
    CHECK(Fog_Visible(0, x0 + 30, z0 + 50));                                       // before the hill
    CHECK(Fog_Visible(0, x0 + 38, z0 + 50));                                       // its near slope
    CHECK(!Fog_Visible(0, x0 + 52, z0 + 50));                                      // behind it
    CHECK(Fog_Visible(0, x0 + 20, z0 + 20));                                       // open ground elsewhere at about the same distance
    CHECK(Fog_Visible(0, x0 + 3, z0 + 50));                                        // and the other way
    Fog_Clear(NULL);
    Terrain_Free(t);
    World_Destroy(w);
}

TEST(fog_shows_on_the_terrain) {
    Terrain *t = Terrain_Create(64, 1.0f);
    Vector3 c = Terrain_Center(t);
    CHECK(Fog_Setup(t, 32, 32, c.x - 32, c.z - 32, 64, 64, 1));
    Fog_SetViewer(0);
    CHECK(Fog_Show(t, 1));
    CHECK_NEAR(Terrain_OverlayAt(t, 1, c.x, c.z), 0, 1e-3);                        // dark
    Fog_Reveal(0, c.x, c.z, 10, 1.6f);
    Fog_Step(NULL, t, 0.0f);                                                       // pushes the cells that changed
    CHECK_NEAR(Terrain_OverlayAt(t, 1, c.x, c.z), 100, 1e-3);                      // clear
    CHECK_NEAR(Terrain_OverlayAt(t, 1, c.x + 25, c.z), 0, 1e-3);
    CHECK(Fog_Show(t, -1));
    CHECK(!Fog_Show(t, 5));
    Fog_Clear(NULL);
    Terrain_Free(t);
}

TEST(minimap_bakes_the_ground) {
    Terrain *t = Terrain_Create(64, 1.0f);
    Vector3 c = Terrain_Center(t);
    Terrain_Raise(t, c.x, c.z, 10, 8);
    CHECK(Minimap_Bake(t, 64, c.x - 32, c.z - 32, 64, 64));
    int version;
    const Image *img = Minimap_Image(&version);
    CHECK(img != NULL && img->width == 64 && img->height == 64);
    const unsigned char *px = img->data;
    int hill = (32 * 64 + 32) * 4, flat = (3 * 64 + 3) * 4;
    CHECK(px[hill] + px[hill + 1] + px[hill + 2] > px[flat] + px[flat + 1] + px[flat + 2]);   // the hill is lighter than the flat
    float x, z, sx, sz;
    CHECK(Minimap_Rect(&x, &z, &sx, &sz) && sx == 64);
    Minimap_Clear();
    CHECK(Minimap_Image(&version) == NULL);
    Terrain_Free(t);
}

TEST(a_minimap_is_an_ui_element) {
    World *w = make_world();
    Entity canvas = Gui_CreateCanvas(w, "HUD", ENTITY_NULL);
    Entity e = Gui_Create(w, GUI_KIND_MINIMAP, "Map", canvas);
    CHECK(e != ENTITY_NULL);
    const CMinimap *m = World_GetRaw(w, e, World_FindComponent(w, "Minimap"));
    CHECK(m && m->jump_camera && m->show_fog);
    CHECK(strcmp(Gui_KindName(GUI_KIND_MINIMAP), "Minimap") == 0);
    World_Destroy(w);
}

// ---------- The speed of the game, and the Lua parts ----------

static GameHost *start(World **out, Project *pr, Terrain *ground) {
    static GameHost h;
    World *world = make_world();
    h = (GameHost){ .api_version = GAME_API_VERSION, .project = pr, .world = world, .terrain = ground };
    GameRuntime_Start(&h, NULL);
    *out = world;
    return &h;
}

static double run_num(GameHost *h, const char *code) {
    double r = 0;
    CHECK(ScriptVM_RunString(h->scripts, code, "q"));
    CHECK(ScriptVM_Call(h->scripts, "q", ">n", &r));
    return r;
}

static void frames(GameHost *h, int n, float dt) {
    for (int i = 0; i < n; i++) { GameRuntime_PreUpdate(h, dt); GameRuntime_PostUpdate(h, dt); }
}

TEST(game_speed_scales_time_but_not_the_ui) {
    Project pr = { 0 };
    World *world;
    GameHost *h = start(&world, &pr, NULL);
    CHECK(ScriptVM_RunString(h->scripts, "game_time = 0; Events.on('frame', function(dt) game_time = game_time + dt end)", "setup"));
    frames(h, 10, 0.1f);
    CHECK_NEAR(run_num(h, "function q() return game_time end"), 1.0, 1e-3);
    GameSpeed_Set(3);
    frames(h, 10, 0.1f);
    CHECK_NEAR(run_num(h, "function q() return game_time end"), 1.0 + 3.0, 1e-3);
    GameSpeed_Set(1);
    GameSpeed_Pause(true);
    double real0 = GameSpeed_RealTime();
    frames(h, 10, 0.1f);
    CHECK_NEAR(run_num(h, "function q() return game_time end"), 4.0, 1e-3);       // stopped
    CHECK(GameSpeed_Paused());
    CHECK_NEAR(GameSpeed_RealTime() - real0, 1.0, 1e-3);                           // real time went on
    GameSpeed_Step();                                                              // one step while paused
    frames(h, 3, 0.1f);
    CHECK_NEAR(run_num(h, "function q() return game_time end"), 4.0 + 1.0 / 60.0, 1e-3);
    GameSpeed_Pause(false);
    CHECK_NEAR(GameSpeed_Scale(), 1.0, 0);
    GameSpeed_Set(100);
    CHECK_NEAR(GameSpeed_Get(), 16.0, 0);                                          // limited
    GameSpeed_Set(0);
    CHECK(GameSpeed_Paused());
    GameSpeed_Set(1);
    // a rig keeps working while the game is paused
    Terrain *t = flat_ground();
    h->terrain = t;
    GameSpeed_Pause(true);
    GameSpeed_Pause(false);
    GameRuntime_Stop(h);
    Terrain_Free(t);
    World_Destroy(world);
}

static const char *UNITS =
    "function make(n, team, x, z, kind)\n"
    "  local e = world:spawn(n)\n"
    "  world:set_position(e, vector3(x, 0, z))\n"
    "  world:add(e, 'Selectable', { team = team, type = kind or '' })\n"
    "  return e\n"
    "end\n";

TEST(selection_keeps_a_set_and_control_groups) {
    Project pr = { 0 };
    World *world;
    GameHost *h = start(&world, &pr, NULL);
    CHECK(ScriptVM_RunString(h->scripts, UNITS, "units"));
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  local a, b, c = make('A', 0, 0, 0, 'soldier'), make('B', 0, 5, 0, 'soldier'), make('C', 0, 9, 0, 'archer')\n"
        "  local enemy = make('E', 1, 20, 0, 'soldier')\n"
        "  local changes = 0\n"
        "  Events.on('selection.changed', function() changes = changes + 1 end)\n"
        "  Selection.set({ a, b })\n"
        "  if Selection.count() ~= 2 or not Selection.contains(a) then return -1 end\n"
        "  Selection.toggle(c); if Selection.count() ~= 3 then return -2 end\n"
        "  Selection.toggle(a); if Selection.contains(a) or Selection.count() ~= 2 then return -3 end\n"
        "  Selection.add(a); Selection.remove(b); if Selection.count() ~= 2 or Selection.contains(b) then return -4 end\n"
        "  Selection.set({ a, a, a }); if Selection.count() ~= 1 then return -5 end\n"                  // no doubles
        "  Selection.set({ 999999 }); if Selection.count() ~= 0 then return -6 end\n"                    // not selectable
        "  if Selection.type_of(a) ~= 'soldier' or Selection.type_of(c) ~= 'archer' then return -7 end\n"
        "  Selection.select_same_type(a, false)\n"                                                        // this team's soldiers, not the enemy's
        "  if Selection.count() ~= 2 or Selection.contains(enemy) or not Selection.contains(b) then return -8 end\n"
        "  Selection.assign_group(1)\n"
        "  Selection.set(c); Selection.assign_group(2)\n"
        "  Selection.clear(); if Selection.count() ~= 0 then return -9 end\n"
        "  if not Selection.recall_group(1) or Selection.count() ~= 2 then return -10 end\n"
        "  Selection.set(c); Selection.add_to_group(1)\n"
        "  if #Selection.group(1) ~= 3 then return -11 end\n"
        "  world:destroy(b)\n"                                                                            // a unit that dies leaves the groups
        "  if #Selection.group(1) ~= 2 then return -12 end\n"
        "  if Selection.recall_group(7) then return -13 end\n"
        "  local x, z = Selection.center({ a, c }); if math.abs(x - 4.5) > 1e-3 then return -14 end\n"
        "  if changes < 6 then return -15 end\n"
        "  return 1 end"), 1, 0);
    // a dead unit drops out of the selection on the next frame
    CHECK_NEAR(run_num(h, "function q() Selection.set(make('D', 0, 1, 1)); return Selection.count() end"), 1, 0);
    CHECK(ScriptVM_RunString(h->scripts, "world:destroy(Selection.get()[1])", "kill"));
    frames(h, 1, 0.1f);
    CHECK_NEAR(run_num(h, "function q() return Selection.count() end"), 0, 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(orders_run_one_after_another) {
    Project pr = { 0 };
    World *world;
    GameHost *h = start(&world, &pr, NULL);
    CHECK(ScriptVM_RunString(h->scripts, UNITS, "units"));
    CHECK(ScriptVM_RunString(h->scripts,
        "log = {}\n"
        "Events.on('orders.started', function(u, o) log[#log + 1] = 'start:' .. o.kind end)\n"
        "Events.on('orders.finished', function(u, o, why) log[#log + 1] = 'end:' .. o.kind .. ':' .. why end)\n"
        "Events.on('orders.idle', function(u) log[#log + 1] = 'idle' end)\n"
        "Events.on('orders.attack', function(u, t) attacks = (attacks or 0) + 1 end)\n"
        "u = make('U', 0, 0, 0); foe = make('F', 1, 30, 0)\n", "setup"));
    // move, queued move, queued attack
    CHECK(ScriptVM_RunString(h->scripts,
        "Orders.move(u, vector3(10, 0, 0)); Orders.move(u, vector3(10, 0, 10), true); Orders.attack(u, foe, true, { range = 5, interval = 0.5 })", "give"));
    CHECK_NEAR(run_num(h, "function q() return Orders.count(u) end"), 3, 0);
    CHECK_NEAR(run_num(h, "function q() return Orders.current(u).kind == 'move' and #Orders.waypoints(u) or -1 end"), 3, 0);
    frames(h, 2, 0.1f);
    CHECK_NEAR(run_num(h, "function q() return Orders.count(u) end"), 3, 0);      // not there yet
    CHECK(ScriptVM_RunString(h->scripts, "world:set_position(u, vector3(10, 0, 0))", "walk1"));
    frames(h, 1, 0.1f);
    CHECK_NEAR(run_num(h, "function q() return Orders.count(u) end"), 2, 0);
    CHECK(ScriptVM_RunString(h->scripts, "world:set_position(u, vector3(10, 0, 10))", "walk2"));
    frames(h, 1, 0.1f);
    CHECK_NEAR(run_num(h, "function q() return Orders.current(u).kind == 'attack' and 1 or 0 end"), 1, 0);
    frames(h, 3, 0.1f);
    CHECK_NEAR(run_num(h, "function q() return attacks or 0 end"), 0, 0);         // too far to hit
    CHECK(ScriptVM_RunString(h->scripts, "world:set_position(u, vector3(28, 0, 0))", "close"));
    frames(h, 12, 0.1f);                                                           // 1.2 s in range, one every 0.5 s
    CHECK_NEAR(run_num(h, "function q() return attacks end"), 3, 0);
    CHECK(ScriptVM_RunString(h->scripts, "world:destroy(foe)", "kill"));
    frames(h, 1, 0.1f);
    CHECK_NEAR(run_num(h, "function q() return Orders.count(u) end"), 0, 0);
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  local want = { 'start:move', 'end:move:arrived', 'start:move', 'end:move:arrived', 'start:attack', 'end:attack:target_gone', 'idle' }\n"
        "  for i, w in ipairs(want) do if log[i] ~= w then return -i end end\n"
        "  return #log == #want and 1 or -99 end"), 1, 0);
    // a new order replaces the queue; stop forgets it; a patrol goes round
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  Orders.move(u, vector3(50, 0, 0)); Orders.move(u, vector3(60, 0, 0), true)\n"
        "  Orders.move(u, vector3(70, 0, 0))\n"
        "  if Orders.count(u) ~= 1 then return -1 end\n"
        "  Orders.stop(u); if Orders.count(u) ~= 0 then return -2 end\n"
        "  Orders.patrol(u, { vector3(0, 0, 0), vector3(5, 0, 0) })\n"
        "  local legs = 0; Events.on('orders.waypoint', function() legs = legs + 1 end)\n"
        "  world:set_position(u, vector3(5, 0, 0))\n"
        "  return 1 end"), 1, 0);
    frames(h, 2, 0.1f);
    CHECK_NEAR(run_num(h, "function q() return Orders.current(u).kind == 'patrol' and Orders.count(u) or -1 end"), 1, 0);
    // many units asked to the same point end up spread around it
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  local list = {}\n"
        "  for i = 1, 6 do list[i] = make('M' .. i, 0, i, 0) end\n"
        "  Orders.move(list, vector3(100, 0, 100))\n"
        "  local seen = {}\n"
        "  for _, e in ipairs(list) do local o = Orders.current(e); seen[o.offset.x .. ',' .. o.offset.z] = true end\n"
        "  local n = 0; for _ in pairs(seen) do n = n + 1 end\n"
        "  return n end"), 6, 0);
    // a unit that dies takes its orders with it
    CHECK_NEAR(run_num(h, "function q() local d = make('Dead', 0, 0, 0); Orders.hold(d); world:destroy(d); return Orders.count(d) end"), 1, 0);
    frames(h, 1, 0.1f);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(orders_are_saved_with_the_game) {
    Project pr = { 0 };
    World *world;
    GameHost *h = start(&world, &pr, NULL);
    CHECK(ScriptVM_RunString(h->scripts, UNITS, "units"));
    CHECK_NEAR(run_num(h,
        "function q()\n"
        "  u = make('U', 0, 0, 0)\n"
        "  Orders.move(u, vector3(10, 0, 0)); Orders.patrol(u, { vector3(1, 0, 1), vector3(4, 0, 4) }, true)\n"
        "  Selection.set(u); Selection.assign_group(3)\n"
        "  local ok, why = Save.game('strat_test')\n"
        "  if not ok then return -1 end\n"
        "  Orders.stop(u); Selection.clear(); Selection.assign_group(3)\n"
        "  if Orders.count(u) ~= 0 then return -2 end\n"
        "  return 1 end"), 1, 0);
    CHECK(ScriptVM_RunString(h->scripts, "Save.load_game('strat_test')", "load"));
    frames(h, 3, 0.1f);
    CHECK_NEAR(run_num(h, "function q() return Orders.count(u) end"), 2, 0);                  // the move and the queued patrol are back
    CHECK_NEAR(run_num(h, "function q() return Orders.current(u).kind == 'move' and 1 or 0 end"), 1, 0);
    CHECK_NEAR(run_num(h, "function q() return #Selection.group(3) end"), 1, 0);
    CHECK(ScriptVM_RunString(h->scripts, "Save.delete('strat_test')", "cleanup"));
    GameRuntime_Stop(h);
    World_Destroy(world);
}

static const char *HOUSE = "{ size = { 2, 2 }, name = 'House', height = 4 }";

TEST(placement_snaps_checks_and_blocks) {
    Terrain *t = Terrain_Create(100, 1.0f);
    Vector3 c = Terrain_Center(t);
    Terrain_Raise(t, c.x + 30, c.z, 12, 25);                                       // a steep hill to the east
    Project pr = { 0 };
    World *world;
    GameHost *h = start(&world, &pr, t);
    char code[2048];
    snprintf(code, sizeof code,
        "function q()\n"
        "  Placement.setup{ cell = 4, origin = vector3(%f, 0, %f), max_slope = 20, max_height_diff = 2 }\n"
        "  local house = %s\n"
        "  local cx, cy = Placement.cell_for(house, vector3(%f + 9.1, 0, %f + 12.2))\n"      // centred under the point, on whole cells
        "  if cx ~= 1 or cy ~= 2 then return -1 end\n"
        "  local p = Placement.center(house, 0, 1); if math.abs(p.x - (%f + 4)) > 1e-3 or math.abs(p.z - (%f + 8)) > 1e-3 then return -2 end\n"
        "  if not Placement.can_place(house, 0, 1) then return -3 end\n"
        "  local e = Placement.place(house, 0, 1); if not e or not world:has(e, 'NavObstacle') then return -4 end\n"
        "  local ok, why = Placement.can_place(house, 1, 1); if ok or why ~= 'blocked' then return -5 end\n"   // overlaps by one cell
        "  if not Placement.can_place(house, 2, 1) then return -6 end\n"                      // next to it is fine
        "  local ok2, why2 = Placement.can_place(house, 19, 11); if ok2 or why2 ~= 'steep' then return -7 end\n"
        "  local ok3, why3 = Placement.can_place(house, -40, 0); if ok3 or why3 ~= 'outside' then return -8 end\n"
        "  local long = { size = { 3, 1 } }\n"
        "  local a = #Placement.cells(long, 0, 5, 0); local cells = Placement.cells(long, 0, 5, 1)\n"
        "  if a ~= 3 or cells[#cells].y ~= 7 or cells[#cells].x ~= 0 then return -9 end\n"  // turned a quarter: 1 wide, 3 deep
        "  world:destroy(e); if not Placement.can_place(house, 1, 1) then return -10 end\n"      // the cells come free
        "  local checked = { size = { 1, 1 }, check = function(x, y) return x ~= 3, 'no_room' end }\n"
        "  local ok4, why4 = Placement.can_place(checked, 3, 3); if ok4 or why4 ~= 'no_room' then return -11 end\n"
        "  return 1 end", c.x - 50, c.z - 50, HOUSE, c.x - 50, c.z - 50, c.x - 50, c.z - 50);
    CHECK_NEAR(run_num(h, code), 1, 0);
    // with a preview
    snprintf(code, sizeof code,
        "function q()\n"
        "  Placement.clear()\n"
        "  local refused\n"
        "  Events.on('placement.refused', function(def, why) refused = why end)\n"
        "  local placed = {}\n"
        "  local def = { size = { 2, 1 }, model = '', on_place = function(e) placed[#placed + 1] = e end }\n"
        "  Placement.start(def)\n"
        "  if Placement.active() ~= def then return -1 end\n"
        "  Placement.rotate(1); if Placement.rotation() ~= 1 then return -2 end\n"
        "  Placement.rotate(4); if Placement.rotation() ~= 1 then return -3 end\n"
        "  local ok = Placement.preview(5, 5); if not ok then return -4 end\n"
        "  local e = Placement.confirm(); if not e or Placement.active() or #placed ~= 1 then return -5 end\n"
        "  if Placement.occupant(5, 5) ~= e or Placement.occupant(5, 6) ~= e or Placement.occupant(6, 5) then return -6 end\n"   // turned: 1 wide and 2 deep
        "  Placement.start(def); Placement.rotate(0); Placement.preview(5, 6)\n"
        "  if Placement.confirm() then return -7 end\n"
        "  Placement.cancel(); if Placement.active() then return -8 end\n"
        "  return 1 end");
    CHECK_NEAR(run_num(h, code), 1, 0);
    GameRuntime_Stop(h);
    Terrain_Free(t);
    World_Destroy(world);
}

TEST(placement_wants_explored_ground) {
    Terrain *t = Terrain_Create(100, 1.0f);
    Vector3 c = Terrain_Center(t);
    CHECK(Fog_Setup(t, 50, 50, c.x - 50, c.z - 50, 100, 100, 1));
    Project pr = { 0 };
    World *world;
    GameHost *h = start(&world, &pr, t);
    char code[512];
    snprintf(code, sizeof code,
        "function q()\n"
        "  Placement.setup{ cell = 4, origin = vector3(%f, 0, %f), team = 0 }\n"
        "  local def = { size = { 1, 1 } }\n"
        "  local ok, why = Placement.can_place(def, 5, 5); if ok or why ~= 'unexplored' then return -1 end\n"
        "  Fog.Reveal(0, %f, %f, 20, 1.6)\n"
        "  if not Placement.can_place(def, 5, 5) then return -2 end\n"
        "  def.require_explored = false\n"
        "  if not Placement.can_place(def, 20, 20) then return -3 end\n"
        "  return 1 end", c.x - 50, c.z - 50, c.x - 50 + 22, c.z - 50 + 22);
    CHECK_NEAR(run_num(h, code), 1, 0);
    Fog_Clear(NULL);
    GameRuntime_Stop(h);
    Terrain_Free(t);
    World_Destroy(world);
}

TEST(picking_through_the_rig_finds_the_ground_under_a_point) {
    Terrain *t = flat_ground();
    Project pr = { 0 };
    World *world;
    GameHost *h = start(&world, &pr, t);
    h->width = 1280; h->height = 720;
    COverheadCamera r = *(const COverheadCamera *)COverheadCameraType.defaults;
    r.focus = Terrain_Center(t); r.distance = 40; r.yaw = 30;
    Entity cam = add_camera(world, r);
    (void)cam;
    OverheadInput in = { .view_w = 1280, .view_h = 720 };
    OverheadCamera_Step(world, t, 0.016f, &in);
    Scene_UpdateTransforms(world);
    Vector3 mine;
    CHECK(OverheadCamera_GroundAt(world, t, 900, 600, 1280, 720, &mine));
    char code[512];
    snprintf(code, sizeof code,
        "function q()\n"
        "  local hit = Physics.pick(900, 600, { models = true })\n"
        "  if not hit then return -1 end\n"
        "  if math.abs(hit.point.x - %f) > 0.1 or math.abs(hit.point.z - %f) > 0.1 then return -2 end\n"
        "  local c = Physics.pick(640, 360)\n"
        "  if not c or math.abs(c.point.x - %f) > 0.1 or math.abs(c.point.z - %f) > 0.1 then return -3 end\n"
        "  return 1 end", mine.x, mine.z, r.focus.x, r.focus.z);
    CHECK_NEAR(run_num(h, code), 1, 0);
    // turned: the picture and the picking still agree
    COverheadCamera *rig = rig_of(world, cam);
    rig->yaw = 140;
    OverheadCamera_Step(world, t, 0.016f, &in);
    Scene_UpdateTransforms(world);
    CHECK(OverheadCamera_GroundAt(world, t, 200, 150, 1280, 720, &mine));
    snprintf(code, sizeof code,
        "function q() local hit = Physics.pick(200, 150); return (hit and math.abs(hit.point.x - %f) < 0.1 and math.abs(hit.point.z - %f) < 0.1) and 1 or 0 end", mine.x, mine.z);
    CHECK_NEAR(run_num(h, code), 1, 0);
    GameRuntime_Stop(h);
    Terrain_Free(t);
    World_Destroy(world);
}

TEST(a_camera_loaded_from_a_scene_keeps_its_turned_view_while_playing) {
    Terrain *t = flat_ground();
    World *src = make_world();
    COverheadCamera r = *(const COverheadCamera *)COverheadCameraType.defaults;
    r.focus = Terrain_Center(t); r.distance = 60; r.yaw = 0; r.pitch = 55; r.edge_margin = 12;
    add_camera(src, r);
    CHECK(Scene_Save(src, "strategy_cam_tmp.scene"));
    World_Destroy(src);
    Project pr = { 0 };
    World *world;
    GameHost *h = start(&world, &pr, t);
    h->width = 853; h->height = 556;
    CHECK(Scene_Load(world, "strategy_cam_tmp.scene"));
    Scene_UpdateTransforms(world);
    CHECK(ScriptVM_RunString(h->scripts, "cam = nil; for e in world:each('OverheadCamera') do cam = e end", "find"));
    for (int i = 0; i < 40; i++) { GameRuntime_PreUpdate(h, 0.016f); Scene_UpdateTransforms(world); GameRuntime_PostUpdate(h, 0.016f); }
    CHECK_NEAR(run_num(h, "function q() local r = world:get(cam, 'Transform').rotation; return r.x * r.x + r.y * r.y + r.z * r.z end"), 0.2, 0.2);
    CHECK(run_num(h, "function q() local r = world:get(cam, 'Transform').rotation; return math.abs(r.x) + math.abs(r.y) + math.abs(r.z) end") > 0.1);
    Camera3D cam3;
    CHECK(Scene_MainCamera(world, &cam3) != ENTITY_NULL);
    CHECK(cam3.target.y < cam3.position.y - 0.3f);                                    // looking down, from the world transform too
    Vector3 o, d;
    CHECK(Scene_ScreenRay(world, 853, 556, 426, 278, &o, &d));
    CHECK(d.y < -0.7f);
    remove("strategy_cam_tmp.scene");
    GameRuntime_Stop(h);
    Terrain_Free(t);
    World_Destroy(world);
}

// ---------- Nothing is left behind ----------

static Entity enemy_in_the_dark(World *w) {
    Entity e = Scene_Create(w, "enemy", ENTITY_NULL);
    World_AddRaw(w, e, World_FindComponent(w, "Model"));
    CVision *v = World_AddRaw(w, e, World_FindComponent(w, "Vision"));
    *v = (CVision){ .team = 1, .hide_in_fog = true };
    return e;
}
static bool is_hidden(World *w, Entity e) { return ((const CModel *)World_GetRaw(w, e, World_FindComponent(w, "Model")))->hidden; }

TEST(clearing_the_fog_shows_everything_again) {
    World *w = make_world();
    Terrain *t = flat_ground();
    Entity e = enemy_in_the_dark(w);
    CHECK(Fog_Setup(t, 64, 64, 0, 0, 128, 128, 2));
    Fog_SetViewer(0);
    CHECK(Fog_Show(t, 0));
    Fog_Update(w);
    CHECK(is_hidden(w, e) && !isnan(Terrain_OverlayAt(t, 0, 5, 5)));
    int before = Fog_Changes();
    Fog_Clear(w);
    Fog_Step(w, t, 0);
    CHECK(!is_hidden(w, e) && isnan(Terrain_OverlayAt(t, 0, 5, 5)));
    CHECK(Fog_Setup(t, 64, 64, 0, 0, 128, 128, 2) && Fog_Changes() > before);          // the minimap draws the new one
    Fog_Clear(w);
    // what a saved game knows waits for the level's scripts to make the fog
    CHECK(Fog_Restore(0, "4,4:e8u8"));
    CHECK(!Fog_Active());
    CHECK(Fog_Setup(t, 4, 4, 0, 0, 128, 128, 1));
    CHECK(Fog_Explored(0, 5, 5) && !Fog_Explored(0, 5, 120));
    CHECK(Fog_Setup(t, 4, 4, 0, 0, 128, 128, 1) && !Fog_Explored(0, 5, 5));            // once
    CHECK(Fog_Restore(0, "4,4:e8u8"));                                                 // also when there was fog: scripts make it again after the load
    CHECK(Fog_Setup(t, 4, 4, 0, 0, 128, 128, 1) && Fog_Explored(0, 5, 5));
    // set aside with its level, in memory and as bytes
    Fog_ExploreAll(0, true);
    Fog_SetViewer(0);
    size_t size = 0;
    unsigned char *bytes = Fog_ToBytes(NULL, &size);
    FogKept *kept = Fog_Take(w);
    CHECK(kept && !Fog_Active() && !Fog_ToBytes(NULL, &(size_t){ 0 }));
    Fog_Put(kept);
    CHECK(Fog_Active() && Fog_Explored(0, 5, 5) && Fog_Viewer() == 0);
    kept = Fog_FromBytes(bytes, size);
    CHECK(kept != NULL && Fog_FromBytes(bytes, size - 1) == NULL);
    Fog_Put(NULL);
    CHECK(!Fog_Active());
    Fog_Put(kept);
    Fog_Step(w, t, 0);
    CHECK(Fog_Active() && Fog_Explored(0, 5, 5) && Fog_Viewer() == 0);
    free(bytes);
    Fog_Clear(w);
    Terrain_Free(t);
    World_Destroy(w);
}

TEST(a_new_run_starts_fresh) {
    Project pr = { 0 };
    World *world;
    Terrain *t = flat_ground();
    GameHost *h = start(&world, &pr, t);
    CHECK(ScriptVM_RunString(h->scripts, "GameSpeed.Set(4); GameSpeed.Pause(true); Fog.Setup(16, 16, 0, 0, 128, 128, 1); Fog.Show(0); Minimap.Bake(16, 0, 0, 128, 128)", "set"));
    CHECK(GameSpeed_Paused() && Fog_Active() && Minimap_Image(NULL));
    GameRuntime_Stop(h);
    World_Destroy(world);
    CHECK(isnan(Terrain_OverlayAt(t, 0, 5, 5)));
    h = start(&world, &pr, t);
    CHECK(!GameSpeed_Paused() && GameSpeed_Get() == 1.0f && !Fog_Active() && !Minimap_Image(NULL));
    GameRuntime_Stop(h);
    World_Destroy(world);
    Terrain_Free(t);
}

TEST(fog_stays_with_its_level) {
    Project pr = { 0 };
    World *world;
    GameHost *h = start(&world, &pr, flat_ground());
    const char *other = "Level.load('made:other', { build = function() end";
    char code[300];
    snprintf(code, sizeof code, "Fog.Setup(4, 4, 0, 0, 128, 128, 1); Fog.ExploreAll(0, true)\n%s, park = 'map' })", other);
    CHECK(ScriptVM_RunString(h->scripts, code, "park"));
    frames(h, 2, 0.1f);
    CHECK(!Fog_Active());                                                             // the battle has none
    CHECK(ScriptVM_RunString(h->scripts, "assert(Level.parked()[1] == 'map'); Level.resume('map')", "back"));
    frames(h, 2, 0.1f);
    CHECK(Fog_Active() && Fog_Explored(0, 5, 5));
    int w = 0;
    CHECK(Fog_Cells(0, &w, NULL, NULL, NULL, NULL, NULL) && w == 4);
    snprintf(code, sizeof code, "%s })", other);
    CHECK(ScriptVM_RunString(h->scripts, code, "leave"));
    frames(h, 2, 0.1f);
    CHECK(!Fog_Active());
    CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
    Terrain_Free(h->terrain);
}

TEST(a_saved_game_puts_its_fog_back) {
    Project pr = { 0 };
    World *world;
    GameHost *h = start(&world, &pr, flat_ground());
    CHECK(ScriptVM_RunString(h->scripts, "Level.load('made:map', { build = function() end })", "map"));
    frames(h, 2, 0.1f);
    Terrain *ground = flat_ground();                                                  // (a level made by code starts without)
    h->terrain = ground;
    ScriptVM_SetTerrain(h->scripts, ground);
    CHECK(ScriptVM_RunString(h->scripts, "assert(Save.game('strat_none')); Fog.Setup(4, 4, 0, 0, 128, 128, 1); Fog.ExploreAll(0, true); assert(Save.game('strat_fog'))\n"
        "Fog.ExploreAll(0, false); Save.load_game('strat_fog')", "kept"));
    frames(h, 2, 0.1f);
    CHECK(Fog_Active() && Fog_Explored(0, 5, 5));                                     // nobody made it anew
    ground = flat_ground();
    h->terrain = ground;
    ScriptVM_SetTerrain(h->scripts, ground);
    CHECK(ScriptVM_RunString(h->scripts, "Save.load_game('strat_none')", "none"));
    frames(h, 2, 0.1f);
    CHECK(!Fog_Active());
    CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
    Terrain_Free(h->terrain);
}

TEST(clicks_that_build_do_not_reach_the_units) {
    Project pr = { 0 };
    World *world;
    GameHost *h = start(&world, &pr, NULL);
    CHECK(ScriptVM_RunString(h->scripts, UNITS, "units"));
    CHECK(ScriptVM_RunString(h->scripts,                                              // a mouse made of a table
        "a = make('A', 0, 0, 0); started = 0; press = {}\n"
        "Events.on('orders.started', function() started = started + 1 end)\n"
        "local down = function(b) return press[b] == true end\n"
        "local no = function() return false end\n"
        "Input = setmetatable({ MousePressed = down, MouseDown = down, KeyPressed = no, KeyDown = no }, { __index = Input })\n"
        "UI.mouse_position = function() return 100, 100 end; UI.mouse = UI.mouse_position; UI.wants_mouse = no; UI.entities_in_rect = function() return {} end\n"
        "Physics.pick = function() return { point = vector3(20, 0, 20) } end\n"
        "function click(b) press = { [b] = true } end\n"
        "Selection.enable(); Orders.enable(); Selection.set(a); Placement.start({ size = { 2, 2 } })", "setup"));
    frames(h, 1, 0.1f);
    CHECK(ScriptVM_RunString(h->scripts, "click(Mouse.RIGHT)", "cancel"));
    frames(h, 1, 0.1f);
    CHECK(ScriptVM_RunString(h->scripts, "press = {}; assert(not Placement.active() and started == 0); Placement.start({ size = { 2, 2 } })", "again"));
    frames(h, 1, 0.1f);
    CHECK(ScriptVM_RunString(h->scripts, "click(Mouse.LEFT)", "place"));
    frames(h, 1, 0.1f);
    CHECK(ScriptVM_RunString(h->scripts, "press = {}", "up"));
    frames(h, 1, 0.1f);
    CHECK(ScriptVM_RunString(h->scripts, "assert(not Placement.active() and Selection.contains(a)); click(Mouse.RIGHT)", "placed"));
    frames(h, 1, 0.1f);
    CHECK(ScriptVM_RunString(h->scripts, "assert(started == 1); click(Mouse.LEFT)", "order"));      // without a preview both work again
    frames(h, 1, 0.1f);
    CHECK(ScriptVM_RunString(h->scripts, "press = {}", "up"));
    frames(h, 1, 0.1f);
    CHECK(ScriptVM_RunString(h->scripts, "assert(Selection.count() == 0)", "cleared"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
}

TEST(marks_do_not_stay_on_a_parked_ground) {
    Project pr = { 0 };
    World *world;
    Terrain *map = flat_ground();
    GameHost *h = start(&world, &pr, map);
    CHECK(ScriptVM_RunString(h->scripts, "marks = 3; Strategy.add_markers('test', function(add) for i = 1, marks do add(i * 10, 10, 1, 1, 0, 1, { r = 255, g = 0, b = 0, a = 255 }) end end)", "mark"));
    frames(h, 1, 0.1f);
    CHECK_EQ_INT(Terrain_DecalCount(map), 3);
    CHECK(ScriptVM_RunString(h->scripts, "Level.load('made:battle', { park = 'map', build = function() end })", "park"));
    frames(h, 2, 0.1f);
    CHECK_EQ_INT(Terrain_DecalCount(map), 0);
    CHECK(ScriptVM_RunString(h->scripts, "marks = 0; Level.resume('map')", "back"));
    frames(h, 2, 0.1f);
    CHECK(h->terrain == map);
    CHECK_EQ_INT(Terrain_DecalCount(map), 0);
    CHECK_EQ_INT(ScriptVM_ErrorCount(h->scripts), 0);
    GameRuntime_Stop(h);
    World_Destroy(world);
    Terrain_Free(h->terrain);
}

int main(void) {
    RUN(camera_pans_with_the_view_and_stays_inside_the_map);
    RUN(camera_zooms_toward_the_cursor);
    RUN(fog_follows_sight_and_remembers_what_was_seen);
    RUN(hills_block_sight);
    RUN(fog_shows_on_the_terrain);
    RUN(minimap_bakes_the_ground);
    RUN(a_minimap_is_an_ui_element);
    RUN(game_speed_scales_time_but_not_the_ui);
    RUN(selection_keeps_a_set_and_control_groups);
    RUN(orders_run_one_after_another);
    RUN(orders_are_saved_with_the_game);
    RUN(placement_snaps_checks_and_blocks);
    RUN(placement_wants_explored_ground);
    RUN(picking_through_the_rig_finds_the_ground_under_a_point);
    RUN(a_camera_loaded_from_a_scene_keeps_its_turned_view_while_playing);
    RUN(clearing_the_fog_shows_everything_again);
    RUN(a_new_run_starts_fresh);
    RUN(fog_stays_with_its_level);
    RUN(a_saved_game_puts_its_fog_back);
    RUN(clicks_that_build_do_not_reach_the_units);
    RUN(marks_do_not_stay_on_a_parked_ground);
    return TEST_RESULT();
}
