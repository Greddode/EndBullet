#ifndef ENGINE_GUI_H
#define ENGINE_GUI_H
#include "engine/ecs.h"
#include "engine/reflect.h"
#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>

// The game's user interface: menus, HUDs, dialogs, drawn over the game.
//
// UI elements are scene entities, like Godot's Control nodes: they sit in the scene tree,
// are saved with the scene (or a prefab), are edited in the editor's UI workspace and the
// Inspector, and are reached from Lua and C through their components. An element is an
// entity with a Control (where it is) and usually one of the element components below
// (what it is). It has a Name and a Hierarchy, but no Transform: it lives on the screen.
//
//   Canvas       the root of a UI: the size it is designed for and how it scales
//   Control      where an element is: anchors and offsets (below), visibility, mouse
//   Panel        a box: colour, border, rounded corners
//   Label        text
//   Image        a picture (a texture file), scaled one of several ways
//   Button       a button with text; can stay down (toggle)
//   TextBox      one line of text the player types
//   CheckBox     a box that is ticked or not, with text
//   Slider       a value dragged between min and max
//   ProgressBar  a value shown as a filled bar
//   Container    places its children itself: a column, a row, a grid, centred, or inset
//   ScrollBox    shows part of a taller (or wider) child, with scroll bars and the wheel
//   ListBox      a scrolling list of lines; one is selected
//   DataTable    a table of any number of rows: the game gives only the rows on screen; sortable columns
//   NodeView     a pan-and-zoom view of boxes joined by lines (a research tree, a family tree)
//   LineChart    lines of numbers over a grid, up to a million points each
//   Minimap      the ground from above with the fog, unit markers and the camera's view; clicks move the camera
//   Dropdown     a closed box that opens a list to pick from
//   Tabs         a row of tab titles; its children are the pages, one shown at a time
//   Style        optional: which parts of a widget ignore the canvas's theme
//   Focus        optional: where keyboard / gamepad navigation goes from here
//   Tween        animates one number of another entity over time (a system moves it)
//   Localize     the element's text comes from a string table by key
//
// PLACING (as Godot): an element's rectangle is worked out from its parent's (the nearest
// ancestor with a Control, else its Canvas, else the screen). Each edge has an ANCHOR, a
// fraction of the parent's size (0 = its left/top edge, 1 = its right/bottom edge), and an
// OFFSET from that point in canvas units:
//     left  = parent.x + anchor_left  * parent.width  + offset_left
//     right = parent.x + anchor_right * parent.width  + offset_right   (and so on for y)
// Anchors 0,0,0,0 pin it to the top left at a fixed size; 0,0,1,1 with offsets 0 fills the
// parent; 1,1,1,1 with negative offsets keeps it at the bottom right. Gui_SetPreset sets the
// usual combinations. A child of a Container is placed by the Container instead.
//
// SCALING: a Canvas is designed at 'size' (1280 x 720 by default). With stretch Scale, the
// canvas is scaled to fit the window (keeping its shape) and the spare room goes to the
// wider side, so anchors decide where things go on other window shapes; with Pixels one
// canvas unit is one pixel. Elements with no Canvas above them use the default canvas.
//
// EVENTS: pressing a Button, typing in a TextBox and so on are events, kept for the frame
// (Gui_Event*). A host running a game (game_runtime.h) passes them to Lua: the element's
// own script gets on_pressed(self), on_toggled(self, on), on_text_changed(self, text),
// on_text_submitted(self, text), on_value_changed(self, value), on_mouse_entered(self) and
// on_mouse_exited(self); functions connected with UI.connect are called too (Lua below).
//
// THEME: a Canvas can name a .theme file (gui_theme.h): colours, boxes (flat or nine-patch
// pictures) and the font for every widget, so a whole UI is restyled in one place. A widget
// with a Style component keeps its own colours / font / boxes where the Style says so.
//
// INPUT: an element under the mouse with mouse = Stop takes the click (Gui_WantsMouse), and
// a TextBox being typed in takes the keyboard (Gui_WantsKeyboard). The engine's Input_*
// functions and the CharacterController ignore what the UI took.

