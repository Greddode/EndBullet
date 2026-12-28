// raylib's shader API on eb_render's shaders (which read the source for its attributes,
// uniforms and textures; see render.h for the GLSL and HLSL rules). A raylib location is an
// eb_render location. What raylib adds: Shader.locs (the standard uniforms, which become
// eb_render's roles at each draw), the default shader, and textures that read a material map.
#include "rl_gfx.h"
#include "rlgl.h"
#include "raymath.h"
#include <stdlib.h>
#include <string.h>

static struct {
    unsigned def;
    int *def_locs;
    int (*maps)[RENDER_MAX_IMAGES];       // per shader id: SetShaderValue(..., SHADER_UNIFORM_SAMPLER2D)
    int nmaps;
} S;

static RenderShader rs(unsigned id) { return (RenderShader){ id }; }

int rlc_shader_map(unsigned shader, int k) {
    return shader > 0 && (int)shader <= S.nmaps && k >= 0 && k < RENDER_MAX_IMAGES ? S.maps[shader - 1][k] : -1;
}

static void reset_maps(unsigned shader) {
    if ((int)shader > S.nmaps) {
        int n = (int)shader + 16;
        int (*m)[RENDER_MAX_IMAGES] = realloc(S.maps, (size_t)n * sizeof *m);
        if (!m) return;
        S.maps = m;
        for (int i = S.nmaps; i < n; i++) for (int k = 0; k < RENDER_MAX_IMAGES; k++) S.maps[i][k] = -1;
        S.nmaps = n;
    }
    for (int k = 0; k < RENDER_MAX_IMAGES; k++) S.maps[shader - 1][k] = -1;
}

void rlc_shader_roles(Shader s) {
    if (!s.locs) return;
    static const int LOC[RENDER_ROLE_COUNT] = { SHADER_LOC_MATRIX_MVP, SHADER_LOC_MATRIX_VIEW, SHADER_LOC_MATRIX_PROJECTION,
        SHADER_LOC_MATRIX_MODEL, SHADER_LOC_MATRIX_NORMAL, SHADER_LOC_COLOR_DIFFUSE, SHADER_LOC_COLOR_SPECULAR, SHADER_LOC_MAP_DIFFUSE };
    for (int r = 0; r < RENDER_ROLE_COUNT; r++) Render_SetRole(rs(s.id), (RenderRole)r, s.locs[LOC[r]]);
}

int GetShaderLocation(Shader shader, const char *uniformName) { return Render_ShaderLocation(rs(shader.id), uniformName); }

static const char *ATTR_NAMES[RENDER_ATTR_COUNT] = { "vertexPosition", "vertexTexCoord", "vertexNormal",
                                                     "vertexColor", "vertexTangent", "vertexTexCoord2", "vertexBoneIds", "vertexBoneWeights" };

// The attribute's raylib location (RL_DEFAULT_SHADER_ATTRIB_LOCATION_*, eb_render's RenderAttr order)
int GetShaderLocationAttrib(Shader shader, const char *attribName) {
    for (int a = 0; attribName && a < RENDER_ATTR_COUNT; a++)
        if (strcmp(attribName, ATTR_NAMES[a]) == 0) return Render_ShaderHasAttr(rs(shader.id), (RenderAttr)a) ? a : -1;
    return -1;
}

static const char *DEFAULT_VS, *DEFAULT_FS;

// A missing stage is raylib's default one, as in raylib
Shader LoadShaderFromMemory(const char *vsCode, const char *fsCode) {
    Shader out = { 0 };
    unsigned id = Render_LoadShader(vsCode ? vsCode : DEFAULT_VS, fsCode ? fsCode : DEFAULT_FS).id;
    if (!id) return out;
    out.id = id;
    out.locs = RL_MALLOC(RL_MAX_SHADER_LOCATIONS * sizeof(int));
    if (!out.locs) { Render_FreeShader(rs(id)); return (Shader){ 0 }; }
    reset_maps(id);
    for (int i = 0; i < RL_MAX_SHADER_LOCATIONS; i++) out.locs[i] = -1;
    out.locs[SHADER_LOC_VERTEX_POSITION] = GetShaderLocationAttrib(out, "vertexPosition");
    out.locs[SHADER_LOC_VERTEX_TEXCOORD01] = GetShaderLocationAttrib(out, "vertexTexCoord");
    out.locs[SHADER_LOC_VERTEX_TEXCOORD02] = GetShaderLocationAttrib(out, "vertexTexCoord2");
    out.locs[SHADER_LOC_VERTEX_NORMAL] = GetShaderLocationAttrib(out, "vertexNormal");
    out.locs[SHADER_LOC_VERTEX_TANGENT] = GetShaderLocationAttrib(out, "vertexTangent");
    out.locs[SHADER_LOC_VERTEX_COLOR] = GetShaderLocationAttrib(out, "vertexColor");
    out.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(out, "mvp");
    out.locs[SHADER_LOC_MATRIX_VIEW] = GetShaderLocation(out, "matView");
    out.locs[SHADER_LOC_MATRIX_PROJECTION] = GetShaderLocation(out, "matProjection");
    out.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(out, "matModel");
    out.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(out, "matNormal");
    out.locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(out, "colDiffuse");
    out.locs[SHADER_LOC_MAP_DIFFUSE] = GetShaderLocation(out, "texture0");
    out.locs[SHADER_LOC_MAP_SPECULAR] = GetShaderLocation(out, "texture1");
    out.locs[SHADER_LOC_MAP_NORMAL] = GetShaderLocation(out, "texture2");
    return out;
}

