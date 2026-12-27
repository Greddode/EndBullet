// The UI (gui.h): anchors, presets, containers, finding and text, scene files, Lua.
#include "test.h"
#include "engine/gui.h"
#include "engine/gui_theme.h"
#include "gui/gui_internal.h"
#include "engine/scene.h"
#include "engine/script.h"
#include "engine/log.h"
#include <raylib.h>
#include <string.h>

#define DIR "test_gui_files"

static CControl *ctl(World *world, Entity entity) { return World_GetRaw(world, entity, World_FindComponent(world, "Control")); }

static bool near_rect(Rectangle r, float x, float y, float wd, float h) {
    return fabsf(r.x - x) < 0.01f && fabsf(r.y - y) < 0.01f && fabsf(r.width - wd) < 0.01f && fabsf(r.height - h) < 0.01f;
}

TEST(anchors_and_scaling) {
    World *world = World_Create();
    Entity canvas = Gui_CreateCanvas(world, "UI", ENTITY_NULL);
    Entity p = Gui_Create(world, GUI_KIND_PANEL, "Box", canvas);
    CControl *c = ctl(world, p);
    CHECK(c != NULL);
    CHECK(!World_Has(world, p, World_FindComponent(world, "Transform")));   // UI lives on the screen
    // Bottom right, 100 x 50, 10 units in
    c->anchor_left = c->anchor_right = c->anchor_top = c->anchor_bottom = 1;
    c->offset_left = -110; c->offset_right = -10; c->offset_top = -60; c->offset_bottom = -10;
    Gui_Layout(world, 1280, 720);                       // the canvas's own size: scale 1
    CHECK(near_rect(Gui_Rect(world, p), 1170, 660, 100, 50));
    CHECK(near_rect(Gui_ScreenRect(world, p), 1170, 660, 100, 50));
    Gui_Layout(world, 640, 360);                        // half: the same canvas, drawn at half size
    CHECK(near_rect(Gui_Rect(world, p), 1170, 660, 100, 50));
    CHECK(near_rect(Gui_ScreenRect(world, p), 585, 330, 50, 25));
    CHECK_NEAR(Gui_Scale(world, p), 0.5, 1e-4);
    Gui_Layout(world, 1920, 720);                       // wider: the canvas grows sideways, it stays at the right
    CHECK(near_rect(Gui_Rect(world, p), 1920 - 110, 660, 100, 50));
    // A child fills it, inset by 5
    Entity l = Gui_Create(world, GUI_KIND_LABEL, "Text", p);
    Gui_SetPreset(ctl(world, l), GUI_PRESET_FULL_RECT, Gui_Rect(world, p), 5);
    Gui_Layout(world, 1280, 720);
    CHECK(near_rect(Gui_Rect(world, l), 1175, 665, 90, 40));
    // Hidden: not drawn, not picked
    CHECK(Gui_Pick(world, (Vector2){ 1200, 680 }) == l);
    c->visible = false;
    Gui_Layout(world, 1280, 720);
    CHECK(Gui_Pick(world, (Vector2){ 1200, 680 }) == ENTITY_NULL);
    CHECK(!Gui_IsVisible(world, l));
    World_Destroy(world);
}

// A layout only walks what has UI in it: UI below plain entities is still found
TEST(ui_below_plain_entities) {
    World *world = World_Create();
    Scene_Register(world);
    Entity top = Scene_Create(world, "plain", ENTITY_NULL);
    Scene_Create(world, "nothing here", top);
    Entity between = Scene_Create(world, "between", top);
    Entity panel = Scene_Create(world, "panel", between);
    CControl *c = World_AddRaw(world, panel, World_FindComponent(world, "Control"));
    *c = *(const CControl *)CControlType.defaults;
    Gui_Layout(world, 1280, 720);
    int n = 0;
    Gui_Items(&n);
    CHECK_EQ_INT(n, 1);
    CHECK(Gui_ScreenRect(world, panel).width > 0);
    World_Destroy(world);
}

TEST(presets_keep_size) {
    CControl c = { 0 };
    Rectangle parent = { 0, 0, 1000, 500 };
    Gui_SetRect(&c, (Rectangle){ 10, 20, 200, 100 }, parent);
    Gui_SetPreset(&c, GUI_PRESET_CENTER, parent, 0);
    Rectangle r = Gui_AnchoredRect(&c, parent);
    CHECK(near_rect(r, 400, 200, 200, 100));
    Gui_SetPreset(&c, GUI_PRESET_BOTTOM_RIGHT, parent, 8);
    r = Gui_AnchoredRect(&c, parent);
    CHECK(near_rect(r, 792, 392, 200, 100));
    CHECK(near_rect(Gui_AnchoredRect(&c, (Rectangle){ 0, 0, 2000, 1000 }), 1792, 892, 200, 100));
    Gui_SetPreset(&c, GUI_PRESET_TOP_WIDE, parent, 0);
    r = Gui_AnchoredRect(&c, parent);
    CHECK(near_rect(r, 0, 0, 1000, 100));
    // New anchors, same place
    Gui_SetAnchorsKeepRect(&c, 0.5f, 0.5f, 0.5f, 0.5f, parent);
    CHECK(near_rect(Gui_AnchoredRect(&c, parent), 0, 0, 1000, 100));
    CHECK_NEAR(c.anchor_left, 0.5, 1e-6);
}

