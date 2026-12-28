// Hooks (hooks.h): the registry, and system hooks running in order inside a frame of the runtime. No window.
#include "test.h"
#include "test_files.h"
#include "engine/hooks.h"
#include "engine/game_runtime.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include <raylib.h>
#include <raymath.h>
#include <stdio.h>
#include <string.h>

#define DIR "test_hooks_tmp"

static char order[256];
static int  calls;
static void note(const char *tag) { size_t n = strlen(order); snprintf(order + n, sizeof order - n, "%s ", tag); }
static void first(World *w, float dt, void *user) { (void)w; (void)dt; (void)user; note("first"); calls++; }
static void scripts(World *w, float dt, void *user) { (void)w; (void)dt; (void)user; note("scripts"); }
static void before(World *w, float dt, void *user) { (void)w; (void)dt; (void)user; note("before"); }
static void after(World *w, float dt, void *user) { (void)w; (void)dt; (void)user; note("after"); }
static void last(World *w, float dt, void *user) { (void)w; (void)dt; note((const char *)user); }

TEST(hooks_are_added_replaced_and_removed) {
    Hooks_Clear();
    CHECK(Hooks_AddSystem(HOOK_FRAME_START, "a", first, NULL));
    CHECK(Hooks_AddSystem(HOOK_FRAME_END, "b", last, "x"));
    CHECK_EQ_INT(Hooks_Count(), 2);
    CHECK(Hooks_AddSystem(HOOK_FRAME_END, "b", last, "y"));        // the same name: replaced
    CHECK_EQ_INT(Hooks_Count(), 2);
    CHECK(!Hooks_AddSystem(HOOK_FRAME_END, "", last, NULL));
    CHECK(!Hooks_AddSystem(HOOK_FRAME_END, "c", NULL, NULL));
    CHECK(!Hooks_AddSystem((HookStage)99, "c", last, NULL));
    CHECK(Hooks_RemoveSystem("a"));
    CHECK(!Hooks_RemoveSystem("a"));
    CHECK_EQ_INT(Hooks_Count(), 1);
    for (int i = 0; i < HOOK_MAX; i++) {
        char name[16];
        snprintf(name, sizeof name, "h%d", i);
        Hooks_AddSystem(HOOK_FRAME_END, name, last, "z");
    }
    CHECK(!Hooks_AddSystem(HOOK_FRAME_END, "one too many", last, NULL));      // all places taken
    Hooks_Clear();
    CHECK_EQ_INT(Hooks_Count(), 0);
}

static void draw_noop(World *w, const DrawHookInfo *info, void *user) { (void)w; (void)info; (void)user; calls++; }

TEST(draw_hooks_run_by_stage) {
    Hooks_Clear();
    calls = 0;
    CHECK(Hooks_AddDraw(DRAW_AFTER_MODELS, "d", draw_noop, NULL));
    CHECK(!Hooks_AddDraw((DrawHookStage)99, "e", draw_noop, NULL));
    Hooks_RunDraw(DRAW_AFTER_TERRAIN, MatrixIdentity(), MatrixIdentity(), (Vector3){ 0 }, false, 0);
    CHECK_EQ_INT(calls, 0);
    Hooks_RunDraw(DRAW_AFTER_MODELS, MatrixIdentity(), MatrixIdentity(), (Vector3){ 0 }, false, 0);
    CHECK_EQ_INT(calls, 1);
    CHECK(Hooks_RemoveDraw("d"));
    Hooks_RunDraw(DRAW_AFTER_MODELS, MatrixIdentity(), MatrixIdentity(), (Vector3){ 0 }, false, 0);
    CHECK_EQ_INT(calls, 1);
    Hooks_Clear();
}

TEST(system_hooks_run_in_the_frame) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    World *world = World_Create();
    Scene_Register(world);
    Physics_Register(world);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = world };
    GameRuntime_Start(&h, NULL);
    Hooks_AddSystem(HOOK_AFTER_PHYSICS, "after", after, NULL);        // added out of order: they run by stage
    Hooks_AddSystem(HOOK_FRAME_END, "end", last, "end");
    Hooks_AddSystem(HOOK_BEFORE_PHYSICS, "before", before, NULL);
    Hooks_AddSystem(HOOK_AFTER_SCRIPTS, "scripts", scripts, NULL);
    Hooks_AddSystem(HOOK_FRAME_START, "first", first, NULL);
    order[0] = 0;
    calls = 0;
    GameRuntime_PreUpdate(&h, 1.0f / 60);
    GameRuntime_PostUpdate(&h, 1.0f / 60);
    CHECK(strcmp(order, "first scripts before after end ") == 0);
    CHECK_EQ_INT(calls, 1);
    GameRuntime_Stop(&h);                                              // the session ends: the game's hooks go
    CHECK_EQ_INT(Hooks_Count(), 0);
    World_Destroy(world);
    remove_tree(DIR);
}

int main(void) {
    RUN(hooks_are_added_replaced_and_removed);
    RUN(draw_hooks_run_by_stage);
    RUN(system_hooks_run_in_the_frame);
    return TEST_RESULT();
}
