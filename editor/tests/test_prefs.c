// Tests for prefs.c: editor.cfg keys round-trip, and bad values fall back or clamp.
#include "test.h"
#include "app/prefs.h"
#include <string.h>

TEST(round_trip) {
    EditorPrefs a, b;
    Prefs_Defaults(&a);
    a.ui_scale = 150; a.font_px = 18; a.theme = THEME_LIGHT; a.autosave_seconds = 0;
    strcpy(a.script_editor, "code -g {file}:{line}");
    a.look_speed = 1.5f; a.invert_y = true; a.fly_speed = 12.0f;
    a.snap_on = true; a.snap_move = 2.0f; a.snap_rotate = 45.0f; a.snap_scale = 0.25f; a.snap_world_grid = false;
    Config c;
    Config_Clear(&c);
    Prefs_Write(&a, &c);
    Prefs_Read(&b, &c);
    CHECK_EQ_INT(b.ui_scale, 150);
    CHECK_EQ_INT(b.font_px, 18);
    CHECK_EQ_INT(b.theme, THEME_LIGHT);
    CHECK_EQ_INT(b.autosave_seconds, 0);
    CHECK(strcmp(b.script_editor, a.script_editor) == 0);
    CHECK(b.invert_y);
    CHECK(b.look_speed > 1.49f && b.look_speed < 1.51f);
    CHECK(b.fly_speed > 11.9f && b.fly_speed < 12.1f);
    CHECK(b.snap_on && !b.snap_world_grid);
    CHECK(b.snap_move > 1.99f && b.snap_move < 2.01f);
    CHECK(b.snap_rotate > 44.9f && b.snap_rotate < 45.1f);
    CHECK(b.snap_scale > 0.24f && b.snap_scale < 0.26f);
}

TEST(bad_values) {
    Config c;
    Config_Clear(&c);
    Config_Set(&c, "ui_scale", "900");
    Config_Set(&c, "font_size", "big");
    Config_Set(&c, "theme", "neon");
    EditorPrefs p;
    Prefs_Read(&p, &c);
    CHECK_EQ_INT(p.ui_scale, 200);
    CHECK_EQ_INT(p.font_px, 13);
    CHECK_EQ_INT(p.theme, THEME_CATPPUCCIN);
    CHECK_EQ_INT(p.autosave_seconds, 120);
}

int main(void) {
    RUN(round_trip);
    RUN(bad_values);
    return TEST_RESULT();
}
