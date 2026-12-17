#ifndef ENGINE_INPUT_H
#define ENGINE_INPUT_H
#include "engine/script_bind.h"
#include <stdbool.h>

#define INPUT_MAX_ACTIONS 32

EB_SCRIPT void Input_Bind(int action, int key);      // up to 2 keys per action
EB_SCRIPT bool Input_Down(int action);               // held this frame
EB_SCRIPT bool Input_Pressed(int action);            // went down this frame
EB_SCRIPT void Input_MouseDelta(float *dx, float *dy);
// Lock and hide the mouse cursor (the camera then follows mouse movement); false gives it back.
// The editor and a game's exit always release it.
EB_SCRIPT void Input_SetMouseLocked(bool locked);
EB_SCRIPT bool Input_MouseLocked(void);

// Keys and mouse buttons directly (raylib codes; in Lua, Key.W, Mouse.LEFT ...)
EB_SCRIPT bool Input_KeyDown(int key);
EB_SCRIPT bool Input_KeyPressed(int key);
EB_SCRIPT bool Input_KeyReleased(int key);
EB_SCRIPT bool Input_MouseDown(int button);
EB_SCRIPT bool Input_MousePressed(int button);

// Use for mouse buttons: Input_Bind(ACT_FIRE, INPUT_MOUSE(MOUSE_BUTTON_LEFT));
#define INPUT_MOUSE(b) (1000 + (b))

#endif