// Meshes and shaders on sokol_gfx (raylib's UploadMesh, DrawMesh and the shader API).
//
// Shaders: raylib programs are GLSL with named attributes and uniforms, set by location at any
// time. sokol needs them described up front, so LoadShaderFromMemory reads the GLSL for its
// `in` attributes (raylib's names: vertexPosition...) and its uniforms. A location is an index
// into that list; values are kept in a block of memory per shader and applied at each draw,
// as GL keeps them in the program.
//
// Meshes: one immutable buffer per attribute, ids in a table (Mesh.vboId). A buffer changed
// with rlUpdateVertexBuffer (CPU skinning, terrain edits) keeps a CPU copy that is streamed
// into a transient buffer each time it is drawn. Attributes a mesh lacks come from one-value
// buffers stepped per instance, as glVertexAttrib defaults do in raylib.
#include "rl_gfx.h"
#include "rlgl.h"
#include "raymath.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define MAX_MESH_VERTEX_BUFFERS 9
#define MAX_MATERIAL_MAPS       12
#define MAX_UNIFORMS            128
#define MAX_SAMPLERS            12
#define MAX_ATTRS               6
#define SAMPLER_LOC             0x4000            // sampler k has location SAMPLER_LOC + k
#define MAX_SHADER_PIPES        32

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

// --- Shaders ---

typedef struct {
    char name[64];
    sg_uniform_type type;
    int count, offset, size, block;
} Uniform;

typedef struct { uint32_t key; sg_pipeline pip; } ShaderPipe;

typedef struct {
    bool used;
    sg_shader shd;
    Uniform u[MAX_UNIFORMS];
    int nu;
    char samplers[MAX_SAMPLERS][64];
    unsigned sampler_tex[MAX_SAMPLERS];   // SetShaderValueTexture
    int ns;
    int semantic[MAX_ATTRS];              // sokol attribute i reads raylib attribute semantic[i]
    int na;
    unsigned char *blob;
    int nblocks, block_off[SG_MAX_UNIFORMBLOCK_BINDSLOTS], block_size[SG_MAX_UNIFORMBLOCK_BINDSLOTS];
    ShaderPipe pipes[MAX_SHADER_PIPES];
    int npipes;
} Shd;

static struct { Shd *s; int count, cap; unsigned def; int *def_locs; } S;

static Shd *shd_get(unsigned id) { return (id && (int)id <= S.count && S.s[id - 1].used) ? &S.s[id - 1] : NULL; }

static const char *ATTR_NAMES[MAX_ATTRS] = { "vertexPosition", "vertexTexCoord", "vertexNormal",
                                             "vertexColor", "vertexTangent", "vertexTexCoord2" };
static const sg_vertex_format ATTR_FORMATS[MAX_ATTRS] = { SG_VERTEXFORMAT_FLOAT3, SG_VERTEXFORMAT_FLOAT2, SG_VERTEXFORMAT_FLOAT3,
                                                          SG_VERTEXFORMAT_UBYTE4N, SG_VERTEXFORMAT_FLOAT4, SG_VERTEXFORMAT_FLOAT2 };

static bool glsl_type(const char *t, sg_uniform_type *type, int *size) {
    static const struct { const char *name; sg_uniform_type type; int size; } T[] = {
        { "float", SG_UNIFORMTYPE_FLOAT, 4 }, { "vec2", SG_UNIFORMTYPE_FLOAT2, 8 }, { "vec3", SG_UNIFORMTYPE_FLOAT3, 12 },
        { "vec4", SG_UNIFORMTYPE_FLOAT4, 16 }, { "int", SG_UNIFORMTYPE_INT, 4 }, { "bool", SG_UNIFORMTYPE_INT, 4 },
        { "ivec2", SG_UNIFORMTYPE_INT2, 8 }, { "ivec3", SG_UNIFORMTYPE_INT3, 12 }, { "ivec4", SG_UNIFORMTYPE_INT4, 16 },
        { "mat4", SG_UNIFORMTYPE_MAT4, 64 },
    };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++)
        if (strcmp(t, T[i].name) == 0) { *type = T[i].type; *size = T[i].size; return true; }
    return false;
}

