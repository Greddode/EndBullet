// Material assets (material.h)
#include "engine/material.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const blend_names[] = { "Opaque", "Cutout", "Transparent", "Additive" };
static const char *const layout_names[] = { "Occlusion, roughness, metallic", "Unity mask map", "Unity metallic + smoothness", "Roughness, metallic, occlusion", "Metallic, roughness, occlusion" };

static const FieldInfo fields[] = {
    REFLECT_FIELD(SurfaceMaterial, albedo, FIELD_COLOR, .tooltip = "Base colour (times the albedo map)"),
    REFLECT_FIELD(SurfaceMaterial, opacity, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider",
                  .tooltip = "1 = solid. Used by Cutout and Transparent"),
    REFLECT_FIELD(SurfaceMaterial, metallic, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider",
                  .tooltip = "0 = paint, stone, wood; 1 = bare metal"),
    REFLECT_FIELD(SurfaceMaterial, roughness, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider",
                  .tooltip = "0 = mirror smooth, 1 = chalk (times the roughness map)"),
    REFLECT_FIELD(SurfaceMaterial, albedo_map, FIELD_ASSET, .tooltip = "Colour texture"),
    REFLECT_FIELD(SurfaceMaterial, roughness_map, FIELD_ASSET, .tooltip = "Greyscale texture: white = rough, black = smooth"),
    REFLECT_FIELD(SurfaceMaterial, roughness_inverted, FIELD_BOOL, .visible_if = "roughness_map", .tooltip = "The map holds smoothness (gloss): white = smooth"),
    REFLECT_FIELD(SurfaceMaterial, normal_map, FIELD_ASSET, .tooltip = "Normal map: bumps and grooves lit without extra triangles (green = up, as glTF and Blender export it)"),
    REFLECT_FIELD(SurfaceMaterial, normal_directx, FIELD_BOOL, .visible_if = "normal_map", .tooltip = "The normal map's green is down, as in Unreal and DirectX packs. If bumps look like dents, switch this"),
    REFLECT_FIELD(SurfaceMaterial, normal_strength, FIELD_F32, .min = 0, .max = 4, .step = 0.05f, .drawer = "slider",
                  .tooltip = "0 = flat, 1 = as painted"),
    REFLECT_FIELD(SurfaceMaterial, tiling, FIELD_VEC2, .step = 0.05f, .tooltip = "Texture repeats"),
    REFLECT_FIELD(SurfaceMaterial, blend, FIELD_ENUM, .enum_names = blend_names, .enum_count = 4,
                  .tooltip = "Opaque; Cutout (holes where opacity < 0.5); Transparent (see-through); Additive (adds its light: holograms, beams)"),
    REFLECT_FIELD(SurfaceMaterial, refraction, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider", .visible_if = "blend==2",
                  .tooltip = "Glass, ice, lenses: bends what is seen through it, and Roughness frosts it. 0 = plain see-through"),
    REFLECT_FIELD(SurfaceMaterial, thickness, FIELD_F32, .min = 0, .max = 10, .step = 0.01f, .visible_if = "refraction!=0", .tooltip = "Metres of it the light goes through: more shifts what is behind further"),
    REFLECT_FIELD(SurfaceMaterial, absorption, FIELD_COLOR, .visible_if = "refraction!=0", .tooltip = "Tinted glass: the colour of the light after it went through Absorption distance of the glass. White = clear"),
    REFLECT_FIELD(SurfaceMaterial, absorption_distance, FIELD_F32, .min = 0.001f, .max = 10, .step = 0.01f, .visible_if = "refraction!=0", .tooltip = "Metres of glass after which the light has the Absorption colour. Thicker glass is darker"),
    REFLECT_FIELD(SurfaceMaterial, ior, FIELD_F32, .min = 1, .max = 3, .step = 0.01f, .tooltip = "Index of refraction: how much a non-metal reflects when seen straight on. 1.5 for most things, 1.33 water, 2.4 diamond"),
    REFLECT_FIELD(SurfaceMaterial, anisotropy, FIELD_F32, .min = -1, .max = 1, .step = 0.01f, .drawer = "slider",
                  .tooltip = "Brushed metal, hair, vinyl records: the highlight stretches along the texture's U direction (positive) or V direction (negative)"),
    REFLECT_FIELD(SurfaceMaterial, anisotropy_angle, FIELD_F32, .min = -180, .max = 180, .step = 1, .visible_if = "anisotropy!=0", .tooltip = "Degrees: turns the grain"),
    REFLECT_FIELD(SurfaceMaterial, sheen, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider", .tooltip = "A soft fuzzy rim of light where the surface turns away: velvet, cloth, dust"),
    REFLECT_FIELD(SurfaceMaterial, sheen_color, FIELD_COLOR, .visible_if = "sheen!=0"),
    REFLECT_FIELD(SurfaceMaterial, sheen_roughness, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider", .visible_if = "sheen!=0", .tooltip = "How wide the rim is"),
    REFLECT_FIELD(SurfaceMaterial, specular_aa, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider",
                  .tooltip = "Calms highlights that shimmer on bumpy or finely detailed surfaces in the distance, by making them a little softer. 0 = off"),
    REFLECT_FIELD(SurfaceMaterial, emission, FIELD_COLOR, .tooltip = "Glow colour"),
    REFLECT_FIELD(SurfaceMaterial, emission_strength, FIELD_F32, .min = 0, .max = 20, .step = 0.05f),
    REFLECT_FIELD(SurfaceMaterial, emission_map, FIELD_ASSET, .tooltip = "Which parts glow, in colour (times Emission: make that white, and Emission strength above 0)"),
    REFLECT_FIELD(SurfaceMaterial, metallic_map, FIELD_ASSET, .tooltip = "Greyscale texture: white = metal (times Metallic, so set that to 1)"),
    REFLECT_FIELD(SurfaceMaterial, occlusion_map, FIELD_ASSET, .tooltip = "Greyscale texture: black = creases that light from around does not reach"),
    REFLECT_FIELD(SurfaceMaterial, occlusion_strength, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider"),
    REFLECT_FIELD(SurfaceMaterial, packed_map, FIELD_ASSET, .tooltip = "Occlusion (red), roughness (green) and metallic (blue) in one picture, as glTF has them; used instead of those three maps"),
    REFLECT_FIELD(SurfaceMaterial, packed_layout, FIELD_ENUM, .enum_names = layout_names, .enum_count = PACKED_LAYOUTS, .visible_if = "packed_map", .tooltip = "What is in the packed map's red, green, blue and alpha"),
    REFLECT_FIELD(SurfaceMaterial, height_map, FIELD_ASSET, .tooltip = "Greyscale texture: black parts lie deeper, so bricks and cobbles stand out in relief"),
    REFLECT_FIELD(SurfaceMaterial, height_depth, FIELD_F32, .min = 0, .max = 1, .step = 0.005f, .tooltip = "How deep black is, metres"),
    REFLECT_FIELD(SurfaceMaterial, clear_coat, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider",
                  .tooltip = "A clear glossy layer on top: car paint, varnish, wet stone"),
    REFLECT_FIELD(SurfaceMaterial, clear_coat_roughness, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider", .visible_if = "clear_coat!=0"),
    REFLECT_FIELD(SurfaceMaterial, translucency, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider",
                  .tooltip = "Light from behind shines through: leaves, cloth, paper"),
    REFLECT_FIELD(SurfaceMaterial, subsurface, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider",
                  .tooltip = "Light spreads under the surface: skin, wax, marble. Shadows and bumps get softer, with a red edge"),
    REFLECT_FIELD(SurfaceMaterial, subsurface_color, FIELD_COLOR, .visible_if = "subsurface!=0", .tooltip = "How far each colour spreads: red furthest in skin"),
    REFLECT_FIELD(SurfaceMaterial, subsurface_radius, FIELD_F32, .min = 0, .max = 1, .step = 0.001f, .visible_if = "subsurface!=0",
                  .tooltip = "How far, metres: about 0.01 for skin. For a model that is not life-size, change it with the size"),
    REFLECT_FIELD(SurfaceMaterial, detail_map, FIELD_ASSET, .tooltip = "A fine pattern over the colour, seen up close; mid grey changes nothing"),
    REFLECT_FIELD(SurfaceMaterial, detail_normal_map, FIELD_ASSET, .tooltip = "Fine bumps on top of the normal map's"),
    REFLECT_FIELD(SurfaceMaterial, detail_tiling, FIELD_VEC2, .step = 0.5f, .tooltip = "The detail maps' repeats"),
    REFLECT_FIELD(SurfaceMaterial, detail_strength, FIELD_F32, .min = 0, .max = 2, .step = 0.01f, .drawer = "slider"),
    REFLECT_FIELD(SurfaceMaterial, double_sided, FIELD_BOOL, .tooltip = "Draw back faces too (leaves, cloth)"),
    REFLECT_FIELD(SurfaceMaterial, wind, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider",
                  .tooltip = "How far it leans in the wind, more the higher up. 0.1 a big tree, 1 grass. Bark and leaves of one tree need the same"),
    REFLECT_FIELD(SurfaceMaterial, wind_flutter, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider", .tooltip = "How much it trembles: for leaves"),
    REFLECT_FIELD(SurfaceMaterial, shader, FIELD_STRING, .tooltip = "A .shadergraph file (Graph panel), or a shader you wrote: its project path without the extension (.glsl on OpenGL, .hlsl on Direct3D 11); empty = the standard lit shader"),
    REFLECT_FIELD(SurfaceMaterial, param0, FIELD_VEC4, .tooltip = "userParam0 in the shader"),
    REFLECT_FIELD(SurfaceMaterial, param1, FIELD_VEC4, .tooltip = "userParam1 in the shader"),
    REFLECT_FIELD(SurfaceMaterial, param2, FIELD_VEC4, .tooltip = "userParam2 in the shader"),
    REFLECT_FIELD(SurfaceMaterial, param3, FIELD_VEC4, .tooltip = "userParam3 in the shader"),
    REFLECT_FIELD(SurfaceMaterial, map0, FIELD_ASSET, .tooltip = "userMap0 in the shader"),
    REFLECT_FIELD(SurfaceMaterial, map1, FIELD_ASSET, .tooltip = "userMap1 in the shader"),
    REFLECT_FIELD(SurfaceMaterial, map2, FIELD_ASSET, .tooltip = "userMap2 in the shader"),
    REFLECT_FIELD(SurfaceMaterial, map3, FIELD_ASSET, .tooltip = "userMap3 in the shader"),
};

static const SurfaceMaterial defaults = {
    .albedo = { 255, 255, 255, 255 }, .opacity = 1, .metallic = 0, .roughness = 0.6f, .normal_strength = 1,
    .tiling = { 1, 1 }, .blend = MATERIAL_OPAQUE, .emission = { 0, 0, 0, 255 },
    .occlusion_strength = 1, .height_depth = 0.05f, .subsurface_color = { 255, 90, 50, 255 }, .subsurface_radius = 0.01f, .clear_coat_roughness = 0.05f, .detail_tiling = { 8, 8 }, .detail_strength = 1, .thickness = 0.1f,
    .absorption = { 255, 255, 255, 255 }, .absorption_distance = 1, .ior = 1.5f, .sheen_color = { 255, 255, 255, 255 }, .sheen_roughness = 0.5f, .specular_aa = 1,
};

const TypeInfo SurfaceMaterialType = REFLECT_NAMED_TYPE(SurfaceMaterial, "Material", fields, &defaults,
                                                       .tooltip = "How a surface looks under the lights");

void Material_Defaults(SurfaceMaterial *m) { *m = defaults; }

bool Material_Load(SurfaceMaterial *m, const char *path) {
    Material_Defaults(m);
    cJSON *doc = path && path[0] ? VirtualFiles_LoadJSON(path) : NULL;
    if (!doc) return false;
    bool ok = Reflect_FromJSON(&SurfaceMaterialType, m, doc, NULL, NULL);
    cJSON_Delete(doc);
    if (m->tiling.x == 0 && m->tiling.y == 0) m->tiling = (Vector2){ 1, 1 };
    return ok;
}

bool Material_Save(const SurfaceMaterial *m, const char *path) {
    cJSON *doc = Reflect_ToJSON(&SurfaceMaterialType, m, NULL, NULL);
    char *text = doc ? cJSON_Print(doc) : NULL;
    cJSON_Delete(doc);
    if (!text) return false;
    FILE *f = fopen(path, "wb");
    bool ok = f && fputs(text, f) >= 0 && fputc('\n', f) != EOF;
    if (f && fclose(f) != 0) ok = false;
    if (!ok) Log_Error("Material: cannot write %s", path);
    free(text);
    return ok;
}