// ---------- Components ----------

typedef enum { GUI_MOUSE_STOP, GUI_MOUSE_PASS, GUI_MOUSE_IGNORE } GuiMouseFilter;
typedef enum { GUI_STRETCH_SCALE, GUI_STRETCH_PIXELS } GuiStretch;
typedef enum { GUI_ALIGN_BEGIN, GUI_ALIGN_CENTER, GUI_ALIGN_END } GuiAlign;   // left/top, centre, right/bottom
typedef enum { GUI_IMAGE_SCALE, GUI_IMAGE_KEEP_ASPECT, GUI_IMAGE_COVER, GUI_IMAGE_TILE, GUI_IMAGE_CENTER,
               GUI_IMAGE_NINE_PATCH } GuiImageStretch;
typedef enum { GUI_LAYOUT_COLUMN, GUI_LAYOUT_ROW, GUI_LAYOUT_GRID, GUI_LAYOUT_CENTER, GUI_LAYOUT_MARGIN } GuiLayout;

typedef struct {
    Vector2 size;          // the size it is designed at (canvas units)
    int32_t stretch;       // GuiStretch
    int32_t layer;         // higher layers are drawn over lower ones (and get the mouse first)
    bool    visible;
    char    theme[128];    // a .theme file ("" = each widget's own colours)
    char    strings[128];  // a .csv string table (Localize), "" = none
    bool    navigate;      // arrow keys / Tab / gamepad move the focus, Enter / A presses
} CCanvas;

typedef struct {
    float   anchor_left, anchor_top, anchor_right, anchor_bottom;   // 0..1 of the parent
    float   offset_left, offset_top, offset_right, offset_bottom;   // canvas units
    Vector2 min_size;      // never smaller than this (it grows right and down)
    bool    visible;       // hidden: it and everything under it are not drawn and take no input
    bool    expand;        // in a Container's row or column: shares the spare room
    bool    clip;          // what is under it is drawn only inside it
    int32_t mouse;         // GuiMouseFilter: Stop takes clicks, Pass lets them through too, Ignore never
    Color   modulate;      // tints it and everything under it (alpha fades)
    Rectangle rect;        // where it is now, in canvas units (worked out each frame)
} CControl;

typedef struct { Color color, border_color; float border, radius; } CPanel;

typedef struct {
    char    text[512];
    char    font[128];     // a .ttf/.otf in the project, "" = the built-in font
    float   size;          // text height, canvas units
    Color   color;
    int32_t align, valign; // GuiAlign
    bool    wrap;          // break lines to fit the width
    bool    shadow;        // a dark copy behind it, to read over any background
    bool    rich;          // [b] [u] [s] [color=#rrggbb] [size=24] [img=path] tags (gui.c: Rich text)
} CLabel;

typedef struct {
    char    path[128];
    Color   tint;
    int32_t stretch;       // GuiImageStretch
    float   patch_left, patch_top, patch_right, patch_bottom;   // NinePatch: the corners' size in the picture (pixels)
} CImage;

typedef struct {
    char    text[128];
    char    font[128];
    float   size;
    Color   text_color, color, hover_color, pressed_color;
    float   radius;
    bool    disabled;
    bool    toggle;        // stays down when pressed, until pressed again
    bool    on;            // a toggle button is down
    bool    hovered, held; // now (not saved)
} CButton;

typedef struct {
    char    text[256];
    char    placeholder[128];   // shown, dimmed, while it is empty
    char    font[128];
    float   size;
    Color   text_color, color, border_color;
    int32_t max_length;    // characters; 0 = as many as fit
    bool    secret;        // shows * for each character (passwords)
    bool    editable;
    bool    focused;       // it has the keyboard (not saved)
} CTextBox;

typedef struct {
    char    text[128];
    char    font[128];
    float   size;
    Color   text_color, box_color, check_color;
    bool    checked;
    bool    disabled;
} CCheckBox;

typedef struct {
    float   value, min, max, step;   // step 0: any value
    Color   track_color, fill_color, grab_color;
    bool    disabled;
} CSlider;

