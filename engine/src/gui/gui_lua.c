#include "gui/gui_internal.h"
#include "engine/script.h"
#include "engine/scene.h"
#include "scripting/script_internal.h"
#include "scripting/script_vm.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The UI table in Lua, and this frame's UI events passed to scripts (gui.h).

#define CONNECTIONS_KEY "eb.ui_connections"     // registry: entity -> event name -> { fn, ... }

static Entity alive(lua_State *L, int idx) {
    Entity entity = Script_CheckEntity(L, idx);
    if (!entity || !World_IsAlive(Script_ContextWorld(L), entity)) luaL_error(L, "UI: entity %d is not alive", (int)entity);
    return entity;
}

static int l_find(lua_State *L) {
    Script_PushEntity(L, Gui_Find(Script_ContextWorld(L), luaL_checkstring(L, 1)));
    return 1;
}

static int l_text(lua_State *L) {
    lua_pushstring(L, Gui_Text(Script_ContextWorld(L), alive(L, 1)));
    return 1;
}

static int l_set_text(lua_State *L) {
    Entity entity = alive(L, 1);
    const char *s = luaL_tolstring(L, 2, NULL);
    if (!Gui_SetText(Script_ContextWorld(L), entity, s))
        return luaL_error(L, "UI.set_text: the entity has no Label, Button, TextBox or CheckBox");
    return 0;
}

static bool set_visible(lua_State *L, Entity entity, bool on) {
    World *world = Script_ContextWorld(L);
    GuiIds g = Gui_Ids(world);
    CControl *c = Gui_Get(world, entity, g.control);
    CCanvas *cv = Gui_Get(world, entity, g.canvas);
    if (c) c->visible = on;
    if (cv) cv->visible = on;
    return c || cv;
}

static int l_show(lua_State *L) {
    Entity entity = alive(L, 1);
    bool on = lua_isnoneornil(L, 2) ? true : lua_toboolean(L, 2);
    if (!set_visible(L, entity, on)) return luaL_error(L, "UI.show: the entity has no Control or Canvas");
    return 0;
}

static int l_hide(lua_State *L) {
    if (!set_visible(L, alive(L, 1), false)) return luaL_error(L, "UI.hide: the entity has no Control or Canvas");
    return 0;
}

static int l_visible(lua_State *L) {
    lua_pushboolean(L, Gui_IsVisible(Script_ContextWorld(L), alive(L, 1)));
    return 1;
}

static int l_rect(lua_State *L) {
    Rectangle r = Gui_Rect(Script_ContextWorld(L), alive(L, 1));
    lua_createtable(L, 0, 4);
    lua_pushnumber(L, r.x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, r.y); lua_setfield(L, -2, "y");
    lua_pushnumber(L, r.width); lua_setfield(L, -2, "w");
    lua_pushnumber(L, r.height); lua_setfield(L, -2, "h");
    return 1;
}

// UI.mouse(e) -> x, y: the mouse in the space e's offsets use (canvas units from its parent's top left), so
// setting offset_left/top to it puts e under the mouse. nil if the mouse is outside the game view.
// The mouse in game-view pixels; false when it is outside the view
bool Gui_ViewMouse(Vector2 *out) {
    Vector2 m = GetMousePosition();
    Rectangle view = Gui_ViewArea();
    if (view.width <= 0 || view.height <= 0) view = (Rectangle){ 0, 0, (float)GetScreenWidth(), (float)GetScreenHeight() };
    if (m.x < view.x || m.y < view.y || m.x >= view.x + view.width || m.y >= view.y + view.height) return false;
    out->x = m.x - view.x; out->y = m.y - view.y;
    return true;
}

static int l_mouse(lua_State *L) {
    World *world = Script_ContextWorld(L);
    Entity entity = alive(L, 1);
    Vector2 m;
    if (!Gui_ViewMouse(&m)) return 0;
    Rectangle sr = Gui_ScreenRect(world, entity), r = Gui_Rect(world, entity), p = Gui_ParentRect(world, entity);
    float scale = Gui_Scale(world, entity);
    if (scale <= 0) return 0;
    lua_pushnumber(L, (m.x - sr.x) / scale + r.x - p.x);
    lua_pushnumber(L, (m.y - sr.y) / scale + r.y - p.y);
    return 2;
}