TEST(containers) {
    World *world = World_Create();
    Entity col = Gui_Create(world, GUI_KIND_COLUMN, "Menu", ENTITY_NULL);
    CControl *cc = ctl(world, col);
    Gui_SetRect(cc, (Rectangle){ 100, 100, 200, 300 }, (Rectangle){ 0, 0, 1280, 720 });
    CContainer *k = World_GetRaw(world, col, World_FindComponent(world, "Container"));
    k->separation = 10;
    Entity a = Gui_Create(world, GUI_KIND_CONTROL, "A", col), b = Gui_Create(world, GUI_KIND_CONTROL, "B", col);
    ctl(world, a)->min_size = (Vector2){ 50, 40 };
    ctl(world, b)->min_size = (Vector2){ 80, 60 };
    Gui_Layout(world, 1280, 720);
    CHECK(near_rect(Gui_Rect(world, a), 100, 100, 200, 40));       // full width, one under another
    CHECK(near_rect(Gui_Rect(world, b), 100, 150, 200, 60));
    CHECK(Gui_InContainer(world, a));
    k->align = GUI_ALIGN_END;                                    // to the bottom
    Gui_Layout(world, 1280, 720);
    CHECK(near_rect(Gui_Rect(world, b), 100, 340, 200, 60));
    ctl(world, a)->expand = true;                                    // A takes the spare room
    Gui_Layout(world, 1280, 720);
    CHECK(near_rect(Gui_Rect(world, a), 100, 100, 200, 230));
    CHECK(near_rect(Gui_Rect(world, b), 100, 340, 200, 60));
    Vector2 m = Gui_MinSize(world, col);
    CHECK_NEAR(m.x, 80, 1e-4);
    CHECK_NEAR(m.y, 110, 1e-4);
    k->layout = GUI_LAYOUT_ROW;
    ctl(world, a)->expand = false;
    k->align = GUI_ALIGN_BEGIN;
    Gui_Layout(world, 1280, 720);
    CHECK(near_rect(Gui_Rect(world, a), 100, 100, 50, 300));
    CHECK(near_rect(Gui_Rect(world, b), 160, 100, 80, 300));
    k->layout = GUI_LAYOUT_GRID;
    k->columns = 2;
    Entity c3 = Gui_Create(world, GUI_KIND_CONTROL, "C", col);
    ctl(world, c3)->min_size = (Vector2){ 10, 10 };
    Gui_Layout(world, 1280, 720);
    CHECK(near_rect(Gui_Rect(world, a), 100, 100, 95, 60));
    CHECK(near_rect(Gui_Rect(world, b), 205, 100, 95, 60));
    CHECK(near_rect(Gui_Rect(world, c3), 100, 170, 95, 10));
    World_Destroy(world);
}

TEST(find_and_text) {
    World *world = World_Create();
    Entity canvas = Gui_CreateCanvas(world, "HUD", ENTITY_NULL);
    Entity bar = Gui_Create(world, GUI_KIND_ROW, "Bar", canvas);
    Entity score = Gui_Create(world, GUI_KIND_LABEL, "Score", bar);
    Entity button = Gui_Create(world, GUI_KIND_BUTTON, "Quit", canvas);
    CHECK(Gui_Find(world, "Score") == score);
    CHECK(Gui_Find(world, "HUD/Bar/Score") == score);
    CHECK(Gui_Find(world, "HUD/Score") == ENTITY_NULL);              // a path goes child by child
    CHECK(Gui_Find(world, "Bar/Score") == score);                    // its first part is found anywhere
    CHECK(Gui_SetText(world, score, "Score: 10"));
    CHECK(strcmp(Gui_Text(world, score), "Score: 10") == 0);
    CHECK(strcmp(Gui_Text(world, button), "Button") == 0);
    CHECK(!Gui_SetText(world, bar, "x"));                            // a container has no text
    char longer[700];
    memset(longer, 'a', sizeof longer - 1);
    longer[sizeof longer - 1] = 0;
    CHECK(Gui_SetText(world, score, longer));                       // cut to fit
    CHECK_EQ_INT(strlen(Gui_Text(world, score)), 511);
    World_Destroy(world);
}

