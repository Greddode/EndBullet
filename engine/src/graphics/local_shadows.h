#ifndef ENGINE_LOCAL_SHADOWS_H
#define ENGINE_LOCAL_SHADOWS_H
// Shadows of point and spot lights (lighting.h: CLight.cast_shadows): one atlas of LOCAL_SHADOW_TILES square depth maps.
// A spot light takes a tile, a point light six (the faces of a cube, in the order +X -X +Y -Y +Z -Z). A map holds the
// distance along its view axis (metres / 100) of what is nearest. The lit shaders (lighting.c: eb_local_shadow) find the
// tile from the light's first tile and, for points, the dominant axis.
#include "engine/render.h"
#include "engine/ecs.h"
#include "engine/terrain.h"
#include "engine/lighting.h"

typedef struct ModelCache ModelCache;
// After Lighting_Collect: gives the nearest shadow-casting lights their tiles and draws the casters into them
void LocalShadows_Render(const World *world, ModelCache *c, Terrain *terrain, Vector3 eye);
void LocalShadows_Off(void);                      // this frame has none
void LocalShadows_Apply(RenderShader s, int loc_vp, int loc_map);
int  LocalShadows_Used(void);                     // tiles drawn last frame
void LocalShadows_Unload(void);
#endif