// UI.pick() -> the topmost visible element under the mouse that does not ignore it, or nil
static int l_pick(lua_State *L) {
    Vector2 m;
    Entity entity = Gui_ViewMouse(&m) ? Gui_PickMouse(Script_ContextWorld(L), m) : ENTITY_NULL;
    if (entity) Script_PushEntity(L, entity); else lua_pushnil(L);
    return 1;
}

static int l_mouse_down(lua_State *L) { lua_pushboolean(L, IsMouseButtonDown((int)luaL_optinteger(L, 1, MOUSE_BUTTON_LEFT))); return 1; }

static int l_wheel(lua_State *L) { lua_pushnumber(L, Gui_WantsMouse() ? GetMouseWheelMove() : 0.0f); return 1; }

static int l_focus(lua_State *L) {
    Entity entity = lua_isnoneornil(L, 1) ? ENTITY_NULL : alive(L, 1);
    Gui_Focus(Script_ContextWorld(L), entity);
    return 0;
}

static int l_focused(lua_State *L) { Script_PushEntity(L, Gui_Focused()); return 1; }
static int l_wants_mouse(lua_State *L) { lua_pushboolean(L, Gui_WantsMouse()); return 1; }
static int l_wants_keyboard(lua_State *L) { lua_pushboolean(L, Gui_WantsKeyboard()); return 1; }
static int l_pressed(lua_State *L) { lua_pushboolean(L, Gui_Pressed(Script_CheckEntity(L, 1))); return 1; }

static int l_create(lua_State *L) {
    const char *kind = luaL_checkstring(L, 1);
    const char *name = luaL_optstring(L, 2, kind);
    Entity parent = lua_isnoneornil(L, 3) ? ENTITY_NULL : alive(L, 3);
    World *world = Script_ContextWorld(L);
    Entity entity = ENTITY_NULL;
    if (strcmp(kind, "Canvas") == 0) entity = Gui_CreateCanvas(world, name, parent);
    else {
        int k = 0;
        while (k < GUI_KIND_COUNT && strcmp(Gui_KindName((GuiKind)k), kind) != 0) k++;
        if (k == GUI_KIND_COUNT) return luaL_error(L, "UI.create: no kind of element is called %s", kind);
        entity = Gui_Create(world, (GuiKind)k, name, parent);
    }
    if (!entity) return luaL_error(L, "UI.create: the world is full");
    Script_PushEntity(L, entity);
    return 1;
}

// UI.connect(e, event, fn)
static int l_connect(lua_State *L) {
    Entity entity = alive(L, 1);
    const char *ev = luaL_checkstring(L, 2);
    luaL_checktype(L, 3, LUA_TFUNCTION);
    int t = 0;
    while (t < GUI_EVENT_COUNT && strcmp(Gui_EventName((GuiEventType)t), ev) != 0) t++;
    if (t == GUI_EVENT_COUNT) return luaL_error(L, "UI.connect: no event is called %s", ev);
    lua_getfield(L, LUA_REGISTRYINDEX, CONNECTIONS_KEY);
    lua_rawgeti(L, -1, (lua_Integer)entity);
    if (lua_isnil(L, -1)) { lua_pop(L, 1); lua_newtable(L); lua_pushvalue(L, -1); lua_rawseti(L, -3, (lua_Integer)entity); }
    if (lua_getfield(L, -1, ev) == LUA_TNIL) { lua_pop(L, 1); lua_newtable(L); lua_pushvalue(L, -1); lua_setfield(L, -3, ev); }
    lua_pushvalue(L, 3);
    lua_rawseti(L, -2, (lua_Integer)lua_rawlen(L, -2) + 1);
    return 0;
}

