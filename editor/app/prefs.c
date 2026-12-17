#include "app/prefs.h"
#include <stdio.h>
#include <string.h>

static EditorPrefs prefs = { 100, 15, THEME_DARK, 120, "", 1.0f, false, 30.0f };
static const char *theme_names[THEME_COUNT] = { "dark", "darker", "light" };

EditorPrefs *Prefs(void) { return &prefs; }

void Prefs_Defaults(EditorPrefs *p) {
    *p = (EditorPrefs){ 100, 15, THEME_DARK, 120, "", 1.0f, false, 30.0f };
}

const char *Prefs_ThemeName(EditorTheme t) { return t >= 0 && t < THEME_COUNT ? theme_names[t] : theme_names[0]; }

void Prefs_Read(EditorPrefs *p, const Config *c) {
    EditorPrefs d;
    Prefs_Defaults(&d);
    p->ui_scale = Config_GetInt(c, "ui_scale", d.ui_scale, 75, 200);
    p->font_px = Config_GetInt(c, "font_size", d.font_px, 11, 22);
    const char *theme = Config_Get(c, "theme", theme_names[0]);
    p->theme = d.theme;
    for (int i = 0; i < THEME_COUNT; i++) if (strcmp(theme, theme_names[i]) == 0) p->theme = (EditorTheme)i;
    p->autosave_seconds = Config_GetInt(c, "autosave_seconds", d.autosave_seconds, 0, 3600);
    snprintf(p->script_editor, sizeof p->script_editor, "%s", Config_Get(c, "script_editor", ""));
    p->look_speed = Config_GetFloat(c, "look_speed", d.look_speed, 0.1f, 5.0f);
    p->invert_y = Config_GetBool(c, "invert_y", d.invert_y);
    p->fly_speed = Config_GetFloat(c, "fly_speed", d.fly_speed, 2.0f, 600.0f);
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
}