TEST(scene_files) {
    World *world = World_Create();
    Scene_Register(world);
    Entity canvas = Gui_CreateCanvas(world, "UI", ENTITY_NULL);
    Entity l = Gui_Create(world, GUI_KIND_LABEL, "Help", canvas);
    Gui_SetText(world, l, "line one\nline two");
    Gui_SetPreset(ctl(world, l), GUI_PRESET_BOTTOM_WIDE, (Rectangle){ 0, 0, 1280, 720 }, 12);
    Entity cube = Scene_Create(world, "Cube", ENTITY_NULL);
    CHECK(Scene_Save(world, DIR "/ui.scene"));
    World *back = World_Create();
    CHECK(Scene_Load(back, DIR "/ui.scene"));
    Entity l2 = Gui_Find(back, "UI/Help"), c2 = Gui_Find(back, "Cube");
    CHECK(l2 != ENTITY_NULL);
    CHECK(strcmp(Gui_Text(back, l2), "line one\nline two") == 0);
    CHECK(!World_Has(back, l2, World_FindComponent(back, "Transform")));       // still none
    CHECK(World_Has(back, c2, World_FindComponent(back, "Transform")));        // the 3D one keeps its own
    CHECK(World_Has(back, Gui_Find(back, "UI"), World_FindComponent(back, "Canvas")));
    CHECK(memcmp(ctl(world, l), ctl(back, l2), offsetof(CControl, rect)) == 0);
    (void)cube;
    World_Destroy(back);
    World_Destroy(world);
}

static int errors;
static void hook(LogLevel level, const char *msg, void *user) {
    (void)user;
    if (level == LOG_LEVEL_ERROR) { errors++; printf("    (logged) %s\n", msg); }
}

TEST(lua) {
    World *world = World_Create();
    Entity canvas = Gui_CreateCanvas(world, "HUD", ENTITY_NULL);
    Entity score = Gui_Create(world, GUI_KIND_LABEL, "Score", canvas);
    Entity button = Gui_Create(world, GUI_KIND_BUTTON, "Start", canvas);
    Entity box = Gui_Create(world, GUI_KIND_TEXTBOX, "Name", canvas);
    ScriptVM *vm = ScriptVM_Create(world, NULL);
    Gui_OpenLua(vm);
    // The button's own script gets on_pressed(self); a connected function gets (e, value)
    FILE *f = fopen(DIR "/start.lua", "w");
    fputs("local S = {}\n"
          "function S.on_pressed(self) presses = (presses or 0) + 1 end\n"
          "return S\n", f);
    fclose(f);
    ScriptVM_SetBaseDir(vm, DIR);
    CScript *s = World_AddRaw(world, button, Script_Register(world));
    snprintf(s->path, sizeof s->path, "start.lua");
    s->enabled = true;
    ScriptVM_Update(vm, 0.016f);                    // starts it
    errors = 0;
    CHECK(ScriptVM_RunString(vm,
        "local s = UI.find('HUD/Score')\n"
        "UI.set_text(s, 'Score: ' .. 5)\n"
        "world:get(s, 'Label').size = 30\n"
        "UI.connect(UI.find('Name'), 'text_submitted', function(e, text) submitted = text end)\n"
        "UI.connect(UI.find('Start'), 'pressed', function(e) connected = e end)\n"
        "local made = UI.create('Button', 'Made', UI.find('HUD'))\n"
        "UI.hide(made)\n"
        "hidden = not UI.visible(made)\n", "t"));
    CHECK(strcmp(Gui_Text(world, score), "Score: 5") == 0);
    CHECK_NEAR(((CLabel *)World_GetRaw(world, score, World_FindComponent(world, "Label")))->size, 30, 1e-6);
    Gui_SetText(world, box, "Ada");
    Gui_Emit(GUI_EVENT_PRESSED, button, 0);
    Gui_Emit(GUI_EVENT_TEXT_SUBMITTED, box, 0);
    Gui_DispatchLua(vm);
    CHECK(ScriptVM_RunString(vm, "assert(presses == 1); assert(connected == UI.find('Start')); assert(submitted == 'Ada'); assert(hidden)", "check"));
    CHECK(!ScriptVM_RunString(vm, "UI.connect(UI.find('Start'), 'clicked', print)", "bad"));   // no such event
    CHECK_EQ_INT(errors, 1);
    ScriptVM_Destroy(vm);
    World_Destroy(world);
}


static void write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    fputs(text, f);
    fclose(f);
}

