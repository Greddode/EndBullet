// World cells: a world in scene files, loaded around the player, only the changes saved. No window.
#include "test.h"
#include "test_files.h"
#include "engine/worldcells.h"
#include "engine/scene.h"
#include "engine/jobs.h"
#include "engine/game_runtime.h"
#include "engine/physics.h"
#include "engine/project.h"
#include "engine/script.h"
#include "scripting/script_vm.h"
#include "engine/vfs.h"
#include "cJSON.h"
#include <math.h>
#include <string.h>

#define ROOT "/tmp/eb_worldcells_test"
#define SIZE 100.0f

static ComponentId tid(World *w) { return World_FindComponent(w, "Transform"); }

static void set_pos(World *w, Entity e, float x, float y, float z) {
    CTransform *t = World_GetRaw(w, e, tid(w));
    t->position = (Vector3){ x, y, z };
}

// Writes the file of one cell: 'n' entities named t<x>_<z>_<i> inside it
static void write_cell(int x, int z, int n) {
    World *w = World_Create();
    Scene_Register(w);
    for (int i = 0; i < n; i++) {
        char name[64];
        snprintf(name, sizeof name, "t%d_%d_%d", x, z, i);
        Entity e = Scene_Create(w, name, ENTITY_NULL);
        set_pos(w, e, x * SIZE + 10 + i, 0, z * SIZE + 10 + i);
    }
    char path[256];
    snprintf(path, sizeof path, ROOT "/w/c%d_%d.scene", x, z);
    SaveFile_MakeFolder(ROOT "/w");
    Scene_Save(w, path);
    World_Destroy(w);
}

static void make_files(void) {
    remove_tree(ROOT);
    for (int x = -1; x <= 4; x++) for (int z = -1; z <= 1; z++) write_cell(x, z, 5);
}

static Entity find(World *w, const char *name) {
    ComponentId nid = World_FindComponent(w, "Name");
    for (Query q = World_Query(w, &nid, 1); Query_Next(&q);) if (strcmp(Scene_Name(w, q.entity), name) == 0) return q.entity;
    return ENTITY_NULL;
}

static int count_prefix(World *w, const char *prefix) {
    int n = 0;
    ComponentId nid = World_FindComponent(w, "Name");
    for (Query q = World_Query(w, &nid, 1); Query_Next(&q);) if (strncmp(Scene_Name(w, q.entity), prefix, strlen(prefix)) == 0) n++;
    return n;
}

typedef struct { World *w; Entity player; Entity cells; } Setup;

static Setup setup(void) {
    Setup s;
    s.w = World_Create();
    Scene_Register(s.w);
    s.player = Scene_Create(s.w, "Player", ENTITY_NULL);
    set_pos(s.w, s.player, 50, 0, 50);
    s.cells = Scene_Create(s.w, "Cells", ENTITY_NULL);
    CWorldCells *c = World_AddRaw(s.w, s.cells, World_FindComponent(s.w, "WorldCells"));
    Reflect_SetDefaults(&CWorldCellsType, c);
    snprintf(c->folder, sizeof c->folder, "w");
    c->cell_size = SIZE;
    snprintf(c->follow, sizeof c->follow, "Player");
    WorldCells_Reset();
    WorldCells_SetRoot(ROOT);
    return s;
}

static void run(Setup *s, int frames) {
    for (int i = 0; i < frames; i++) { Scene_UpdateTransforms(s->w); WorldCells_Update(s->w, ROOT, 1.0f / 60); }
}

static void finish(Setup *s) { WorldCells_Reset(); World_Destroy(s->w); }

TEST(cells_around_the_player_load_at_the_start) {
    make_files();
    Setup s = setup();
    WorldCells_LoadNow(s.w);
    CHECK_EQ_INT(WorldCells_Loaded(s.w), 9);
    CHECK_EQ_INT(count_prefix(s.w, "t"), 45);
    CHECK(WorldCells_IsLoaded(s.w, 50, 50));
    CHECK(WorldCells_IsLoaded(s.w, 150, -50));
    CHECK(!WorldCells_IsLoaded(s.w, 450, 50));
    Entity root = WorldCells_RootAt(s.w, 50, 50);
    CHECK(root != ENTITY_NULL);
    CHECK(strcmp(Scene_Name(s.w, root), "Cell 0,0") == 0);
    Entity t = find(s.w, "t1_0_2");
    CHECK(t != ENTITY_NULL && Scene_Parent(s.w, t) == WorldCells_RootAt(s.w, 150, 50));
    finish(&s);
}

