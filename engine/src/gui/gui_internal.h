#ifndef ENGINE_GUI_INTERNAL_H
#define ENGINE_GUI_INTERNAL_H
// What gui.c, gui_draw.c and gui_lua.c share.
#include "engine/gui.h"
#include "engine/gui_theme.h"

typedef struct {
    ComponentId canvas, control, panel, label, image, button, textbox, checkbox, slider, progress, container;
    ComponentId style, scrollbox, listbox, dropdown, tabs, focus, tween, localize;
    ComponentId datatable, nodeview, linechart, minimap;
    ComponentId hierarchy, name;
} GuiIds;
GuiIds Gui_Ids(const World *world);
void  *Gui_Get(const World *world, Entity entity, ComponentId id);      // NULL for COMPONENT_NONE too

// One element to draw, from the last layout, in drawing order
typedef struct {
    Entity    e, canvas;
    Rectangle screen;       // pixels in the target
    Rectangle clip;         // drawn only inside this (pixels)
    Color     modulate;     // its own and its ancestors'
    float     scale;        // pixels per canvas unit
    int       layer, seq;
} GuiItem;

const GuiItem *Gui_Items(int *count);
Rectangle GuiLayout_CanvasRect(const World *world, Entity canvas);   // ENTITY_NULL: the default canvas

// gui_draw.c: the size an element's own content needs (text, a picture), canvas units, with
// fonts at 'scale' pixels per unit
Vector2 GuiDraw_ContentMin(const World *world, GuiIds *g, Entity entity, float scale);

// gui.c: the focused TextBox's caret (bytes) and the time since it last moved
int   GuiInput_Caret(void);
float GuiInput_Blink(void);

// ---- gui_draw.c: drawing primitives the other parts use ----
const char *GuiDraw_FullPath(const char *name);        // a project path made real (static buffer)
double      GuiDraw_Time(void);                        // seconds (0 before there is a window)
Color       GuiDraw_Tint(Color a, Color m);
Color       GuiDraw_Fade(Color c, float k);
Rectangle   GuiDraw_ClipAnd(Rectangle a, Rectangle b);
void        GuiDraw_Scissor(Rectangle r);
void        GuiDraw_Box(Rectangle r, Color fill, Color line, float border, float radius);
const Texture2D *GuiDraw_Texture(const char *name);    // NULL when missing / no window
// A theme box at r (pixels): flat or nine-patch, multiplied by m; scale = pixels per unit
void        GuiDraw_Style(const ThemeStyle *s, Rectangle r, Color m, float scale);
void        GuiDraw_NinePatch(const Texture2D *t, float l, float tp, float rt, float b, Rectangle dst, float scale, Color tint);
void        GuiDraw_Text(Rectangle r, const char *text, const char *font, float px, Color c, int align, int valign, bool wrap, bool shadow);
float       GuiDraw_TextWidth(const char *font, float px, const char *s, int len);   // pixels
const Font *GuiDraw_Font(const char *name, float px);  // NULL before there is a window
void        GuiDraw_Line(const Font *f, const char *s, int len, Vector2 at, float px, Color c);
// What an element's theme is: the canvas's, or NULL when it names none (widgets use their fields)
const Theme *GuiTheme_Of(const World *world, GuiIds *g, Entity canvas);

// ---- gui_rich.c: Label text with [b] [u] [s] [color=#rrggbb] [size=N] [img=path] tags ----
Vector2 GuiRich_Measure(const char *font, float px, const char *text, bool wrap, float max_w);   // pixels
void    GuiRich_Draw(Rectangle r, const char *text, const char *font, float px, Color c, int align, int valign, bool wrap, bool shadow);

// ---- gui_widgets.c: ScrollBox, ListBox, Dropdown, Tabs ----
int   GuiLines_Count(const char *lines);
bool  GuiLines_Get(const char *lines, int i, char *out, size_t cap);
void  GuiLines_Set(char *lines, size_t cap, const char *const *items, int n);
typedef struct { Vector2 mouse; bool in_view; float wheel; bool press, down, release; Entity target; } GuiPointer;
// Scroll wheel, scroll bars, list rows, dropdown popups and tab titles. True when the pointer
// went to one of them (the press must not go on to the element under it); *wants is set when
// the mouse is over something that takes it (an open popup)
bool  GuiWidgets_Pointer(World *world, GuiIds *g, const GuiPointer *p, bool *wants);
void  GuiWidgets_Draw(const World *world, GuiIds *g, const GuiItem *it, const Theme *th);
void  GuiWidgets_DrawOverlay(const World *world, GuiIds *g, const GuiItem *items, int n);   // scroll bars, open dropdown lists
Rectangle GuiTabs_Content(const CTabs *t, Rectangle r);   // where the pages go (r: the tabs element), any unit
void  GuiWidgets_Reset(void);
typedef enum { GUI_KEY_UP, GUI_KEY_DOWN, GUI_KEY_LEFT, GUI_KEY_RIGHT, GUI_KEY_ACCEPT, GUI_KEY_CANCEL } GuiKey;
bool  GuiWidgets_Key(World *world, GuiIds *g, Entity entity, GuiKey key);   // a list, dropdown or tabs takes the key: true
void  GuiWidgets_Close(void);
Rectangle GuiLayout_Screen(void);                       // the last layout's screen (pixels)
bool  GuiWidgets_Open(void);                            // a dropdown list is open

// ---- gui_data.c: DataTable, NodeView, LineChart ----
bool  GuiData_Pointer(World *world, GuiIds *g, const GuiPointer *p);   // wheel, drags, clicks; true: the press is used
void  GuiData_Draw(const World *world, GuiIds *g, const GuiItem *it, const Theme *th);
bool  GuiData_Key(World *world, GuiIds *g, Entity entity, GuiKey key);
bool  GuiData_Focusable(const World *world, GuiIds *g, Entity entity);
void  GuiData_Reset(void);

// ---- gui_minimap.c ----
void  GuiMinimap_Draw(const World *world, GuiIds *g, const GuiItem *it, const Theme *th, const CMinimap *m);
bool  GuiMinimap_Pointer(World *world, GuiIds *g, const GuiItem *it, CMinimap *m, const GuiPointer *p);   // true: the press is used
void  GuiMinimap_Drag(World *world, GuiIds *g, const GuiPointer *p);                                       // a drag that began on a minimap
bool  GuiMinimap_Dragging(void);
void  GuiMinimap_Reset(void);

// ---- gui_nav.c: keyboard / gamepad focus ----
void  GuiNav_Update(World *world, GuiIds *g, bool typing);
bool  GuiNav_TookKeys(void);
void  GuiNav_Skip(void);                                // no navigation this frame
void  GuiNav_Mouse(World *world, GuiIds *g, Entity clicked);   // a click moves the focus there and hides the ring
void  GuiNav_DrawRing(const World *world, GuiIds *g, const GuiItem *items, int n);
void  GuiNav_Reset(void);

// ---- tween.c, locale.c ----
void  GuiTween_Update(World *world, GuiIds *g, float dt);
void  GuiLoc_Update(World *world, GuiIds *g);
int   GuiLoc_Version(void);

#endif