// Reads one shader stage's declarations: `in` attributes (vertex stage) and uniforms
static void parse(Shd *s, const char *src, bool vertex) {
    size_t n = strlen(src);
    char *text = malloc(n + 1);
    if (!text) return;
    size_t o = 0;
    for (size_t i = 0; i < n; i++) {                          // without comments and preprocessor lines
        if (src[i] == '#' && (i == 0 || src[i - 1] == '\n')) { while (i < n && src[i] != '\n') i++; text[o++] = ';'; continue; }
        if (src[i] == '/' && src[i + 1] == '/') { while (i < n && src[i] != '\n') i++; text[o++] = '\n'; continue; }
        if (src[i] == '/' && src[i + 1] == '*') { i += 2; while (i + 1 < n && !(src[i] == '*' && src[i + 1] == '/')) i++; i++; text[o++] = ' '; continue; }
        text[o++] = src[i];
    }
    text[o] = '\0';
    for (char *st = strtok(text, ";{}"); st; st = strtok(NULL, ";{}")) {
        char *w[16];
        int nw = 0;
        for (char *p = st; *p && nw < 16;) {                  // words, splitting at spaces, commas and brackets
            while (*p && (isspace((unsigned char)*p) || *p == ',')) *p++ = '\0';
            if (!*p) break;
            w[nw++] = p;
            while (*p && !isspace((unsigned char)*p) && *p != ',') p++;
        }
        if (nw < 3) continue;
        int k = 0;
        if (strncmp(w[0], "layout", 6) == 0) { while (k < nw && !strchr(w[k], ')')) k++; k++; }
        if (k >= nw) continue;
        bool uniform = strcmp(w[k], "uniform") == 0, in = vertex && strcmp(w[k], "in") == 0;
        if (!uniform && !in) continue;
        k++;
        while (k < nw && (strcmp(w[k], "lowp") == 0 || strcmp(w[k], "mediump") == 0 || strcmp(w[k], "highp") == 0 || strcmp(w[k], "flat") == 0)) k++;
        if (k + 1 >= nw) continue;
        const char *type = w[k++];
        for (; k < nw; k++) {
            char name[64];
            int count = 1;
            snprintf(name, sizeof name, "%s", w[k]);
            char *br = strchr(name, '[');
            if (br) { count = atoi(br + 1); *br = '\0'; if (count < 1) count = 1; }
            if (in) {
                for (int a = 0; a < MAX_ATTRS; a++)
                    if (strcmp(name, ATTR_NAMES[a]) == 0 && s->na < MAX_ATTRS) s->semantic[s->na++] = a;
                continue;
            }
            bool known = false;
            for (int i = 0; i < s->nu; i++) if (strcmp(s->u[i].name, name) == 0) known = true;
            for (int i = 0; i < s->ns; i++) if (strcmp(s->samplers[i], name) == 0) known = true;
            if (known) continue;
            if (strcmp(type, "sampler2D") == 0) {
                if (s->ns < MAX_SAMPLERS) snprintf(s->samplers[s->ns++], 64, "%s", name);
                continue;
            }
            sg_uniform_type ut;
            int size;
            if (!glsl_type(type, &ut, &size)) { TRACELOG(LOG_WARNING, "SHADER: uniform %s %s is not supported", type, name); continue; }
            if (s->nu == MAX_UNIFORMS) continue;
            Uniform *u = &s->u[s->nu++];
            snprintf(u->name, sizeof u->name, "%s", name);
            u->type = ut;
            u->count = count;
            u->size = size * count;
        }
    }
    free(text);
}

static unsigned new_shader_slot(void) {
    for (int i = 0; i < S.count; i++) if (!S.s[i].used) { memset(&S.s[i], 0, sizeof S.s[i]); S.s[i].used = true; return (unsigned)i + 1; }
    if (S.count == S.cap) {
        int cap = S.cap ? S.cap * 2 : 16;
        Shd *s = realloc(S.s, (size_t)cap * sizeof *s);
        if (!s) return 0;
        S.s = s;
        S.cap = cap;
    }
    memset(&S.s[S.count], 0, sizeof S.s[S.count]);
    S.s[S.count].used = true;
    return (unsigned)++S.count;
}

static void free_shader(Shd *s) {
    for (int i = 0; i < s->npipes; i++) sg_destroy_pipeline(s->pipes[i].pip);
    if (s->shd.id) sg_destroy_shader(s->shd);
    free(s->blob);
    memset(s, 0, sizeof *s);
}

int GetShaderLocation(Shader shader, const char *uniformName) {
    Shd *s = shd_get(shader.id);
    if (!s || !uniformName) return -1;
    for (int i = 0; i < s->nu; i++) if (strcmp(s->u[i].name, uniformName) == 0) return i;
    for (int i = 0; i < s->ns; i++) if (strcmp(s->samplers[i], uniformName) == 0) return SAMPLER_LOC + i;
    return -1;
}

int GetShaderLocationAttrib(Shader shader, const char *attribName) {
    Shd *s = shd_get(shader.id);
    if (!s || !attribName) return -1;
    for (int i = 0; i < s->na; i++) if (strcmp(ATTR_NAMES[s->semantic[i]], attribName) == 0) return s->semantic[i];
    return -1;
}

