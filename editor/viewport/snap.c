#include "viewport/snap.h"
#include <math.h>

float Snap_Step(float v, float step) { return step > 0 ? roundf(v / step) * step : v; }

bool Snap_Active(bool enabled, bool ctrl_held) { return enabled != ctrl_held; }

float Snap_Move(float amount, float start, float step, bool world_grid) {
    if (step <= 0) return amount;
    return world_grid ? Snap_Step(start + amount, step) - start : Snap_Step(amount, step);
}

float Snap_Rotate(float radians, float step_degrees) {
    return step_degrees > 0 ? Snap_Step(radians, step_degrees * 3.14159265358979f / 180.0f) : radians;
}

float Snap_Scale(float factor, float step) {
    float lowest = step > 0.01f ? step : 0.01f;
    float f = Snap_Step(factor, step);
    return f < lowest ? lowest : f;
}