typedef struct {
    float   value, min, max;
    Color   back_color, fill_color, text_color;
    float   size;          // the percentage text
    bool    show_percent;
} CProgressBar;

typedef struct {
    int32_t layout;        // GuiLayout
    float   separation;    // between children
    int32_t columns;       // Grid
    int32_t align;         // GuiAlign: where the children go along a row or column
    float   padding_left, padding_top, padding_right, padding_bottom;   // inset from its edges
} CContainer;

// Which parts of a widget keep their own fields instead of the canvas's theme
typedef struct {
    bool own_colors;       // colours (and the text colour)
    bool own_font;         // font and text size
    bool own_boxes;        // radius, border and the box pictures
} CStyle;

typedef struct {
    bool    horizontal;    // scrolls sideways when its child is wider
    bool    vertical;      // scrolls up and down when its child is taller
    float   scroll_x, scroll_y;     // how far it is scrolled, units
    float   bar_width;     // the scroll bars, units
    Vector2 content;       // the size of what it holds (worked out each frame)
} CScrollBox;

typedef struct {
    char    items[2048];   // one line per item ("\n" between them)
    char    font[128];
    float   size;          // text height
    float   item_height;
    int32_t selected;      // -1 = none
    float   scroll_y;
    bool    wrap_select;   // up from the first goes to the last (keyboard)
} CListBox;

typedef struct {
    char    columns[512];  // one per line: "Title:width" (width in units; none: 100). The first line's title may be empty
    char    font[128];
    float   size;          // text height
    float   row_height;
    float   header_height; // 0: no header row (then it is a plain list, a column of any number of rows)
    int32_t row_count;     // how many rows there are; the game sets it (UI.set_row_count)
    int32_t selected;      // the picked row, -1 = none
    float   scroll_y;
    int32_t sort_column;   // -1: none. The header shows an arrow; the game does the sorting (on_sort)
    bool    sort_descending;
    bool    sortable;      // clicking a title sets sort_column and sends on_sort(self, column)
    int32_t view_first, view_count;   // the rows showing now (not saved); on_view(self, first) when they change
} CDataTable;

typedef struct {
    float   pan_x, pan_y;  // the graph point at the view's top left, graph units
    float   zoom, min_zoom, max_zoom;   // screen units per graph unit
    bool    grid;          // a faint grid behind the nodes
    int32_t selected;      // the picked node's id, -1 = none; on_selected(self, id)
    bool    fit;           // frame every node on the next draw (cleared after)
} CNodeView;

typedef struct {
    char    title[64];
    bool    grid;
    bool    legend;
    bool    auto_range;    // the vertical range follows the data
    float   min_y, max_y;  // used when auto_range is off
    int32_t grid_lines;    // horizontal lines
} CLineChart;

// A map of the world seen from above (Minimap_Bake, strategy.h): the baked ground, the viewing team's fog, a marker
// for every entity with a MapIcon, and the camera's view. A click moves the camera (jump_camera) and tells the game
// (on_map_clicked(self, button): the place is in click_x, click_z, 0 left button, 1 right).
typedef struct {
    Color   background, border_color, camera_color;
    bool    show_fog;
    bool    show_camera;       // the camera rig's view as a quadrilateral
    bool    jump_camera;       // the left button (held, too) moves the overhead camera there
    float   click_x, click_z;  // the world point of the last click (not saved)
    int32_t click_button;      // not saved
} CMinimap;

typedef struct {
    char    items[1024];
    char    font[128];
    char    placeholder[64];   // shown while nothing is selected
    float   size;
    float   item_height;
    int32_t selected;      // -1 = none
    int32_t max_rows;      // the open list is this tall at most (then it scrolls)
    float   scroll_y;
    bool    open;          // the list is showing (not saved)
} CDropdown;

typedef struct {
    char    titles[512];   // one per line, one per child (page), in order
    char    font[128];
    float   size;
    float   bar_height;
    int32_t current;       // the page showing
} CTabs;

typedef struct {
    bool    skip;          // never takes the focus
    Entity  up, down, left, right;   // where the arrow keys go from here (none: the nearest one that way)
} CFocus;