// UI.tween(e, "Control.modulate.a", to, seconds [, ease [, delay]]) -> the tween entity (nil when e has no such number)
static int l_tween(lua_State *L) {
    Entity entity = alive(L, 1);
    const char *prop = luaL_checkstring(L, 2);
    float to = (float)luaL_checknumber(L, 3), dur = (float)luaL_optnumber(L, 4, 0.3);
    GuiEase ease = GUI_EASE_OUT_QUAD;
    if (lua_isstring(L, 5)) {
        const char *name = lua_tostring(L, 5);
        int k = 0;
        char norm[32];
        for (; k < GUI_EASE_COUNT; k++) {
            const char *n = Gui_EaseName((GuiEase)k);
            int i = 0, j = 0;                      // "out_quad" matches "Out quad"
            for (; n[i] && j < (int)sizeof norm - 1; i++) norm[j++] = n[i] == ' ' || n[i] == '-' ? '_' : (char)((n[i] >= 'A' && n[i] <= 'Z') ? n[i] + 32 : n[i]);
            norm[j] = 0;
            if (strcmp(norm, name) == 0) break;
        }
        if (k == GUI_EASE_COUNT) return luaL_error(L, "UI.tween: no ease is called %s", name);
        ease = (GuiEase)k;
    }
    Entity t = Gui_Tween(Script_ContextWorld(L), entity, prop, to, dur, ease, (float)luaL_optnumber(L, 6, 0));
    if (t) Script_PushEntity(L, t); else lua_pushnil(L);
    return 1;
}
static int l_stop_tweens(lua_State *L) { Gui_StopTweens(Script_ContextWorld(L), alive(L, 1)); return 0; }
static int l_tr(lua_State *L) { lua_pushstring(L, Gui_Translate(luaL_checkstring(L, 1))); return 1; }
static int l_set_language(lua_State *L) { lua_pushboolean(L, Gui_SetLanguage(luaL_checkstring(L, 1))); return 1; }
static int l_language(lua_State *L) { lua_pushstring(L, Gui_Language()); return 1; }
static int l_languages(lua_State *L) {
    lua_createtable(L, Gui_LanguageCount(), 0);
    for (int i = 0; i < Gui_LanguageCount(); i++) { lua_pushstring(L, Gui_LanguageAt(i)); lua_rawseti(L, -2, i + 1); }
    return 1;
}
static int l_load_strings(lua_State *L) { lua_pushboolean(L, Gui_LoadStrings(luaL_checkstring(L, 1))); return 1; }
static int l_nav_focus(lua_State *L) {
    if (!lua_isnoneornil(L, 1)) Gui_NavFocus(Script_ContextWorld(L), alive(L, 1));
    Script_PushEntity(L, Gui_NavFocused());
    return 1;
}