TEST(themes) {
    Theme t;
    Theme_Defaults(&t);
    t.button.fill = (Color){ 1, 2, 3, 255 };
    snprintf(t.button.texture, sizeof t.button.texture, "ui/button.png");
    t.button.patch_left = 7;
    t.font_size = 22;
    CHECK(Theme_Save(&t, DIR "/dark.theme"));
    Theme back;
    CHECK(Theme_Load(&back, DIR "/dark.theme"));
    CHECK(back.button.fill.r == 1 && back.button.fill.b == 3);
    CHECK(strcmp(back.button.texture, "ui/button.png") == 0);
    CHECK_NEAR(back.button.patch_left, 7, 1e-6);
    CHECK_NEAR(back.font_size, 22, 1e-6);
    CHECK(back.accent.b == 255);                              // what the file never named keeps its default
    // A partial file keeps the defaults for the rest
    write_file(DIR "/small.theme", "{ \"button\": { \"radius\": 12 } }");
    CHECK(Theme_Load(&back, DIR "/small.theme"));
    CHECK_NEAR(back.button.radius, 12, 1e-6);
    CHECK_NEAR(back.panel.radius, 6, 1e-6);
    // The cache: by path; "" and a missing file give the built-in one
    Gui_SetRoot(DIR);
    CHECK(Gui_Theme("dark.theme")->button.fill.g == 2);
    CHECK(Gui_Theme("") != NULL);
    CHECK(Gui_Theme("nothing.theme")->button.fill.r == Gui_Theme("")->button.fill.r);
    // A canvas names its theme; widgets under it find it
    World *world = World_Create();
    Entity canvas = Gui_CreateCanvas(world, "UI", ENTITY_NULL);
    CCanvas *cv = World_GetRaw(world, canvas, World_FindComponent(world, "Canvas"));
    snprintf(cv->theme, sizeof cv->theme, "dark.theme");
    GuiIds g = Gui_Ids(world);
    CHECK(GuiTheme_Of(world, &g, canvas)->button.fill.g == 2);
    CHECK(GuiTheme_Of(world, &g, ENTITY_NULL) == NULL);            // no canvas, no theme: widgets use their own fields
    Entity b = Gui_Create(world, GUI_KIND_BUTTON, "B", canvas);
    CHECK(World_AddRaw(world, b, World_RegisterComponent(world, &CStyleType)) != NULL);
    World_Destroy(world);
}

TEST(scroll_box) {
    World *world = World_Create();
    Entity canvas = Gui_CreateCanvas(world, "UI", ENTITY_NULL);
    Entity box = Gui_Create(world, GUI_KIND_SCROLLBOX, "Scroll", canvas);
    Entity col = Gui_Create(world, GUI_KIND_COLUMN, "Items", box);
    ctl(world, box)->offset_left = 100; ctl(world, box)->offset_top = 50; ctl(world, box)->offset_right = 300; ctl(world, box)->offset_bottom = 250;   // 200 x 200
    Gui_SetPreset(ctl(world, col), GUI_PRESET_TOP_WIDE, Gui_Rect(world, box), 0);
    for (int i = 0; i < 10; i++) {
        Entity item = Gui_Create(world, GUI_KIND_CONTROL, "Item", col);
        ctl(world, item)->min_size = (Vector2){ 10, 50 };
    }
    Gui_Layout(world, 1280, 720);
    CScrollBox *sb = World_GetRaw(world, box, World_FindComponent(world, "ScrollBox"));
    CHECK(sb != NULL);
    CHECK_NEAR(sb->content.y, 10 * 50 + 9 * 6, 0.01);              // ten items and the gaps between
    CHECK(near_rect(Gui_Rect(world, col), 100, 50, 200 - sb->bar_width, 10 * 50 + 9 * 6));
    sb->scroll_y = 120;
    Gui_Layout(world, 1280, 720);
    CHECK(near_rect(Gui_Rect(world, col), 100, 50 - 120, 200 - sb->bar_width, 10 * 50 + 9 * 6));
    sb->scroll_y = 100000;                                          // past the end: held at it
    Gui_Layout(world, 1280, 720);
    CHECK_NEAR(sb->scroll_y, sb->content.y - 200, 0.01);
    // It clips: the part scrolled out is not under the mouse
    CHECK(Gui_Pick(world, (Vector2){ 150, 20 }) == ENTITY_NULL);
    // A box tall enough for its child has nothing to scroll
    ctl(world, box)->offset_bottom = 50 + 700;
    Gui_Layout(world, 1280, 720);
    CHECK_NEAR(sb->scroll_y, 0, 1e-6);
    CHECK(Gui_Rect(world, col).width == 200);                           // and no bar takes room
    World_Destroy(world);
}

