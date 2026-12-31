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
// (pixels below 0.5 are cut), Transparent (blended, drawn after the opaque things) and Additive (its light is added: holograms, beams).
// refraction (Transparent only) bends what is seen through it, and roughness then frosts it: glass, ice, lenses.
// packed_map holds occlusion, roughness and metallic in one picture. height_map with height_depth makes the texture stand out in
// relief as the eye moves (the outline of the model stays as it is). clear_coat, translucency and the detail maps: see the fields.
// Texture paths are project-relative or asset references ("guid:...").
// A material may name a shader of its own ("shader": "assets/shaders/ripple"): the model is then drawn with it, with
// userParam0..3 and userMap0..3 from the material. See docs/extension-points.md.
// Models use materials through their slots (scene_render.h): each slot of a model file can
// be remapped to a .mat in the model's import settings, or an entity's Model overrides all.
#include "engine/reflect.h"
#include "engine/render.h"
#include "engine/script_bind.h"
#include <raylib.h>
#include <stdbool.h>

#define MATERIAL_EXT      ".mat"
#define MATERIAL_PATH_MAX 128

typedef enum { MATERIAL_OPAQUE, MATERIAL_CUTOUT, MATERIAL_TRANSPARENT, MATERIAL_ADDITIVE } MaterialBlend;

// What the channels of packed_map hold (red, green, blue, alpha)
typedef enum {
    PACKED_ORM,                  // occlusion, roughness, metallic: glTF, and most Unreal packs
    PACKED_UNITY_MASK,           // metallic, occlusion, detail, smoothness: Unity HDRP
    PACKED_UNITY_METALLIC,       // metallic, and smoothness in alpha: Unity's built-in shader
    PACKED_RMO,                  // roughness, metallic, occlusion
    PACKED_MRO,                  // metallic, roughness, occlusion
    PACKED_LAYOUTS
} PackedLayout;

typedef struct SurfaceMaterial {
    Color   albedo;
    float   opacity;                          // 0..1
    float   metallic;                         // 0..1
    float   roughness;                        // 0..1
    char    albedo_map[MATERIAL_PATH_MAX];
    char    roughness_map[MATERIAL_PATH_MAX];
    char    normal_map[MATERIAL_PATH_MAX];    // tangent-space normals (glTF / OpenGL convention: green up); "" = none
    bool    normal_directx;                   // the normal map's green is down, as Unreal and DirectX tools make them
    bool    roughness_inverted;               // roughness_map holds smoothness (gloss): white = smooth
    int32_t packed_layout;                    // PackedLayout
    float   normal_strength;                  // 0 = flat, 1 = as painted, up to 4
    Vector2 tiling;                           // texture repeats per UV unit
    int32_t blend;                            // MaterialBlend
    Color   emission;                         // glow colour (alpha unused); times emission_map
    float   emission_strength;
    bool    double_sided;                     // back faces drawn too
    // More maps. Greyscale pictures are read from their red channel; "" = none
    char    metallic_map[MATERIAL_PATH_MAX];
    char    occlusion_map[MATERIAL_PATH_MAX]; // creases the light from around does not reach: white = open, black = hidden
    float   occlusion_strength;               // 0..1
    char    packed_map[MATERIAL_PATH_MAX];    // occlusion (red), roughness (green) and metallic (blue) in one picture, as glTF has them: used instead of those three
    char    emission_map[MATERIAL_PATH_MAX];  // colour, times emission
    char    height_map[MATERIAL_PATH_MAX];    // white = the surface, black = height_depth below it: bricks and cobbles that stand out
    float   height_depth;                     // metres
    float   clear_coat;                       // 0..1: a clear glossy layer over it (car paint, varnish, wet stone)
    float   clear_coat_roughness;
    float   translucency;                     // 0..1: light from behind shines through (leaves, cloth, paper)
    float   subsurface;                       // 0..1: light spreads under the surface before it comes out: skin, wax, marble, milk
    Color   subsurface_color;                 // how far each colour goes: red furthest in skin (alpha unused)
    float   subsurface_radius;                // metres: about 0.01 for skin. The rounder the surface against it, the more it shows
    char    detail_map[MATERIAL_PATH_MAX];    // a fine pattern seen up close, over the albedo: mid grey changes nothing
    char    detail_normal_map[MATERIAL_PATH_MAX];
    Vector2 detail_tiling;                    // its repeats per UV unit (not multiplied by tiling)
    float   detail_strength;                  // 0..2
    float   wind;                             // 0..1: how far it leans in the scene's Wind (wind.h), more the higher up: 0.1 a big tree, 1 grass
    float   wind_flutter;                     // 0..1: how much it trembles: leaves. A tree's bark and leaves need the same wind, or they come apart
    float   refraction;                       // 0..1, Transparent: how strongly it bends what is behind it (0: plain blending)
    float   thickness;                        // metres of it the light goes through: more shifts the picture further
    Color   absorption;                       // Transparent with refraction: the colour of light after going through absorption_distance of it (white: clear)
    float   absorption_distance;              // metres
    float   ior;                              // 1..3, index of refraction: how mirror-like a non-metal is straight on (1.5 glass, plastic, most things: 4%; water 1.33: 2%; diamond 2.4: 17%)
    float   anisotropy;                       // -1..1: brushed metal, hair, vinyl: the highlight stretches along the texture's U direction (positive) or V (negative)
    float   anisotropy_angle;                 // degrees: turns the grain
    float   sheen;                            // 0..1: a soft fuzzy rim of light where it turns away (velvet, cloth, dust)
    Color   sheen_color;
    float   sheen_roughness;                  // 0..1: how wide the rim is
    float   specular_aa;                      // 0..1: calms shimmering highlights on bumpy surfaces far away (0: off, 1: full)
    // A shader of the material's own (see docs/extension-points.md). Empty: the engine's lit shader.
    char    shader[MATERIAL_PATH_MAX];        // a .shadergraph file, or a project path without the extension: .glsl on OpenGL, .hlsl on Direct3D 11
    Vector4 param0, param1, param2, param3;   // the shader's userParam0..3
    char    map0[MATERIAL_PATH_MAX], map1[MATERIAL_PATH_MAX], map2[MATERIAL_PATH_MAX], map3[MATERIAL_PATH_MAX];   // userMap0..3
} SurfaceMaterial;

