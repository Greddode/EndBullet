#ifndef ENGINE_SHADOWS_INTERNAL_H
#define ENGINE_SHADOWS_INTERNAL_H
// The sun's shadow map (lighting.h: Directional light, shadows Hard or Soft, Realtime or
// Baked). Shadows_Render draws what casts shadows into it from the sun's side; the lit
// shaders read it through Shadows_Apply (lighting_internal.h's eb_shadow).
//   Realtime: every frame, a square shadow_distance across centred on the camera.
//   Baked:    once for the whole scene (terrain and models), when first needed and again
//             after Shadows_Bake; nothing is drawn for it on other frames.
#include "engine/render.h"
#include "engine/ecs.h"
#include "engine/scene_render.h"
#include "engine/terrain.h"
#include "graphics/lighting_internal.h"

typedef struct ModelCache ModelCache;
void Shadows_Render(const World *world, ModelCache *c, Terrain *terrain, Vector3 eye);
void Shadows_Apply(RenderShader s, const LightingLocs *locs);
void Shadows_Off(void);                          // this frame has no shadow map

// Drawing casters with a depth shader (scene_render.c, terrain.c). Scatter copies are drawn with
// inst, as far as their cull_distance from eye; an eye of NaN draws every copy (a baked map).
void Scene_DrawWith(const World *world, ModelCache *c, RenderShader s, RenderShader inst, Vector3 eye);
RenderShader Scene_LoadDepthInstanced(bool local);   // the depth shader for scatter copies (sun, or point/spot)
// The sky, terrain and models as eye sees them, for a reflection probe (the lights and shadows are ready). still_only:
// without animated models, which would stay in a picture taken once.
void scene_draw_surroundings(const World *world, ModelCache *c, Terrain *terrain, Vector3 eye, bool still_only);
void Terrain_DrawWith(Terrain *terrain, Vector3 eye, RenderShader s);
#endif