// The picked index and the lines of a ListBox, Dropdown or Tabs
static int32_t *picked(World *world, Entity entity, char **lines, size_t *cap) {
    GuiIds g = Gui_Ids(world);
    CListBox *lb = Gui_Get(world, entity, g.listbox);
    if (lb) { *lines = lb->items; *cap = sizeof lb->items; return &lb->selected; }
    CDropdown *d = Gui_Get(world, entity, g.dropdown);
    if (d) { *lines = d->items; *cap = sizeof d->items; return &d->selected; }
    CTabs *t = Gui_Get(world, entity, g.tabs);
    if (t) { *lines = t->titles; *cap = sizeof t->titles; return &t->current; }
    return NULL;
}
static int l_open(lua_State *L) {
    Gui_OpenDropdown(Script_ContextWorld(L), alive(L, 1), lua_isnoneornil(L, 2) ? true : lua_toboolean(L, 2));
    return 0;
}
static int32_t *data_selected(World *world, Entity entity) {
    GuiIds g = Gui_Ids(world);
    CDataTable *t = Gui_Get(world, entity, g.datatable);
    if (t) return &t->selected;
    CNodeView *v = Gui_Get(world, entity, g.nodeview);
    return v ? &v->selected : NULL;
}
static int l_selected(lua_State *L) {
    char *lines; size_t cap;
    int32_t *ds = data_selected(Script_ContextWorld(L), alive(L, 1));
    if (ds) { lua_pushinteger(L, *ds); return 1; }
    int32_t *sel = picked(Script_ContextWorld(L), alive(L, 1), &lines, &cap);
    if (!sel) return luaL_error(L, "UI.selected: the entity has no ListBox, Dropdown or Tabs");
    lua_pushinteger(L, *sel);
    return 1;
}
static int l_select(lua_State *L) {
    char *lines; size_t cap;
    Entity entity = alive(L, 1);
    int32_t *ds = data_selected(Script_ContextWorld(L), entity);
    if (ds) {
        int32_t v = (int32_t)luaL_checkinteger(L, 2);
        if (*ds != v) { *ds = v; Gui_Emit(GUI_EVENT_SELECTED, entity, (float)v); }
        return 0;
    }
    int32_t *sel = picked(Script_ContextWorld(L), entity, &lines, &cap);
    if (!sel) return luaL_error(L, "UI.select: the entity has no ListBox, Dropdown or Tabs");
    int i = (int)luaL_checkinteger(L, 2);
    if (i >= GuiLines_Count(lines)) i = GuiLines_Count(lines) - 1;
    if (i < -1) i = -1;
    if (*sel != i) { *sel = i; Gui_Emit(GUI_EVENT_SELECTED, entity, (float)i); }
    return 0;
}
static int l_items(lua_State *L) {
    char *lines; size_t cap;
    if (!picked(Script_ContextWorld(L), alive(L, 1), &lines, &cap)) return luaL_error(L, "UI.items: the entity has no ListBox, Dropdown or Tabs");
    int n = GuiLines_Count(lines);
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) { char b[256]; GuiLines_Get(lines, i, b, sizeof b); lua_pushstring(L, b); lua_rawseti(L, -2, i + 1); }
    return 1;
}
static int l_set_items(lua_State *L) {
    char *lines; size_t cap;
    int32_t *sel = picked(Script_ContextWorld(L), alive(L, 1), &lines, &cap);
    if (!sel) return luaL_error(L, "UI.set_items: the entity has no ListBox, Dropdown or Tabs");
    luaL_checktype(L, 2, LUA_TTABLE);
    const char *items[256];
    int n = (int)lua_rawlen(L, 2);
    if (n > 256) n = 256;
    luaL_checkstack(L, 2 * n + 4, "UI.set_items: too many items");
    for (int i = 0; i < n; i++) { lua_rawgeti(L, 2, i + 1); items[i] = luaL_tolstring(L, -1, NULL); }   // both stay on the stack, keeping the strings alive
    GuiLines_Set(lines, cap, items, n);
    if (*sel >= GuiLines_Count(lines)) *sel = GuiLines_Count(lines) - 1;
    return 0;
}


// ---- DataTable, NodeView, LineChart ----

static CDataTable *table_of(lua_State *L, const char *fn, Entity e) {
    CDataTable *t = Gui_Get(Script_ContextWorld(L), e, Gui_Ids(Script_ContextWorld(L)).datatable);
    if (!t) luaL_error(L, "UI.%s: the entity has no DataTable", fn);
    return t;
}

static int l_set_row_count(lua_State *L) {
    CDataTable *t = table_of(L, "set_row_count", alive(L, 1));
    lua_Integer n = luaL_checkinteger(L, 2);
    t->row_count = n < 0 ? 0 : n > 100000000 ? 100000000 : (int32_t)n;
    if (t->selected >= t->row_count) t->selected = -1;
    return 0;
}

