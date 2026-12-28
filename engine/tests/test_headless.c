// A game with no window (app.h, App_SetHeadless): the loop runs on_update at a steady rate, never draws, and
// ends on App_RequestQuit; sounds are ignored and the program says it is dedicated.
#include "test.h"
#include "engine/app.h"
#include "engine/audio.h"
#include "engine/network.h"
#include <raylib.h>

static int    updates, draws, inits, shutdowns;
static double first, last, longest_gap;
static bool   dedicated_inside, window_inside;
static int    sound_handle = -1;

static void on_init(World *w) { (void)w; inits++; }
static void on_update(World *w, float dt) {
    (void)w;
    if (dt > longest_gap) longest_gap = dt;
    if (updates == 0) first = GetTime();
    last = GetTime();
    if (++updates == 1) {
        dedicated_inside = Network_IsDedicated();
        window_inside = IsWindowReady();
        sound_handle = Audio_Play("none.wav", "sfx", 1.0f);       // no file, no device: ignored without an error
    }
    if (updates >= 31) App_RequestQuit();
}
static void on_draw(World *w) { (void)w; draws++; }
static void on_shutdown(World *w) { (void)w; shutdowns++; }

TEST(runs_updates_without_drawing) {
    CHECK(!App_IsHeadless());
    App_SetHeadless(true);
    CHECK(App_IsHeadless());
    AppConfig cfg = { .title = "test", .width = 640, .height = 360, .target_fps = 144,
                      .on_init = on_init, .on_update = on_update, .on_draw = on_draw, .on_shutdown = on_shutdown };
    CHECK_EQ_INT(App_Run(&cfg), 0);
    CHECK_EQ_INT(inits, 1);
    CHECK_EQ_INT(updates, 31);
    CHECK_EQ_INT(draws, 0);
    CHECK_EQ_INT(shutdowns, 1);
    CHECK(dedicated_inside);
    CHECK(!window_inside);
    CHECK_EQ_INT(sound_handle, 0);
    // 30 gaps at 60 a second: half a second, not the display's rate and not as fast as it can go
    CHECK(last - first > 0.4 && last - first < 0.75);
    CHECK(longest_gap < 0.25f);
}

int main(void) {
    RUN(runs_updates_without_drawing);
    return TEST_RESULT();
}