TEST(walking_loads_ahead_and_unloads_behind) {
    make_files();
    Setup s = setup();
    WorldCells_LoadNow(s.w);
    set_pos(s.w, s.player, 350, 0, 50);                        // cell 3,0
    run(&s, 80);
    CHECK(WorldCells_IsLoaded(s.w, 350, 50));
    CHECK(WorldCells_IsLoaded(s.w, 450, 50));
    CHECK(find(s.w, "t0_0_0") == ENTITY_NULL);                  // too far: gone
    CHECK(find(s.w, "t4_1_3") != ENTITY_NULL);
    CHECK_EQ_INT(WorldCells_Pending(s.w), 0);
    finish(&s);
}

TEST(only_what_changed_is_kept_and_comes_back) {
    make_files();
    Setup s = setup();
    WorldCells_LoadNow(s.w);
    run(&s, 30);                                                // baselines
    Entity gone = find(s.w, "t0_0_1");
    Entity moved = find(s.w, "t0_0_2");
    CHECK(gone && moved);
    Scene_DestroyTree(s.w, gone);
    set_pos(s.w, moved, 77, 5, 33);
    Entity added = Scene_Create(s.w, "dropped", WorldCells_RootAt(s.w, 50, 50));
    set_pos(s.w, added, 60, 1, 60);
    set_pos(s.w, s.player, 450, 0, 50);                         // cell 4,0: cell 0,0 unloads
    run(&s, 120);
    CHECK(find(s.w, "t0_0_0") == ENTITY_NULL);
    CHECK(find(s.w, "dropped") == ENTITY_NULL);
    set_pos(s.w, s.player, 50, 0, 50);
    run(&s, 120);
    CHECK(find(s.w, "t0_0_0") != ENTITY_NULL);                  // untouched: from the file
    CHECK(find(s.w, "t0_0_1") == ENTITY_NULL);                  // destroyed: stays gone
    Entity m = find(s.w, "t0_0_2");
    CHECK(m != ENTITY_NULL);
    CHECK_NEAR(((CTransform *)World_GetRaw(s.w, m, tid(s.w)))->position.x, 77, 1e-4);
    Entity d = find(s.w, "dropped");
    CHECK(d != ENTITY_NULL);
    CHECK_NEAR(((CTransform *)World_GetRaw(s.w, d, tid(s.w)))->position.z, 60, 1e-4);
    // The cell file itself was never written
    cJSON *file = VirtualFiles_LoadJSON(ROOT "/w/c0_0.scene");
    CHECK(file && cJSON_GetArraySize(cJSON_GetObjectItem(file, "entities")) == 5);
    cJSON_Delete(file);
    finish(&s);
}

TEST(the_changes_are_text_that_a_save_can_hold) {
    make_files();
    Setup s = setup();
    WorldCells_LoadNow(s.w);
    run(&s, 30);
    Scene_DestroyTree(s.w, find(s.w, "t0_0_3"));
    set_pos(s.w, find(s.w, "t1_0_1"), 140, 9, 40);
    const char *state = WorldCells_State(s.w);
    CHECK(state[0] != 0);
    char *saved = strdup(state);
    CHECK(find(s.w, "t0_0_3") == ENTITY_NULL);                  // taking the state leaves the game as it is
    CHECK_EQ_INT(WorldCells_Loaded(s.w), 9);
    finish(&s);

    // A new game session: nothing remembered, then the save is loaded (the files are the same)
    s = setup();
    WorldCells_LoadNow(s.w);
    CHECK(find(s.w, "t0_0_3") != ENTITY_NULL);
    CHECK(WorldCells_Restore(s.w, saved));
    CHECK(find(s.w, "t0_0_3") == ENTITY_NULL);
    Entity m = find(s.w, "t1_0_1");
    CHECK(m != ENTITY_NULL && fabsf(((CTransform *)World_GetRaw(s.w, m, tid(s.w)))->position.y - 9) < 1e-4f);
    CHECK_EQ_INT(count_prefix(s.w, "t"), 44);
    // And a new game forgets them
    WorldCells_Forget();
    WorldCells_Restore(s.w, "");
    CHECK(find(s.w, "t0_0_3") != ENTITY_NULL);
    free(saved);
    finish(&s);
}

