#ifndef ENGINE_GUI_INTERNAL_H
#define ENGINE_GUI_INTERNAL_H
// What gui.c, gui_draw.c and gui_lua.c share.
#include "engine/gui.h"

typedef struct {
    ComponentId canvas, control, panel, label, image, button, textbox, checkbox, slider, progress, container;
    ComponentId hierarchy, name;
} GuiIds;
GuiIds Gui_Ids(const World *w);
void  *Gui_Get(const World *w, Entity e, ComponentId id);      // NULL for COMPONENT_NONE too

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
Rectangle GuiLayout_CanvasRect(const World *w, Entity canvas);   // ENTITY_NULL: the default canvas

// gui_draw.c: the size an element's own content needs (text, a picture), canvas units, with
// fonts at 'scale' pixels per unit
Vector2 GuiDraw_ContentMin(const World *w, GuiIds *g, Entity e, float scale);

// gui.c: the focused TextBox's caret (bytes) and the time since it last moved
int   GuiInput_Caret(void);
float GuiInput_Blink(void);

#endif
