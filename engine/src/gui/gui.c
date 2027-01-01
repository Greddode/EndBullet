#include "engine/input.h"
#include "engine/gui.h"
#include "engine/scene.h"
#include "gui/gui_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The UI's components, layout, input and events (gui.h). Drawing, fonts and pictures are
// gui_draw.c's; the Lua side is gui_lua.c's.

// ---------- Component descriptions ----------

static const char *const stretch_names[] = { "Scale", "Pixels" };
static const char *const mouse_names[]   = { "Stop", "Pass", "Ignore" };
static const char *const align_names[]   = { "Begin", "Center", "End" };
static const char *const halign_names[]  = { "Left", "Center", "Right" };
static const char *const valign_names[]  = { "Top", "Center", "Bottom" };
static const char *const image_names[]   = { "Scale", "Keep aspect", "Cover", "Tile", "Center", "Nine-patch" };
static const char *const ease_names[]    = { "Linear", "In quad", "Out quad", "In-out quad", "In cubic", "Out cubic", "In-out cubic", "In sine", "Out sine", "In-out sine", "Out back", "Out bounce", "Out elastic" };
static const char *const loop_names[]    = { "Once", "Loop", "Ping-pong" };
static const char *const layout_names[]  = { "Column", "Row", "Grid", "Center", "Margin" };

