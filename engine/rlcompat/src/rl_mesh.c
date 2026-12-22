// raylib's meshes on eb_render: UploadMesh makes one buffer per attribute (Mesh.vboId holds
// RenderBuffer ids), and DrawMesh draws with the material's shader, colours and maps.
#include "rl_gfx.h"
#include "rlgl.h"
#include "raymath.h"
#include <stdlib.h>

#define MAX_MESH_VERTEX_BUFFERS 9
#define MAX_MATERIAL_MAPS       12

static unsigned new_buffer(const void *data, int size, bool index) { return Render_MakeBuffer(data, size, index).id; }

unsigned int rlLoadVertexBuffer(const void *buffer, int size, bool dynamic) { (void)dynamic; return new_buffer(buffer, size, false); }
unsigned int rlLoadVertexBufferElement(const void *buffer, int size, bool dynamic) { (void)dynamic; return new_buffer(buffer, size, true); }
void rlUnloadVertexBuffer(unsigned int vboId) { Render_FreeBuffer((RenderBuffer){ vboId }); }

void rlUpdateVertexBuffer(unsigned int bufferId, const void *data, int dataSize, int offset) {
    Render_UpdateBuffer((RenderBuffer){ bufferId }, data, dataSize, offset);
}

void UpdateMeshBuffer(Mesh mesh, int index, const void *data, int dataSize, int offset) {
    if (mesh.vboId && index >= 0 && index < MAX_MESH_VERTEX_BUFFERS) rlUpdateVertexBuffer(mesh.vboId[index], data, dataSize, offset);
}

// --- Meshes ---

void UploadMesh(Mesh *mesh, bool dynamic) {
    (void)dynamic;                              // changed buffers stream when drawn (see above)
    if (mesh->vaoId > 0) { TRACELOG(LOG_WARNING, "VAO: [ID %u] Trying to re-load an already loaded mesh", mesh->vaoId); return; }
    if (!mesh->vboId) mesh->vboId = RL_CALLOC(MAX_MESH_VERTEX_BUFFERS, sizeof(unsigned int));
    if (!mesh->vboId) return;
    int n = mesh->vertexCount;
    mesh->vboId[RL_DEFAULT_SHADER_ATTRIB_LOCATION_POSITION] = new_buffer(mesh->animVertices ? mesh->animVertices : mesh->vertices, n * 12, false);
    mesh->vboId[RL_DEFAULT_SHADER_ATTRIB_LOCATION_TEXCOORD] = new_buffer(mesh->texcoords, n * 8, false);
    mesh->vboId[RL_DEFAULT_SHADER_ATTRIB_LOCATION_NORMAL] = new_buffer(mesh->animNormals ? mesh->animNormals : mesh->normals, n * 12, false);
    mesh->vboId[RL_DEFAULT_SHADER_ATTRIB_LOCATION_COLOR] = new_buffer(mesh->colors, n * 4, false);
    mesh->vboId[RL_DEFAULT_SHADER_ATTRIB_LOCATION_TANGENT] = new_buffer(mesh->tangents, n * 16, false);
    mesh->vboId[RL_DEFAULT_SHADER_ATTRIB_LOCATION_TEXCOORD2] = new_buffer(mesh->texcoords2, n * 8, false);
    mesh->vboId[RL_DEFAULT_SHADER_ATTRIB_LOCATION_INDICES] = new_buffer(mesh->indices, mesh->triangleCount * 3 * 2, true);
    mesh->vaoId = mesh->vboId[RL_DEFAULT_SHADER_ATTRIB_LOCATION_POSITION];
    if (mesh->vaoId) TRACELOG(LOG_DEBUG, "VAO: [ID %u] Mesh uploaded successfully to VRAM (GPU)", mesh->vaoId);
}

void UnloadMesh(Mesh mesh) {
    if (mesh.vboId) for (int i = 0; i < MAX_MESH_VERTEX_BUFFERS; i++) rlUnloadVertexBuffer(mesh.vboId[i]);
    RL_FREE(mesh.vboId);
    RL_FREE(mesh.vertices);
    RL_FREE(mesh.texcoords);
    RL_FREE(mesh.normals);
    RL_FREE(mesh.colors);
    RL_FREE(mesh.tangents);
    RL_FREE(mesh.texcoords2);
    RL_FREE(mesh.indices);
    RL_FREE(mesh.boneWeights);
    RL_FREE(mesh.boneIndices);
    RL_FREE(mesh.animVertices);
    RL_FREE(mesh.animNormals);
}

static void color4(Color c, float out[4]) { out[0] = c.r / 255.0f; out[1] = c.g / 255.0f; out[2] = c.b / 255.0f; out[3] = c.a / 255.0f; }

void DrawMesh(Mesh mesh, Material material, Matrix transform) {
    if (!mesh.vboId || !mesh.vaoId) return;
    Shader shader = material.shader;
    if (!Render_ShaderValid((RenderShader){ shader.id }) || !shader.locs) shader = (Shader){ rlGetShaderIdDefault(), rlGetShaderLocsDefault() };
    rlc_shader_roles(shader);
    RenderDraw d = {
        .shader = { shader.id },
        .indices = { mesh.indices ? mesh.vboId[RL_DEFAULT_SHADER_ATTRIB_LOCATION_INDICES] : 0 },
        .model = MatrixMultiply(transform, rlGetMatrixTransform()),
    };
    for (int a = 0; a < RENDER_ATTR_COUNT; a++) d.attrs[a].id = mesh.vboId[a];   // raylib's locations are RenderAttr's
    d.count = d.indices.id ? mesh.triangleCount * 3 : mesh.vertexCount;
    float diffuse[4] = { 1, 1, 1, 1 }, specular[4];
    if (material.maps) color4(material.maps[MATERIAL_MAP_DIFFUSE].color, diffuse);
    d.diffuse = diffuse;
    if (material.maps) { color4(material.maps[MATERIAL_MAP_SPECULAR].color, specular); d.specular = specular; }

    // Textures: the material's maps where the shader samples them (by its locs, or as told by
    // SetShaderValue with SHADER_UNIFORM_SAMPLER2D); the rest are what the shader was given
    for (int i = 0; material.maps && i < MAX_MATERIAL_MAPS && SHADER_LOC_MAP_DIFFUSE + i < RL_MAX_SHADER_LOCATIONS; i++) {
        int k = shader.locs[SHADER_LOC_MAP_DIFFUSE + i] - RENDER_IMAGE_LOC;
        if (material.maps[i].texture.id > 0 && k >= 0 && k < RENDER_MAX_IMAGES) d.images[k].id = material.maps[i].texture.id;
    }
    for (int k = 0; material.maps && k < RENDER_MAX_IMAGES; k++) {
        int map = rlc_shader_map(shader.id, k);
        if (map >= 0 && map < MAX_MATERIAL_MAPS && material.maps[map].texture.id > 0) d.images[k].id = material.maps[map].texture.id;
    }
    Render_Draw(&d);
}

// One draw per instance: the result raylib's instancing gives with a shader that uses the
// transform, without its speed. Shaders that read an instanceTransform attribute are not
// supported (rl_shader.c knows raylib's per-vertex attributes only).
void DrawMeshInstanced(Mesh mesh, Material material, const Matrix *transforms, int instances) {
    for (int i = 0; transforms && i < instances; i++) DrawMesh(mesh, material, transforms[i]);
}
