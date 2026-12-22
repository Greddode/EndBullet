#ifndef ENGINE_SHADOWS_H
#define ENGINE_SHADOWS_H
// Shadows from the Directional light (lighting.h): set its shadows to Hard or Soft and its
// shadow_mode to Realtime or Baked. Scene_Lighting (scene_render.h) draws them.
//   Realtime  redrawn every frame for shadow_distance around the camera: moving things
//             cast moving shadows.
//   Baked     drawn once for the whole scene, so far shadows cost nothing per frame.
//             Call Shadows_Bake after moving things (the editor's Bake button does).
void Shadows_Bake(void);           // the baked map is drawn again at the next frame
int  Shadows_BakeCount(void);      // times it has been drawn (tests, the editor's status)
void Shadows_Unload(void);         // GPU resources; before the window closes
#endif
