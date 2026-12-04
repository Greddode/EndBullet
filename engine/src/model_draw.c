// Models through eb_render (model_draw.h)
#include "model_draw.h"
#include <raymath.h>
#include <stddef.h>

#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float4 vertexColor : COLOR0; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float4 color : COLOR0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.uv = i.vertexTexCoord; o.color = i.vertexColor;\n"
    "    o.pos = mul(mvp, float4(i.vertexPosition, 1.0)); return o; }\n";
static const char *FS =
    "cbuffer fs_params : register(b0) { float4 colDiffuse; };\n"
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "struct ps_in { float2 uv : TEXCOORD0; float4 color : COLOR0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return texture0.Sample(texture0_smp, i.uv) * colDiffuse * i.color; }\n";
#else
static const char *VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec4 vertexColor;\n"
    "out vec2 uv; out vec4 color;\n"
    "uniform mat4 mvp;\n"
    "void main() { uv = vertexTexCoord; color = vertexColor; gl_Position = mvp * vec4(vertexPosition, 1.0); }\n";
static const char *FS =
    "#version 330\n"
    "in vec2 uv; in vec4 color;\n"
    "out vec4 finalColor;\n"
    "uniform sampler2D texture0; uniform vec4 colDiffuse;\n"
    "void main() { finalColor = texture(texture0, uv) * colDiffuse * color; }\n";
#endif

static RenderShader unlit;

void ModelDraw_Shutdown(void) {
    Render_FreeShader(unlit);
    unlit.id = 0;
}

void ModelDraw(const Model *m, Matrix world, Color tint, RenderShader shader) {
    if (!m) return;
    if (!Render_ShaderValid(shader)) {
        if (!Render_ShaderValid(unlit)) unlit = Render_LoadShader(VS, FS);
        shader = unlit;
    }
    int main = Render_Role(shader, RENDER_ROLE_TEXTURE) - RENDER_IMAGE_LOC;
    Matrix model = MatrixMultiply(m->transform, world);
    for (int i = 0; i < m->meshCount; i++) {
        const Mesh *mesh = &m->meshes[i];
        if (!mesh->vboId || !mesh->vaoId) continue;
        RenderDraw d = { .shader = shader, .model = model };
        for (int a = 0; a < RENDER_ATTR_COUNT; a++) d.attrs[a].id = mesh->vboId[a];   // raylib's locations are RenderAttr's
        if (mesh->indices) d.indices.id = mesh->vboId[6];                           // RL_DEFAULT_SHADER_ATTRIB_LOCATION_INDICES
        d.count = d.indices.id ? mesh->triangleCount * 3 : mesh->vertexCount;
        float color[4] = { tint.r / 255.0f, tint.g / 255.0f, tint.b / 255.0f, tint.a / 255.0f };
        int mi = m->meshMaterial ? m->meshMaterial[i] : 0;
        const Material *mat = m->materials && mi >= 0 && mi < m->materialCount ? &m->materials[mi] : NULL;
        if (mat && mat->maps) {
            const MaterialMap *map = &mat->maps[MATERIAL_MAP_DIFFUSE];
            color[0] *= map->color.r / 255.0f; color[1] *= map->color.g / 255.0f;
            color[2] *= map->color.b / 255.0f; color[3] *= map->color.a / 255.0f;
            if (main >= 0 && main < RENDER_MAX_IMAGES) d.images[main].id = map->texture.id;
        }
        d.diffuse = color;
        Render_Draw(&d);
    }
}
