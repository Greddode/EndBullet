#ifndef ENGINE_INPUT_H
#define ENGINE_INPUT_H
#include "engine/script_bind.h"
#include <stdbool.h>

#define INPUT_MAX_ACTIONS 32

EB_SCRIPT void Input_Bind(int action, int key);      // up to 2 keys per action
EB_SCRIPT bool Input_Down(int action);               // held this frame
EB_SCRIPT bool Input_Pressed(int action);            // went down this frame
EB_SCRIPT void Input_MouseDelta(float *dx, float *dy);   // with the player's look settings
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

// ---------- Named actions the player can rebind (controls.c) ----------
//
// The game asks about "jump", not about a key, and the player chooses what "jump" is.
// An action has 3 slots, each holding one BINDING CODE (0: empty): by convention two for
// keyboard / mouse and one for the gamepad. A code is a key (KEY_W; in Lua Key.W), a mouse
// button, a gamepad button or a stick direction (below; in Lua the Bind table).
//
// Built in, used by the CharacterController's player_input: move_forward, move_back,
// move_left, move_right (WASD, arrows, left stick), run (Shift, left stick click) and
// jump (Space, pad A).
//
//     Input.AddAction("fire", Bind.MOUSE_LEFT, 0, Bind.PAD_RB)    -- once, at start
//     if Input.ActionPressed("fire") then ... end
//
// What the player changes (bindings, hold-or-toggle, look settings, accessibility.h) is kept
// between runs in controls.cfg beside the audio settings.

#define INPUT_SLOTS 3
#define INPUT_MOUSE(b) (1000 + (b))                  // MOUSE_BUTTON_LEFT ...
#define INPUT_PAD(b)   (2000 + (b))                  // GAMEPAD_BUTTON_RIGHT_FACE_DOWN ... (gamepad 0)
#define INPUT_STICK(axis, positive) (3000 + (axis) * 2 + ((positive) ? 1 : 0))   // axes 0..3: left x, y, right x, y

// Declares an action and its default bindings (again is harmless). A binding the player
// already changed is kept.
EB_SCRIPT void  Input_AddAction(const char *action, int key, int other_key, int pad);
EB_SCRIPT bool  Input_ActionDown(const char *action);
EB_SCRIPT bool  Input_ActionPressed(const char *action);
EB_SCRIPT float Input_ActionValue(const char *action);         // 0..1: how far a stick is pushed, 1 for a held key
EB_SCRIPT int   Input_ActionCount(void);
EB_SCRIPT const char *Input_ActionName(int index);             // 0 .. count-1, in the order they were added
EB_SCRIPT int   Input_Binding(const char *action, int slot);   // 0 .. INPUT_SLOTS-1
EB_SCRIPT void  Input_Rebind(const char *action, int slot, int code);     // the player's choice; code 0 empties the slot
EB_SCRIPT void  Input_ResetBindings(void);                     // every action back to its defaults, held again
EB_SCRIPT const char *Input_CodeName(int code);                // "W", "Left mouse", "Pad A" ... "-" for 0
// Another action already using code, or "" (for a warning on a rebinding screen)
EB_SCRIPT const char *Input_Conflict(const char *action, int code);
// For a "press a key" screen: the next key, button or stick push goes into the slot. Escape or
// pad Start cancels. While it waits (and on the frame it takes one) the game and UI get no input.
EB_SCRIPT void  Input_StartRebind(const char *action, int slot);
EB_SCRIPT bool  Input_Rebinding(void);
EB_SCRIPT void  Input_CancelRebind(void);
// Hold or toggle: a toggle action is down from one press to the next
EB_SCRIPT void  Input_SetToggle(const char *action, bool toggle);
EB_SCRIPT bool  Input_Toggle(const char *action);
// Looking around: a multiplier (0.1 .. 5) and inverted up/down, applied to Input_MouseDelta,
// the right stick and the FollowCamera
EB_SCRIPT float Input_LookSensitivity(void);
EB_SCRIPT void  Input_SetLookSensitivity(float multiplier);
EB_SCRIPT bool  Input_LookInvertY(void);
EB_SCRIPT void  Input_SetLookInvertY(bool invert);

// For hosts (game_runtime.c does all of this):
void Input_Update(float dt);                  // once a frame, after Gui_Update: rebinding, toggles, sticks, saving
void Input_SetSettingsFile(const char *path); // NULL or "": save nothing; bindings and options go back to the defaults
bool Input_SaveSettings(void);                // now; false: no file, or it could not be written
void Input_StickLook(float dt, float *dx, float *dy);   // the right stick as mouse pixels
bool Input_Capturing(void);                   // a rebind is waiting, or just took this frame's press

#endif