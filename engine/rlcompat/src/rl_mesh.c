// Meshes on sokol_gfx (raylib's UploadMesh and DrawMesh; shaders are in rl_shader.c).
// one immutable buffer per attribute, ids in a table (Mesh.vboId). A buffer changed
// with rlUpdateVertexBuffer (CPU skinning, terrain edits) keeps a CPU copy that is streamed
// into a transient buffer each time it is drawn. Attributes a mesh lacks come from one-value
// buffers stepped per instance, as glVertexAttrib defaults do in raylib.
#include "rl_shader.h"
#include "rlgl.h"
#include "raymath.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define MAX_MESH_VERTEX_BUFFERS 9
#define MAX_MATERIAL_MAPS       12

// --- Buffers ---

typedef struct {
    bool used;
    sg_buffer buf;
    int size;
    unsigned char *shadow;                 // CPU copy of a buffer changed after upload
} Buf;

static struct { Buf *b; int count, cap; } B;
typedef struct { sg_buffer buf; int cap; } Stream;
static Stream streams[256];
static int nstreams, streams_used;
static sg_buffer defaults[MAX_ATTRS];      // one-value buffers for missing attributes

sg_buffer rlc_mesh_default_attr(int semantic) { return semantic >= 0 && semantic < MAX_ATTRS ? defaults[semantic] : (sg_buffer){ 0 }; }

static unsigned new_buffer(const void *data, int size, bool index) {
    if (!data || size <= 0) return 0;
    int slot = -1;
    for (int i = 0; i < B.count; i++) if (!B.b[i].used) { slot = i; break; }
    if (slot < 0) {
        if (B.count == B.cap) {
            int cap = B.cap ? B.cap * 2 : 256;
            Buf *b = realloc(B.b, (size_t)cap * sizeof *b);
            if (!b) return 0;
            B.b = b;
            B.cap = cap;
        }
        slot = B.count++;
    }
    Buf *b = &B.b[slot];
    memset(b, 0, sizeof *b);
    b->used = true;
    b->size = size;
    b->buf = sg_make_buffer(&(sg_buffer_desc){ .usage = { .vertex_buffer = !index, .index_buffer = index },
                                               .data = { data, (size_t)size } });
    return (unsigned)slot + 1;
}

static Buf *buffer(unsigned id) { return (id && (int)id <= B.count && B.b[id - 1].used) ? &B.b[id - 1] : NULL; }

static void free_buffer(unsigned id) {
    Buf *b = buffer(id);
    if (!b) return;
    sg_destroy_buffer(b->buf);
    free(b->shadow);
    memset(b, 0, sizeof *b);
}

unsigned int rlLoadVertexBuffer(const void *buffer, int size, bool dynamic) { (void)dynamic; return new_buffer(buffer, size, false); }
unsigned int rlLoadVertexBufferElement(const void *buffer, int size, bool dynamic) { (void)dynamic; return new_buffer(buffer, size, true); }
void rlUnloadVertexBuffer(unsigned int vboId) { free_buffer(vboId); }

void rlUpdateVertexBuffer(unsigned int bufferId, const void *data, int dataSize, int offset) {
    Buf *b = buffer(bufferId);
    if (!b || !data || offset < 0 || dataSize <= 0 || offset + dataSize > b->size) return;
    if (!b->shadow && !(b->shadow = calloc(1, (size_t)b->size))) return;
    memcpy(b->shadow + offset, data, (size_t)dataSize);
}

void UpdateMeshBuffer(Mesh mesh, int index, const void *data, int dataSize, int offset) {
    if (mesh.vboId && index >= 0 && index < MAX_MESH_VERTEX_BUFFERS) rlUpdateVertexBuffer(mesh.vboId[index], data, dataSize, offset);
}

// The buffer to bind: a changed one goes through a transient buffer
static sg_buffer bindable(Buf *b) {
    if (!b->shadow) return b->buf;
    int pick = -1;
    for (int i = streams_used; i < nstreams; i++) if (streams[i].cap >= b->size) { pick = i; break; }
    if (pick < 0) {
        if (nstreams == (int)(sizeof streams / sizeof streams[0])) return b->buf;    // out of streams: last upload
        pick = nstreams++;
        int cap = 1 << 16;
        while (cap < b->size) cap *= 2;
        streams[pick].buf = sg_make_buffer(&(sg_buffer_desc){ .usage = { .vertex_buffer = true, .write_transient = true },
                                                               .size = (size_t)cap });
        streams[pick].cap = cap;
    }
    if (pick != streams_used) {                   // keep the used ones at the front
        Stream t = streams[pick];
        streams[pick] = streams[streams_used];
        streams[streams_used] = t;
    }
    sg_buffer s = streams[streams_used++].buf;
    sg_write_buffer_transient(&(sg_write_buffer_desc){ .src.data = { b->shadow, (size_t)b->size }, .dst.buffer = s });
    return s;
}