extern EB_DATA const TypeInfo SurfaceMaterialType;    // "Material"

void Material_Defaults(SurfaceMaterial *m);   // white, opaque, rough 0.6, not metallic
// Reads a .mat file (through vfs.h, so packed games work); missing fields keep the
// defaults. False (m holds defaults) if the file is missing or not JSON.
bool Material_Load(SurfaceMaterial *m, const char *path);
bool Material_Save(const SurfaceMaterial *m, const char *path);

// PICTURES. The first time a large picture is used it is compressed for the graphics card, which takes a second or so, on other
// threads; the surface shows a plain colour until then. The result is kept (.ebcache, and in an exported game's pack), so it
// happens once for each picture and each change of it. A picture's .meta file may say in "settings": "max_size": 2048 (pixels
// wide and high at most) and "compress": false (keep every pixel exact, at four times the memory).
EB_SCRIPT int  Material_PicturesLeft(void);    // still being compressed: for a loading screen
EB_SCRIPT void Material_WaitForPictures(void); // until none are left

// PREVIEW. A shape with the material on it, under a sky and a sun of its own, drawn into an RGBA8 target (render.h) with its
// top row first, as a picture has them. path is under c's root, as in a Model. turn: degrees around it. Between frames'
// scenes, not inside BeginMode3D. False without a GPU.
typedef enum { PREVIEW_BALL, PREVIEW_BOX, PREVIEW_CARD } MaterialPreviewShape;     // CARD: one flat square
struct ModelCache;
bool Material_DrawPreview(struct ModelCache *c, const char *path, MaterialPreviewShape shape, float turn, RenderImage target);
// Everything drawn with the .mat file (path under root, as in a Model) looks like m from now on, until the file changes or is
// read again: for showing a change that is not saved yet.
// A path with no file makes a material that is only in memory.
void Material_Show(const char *root, const char *path, const SurfaceMaterial *m);
// The same for a material's own shader or shader graph (path: what `shader` says): text is what the file would hold, for a
// graph what Graph_CompileShader gives (NULL: back to the file). False, and the old one stays, if it does not build.
bool Material_ShowShader(const char *root, const char *path, const char *text);
#endif