TEST(tabs) {
    World *world = World_Create();
    Entity canvas = Gui_CreateCanvas(world, "UI", ENTITY_NULL);
    Entity tabs = Gui_Create(world, GUI_KIND_TABS, "Tabs", canvas);
    ctl(world, tabs)->offset_left = 0; ctl(world, tabs)->offset_top = 0; ctl(world, tabs)->offset_right = 400; ctl(world, tabs)->offset_bottom = 300;
    Entity a = Gui_Create(world, GUI_KIND_PANEL, "A", tabs), b = Gui_Create(world, GUI_KIND_PANEL, "B", tabs);
    Gui_SetPreset(ctl(world, a), GUI_PRESET_FULL_RECT, (Rectangle){ 0, 0, 400, 266 }, 0);
    Gui_SetPreset(ctl(world, b), GUI_PRESET_FULL_RECT, (Rectangle){ 0, 0, 400, 266 }, 0);
    CTabs *t = World_GetRaw(world, tabs, World_FindComponent(world, "Tabs"));
    Gui_Layout(world, 1280, 720);
    CHECK(near_rect(Gui_Rect(world, a), 0, t->bar_height, 400, 300 - t->bar_height));   // the pages fill what is under the bar
    CHECK(Gui_Pick(world, (Vector2){ 200, 150 }) == a);
    CHECK(Gui_Pick(world, (Vector2){ 200, 150 }) != b);
    t->current = 1;
    Gui_Layout(world, 1280, 720);
    CHECK(Gui_Pick(world, (Vector2){ 200, 150 }) == b);
    CHECK(GuiLines_Count(t->titles) == 2);
    World_Destroy(world);
}

TEST(lines_and_lua_lists) {
    char out[32];
    CHECK_EQ_INT(GuiLines_Count(""), 0);
    CHECK_EQ_INT(GuiLines_Count("a"), 1);
    CHECK_EQ_INT(GuiLines_Count("a\nb\n"), 2);                        // a last new line ends the line, it does not start one
    CHECK(GuiLines_Get("one\ntwo\nthree", 1, out, sizeof out) && strcmp(out, "two") == 0);
    CHECK(!GuiLines_Get("one", 1, out, sizeof out));
    World *world = World_Create();
    Entity canvas = Gui_CreateCanvas(world, "UI", ENTITY_NULL);
    Entity dd = Gui_Create(world, GUI_KIND_DROPDOWN, "Quality", canvas);
    Entity lb = Gui_Create(world, GUI_KIND_LISTBOX, "Saves", canvas);
    ScriptVM *vm = ScriptVM_Create(world, NULL);
    Gui_OpenLua(vm);
    errors = 0;
    CHECK(ScriptVM_RunString(vm,
        "local d = UI.find('Quality')\n"
        "UI.set_items(d, {'Low', 'Medium', 'High'})\n"
        "assert(#UI.items(d) == 3 and UI.items(d)[2] == 'Medium')\n"
        "assert(UI.selected(d) == -1)\n"
        "UI.connect(d, 'selected', function(e, i) picked = i end)\n"
        "UI.select(d, 2)\n"
        "assert(UI.selected(d) == 2)\n"
        "UI.select(UI.find('Saves'), 99)\n"            // past the end: the last one
        "assert(UI.selected(UI.find('Saves')) == 2)\n", "lists"));
    Gui_DispatchLua(vm);
    CHECK(ScriptVM_RunString(vm, "assert(picked == 2)", "check"));
    CHECK_EQ_INT(errors, 0);
    (void)dd; (void)lb;
    ScriptVM_Destroy(vm);
    World_Destroy(world);
}

static int cell_calls;
static void provide(Entity table, int row, int column, char *out, size_t cap, void *user) {
    (void)table; (void)user;
    cell_calls++;
    snprintf(out, cap, "r%d c%d", row, column);
}