// UI.set_cells(table, first_row, { {"a", "b"}, {"c", "d"} }): the rows from first_row (0-based); values may be numbers
static int l_set_cells(lua_State *L) {
    Entity e = alive(L, 1);
    table_of(L, "set_cells", e);
    int first = (int)luaL_checkinteger(L, 2);
    luaL_checktype(L, 3, LUA_TTABLE);
    int rows = (int)lua_rawlen(L, 3);
    if (rows > 512) rows = 512;
    int cols = 0;
    for (int r = 0; r < rows; r++) {
        lua_rawgeti(L, 3, r + 1);
        if (lua_istable(L, -1)) { int n = (int)lua_rawlen(L, -1); if (n > cols) cols = n; }
        lua_pop(L, 1);
    }
    if (cols > 16) cols = 16;
    const char **cells = calloc((size_t)(rows * cols + 1), sizeof *cells);
    char *text = malloc((size_t)(rows * cols + 1) * 64);
    if (!cells || !text) { free(cells); free(text); return luaL_error(L, "UI.set_cells: out of memory"); }
    for (int r = 0; r < rows; r++) {
        lua_rawgeti(L, 3, r + 1);
        if (lua_istable(L, -1))
            for (int c = 0; c < cols; c++) {
                lua_rawgeti(L, -1, c + 1);
                char *slot = text + (size_t)(r * cols + c) * 64;
                if (lua_isnil(L, -1)) slot[0] = 0;
                else { snprintf(slot, 64, "%s", luaL_tolstring(L, -1, NULL)); lua_pop(L, 1); }    // tolstring's copy
                lua_pop(L, 1);
                cells[r * cols + c] = slot;
            }
        lua_pop(L, 1);
    }
    Gui_SetTableCells(Script_ContextWorld(L), e, first, rows, cols, cells);
    free(cells); free(text);
    return 0;
}

static int l_view(lua_State *L) {
    CDataTable *t = table_of(L, "view", alive(L, 1));
    lua_pushinteger(L, t->view_first);
    lua_pushinteger(L, t->view_count);
    return 2;
}

static int l_sort(lua_State *L) {                      // the column and whether it is descending; -1: none
    CDataTable *t = table_of(L, "sort", alive(L, 1));
    lua_pushinteger(L, t->sort_column);
    lua_pushboolean(L, t->sort_descending);
    return 2;
}

static Color color_at(lua_State *L, int idx, Color fallback) {
    if (!lua_istable(L, idx)) return fallback;
    Color c = { 255, 255, 255, 255 };
    unsigned char *f[4] = { &c.r, &c.g, &c.b, &c.a };
    for (int i = 0; i < 4; i++) {
        lua_rawgeti(L, idx, i + 1);
        if (lua_isnumber(L, -1)) { lua_Number v = lua_tonumber(L, -1); *f[i] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v); }
        lua_pop(L, 1);
    }
    return c;
}

static float field_num(lua_State *L, int idx, const char *key, float fallback) {
    lua_getfield(L, idx, key);
    float v = lua_isnumber(L, -1) ? (float)lua_tonumber(L, -1) : fallback;
    lua_pop(L, 1);
    return v;
}