TEST(a_thing_that_walks_into_the_next_cell_goes_with_it) {
    make_files();
    Setup s = setup();
    WorldCells_LoadNow(s.w);
    run(&s, 30);
    Entity e = find(s.w, "t0_0_0");
    set_pos(s.w, e, 160, 0, 20);                                // cell 1,0
    run(&s, 30);
    CHECK(Scene_Parent(s.w, e) == WorldCells_RootAt(s.w, 150, 50));
    // Cell 1,0 stays loaded: it unloads with the thing, and a change is kept there, not in 0,0
    set_pos(s.w, s.player, 450, 0, 50);
    run(&s, 120);
    set_pos(s.w, s.player, 50, 0, 50);
    run(&s, 120);
    Entity back = find(s.w, "t0_0_0");
    CHECK(back != ENTITY_NULL);
    CHECK_NEAR(((CTransform *)World_GetRaw(s.w, back, tid(s.w)))->position.x, 160, 1e-3);
    CHECK_EQ_INT(count_prefix(s.w, "t0_0_0"), 1);
    finish(&s);
}

TEST(cells_are_read_on_worker_threads) {
    make_files();
    Jobs_Init(2);
    Setup s = setup();
    for (int i = 0; i < 20000 && (WorldCells_Loaded(s.w) < 9 || i < 3); i++) { Scene_UpdateTransforms(s.w); WorldCells_Update(s.w, ROOT, 0.016f); }
    CHECK_EQ_INT(WorldCells_Loaded(s.w), 9);
    CHECK_EQ_INT(count_prefix(s.w, "t"), 45);
    set_pos(s.w, s.player, 350, 0, 50);
    for (int i = 0; i < 200000; i++) {                          // the reads take their own time: wait for the whole block
        Scene_UpdateTransforms(s.w);
        WorldCells_Update(s.w, ROOT, 0.016f);
        if (i > 50 && WorldCells_Pending(s.w) == 0 && WorldCells_IsLoaded(s.w, 450, 150) && !find(s.w, "t0_0_1")) break;
    }
    CHECK(find(s.w, "t4_1_1") != ENTITY_NULL);
    CHECK(find(s.w, "t0_0_1") == ENTITY_NULL);
    finish(&s);
    Jobs_Shutdown();
}

static double lua_num(GameHost *h, const char *code) {
    double r = -99;
    CHECK(ScriptVM_RunString(h->scripts, code, "q"));
    CHECK(ScriptVM_Call(h->scripts, "q", ">n", &r));
    return r;
}

static void frames(GameHost *h, int n) {
    for (int i = 0; i < n; i++) { GameRuntime_PreUpdate(h, 1.0f / 60); GameRuntime_PostUpdate(h, 1.0f / 60); }
}

static const char *HELPERS =
    "function has(name) for e in world:each('Name') do if world:name(e) == name then return e end end end\n"
    "function kill(name) local e = has(name); if e then world:destroy(e) end end\n";

