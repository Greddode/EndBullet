#include "test.h"
#include "engine/savefile.h"
#include "engine/input.h"
#include "engine/accessibility.h"
#include "engine/gui.h"
#include <raylib.h>
#include <string.h>

void rlc_core_next_frame(void);

// A key going down or up, as the window would report it
static void key(int code, bool down) { PlayAutomationEvent((AutomationEvent){ .type = down ? 2 : 1, .params = { code } }); }

TEST(built_in_actions_and_defaults) {
    Input_SetSettingsFile(NULL);
    CHECK_EQ_INT(Input_ActionCount(), 6);
    CHECK_EQ_INT(Input_Binding("jump", 0), KEY_SPACE);
    CHECK(strcmp(Input_CodeName(Input_Binding("jump", 2)), "Pad A") == 0);
    CHECK(strcmp(Input_Conflict("jump", KEY_W), "move_forward") == 0);
    key(KEY_W, true);
    CHECK(Input_ActionDown("move_forward"));
    CHECK(Input_ActionPressed("move_forward"));
    key(KEY_W, false);
    CHECK(!Input_ActionDown("move_forward"));
}

TEST(rebinding_is_saved_and_restored) {
    char path[512];
    snprintf(path, sizeof path, "test_controls_tmp/controls.cfg");
    remove(path);
    Input_SetSettingsFile(path);
    Input_AddAction("fire", INPUT_MOUSE(MOUSE_BUTTON_LEFT), 0, INPUT_PAD(GAMEPAD_BUTTON_RIGHT_TRIGGER_1));
    Input_Rebind("fire", 0, KEY_F);
    Input_SetToggle("run", true);
    Input_SetLookSensitivity(2);
    Input_SetLookInvertY(true);
    Accessibility_SetTextScale(9);
    Accessibility_SetHighContrast(true);
    CHECK(Input_SaveSettings());
    Input_SetSettingsFile(NULL);
    CHECK_EQ_INT(Input_Binding("jump", 0), KEY_SPACE);
    CHECK(!Accessibility_HighContrast());
    Input_SetSettingsFile(path);
    Input_AddAction("fire", INPUT_MOUSE(MOUSE_BUTTON_LEFT), 0, 0);     // the player's choice wins
    CHECK_EQ_INT(Input_Binding("fire", 0), KEY_F);
    CHECK(Input_Toggle("run"));
    CHECK_NEAR(Input_LookSensitivity(), 2, 0.001);
    CHECK(Input_LookInvertY());
    CHECK_NEAR(Accessibility_TextScale(), 1.75, 0.001);
    CHECK(Accessibility_HighContrast());
    Input_ResetBindings();
    CHECK_EQ_INT(Input_Binding("fire", 0), INPUT_MOUSE(MOUSE_BUTTON_LEFT));
    CHECK(!Input_Toggle("run"));
    Input_SetSettingsFile(NULL);
    remove(path);
}

TEST(press_a_key_to_rebind) {
    rlc_core_next_frame();
    Input_SetSettingsFile(NULL);
    Input_StartRebind("jump", 0);
    Input_Update(0.016f);
    CHECK(Input_Rebinding());
    key(KEY_J, true);
    Input_Update(0.016f);
    CHECK(!Input_Rebinding());
    CHECK_EQ_INT(Input_Binding("jump", 0), KEY_J);
    CHECK(!Input_ActionPressed("jump"));             // the press that chose it is not a jump
    key(KEY_J, false);
    Input_StartRebind("jump", 0);
    key(KEY_ESCAPE, true);
    Input_Update(0.016f);
    CHECK(!Input_Rebinding());
    CHECK_EQ_INT(Input_Binding("jump", 0), KEY_J);
    key(KEY_ESCAPE, false);
    key(KEY_J, false);
}

TEST(toggle_stays_down) {
    Input_SetSettingsFile(NULL);
    Input_SetToggle("run", true);
    rlc_core_next_frame();
    key(KEY_LEFT_SHIFT, true);
    Input_Update(0.016f);
    rlc_core_next_frame();
    key(KEY_LEFT_SHIFT, false);
    Input_Update(0.016f);
    CHECK(Input_ActionDown("run"));
    rlc_core_next_frame();
    key(KEY_LEFT_SHIFT, true);
    Input_Update(0.016f);
    CHECK(!Input_ActionDown("run"));
    key(KEY_LEFT_SHIFT, false);
}

TEST(reduced_motion_ends_tweens_at_once) {
    World *w = World_Create();
    Gui_Register(w);
    Entity e = Gui_Create(w, GUI_KIND_PANEL, "p", ENTITY_NULL);
    Gui_Tween(w, e, "Control.offset_left", 100, 5, GUI_EASE_LINEAR, 0);
    Accessibility_SetReduceMotion(true);
    Gui_Update(w, 640, 360, 0.016f);
    const CControl *c = World_GetRaw(w, e, World_FindComponent(w, "Control"));
    CHECK_NEAR(c->offset_left, 100, 0.001);
    Accessibility_SetReduceMotion(false);
    World_Destroy(w);
}

int main(void) {
    RUN(built_in_actions_and_defaults);
    RUN(rebinding_is_saved_and_restored);
    RUN(press_a_key_to_rebind);
    RUN(toggle_stays_down);
    RUN(reduced_motion_ends_tweens_at_once);
    return TEST_RESULT();
}