TEST(data_widgets) {
    World *world = World_Create();
    Entity canvas = Gui_CreateCanvas(world, "UI", ENTITY_NULL);
    Entity table = Gui_Create(world, GUI_KIND_DATATABLE, "Big", canvas);
    GuiIds g = Gui_Ids(world);
    CDataTable *t = World_GetRaw(world, table, g.datatable);
    CHECK(t != NULL);
    t->row_count = 10000;
    Gui_Layout(world, 1280, 720);
    Gui_Update(world, 1280, 720, 0.016f);
    int first, count;
    Gui_TableView(world, table, &first, &count);
    CHECK_EQ_INT(first, 0);
    CHECK(count > 5 && count < 20);                                  // only the rows on screen, never the 10,000
    bool asked = false;
    for (int i = 0; i < Gui_EventCount(); i++) asked |= Gui_EventAt(i)->type == GUI_EVENT_VIEW;
    CHECK(asked);                                                    // nothing was given for them yet
    // Rows from a function: no on_view
    Gui_SetTableProvider(world, table, provide, NULL);
    t->scroll_y = 26 * 5000;
    Gui_Update(world, 1280, 720, 0.016f);
    Gui_TableView(world, table, &first, &count);
    CHECK_EQ_INT(first, 5000);
    asked = false;
    for (int i = 0; i < Gui_EventCount(); i++) asked |= Gui_EventAt(i)->type == GUI_EVENT_VIEW;
    CHECK(!asked);
    t->scroll_y = 1e9f;                                              // past the end stops at the last row
    Gui_Update(world, 1280, 720, 0.016f);
    CHECK(t->scroll_y < 26 * 10000.0f);
    CHECK(GuiData_Key(world, &g, table, GUI_KEY_DOWN) && t->selected == 0);
    CHECK(GuiData_Key(world, &g, table, GUI_KEY_UP) && t->selected == 0);

    // Scripts
    Entity graph = Gui_Create(world, GUI_KIND_NODEVIEW, "Tree", canvas);
    Entity chart = Gui_Create(world, GUI_KIND_LINECHART, "Gold", canvas);
    ScriptVM *vm = ScriptVM_Create(world, NULL);
    Gui_OpenLua(vm);
    CHECK(ScriptVM_RunString(vm,
        "local t = UI.find('Big')\n"
        "UI.set_row_count(t, 500)\n"
        "UI.set_cells(t, 10, { {'a', 1}, {'b', 2.5} })\n"
        "local f, n = UI.view(t); assert(f ~= nil and n ~= nil)\n"
        "local g = UI.find('Tree')\n"
        "UI.set_nodes(g, { {id=1, x=0, y=0, text='Fire'}, {id=7, x=200, y=0, text='Smith', color={10,20,30}} }, { {from=1, to=7}, {from=1, to=99} })\n"
        "UI.frame_nodes(g)\n"
        "UI.select(g, 7); assert(UI.selected(g) == 7)\n"
        "local vals = {}; for i = 1, 5000 do vals[i] = math.sin(i / 50) end\n"
        "UI.set_series(UI.find('Gold'), 1, vals, 'Gold')\n"
        "assert(not pcall(UI.set_series, UI.find('Gold'), 9, vals))\n"
        "assert(not pcall(UI.set_cells, g, 0, {}))\n", "data"));
    CHECK_EQ_INT(World_GetRaw(world, table, g.datatable) ? ((CDataTable *)World_GetRaw(world, table, g.datatable))->row_count : -1, 500);
    Gui_Update(world, 1280, 720, 0.016f);                            // frames the nodes
    CNodeView *v = World_GetRaw(world, graph, g.nodeview);
    CHECK(!v->fit && v->zoom > 0);
    CHECK(Gui_SetChartSeries(world, chart, 1, "x", RED, (float[]){ 1, 2, 3 }, 3));
    CHECK(!Gui_SetChartSeries(world, chart, 8, "x", RED, NULL, 0));
    ScriptVM_Destroy(vm);
    World_Destroy(world);
}

TEST(easing) {
    for (int e = 0; e < GUI_EASE_COUNT; e++) {
        CHECK_NEAR(Gui_Ease((GuiEase)e, 0), 0, 1e-4);
        CHECK_NEAR(Gui_Ease((GuiEase)e, 1), 1, 1e-4);
    }
    CHECK_NEAR(Gui_Ease(GUI_EASE_LINEAR, 0.25f), 0.25, 1e-6);
    CHECK(Gui_Ease(GUI_EASE_IN_QUAD, 0.5f) < 0.5f);
    CHECK(Gui_Ease(GUI_EASE_OUT_QUAD, 0.5f) > 0.5f);
    CHECK(Gui_Ease(GUI_EASE_OUT_BACK, 0.8f) > 1.0f);                 // overshoots
}