TEST(game_saves_and_level_changes_keep_the_changes) {
    make_files();
    World *w = World_Create();
    Scene_Register(w);
    Entity player = Scene_Create(w, "Player", ENTITY_NULL);
    set_pos(w, player, 50, 0, 50);
    Entity ce = Scene_Create(w, "Cells", ENTITY_NULL);
    CWorldCells *c = World_AddRaw(w, ce, World_FindComponent(w, "WorldCells"));
    Reflect_SetDefaults(&CWorldCellsType, c);
    snprintf(c->folder, sizeof c->folder, "w");
    c->cell_size = SIZE;
    snprintf(c->follow, sizeof c->follow, "Player");
    CHECK(Scene_Save(w, ROOT "/main.scene"));
    World_Destroy(w);
    w = World_Create();
    Scene_Register(w);
    Scene_Create(w, "other_room", ENTITY_NULL);
    CHECK(Scene_Save(w, ROOT "/other.scene"));
    World_Destroy(w);

    World *world = World_Create();
    Scene_Register(world);
    Physics_Register(world);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", ROOT);
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = world };
    GameRuntime_Start(&h, NULL);
    CHECK(ScriptVM_RunString(h.scripts, HELPERS, "helpers"));
    lua_num(&h, "function q() Level.load('main.scene') return 0 end");
    frames(&h, 3);
    CHECK_EQ_INT(WorldCells_Loaded(world), 9);                  // there before the first script update
    CHECK_NEAR(lua_num(&h, "function q() return has('t0_0_1') and 1 or 0 end"), 1, 0);
    frames(&h, 30);
    lua_num(&h, "function q() kill('t0_0_1') return 0 end");
    CHECK_NEAR(lua_num(&h, "function q() return Save.game('s1') and 1 or 0 end"), 1, 0);
    lua_num(&h, "function q() kill('t0_0_2') return 0 end");     // after the save
    // Leaving the level and coming back keeps what changed
    lua_num(&h, "function q() Level.load('other.scene') return 0 end");
    frames(&h, 2);
    CHECK_EQ_INT(count_prefix(world, "t"), 0);
    lua_num(&h, "function q() Level.load('main.scene') return 0 end");
    frames(&h, 3);
    CHECK_EQ_INT(count_prefix(world, "t"), 43);
    // Loading the save: what was killed after it comes back, what was killed before stays gone
    CHECK_NEAR(lua_num(&h, "function q() return Save.load_game('s1') and 1 or 0 end"), 1, 0);
    frames(&h, 3);
    CHECK_NEAR(lua_num(&h, "function q() return has('t0_0_2') and 1 or 0 end"), 1, 0);
    CHECK_NEAR(lua_num(&h, "function q() return has('t0_0_1') and 1 or 0 end"), 0, 0);
    CHECK_EQ_INT(count_prefix(world, "t"), 44);
    GameRuntime_Stop(&h);
    World_Destroy(world);
}

TEST(parked_levels_keep_their_cell_changes) {
    make_files();
    World *w = World_Create();
    Scene_Register(w);
    Entity player = Scene_Create(w, "Player", ENTITY_NULL);
    set_pos(w, player, 50, 0, 50);
    Entity ce = Scene_Create(w, "Cells", ENTITY_NULL);
    CWorldCells *c = World_AddRaw(w, ce, World_FindComponent(w, "WorldCells"));
    Reflect_SetDefaults(&CWorldCellsType, c);
    snprintf(c->folder, sizeof c->folder, "w");
    c->cell_size = SIZE;
    snprintf(c->follow, sizeof c->follow, "Player");
    CHECK(Scene_Save(w, ROOT "/main.scene"));
    World_Destroy(w);
    w = World_Create();
    Scene_Register(w);
    Scene_Create(w, "other_room", ENTITY_NULL);
    CHECK(Scene_Save(w, ROOT "/other.scene"));
    World_Destroy(w);

    World *world = World_Create();
    Scene_Register(world);
    Physics_Register(world);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", ROOT);
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = world };
    GameRuntime_Start(&h, NULL);
    CHECK(ScriptVM_RunString(h.scripts, HELPERS, "helpers"));
    lua_num(&h, "function q() Level.load('main.scene') return 0 end");
    frames(&h, 3);
    CHECK_EQ_INT(WorldCells_Loaded(world), 9);
    frames(&h, 30);
    lua_num(&h, "function q() kill('t0_0_1') return 0 end");
    lua_num(&h, "function q() Level.load('other.scene', { park = 'main' }) return 0 end");
    frames(&h, 2);
    CHECK_EQ_INT(count_prefix(world, "t"), 0);
    lua_num(&h, "function q() Level.resume('main') return 0 end");
    frames(&h, 3);
    CHECK_EQ_INT(count_prefix(world, "t"), 44);                  // each thing once (45 in the files, one killed), and the killed one still gone
    CHECK_EQ_INT(WorldCells_Loaded(world), 9);
    CHECK_NEAR(lua_num(&h, "function q() return has('t0_0_1') and 1 or 0 end"), 0, 0);

    // A game saved in the other level: what the cells bring is not in it twice, and what was changed in them is
    lua_num(&h, "function q() kill('t0_0_2') Level.load('other.scene', { park = 'main' }) return 0 end");
    frames(&h, 2);
    CHECK_NEAR(lua_num(&h, "function q() return Save.game('cells') and 1 or 0 end"), 1, 0);
    lua_num(&h, "function q() Level.resume('main') return 0 end");
    frames(&h, 3);
    lua_num(&h, "function q() kill('t0_0_0') return Save.load_game('cells') and 1 or 0 end");
    frames(&h, 3);
    CHECK_EQ_INT(count_prefix(world, "t"), 0);
    CHECK_EQ_INT(count_prefix(world, "other_room"), 1);
    lua_num(&h, "function q() Level.resume('main') return 0 end");
    frames(&h, 3);
    CHECK_EQ_INT(count_prefix(world, "t"), 43);
    CHECK_EQ_INT(count_prefix(world, "Player"), 1);
    CHECK_NEAR(lua_num(&h, "function q() return has('t0_0_0') and not has('t0_0_1') and not has('t0_0_2') and 1 or 0 end"), 1, 0);
    // And while the cells are around the player
    CHECK_NEAR(lua_num(&h, "function q() return Save.game('cells', nil, { whole = true }) and Save.load_game('cells') and 1 or 0 end"), 1, 0);
    frames(&h, 3);
    CHECK_EQ_INT(count_prefix(world, "t"), 43);
    CHECK_EQ_INT(WorldCells_Loaded(world), 9);
    GameRuntime_Stop(&h);
    World_Destroy(world);
}