void rlc_mesh_frame_end(void) { streams_used = 0; }

void rlc_mesh_init(void) {
    static const float zero4[4] = { 0, 0, 0, 0 }, normal[3] = { 0, 0, 1 }, tangent[4] = { 1, 0, 0, 1 };
    static const unsigned char white[4] = { 255, 255, 255, 255 };
    const void *data[MAX_ATTRS] = { zero4, zero4, normal, white, tangent, zero4 };
    const size_t size[MAX_ATTRS] = { 12, 8, 12, 4, 16, 8 };
    for (int a = 0; a < MAX_ATTRS; a++)
        defaults[a] = sg_make_buffer(&(sg_buffer_desc){ .usage.vertex_buffer = true, .data = { data[a], size[a] } });
    rlc_shader_init();
}

void rlc_mesh_shutdown(void) {
    for (int i = 0; i < B.count; i++) free(B.b[i].shadow);
    rlc_shader_shutdown();
    free(B.b);
    memset(&B, 0, sizeof B);
    nstreams = streams_used = 0;                // sg_shutdown frees the GPU objects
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
    if (mesh.vboId) for (int i = 0; i < MAX_MESH_VERTEX_BUFFERS; i++) free_buffer(mesh.vboId[i]);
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

static sg_pipeline mesh_pipeline(Shd *s, unsigned missing, bool indexed) {
    RlcTarget t = rlc_pass_target();
    int blend = rlc_blend_id();
    uint64_t key = missing | (uint64_t)indexed << 6 | (uint64_t)rlc_state_depth_test() << 7 | (uint64_t)rlc_state_depth_write() << 8 |
                   (uint64_t)(rlc_state_cull() & 1) << 9 | (uint64_t)(rlc_state_cull() >> 1) << 37 | (uint64_t)t.color << 10 | (uint64_t)t.depth << 17 | (uint64_t)t.sample_count << 24 |
                   (uint64_t)t.flipped << 31 | (uint64_t)blend << 32;
    for (int i = 0; i < s->npipes; i++) if (s->pipes[i].key == key) return s->pipes[i].pip;
    sg_pipeline_desc d = {
        .shader = s->shd,
        .index_type = indexed ? SG_INDEXTYPE_UINT16 : SG_INDEXTYPE_NONE,
        .cull_mode = rlc_state_cull() == 2 ? SG_CULLMODE_FRONT : rlc_state_cull() ? SG_CULLMODE_BACK : SG_CULLMODE_NONE,
        .face_winding = t.flipped ? SG_FACEWINDING_CW : SG_FACEWINDING_CCW,
        .depth = { .pixel_format = t.depth, .compare = rlc_state_depth_test() ? SG_COMPAREFUNC_LESS_EQUAL : SG_COMPAREFUNC_ALWAYS,
                   .write_enabled = rlc_state_depth_test() && rlc_state_depth_write() },
        .colors[0] = { .pixel_format = t.color, .blend = rlc_blend(blend) },
        .sample_count = t.sample_count,
        .label = "rlcompat mesh",
    };
    for (int i = 0; i < s->na; i++) {
        d.layout.attrs[i] = (sg_vertex_attr_state){ .buffer_index = i, .format = RLC_ATTR_FORMATS[s->semantic[i]] };
        if (missing & (1u << s->semantic[i])) d.layout.buffers[i].step_func = SG_VERTEXSTEP_PER_INSTANCE;
    }
    sg_pipeline p = sg_make_pipeline(&d);
    if (s->npipes < MAX_SHADER_PIPES) s->pipes[s->npipes++] = (ShaderPipe){ key, p };
    else { sg_destroy_pipeline(s->pipes[0].pip); s->pipes[0] = (ShaderPipe){ key, p }; }
    return p;
}

static void put_matrix(Shd *s, int loc, Matrix m) { rlc_shader_put(s, loc, MatrixToFloatV(m).v, 64); }

static void put_color(Shd *s, int loc, Color c) {
    float v[4] = { c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f };
    rlc_shader_put(s, loc, v, 16);
}

void DrawMesh(Mesh mesh, Material material, Matrix transform) {
    if (!mesh.vboId || !mesh.vaoId) return;
    Shd *s = rlc_shader(material.shader.id);
    int *locs = material.shader.locs;
    if (!s || !locs) s = rlc_shader_default(&locs);
    if (!s) return;
    rlDrawRenderBatchActive();                  // what was drawn before stays before
    rlc_pass_ensure();

    // Uniforms raylib sets for every draw
    Matrix view = rlGetMatrixModelview(), projection = rlGetMatrixProjection();
    Matrix model = MatrixMultiply(transform, rlGetMatrixTransform());
    Matrix modelview = MatrixMultiply(model, view);
    put_color(s, locs[SHADER_LOC_COLOR_DIFFUSE], material.maps ? material.maps[MATERIAL_MAP_DIFFUSE].color : WHITE);
    if (material.maps) put_color(s, locs[SHADER_LOC_COLOR_SPECULAR], material.maps[MATERIAL_MAP_SPECULAR].color);
    put_matrix(s, locs[SHADER_LOC_MATRIX_VIEW], view);
    RlcTarget target = rlc_pass_target();
    put_matrix(s, locs[SHADER_LOC_MATRIX_PROJECTION], rlc_clip(projection, target));
    put_matrix(s, locs[SHADER_LOC_MATRIX_MODEL], model);
    put_matrix(s, locs[SHADER_LOC_MATRIX_NORMAL], MatrixTranspose(MatrixInvert(model)));
    put_matrix(s, locs[SHADER_LOC_MATRIX_MVP], rlc_clip(MatrixMultiply(modelview, projection), target));

    sg_bindings bind = { 0 };
    unsigned missing = 0;
    for (int i = 0; i < s->na; i++) {
        Buf *b = buffer(mesh.vboId[s->semantic[i]]);
        if (b) bind.vertex_buffers[i] = bindable(b);
        else { bind.vertex_buffers[i] = defaults[s->semantic[i]]; missing |= 1u << s->semantic[i]; }
    }
    Buf *ib = mesh.indices ? buffer(mesh.vboId[RL_DEFAULT_SHADER_ATTRIB_LOCATION_INDICES]) : NULL;
    if (ib) bind.index_buffer = ib->buf;

    // Textures: the material's maps where the shader samples them, else what the shader was
    // given (SetShaderValueTexture), else white
    unsigned tex[MAX_SAMPLERS];
    for (int k = 0; k < s->ns; k++) tex[k] = s->sampler_tex[k] ? s->sampler_tex[k] : rlc_white_texture();
    for (int i = 0; material.maps && i < MAX_MATERIAL_MAPS && SHADER_LOC_MAP_DIFFUSE + i < RL_MAX_SHADER_LOCATIONS; i++) {
        int loc = locs[SHADER_LOC_MAP_DIFFUSE + i];
        if (material.maps[i].texture.id > 0 && loc >= SAMPLER_LOC && loc < SAMPLER_LOC + s->ns) tex[loc - SAMPLER_LOC] = material.maps[i].texture.id;
    }
    for (int k = 0; material.maps && k < s->ns; k++)                     // SetShaderValue(..., map, SHADER_UNIFORM_SAMPLER2D)
        if (s->sampler_map[k] >= 0 && s->sampler_map[k] < MAX_MATERIAL_MAPS && material.maps[s->sampler_map[k]].texture.id > 0)
            tex[k] = material.maps[s->sampler_map[k]].texture.id;
    for (int k = 0; k < s->ns; k++) {
        tex[k] = rlc_shader_texture(s, k, tex[k]);
        RlcTexture *t = rlc_texture(tex[k]);
        bind.views[k] = t->view;
        bind.samplers[k] = t->sampler;
    }

    sg_apply_pipeline(mesh_pipeline(s, missing, ib != NULL));
    sg_apply_bindings(&bind);
    for (int b = 0; b < s->nblocks; b++) sg_apply_uniforms(b, &(sg_range){ s->blob + s->block_off[b], (size_t)s->block_size[b] });
    if (rlc_state_wire()) rlc_platform_wire(true);
    sg_draw(0, ib ? mesh.triangleCount * 3 : mesh.vertexCount, 1);
    if (rlc_state_wire()) rlc_platform_wire(false);
}

// One draw per instance: the result raylib's instancing gives with a shader that uses the
// transform, without its speed. Shaders that read an instanceTransform attribute are not
// supported (rl_shader.c knows raylib's per-vertex attributes only).
void DrawMeshInstanced(Mesh mesh, Material material, const Matrix *transforms, int instances) {
    for (int i = 0; transforms && i < instances; i++) DrawMesh(mesh, material, transforms[i]);
}