typedef enum {
    GUI_EASE_LINEAR, GUI_EASE_IN_QUAD, GUI_EASE_OUT_QUAD, GUI_EASE_IN_OUT_QUAD, GUI_EASE_IN_CUBIC, GUI_EASE_OUT_CUBIC,
    GUI_EASE_IN_OUT_CUBIC, GUI_EASE_IN_SINE, GUI_EASE_OUT_SINE, GUI_EASE_IN_OUT_SINE, GUI_EASE_OUT_BACK,
    GUI_EASE_OUT_BOUNCE, GUI_EASE_OUT_ELASTIC, GUI_EASE_COUNT
} GuiEase;
typedef enum { GUI_TWEEN_ONCE, GUI_TWEEN_LOOP, GUI_TWEEN_PINGPONG } GuiTweenLoop;

typedef struct {
    Entity  target;        // whose field it moves
    char    property[64];  // "Control.offset_left", "Control.modulate.a", "Transform.position.y" ...
    float   from, to;
    bool    from_current;  // start from the field's value when it begins (from is ignored)
    float   duration, delay;   // seconds
    int32_t ease;          // GuiEase
    int32_t loop;          // GuiTweenLoop
    bool    playing;
    bool    remove_when_done;  // the entity goes away when it ends (Lua's UI.tween)
    float   time;          // seconds since it began (not saved)
    bool    started;       // from was read (not saved)
} CTween;

typedef struct { char key[64]; int32_t applied; } CLocalize;   // applied: the string table version it shows (not saved)

extern EB_DATA const TypeInfo CCanvasType, CControlType, CPanelType, CLabelType, CImageType, CButtonType,
                      CTextBoxType, CCheckBoxType, CSliderType, CProgressBarType, CContainerType,
                      CStyleType, CScrollBoxType, CListBoxType, CDropdownType, CTabsType, CFocusType,
                      CTweenType, CLocalizeType, CDataTableType, CNodeViewType, CLineChartType, CMinimapType;

// Registers the UI types in w (done by Scene_Register too)
void Gui_Register(World *world);

// ---------- Elements ----------

typedef enum {
    GUI_KIND_CONTROL, GUI_KIND_PANEL, GUI_KIND_LABEL, GUI_KIND_IMAGE, GUI_KIND_BUTTON, GUI_KIND_TEXTBOX,
    GUI_KIND_CHECKBOX, GUI_KIND_SLIDER, GUI_KIND_PROGRESSBAR,
    GUI_KIND_COLUMN, GUI_KIND_ROW, GUI_KIND_GRID, GUI_KIND_CENTER, GUI_KIND_MARGIN,
    GUI_KIND_SCROLLBOX, GUI_KIND_LISTBOX, GUI_KIND_DROPDOWN, GUI_KIND_TABS,
    GUI_KIND_DATATABLE, GUI_KIND_NODEVIEW, GUI_KIND_LINECHART, GUI_KIND_MINIMAP,
    GUI_KIND_COUNT
} GuiKind;
const char *Gui_KindName(GuiKind kind);          // "Label", "Column" ...

// A new Canvas (no Control), or a new element of a kind with sensible defaults, as the last
// child of parent (ENTITY_NULL: a root). ENTITY_NULL if the world is full.
Entity Gui_CreateCanvas(World *world, const char *name, Entity parent);
Entity Gui_Create(World *world, GuiKind kind, const char *name, Entity parent);

