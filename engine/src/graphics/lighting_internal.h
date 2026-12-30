#ifndef ENGINE_LIGHTING_INTERNAL_H
#define ENGINE_LIGHTING_INTERNAL_H
// The shader side of lighting.h and shadows.h, shared by the model and terrain shaders.
// LIGHTING_FS goes into a fragment shader after its own inputs and before main(); it gives
//     vec3 eb_lit(vec3 albedo, float metallic, float roughness, vec3 N, vec3 P)
// (float3 in HLSL): every light, ambient and the sun's shadow, for a point P with normal N,
//     vec3 eb_lit_full(albedo, metallic, roughness, N, P, float occlusion, vec3 coat, vec3 Ng)
// the same with occlusion, a clear coat and light through thin things (coat: strength, roughness, how much),
// and   vec3 eb_fog(vec3 color, vec3 P).
// The HLSL version keeps its uniforms in cbuffer register(b1) and the shadow map at t7.
#include "engine/render.h"
#include "graphics/environment.h"
#include <raylib.h>

extern const char *const LIGHTING_FS;

// A point or spot light as the shadow renderer needs it (the Lighting_Count lights in use; dist: from the eye to where it reaches)
typedef struct { Vector3 pos, dir; float range, spot_angle; bool point, wanted; float dist; } LocalLight;
bool Lighting_Local(int i, LocalLight *out);
void Lighting_SetShadowTile(int i, int first_tile);   // -1: no shadow
void Lighting_Upload(void);                           // the lamps to the GPU, once they and their shadow maps are known, before anything lit is drawn

typedef struct {
    EnvironmentLocs env;
    int local_vp, local_map;
    int sun_dir, sun_color, ambient, fog, view, count, lamp_base, lamp_grid, shadow_vp, shadow, shadow_map, shadow_map1, shadow_map2, cascade, cascade_b;
} LightingLocs;

void Lighting_Locate(RenderShader s, LightingLocs *l);
void Lighting_Apply(RenderShader s, const LightingLocs *l, Vector3 eye);   // the current lights
#endif
