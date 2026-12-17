#include "engine/input.h"
#include "engine/log.h"
#include "engine/gui.h"
#include <raylib.h>

// What the UI took (gui.h) is not the game's: keys while a TextBox is typed in, the mouse
// buttons over an element that stops the mouse.

static int bindings[INPUT_MAX_ACTIONS][2];
static int bind_count[INPUT_MAX_ACTIONS];

static bool is_down(int code) {
    if (code >= 1000) return !Gui_WantsMouse() && IsMouseButtonDown(code - 1000);
    return !Gui_WantsKeyboard() && IsKeyDown(code);
}
static bool is_pressed(int code) {
    if (code >= 1000) return !Gui_WantsMouse() && IsMouseButtonPressed(code - 1000);
    return !Gui_WantsKeyboard() && IsKeyPressed(code);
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
    *dx = d.x;
    *dy = d.y;
}
void Input_SetMouseLocked(bool locked) {
    if (locked && !IsCursorHidden()) DisableCursor();
    else if (!locked && IsCursorHidden()) EnableCursor();
}
bool Input_MouseLocked(void) { return IsCursorHidden(); }
bool Input_KeyDown(int key)        { return !Gui_WantsKeyboard() && IsKeyDown(key); }
bool Input_KeyPressed(int key)     { return !Gui_WantsKeyboard() && IsKeyPressed(key); }
bool Input_KeyReleased(int key)    { return IsKeyReleased(key); }
bool Input_MouseDown(int button)   { return !Gui_WantsMouse() && IsMouseButtonDown(button); }
bool Input_MousePressed(int button){ return !Gui_WantsMouse() && IsMouseButtonPressed(button); }