// The usual anchor layouts (Godot's presets)
typedef enum {
    GUI_PRESET_TOP_LEFT, GUI_PRESET_TOP_RIGHT, GUI_PRESET_BOTTOM_LEFT, GUI_PRESET_BOTTOM_RIGHT,
    GUI_PRESET_CENTER_LEFT, GUI_PRESET_CENTER_TOP, GUI_PRESET_CENTER_RIGHT, GUI_PRESET_CENTER_BOTTOM,
    GUI_PRESET_CENTER,
    GUI_PRESET_LEFT_WIDE, GUI_PRESET_TOP_WIDE, GUI_PRESET_RIGHT_WIDE, GUI_PRESET_BOTTOM_WIDE,
    GUI_PRESET_VCENTER_WIDE, GUI_PRESET_HCENTER_WIDE, GUI_PRESET_FULL_RECT,
    GUI_PRESET_COUNT
} GuiPreset;
const char *Gui_PresetName(GuiPreset p);
// Sets the anchors, and offsets that keep the element's size (taken from its rect) at the
// new place; margin: distance from the parent's edges.
void Gui_SetPreset(CControl *c, GuiPreset p, Rectangle parent, float margin);
// Anchors only, offsets recomputed so it stays where it is (rect within parent)
void Gui_SetAnchorsKeepRect(CControl *c, float l, float t, float r, float b, Rectangle parent);
// Offsets from a rectangle (canvas units) within parent, keeping the anchors
void Gui_SetRect(CControl *c, Rectangle r, Rectangle parent);
// The rectangle an element's anchors and offsets give within parent
Rectangle Gui_AnchoredRect(const CControl *c, Rectangle parent);

// ---------- Layout ----------

// Works out every Control's rect for a screen of width x height pixels (also done by
// Gui_Update and Gui_Draw). Then:
void      Gui_Layout(World *world, int width, int height);
// The same for a screen drawn at 'screen' (pixels in the target) showing a game window of
// screen.size / zoom pixels, as Gui_DrawAt does (the editor's preview)
void      Gui_LayoutAt(const World *world, Rectangle screen, float zoom);
Rectangle Gui_Rect(const World *world, Entity entity);           // canvas units (Control.rect)
Rectangle Gui_ScreenRect(const World *world, Entity entity);     // pixels: where it was drawn
Rectangle Gui_ParentRect(const World *world, Entity entity);     // the rect its anchors are fractions of
float     Gui_Scale(const World *world, Entity entity);          // pixels per canvas unit for e's canvas
bool      Gui_IsVisible(const World *world, Entity entity);      // it and every ancestor visible
bool      Gui_InContainer(const World *world, Entity entity);    // placed by its parent's Container
Vector2   Gui_MinSize(const World *world, Entity entity);        // what its content needs, canvas units
// The topmost visible element under a point (pixels), whatever its mouse setting; NULL if none
Entity    Gui_Pick(const World *world, Vector2 point);
Entity    Gui_PickMouse(const World *world, Vector2 point);   // the same, leaving out elements whose mouse is Ignore

// ---------- Running ----------

// The part of the window the game is shown in, in window pixels (the mouse is measured from
// its corner). By default the whole window. The editor sets its viewport.
void Gui_SetViewArea(Rectangle window_pixels);
Rectangle Gui_ViewArea(void);       // that, or all zero when it is the whole window
// The folder Image and font paths are relative to (a project's root)
void Gui_SetRoot(const char *folder);

// Once a frame: layout, the mouse and keyboard, and this frame's events. dt in seconds.
void Gui_Update(World *world, int width, int height, float dt);
// Draws every visible element of w over what is drawn, in a width x height target.
void Gui_Draw(World *world, int width, int height);
// Draws the UI as if the game window were at 'screen' (pixels inside the current target),
// zoom target pixels to a game pixel (the editor's preview); also clips to it
void Gui_DrawAt(World *world, Rectangle screen, float zoom);
// Frees the fonts and textures it loaded (they load again when needed)
void Gui_FreeResources(void);

bool   Gui_ViewMouse(Vector2 *out);   // the mouse in the game view's pixels; false when it is outside the view
bool   Gui_WantsMouse(void);         // the mouse is over an element that takes it
bool   Gui_WantsKeyboard(void);      // a TextBox is being typed in (or just stopped this frame)
Entity Gui_Focused(void);            // that TextBox, or ENTITY_NULL
void   Gui_Focus(World *world, Entity entity);   // gives a TextBox the keyboard (ENTITY_NULL: none)


// ---------- Big data: DataTable, NodeView, LineChart ----------

