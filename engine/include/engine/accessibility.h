#ifndef ENGINE_ACCESSIBILITY_H
#define ENGINE_ACCESSIBILITY_H
// Options a player sets to make a game easier to see and use. The engine applies them to
// every UI and tween, so a game only has to offer them in its options menu. They are saved
// with the key bindings (input.h: controls.cfg), which also has look sensitivity, inverted
// look and hold-or-toggle. Volumes are in audio.h.
#include "engine/script_bind.h"
#include <stdbool.h>

// UI text size, 0.75 .. 1.75 times what the game designed
EB_SCRIPT float Accessibility_TextScale(void);
EB_SCRIPT void  Accessibility_SetTextScale(float scale);
// Every UI in black, white and yellow, whatever its theme and colours (pictures are left alone)
EB_SCRIPT bool  Accessibility_HighContrast(void);
EB_SCRIPT void  Accessibility_SetHighContrast(bool on);
// Tweens go straight to where they end (looping ones rest where they started). A game should
// also leave out screen shake and flashes of its own when this is on.
EB_SCRIPT bool  Accessibility_ReduceMotion(void);
EB_SCRIPT void  Accessibility_SetReduceMotion(bool on);
// Every option here, and the look settings, back to normal (bindings: Input_ResetBindings)
EB_SCRIPT void  Accessibility_Reset(void);

#endif
