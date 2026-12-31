#ifndef ENGINE_CLOUDS_H
#define ENGINE_CLOUDS_H
// The clouds of a Sky (sky.h). They are drawn by walking through a layer of cloud, which is too much work for every pixel of every
// frame: a picture of the whole dome of the sky is made a tile a frame, and the last two finished ones are blended, each moved on
// with the wind since. environment.c lays them over the sky, in the background and in what lights the scene.
//
// The picture: x and z of a direction over 1 + y, so the horizon is a circle.  red: sunlight that comes through (the root of a
// quarter of it), green: light from the sky, alpha: how much is covered.
#include "engine/render.h"
#include "engine/sky.h"
#include <raylib.h>
#include <stdbool.h>

#define CLOUD_SHADOW 256                 // the picture of the shadows, pixels wide and high
#define CLOUD_SHADOW_REACH 6000.0f       // and metres

typedef struct { RenderImage map[2]; float blend; Vector2 moved[2]; float height; } CloudLook;   // before and now; blend 1: only now

bool Clouds_On(const CSky *sky);
// Once a frame. to_sun: normalized. True: they look different enough by now for the sky's light to be worked out again
bool Clouds_Update(const CSky *sky, Vector3 to_sun, Vector3 eye);
bool Clouds_Look(const CSky *sky, CloudLook *out);
// The shadows into a square of a w x h target, and how the lit shaders find a place in it: middle x, z, 1 / metres, strength; the sun's slope x, z
void Clouds_DrawShadow(const CSky *sky, Vector3 to_sun, Vector3 eye, RenderImage target, int w, int h, int x, int y, float place[4], float slope[2]);
void Clouds_Unload(void);
#endif
