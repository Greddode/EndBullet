// Material assets (material.h)
#include "engine/material.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const blend_names[] = { "Opaque", "Cutout", "Transparent" };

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
    REFLECT_FIELD(SurfaceMaterial, normal_map, FIELD_ASSET, .tooltip = "Normal map: bumps and grooves lit without extra triangles (green = up, as glTF and Blender export it)"),
    REFLECT_FIELD(SurfaceMaterial, normal_strength, FIELD_F32, .min = 0, .max = 4, .step = 0.05f, .drawer = "slider",
                  .tooltip = "0 = flat, 1 = as painted"),
    REFLECT_FIELD(SurfaceMaterial, tiling, FIELD_VEC2, .step = 0.05f, .tooltip = "Texture repeats"),
    REFLECT_FIELD(SurfaceMaterial, blend, FIELD_ENUM, .enum_names = blend_names, .enum_count = 3,
                  .tooltip = "Opaque; Cutout (holes where opacity < 0.5); Transparent (see-through)"),
    REFLECT_FIELD(SurfaceMaterial, emission, FIELD_COLOR, .tooltip = "Glow colour"),
    REFLECT_FIELD(SurfaceMaterial, emission_strength, FIELD_F32, .min = 0, .max = 20, .step = 0.05f),
    REFLECT_FIELD(SurfaceMaterial, double_sided, FIELD_BOOL, .tooltip = "Draw back faces too (leaves, cloth)"),
    REFLECT_FIELD(SurfaceMaterial, shader, FIELD_STRING, .tooltip = "A shader of your own: the project path without the extension (.glsl on OpenGL, .hlsl on Direct3D 11); empty = the standard lit shader"),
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
