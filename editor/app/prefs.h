#ifndef EDITOR_PREFS_H
#define EDITOR_PREFS_H
// The editor's own settings (editor.cfg), as one struct: what the Settings window edits.
// Read fills it from the file's keys with safe fallbacks; Write puts it back.
#include "engine/config.h"
#include <stdbool.h>

typedef enum { THEME_DARK, THEME_DARKER, THEME_LIGHT, THEME_CATPPUCCIN, THEME_DRACULA, THEME_COUNT } EditorTheme;

typedef struct {
    int         ui_scale;          // percent of the screen's own scale, 75..200
    int         font_px;           // 11..22
    EditorTheme theme;
    int         autosave_seconds;  // 0: off
    char        script_editor[CONFIG_VALUE_MAX];   // "" = the built-in editor, "system" = the system's program
    float       look_speed;        // mouse look, 1 = default
    bool        invert_y;          // mouse look
    float       fly_speed;         // m/s the camera starts at
    bool        snap_on;           // the gizmo snaps (Ctrl flips it for one drag)
    float       snap_move;         // metres
    float       snap_rotate;       // degrees
    float       snap_scale;        // a factor step
    bool        snap_world_grid;   // moves land on the world's grid, not steps from where they began
    bool        dedicated_gpu;     // ask for the dedicated GPU on laptops with two; read before the window opens
} EditorPrefs;

EditorPrefs *Prefs(void);
void Prefs_Defaults(EditorPrefs *p);
void Prefs_Read(EditorPrefs *p, const Config *c);
void Prefs_Write(const EditorPrefs *p, Config *c);
const char *Prefs_ThemeName(EditorTheme t);
#endif