bool IsShaderValid(Shader shader) { return Render_ShaderValid(rs(shader.id)) && shader.locs != NULL; }

void UnloadShader(Shader shader) {
    if (!Render_ShaderValid(rs(shader.id)) || shader.id == S.def) return;
    Render_FreeShader(rs(shader.id));
    RL_FREE(shader.locs);
}

// --- Values ---

static int type_size(int type) {
    switch (type) {
    case SHADER_UNIFORM_FLOAT: case SHADER_UNIFORM_INT: case SHADER_UNIFORM_UINT: case SHADER_UNIFORM_SAMPLER2D: return 4;
    case SHADER_UNIFORM_VEC2: case SHADER_UNIFORM_IVEC2: case SHADER_UNIFORM_UIVEC2: return 8;
    case SHADER_UNIFORM_VEC3: case SHADER_UNIFORM_IVEC3: case SHADER_UNIFORM_UIVEC3: return 12;
    case SHADER_UNIFORM_VEC4: case SHADER_UNIFORM_IVEC4: case SHADER_UNIFORM_UIVEC4: return 16;
    default: return 0;
    }
}

void SetShaderValue(Shader shader, int locIndex, const void *value, int uniformType) {
    SetShaderValueV(shader, locIndex, value, uniformType, 1);
}

void SetShaderValueV(Shader shader, int locIndex, const void *value, int uniformType, int count) {
    if (uniformType == SHADER_UNIFORM_SAMPLER2D) {                // as raylib: the texture reads that material map
        int k = locIndex - RENDER_IMAGE_LOC;
        if (value && shader.id && (int)shader.id <= S.nmaps && k >= 0 && k < RENDER_MAX_IMAGES)
            S.maps[shader.id - 1][k] = *(const int *)value;
        return;
    }
    Render_SetUniform(rs(shader.id), locIndex, value, type_size(uniformType) * (count > 0 ? count : 1));
}

void SetShaderValueMatrix(Shader shader, int locIndex, Matrix mat) {
    Render_SetUniform(rs(shader.id), locIndex, MatrixToFloatV(mat).v, 64);
}

void SetShaderValueTexture(Shader shader, int locIndex, Texture2D texture) {
    Render_SetUniformImage(rs(shader.id), locIndex, (RenderImage){ texture.id });
}

unsigned int rlGetShaderIdDefault(void) { return S.def; }
int *rlGetShaderLocsDefault(void) { return S.def_locs; }

// --- raylib's default shader ---

#if defined(RLC_HLSL)
static const char *DEFAULT_VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float4 vertexColor : COLOR0; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float4 color : COLOR0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.uv = i.vertexTexCoord; o.color = i.vertexColor;\n"
    "    o.pos = mul(mvp, float4(i.vertexPosition, 1.0)); return o; }\n";
static const char *DEFAULT_FS =
    "cbuffer fs_params : register(b0) { float4 colDiffuse; };\n"
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "struct ps_in { float2 uv : TEXCOORD0; float4 color : COLOR0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return texture0.Sample(texture0_smp, i.uv) * colDiffuse * i.color; }\n";
#else
static const char *DEFAULT_VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec4 vertexColor;\n"
    "out vec2 fragTexCoord; out vec4 fragColor;\n"
    "uniform mat4 mvp;\n"
    "void main() { fragTexCoord = vertexTexCoord; fragColor = vertexColor; gl_Position = mvp * vec4(vertexPosition, 1.0); }\n";
static const char *DEFAULT_FS =
    "#version 330\n"
    "in vec2 fragTexCoord; in vec4 fragColor;\n"
    "out vec4 finalColor;\n"
    "uniform sampler2D texture0; uniform vec4 colDiffuse;\n"
    "void main() { finalColor = texture(texture0, fragTexCoord) * colDiffuse * fragColor; }\n";
#endif

Shader LoadShader(const char *vsFileName, const char *fsFileName) {
    char *vs = vsFileName ? LoadFileText(vsFileName) : NULL;
    char *fs = fsFileName ? LoadFileText(fsFileName) : NULL;
    Shader shader = { 0 };
    if ((vsFileName && !vs) || (fsFileName && !fs)) TRACELOG(LOG_WARNING, "SHADER: Failed to load shader files");
    else shader = LoadShaderFromMemory(vs, fs);
    UnloadFileText(vs);
    UnloadFileText(fs);
    return shader;
}

void rlc_shader_init(void) {
    Shader def = LoadShaderFromMemory(DEFAULT_VS, DEFAULT_FS);
    S.def = def.id;
    S.def_locs = def.locs;
}

void rlc_shader_shutdown(void) {
    RL_FREE(S.def_locs);
    free(S.maps);
    memset(&S, 0, sizeof S);                    // Render_Shutdown frees the shaders
}