// A DataTable keeps no rows. It draws only the ones on screen, asking for each cell: either through
// a function (below; called for every visible cell of every drawn frame, so keep it quick), or from a
// window of rows the game filled in (Gui_SetTableCells / UI.set_cells). When the rows showing change
// without the window covering them, on_view(self, first) comes, and the game fills in the new ones
// (UI.view(e) gives the first row and how many). A click on a title (sortable) sets sort_column and
// sends on_sort(self, column); the game sorts its own data and refills. Rows are picked with the mouse and
// up / down; on_selected(self, row). A table with header_height 0 and one column is a list.
typedef void (*GuiCellFn)(Entity table, int row, int column, char *out, size_t cap, void *user);
void Gui_SetTableProvider(World *world, Entity table, GuiCellFn fn, void *user);   // NULL fn: use the window again
// cells: rows x columns strings, row-major, the first being row 'first' (copied; up to 512 rows, 16 columns)
void Gui_SetTableCells(World *world, Entity table, int first, int rows, int columns, const char *const *cells);
void Gui_TableView(const World *world, Entity table, int *first, int *count);     // the rows showing now

// A NodeView draws boxes and the lines joining them, panned (drag on empty space) and zoomed (wheel)
typedef struct { int32_t id; float x, y, w, h; char text[48]; Color color; } GuiNode;    // graph units; color alpha 0: the default
typedef struct { int32_t from, to; Color color; } GuiLink;                             // node ids; color alpha 0: the default
void Gui_SetNodes(World *world, Entity view, const GuiNode *nodes, int node_count, const GuiLink *links, int link_count);

// A LineChart draws up to 8 series. A series with more points than the chart has pixels is drawn as
// its smallest and largest value for every pixel. The values are copied.
#define GUI_CHART_SERIES 8
#define GUI_CHART_MAX_POINTS 1000000
bool Gui_SetChartSeries(World *world, Entity chart, int index, const char *name, Color color, const float *values, int count);

// ---------- Events (this frame's, until the next Gui_Update) ----------

typedef enum {
    GUI_EVENT_PRESSED, GUI_EVENT_TOGGLED, GUI_EVENT_TEXT_CHANGED, GUI_EVENT_TEXT_SUBMITTED,
    GUI_EVENT_VALUE_CHANGED, GUI_EVENT_MOUSE_ENTERED, GUI_EVENT_MOUSE_EXITED,
    GUI_EVENT_SELECTED,         // a ListBox / Dropdown item or a Tabs page was picked; value = its index
    GUI_EVENT_TWEEN_FINISHED,   // entity = the one that was animated; value = the tween's target value
    GUI_EVENT_FOCUS_ENTERED, GUI_EVENT_FOCUS_EXITED,   // keyboard / gamepad navigation
    GUI_EVENT_SORT,             // a DataTable's title was clicked; value = the column
    GUI_EVENT_VIEW,             // a DataTable's rows on screen changed (or it must be refilled); value = the first row
    GUI_EVENT_MAP_CLICKED,      // a Minimap was clicked; value = the button (0 left, 1 right); the place is in its click_x, click_z
    GUI_EVENT_COUNT
} GuiEventType;
typedef struct { GuiEventType type; Entity entity; float value; } GuiEvent;   // value: on (1/0) or the new value
const char     *Gui_EventName(GuiEventType t);     // "pressed", "text_changed" ... (UI.connect's names)
int             Gui_EventCount(void);
const GuiEvent *Gui_EventAt(int i);
bool            Gui_Pressed(Entity entity);             // a Button pressed this frame
// Adds an event this frame, as if the player had made it (a game's own shortcut pressing a
// button, say); scripts get it at the next Gui_DispatchLua
void            Gui_Emit(GuiEventType t, Entity entity, float value);

// ---------- Navigation, tweens, strings ----------

