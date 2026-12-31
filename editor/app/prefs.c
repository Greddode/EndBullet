#include "app/prefs.h"
#include <stdio.h>
#include <string.h>

static EditorPrefs prefs = { 100, 13, THEME_CATPPUCCIN, 120, "", 1.0f, false, 30.0f, false, 0.5f, 15.0f, 0.1f, true, true };
static const char *theme_names[THEME_COUNT] = { "dark", "darker", "light", "catppuccin", "dracula" };

EditorPrefs *Prefs(void) { return &prefs; }

void Prefs_Defaults(EditorPrefs *p) {
    *p = (EditorPrefs){ 100, 13, THEME_CATPPUCCIN, 120, "", 1.0f, false, 30.0f, false, 0.5f, 15.0f, 0.1f, true, true };
}

const char *Prefs_ThemeName(EditorTheme t) { return t >= 0 && t < THEME_COUNT ? theme_names[t] : theme_names[0]; }

void Prefs_Read(EditorPrefs *p, const Config *c) {
    EditorPrefs d;
    Prefs_Defaults(&d);
    p->ui_scale = Config_GetInt(c, "ui_scale", d.ui_scale, 75, 200);
    p->font_px = Config_GetInt(c, "font_size", d.font_px, 10, 22);
    const char *theme = Config_Get(c, "theme", theme_names[0]);
    p->theme = d.theme;
    for (int i = 0; i < THEME_COUNT; i++) if (strcmp(theme, theme_names[i]) == 0) p->theme = (EditorTheme)i;
    p->autosave_seconds = Config_GetInt(c, "autosave_seconds", d.autosave_seconds, 0, 3600);
    snprintf(p->script_editor, sizeof p->script_editor, "%s", Config_Get(c, "script_editor", ""));
    p->look_speed = Config_GetFloat(c, "look_speed", d.look_speed, 0.1f, 5.0f);
    p->invert_y = Config_GetBool(c, "invert_y", d.invert_y);
    p->fly_speed = Config_GetFloat(c, "fly_speed", d.fly_speed, 2.0f, 600.0f);
    p->snap_on = Config_GetBool(c, "snap_on", d.snap_on);
    p->snap_move = Config_GetFloat(c, "snap_move", d.snap_move, 0.01f, 100.0f);
    p->snap_rotate = Config_GetFloat(c, "snap_rotate", d.snap_rotate, 1.0f, 180.0f);
    p->snap_scale = Config_GetFloat(c, "snap_scale", d.snap_scale, 0.01f, 10.0f);
    p->snap_world_grid = Config_GetBool(c, "snap_world_grid", d.snap_world_grid);
    p->dedicated_gpu = Config_GetBool(c, "dedicated_gpu", d.dedicated_gpu);
}

void Prefs_Write(const EditorPrefs *p, Config *c) {
    Config_SetInt(c, "ui_scale", p->ui_scale);
    Config_SetInt(c, "font_size", p->font_px);
    Config_Set(c, "theme", Prefs_ThemeName(p->theme));
    Config_SetInt(c, "autosave_seconds", p->autosave_seconds);
    Config_Set(c, "script_editor", p->script_editor);
    Config_SetFloat(c, "look_speed", p->look_speed);
    Config_SetBool(c, "invert_y", p->invert_y);
    Config_SetFloat(c, "fly_speed", p->fly_speed);
    Config_SetBool(c, "snap_on", p->snap_on);
    Config_SetFloat(c, "snap_move", p->snap_move);
    Config_SetFloat(c, "snap_rotate", p->snap_rotate);
    Config_SetFloat(c, "snap_scale", p->snap_scale);
    Config_SetBool(c, "snap_world_grid", p->snap_world_grid);
    Config_SetBool(c, "dedicated_gpu", p->dedicated_gpu);
}
