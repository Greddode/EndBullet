// Graphics quality levels: the project's file, the player's choice and the settings by name. Runs without a window.
#include "test.h"
#include "engine/quality.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

#define FILE_ "test_quality_tmp.json"
#define CFG   "test_quality_tmp.cfg"

TEST(without_a_file_nothing_is_left_out) {
    Quality_Start("no_such_file.json", NULL);
    CHECK(strcmp(Quality_Level(), "Ultra") == 0);
    const GraphicsQuality *q = Quality_Now();
    CHECK(q->render_scale == 1 && q->shadow_size == 2048 && q->shadow_cascades == 3 && q->lamp_shadows == 16);
    CHECK(q->relief && q->bloom && q->occlusion && q->screen_reflections && q->sun_rays && q->focus && q->motion_blur && q->mist && q->flares && q->antialiasing == 2);
    CHECK(q->texture_streaming && q->texture_budget == 0);                  // streaming on, with no limit
    Quality_Stop();
}

TEST(levels_from_the_project) {
    QualityLevels l, back = { 0 };
    Quality_Defaults(&l);
    l.windows = l.linux_ = QUALITY_MEDIUM;
    l.level[QUALITY_MEDIUM].render_scale = 0.7f;
    l.level[QUALITY_MEDIUM].lamp_shadows = 99;               // out of range
    CHECK(Quality_Save(&l, FILE_) && Quality_Load(&back, FILE_));
    CHECK(back.windows == QUALITY_MEDIUM && back.linux_ == QUALITY_MEDIUM);
    CHECK_NEAR(back.level[QUALITY_MEDIUM].render_scale, 0.7f, 0.0001f);
    CHECK(back.level[QUALITY_MEDIUM].lamp_shadows == 16);
    CHECK(!back.level[QUALITY_LOW].occlusion && back.level[QUALITY_ULTRA].occlusion);
    Quality_Start(FILE_, NULL);
    CHECK(strcmp(Quality_Level(), "Medium") == 0);
    CHECK_NEAR(Quality_Get("render_scale"), 0.7f, 0.0001f);
    Quality_Stop();
    CHECK_NEAR(Quality_Get("render_scale"), 1, 0.0001f);     // the editor's view draws everything again
}

TEST(the_player_chooses) {
    remove(CFG);
    Quality_Start(FILE_, CFG);
    CHECK(!Quality_SetLevel("Best") && Quality_SetLevel("Low"));
    CHECK(Quality_Get("bloom") == 0 && Quality_Get("nothing") == 0);
    Quality_Stop();
    Quality_Start(FILE_, CFG);                                // kept
    CHECK(strcmp(Quality_Level(), "Low") == 0);
    CHECK(Quality_Set("bloom", 1) && Quality_Set("render_scale", 9) && !Quality_Set("nothing", 1));
    CHECK(strcmp(Quality_Level(), "Custom") == 0 && Quality_Now()->bloom && Quality_Now()->render_scale == 1);
    Quality_Set("shadow_cascades", 2);
    Quality_Stop();
    Quality_Start(FILE_, CFG);
    CHECK(strcmp(Quality_Level(), "Custom") == 0 && Quality_Now()->bloom && Quality_Now()->shadow_cascades == 2 && !Quality_Now()->relief);
    Quality_Reset();
    CHECK(strcmp(Quality_Level(), "Medium") == 0);
    Quality_Stop();
    remove(CFG);
    remove(FILE_);
}

int main(void) {
    RUN(without_a_file_nothing_is_left_out);
    RUN(levels_from_the_project);
    RUN(the_player_chooses);
    return TEST_RESULT();
}