// The element keyboard / gamepad navigation is on (ENTITY_NULL: none), and moving it by hand
Entity Gui_NavFocused(void);
void   Gui_NavFocus(World *world, Entity entity);
void   Gui_OpenDropdown(World *world, Entity entity, bool open);   // shows or hides a Dropdown's list
// Starts a tween on target: property "Component.field" (a number; a colour or vector takes
// ".r .g .b .a" / ".x .y .z .w"), from its current value to 'to' over 'duration' seconds. The
// returned entity holds the Tween and goes away when it ends. Stops tweens already moving
// the same property of target.
Entity Gui_Tween(World *world, Entity target, const char *property, float to, float duration, GuiEase ease, float delay);
void   Gui_StopTweens(World *world, Entity target);     // all of them, where they are
float  Gui_Ease(GuiEase ease, float t);             // t 0..1 -> 0..1 (a bit over or under for Back and Elastic)
const char *Gui_EaseName(GuiEase ease);
// Strings (a .csv: first column the key, then a column per language, named in the first row)
bool        Gui_LoadStrings(const char *path);      // adds to the table; later files win
bool        Gui_SetLanguage(const char *name);      // a column's name; false if none by that name
const char *Gui_Language(void);
int         Gui_LanguageCount(void);
const char *Gui_LanguageAt(int i);
const char *Gui_Translate(const char *key);         // the text in the language, or key itself when missing

// ---------- Text helpers for C ----------

Entity      Gui_Find(const World *world, const char *path);   // by name, or "Parent/Child/..." from a root
// The text of a Label, Button, TextBox or CheckBox (whichever it has), "" if none
const char *Gui_Text(const World *world, Entity entity);
bool        Gui_SetText(World *world, Entity entity, const char *text);

// ---------- Lua ----------
//
// Elements are entities, so world:get(e, "Label").text = "Score: " .. score works, and so
// does every other field. The UI table adds:
//   UI.find(path)               an element by name, or "HUD/Score" (a path from a root); nil
//   UI.text(e) / UI.set_text(e, s)   a Label's, Button's, TextBox's or CheckBox's text
//   UI.mouse(e) -> x, y   the mouse in e's offset space (nil outside the view)     UI.pick() -> element under the mouse (not one set to ignore it)
//   UI.mouse_down([button]) -> bool   raw, even over the UI (Input.MouseDown ignores the UI's)
//   UI.wheel() -> wheel turns this frame (0 when the mouse is not over the UI)
//   UI.show(e [, on]) / UI.hide(e) / UI.visible(e)
//   UI.rect(e)                  {x, y, w, h} in canvas units
//   UI.focus(e) / UI.focused()  the TextBox that has the keyboard
//   UI.wants_mouse() / UI.wants_keyboard()
//   UI.create(kind, name [, parent])   kind: "Label", "Button", ... (Gui_KindName); "Canvas"
//   UI.connect(e, event, fn)    fn(e, value) on each event of e: "pressed", "toggled",
//                               "text_changed", "text_submitted", "value_changed",
//                               "mouse_entered", "mouse_exited", "selected", "tween_finished",
//                               "focus_entered", "focus_exited"
//   UI.tween(e, "Control.modulate.a", to, seconds [, ease [, delay]])   animates a number; returns the tween
//   UI.stop_tweens(e)
//   UI.translate(key) / UI.set_language(name) / UI.language() / UI.load_strings(path)
//   UI.navigation_focus([e]) -> the element navigation is on (sets it when given)
//   UI.open(e [, on])   shows (or hides) a Dropdown's list
//   UI.selected(e) / UI.select(e, i)   a ListBox's, Dropdown's or Tabs' picked index (0-based, -1 none)
//   UI.set_row_count(e, n) / UI.set_cells(e, first, rows) / UI.view(e) / UI.sort(e)   a DataTable's rows
//   UI.set_nodes(e, nodes, links) / UI.frame_nodes(e) / UI.set_series(e, i, values, name?, color?)   a NodeView's boxes, a LineChart's lines
//   UI.items(e) / UI.set_items(e, {"a", "b"})   a ListBox's or Dropdown's lines, Tabs' titles
// and an element's own script gets on_pressed(self) and the rest (EVENTS above).

struct ScriptVM;
void Gui_OpenLua(struct ScriptVM *vm);
// This frame's events to the scripts (after Gui_Update, before ScriptVM_Update)
void Gui_DispatchLua(struct ScriptVM *vm);

#endif