static const FieldInfo canvas_fields[] = {
    REFLECT_FIELD(CCanvas, size, FIELD_VEC2, .min = 1, .max = 16384, .step = 1, .tooltip = "The screen size it is designed at"),
    REFLECT_FIELD(CCanvas, stretch, FIELD_ENUM, .enum_names = stretch_names, .enum_count = 2,
                  .tooltip = "Scale: fits the window, keeping its shape (the spare room goes to the longer side). Pixels: one unit is one pixel"),
    REFLECT_FIELD(CCanvas, layer, FIELD_I32, .min = -100, .max = 100, .tooltip = "Higher layers are drawn on top"),
    REFLECT_FIELD(CCanvas, visible, FIELD_BOOL),
    REFLECT_FIELD(CCanvas, theme, FIELD_ASSET, .tooltip = "A .theme file: the look of every widget under this canvas (empty: each widget's own colours)"),
    REFLECT_FIELD(CCanvas, strings, FIELD_ASSET, .tooltip = "A .csv string table for Localize (key, then a column per language)"),
    REFLECT_FIELD(CCanvas, navigate, FIELD_BOOL, .tooltip = "Arrow keys, Tab and the gamepad d-pad move the focus between its widgets; Enter / A presses"),
};
static const FieldInfo control_fields[] = {
    REFLECT_FIELD(CControl, anchor_left,   FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .tooltip = "Its left edge follows this fraction of the parent's width (0 left, 1 right)"),
    REFLECT_FIELD(CControl, anchor_top,    FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .tooltip = "Its top edge follows this fraction of the parent's height (0 top, 1 bottom)"),
    REFLECT_FIELD(CControl, anchor_right,  FIELD_F32, .min = 0, .max = 1, .step = 0.01f),
    REFLECT_FIELD(CControl, anchor_bottom, FIELD_F32, .min = 0, .max = 1, .step = 0.01f),
    REFLECT_FIELD(CControl, offset_left,   FIELD_F32, .step = 1, .tooltip = "Units from its anchor"),
    REFLECT_FIELD(CControl, offset_top,    FIELD_F32, .step = 1),
    REFLECT_FIELD(CControl, offset_right,  FIELD_F32, .step = 1),
    REFLECT_FIELD(CControl, offset_bottom, FIELD_F32, .step = 1),
    REFLECT_FIELD(CControl, min_size, FIELD_VEC2, .min = 0, .max = 16384, .step = 1, .tooltip = "Never smaller than this"),
    REFLECT_FIELD(CControl, visible, FIELD_BOOL),
    REFLECT_FIELD(CControl, expand, FIELD_BOOL, .tooltip = "In a Container's row or column: takes a share of the spare room"),
    REFLECT_FIELD(CControl, clip, FIELD_BOOL, .tooltip = "Draws what is under it only inside it"),
    REFLECT_FIELD(CControl, mouse, FIELD_ENUM, .enum_names = mouse_names, .enum_count = 3,
                  .tooltip = "Stop: takes clicks (the game does not get them). Pass: reacts, and the game gets them too. Ignore: clicks go through"),
    REFLECT_FIELD(CControl, modulate, FIELD_COLOR, .tooltip = "Tints it and everything under it; alpha fades"),
    REFLECT_FIELD(CControl, rect, FIELD_VEC4, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const FieldInfo panel_fields[] = {
    REFLECT_FIELD(CPanel, color, FIELD_COLOR),
    REFLECT_FIELD(CPanel, border_color, FIELD_COLOR),
    REFLECT_FIELD(CPanel, border, FIELD_F32, .min = 0, .max = 32, .step = 0.5f, .tooltip = "Border width, units"),
    REFLECT_FIELD(CPanel, radius, FIELD_F32, .min = 0, .max = 256, .step = 0.5f, .tooltip = "Rounded corners, units"),
};
static const FieldInfo label_fields[] = {
    REFLECT_FIELD(CLabel, text, FIELD_STRING, .drawer = "multiline", .tooltip = "Type \\n for a new line"),
    REFLECT_FIELD(CLabel, font, FIELD_ASSET, .tooltip = "A .ttf or .otf file (empty: the built-in font)"),
    REFLECT_FIELD(CLabel, size, FIELD_F32, .min = 4, .max = 256, .step = 0.5f, .tooltip = "Text height, units"),
    REFLECT_FIELD(CLabel, color, FIELD_COLOR),
    REFLECT_FIELD(CLabel, align, FIELD_ENUM, .enum_names = halign_names, .enum_count = 3),
    REFLECT_FIELD(CLabel, valign, FIELD_ENUM, .enum_names = valign_names, .enum_count = 3),
    REFLECT_FIELD(CLabel, wrap, FIELD_BOOL, .tooltip = "Breaks lines to fit its width"),
    REFLECT_FIELD(CLabel, shadow, FIELD_BOOL, .tooltip = "A dark copy behind the text, to read over anything"),
    REFLECT_FIELD(CLabel, rich, FIELD_BOOL, .tooltip = "Tags in the text: [b] [u] [s] [color=#rrggbb] [size=1.5] [img=path]; [[ is a plain ["),
};
static const FieldInfo image_fields[] = {
    REFLECT_FIELD(CImage, path, FIELD_ASSET, .tooltip = "A picture: .png, .jpg, .bmp, .tga"),
    REFLECT_FIELD(CImage, tint, FIELD_COLOR),
    REFLECT_FIELD(CImage, stretch, FIELD_ENUM, .enum_names = image_names, .enum_count = 6,
                  .tooltip = "Scale: fills it. Keep aspect: fits inside. Cover: fills it, cropping. Tile: repeats. Center: as it is. Nine-patch: corners keep their size, edges and middle stretch"),
    REFLECT_FIELD(CImage, patch_left, FIELD_F32, .min = 0, .max = 4096, .step = 1, .visible_if = "stretch==Nine-patch", .tooltip = "The corners' size in the picture, pixels"),
    REFLECT_FIELD(CImage, patch_top, FIELD_F32, .min = 0, .max = 4096, .step = 1, .visible_if = "stretch==Nine-patch"),
    REFLECT_FIELD(CImage, patch_right, FIELD_F32, .min = 0, .max = 4096, .step = 1, .visible_if = "stretch==Nine-patch"),
    REFLECT_FIELD(CImage, patch_bottom, FIELD_F32, .min = 0, .max = 4096, .step = 1, .visible_if = "stretch==Nine-patch"),
};
static const FieldInfo button_fields[] = {
    REFLECT_FIELD(CButton, text, FIELD_STRING),
    REFLECT_FIELD(CButton, font, FIELD_ASSET),
    REFLECT_FIELD(CButton, size, FIELD_F32, .min = 4, .max = 256, .step = 0.5f),
    REFLECT_FIELD(CButton, text_color, FIELD_COLOR),
    REFLECT_FIELD(CButton, color, FIELD_COLOR),
    REFLECT_FIELD(CButton, hover_color, FIELD_COLOR),
    REFLECT_FIELD(CButton, pressed_color, FIELD_COLOR),
    REFLECT_FIELD(CButton, radius, FIELD_F32, .min = 0, .max = 256, .step = 0.5f),
    REFLECT_FIELD(CButton, disabled, FIELD_BOOL),
    REFLECT_FIELD(CButton, toggle, FIELD_BOOL, .tooltip = "Stays down when pressed, until pressed again"),
    REFLECT_FIELD(CButton, on, FIELD_BOOL, .visible_if = "toggle", .tooltip = "Down"),
    REFLECT_FIELD(CButton, hovered, FIELD_BOOL, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CButton, held, FIELD_BOOL, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const FieldInfo textbox_fields[] = {
    REFLECT_FIELD(CTextBox, text, FIELD_STRING),
    REFLECT_FIELD(CTextBox, placeholder, FIELD_STRING, .tooltip = "Shown, dimmed, while it is empty"),
    REFLECT_FIELD(CTextBox, font, FIELD_ASSET),
    REFLECT_FIELD(CTextBox, size, FIELD_F32, .min = 4, .max = 256, .step = 0.5f),
    REFLECT_FIELD(CTextBox, text_color, FIELD_COLOR),
    REFLECT_FIELD(CTextBox, color, FIELD_COLOR),
    REFLECT_FIELD(CTextBox, border_color, FIELD_COLOR),
    REFLECT_FIELD(CTextBox, max_length, FIELD_I32, .min = 0, .max = 255, .tooltip = "Characters (0: as many as fit)"),
    REFLECT_FIELD(CTextBox, secret, FIELD_BOOL, .tooltip = "Shows * for each character"),
    REFLECT_FIELD(CTextBox, editable, FIELD_BOOL),
    REFLECT_FIELD(CTextBox, focused, FIELD_BOOL, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const FieldInfo checkbox_fields[] = {
    REFLECT_FIELD(CCheckBox, text, FIELD_STRING),
    REFLECT_FIELD(CCheckBox, font, FIELD_ASSET),
    REFLECT_FIELD(CCheckBox, size, FIELD_F32, .min = 4, .max = 256, .step = 0.5f),
    REFLECT_FIELD(CCheckBox, text_color, FIELD_COLOR),
    REFLECT_FIELD(CCheckBox, box_color, FIELD_COLOR),
    REFLECT_FIELD(CCheckBox, check_color, FIELD_COLOR),
    REFLECT_FIELD(CCheckBox, checked, FIELD_BOOL),
    REFLECT_FIELD(CCheckBox, disabled, FIELD_BOOL),
};
static const FieldInfo slider_fields[] = {
    REFLECT_FIELD(CSlider, value, FIELD_F32, .step = 0.01f),
    REFLECT_FIELD(CSlider, min, FIELD_F32, .step = 0.1f),
    REFLECT_FIELD(CSlider, max, FIELD_F32, .step = 0.1f),
    REFLECT_FIELD(CSlider, step, FIELD_F32, .min = 0, .max = 1000, .step = 0.01f, .tooltip = "Values snap to this (0: any value)"),
    REFLECT_FIELD(CSlider, track_color, FIELD_COLOR),
    REFLECT_FIELD(CSlider, fill_color, FIELD_COLOR),
    REFLECT_FIELD(CSlider, grab_color, FIELD_COLOR),
    REFLECT_FIELD(CSlider, disabled, FIELD_BOOL),
};
static const FieldInfo progress_fields[] = {
    REFLECT_FIELD(CProgressBar, value, FIELD_F32, .step = 0.01f),
    REFLECT_FIELD(CProgressBar, min, FIELD_F32, .step = 0.1f),
    REFLECT_FIELD(CProgressBar, max, FIELD_F32, .step = 0.1f),
    REFLECT_FIELD(CProgressBar, back_color, FIELD_COLOR),
    REFLECT_FIELD(CProgressBar, fill_color, FIELD_COLOR),
    REFLECT_FIELD(CProgressBar, text_color, FIELD_COLOR, .visible_if = "show_percent"),
    REFLECT_FIELD(CProgressBar, size, FIELD_F32, .min = 4, .max = 256, .step = 0.5f, .visible_if = "show_percent"),
    REFLECT_FIELD(CProgressBar, show_percent, FIELD_BOOL),
};
static const FieldInfo container_fields[] = {
    REFLECT_FIELD(CContainer, layout, FIELD_ENUM, .enum_names = layout_names, .enum_count = 5,
                  .tooltip = "Column: one under another. Row: side by side. Grid: rows of columns. Center: each in the middle. Margin: each fills it, inset by the padding"),
    REFLECT_FIELD(CContainer, separation, FIELD_F32, .min = 0, .max = 512, .step = 1, .visible_if = "layout==Column|Row|Grid"),
    REFLECT_FIELD(CContainer, columns, FIELD_I32, .min = 1, .max = 64, .visible_if = "layout==Grid"),
    REFLECT_FIELD(CContainer, align, FIELD_ENUM, .enum_names = align_names, .enum_count = 3, .visible_if = "layout==Column|Row",
                  .tooltip = "Where the children go when they do not fill it (none of them expands)"),
    REFLECT_FIELD(CContainer, padding_left, FIELD_F32, .min = 0, .max = 4096, .step = 1),
    REFLECT_FIELD(CContainer, padding_top, FIELD_F32, .min = 0, .max = 4096, .step = 1),
    REFLECT_FIELD(CContainer, padding_right, FIELD_F32, .min = 0, .max = 4096, .step = 1),
    REFLECT_FIELD(CContainer, padding_bottom, FIELD_F32, .min = 0, .max = 4096, .step = 1),
};

static const FieldInfo style_fields[] = {
    REFLECT_FIELD(CStyle, own_colors, FIELD_BOOL, .tooltip = "Keep this widget's own colours instead of the theme's"),
    REFLECT_FIELD(CStyle, own_font, FIELD_BOOL, .tooltip = "Keep this widget's own font instead of the theme's"),
    REFLECT_FIELD(CStyle, own_boxes, FIELD_BOOL, .tooltip = "Keep this widget's own radius and border instead of the theme's boxes (and nine-patch pictures)"),
};
static const FieldInfo scrollbox_fields[] = {
    REFLECT_FIELD(CScrollBox, vertical, FIELD_BOOL, .tooltip = "Scrolls up and down when what it holds is taller"),
    REFLECT_FIELD(CScrollBox, horizontal, FIELD_BOOL, .tooltip = "Scrolls sideways when what it holds is wider"),
    REFLECT_FIELD(CScrollBox, scroll_x, FIELD_F32, .min = 0, .max = 1000000, .step = 1),
    REFLECT_FIELD(CScrollBox, scroll_y, FIELD_F32, .min = 0, .max = 1000000, .step = 1),
    REFLECT_FIELD(CScrollBox, bar_width, FIELD_F32, .min = 2, .max = 64, .step = 1),
    REFLECT_FIELD(CScrollBox, content, FIELD_VEC2, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const FieldInfo listbox_fields[] = {
    REFLECT_FIELD(CListBox, items, FIELD_STRING, .drawer = "multiline", .tooltip = "One item per line"),
    REFLECT_FIELD(CListBox, font, FIELD_ASSET),
    REFLECT_FIELD(CListBox, size, FIELD_F32, .min = 4, .max = 256, .step = 0.5f),
    REFLECT_FIELD(CListBox, item_height, FIELD_F32, .min = 4, .max = 256, .step = 1),
    REFLECT_FIELD(CListBox, selected, FIELD_I32, .min = -1, .max = 100000, .tooltip = "The picked line, from 0 (-1: none); on_selected(self, index)"),
    REFLECT_FIELD(CListBox, scroll_y, FIELD_F32, .min = 0, .max = 1000000, .step = 1),
    REFLECT_FIELD(CListBox, wrap_select, FIELD_BOOL, .tooltip = "Up from the first line goes to the last (keyboard)"),
};
static const FieldInfo dropdown_fields[] = {
    REFLECT_FIELD(CDropdown, items, FIELD_STRING, .drawer = "multiline", .tooltip = "One choice per line"),
    REFLECT_FIELD(CDropdown, font, FIELD_ASSET),
    REFLECT_FIELD(CDropdown, placeholder, FIELD_STRING, .tooltip = "Shown while nothing is picked"),
    REFLECT_FIELD(CDropdown, size, FIELD_F32, .min = 4, .max = 256, .step = 0.5f),
    REFLECT_FIELD(CDropdown, item_height, FIELD_F32, .min = 4, .max = 256, .step = 1),
    REFLECT_FIELD(CDropdown, selected, FIELD_I32, .min = -1, .max = 100000, .tooltip = "The picked choice, from 0 (-1: none); on_selected(self, index)"),
    REFLECT_FIELD(CDropdown, max_rows, FIELD_I32, .min = 1, .max = 64, .tooltip = "The open list shows this many choices, then scrolls"),
    REFLECT_FIELD(CDropdown, scroll_y, FIELD_F32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CDropdown, open, FIELD_BOOL, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const FieldInfo tabs_fields[] = {
    REFLECT_FIELD(CTabs, titles, FIELD_STRING, .drawer = "multiline", .tooltip = "One title per line; the children are the pages, in the same order"),
    REFLECT_FIELD(CTabs, font, FIELD_ASSET),
    REFLECT_FIELD(CTabs, size, FIELD_F32, .min = 4, .max = 256, .step = 0.5f),
    REFLECT_FIELD(CTabs, bar_height, FIELD_F32, .min = 8, .max = 256, .step = 1),
    REFLECT_FIELD(CTabs, current, FIELD_I32, .min = 0, .max = 1000, .tooltip = "The page showing; on_selected(self, index)"),
};
static const FieldInfo focus_fields[] = {
    REFLECT_FIELD(CFocus, skip, FIELD_BOOL, .tooltip = "Navigation never stops here"),
    REFLECT_FIELD(CFocus, up, FIELD_ENTITY, .tooltip = "Where the up key goes from here (none: the nearest one above)"),
    REFLECT_FIELD(CFocus, down, FIELD_ENTITY),
    REFLECT_FIELD(CFocus, left, FIELD_ENTITY),
    REFLECT_FIELD(CFocus, right, FIELD_ENTITY),
};
static const FieldInfo tween_fields[] = {
    REFLECT_FIELD(CTween, target, FIELD_ENTITY, .tooltip = "Whose number it moves (none: this entity)"),
    REFLECT_FIELD(CTween, property, FIELD_STRING, .tooltip = "Component.field, e.g. Control.offset_left, Control.modulate.a (a colour takes .r .g .b .a, a vector .x .y .z)"),
    REFLECT_FIELD(CTween, from_current, FIELD_BOOL, .tooltip = "Starts from the number's value when it begins"),
    REFLECT_FIELD(CTween, from, FIELD_F32, .visible_if = "!from_current"),
    REFLECT_FIELD(CTween, to, FIELD_F32),
    REFLECT_FIELD(CTween, duration, FIELD_F32, .min = 0, .max = 3600, .step = 0.05f, .tooltip = "Seconds"),
    REFLECT_FIELD(CTween, delay, FIELD_F32, .min = 0, .max = 3600, .step = 0.05f),
    REFLECT_FIELD(CTween, ease, FIELD_ENUM, .enum_names = ease_names, .enum_count = 13),
    REFLECT_FIELD(CTween, loop, FIELD_ENUM, .enum_names = loop_names, .enum_count = 3),
    REFLECT_FIELD(CTween, playing, FIELD_BOOL),
    REFLECT_FIELD(CTween, remove_when_done, FIELD_BOOL, .tooltip = "The entity goes away when it ends (what UI.tween makes)"),
    REFLECT_FIELD(CTween, time, FIELD_F32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CTween, started, FIELD_BOOL, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const FieldInfo localize_fields[] = {
    REFLECT_FIELD(CLocalize, key, FIELD_STRING, .tooltip = "The string table row that gives this element's text, in the language chosen"),
    REFLECT_FIELD(CLocalize, applied, FIELD_I32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};

#define WHITE_C { 255, 255, 255, 255 }
static const CCanvas canvas_defaults = { .size = { 1280, 720 }, .stretch = GUI_STRETCH_SCALE, .layer = 0, .visible = true };
static const CControl control_defaults = { .anchor_left = 0, .offset_right = 100, .offset_bottom = 40,
                                           .visible = true, .mouse = GUI_MOUSE_STOP, .modulate = WHITE_C };
static const CPanel panel_defaults = { { 24, 28, 36, 220 }, { 255, 255, 255, 40 }, 1, 6 };
static const CLabel label_defaults = { .text = "Text", .size = 20, .color = WHITE_C };
static const CImage image_defaults = { .tint = WHITE_C, .stretch = GUI_IMAGE_KEEP_ASPECT };
static const CButton button_defaults = { .text = "Button", .size = 18, .text_color = WHITE_C, .color = { 52, 60, 76, 255 },
                                         .hover_color = { 66, 78, 100, 255 }, .pressed_color = { 38, 44, 56, 255 }, .radius = 5 };
static const CTextBox textbox_defaults = { .placeholder = "Type here", .size = 18, .text_color = WHITE_C, .color = { 20, 23, 30, 230 },
                                           .border_color = { 90, 100, 120, 255 }, .editable = true };
static const CCheckBox checkbox_defaults = { .text = "Check box", .size = 18, .text_color = WHITE_C, .box_color = { 20, 23, 30, 230 },
                                             .check_color = { 110, 170, 255, 255 } };
static const CSlider slider_defaults = { .value = 0.5f, .min = 0, .max = 1, .track_color = { 20, 23, 30, 230 },
                                         .fill_color = { 80, 140, 230, 255 }, .grab_color = { 230, 235, 245, 255 } };
static const CProgressBar progress_defaults = { .value = 0.5f, .min = 0, .max = 1, .back_color = { 20, 23, 30, 230 },
                                                .fill_color = { 80, 170, 100, 255 }, .text_color = WHITE_C, .size = 16, .show_percent = true };
static const CStyle style_defaults = { 0 };
static const CScrollBox scrollbox_defaults = { .vertical = true, .bar_width = 8 };
static const CListBox listbox_defaults = { .items = "Item 1\nItem 2\nItem 3", .size = 18, .item_height = 28, .selected = -1 };
static const CDropdown dropdown_defaults = { .items = "Option 1\nOption 2\nOption 3", .placeholder = "Choose...", .size = 18, .item_height = 28, .selected = -1, .max_rows = 8 };
static const CTabs tabs_defaults = { .titles = "Tab 1\nTab 2", .size = 18, .bar_height = 34 };
static const FieldInfo datatable_fields[] = {
    REFLECT_FIELD(CDataTable, columns, FIELD_STRING, .drawer = "multiline", .tooltip = "One column per line: Title:width"),
    REFLECT_FIELD(CDataTable, font, FIELD_ASSET),
    REFLECT_FIELD(CDataTable, size, FIELD_F32, .min = 4, .max = 256, .step = 0.5f),
    REFLECT_FIELD(CDataTable, row_height, FIELD_F32, .min = 4, .max = 256, .step = 1),
    REFLECT_FIELD(CDataTable, header_height, FIELD_F32, .min = 0, .max = 256, .step = 1, .tooltip = "0: no title row"),
    REFLECT_FIELD(CDataTable, row_count, FIELD_I32, .min = 0, .max = 100000000, .tooltip = "How many rows the game has; set it with UI.set_row_count"),
    REFLECT_FIELD(CDataTable, selected, FIELD_I32, .min = -1, .max = 100000000, .tooltip = "The picked row (-1: none); on_selected(self, row)"),
    REFLECT_FIELD(CDataTable, scroll_y, FIELD_F32, .min = 0, .max = 1000000000, .step = 1),
    REFLECT_FIELD(CDataTable, sort_column, FIELD_I32, .min = -1, .max = 64),
    REFLECT_FIELD(CDataTable, sort_descending, FIELD_BOOL),
    REFLECT_FIELD(CDataTable, sortable, FIELD_BOOL, .tooltip = "Clicking a title sends on_sort(self, column); the game sorts"),
    REFLECT_FIELD(CDataTable, view_first, FIELD_I32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CDataTable, view_count, FIELD_I32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const FieldInfo nodeview_fields[] = {
    REFLECT_FIELD(CNodeView, pan_x, FIELD_F32, .step = 1),
    REFLECT_FIELD(CNodeView, pan_y, FIELD_F32, .step = 1),
    REFLECT_FIELD(CNodeView, zoom, FIELD_F32, .min = 0.05f, .max = 10, .step = 0.05f),
    REFLECT_FIELD(CNodeView, min_zoom, FIELD_F32, .min = 0.01f, .max = 10, .step = 0.05f),
    REFLECT_FIELD(CNodeView, max_zoom, FIELD_F32, .min = 0.01f, .max = 10, .step = 0.05f),
    REFLECT_FIELD(CNodeView, grid, FIELD_BOOL),
    REFLECT_FIELD(CNodeView, selected, FIELD_I32, .min = -1, .max = 100000000, .tooltip = "The picked node's id (-1: none); on_selected(self, id)"),
    REFLECT_FIELD(CNodeView, fit, FIELD_BOOL, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const FieldInfo linechart_fields[] = {
    REFLECT_FIELD(CLineChart, title, FIELD_STRING),
    REFLECT_FIELD(CLineChart, grid, FIELD_BOOL),
    REFLECT_FIELD(CLineChart, legend, FIELD_BOOL),
    REFLECT_FIELD(CLineChart, auto_range, FIELD_BOOL),
    REFLECT_FIELD(CLineChart, min_y, FIELD_F32, .step = 0.1f),
    REFLECT_FIELD(CLineChart, max_y, FIELD_F32, .step = 0.1f),
    REFLECT_FIELD(CLineChart, grid_lines, FIELD_I32, .min = 0, .max = 20),
};
static const CDataTable datatable_defaults = { .columns = "Name:200\nValue:100", .size = 16, .row_height = 26, .header_height = 30,
                                               .selected = -1, .sort_column = -1, .sortable = true };
static const CNodeView nodeview_defaults = { .zoom = 1, .min_zoom = 0.2f, .max_zoom = 3, .grid = true, .selected = -1 };
static const FieldInfo minimap_fields[] = {
    REFLECT_FIELD(CMinimap, background, FIELD_COLOR),
    REFLECT_FIELD(CMinimap, border_color, FIELD_COLOR),
    REFLECT_FIELD(CMinimap, camera_color, FIELD_COLOR),
    REFLECT_FIELD(CMinimap, show_fog, FIELD_BOOL, .tooltip = "Darken what the viewing team has not seen"),
    REFLECT_FIELD(CMinimap, show_camera, FIELD_BOOL, .tooltip = "Outline what the camera shows"),
    REFLECT_FIELD(CMinimap, jump_camera, FIELD_BOOL, .tooltip = "Clicking and dragging with the left button moves the camera there"),
    REFLECT_FIELD(CMinimap, click_x, FIELD_F32, .flags = FIELD_TRANSIENT | FIELD_READONLY),
    REFLECT_FIELD(CMinimap, click_z, FIELD_F32, .flags = FIELD_TRANSIENT | FIELD_READONLY),
    REFLECT_FIELD(CMinimap, click_button, FIELD_I32, .flags = FIELD_TRANSIENT | FIELD_READONLY),
};
static const CMinimap minimap_defaults = { .background = { 18, 22, 28, 255 }, .border_color = { 120, 130, 145, 255 }, .camera_color = { 255, 255, 255, 220 },
                                           .show_fog = true, .show_camera = true, .jump_camera = true };
static const CLineChart linechart_defaults = { .grid = true, .legend = true, .auto_range = true, .max_y = 1, .grid_lines = 4 };
static const CFocus focus_defaults = { 0 };
static const CTween tween_defaults = { .property = "Control.modulate.a", .to = 1, .duration = 1, .ease = GUI_EASE_OUT_QUAD, .playing = true, .from_current = true };
static const CLocalize localize_defaults = { 0 };
static const CContainer container_defaults = { .layout = GUI_LAYOUT_COLUMN, .separation = 6, .columns = 2 };

const TypeInfo CCanvasType  = REFLECT_NAMED_TYPE(CCanvas, "Canvas", canvas_fields, &canvas_defaults,
                                                  .tooltip = "The root of a UI: the screen size it is designed at, and how it scales");
const TypeInfo CControlType = REFLECT_NAMED_TYPE(CControl, "Control", control_fields, &control_defaults,
                                                  .tooltip = "A UI element's place: anchors (fractions of its parent) and offsets (units from them)");
const TypeInfo CPanelType   = REFLECT_NAMED_TYPE(CPanel, "Panel", panel_fields, &panel_defaults, .tooltip = "A box behind other elements");
const TypeInfo CLabelType   = REFLECT_NAMED_TYPE(CLabel, "Label", label_fields, &label_defaults, .tooltip = "Text on the screen");
const TypeInfo CImageType   = REFLECT_NAMED_TYPE(CImage, "Image", image_fields, &image_defaults, .tooltip = "A picture on the screen");
const TypeInfo CButtonType  = REFLECT_NAMED_TYPE(CButton, "Button", button_fields, &button_defaults,
                                                  .tooltip = "Calls on_pressed(self) on its script when clicked");
const TypeInfo CTextBoxType = REFLECT_NAMED_TYPE(CTextBox, "TextBox", textbox_fields, &textbox_defaults,
                                                  .tooltip = "A line of text the player types; on_text_changed(self, text), on_text_submitted(self, text) on Enter");
const TypeInfo CCheckBoxType = REFLECT_NAMED_TYPE(CCheckBox, "CheckBox", checkbox_fields, &checkbox_defaults,
                                                   .tooltip = "Ticked or not; on_toggled(self, on)");
const TypeInfo CSliderType  = REFLECT_NAMED_TYPE(CSlider, "Slider", slider_fields, &slider_defaults,
                                                  .tooltip = "A value dragged between min and max; on_value_changed(self, value)");
const TypeInfo CProgressBarType = REFLECT_NAMED_TYPE(CProgressBar, "ProgressBar", progress_fields, &progress_defaults,
                                                      .tooltip = "A value shown as a filled bar");
const TypeInfo CContainerType = REFLECT_NAMED_TYPE(CContainer, "Container", container_fields, &container_defaults,
                                                    .tooltip = "Places its children itself (their anchors are not used)");

const TypeInfo CStyleType = REFLECT_NAMED_TYPE(CStyle, "Style", style_fields, &style_defaults, .tooltip = "Which parts of a widget ignore the canvas's theme");
const TypeInfo CScrollBoxType = REFLECT_NAMED_TYPE(CScrollBox, "ScrollBox", scrollbox_fields, &scrollbox_defaults, .tooltip = "Shows part of a bigger child, with scroll bars and the wheel");
const TypeInfo CListBoxType = REFLECT_NAMED_TYPE(CListBox, "ListBox", listbox_fields, &listbox_defaults, .tooltip = "A scrolling list of lines; on_selected(self, index)");
const TypeInfo CDropdownType = REFLECT_NAMED_TYPE(CDropdown, "Dropdown", dropdown_fields, &dropdown_defaults, .tooltip = "A box that opens a list to pick from; on_selected(self, index)");
const TypeInfo CTabsType = REFLECT_NAMED_TYPE(CTabs, "Tabs", tabs_fields, &tabs_defaults, .tooltip = "Tab titles over pages: its children, one showing at a time");
const TypeInfo CDataTableType = REFLECT_NAMED_TYPE(CDataTable, "DataTable", datatable_fields, &datatable_defaults, .tooltip = "A table that asks the game for only the rows on screen; on_view, on_sort, on_selected");
const TypeInfo CNodeViewType = REFLECT_NAMED_TYPE(CNodeView, "NodeView", nodeview_fields, &nodeview_defaults, .tooltip = "Boxes joined by lines, panned and zoomed; the game gives the nodes (UI.set_nodes)");
const TypeInfo CLineChartType = REFLECT_NAMED_TYPE(CLineChart, "LineChart", linechart_fields, &linechart_defaults, .tooltip = "Lines of numbers over a grid; the game gives the values (UI.set_series)");
const TypeInfo CMinimapType = REFLECT_NAMED_TYPE(CMinimap, "Minimap", minimap_fields, &minimap_defaults, .tooltip = "The map from above: ground, fog, markers (MapIcon) and the camera; clicks move the camera; on_map_clicked");
const TypeInfo CFocusType = REFLECT_NAMED_TYPE(CFocus, "Focus", focus_fields, &focus_defaults, .tooltip = "Where keyboard / gamepad navigation goes from this widget");
const TypeInfo CTweenType = REFLECT_NAMED_TYPE(CTween, "Tween", tween_fields, &tween_defaults, .tooltip = "Moves one number (of this or another entity) from a value to another over time");
const TypeInfo CLocalizeType = REFLECT_NAMED_TYPE(CLocalize, "Localize", localize_fields, &localize_defaults, .tooltip = "This element's text comes from a string table, by key");

static const TypeInfo *const all_types[] = {
    &CCanvasType, &CControlType, &CPanelType, &CLabelType, &CImageType, &CButtonType, &CTextBoxType,
    &CCheckBoxType, &CSliderType, &CProgressBarType, &CContainerType, &CStyleType, &CScrollBoxType, &CListBoxType,
    &CDropdownType, &CTabsType, &CFocusType, &CTweenType, &CLocalizeType, &CDataTableType, &CNodeViewType, &CLineChartType, &CMinimapType,
};

void Gui_Register(World *world) {
    for (size_t i = 0; i < sizeof all_types / sizeof all_types[0]; i++) World_RegisterComponent(world, all_types[i]);
}

GuiIds Gui_Ids(const World *world) {
    GuiIds g;
    g.canvas    = World_FindComponent(world, "Canvas");
    g.control   = World_FindComponent(world, "Control");
    g.panel     = World_FindComponent(world, "Panel");
    g.label     = World_FindComponent(world, "Label");
    g.image     = World_FindComponent(world, "Image");
    g.button    = World_FindComponent(world, "Button");
    g.textbox   = World_FindComponent(world, "TextBox");
    g.checkbox  = World_FindComponent(world, "CheckBox");
    g.slider    = World_FindComponent(world, "Slider");
    g.progress  = World_FindComponent(world, "ProgressBar");
    g.container = World_FindComponent(world, "Container");
    g.style     = World_FindComponent(world, "Style");
    g.scrollbox = World_FindComponent(world, "ScrollBox");
    g.listbox   = World_FindComponent(world, "ListBox");
    g.dropdown  = World_FindComponent(world, "Dropdown");
    g.tabs      = World_FindComponent(world, "Tabs");
    g.focus     = World_FindComponent(world, "Focus");
    g.tween     = World_FindComponent(world, "Tween");
    g.localize  = World_FindComponent(world, "Localize");
    g.datatable = World_FindComponent(world, "DataTable");
    g.nodeview  = World_FindComponent(world, "NodeView");
    g.linechart = World_FindComponent(world, "LineChart");
    g.minimap   = World_FindComponent(world, "Minimap");
    g.hierarchy = World_FindComponent(world, "Hierarchy");
    g.name      = World_FindComponent(world, "Name");
    return g;
}

void *Gui_Get(const World *world, Entity entity, ComponentId id) {
    return id == COMPONENT_NONE ? NULL : World_GetRaw(world, entity, id);
}

// ---------- Creating elements ----------

static const char *const kind_names[GUI_KIND_COUNT] = {
    "Control", "Panel", "Label", "Image", "Button", "TextBox", "CheckBox", "Slider", "ProgressBar",
    "Column", "Row", "Grid", "Center", "Margin", "ScrollBox", "ListBox", "Dropdown", "Tabs", "DataTable", "NodeView", "LineChart", "Minimap",
};

const char *Gui_KindName(GuiKind k) { return k >= 0 && k < GUI_KIND_COUNT ? kind_names[k] : "?"; }

// A scene entity without a Transform: UI lives on the screen
static Entity bare(World *world, const char *name, Entity parent) {
    Entity entity = Scene_Create(world, name, parent);
    if (!entity) return ENTITY_NULL;
    World_Remove(world, entity, World_FindComponent(world, "Transform"));
    World_Remove(world, entity, World_FindComponent(world, "WorldTransform"));
    return entity;
}

static void *add(World *world, Entity entity, const TypeInfo *t) {
    void *p = World_AddRaw(world, entity, World_RegisterComponent(world, t));
    if (p) Reflect_SetDefaults(t, p);
    return p;
}

Entity Gui_CreateCanvas(World *world, const char *name, Entity parent) {
    Gui_Register(world);
    Entity entity = bare(world, name && name[0] ? name : "UI", parent);
    if (entity) add(world, entity, &CCanvasType);
    return entity;
}

static void rect_at(CControl *c, float x, float y, float wdt, float h) {
    c->anchor_left = c->anchor_top = c->anchor_right = c->anchor_bottom = 0;
    c->offset_left = x; c->offset_top = y; c->offset_right = x + wdt; c->offset_bottom = y + h;
}

Entity Gui_Create(World *world, GuiKind kind, const char *name, Entity parent) {
    if (kind < 0 || kind >= GUI_KIND_COUNT) return ENTITY_NULL;
    Gui_Register(world);
    Entity entity = bare(world, name && name[0] ? name : kind_names[kind], parent);
    if (!entity) return ENTITY_NULL;
    CControl *c = add(world, entity, &CControlType);
    if (!c) return entity;
    switch (kind) {
    case GUI_KIND_CONTROL: rect_at(c, 40, 40, 200, 120); c->mouse = GUI_MOUSE_IGNORE; break;
    case GUI_KIND_PANEL: rect_at(c, 40, 40, 320, 200); add(world, entity, &CPanelType); break;
    case GUI_KIND_LABEL: rect_at(c, 40, 40, 240, 32); c->mouse = GUI_MOUSE_IGNORE; add(world, entity, &CLabelType); break;
    case GUI_KIND_IMAGE: rect_at(c, 40, 40, 128, 128); c->mouse = GUI_MOUSE_IGNORE; add(world, entity, &CImageType); break;
    case GUI_KIND_BUTTON: rect_at(c, 40, 40, 160, 40); add(world, entity, &CButtonType); break;
    case GUI_KIND_TEXTBOX: rect_at(c, 40, 40, 240, 36); add(world, entity, &CTextBoxType); break;
    case GUI_KIND_CHECKBOX: rect_at(c, 40, 40, 200, 30); add(world, entity, &CCheckBoxType); break;
    case GUI_KIND_SLIDER: rect_at(c, 40, 40, 200, 24); add(world, entity, &CSliderType); break;
    case GUI_KIND_PROGRESSBAR: rect_at(c, 40, 40, 240, 24); c->mouse = GUI_MOUSE_IGNORE; add(world, entity, &CProgressBarType); break;
    case GUI_KIND_COLUMN: case GUI_KIND_ROW: case GUI_KIND_GRID: case GUI_KIND_CENTER: case GUI_KIND_MARGIN: {
        rect_at(c, 40, 40, 240, 200);
        c->mouse = GUI_MOUSE_IGNORE;
        CContainer *k = add(world, entity, &CContainerType);
        if (k) k->layout = kind == GUI_KIND_COLUMN ? GUI_LAYOUT_COLUMN : kind == GUI_KIND_ROW ? GUI_LAYOUT_ROW
                         : kind == GUI_KIND_GRID ? GUI_LAYOUT_GRID : kind == GUI_KIND_CENTER ? GUI_LAYOUT_CENTER : GUI_LAYOUT_MARGIN;
        if (k && kind == GUI_KIND_MARGIN) k->padding_left = k->padding_top = k->padding_right = k->padding_bottom = 12;
        break;
    }
    case GUI_KIND_SCROLLBOX: rect_at(c, 40, 40, 300, 200); c->mouse = GUI_MOUSE_PASS; c->clip = true; add(world, entity, &CScrollBoxType); break;
    case GUI_KIND_LISTBOX: rect_at(c, 40, 40, 240, 180); add(world, entity, &CListBoxType); break;
    case GUI_KIND_DROPDOWN: rect_at(c, 40, 40, 220, 36); add(world, entity, &CDropdownType); break;
    case GUI_KIND_TABS: rect_at(c, 40, 40, 420, 260); c->mouse = GUI_MOUSE_PASS; add(world, entity, &CTabsType); break;
    case GUI_KIND_DATATABLE: rect_at(c, 40, 40, 420, 260); c->clip = true; add(world, entity, &CDataTableType); break;
    case GUI_KIND_NODEVIEW: rect_at(c, 40, 40, 420, 300); c->clip = true; add(world, entity, &CNodeViewType); break;
    case GUI_KIND_LINECHART: rect_at(c, 40, 40, 420, 240); c->mouse = GUI_MOUSE_PASS; add(world, entity, &CLineChartType); break;
    case GUI_KIND_MINIMAP: rect_at(c, 40, 40, 200, 200); c->clip = true; add(world, entity, &CMinimapType); break;
    default: break;
    }
    return entity;
}

// ---------- Anchors ----------

static const char *const preset_names[GUI_PRESET_COUNT] = {
    "Top left", "Top right", "Bottom left", "Bottom right",
    "Center left", "Center top", "Center right", "Center bottom", "Center",
    "Left wide", "Top wide", "Right wide", "Bottom wide", "Vertical center wide", "Horizontal center wide", "Full rect",
};

const char *Gui_PresetName(GuiPreset p) { return p >= 0 && p < GUI_PRESET_COUNT ? preset_names[p] : "?"; }

Rectangle Gui_AnchoredRect(const CControl *c, Rectangle p) {
    float l = p.x + c->anchor_left * p.width + c->offset_left;
    float t = p.y + c->anchor_top * p.height + c->offset_top;
    float r = p.x + c->anchor_right * p.width + c->offset_right;
    float b = p.y + c->anchor_bottom * p.height + c->offset_bottom;
    return (Rectangle){ l, t, r - l, b - t };
}

void Gui_SetRect(CControl *c, Rectangle r, Rectangle p) {
    c->offset_left   = r.x - (p.x + c->anchor_left * p.width);
    c->offset_top    = r.y - (p.y + c->anchor_top * p.height);
    c->offset_right  = r.x + r.width - (p.x + c->anchor_right * p.width);
    c->offset_bottom = r.y + r.height - (p.y + c->anchor_bottom * p.height);
}

void Gui_SetAnchorsKeepRect(CControl *c, float l, float t, float r, float b, Rectangle p) {
    Rectangle now = Gui_AnchoredRect(c, p);
    c->anchor_left = l; c->anchor_top = t; c->anchor_right = r; c->anchor_bottom = b;
    Gui_SetRect(c, now, p);
}

void Gui_SetPreset(CControl *c, GuiPreset preset, Rectangle p, float m) {
    Rectangle now = Gui_AnchoredRect(c, p);
    float w = now.width > 0 ? now.width : 0, h = now.height > 0 ? now.height : 0;
    float al, at, ar, ab;               // anchors
    // Horizontal: 0 left, 1 centre, 2 right, 3 wide; the same for vertical
    int hx, vy;
    switch (preset) {
    case GUI_PRESET_TOP_LEFT:      hx = 0; vy = 0; break;
    case GUI_PRESET_TOP_RIGHT:     hx = 2; vy = 0; break;
    case GUI_PRESET_BOTTOM_LEFT:   hx = 0; vy = 2; break;
    case GUI_PRESET_BOTTOM_RIGHT:  hx = 2; vy = 2; break;
    case GUI_PRESET_CENTER_LEFT:   hx = 0; vy = 1; break;
    case GUI_PRESET_CENTER_TOP:    hx = 1; vy = 0; break;
    case GUI_PRESET_CENTER_RIGHT:  hx = 2; vy = 1; break;
    case GUI_PRESET_CENTER_BOTTOM: hx = 1; vy = 2; break;
    case GUI_PRESET_CENTER:        hx = 1; vy = 1; break;
    case GUI_PRESET_LEFT_WIDE:     hx = 0; vy = 3; break;
    case GUI_PRESET_TOP_WIDE:      hx = 3; vy = 0; break;
    case GUI_PRESET_RIGHT_WIDE:    hx = 2; vy = 3; break;
    case GUI_PRESET_BOTTOM_WIDE:   hx = 3; vy = 2; break;
    case GUI_PRESET_VCENTER_WIDE:  hx = 3; vy = 1; break;
    case GUI_PRESET_HCENTER_WIDE:  hx = 1; vy = 3; break;
    default:                       hx = 3; vy = 3; break;
    }
    static const float lo[4] = { 0, 0.5f, 1, 0 }, hi[4] = { 0, 0.5f, 1, 1 };
    al = lo[hx]; ar = hi[hx]; at = lo[vy]; ab = hi[vy];
    c->anchor_left = al; c->anchor_right = ar; c->anchor_top = at; c->anchor_bottom = ab;
    switch (hx) {
    case 0: c->offset_left = m; c->offset_right = m + w; break;
    case 1: c->offset_left = -w * 0.5f; c->offset_right = w * 0.5f; break;
    case 2: c->offset_left = -m - w; c->offset_right = -m; break;
    default: c->offset_left = m; c->offset_right = -m; break;
    }
    switch (vy) {
    case 0: c->offset_top = m; c->offset_bottom = m + h; break;
    case 1: c->offset_top = -h * 0.5f; c->offset_bottom = h * 0.5f; break;
    case 2: c->offset_top = -m - h; c->offset_bottom = -m; break;
    default: c->offset_top = m; c->offset_bottom = -m; break;
    }
}

// ---------- Layout ----------

static GuiItem *items;
static int      item_n, item_cap;
static const World *items_world;
static float    measure_scale = 1;      // pixels per unit while measuring (fonts load at that size)

static void push_item(GuiItem it) {
    if (item_n == item_cap) {
        int cap = item_cap ? item_cap * 2 : 256;
        GuiItem *n = realloc(items, (size_t)cap * sizeof *n);
        if (!n) return;
        items = n; item_cap = cap;
    }
    items[item_n++] = it;
}

const GuiItem *Gui_Items(int *count) { *count = item_n; return items; }

static Rectangle intersect(Rectangle a, Rectangle b) {
    float l = fmaxf(a.x, b.x), t = fmaxf(a.y, b.y);
    float r = fminf(a.x + a.width, b.x + b.width), btm = fminf(a.y + a.height, b.y + b.height);
    return (Rectangle){ l, t, fmaxf(0, r - l), fmaxf(0, btm - t) };
}

static Color mul(Color a, Color b) {
    return (Color){ (unsigned char)(a.r * b.r / 255), (unsigned char)(a.g * b.g / 255),
                    (unsigned char)(a.b * b.b / 255), (unsigned char)(a.a * b.a / 255) };
}

typedef struct { Vector2 origin; float scale; Vector2 size; int layer; } Ctx;

static Ctx canvas_ctx(const CCanvas *cv, Rectangle screen, float zoom) {
    Ctx c = { { screen.x, screen.y }, 1, { 0, 0 }, cv ? cv->layer : 0 };
    float gw = screen.width / zoom, gh = screen.height / zoom;
    Vector2 size = cv ? cv->size : canvas_defaults.size;
    int stretch = cv ? cv->stretch : GUI_STRETCH_SCALE;
    float s = 1;
    if (stretch == GUI_STRETCH_SCALE && size.x > 0 && size.y > 0) s = fminf(gw / size.x, gh / size.y);
    if (s <= 0.0001f) s = 0.0001f;
    c.scale = s * zoom;
    c.size = (Vector2){ gw / s, gh / s };
    return c;
}

static bool is_visible_control(const World *world, GuiIds *g, Entity entity) {
    const CControl *c = Gui_Get(world, entity, g->control);
    return c && c->visible;
}

Vector2 Gui_MinSizeIds(const World *world, GuiIds *g, Entity entity);

// Children of a container that it places: visible, with a Control
static int container_children(const World *world, GuiIds *g, Entity entity, Entity *out, int max) {
    int n = 0;
    for (Entity c = Scene_FirstChild(world, entity); c && n < max; c = Scene_NextSibling(world, c))
        if (is_visible_control(world, g, c)) { if (out) out[n] = c; n++; }
    return n;
}

// Room for the children of a container: on the stack for the usual few, on the heap for a long list.
// There is no upper limit on how many a container holds.
#define KIDS_ON_STACK 256
typedef struct { Entity *kids; Vector2 *mins; int n; Entity stack_kids[KIDS_ON_STACK]; Vector2 stack_mins[KIDS_ON_STACK]; bool heap; } Kids;
static void kids_get(const World *world, GuiIds *g, Entity entity, Kids *k, bool want_mins) {
    int n = container_children(world, g, entity, NULL, 0x7fffffff);
    k->heap = n > KIDS_ON_STACK;
    k->kids = k->heap ? malloc(sizeof(Entity) * (size_t)n) : k->stack_kids;
    k->mins = want_mins ? (k->heap ? malloc(sizeof(Vector2) * (size_t)n) : k->stack_mins) : NULL;
    if (!k->kids || (want_mins && !k->mins)) {            // out of memory: lay out none rather than crash
        if (k->heap) { free(k->kids); free(k->mins); }
        k->kids = k->stack_kids; k->mins = k->stack_mins; k->heap = false; k->n = 0;
        return;
    }
    k->n = container_children(world, g, entity, k->kids, n);
}
static void kids_free(Kids *k) { if (k->heap) { free(k->kids); free(k->mins); } }

static Vector2 container_min(const World *world, GuiIds *g, Entity entity, const CContainer *k) {
    Kids ks;
    kids_get(world, g, entity, &ks, false);
    Entity *kids = ks.kids;
    int n = ks.n;
    Vector2 m = { 0, 0 };
    if (k->layout == GUI_LAYOUT_GRID) {
        int cols = k->columns > 0 ? k->columns : 1, rows = (n + cols - 1) / cols;
        float colw_small[64] = { 0 }, rowh_sum = 0, colw_sum = 0;
        float *colw = cols > 64 ? calloc((size_t)cols, sizeof *colw) : colw_small;
        if (!colw) { colw = colw_small; cols = 64; }
        for (int r = 0; r < rows; r++) {
            float rh = 0;
            for (int c = 0; c < cols && r * cols + c < n; c++) {
                Vector2 s = Gui_MinSizeIds(world, g, kids[r * cols + c]);
                rh = fmaxf(rh, s.y);
                colw[c] = fmaxf(colw[c], s.x);
            }
            rowh_sum += rh;
        }
        for (int c = 0; c < cols; c++) colw_sum += colw[c];
        m.x = colw_sum + k->separation * (float)(cols - 1);
        m.y = rowh_sum + (rows > 1 ? k->separation * (float)(rows - 1) : 0);
        if (colw != colw_small) free(colw);
    } else {
        for (int i = 0; i < n; i++) {
            Vector2 s = Gui_MinSizeIds(world, g, kids[i]);
            if (k->layout == GUI_LAYOUT_COLUMN) { m.x = fmaxf(m.x, s.x); m.y += s.y + (i ? k->separation : 0); }
            else if (k->layout == GUI_LAYOUT_ROW) { m.y = fmaxf(m.y, s.y); m.x += s.x + (i ? k->separation : 0); }
            else { m.x = fmaxf(m.x, s.x); m.y = fmaxf(m.y, s.y); }
        }
    }
    kids_free(&ks);
    m.x += k->padding_left + k->padding_right;
    m.y += k->padding_top + k->padding_bottom;
    return m;
}

Vector2 Gui_MinSizeIds(const World *world, GuiIds *g, Entity entity) {
    const CControl *c = Gui_Get(world, entity, g->control);
    if (!c) return (Vector2){ 0 };
    Vector2 m = GuiDraw_ContentMin(world, g, entity, measure_scale);
    const CContainer *k = Gui_Get(world, entity, g->container);
    if (k) { Vector2 cm = container_min(world, g, entity, k); m.x = fmaxf(m.x, cm.x); m.y = fmaxf(m.y, cm.y); }
    m.x = fmaxf(m.x, c->min_size.x);
    m.y = fmaxf(m.y, c->min_size.y);
    return m;
}

Vector2 Gui_MinSize(const World *world, Entity entity) {
    GuiIds g = Gui_Ids(world);
    return Gui_MinSizeIds(world, &g, entity);
}

static void set_rect(const World *world, GuiIds *g, Entity entity, Rectangle r) {
    CControl *c = Gui_Get(world, entity, g->control);
    if (c) c->rect = r;
}

// Places the children of a Container in r (canvas units)
static void arrange(const World *world, GuiIds *g, Entity entity, const CContainer *k, Rectangle r) {
    Rectangle in = { r.x + k->padding_left, r.y + k->padding_top,
                     r.width - k->padding_left - k->padding_right, r.height - k->padding_top - k->padding_bottom };
    Kids ks;
    kids_get(world, g, entity, &ks, true);
    Entity *kids = ks.kids;
    Vector2 *mins = ks.mins;
    int n = ks.n;
    for (int i = 0; i < n; i++) mins[i] = Gui_MinSizeIds(world, g, kids[i]);
    switch (k->layout) {
    case GUI_LAYOUT_COLUMN: case GUI_LAYOUT_ROW: {
        bool col = k->layout == GUI_LAYOUT_COLUMN;
        float total = 0;
        int expanders = 0;
        for (int i = 0; i < n; i++) {
            total += col ? mins[i].y : mins[i].x;
            const CControl *c = Gui_Get(world, kids[i], g->control);
            if (c->expand) expanders++;
        }
        total += n > 1 ? k->separation * (float)(n - 1) : 0;
        float spare = (col ? in.height : in.width) - total, pos = col ? in.y : in.x;
        if (spare < 0) spare = 0;
        if (!expanders) pos += k->align == GUI_ALIGN_CENTER ? spare * 0.5f : k->align == GUI_ALIGN_END ? spare : 0;
        for (int i = 0; i < n; i++) {
            const CControl *c = Gui_Get(world, kids[i], g->control);
            float len = (col ? mins[i].y : mins[i].x) + (expanders && c->expand ? spare / (float)expanders : 0);
            set_rect(world, g, kids[i], col ? (Rectangle){ in.x, pos, fmaxf(in.width, mins[i].x), len }
                                        : (Rectangle){ pos, in.y, len, fmaxf(in.height, mins[i].y) });
            pos += len + k->separation;
        }
        break;
    }
    case GUI_LAYOUT_GRID: {
        int cols = k->columns > 0 ? k->columns : 1;
        int rows = (n + cols - 1) / cols;
        float colw_small[64] = { 0 };
        float *colw = cols > 64 ? calloc((size_t)cols, sizeof *colw) : colw_small;
        if (!colw) { colw = colw_small; cols = 64; rows = (n + cols - 1) / cols; }
        for (int i = 0; i < n; i++) colw[i % cols] = fmaxf(colw[i % cols], mins[i].x);
        float even = (in.width - k->separation * (float)(cols - 1)) / (float)cols;   // columns share the width
        float y = in.y;
        for (int rr = 0; rr < rows; rr++) {
            float rh = 0, x = in.x;
            for (int c = 0; c < cols && rr * cols + c < n; c++) rh = fmaxf(rh, mins[rr * cols + c].y);
            for (int c = 0; c < cols && rr * cols + c < n; c++) {
                float cw = fmaxf(even, colw[c]);
                set_rect(world, g, kids[rr * cols + c], (Rectangle){ x, y, cw, rh });
                x += cw + k->separation;
            }
            y += rh + k->separation;
        }
        if (colw != colw_small) free(colw);
        break;
    }
    case GUI_LAYOUT_CENTER:
        for (int i = 0; i < n; i++)
            set_rect(world, g, kids[i], (Rectangle){ in.x + (in.width - mins[i].x) * 0.5f, in.y + (in.height - mins[i].y) * 0.5f, mins[i].x, mins[i].y });
        break;
    default:
        for (int i = 0; i < n; i++)
            set_rect(world, g, kids[i], (Rectangle){ in.x, in.y, fmaxf(in.width, mins[i].x), fmaxf(in.height, mins[i].y) });
        break;
    }
    kids_free(&ks);
}

// A ScrollBox places its children in a rectangle as big as they need (at least its own size),
// shifted by how far it is scrolled
static void arrange_scroll(const World *world, GuiIds *g, Entity entity, CScrollBox *sb, Rectangle r) {
    Kids ks;
    kids_get(world, g, entity, &ks, false);
    Entity *kids = ks.kids;
    int n = ks.n;
    Vector2 need = { 0, 0 };
    for (int i = 0; i < n; i++) {
        const CControl *c = Gui_Get(world, kids[i], g->control);
        Rectangle a = Gui_AnchoredRect(c, r);
        Vector2 m = Gui_MinSizeIds(world, g, kids[i]);
        need.x = fmaxf(need.x, fmaxf(m.x, a.x + a.width - r.x));
        need.y = fmaxf(need.y, fmaxf(m.y, a.y + a.height - r.y));
    }
    float bar = fmaxf(2, sb->bar_width);
    bool v = sb->vertical && need.y > r.height + 0.5f;
    bool h = sb->horizontal && need.x > r.width - (v ? bar : 0) + 0.5f;
    float cw = r.width - (v ? bar : 0), ch = r.height - (h ? bar : 0);
    if (sb->horizontal) cw = fmaxf(cw, need.x);
    if (sb->vertical) ch = fmaxf(ch, need.y);
    sb->content = (Vector2){ cw + (v ? bar : 0), ch + (h ? bar : 0) };
    sb->scroll_x = sb->horizontal ? fminf(fmaxf(sb->scroll_x, 0), fmaxf(0, sb->content.x - r.width)) : 0;
    sb->scroll_y = sb->vertical ? fminf(fmaxf(sb->scroll_y, 0), fmaxf(0, sb->content.y - r.height)) : 0;
    Rectangle content = { r.x - sb->scroll_x, r.y - sb->scroll_y, cw, ch };
    for (int i = 0; i < n; i++) {
        const CControl *c = Gui_Get(world, kids[i], g->control);
        Rectangle a = Gui_AnchoredRect(c, content);
        Vector2 m = Gui_MinSizeIds(world, g, kids[i]);
        a.width = fmaxf(a.width, m.x);
        a.height = fmaxf(a.height, m.y);
        set_rect(world, g, kids[i], a);
    }
    kids_free(&ks);
}

static int seq;

// Which entities hold UI somewhere below them (by entity slot): a layout walks only those, so that
// its cost follows the size of the UI and not of the world.
static unsigned char *has_ui;
static uint32_t       has_ui_cap;

static bool holds_ui(const World *world, Entity entity) {
    uint32_t i = Entity_Index(entity);
    return i < World_SlotCount(world) && has_ui[i];
}

static void visit(const World *world, GuiIds *g, Entity entity, Ctx ctx, Rectangle prect, Rectangle clip, Color mod,
                  bool placed, Rectangle screen, float zoom, Entity canvas) {
    const CCanvas *cv = Gui_Get(world, entity, g->canvas);
    if (cv) {
        if (!cv->visible) return;
        ctx = canvas_ctx(cv, screen, zoom);
        prect = (Rectangle){ 0, 0, ctx.size.x, ctx.size.y };
        canvas = entity;
        measure_scale = ctx.scale;
    }
    CControl *c = Gui_Get(world, entity, g->control);
    const CContainer *k = NULL;
    bool shown = true;
    if (c) {
        if (!placed) {
            Rectangle r = Gui_AnchoredRect(c, prect);
            Vector2 m = Gui_MinSizeIds(world, g, entity);
            if (r.width < m.x) r.width = m.x;
            if (r.height < m.y) r.height = m.y;
            c->rect = r;
        }
        shown = c->visible;
        if (shown) {
            mod = mul(mod, c->modulate);
            Rectangle s = { ctx.origin.x + c->rect.x * ctx.scale, ctx.origin.y + c->rect.y * ctx.scale,
                            c->rect.width * ctx.scale, c->rect.height * ctx.scale };
            push_item((GuiItem){ entity, canvas, s, clip, mod, ctx.scale, ctx.layer, seq++ });
            CScrollBox *sbx = Gui_Get(world, entity, g->scrollbox);
            if (c->clip || sbx) clip = intersect(clip, s);
            k = Gui_Get(world, entity, g->container);
            if (k) arrange(world, g, entity, k, c->rect);
            if (sbx) { arrange_scroll(world, g, entity, sbx, c->rect); k = (const CContainer *)sbx; }   // only its being non-NULL is used below
        }
        prect = c->rect;
        const CTabs *tbx = shown ? Gui_Get(world, entity, g->tabs) : NULL;
        if (tbx) prect = GuiTabs_Content(tbx, c->rect);
    }
    if (!shown) {          // still lay out what is under it, for UI.rect (nothing drawn)
        for (Entity ch = Scene_FirstChild(world, entity); ch; ch = Scene_NextSibling(world, ch)) {
            CControl *cc = Gui_Get(world, ch, g->control);
            if (cc) cc->rect = Gui_AnchoredRect(cc, prect);
        }
        return;
    }
    const CTabs *pages = Gui_Get(world, entity, g->tabs);
    int page = 0;
    for (Entity ch = Scene_FirstChild(world, entity); ch; ch = Scene_NextSibling(world, ch), page++) {
        if (pages && page != pages->current) {          // the pages not showing: placed, not drawn
            CControl *cc = Gui_Get(world, ch, g->control);
            if (cc) cc->rect = Gui_AnchoredRect(cc, prect);
            continue;
        }
        if (holds_ui(world, ch)) visit(world, g, ch, ctx, prect, clip, mod, k && is_visible_control(world, g, ch), screen, zoom, canvas);
    }
    if (cv) measure_scale = canvas_ctx(NULL, screen, zoom).scale;
}

static int by_layer(const void *a, const void *b) {
    const GuiItem *x = a, *y = b;
    if (x->layer != y->layer) return x->layer < y->layer ? -1 : 1;
    return x->seq < y->seq ? -1 : x->seq > y->seq;
}

static Rectangle last_screen = { 0, 0, 1280, 720 };
static float     last_zoom = 1;

static bool mark_ui(const World *world, const GuiIds *g) {
    uint32_t slots = World_SlotCount(world);
    if (slots > has_ui_cap) {
        unsigned char *grown = realloc(has_ui, slots);
        if (!grown) return false;
        has_ui = grown;
        has_ui_cap = slots;
    }
    memset(has_ui, 0, slots);
    const ComponentId kinds[] = { g->control, g->canvas };
    for (int k = 0; k < 2; k++) {
        if (kinds[k] == COMPONENT_NONE) continue;
        for (Query q = World_Query((World *)world, &kinds[k], 1); Query_Next(&q);)
            for (Entity e = q.entity; e && !has_ui[Entity_Index(e)]; e = Scene_Parent(world, e)) has_ui[Entity_Index(e)] = 1;
    }
    return true;
}

void Gui_LayoutAt(const World *world, Rectangle screen, float zoom) {
    last_screen = screen;
    last_zoom = zoom;
    item_n = 0;
    seq = 0;
    items_world = world;
    GuiIds g = Gui_Ids(world);
    if (g.control == COMPONENT_NONE || zoom <= 0 || !World_ComponentCount(world, g.control) || !mark_ui(world, &g)) return;
    Ctx ctx = canvas_ctx(NULL, screen, zoom);
    measure_scale = ctx.scale;
    Rectangle root = { 0, 0, ctx.size.x, ctx.size.y };
    for (Entity entity = Scene_FirstRoot(world); entity; entity = Scene_NextSibling(world, entity))
        if (holds_ui(world, entity)) visit(world, &g, entity, ctx, root, screen, WHITE, false, screen, zoom, ENTITY_NULL);
    qsort(items, (size_t)item_n, sizeof *items, by_layer);
}

void Gui_Layout(World *world, int width, int height) {
    Gui_LayoutAt(world, (Rectangle){ 0, 0, (float)width, (float)height }, 1);
}

static const GuiItem *item_of(const World *world, Entity entity) {
    if (world != items_world) return NULL;
    for (int i = 0; i < item_n; i++) if (items[i].e == entity) return &items[i];
    return NULL;
}

Rectangle Gui_Rect(const World *world, Entity entity) {
    const CControl *c = World_GetRaw(world, entity, World_FindComponent(world, "Control"));
    return c ? c->rect : (Rectangle){ 0 };
}

Rectangle Gui_ScreenRect(const World *world, Entity entity) {
    const GuiItem *it = item_of(world, entity);
    return it ? it->screen : (Rectangle){ 0 };
}

float Gui_Scale(const World *world, Entity entity) {
    const GuiItem *it = item_of(world, entity);
    return it ? it->scale : 1;
}

Rectangle Gui_ParentRect(const World *world, Entity entity) {
    GuiIds g = Gui_Ids(world);
    for (Entity p = Scene_Parent(world, entity); p; p = Scene_Parent(world, p)) {
        const CControl *c = Gui_Get(world, p, g.control);
        if (c) return c->rect;
        const CCanvas *cv = Gui_Get(world, p, g.canvas);
        if (cv) return GuiLayout_CanvasRect(world, p);      // its size at the last layout
    }
    return GuiLayout_CanvasRect(world, ENTITY_NULL);
}

bool Gui_InContainer(const World *world, Entity entity) {
    Entity p = Scene_Parent(world, entity);
    return p && World_Has(world, p, World_FindComponent(world, "Container")) && World_Has(world, p, World_FindComponent(world, "Control"));
}

bool Gui_IsVisible(const World *world, Entity entity) {
    GuiIds g = Gui_Ids(world);
    for (Entity p = entity; p; p = Scene_Parent(world, p)) {
        const CControl *c = Gui_Get(world, p, g.control);
        if (c && !c->visible) return false;
        const CCanvas *cv = Gui_Get(world, p, g.canvas);
        if (cv && !cv->visible) return false;
    }
    return true;
}

static bool inside(Rectangle r, Vector2 p) {
    return p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height;
}

Entity Gui_Pick(const World *world, Vector2 point) {
    if (world != items_world) return ENTITY_NULL;
    for (int i = item_n - 1; i >= 0; i--)
        if (inside(items[i].screen, point) && inside(items[i].clip, point)) return items[i].e;
    return ENTITY_NULL;
}

Entity Gui_PickMouse(const World *world, Vector2 point) {
    if (world != items_world) return ENTITY_NULL;
    ComponentId control = World_FindComponent(world, "Control");
    for (int i = item_n - 1; i >= 0; i--) {
        const CControl *c = control != COMPONENT_NONE ? World_GetRaw(world, items[i].e, control) : NULL;
        if (c && c->mouse == GUI_MOUSE_IGNORE) continue;
        if (inside(items[i].screen, point) && inside(items[i].clip, point)) return items[i].e;
    }
    return ENTITY_NULL;
}

Rectangle GuiLayout_Screen(void) { return last_screen; }

// ---------- The canvas sizes the last layout used ----------

Rectangle GuiLayout_CanvasRect(const World *world, Entity canvas) {
    const CCanvas *cv = canvas ? World_GetRaw(world, canvas, World_FindComponent(world, "Canvas")) : NULL;
    Ctx c = canvas_ctx(cv, last_screen, last_zoom);
    return (Rectangle){ 0, 0, c.size.x, c.size.y };
}

// ---------- Input and events ----------

static Rectangle view_area;
static bool      view_area_set;
static GuiEvent  events[256];
static int       event_n;
static const World *state_world;
static Entity    hovered, pressed_on, dragging, focused;
static bool      wants_mouse, keyboard_taken;
static int       caret;                  // bytes into the focused TextBox's text
static float     blink;

void Gui_SetViewArea(Rectangle r) { view_area = r; view_area_set = r.width > 0 && r.height > 0; }
Rectangle Gui_ViewArea(void) { return view_area_set ? view_area : (Rectangle){ 0, 0, 0, 0 }; }

static void emit(GuiEventType t, Entity entity, float v) {
    if (event_n < (int)(sizeof events / sizeof events[0])) events[event_n++] = (GuiEvent){ t, entity, v };
}
void Gui_Emit(GuiEventType t, Entity entity, float value) { emit(t, entity, value); }

static const char *const event_names[GUI_EVENT_COUNT] = {
    "pressed", "toggled", "text_changed", "text_submitted", "value_changed", "mouse_entered", "mouse_exited",
    "selected", "tween_finished", "focus_entered", "focus_exited", "sort", "view", "map_clicked",
};
const char *Gui_EventName(GuiEventType t) { return t >= 0 && t < GUI_EVENT_COUNT ? event_names[t] : "?"; }
int Gui_EventCount(void) { return event_n; }
const GuiEvent *Gui_EventAt(int i) { return i >= 0 && i < event_n ? &events[i] : NULL; }
bool Gui_Pressed(Entity entity) {
    for (int i = 0; i < event_n; i++) if (events[i].type == GUI_EVENT_PRESSED && events[i].entity == entity) return true;
    return false;
}

bool   Gui_WantsMouse(void)    { return wants_mouse; }
bool   Gui_WantsKeyboard(void) { return focused != ENTITY_NULL || keyboard_taken || GuiNav_TookKeys(); }
Entity Gui_Focused(void)       { return focused; }
float  GuiInput_Blink(void)    { return blink; }
int    GuiInput_Caret(void)    { return caret; }

static void set_focus(World *world, GuiIds *g, Entity entity) {
    if (focused && World_IsAlive(world, focused)) {
        CTextBox *t = Gui_Get(world, focused, g->textbox);
        if (t) t->focused = false;
    }
    focused = ENTITY_NULL;
    CTextBox *t = entity ? Gui_Get(world, entity, g->textbox) : NULL;
    if (t && t->editable) {
        focused = entity;
        t->focused = true;
        caret = (int)strlen(t->text);
        blink = 0;
    }
}

void Gui_Focus(World *world, Entity entity) {
    GuiIds g = Gui_Ids(world);
    set_focus(world, &g, entity);
}

static float slider_value(const CSlider *s, Rectangle screen, float mx) {
    float grab = screen.height * 0.5f;
    float t = (mx - (screen.x + grab)) / fmaxf(1, screen.width - 2 * grab);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float v = s->min + t * (s->max - s->min);
    if (s->step > 0) v = s->min + roundf((v - s->min) / s->step) * s->step;
    return v < fminf(s->min, s->max) ? fminf(s->min, s->max) : v > fmaxf(s->min, s->max) ? fmaxf(s->min, s->max) : v;
}

static int utf8_prev(const char *s, int i) {
    if (i <= 0) return 0;
    i--;
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80) i--;
    return i;
}
static int utf8_next(const char *s, int i) {
    int n = (int)strlen(s);
    if (i >= n) return n;
    i++;
    while (i < n && ((unsigned char)s[i] & 0xC0) == 0x80) i++;
    return i;
}
static int utf8_count(const char *s) {
    int n = 0;
    for (; *s; s++) if (((unsigned char)*s & 0xC0) != 0x80) n++;
    return n;
}

static bool insert_text(CTextBox *t, const char *s) {
    int len = (int)strlen(t->text), add = (int)strlen(s);
    if (len + add >= (int)sizeof t->text) return false;
    if (t->max_length > 0 && utf8_count(t->text) + utf8_count(s) > t->max_length) return false;
    if (caret > len) caret = len;
    memmove(t->text + caret + add, t->text + caret, (size_t)(len - caret + 1));
    memcpy(t->text + caret, s, (size_t)add);
    caret += add;
    return true;
}

static bool key_hit(int key) { return IsKeyPressed(key) || IsKeyPressedRepeat(key); }

static void type_into(World *world, GuiIds *g) {
    CTextBox *t = Gui_Get(world, focused, g->textbox);
    if (!t) return;
    bool changed = false;
    int len = (int)strlen(t->text);
    if (caret > len) caret = len;
    for (int cp = GetCharPressed(); cp; cp = GetCharPressed()) {
        if (cp < 32 || cp == 127) continue;
        int n = 0;
        const char *u = CodepointToUTF8(cp, &n);
        char s[8] = { 0 };
        memcpy(s, u, (size_t)(n < 7 ? n : 7));
        changed |= insert_text(t, s);
    }
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    if (ctrl && IsKeyPressed(KEY_V)) {
        const char *clip = GetClipboardText();
        if (clip) {
            char line[256];
            int k = 0;
            for (; *clip && k < (int)sizeof line - 1; clip++) if ((unsigned char)*clip >= 32) line[k++] = *clip;
            line[k] = 0;
            changed |= insert_text(t, line);
        }
    }
    if (key_hit(KEY_BACKSPACE) && caret > 0) {
        int p = ctrl ? 0 : utf8_prev(t->text, caret);
        memmove(t->text + p, t->text + caret, strlen(t->text + caret) + 1);
        caret = p;
        changed = true;
    }
    if (key_hit(KEY_DELETE) && caret < (int)strlen(t->text)) {
        int n = utf8_next(t->text, caret);
        memmove(t->text + caret, t->text + n, strlen(t->text + n) + 1);
        changed = true;
    }
    if (key_hit(KEY_LEFT)) caret = utf8_prev(t->text, caret);
    if (key_hit(KEY_RIGHT)) caret = utf8_next(t->text, caret);
    if (IsKeyPressed(KEY_HOME)) caret = 0;
    if (IsKeyPressed(KEY_END)) caret = (int)strlen(t->text);
    if (changed) { emit(GUI_EVENT_TEXT_CHANGED, focused, 0); blink = 0; }
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) {
        Entity entity = focused;
        emit(GUI_EVENT_TEXT_SUBMITTED, entity, 0);
        set_focus(world, g, ENTITY_NULL);
        keyboard_taken = true;
    } else if (IsKeyPressed(KEY_ESCAPE)) {
        set_focus(world, g, ENTITY_NULL);
        keyboard_taken = true;
    }
}

void Gui_Update(World *world, int width, int height, float dt) {
    event_n = 0;
    keyboard_taken = false;
    if (world != state_world) { state_world = world; hovered = pressed_on = dragging = focused = ENTITY_NULL; }
    GuiIds g = Gui_Ids(world);
    wants_mouse = false;
    if (g.control == COMPONENT_NONE || width < 16 || height < 16) { focused = ENTITY_NULL; return; }
    GuiLoc_Update(world, &g);
    GuiTween_Update(world, &g, dt);
    Gui_Layout(world, width, height);
    blink += dt;

    // Elements that went away
    if (focused && (!World_IsAlive(world, focused) || !item_of(world, focused))) set_focus(world, &g, ENTITY_NULL);
    if (pressed_on && !World_IsAlive(world, pressed_on)) pressed_on = ENTITY_NULL;
    if (dragging && !World_IsAlive(world, dragging)) dragging = ENTITY_NULL;
    if (hovered && !World_IsAlive(world, hovered)) hovered = ENTITY_NULL;

    // The mouse, in the game's pixels
    Vector2 m = GetMousePosition();
    if (view_area_set) { m.x -= view_area.x; m.y -= view_area.y; }
    bool in_view = m.x >= 0 && m.y >= 0 && m.x < (float)width && m.y < (float)height && !IsCursorHidden() && !Input_Rebinding();
    Entity target = ENTITY_NULL;
    for (int i = item_n - 1; in_view && i >= 0; i--) {
        const CControl *c = Gui_Get(world, items[i].e, g.control);
        if (!c || c->mouse == GUI_MOUSE_IGNORE) continue;
        if (!inside(items[i].screen, m) || !inside(items[i].clip, m)) continue;
        target = items[i].e;
        wants_mouse = c->mouse == GUI_MOUSE_STOP;
        break;
    }
    GuiPointer ptr = { m, in_view, in_view ? GetMouseWheelMove() : 0, IsMouseButtonPressed(MOUSE_BUTTON_LEFT),
                       IsMouseButtonDown(MOUSE_BUTTON_LEFT), IsMouseButtonReleased(MOUSE_BUTTON_LEFT), target };
    bool took = GuiWidgets_Pointer(world, &g, &ptr, &wants_mouse);       // wheel, scroll bars, list rows, dropdowns, tabs
    if (took && GuiWidgets_Open()) target = ENTITY_NULL;             // an open list is over what is under it
    Entity press_target = took && ptr.press ? ENTITY_NULL : target;
    if (dragging) wants_mouse = true;
    if (target != hovered) {
        if (hovered) emit(GUI_EVENT_MOUSE_EXITED, hovered, 0);
        if (target) emit(GUI_EVENT_MOUSE_ENTERED, target, 0);
        hovered = target;
    }

    if (g.button != COMPONENT_NONE)
        for (Query q = World_Query(world, &g.button, 1); Query_Next(&q);) {
            CButton *b = q.data[0];
            b->hovered = q.entity == target && !b->disabled;
            b->held = q.entity == pressed_on && b->hovered && IsMouseButtonDown(MOUSE_BUTTON_LEFT);
        }

    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !Input_Rebinding()) {
        pressed_on = press_target;
        GuiNav_Mouse(world, &g, target);
        CSlider *s = press_target ? Gui_Get(world, press_target, g.slider) : NULL;
        if (s && !s->disabled) dragging = press_target;
        if (press_target && Gui_Get(world, press_target, g.textbox)) set_focus(world, &g, press_target);
        else if (focused) set_focus(world, &g, ENTITY_NULL);
    }
    if (dragging) {
        CSlider *s = Gui_Get(world, dragging, g.slider);
        const GuiItem *it = item_of(world, dragging);
        if (s && it) {
            float v = slider_value(s, it->screen, m.x);
            if (v != s->value) { s->value = v; emit(GUI_EVENT_VALUE_CHANGED, dragging, v); }
        }
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) dragging = ENTITY_NULL;
    }
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
        if (pressed_on && pressed_on == target) {
            CButton *b = Gui_Get(world, target, g.button);
            CCheckBox *cb = Gui_Get(world, target, g.checkbox);
            if (b && !b->disabled) {
                if (b->toggle) { b->on = !b->on; emit(GUI_EVENT_TOGGLED, target, b->on); }
                emit(GUI_EVENT_PRESSED, target, b->on);
            }
            if (cb && !cb->disabled) { cb->checked = !cb->checked; emit(GUI_EVENT_TOGGLED, target, cb->checked); }
        }
        pressed_on = ENTITY_NULL;
    }
    bool typing = focused != ENTITY_NULL;
    if (focused) type_into(world, &g);
    if (!Input_Rebinding()) GuiNav_Update(world, &g, typing);   // the next press is the new binding
    else GuiNav_Skip();
}

// ---------- Finding and text ----------

static Entity find_named(const World *world, Entity first, const char *name, size_t len, bool deep) {
    for (Entity entity = first; entity; entity = Scene_NextSibling(world, entity)) {
        const char *n = Scene_Name(world, entity);
        if (strlen(n) == len && strncmp(n, name, len) == 0) return entity;
        if (deep) {
            Entity f = find_named(world, Scene_FirstChild(world, entity), name, len, true);
            if (f) return f;
        }
    }
    return ENTITY_NULL;
}

Entity Gui_Find(const World *world, const char *path) {
    if (!path || !path[0]) return ENTITY_NULL;
    const char *slash = strchr(path, '/');
    if (!slash) return find_named(world, Scene_FirstRoot(world), path, strlen(path), true);
    // A path: the first part anywhere, then each part among the children
    Entity entity = find_named(world, Scene_FirstRoot(world), path, (size_t)(slash - path), true);
    while (entity && slash) {
        const char *part = slash + 1;
        slash = strchr(part, '/');
        size_t len = slash ? (size_t)(slash - part) : strlen(part);
        entity = find_named(world, Scene_FirstChild(world, entity), part, len, false);
    }
    return entity;
}

static char *text_field(const World *world, Entity entity, size_t *cap) {
    GuiIds g = Gui_Ids(world);
    CLabel *l = Gui_Get(world, entity, g.label);
    if (l) { *cap = sizeof l->text; return l->text; }
    CButton *b = Gui_Get(world, entity, g.button);
    if (b) { *cap = sizeof b->text; return b->text; }
    CTextBox *t = Gui_Get(world, entity, g.textbox);
    if (t) { *cap = sizeof t->text; return t->text; }
    CCheckBox *c = Gui_Get(world, entity, g.checkbox);
    if (c) { *cap = sizeof c->text; return c->text; }
    return NULL;
}

const char *Gui_Text(const World *world, Entity entity) {
    size_t cap;
    const char *t = text_field(world, entity, &cap);
    return t ? t : "";
}

bool Gui_SetText(World *world, Entity entity, const char *text) {
    size_t cap;
    char *t = text_field(world, entity, &cap);
    if (!t) return false;
    size_t n = strlen(text ? text : "");
    if (n >= cap) {                      // cut, never inside a UTF-8 character
        n = cap - 1;
        while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80) n--;
    }
    memmove(t, text ? text : "", n);
    t[n] = 0;
    if (entity == focused && caret > (int)n) caret = (int)n;
    return true;
}
