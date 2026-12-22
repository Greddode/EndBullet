#ifndef EDITOR_SNAP_H
#define EDITOR_SNAP_H
// Snapping for the gizmo's drags: moves to a grid (the world's, or steps from where the drag
// began), rotations in whole steps, scale factors in whole steps. Pure functions: the settings
// live in the editor's prefs (prefs.h), and holding Ctrl flips snapping for one drag.
#include <stdbool.h>

float Snap_Step(float v, float step);                  // v to the nearest multiple of step (v unchanged if step <= 0)
bool  Snap_Active(bool enabled, bool ctrl_held);       // the toggle, flipped by Ctrl
// A move of 'amount' along an axis, where the entity started at 'start' on that axis:
// world grid: the end lands on a multiple of step; else the amount itself is a multiple.
float Snap_Move(float amount, float start, float step, bool world_grid);
float Snap_Rotate(float radians, float step_degrees);
float Snap_Scale(float factor, float step);            // a scale value in whole steps (1.4, 1.5), never below one step (or 0.01)
#endif