Shader LoadShaderFromMemory(const char *vsCode, const char *fsCode) {
    Shader out = { 0 };
    if (!vsCode || !fsCode) { TRACELOG(LOG_WARNING, "SHADER: both stages are needed here"); return out; }
    unsigned id = new_shader_slot();
    if (!id) return out;
    Shd *s = shd_get(id);
    parse(s, vsCode, true);
    parse(s, fsCode, false);

    sg_shader_desc d = { .vertex_func.source = vsCode, .fragment_func.source = fsCode, .label = "rlcompat shader" };
    for (int i = 0; i < s->na; i++) d.attrs[i].glsl_name = ATTR_NAMES[s->semantic[i]];
    int total = 0;
    for (int i = 0; i < s->nu; i++) {                         // blocks of 16 uniforms, packed
        int blk = i / SG_MAX_UNIFORMBLOCK_MEMBERS, m = i % SG_MAX_UNIFORMBLOCK_MEMBERS;
        if (blk >= SG_MAX_UNIFORMBLOCK_BINDSLOTS) { s->nu = i; break; }
        if (m == 0) { s->block_off[blk] = total; s->nblocks = blk + 1; }
        s->u[i].block = blk;
        s->u[i].offset = total;
        total += s->u[i].size;
        s->block_size[blk] = total - s->block_off[blk];
        sg_shader_uniform_block *ub = &d.uniform_blocks[blk];
        ub->stage = SG_SHADERSTAGE_FRAGMENT;                  // GL applies uniforms to the whole program
        ub->layout = SG_UNIFORMLAYOUT_NATIVE;
        ub->size = (uint32_t)s->block_size[blk];
        ub->glsl_uniforms[m] = (sg_glsl_shader_uniform){ .type = s->u[i].type, .array_count = (uint16_t)s->u[i].count,
                                                         .glsl_name = s->u[i].name };
    }
    for (int i = 0; i < s->ns; i++) {
        d.views[i].texture = (sg_shader_texture_view){ .stage = SG_SHADERSTAGE_FRAGMENT, .image_type = SG_IMAGETYPE_2D,
                                                       .sample_type = SG_IMAGESAMPLETYPE_FLOAT };
        d.samplers[i] = (sg_shader_sampler){ .stage = SG_SHADERSTAGE_FRAGMENT, .sampler_type = SG_SAMPLERTYPE_FILTERING };
        d.texture_sampler_pairs[i] = (sg_shader_texture_sampler_pair){ .stage = SG_SHADERSTAGE_FRAGMENT, .view_slot = (uint8_t)i,
                                                                       .sampler_slot = (uint8_t)i, .glsl_name = s->samplers[i] };
    }
    s->blob = calloc(1, (size_t)(total > 0 ? total : 1));
    s->shd = sg_make_shader(&d);
    if (!s->blob || sg_query_shader_state(s->shd) != SG_RESOURCESTATE_VALID) {
        TRACELOG(LOG_WARNING, "SHADER: [ID %u] Failed to load shader", id);
        free_shader(s);
        return out;
    }
    out.id = id;
    out.locs = RL_MALLOC(RL_MAX_SHADER_LOCATIONS * sizeof(int));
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
    TRACELOG(LOG_INFO, "SHADER: [ID %u] Shader loaded successfully (%d uniforms, %d textures)", id, s->nu, s->ns);
    return out;
}

bool IsShaderValid(Shader shader) { return shd_get(shader.id) != NULL && shader.locs != NULL; }

void UnloadShader(Shader shader) {
    Shd *s = shd_get(shader.id);
    if (!s || shader.id == S.def) return;
    free_shader(s);
    RL_FREE(shader.locs);
}

static void set_value(Shader shader, int loc, const void *value, int bytes) {
    Shd *s = shd_get(shader.id);
    if (!s || !value || loc < 0 || loc >= s->nu) return;
    Uniform *u = &s->u[loc];
    memcpy(s->blob + u->offset, value, (size_t)(bytes < u->size ? bytes : u->size));
}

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
    if (uniformType == SHADER_UNIFORM_SAMPLER2D) return;          // texture units: bound by the material
    set_value(shader, locIndex, value, type_size(uniformType) * (count > 0 ? count : 1));
}

void SetShaderValueMatrix(Shader shader, int locIndex, Matrix mat) {
    set_value(shader, locIndex, MatrixToFloatV(mat).v, 64);
}

void SetShaderValueTexture(Shader shader, int locIndex, Texture2D texture) {
    Shd *s = shd_get(shader.id);
    if (s && locIndex >= SAMPLER_LOC && locIndex < SAMPLER_LOC + s->ns) s->sampler_tex[locIndex - SAMPLER_LOC] = texture.id;
}

unsigned int rlGetShaderIdDefault(void) { return S.def; }
int *rlGetShaderLocsDefault(void) { return S.def_locs; }

// raylib's default shader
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

