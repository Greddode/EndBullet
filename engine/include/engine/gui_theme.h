#ifndef ENGINE_GUI_THEME_H
#define ENGINE_GUI_THEME_H
// Themes (.theme files): how every widget of a UI looks, in one place (gui.h).
// A .theme is JSON written through reflection (reflect.h), so the editor's inspector edits
// it like a component. A Canvas names one; its widgets then take their colours, boxes and
// font from it instead of their own fields (a widget with a Style component keeps what the
// Style says). ListBox, Dropdown, Tabs and ScrollBox have no colours of their own and always
// use a theme (the built-in one when the canvas names none).
//
// Each style is a box: a flat fill with a border and rounded corners, or, when 'texture' is
// set, a nine-patch picture (the four patch_* are the corners' size in the picture, in
// pixels; the corners keep their shape, the edges and middle stretch).
#include "engine/reflect.h"
#include <raylib.h>
#include <stdbool.h>

#define THEME_EXT ".theme"

typedef struct {
    Color  fill, border;
    float  border_width;       // units
    float  radius;             // units
    char   texture[128];       // nine-patch picture ("" = the flat box)
    float  patch_left, patch_top, patch_right, patch_bottom;   // pixels in the picture
    Color  tint;               // multiplies the picture
} ThemeStyle;

typedef struct {
    char   font[128];          // .ttf/.otf ("" = built-in)
    float  font_size;          // the size new text starts at (widgets keep their own size unless themed)
    Color  text, text_dim, text_selected, accent;
    ThemeStyle panel, popup;
    ThemeStyle button, button_hover, button_pressed, button_disabled;
    ThemeStyle field, field_focus;                 // text boxes, dropdowns, list boxes
    ThemeStyle check_box, slider_track, slider_fill, slider_grab, progress_back, progress_fill;
    ThemeStyle item_hover, item_selected;          // list and dropdown rows
    ThemeStyle tab, tab_active;
    ThemeStyle scroll_track, scroll_grab;
    ThemeStyle focus;                              // the ring round the element navigation is on
} Theme;

extern EB_DATA const TypeInfo ThemeStyleType, ThemeType;     // "ThemeStyle", "Theme"

void Theme_Defaults(Theme *t);                    // the built-in dark look
bool Theme_Load(Theme *t, const char *path);      // through vfs.h; missing fields keep the defaults
bool Theme_Save(const Theme *t, const char *path);
// The theme for a path (project-relative, or "" for the built-in one): loaded once, loaded
// again when the file changes. Never NULL.
const Theme *Gui_Theme(const char *path);
#endif
