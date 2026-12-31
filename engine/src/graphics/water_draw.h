#ifndef ENGINE_WATER_DRAW_H
#define ENGINE_WATER_DRAW_H
// Water with a 'clarity' (water.h): waves, what is under it bent and tinted by how much water lies before it, foam and the light
// that ripples throw on the ground. Private to the engine.
#include "engine/render.h"
#include "engine/water.h"
#include <raylib.h>
#include <stdbool.h>

// One sheet, its middle at 'at'. behind: PostFx_Behind's picture, or none. False: the shader did not build
bool WaterDraw_Sheet(const CWater *w, Vector3 at, Vector3 eye, RenderImage behind);
void WaterDraw_Unload(void);
#endif