// UI.set_nodes(view, { {id=1, x=0, y=0, w=160, h=48, text="Fire", color={r,g,b}} ... }, { {from=1, to=2, color=...} ... })
static int l_set_nodes(lua_State *L) {
    Entity e = alive(L, 1);
    if (!Gui_Get(Script_ContextWorld(L), e, Gui_Ids(Script_ContextWorld(L)).nodeview)) return luaL_error(L, "UI.set_nodes: the entity has no NodeView");
    luaL_checktype(L, 2, LUA_TTABLE);
    int nn = (int)lua_rawlen(L, 2), nl = lua_istable(L, 3) ? (int)lua_rawlen(L, 3) : 0;
    GuiNode *nodes = calloc((size_t)nn + 1, sizeof *nodes);
    GuiLink *links = calloc((size_t)nl + 1, sizeof *links);
    if (!nodes || !links) { free(nodes); free(links); return luaL_error(L, "UI.set_nodes: out of memory"); }
    for (int i = 0; i < nn; i++) {
        lua_rawgeti(L, 2, i + 1);
        int t = lua_gettop(L);
        nodes[i].id = (int32_t)field_num(L, t, "id", (float)i);
        nodes[i].x = field_num(L, t, "x", 0); nodes[i].y = field_num(L, t, "y", 0);
        nodes[i].w = field_num(L, t, "w", 160); nodes[i].h = field_num(L, t, "h", 48);
        lua_getfield(L, t, "text");
        snprintf(nodes[i].text, sizeof nodes[i].text, "%s", lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        lua_pop(L, 1);
        lua_getfield(L, t, "color");
        nodes[i].color = color_at(L, lua_gettop(L), (Color){ 0 });
        lua_pop(L, 2);
    }
    for (int i = 0; i < nl; i++) {
        lua_rawgeti(L, 3, i + 1);
        int t = lua_gettop(L);
        links[i].from = (int32_t)field_num(L, t, "from", -1); links[i].to = (int32_t)field_num(L, t, "to", -1);
        lua_getfield(L, t, "color");
        links[i].color = color_at(L, lua_gettop(L), (Color){ 0 });
        lua_pop(L, 2);
    }
    Gui_SetNodes(Script_ContextWorld(L), e, nodes, nn, links, nl);
    free(nodes); free(links);
    return 0;
}

static int l_frame_nodes(lua_State *L) {
    World *world = Script_ContextWorld(L);
    CNodeView *v = Gui_Get(world, alive(L, 1), Gui_Ids(world).nodeview);
    if (!v) return luaL_error(L, "UI.frame_nodes: the entity has no NodeView");
    v->fit = true;
    return 0;
}

// UI.set_series(chart, index, values, name?, color?): index from 1 to 8; values are numbers
static int l_set_series(lua_State *L) {
    Entity e = alive(L, 1);
    World *world = Script_ContextWorld(L);
    if (!Gui_Get(world, e, Gui_Ids(world).linechart)) return luaL_error(L, "UI.set_series: the entity has no LineChart");
    int index = (int)luaL_checkinteger(L, 2) - 1;
    luaL_checktype(L, 3, LUA_TTABLE);
    int n = (int)lua_rawlen(L, 3);
    if (n > GUI_CHART_MAX_POINTS) n = GUI_CHART_MAX_POINTS;
    float *v = malloc(sizeof *v * ((size_t)n + 1));
    if (!v) return luaL_error(L, "UI.set_series: out of memory");
    for (int i = 0; i < n; i++) { lua_rawgeti(L, 3, i + 1); v[i] = lua_isnumber(L, -1) ? (float)lua_tonumber(L, -1) : NAN; lua_pop(L, 1); }
    static const Color palette[GUI_CHART_SERIES] = { { 90, 160, 255, 255 }, { 255, 140, 80, 255 }, { 110, 210, 130, 255 }, { 240, 210, 90, 255 },
                                                       { 200, 120, 240, 255 }, { 90, 220, 220, 255 }, { 240, 110, 130, 255 }, { 180, 180, 180, 255 } };
    Color c = index >= 0 && index < GUI_CHART_SERIES ? palette[index] : palette[0];
    bool ok = Gui_SetChartSeries(world, e, index, luaL_optstring(L, 4, ""), color_at(L, 5, c), v, n);
    free(v);
    if (!ok) return luaL_error(L, "UI.set_series: the index must be from 1 to %d", GUI_CHART_SERIES);
    return 0;
}

// UI.entities_in_rect(x, y, w, h, component?): the entities (with a Model, or that component) whose position is in a
// rectangle of the screen, in pixels of the game's window: a box dragged over units
// UI.mouse_position() -> x, y: the mouse in the game's pixels (what Physics.pick and UI.entities_in_rect use); nil when it is outside the view
static int l_mouse_position(lua_State *L) {
    Vector2 m;
    if (!Gui_ViewMouse(&m)) { lua_pushnil(L); return 1; }
    lua_pushnumber(L, m.x); lua_pushnumber(L, m.y);
    return 2;
}

static int l_entities_in_rect(lua_State *L) {
    World *world = Script_ContextWorld(L);
    Rectangle screen = GuiLayout_Screen();
    Rectangle r = { (float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3), (float)luaL_checknumber(L, 4) };
    enum { MAX = 4096 };
    Entity *list = malloc(sizeof *list * MAX);
    if (!list) return luaL_error(L, "UI.entities_in_rect: out of memory");
    int n = Scene_EntitiesInRect(world, (int)screen.width, (int)screen.height, r, luaL_optstring(L, 5, ""), list, MAX);
    if (n > MAX) n = MAX;
    lua_createtable(L, n, 0);
    for (int i = 0; i < n; i++) { Script_PushEntity(L, list[i]); lua_rawseti(L, -2, i + 1); }
    free(list);
    return 1;
}

void Gui_OpenLua(ScriptVM *vm) {
    static const luaL_Reg fns[] = {
        { "find", l_find }, { "text", l_text }, { "set_text", l_set_text },
        { "show", l_show }, { "hide", l_hide }, { "visible", l_visible }, { "rect", l_rect },
        { "focus", l_focus }, { "focused", l_focused }, { "wants_mouse", l_wants_mouse },
        { "wants_keyboard", l_wants_keyboard }, { "pressed", l_pressed }, { "create", l_create }, { "mouse", l_mouse }, { "pick", l_pick }, { "wheel", l_wheel }, { "mouse_down", l_mouse_down },
        { "connect", l_connect }, { "tween", l_tween }, { "stop_tweens", l_stop_tweens },
        { "translate", l_tr }, { "set_language", l_set_language }, { "language", l_language }, { "languages", l_languages },
        { "load_strings", l_load_strings }, { "navigation_focus", l_nav_focus },
        { "entities_in_rect", l_entities_in_rect }, { "mouse_position", l_mouse_position }, { "set_row_count", l_set_row_count }, { "set_cells", l_set_cells }, { "view", l_view }, { "sort", l_sort },
        { "set_nodes", l_set_nodes }, { "frame_nodes", l_frame_nodes }, { "set_series", l_set_series },
        { "open", l_open }, { "selected", l_selected }, { "select", l_select }, { "items", l_items }, { "set_items", l_set_items }, { NULL, NULL },
    };
    lua_State *L = ScriptVM_Lua(vm);
    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, CONNECTIONS_KEY);
    Script_OpenModule(L, "UI", fns);
}