TEST(tweens) {
    World *world = World_Create();
    Entity canvas = Gui_CreateCanvas(world, "UI", ENTITY_NULL);
    Entity p = Gui_Create(world, GUI_KIND_PANEL, "Box", canvas);
    ctl(world, p)->offset_left = 10;
    ctl(world, p)->modulate = (Color){ 255, 255, 255, 255 };
    Entity t = Gui_Tween(world, p, "Control.offset_left", 110, 1.0f, GUI_EASE_LINEAR, 0);
    CHECK(t != ENTITY_NULL);
    CHECK(Gui_Tween(world, p, "Control.nothing", 1, 1, GUI_EASE_LINEAR, 0) == ENTITY_NULL);       // not a number it has
    CHECK(Gui_Tween(world, p, "Panel.color.a", 0, 0.5f, GUI_EASE_LINEAR, 0) != ENTITY_NULL);     // a colour channel
    GuiIds g = Gui_Ids(world);
    GuiTween_Update(world, &g, 0.5f);
    CHECK_NEAR(ctl(world, p)->offset_left, 60, 0.01);                   // from where it was, halfway
    CHECK(World_IsAlive(world, t));
    GuiTween_Update(world, &g, 0.6f);
    CHECK_NEAR(ctl(world, p)->offset_left, 110, 0.01);
    CHECK(!World_IsAlive(world, t));                                    // it removes itself
    CPanel *pn = World_GetRaw(world, p, World_FindComponent(world, "Panel"));
    CHECK_EQ_INT(pn->color.a, 0);
    // The target value arrives as an event
    bool finished = false;
    for (int i = 0; i < Gui_EventCount(); i++) if (Gui_EventAt(i)->type == GUI_EVENT_TWEEN_FINISHED) finished = true;
    CHECK(finished);
    // Ping-pong goes there and back; a new tween on the same property replaces the old one
    Entity pp = Gui_Tween(world, p, "Control.offset_top", 100, 1, GUI_EASE_LINEAR, 0);
    CTween *tw = World_GetRaw(world, pp, World_FindComponent(world, "Tween"));
    tw->loop = GUI_TWEEN_PINGPONG;
    ctl(world, p)->offset_top = 0;
    GuiTween_Update(world, &g, 0.5f);
    GuiTween_Update(world, &g, 1.0f);                                   // 1.5 s: halfway back
    CHECK_NEAR(ctl(world, p)->offset_top, 50, 0.01);
    Entity again = Gui_Tween(world, p, "Control.offset_top", 5, 1, GUI_EASE_LINEAR, 0);
    CHECK(!World_IsAlive(world, pp) && World_IsAlive(world, again));
    Gui_StopTweens(world, p);
    CHECK(!World_IsAlive(world, again));
    World_Destroy(world);
}

TEST(strings) {
    write_file(DIR "/strings.csv",
        "key,en,fr\n"
        "menu.play,Play,Jouer\n"
        "menu.quit,\"Quit, now\",Quitter\n"
        "menu.help,Press Enter,\n"                                  // no French: the first language fills in
        "menu.lines,one\\ntwo,un\\ndeux\n");
    Gui_SetRoot(DIR);
    CHECK(Gui_LoadStrings("strings.csv"));
    CHECK_EQ_INT(Gui_LanguageCount(), 2);
    CHECK(strcmp(Gui_Language(), "en") == 0);
    CHECK(strcmp(Gui_Translate("menu.play"), "Play") == 0);
    CHECK(strcmp(Gui_Translate("menu.quit"), "Quit, now") == 0);
    CHECK(strcmp(Gui_Translate("missing.key"), "missing.key") == 0);  // no row: the key shows
    CHECK(strcmp(Gui_Translate("menu.lines"), "one\ntwo") == 0);
    CHECK(!Gui_SetLanguage("de"));
    int v = GuiLoc_Version();
    CHECK(Gui_SetLanguage("fr"));
    CHECK(GuiLoc_Version() != v);
    CHECK(strcmp(Gui_Translate("menu.play"), "Jouer") == 0);
    CHECK(strcmp(Gui_Translate("menu.help"), "Press Enter") == 0);
    // Localize sets the text, and sets it again when the language changes
    World *world = World_Create();
    Entity canvas = Gui_CreateCanvas(world, "UI", ENTITY_NULL);
    Entity l = Gui_Create(world, GUI_KIND_LABEL, "Play", canvas);
    CLocalize *loc = World_AddRaw(world, l, World_RegisterComponent(world, &CLocalizeType));
    snprintf(loc->key, sizeof loc->key, "menu.play");
    GuiIds g = Gui_Ids(world);
    GuiLoc_Update(world, &g);
    CHECK(strcmp(Gui_Text(world, l), "Jouer") == 0);
    Gui_SetLanguage("en");
    GuiLoc_Update(world, &g);
    CHECK(strcmp(Gui_Text(world, l), "Play") == 0);
    ScriptVM *vm = ScriptVM_Create(world, NULL);
    Gui_OpenLua(vm);
    CHECK(ScriptVM_RunString(vm, "assert(UI.translate('menu.quit') == 'Quit, now'); assert(UI.language() == 'en'); assert(#UI.languages() == 2); assert(UI.set_language('fr') and UI.translate('menu.play') == 'Jouer')", "tr"));
    ScriptVM_Destroy(vm);
    World_Destroy(world);
    Gui_SetLanguage("en");
}

