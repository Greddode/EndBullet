#ifndef ENGINE_OCCLUSION_H
#define ENGINE_OCCLUSION_H
// What is hidden behind something big is not drawn. The largest things in view are drawn first by the processor into a small picture
// of how near they are; a box that lies behind that picture everywhere is hidden. It is this frame's picture, so nothing shows up late.
// Private to the engine.
#include "engine/terrain.h"
#include <raylib.h>
#include <stdbool.h>

// A new picture for this view. False: not a view with depth (orthographic)
bool Occlusion_Begin(Matrix view, Matrix projection, int width, int height);
// Triangles that hide what is behind them: 3 corners each, only seen from the front unless two_sided. They must live until Finish
void Occlusion_Add(const Vector3 *corners, int triangles, Matrix world, bool two_sided);
void Occlusion_AddGround(const Terrain *ground, Vector3 eye);
void Occlusion_Finish(void);
int  Occlusion_Triangles(void);
// Always false between End and Finish. Any thread
bool Occlusion_Hides(BoundingBox box);
void Occlusion_End(void);
void Occlusion_Unload(void);
#endif