TEST(a_scene_can_be_cut_into_cells) {
    remove_tree(ROOT);
    World *w = World_Create();
    Scene_Register(w);
    Entity a = Scene_Create(w, "a", ENTITY_NULL);
    set_pos(w, a, 10, 0, 10);
    Entity kid = Scene_Create(w, "kid", a);
    set_pos(w, kid, 500, 0, 500);                               // follows its parent
    Entity b = Scene_Create(w, "b", ENTITY_NULL);
    set_pos(w, b, 250, 0, -40);
    Entity c = Scene_Create(w, "c", ENTITY_NULL);
    set_pos(w, c, 20, 0, 30);
    Entity sun = Scene_Create(w, "sun", ENTITY_NULL);               // the whole scene's: stays out of the cells
    World_AddRaw(w, sun, World_FindComponent(w, "Light"));
    SaveFile_MakeFolder(ROOT);
    Scene_Save(w, ROOT "/big.scene");
    World_Destroy(w);
    WorldCells_SetRoot(ROOT);
    CHECK_EQ_INT(WorldCells_Split("big.scene", "cells", SIZE, 0), 2);
    cJSON *f = VirtualFiles_LoadJSON(ROOT "/cells/c0_0.scene");
    CHECK(f && cJSON_GetArraySize(cJSON_GetObjectItem(f, "entities")) == 3);
    cJSON_Delete(f);
    CHECK(FileExists(ROOT "/cells/c2_-1.scene"));
    // The same scene cut while it is open: what goes into cells is taken out of it
    w = World_Create();
    Scene_Register(w);
    Entity p1 = Scene_Create(w, "p1", ENTITY_NULL);
    set_pos(w, p1, 5, 0, 5);
    Entity lamp = Scene_Create(w, "lamp", ENTITY_NULL);
    World_AddRaw(w, lamp, World_FindComponent(w, "Light"));
    CHECK_EQ_INT(WorldCells_CutScene(w, "live", SIZE, 0, true), 1);
    CHECK(!World_IsAlive(w, p1) && World_IsAlive(w, lamp));
    World_Destroy(w);
    CHECK_EQ_INT(WorldCells_Split("missing.scene", "cells", SIZE, 0), -1);
}

int main(void) {
    SetTraceLogLevel(LOG_NONE);
    RUN(cells_around_the_player_load_at_the_start);
    RUN(walking_loads_ahead_and_unloads_behind);
    RUN(only_what_changed_is_kept_and_comes_back);
    RUN(the_changes_are_text_that_a_save_can_hold);
    RUN(a_thing_that_walks_into_the_next_cell_goes_with_it);
    RUN(cells_are_read_on_worker_threads);
    RUN(game_saves_and_level_changes_keep_the_changes);
    RUN(parked_levels_keep_their_cell_changes);
    RUN(a_scene_can_be_cut_into_cells);
    remove_tree(ROOT);
    return TEST_RESULT();
}