void rlc_mesh_init(void) {
    static const float zero4[4] = { 0, 0, 0, 0 }, normal[3] = { 0, 0, 1 }, tangent[4] = { 1, 0, 0, 1 };
    static const unsigned char white[4] = { 255, 255, 255, 255 };
    const void *data[MAX_ATTRS] = { zero4, zero4, normal, white, tangent, zero4 };
    const size_t size[MAX_ATTRS] = { 12, 8, 12, 4, 16, 8 };
    for (int a = 0; a < MAX_ATTRS; a++)
        defaults[a] = sg_make_buffer(&(sg_buffer_desc){ .usage.vertex_buffer = true, .data = { data[a], size[a] } });
    Shader def = LoadShaderFromMemory(DEFAULT_VS, DEFAULT_FS);
    S.def = def.id;
    S.def_locs = def.locs;
}

void rlc_mesh_shutdown(void) {
    for (int i = 0; i < B.count; i++) free(B.b[i].shadow);
    for (int i = 0; i < S.count; i++) free(S.s[i].blob);
    free(B.b); free(S.s);
    RL_FREE(S.def_locs);
    memset(&B, 0, sizeof B);
    memset(&S, 0, sizeof S);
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
    uint32_t key = missing | (uint32_t)indexed << 6 | (uint32_t)rlc_state_depth_test() << 7 | (uint32_t)rlc_state_depth_write() << 8 |
                   (uint32_t)rlc_state_cull() << 9 | (uint32_t)t.color << 10 | (uint32_t)t.depth << 17 | (uint32_t)t.sample_count << 24;
    for (int i = 0; i < s->npipes; i++) if (s->pipes[i].key == key) return s->pipes[i].pip;
    sg_pipeline_desc d = {
        .shader = s->shd,
        .index_type = indexed ? SG_INDEXTYPE_UINT16 : SG_INDEXTYPE_NONE,
        .cull_mode = rlc_state_cull() ? SG_CULLMODE_BACK : SG_CULLMODE_NONE,
        .face_winding = SG_FACEWINDING_CCW,
        .depth = { .pixel_format = t.depth, .compare = rlc_state_depth_test() ? SG_COMPAREFUNC_LESS_EQUAL : SG_COMPAREFUNC_ALWAYS,
                   .write_enabled = rlc_state_depth_test() && rlc_state_depth_write() },
        .colors[0] = { .pixel_format = t.color, .blend = { .enabled = true,
            .src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA, .dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .src_factor_alpha = SG_BLENDFACTOR_SRC_ALPHA, .dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA } },
        .sample_count = t.sample_count,
        .label = "rlcompat mesh",
    };
    for (int i = 0; i < s->na; i++) {
        d.layout.attrs[i] = (sg_vertex_attr_state){ .buffer_index = i, .format = ATTR_FORMATS[s->semantic[i]] };
        if (missing & (1u << s->semantic[i])) d.layout.buffers[i].step_func = SG_VERTEXSTEP_PER_INSTANCE;
    }
    sg_pipeline p = sg_make_pipeline(&d);
    if (s->npipes < MAX_SHADER_PIPES) s->pipes[s->npipes++] = (ShaderPipe){ key, p };
    else { sg_destroy_pipeline(s->pipes[0].pip); s->pipes[0] = (ShaderPipe){ key, p }; }
    return p;
}

static void put_matrix(Shd *s, int loc, Matrix m) {
    if (loc >= 0 && loc < s->nu) memcpy(s->blob + s->u[loc].offset, MatrixToFloatV(m).v, s->u[loc].size < 64 ? (size_t)s->u[loc].size : 64);
}

static void put_color(Shd *s, int loc, Color c) {
    float v[4] = { c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f };
    if (loc >= 0 && loc < s->nu) memcpy(s->blob + s->u[loc].offset, v, s->u[loc].size < 16 ? (size_t)s->u[loc].size : 16);
}

void DrawMesh(Mesh mesh, Material material, Matrix transform) {
    if (!mesh.vboId || !mesh.vaoId) return;
    Shd *s = shd_get(material.shader.id);
    int *locs = material.shader.locs;
    if (!s || !locs) { s = shd_get(S.def); locs = S.def_locs; }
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
    put_matrix(s, locs[SHADER_LOC_MATRIX_PROJECTION], projection);
    put_matrix(s, locs[SHADER_LOC_MATRIX_MODEL], model);
    put_matrix(s, locs[SHADER_LOC_MATRIX_NORMAL], MatrixTranspose(MatrixInvert(model)));
    put_matrix(s, locs[SHADER_LOC_MATRIX_MVP], MatrixMultiply(modelview, projection));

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
    for (int k = 0; k < s->ns; k++) {
        if (!rlc_texture_ready(tex[k])) { tex[k] = rlc_white_texture(); rlc_texture_ready(tex[k]); }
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