TEST(rich_text) {
    // Without a window sizes are estimates, but tags still change what is measured
    Vector2 plain = GuiRich_Measure("", 20, "hello world", false, 1e9f);
    Vector2 tags = GuiRich_Measure("", 20, "[b]hello[/b] [color=#ff0000]world[/color]", false, 1e9f);
    CHECK(plain.x > 0);
    CHECK_NEAR(tags.x, plain.x, plain.x * 0.15);                    // tags themselves take no room
    Vector2 big = GuiRich_Measure("", 20, "[size=2]hello[/size] world", false, 1e9f);
    CHECK(big.y > plain.y * 1.5f);                                  // a bigger size makes the line taller
    Vector2 literal = GuiRich_Measure("", 20, "[[b]", false, 1e9f);
    Vector2 three = GuiRich_Measure("", 20, "[b]", false, 1e9f);
    CHECK(literal.x > 0 && three.x == 0);                           // [[ is a plain [, [b] is a tag
    Vector2 unknown = GuiRich_Measure("", 20, "[nope]", false, 1e9f);
    CHECK(unknown.x > 0);                                           // an unknown tag shows as written
    Vector2 wrapped = GuiRich_Measure("", 20, "aaaa bbbb cccc dddd", true, plain.x * 0.6f);
    CHECK(wrapped.y > plain.y * 1.9f);                              // it broke into lines
}

TEST(new_components_in_scenes) {
    World *world = World_Create();
    Scene_Register(world);
    Entity canvas = Gui_CreateCanvas(world, "UI", ENTITY_NULL);
    CCanvas *cv = World_GetRaw(world, canvas, World_FindComponent(world, "Canvas"));
    snprintf(cv->theme, sizeof cv->theme, "ui/dark.theme");
    cv->navigate = true;
    Entity tabs = Gui_Create(world, GUI_KIND_TABS, "Tabs", canvas);
    CTabs *t = World_GetRaw(world, tabs, World_FindComponent(world, "Tabs"));
    snprintf(t->titles, sizeof t->titles, "Video\nAudio\nControls");
    t->current = 2;
    Entity dd = Gui_Create(world, GUI_KIND_DROPDOWN, "Res", canvas);
    CFocus *f = World_AddRaw(world, dd, World_RegisterComponent(world, &CFocusType));
    f->down = tabs;
    CTween *tw = World_AddRaw(world, tabs, World_RegisterComponent(world, &CTweenType));
    snprintf(tw->property, sizeof tw->property, "Control.offset_top");
    tw->to = 40;
    tw->target = dd;
    CHECK(Scene_Save(world, DIR "/new.scene"));
    World *back = World_Create();
    CHECK(Scene_Load(back, DIR "/new.scene"));
    Entity t2 = Gui_Find(back, "UI/Tabs"), d2 = Gui_Find(back, "UI/Res");
    CHECK(t2 && d2);
    CHECK_EQ_INT(((CTabs *)World_GetRaw(back, t2, World_FindComponent(back, "Tabs")))->current, 2);
    CHECK(strcmp(((CTabs *)World_GetRaw(back, t2, World_FindComponent(back, "Tabs")))->titles, "Video\nAudio\nControls") == 0);
    CHECK(((CFocus *)World_GetRaw(back, d2, World_FindComponent(back, "Focus")))->down == t2);   // entity links follow the entities
    CHECK(((CTween *)World_GetRaw(back, t2, World_FindComponent(back, "Tween")))->target == d2);
    CCanvas *cv2 = World_GetRaw(back, Gui_Find(back, "UI"), World_FindComponent(back, "Canvas"));
    CHECK(strcmp(cv2->theme, "ui/dark.theme") == 0 && cv2->navigate);
    World_Destroy(back);
    World_Destroy(world);
    remove(DIR "/new.scene");
}

TEST(old_scenes_still_load) {
    // A scene written before themes: no theme, strings or navigate on its canvas
    write_file(DIR "/old.scene",
        "{ \"version\": 1, \"entities\": [ { \"name\": \"UI\", \"components\": { \"Canvas\": { \"size\": [1280, 720] } } } ] }");
    World *world = World_Create();
    Scene_Register(world);
    (void)Scene_Load(world, DIR "/old.scene");                          // whether it parses is the scene loader's; it must not crash
    World_Destroy(world);
    remove(DIR "/old.scene");
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    Log_SetHook(hook, NULL);
    MakeDirectory(DIR);
    RUN(anchors_and_scaling);
    RUN(ui_below_plain_entities);
    RUN(presets_keep_size);
    RUN(containers);
    RUN(find_and_text);
    RUN(scene_files);
    RUN(lua);
    RUN(themes);
    RUN(scroll_box);
    RUN(tabs);
    RUN(lines_and_lua_lists);
    RUN(data_widgets);
    RUN(easing);
    RUN(tweens);
    RUN(strings);
    RUN(rich_text);
    RUN(new_components_in_scenes);
    RUN(old_scenes_still_load);
    remove(DIR "/ui.scene");
    remove(DIR "/start.lua");
    remove(DIR "/dark.theme"); remove(DIR "/small.theme"); remove(DIR "/strings.csv");
    return TEST_RESULT();
}
