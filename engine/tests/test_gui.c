// The UI (gui.h): anchors, presets, containers, finding and text, scene files, Lua.
#include "test.h"
#include "engine/gui.h"
#include "engine/scene.h"
#include "engine/script.h"
#include "engine/log.h"
#include <raylib.h>
#include <string.h>

#define DIR "test_gui_files"

static CControl *ctl(World *w, Entity e) { return World_GetRaw(w, e, World_FindComponent(w, "Control")); }

static bool near_rect(Rectangle r, float x, float y, float wd, float h) {
    return fabsf(r.x - x) < 0.01f && fabsf(r.y - y) < 0.01f && fabsf(r.width - wd) < 0.01f && fabsf(r.height - h) < 0.01f;
}

TEST(anchors_and_scaling) {
    World *w = World_Create();
    Entity canvas = Gui_CreateCanvas(w, "UI", ENTITY_NULL);
    Entity p = Gui_Create(w, GUI_KIND_PANEL, "Box", canvas);
    CControl *c = ctl(w, p);
    CHECK(c != NULL);
    CHECK(!World_Has(w, p, World_FindComponent(w, "Transform")));   // UI lives on the screen
    // Bottom right, 100 x 50, 10 units in
    c->anchor_left = c->anchor_right = c->anchor_top = c->anchor_bottom = 1;
    c->offset_left = -110; c->offset_right = -10; c->offset_top = -60; c->offset_bottom = -10;
    Gui_Layout(w, 1280, 720);                       // the canvas's own size: scale 1
    CHECK(near_rect(Gui_Rect(w, p), 1170, 660, 100, 50));
    CHECK(near_rect(Gui_ScreenRect(w, p), 1170, 660, 100, 50));
    Gui_Layout(w, 640, 360);                        // half: the same canvas, drawn at half size
    CHECK(near_rect(Gui_Rect(w, p), 1170, 660, 100, 50));
    CHECK(near_rect(Gui_ScreenRect(w, p), 585, 330, 50, 25));
    CHECK_NEAR(Gui_Scale(w, p), 0.5, 1e-4);
    Gui_Layout(w, 1920, 720);                       // wider: the canvas grows sideways, it stays at the right
    CHECK(near_rect(Gui_Rect(w, p), 1920 - 110, 660, 100, 50));
    // A child fills it, inset by 5
    Entity l = Gui_Create(w, GUI_KIND_LABEL, "Text", p);
    Gui_SetPreset(ctl(w, l), GUI_PRESET_FULL_RECT, Gui_Rect(w, p), 5);
    Gui_Layout(w, 1280, 720);
    CHECK(near_rect(Gui_Rect(w, l), 1175, 665, 90, 40));
    // Hidden: not drawn, not picked
    CHECK(Gui_Pick(w, (Vector2){ 1200, 680 }) == l);
    c->visible = false;
    Gui_Layout(w, 1280, 720);
    CHECK(Gui_Pick(w, (Vector2){ 1200, 680 }) == ENTITY_NULL);
    CHECK(!Gui_IsVisible(w, l));
    World_Destroy(w);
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
    World *w = World_Create();
    Entity col = Gui_Create(w, GUI_KIND_COLUMN, "Menu", ENTITY_NULL);
    CControl *cc = ctl(w, col);
    Gui_SetRect(cc, (Rectangle){ 100, 100, 200, 300 }, (Rectangle){ 0, 0, 1280, 720 });
    CContainer *k = World_GetRaw(w, col, World_FindComponent(w, "Container"));
    k->separation = 10;
    Entity a = Gui_Create(w, GUI_KIND_CONTROL, "A", col), b = Gui_Create(w, GUI_KIND_CONTROL, "B", col);
    ctl(w, a)->min_size = (Vector2){ 50, 40 };
    ctl(w, b)->min_size = (Vector2){ 80, 60 };
    Gui_Layout(w, 1280, 720);
    CHECK(near_rect(Gui_Rect(w, a), 100, 100, 200, 40));       // full width, one under another
    CHECK(near_rect(Gui_Rect(w, b), 100, 150, 200, 60));
    CHECK(Gui_InContainer(w, a));
    k->align = GUI_ALIGN_END;                                    // to the bottom
    Gui_Layout(w, 1280, 720);
    CHECK(near_rect(Gui_Rect(w, b), 100, 340, 200, 60));
    ctl(w, a)->expand = true;                                    // A takes the spare room
    Gui_Layout(w, 1280, 720);
    CHECK(near_rect(Gui_Rect(w, a), 100, 100, 200, 230));
    CHECK(near_rect(Gui_Rect(w, b), 100, 340, 200, 60));
    Vector2 m = Gui_MinSize(w, col);
    CHECK_NEAR(m.x, 80, 1e-4);
    CHECK_NEAR(m.y, 110, 1e-4);
    k->layout = GUI_LAYOUT_ROW;
    ctl(w, a)->expand = false;
    k->align = GUI_ALIGN_BEGIN;
    Gui_Layout(w, 1280, 720);
    CHECK(near_rect(Gui_Rect(w, a), 100, 100, 50, 300));
    CHECK(near_rect(Gui_Rect(w, b), 160, 100, 80, 300));
    k->layout = GUI_LAYOUT_GRID;
    k->columns = 2;
    Entity c3 = Gui_Create(w, GUI_KIND_CONTROL, "C", col);
    ctl(w, c3)->min_size = (Vector2){ 10, 10 };
    Gui_Layout(w, 1280, 720);
    CHECK(near_rect(Gui_Rect(w, a), 100, 100, 95, 60));
    CHECK(near_rect(Gui_Rect(w, b), 205, 100, 95, 60));
    CHECK(near_rect(Gui_Rect(w, c3), 100, 170, 95, 10));
    World_Destroy(w);
}

