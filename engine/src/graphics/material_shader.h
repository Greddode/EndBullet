#ifndef ENGINE_MATERIAL_SHADER_H
#define ENGINE_MATERIAL_SHADER_H
// A material's own shader (material.h, "shader"): loaded from the project, kept per file and built again
// when the file changes. See docs/extension-points.md for what the file holds.
#include "graphics/lighting_internal.h"

typedef struct MaterialShader {
    RenderShader sh;
    int models;                   // instModel (mat4[128]) in the instanced variant, else -1
    LightingLocs locs;
    int param[4];                 // userParam0..3 (vec4), -1: not declared
    int time;                     // userTime (float: seconds since the program began)
    int tex_albedo, tex_rough;    // image indices of texture0, texture1 (-1: not declared)
    int tex_map[4];               // userMap0..3
    int tex_scene;                // sceneMap: the picture of what is behind (PostFx_Behind)
} MaterialShader;

// The shader for a material's "shader" field (a path without the extension), or NULL when it is empty, missing or
// does not build (logged once); the model is drawn with the normal shader then.
const MaterialShader *MaterialShader_Get(const char *root, const char *base);
// The same file built for drawing many copies at once (Scatter): only when its vertex section has an //@instance line
// (OpenGL only). NULL otherwise: the copies are then drawn one at a time with MaterialShader_Get's shader.
const MaterialShader *MaterialShader_GetInstanced(const char *root, const char *base);
#define MATERIAL_SHADER_INSTANCES 128
const char *MaterialShader_InstanceText(bool many);     // what an //@instance line becomes (for tests)
void MaterialShader_Clear(void);              // frees them all (the GPU is about to go)
#endif
