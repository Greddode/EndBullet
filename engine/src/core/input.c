#include "engine/input.h"
#include "engine/log.h"
#include "engine/gui.h"
#include <raylib.h>

// What the UI took (gui.h) is not the game's: keys while a TextBox is typed in, the mouse
// buttons over an element that stops the mouse.

static int bindings[INPUT_MAX_ACTIONS][2];
static int bind_count[INPUT_MAX_ACTIONS];

static bool is_down(int code) {
    if (code >= 1000) return Input_MouseDown(code - 1000);
    return Input_KeyDown(code);
}
static bool is_pressed(int code) {
    if (code >= 1000) return Input_MousePressed(code - 1000);
    return Input_KeyPressed(code);
}

void Input_Bind(int action, int key) {
    if (action < 0 || action >= INPUT_MAX_ACTIONS || bind_count[action] >= 2) {
        Log_Error("Input_Bind failed (action %d)", action);
        return;
    }
    bindings[action][bind_count[action]++] = key;
}

bool Input_Down(int action) {
    if (action < 0 || action >= INPUT_MAX_ACTIONS) return false;
    for (int i = 0; i < bind_count[action]; i++)
        if (is_down(bindings[action][i])) return true;
    return false;
}

bool Input_Pressed(int action) {
    if (action < 0 || action >= INPUT_MAX_ACTIONS) return false;
    for (int i = 0; i < bind_count[action]; i++)
        if (is_pressed(bindings[action][i])) return true;
    return false;
}

void Input_MouseDelta(float *dx, float *dy) {
    Vector2 d = GetMouseDelta();
    float k = Input_Capturing() ? 0 : Input_LookSensitivity();
    *dx = d.x * k;
    *dy = d.y * k * (Input_LookInvertY() ? -1 : 1);
}
// The platform applies a lock at the end of the frame, so IsCursorHidden still shows the old state until
// then. A request is remembered until the cursor catches up, so asking twice in a frame (lock, then unlock)
// compares with what was asked last and the last call wins.
static int lock_request = -1;                 // -1: none pending, else 0 or 1

static bool mouse_locked_now(void) {
    bool actual = IsCursorHidden();
    if (lock_request >= 0 && actual == (lock_request == 1)) lock_request = -1;      // applied
    return lock_request >= 0 ? lock_request == 1 : actual;
}

void Input_SetMouseLocked(bool locked) {
    if (mouse_locked_now() == locked && lock_request < 0) return;
    lock_request = locked ? 1 : 0;
    if (locked) DisableCursor(); else EnableCursor();
}
bool Input_MouseLocked(void) { return mouse_locked_now(); }
static bool keys_free(void)  { return !Gui_WantsKeyboard() && !Input_Capturing(); }
static bool mouse_free(void) { return !Gui_WantsMouse() && !Input_Capturing(); }
bool Input_KeyDown(int key)        { return keys_free() && IsKeyDown(key); }
bool Input_KeyPressed(int key)     { return keys_free() && IsKeyPressed(key); }
bool Input_KeyReleased(int key)    { return IsKeyReleased(key); }
bool Input_MouseDown(int button)   { return mouse_free() && IsMouseButtonDown(button); }
bool Input_MousePressed(int button){ return mouse_free() && IsMouseButtonPressed(button); }