TEST(find_and_text) {
    World *w = World_Create();
    Entity canvas = Gui_CreateCanvas(w, "HUD", ENTITY_NULL);
    Entity bar = Gui_Create(w, GUI_KIND_ROW, "Bar", canvas);
    Entity score = Gui_Create(w, GUI_KIND_LABEL, "Score", bar);
    Entity button = Gui_Create(w, GUI_KIND_BUTTON, "Quit", canvas);
    CHECK(Gui_Find(w, "Score") == score);
    CHECK(Gui_Find(w, "HUD/Bar/Score") == score);
    CHECK(Gui_Find(w, "HUD/Score") == ENTITY_NULL);              // a path goes child by child
    CHECK(Gui_Find(w, "Bar/Score") == score);                    // its first part is found anywhere
    CHECK(Gui_SetText(w, score, "Score: 10"));
    CHECK(strcmp(Gui_Text(w, score), "Score: 10") == 0);
    CHECK(strcmp(Gui_Text(w, button), "Button") == 0);
    CHECK(!Gui_SetText(w, bar, "x"));                            // a container has no text
    char longer[700];
    memset(longer, 'a', sizeof longer - 1);
    longer[sizeof longer - 1] = 0;
    CHECK(Gui_SetText(w, score, longer));                       // cut to fit
    CHECK_EQ_INT(strlen(Gui_Text(w, score)), 511);
    World_Destroy(w);
}

TEST(scene_files) {
    World *w = World_Create();
    Scene_Register(w);
    Entity canvas = Gui_CreateCanvas(w, "UI", ENTITY_NULL);
    Entity l = Gui_Create(w, GUI_KIND_LABEL, "Help", canvas);
    Gui_SetText(w, l, "line one\nline two");
    Gui_SetPreset(ctl(w, l), GUI_PRESET_BOTTOM_WIDE, (Rectangle){ 0, 0, 1280, 720 }, 12);
    Entity cube = Scene_Create(w, "Cube", ENTITY_NULL);
    CHECK(Scene_Save(w, DIR "/ui.scene"));
    World *back = World_Create();
    CHECK(Scene_Load(back, DIR "/ui.scene"));
    Entity l2 = Gui_Find(back, "UI/Help"), c2 = Gui_Find(back, "Cube");
    CHECK(l2 != ENTITY_NULL);
    CHECK(strcmp(Gui_Text(back, l2), "line one\nline two") == 0);
    CHECK(!World_Has(back, l2, World_FindComponent(back, "Transform")));       // still none
    CHECK(World_Has(back, c2, World_FindComponent(back, "Transform")));        // the 3D one keeps its own
    CHECK(World_Has(back, Gui_Find(back, "UI"), World_FindComponent(back, "Canvas")));
    CHECK(memcmp(ctl(w, l), ctl(back, l2), offsetof(CControl, rect)) == 0);
    (void)cube;
    World_Destroy(back);
    World_Destroy(w);
}

static int errors;
static void hook(LogLevel level, const char *msg, void *user) {
    (void)user;
    if (level == LOG_LEVEL_ERROR) { errors++; printf("    (logged) %s\n", msg); }
}

TEST(lua) {
    World *w = World_Create();
    Entity canvas = Gui_CreateCanvas(w, "HUD", ENTITY_NULL);
    Entity score = Gui_Create(w, GUI_KIND_LABEL, "Score", canvas);
    Entity button = Gui_Create(w, GUI_KIND_BUTTON, "Start", canvas);
    Entity box = Gui_Create(w, GUI_KIND_TEXTBOX, "Name", canvas);
    ScriptVM *vm = ScriptVM_Create(w, NULL);
    Gui_OpenLua(vm);
    // The button's own script gets on_pressed(self); a connected function gets (e, value)
    FILE *f = fopen(DIR "/start.lua", "w");
    fputs("local S = {}\n"
          "function S.on_pressed(self) presses = (presses or 0) + 1 end\n"
          "return S\n", f);
    fclose(f);
    ScriptVM_SetBaseDir(vm, DIR);
    CScript *s = World_AddRaw(w, button, Script_Register(w));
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
    CHECK(strcmp(Gui_Text(w, score), "Score: 5") == 0);
    CHECK_NEAR(((CLabel *)World_GetRaw(w, score, World_FindComponent(w, "Label")))->size, 30, 1e-6);
    Gui_SetText(w, box, "Ada");
    Gui_Emit(GUI_EVENT_PRESSED, button, 0);
    Gui_Emit(GUI_EVENT_TEXT_SUBMITTED, box, 0);
    Gui_DispatchLua(vm);
    CHECK(ScriptVM_RunString(vm, "assert(presses == 1); assert(connected == UI.find('Start')); assert(submitted == 'Ada'); assert(hidden)", "check"));
    CHECK(!ScriptVM_RunString(vm, "UI.connect(UI.find('Start'), 'clicked', print)", "bad"));   // no such event
    CHECK_EQ_INT(errors, 1);
    ScriptVM_Destroy(vm);
    World_Destroy(w);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    Log_SetHook(hook, NULL);
    MakeDirectory(DIR);
    RUN(anchors_and_scaling);
    RUN(presets_keep_size);
    RUN(containers);
    RUN(find_and_text);
    RUN(scene_files);
    RUN(lua);
    remove(DIR "/ui.scene");
    remove(DIR "/start.lua");
    return TEST_RESULT();
}