// The event's value for Lua: nothing, a bool, the text, or a number. Pushes 0 or 1 values.
static int push_value(lua_State *L, World *world, const GuiEvent *ev) {
    switch (ev->type) {
    case GUI_EVENT_TOGGLED: lua_pushboolean(L, ev->value != 0); return 1;
    case GUI_EVENT_TEXT_CHANGED: case GUI_EVENT_TEXT_SUBMITTED: lua_pushstring(L, Gui_Text(world, ev->entity)); return 1;
    case GUI_EVENT_VALUE_CHANGED: case GUI_EVENT_TWEEN_FINISHED: lua_pushnumber(L, ev->value); return 1;
    case GUI_EVENT_SELECTED: case GUI_EVENT_SORT: case GUI_EVENT_VIEW: case GUI_EVENT_MAP_CLICKED: lua_pushinteger(L, (lua_Integer)ev->value); return 1;
    default: return 0;
    }
}

void Gui_DispatchLua(ScriptVM *vm) {
    if (!vm || !Gui_EventCount()) return;
    lua_State *L = ScriptVM_Lua(vm);
    World *world = ScriptVM_World(vm);
    for (int i = 0; i < Gui_EventCount(); i++) {
        const GuiEvent *ev = Gui_EventAt(i);
        if (!World_IsAlive(world, ev->entity)) continue;
        const char *name = Gui_EventName(ev->type);
        char method[48];
        snprintf(method, sizeof method, "on_%s", name);
        int n = push_value(L, world, ev);
        Script_CallMethodN(vm, ev->entity, method, n);     // the element's own script

        int top = lua_gettop(L);
        lua_getfield(L, LUA_REGISTRYINDEX, CONNECTIONS_KEY);
        if (lua_istable(L, -1) && lua_rawgeti(L, -1, (lua_Integer)ev->entity) == LUA_TTABLE &&
            lua_getfield(L, -1, name) == LUA_TTABLE) {
            int list = lua_gettop(L);
            lua_Integer count = (lua_Integer)lua_rawlen(L, list);
            for (lua_Integer k = 1; k <= count; k++) {
                lua_rawgeti(L, list, k);
                Script_PushEntity(L, ev->entity);
                int v = push_value(L, world, ev);
                vm->current = ev->entity;                     // what it adds belongs to the element
                Script_PCall(vm, 1 + v, 0);
                vm->current = ENTITY_NULL;
            }
        }
        lua_settop(L, top);
    }
}
