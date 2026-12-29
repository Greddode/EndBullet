#ifndef ENGINE_MATERIAL_H
#define ENGINE_MATERIAL_H
// Material assets (.mat files): how a surface looks under the scene's lights (lighting.h).
// A .mat is JSON written through reflection (reflect.h), so the editor's inspector edits it
// like a component:
//
//     { "albedo": [200, 180, 160, 255], "opacity": 1, "metallic": 0, "roughness": 0.6,
//       "albedo_map": "assets/textures/rock.png", "roughness_map": "", "normal_map": "", "tiling": [1, 1],
//       "blend": "Opaque", "emission": [0, 0, 0, 255], "emission_strength": 0 }
//
// albedo times albedo_map gives the colour; roughness times roughness_map's red channel
// (a greyscale picture: white = rough) gives the roughness. normal_map bends the surface normal per pixel (strength
// normal_strength), so lighting shows fine detail without more triangles; it needs no tangents in the model. opacity matters for Cutout
// (pixels below 0.5 are cut) and Transparent (blended, drawn after the opaque things).
// Texture paths are project-relative or asset references ("guid:...").
// A material may name a shader of its own ("shader": "assets/shaders/ripple"): the model is then drawn with it, with
// userParam0..3 and userMap0..3 from the material. See docs/extension-points.md.
// Models use materials through their slots (scene_render.h): each slot of a model file can
// be remapped to a .mat in the model's import settings, or an entity's Model overrides all.
#include "engine/reflect.h"
#include <raylib.h>
#include <stdbool.h>

#define MATERIAL_EXT      ".mat"
#define MATERIAL_PATH_MAX 128

typedef enum { MATERIAL_OPAQUE, MATERIAL_CUTOUT, MATERIAL_TRANSPARENT } MaterialBlend;

typedef struct {
    Color   albedo;
    float   opacity;                          // 0..1
    float   metallic;                         // 0..1
    float   roughness;                        // 0..1
    char    albedo_map[MATERIAL_PATH_MAX];
    char    roughness_map[MATERIAL_PATH_MAX];
    char    normal_map[MATERIAL_PATH_MAX];    // tangent-space normals (glTF / OpenGL convention: green up); "" = none
    float   normal_strength;                  // 0 = flat, 1 = as painted, up to 4
    Vector2 tiling;                           // texture repeats per UV unit
    int32_t blend;                            // MaterialBlend
    Color   emission;                         // glow colour (alpha unused)
    float   emission_strength;
    bool    double_sided;                     // back faces drawn too
    // A shader of the material's own (see docs/extension-points.md). Empty: the engine's lit shader.
    char    shader[MATERIAL_PATH_MAX];        // project path without the extension: .glsl on OpenGL, .hlsl on Direct3D 11
    Vector4 param0, param1, param2, param3;   // the shader's userParam0..3
    char    map0[MATERIAL_PATH_MAX], map1[MATERIAL_PATH_MAX], map2[MATERIAL_PATH_MAX], map3[MATERIAL_PATH_MAX];   // userMap0..3
} SurfaceMaterial;

extern EB_DATA const TypeInfo SurfaceMaterialType;    // "Material"

void Material_Defaults(SurfaceMaterial *m);   // white, opaque, rough 0.6, not metallic
// Reads a .mat file (through vfs.h, so packed games work); missing fields keep the
// defaults. False (m holds defaults) if the file is missing or not JSON.
bool Material_Load(SurfaceMaterial *m, const char *path);
bool Material_Save(const SurfaceMaterial *m, const char *path);
#endif
