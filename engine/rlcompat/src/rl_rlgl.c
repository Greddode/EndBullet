// raylib's rlgl on sokol_gfx: the matrix stack, render state and the immediate-mode batch
// (rlBegin / rlVertex / rlEnd) that raylib's shapes, textures and text draw through.
// Vertices are recorded with their state (texture, matrices, depth, culling, scissor, blend
// mode) as commands, and drawn when the batch is flushed: at the end of a pass, before a mesh
// is drawn, on a change of shader (BeginShaderMode) or blend mode, or on
// rlDrawRenderBatchActive. Matrix semantics follow rlgl exactly.
#include "rl_shader.h"
#include "rlgl.h"
#include "raymath.h"
#include <stdlib.h>
#include <string.h>

#define STACK_SIZE   32
#define BUFFER_VERTS (6 * 32768)            // one transient vertex buffer: 4.5 MB
#define MAX_PIPES    64

typedef struct { float x, y, z, u, v; unsigned char r, g, b, a; } Vtx;

typedef struct {
    int first, count, mvp;
    unsigned tex;
    unsigned char lines, depth_test, depth_write, cull, scissor, blend;
    int sx, sy, sw, sh;
} Cmd;

typedef struct { Matrix mvp, modelview, projection; } Mats;
typedef struct { uint64_t key; sg_pipeline pip; } Pipe;

static struct {
    Matrix projection, modelview, transform, stack[STACK_SIZE];
    Matrix *current;
    int mode, depth;
    bool transform_required;

    int prim, prim_count;
    float u, v, z2d;
    unsigned char color[4];
    unsigned tex;
    bool depth_test, depth_write, cull, cull_front, wire;
    bool scissor;
    int sx, sy, sw, sh;
    bool dirty;                                  // state changed since the last command
    Vtx quad[4];

    Vtx *verts; int vcount, vcap;
    Cmd *cmds;  int ccount, ccap;
    Mats *mvps; int mcount, mcap;
    unsigned user_shader; int *locs;             // BeginShaderMode (0: the built-in one)

    sg_shader shader;
    Pipe pipes[MAX_PIPES]; int npipes;
    sg_buffer bufs[64]; int nbufs, used;
} B;

// --- Shader ---

#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; };\n"
    "struct vs_in { float3 pos : POSITION; float2 uv : TEXCOORD0; float4 color : COLOR0; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float4 color : COLOR0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.uv = i.uv; o.color = i.color; o.pos = mul(mvp, float4(i.pos, 1.0)); return o; }\n";
static const char *FS =
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "struct ps_in { float2 uv : TEXCOORD0; float4 color : COLOR0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return texture0.Sample(texture0_smp, i.uv) * i.color; }\n";
#else
static const char *VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec4 vertexColor;\n"
    "uniform mat4 mvp;\n"
    "out vec2 fragTexCoord; out vec4 fragColor;\n"
    "void main() { fragTexCoord = vertexTexCoord; fragColor = vertexColor; gl_Position = mvp * vec4(vertexPosition, 1.0); }\n";
static const char *FS =
    "#version 330\n"
    "in vec2 fragTexCoord; in vec4 fragColor;\n"
    "uniform sampler2D texture0;\n"
    "out vec4 finalColor;\n"
    "void main() { finalColor = texture(texture0, fragTexCoord) * fragColor; }\n";
#endif

void rlc_batch_init(void) {
    memset(&B, 0, sizeof B);
    B.projection = B.modelview = B.transform = MatrixIdentity();
    B.current = &B.modelview;
    B.mode = RL_MODELVIEW;
    B.color[0] = B.color[1] = B.color[2] = B.color[3] = 255;
    B.depth_write = B.cull = true;
    B.z2d = -1.0f;
    B.dirty = true;
    B.shader = sg_make_shader(&(sg_shader_desc){
        .vertex_func = { .source = VS, .d3d11_target = "vs_5_0" },
        .fragment_func = { .source = FS, .d3d11_target = "ps_5_0" },
        .attrs = { [0] = { .glsl_name = "vertexPosition", .hlsl_sem_name = "POSITION" },
                   [1] = { .glsl_name = "vertexTexCoord", .hlsl_sem_name = "TEXCOORD" },
                   [2] = { .glsl_name = "vertexColor", .hlsl_sem_name = "COLOR" } },
        .uniform_blocks[0] = { .stage = SG_SHADERSTAGE_VERTEX, .size = 64, .layout = SG_UNIFORMLAYOUT_NATIVE,
                               .glsl_uniforms[0] = { .type = SG_UNIFORMTYPE_MAT4, .glsl_name = "mvp" } },
        .views[0].texture = { .stage = SG_SHADERSTAGE_FRAGMENT, .image_type = SG_IMAGETYPE_2D,
                              .sample_type = SG_IMAGESAMPLETYPE_FLOAT },
        .samplers[0] = { .stage = SG_SHADERSTAGE_FRAGMENT, .sampler_type = SG_SAMPLERTYPE_FILTERING },
        .texture_sampler_pairs[0] = { .stage = SG_SHADERSTAGE_FRAGMENT, .view_slot = 0, .sampler_slot = 0,
                                      .glsl_name = "texture0" },
        .label = "rlcompat batch",
    });
}

void rlc_batch_shutdown(void) {
    free(B.verts); free(B.cmds); free(B.mvps);
    memset(&B, 0, sizeof B);                     // sg_shutdown frees the GPU objects
}

static uint64_t pipe_key(const Cmd *c, RlcTarget t) {
    return (uint64_t)c->lines | (uint64_t)c->depth_test << 1 | (uint64_t)c->depth_write << 2 |
           (uint64_t)(c->cull & 1) << 3 | (uint64_t)(c->cull >> 1) << 36 | (uint64_t)t.color << 4 | (uint64_t)t.depth << 12 | (uint64_t)t.sample_count << 20 |
           (uint64_t)t.flipped << 28 | (uint64_t)c->blend << 32;
}

static sg_pipeline_desc pipe_desc(const Cmd *c, RlcTarget t) {
    return (sg_pipeline_desc){
        .primitive_type = c->lines ? SG_PRIMITIVETYPE_LINES : SG_PRIMITIVETYPE_TRIANGLES,
        .cull_mode = c->cull == 2 ? SG_CULLMODE_FRONT : c->cull ? SG_CULLMODE_BACK : SG_CULLMODE_NONE,
        .face_winding = t.flipped ? SG_FACEWINDING_CW : SG_FACEWINDING_CCW,
        .depth = { .pixel_format = t.depth, .compare = c->depth_test ? SG_COMPAREFUNC_LESS_EQUAL : SG_COMPAREFUNC_ALWAYS,
                   .write_enabled = c->depth_test && c->depth_write },
        .colors[0] = { .pixel_format = t.color, .blend = rlc_blend(c->blend) },
        .sample_count = t.sample_count,
        .label = "rlcompat batch",
    };
}

static sg_pipeline pipeline(const Cmd *c, RlcTarget t) {
    uint64_t key = pipe_key(c, t);
    for (int i = 0; i < B.npipes; i++) if (B.pipes[i].key == key) return B.pipes[i].pip;
    sg_pipeline_desc d = pipe_desc(c, t);
    d.shader = B.shader;
    d.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
    d.layout.attrs[1].format = SG_VERTEXFORMAT_FLOAT2;
    d.layout.attrs[2].format = SG_VERTEXFORMAT_UBYTE4N;
    sg_pipeline p = sg_make_pipeline(&d);
    if (B.npipes < MAX_PIPES) B.pipes[B.npipes++] = (Pipe){ key, p };
    return p;
}

// A user shader drawing the batch: position, texcoord and colour come from the batch's
// vertices, other attributes from rl_mesh.c's one-value buffers (as raylib's glVertexAttrib
// defaults). Its pipelines live with the shader, keyed apart from the meshes' by bit 40.
static sg_pipeline shader_pipeline(Shd *s, const Cmd *c, RlcTarget t) {
    uint64_t key = pipe_key(c, t) | (uint64_t)1 << 40;
    for (int i = 0; i < s->npipes; i++) if (s->pipes[i].key == key) return s->pipes[i].pip;
    sg_pipeline_desc d = pipe_desc(c, t);
    d.shader = s->shd;
    for (int i = 0; i < s->na; i++) {
        int sem = s->semantic[i];
        if (sem == RL_DEFAULT_SHADER_ATTRIB_LOCATION_POSITION) d.layout.attrs[i] = (sg_vertex_attr_state){ .buffer_index = 0, .offset = 0, .format = SG_VERTEXFORMAT_FLOAT3 };
        else if (sem == RL_DEFAULT_SHADER_ATTRIB_LOCATION_TEXCOORD) d.layout.attrs[i] = (sg_vertex_attr_state){ .buffer_index = 0, .offset = 12, .format = SG_VERTEXFORMAT_FLOAT2 };
        else if (sem == RL_DEFAULT_SHADER_ATTRIB_LOCATION_COLOR) d.layout.attrs[i] = (sg_vertex_attr_state){ .buffer_index = 0, .offset = 20, .format = SG_VERTEXFORMAT_UBYTE4N };
        else {
            d.layout.attrs[i] = (sg_vertex_attr_state){ .buffer_index = i + 1, .format = RLC_ATTR_FORMATS[sem] };
            d.layout.buffers[i + 1].step_func = SG_VERTEXSTEP_PER_INSTANCE;
        }
    }
    d.layout.buffers[0].stride = (int)sizeof(Vtx);
    sg_pipeline p = sg_make_pipeline(&d);
    if (s->npipes < MAX_SHADER_PIPES) s->pipes[s->npipes++] = (ShaderPipe){ key, p };
    else { sg_destroy_pipeline(s->pipes[0].pip); s->pipes[0] = (ShaderPipe){ key, p }; }
    return p;
}

void rlSetShader(unsigned int id, int *locs) {
    unsigned want = rlc_shader(id) && locs && id != rlGetShaderIdDefault() ? id : 0;
    if (want == B.user_shader && (!want || locs == B.locs)) return;
    rlDrawRenderBatchActive();
    B.user_shader = want;
    B.locs = want ? locs : NULL;
}

void BeginShaderMode(Shader shader) { rlSetShader(shader.id, shader.locs); }
void EndShaderMode(void) { rlSetShader(0, NULL); }

// --- Recording ---

static void *grow(void *p, int *cap, int need, size_t item) {
    if (need <= *cap) return p;
    int n = *cap ? *cap * 2 : 1024;
    while (n < need) n *= 2;
    void *q = realloc(p, (size_t)n * item);
    if (!q) return NULL;
    *cap = n;
    return q;
}

static bool same_state(const Cmd *a, const Cmd *b) {
    return a->mvp == b->mvp && a->tex == b->tex && a->lines == b->lines && a->blend == b->blend && a->depth_test == b->depth_test &&
           a->depth_write == b->depth_write && a->cull == b->cull && a->scissor == b->scissor &&
           (!a->scissor || (a->sx == b->sx && a->sy == b->sy && a->sw == b->sw && a->sh == b->sh));
}

static void open_cmd(void) {
    B.dirty = false;
    Mats mats = { rlc_matrix_mvp(), B.modelview, B.projection };
    if (B.mcount == 0 || memcmp(&B.mvps[B.mcount - 1], &mats, sizeof mats) != 0) {
        Mats *m = grow(B.mvps, &B.mcap, B.mcount + 1, sizeof *m);
        if (!m) return;
        B.mvps = m;
        B.mvps[B.mcount++] = mats;
    }
    Cmd c = { .first = B.vcount, .mvp = B.mcount - 1, .tex = B.tex ? B.tex : rlc_white_texture(),
              .lines = B.prim == RL_LINES, .blend = (unsigned char)rlc_blend_id(), .depth_test = B.depth_test, .depth_write = B.depth_write,
              .cull = (unsigned char)rlc_state_cull(), .scissor = B.scissor, .sx = B.sx, .sy = B.sy, .sw = B.sw, .sh = B.sh };
    if (B.ccount > 0 && same_state(&B.cmds[B.ccount - 1], &c)) return;   // keep adding to it
    Cmd *cs = grow(B.cmds, &B.ccap, B.ccount + 1, sizeof *cs);
    if (!cs) return;
    B.cmds = cs;
    B.cmds[B.ccount++] = c;
}

static void push(Vtx v) {
    if (B.dirty || B.ccount == 0) open_cmd();
    Vtx *vs = grow(B.verts, &B.vcap, B.vcount + 1, sizeof *vs);
    if (!vs || B.ccount == 0) return;
    B.verts = vs;
    B.verts[B.vcount++] = v;
    B.cmds[B.ccount - 1].count++;
}

bool rlc_batch_pending(void) { return B.vcount > 0; }

void rlBegin(int mode) { B.prim = mode; B.prim_count = 0; B.dirty = true; }
void rlEnd(void) { B.prim_count = 0; B.z2d += 1.0f / 20000.0f; }

void rlVertex3f(float x, float y, float z) {
    Vtx v = { x, y, z, B.u, B.v, B.color[0], B.color[1], B.color[2], B.color[3] };
    if (B.transform_required) {
        const Matrix *t = &B.transform;
        v.x = t->m0 * x + t->m4 * y + t->m8 * z + t->m12;
        v.y = t->m1 * x + t->m5 * y + t->m9 * z + t->m13;
        v.z = t->m2 * x + t->m6 * y + t->m10 * z + t->m14;
    }
    if (B.prim == RL_QUADS) {
        B.quad[B.prim_count++ & 3] = v;
        if ((B.prim_count & 3) == 0) {           // a whole quad: two triangles
            push(B.quad[0]); push(B.quad[1]); push(B.quad[2]);
            push(B.quad[0]); push(B.quad[2]); push(B.quad[3]);
        }
        return;
    }
    B.prim_count++;
    push(v);
}

void rlVertex2f(float x, float y) { rlVertex3f(x, y, B.z2d); }
void rlVertex2i(int x, int y) { rlVertex3f((float)x, (float)y, B.z2d); }
void rlTexCoord2f(float x, float y) { B.u = x; B.v = y; }
void rlNormal3f(float x, float y, float z) { (void)x; (void)y; (void)z; }     // the batch has no lighting
void rlColor4ub(unsigned char r, unsigned char g, unsigned char b, unsigned char a) {
    B.color[0] = r; B.color[1] = g; B.color[2] = b; B.color[3] = a;
}
static unsigned char to_u8(float f) { return (unsigned char)(f <= 0 ? 0 : f >= 1 ? 255 : f * 255.0f + 0.5f); }
void rlColor4f(float r, float g, float b, float a) { rlColor4ub(to_u8(r), to_u8(g), to_u8(b), to_u8(a)); }
void rlColor3f(float r, float g, float b) { rlColor4f(r, g, b, 1.0f); }

void rlSetTexture(unsigned int id) { if (B.tex != id) { B.tex = id; B.dirty = true; } }
bool rlCheckRenderBatchLimit(int vCount) { (void)vCount; return false; }     // the batch grows instead

// --- State ---

static void set_flag(bool *f, bool on) { if (*f != on) { *f = on; B.dirty = true; } }
void rlEnableDepthTest(void)       { set_flag(&B.depth_test, true); }
void rlDisableDepthTest(void)      { set_flag(&B.depth_test, false); }
void rlEnableDepthMask(void)       { set_flag(&B.depth_write, true); }
void rlDisableDepthMask(void)      { set_flag(&B.depth_write, false); }
void rlEnableBackfaceCulling(void) { set_flag(&B.cull, true); }
void rlDisableBackfaceCulling(void){ set_flag(&B.cull, false); }
void rlEnableWireMode(void)        { B.wire = true; }        // meshes only (rl_model.c)
void rlDisableWireMode(void)       { B.wire = false; }
bool rlc_state_depth_test(void)  { return B.depth_test; }
bool rlc_state_depth_write(void) { return B.depth_write; }
int rlc_state_cull(void)         { return B.cull ? (B.cull_front ? 2 : 1) : 0; }
void rlSetCullFace(int mode)     { set_flag(&B.cull_front, mode == RL_CULL_FACE_FRONT); }
bool rlc_state_wire(void)        { return B.wire; }

// Scissor rectangle in target pixels, top-left origin (BeginScissorMode)
void rlEnableScissorTest(void) { set_flag(&B.scissor, true); }
void rlDisableScissorTest(void) { set_flag(&B.scissor, false); }
void rlScissor(int x, int y, int width, int height) {
    B.sx = x; B.sy = y; B.sw = width; B.sh = height;
    B.dirty = true;
}

// --- Matrices (rlgl's semantics) ---

void rlMatrixMode(int mode) {
    if (mode == RL_PROJECTION) B.current = &B.projection;
    else if (mode == RL_MODELVIEW) B.current = &B.modelview;
    B.mode = mode;
}

void rlPushMatrix(void) {
    if (B.depth >= STACK_SIZE) { TRACELOG(LOG_ERROR, "RLGL: Matrix stack overflow"); return; }
    if (B.mode == RL_MODELVIEW) {
        B.transform_required = true;
        B.current = &B.transform;
    }
    B.stack[B.depth++] = *B.current;
}

void rlPopMatrix(void) {
    if (B.depth > 0) *B.current = B.stack[--B.depth];
    if (B.depth == 0 && B.mode == RL_MODELVIEW) {
        B.current = &B.modelview;
        B.transform_required = false;
    }
    B.dirty = true;
}

static void apply(Matrix m) { *B.current = MatrixMultiply(m, *B.current); B.dirty = true; }
void rlLoadIdentity(void) { *B.current = MatrixIdentity(); B.dirty = true; }
void rlTranslatef(float x, float y, float z) { apply(MatrixTranslate(x, y, z)); }
void rlScalef(float x, float y, float z) { apply(MatrixScale(x, y, z)); }
void rlRotatef(float angle, float x, float y, float z) {
    Vector3 axis = { x, y, z };
    float len2 = x * x + y * y + z * z;
    if (len2 != 0.0f && len2 != 1.0f) axis = Vector3Scale(axis, 1.0f / sqrtf(len2));
    apply(MatrixRotate(axis, angle * DEG2RAD));
}
void rlMultMatrixf(const float *f) {
    Matrix m = { f[0], f[4], f[8], f[12], f[1], f[5], f[9], f[13],
                 f[2], f[6], f[10], f[14], f[3], f[7], f[11], f[15] };
    apply(m);
}

void rlFrustum(double left, double right, double bottom, double top, double znear, double zfar) {
    *B.current = MatrixMultiply(*B.current, MatrixFrustum(left, right, bottom, top, znear, zfar));
    B.dirty = true;
}
void rlOrtho(double left, double right, double bottom, double top, double znear, double zfar) {
    *B.current = MatrixMultiply(*B.current, MatrixOrtho(left, right, bottom, top, znear, zfar));
    B.dirty = true;
}

Matrix rlGetMatrixModelview(void) { return B.modelview; }
Matrix rlGetMatrixProjection(void) { return B.projection; }
Matrix rlGetMatrixTransform(void) { return B.transform_required ? B.transform : MatrixIdentity(); }
void rlSetMatrixModelview(Matrix m) { B.modelview = m; B.dirty = true; }
void rlSetMatrixProjection(Matrix m) { B.projection = m; B.dirty = true; }
void rlViewport(int x, int y, int width, int height) { (void)x; (void)y; (void)width; (void)height; }  // always the whole target
// OpenGL 4.3 core is what sokol asks for; Direct3D 11 (shader model 5) gives the same features
int rlGetVersion(void) { return RL_OPENGL_43; }

Matrix rlc_matrix_mvp(void) { return MatrixMultiply(B.modelview, B.projection); }

// --- Drawing the batch ---

static sg_buffer next_buffer(void) {
    if (B.used == B.nbufs) {
        if (B.nbufs == (int)(sizeof B.bufs / sizeof B.bufs[0])) return (sg_buffer){ 0 };
        B.bufs[B.nbufs++] = sg_make_buffer(&(sg_buffer_desc){
            .usage = { .vertex_buffer = true, .write_transient = true },
            .size = BUFFER_VERTS * sizeof(Vtx),
            .label = "rlcompat batch",
        });
    }
    return B.bufs[B.used++];
}

static void put_matrix(Shd *s, int loc, Matrix m) { rlc_shader_put(s, loc, MatrixToFloatV(m).v, 64); }

// The uniforms rlgl sets when a user shader draws the batch, its textures (texture0 is the
// command's) and the one-value buffers for attributes the batch lacks; then applies them
static void user_uniforms(Shd *s, const Cmd *c, RlcTarget t, sg_bindings *bind) {
    const Mats *m = &B.mvps[c->mvp];
    int *locs = B.locs;
    put_matrix(s, locs[SHADER_LOC_MATRIX_MVP], rlc_clip(m->mvp, t));
    put_matrix(s, locs[SHADER_LOC_MATRIX_PROJECTION], rlc_clip(m->projection, t));
    put_matrix(s, locs[SHADER_LOC_MATRIX_VIEW], m->modelview);
    Matrix model = rlGetMatrixTransform();
    put_matrix(s, locs[SHADER_LOC_MATRIX_MODEL], model);
    put_matrix(s, locs[SHADER_LOC_MATRIX_NORMAL], MatrixTranspose(MatrixInvert(model)));
    float white[4] = { 1, 1, 1, 1 };
    rlc_shader_put(s, locs[SHADER_LOC_COLOR_DIFFUSE], white, 16);
    int diffuse = locs[SHADER_LOC_MAP_DIFFUSE] >= SAMPLER_LOC ? locs[SHADER_LOC_MAP_DIFFUSE] - SAMPLER_LOC : 0;
    for (int k = 0; k < s->ns; k++) {
        unsigned id = k == diffuse ? c->tex : s->sampler_tex[k] ? s->sampler_tex[k] : rlc_white_texture();
        RlcTexture *x = rlc_texture(rlc_shader_texture(s, k, id));
        bind->views[k] = x->view;
        bind->samplers[k] = x->sampler;
    }
    for (int i = 0; i < s->na; i++) {
        int sem = s->semantic[i];
        if (sem != RL_DEFAULT_SHADER_ATTRIB_LOCATION_POSITION && sem != RL_DEFAULT_SHADER_ATTRIB_LOCATION_TEXCOORD &&
            sem != RL_DEFAULT_SHADER_ATTRIB_LOCATION_COLOR) bind->vertex_buffers[i + 1] = rlc_mesh_default_attr(sem);
    }
    for (int b = 0; b < s->nblocks; b++) sg_apply_uniforms(b, &(sg_range){ s->blob + s->block_off[b], (size_t)s->block_size[b] });
}

void rlDrawRenderBatchActive(void) {
    if (B.vcount == 0) { B.ccount = B.mcount = 0; return; }
    rlc_pass_ensure();
    RlcTarget t = rlc_pass_target();
    sg_buffer buf = { 0 };
    int chunk_start = 0, chunk_end = 0;
    bool scissor_on = false;
    for (int i = 0; i < B.ccount; i++) {
        const Cmd *c = &B.cmds[i];
        if (c->count == 0) continue;
        int prim = c->lines ? 2 : 3;
        if (!rlc_texture_ready(c->tex)) continue;
        RlcTexture *tex = rlc_texture(c->tex);
        if (tex->cube) { rlc_texture_ready(rlc_white_texture()); tex = rlc_texture(rlc_white_texture()); }   // the batch samples 2D
        Shd *s = B.user_shader ? rlc_shader(B.user_shader) : NULL;
        sg_apply_pipeline(s ? shader_pipeline(s, c, t) : pipeline(c, t));
        if (c->scissor) sg_apply_scissor_rect(c->sx, c->sy, c->sw, c->sh, !t.flipped);   // flipped: as GL would
        else if (scissor_on) sg_apply_scissor_rect(0, 0, t.width, t.height, true);
        scissor_on = c->scissor;
        sg_bindings bind = { .views[0] = tex->view, .samplers[0] = tex->sampler };
        if (s) user_uniforms(s, c, t, &bind);
        else sg_apply_uniforms(0, &(sg_range){ MatrixToFloatV(rlc_clip(B.mvps[c->mvp].mvp, t)).v, 64 });
        for (int done = 0; done < c->count;) {
            int pos = c->first + done;
            if (!buf.id || chunk_end - pos < prim) {         // upload the next stretch of vertices
                buf = next_buffer();
                if (!buf.id) { TRACELOG(LOG_WARNING, "RLCOMPAT: too many vertices this frame"); goto out; }
                chunk_start = pos;
                chunk_end = pos + (B.vcount - pos < BUFFER_VERTS ? B.vcount - pos : BUFFER_VERTS);
                sg_write_buffer_transient(&(sg_write_buffer_desc){
                    .src.data = { B.verts + chunk_start, (size_t)(chunk_end - chunk_start) * sizeof(Vtx) },
                    .dst.buffer = buf });
            }
            int n = c->count - done;
            if (n > chunk_end - pos) n = (chunk_end - pos) / prim * prim;
            bind.vertex_buffers[0] = buf;
            sg_apply_bindings(&bind);
            sg_draw(pos - chunk_start, n, 1);
            done += n;
        }
    }
    if (scissor_on) sg_apply_scissor_rect(0, 0, t.width, t.height, true);
out:
    B.vcount = B.ccount = B.mcount = 0;
    B.z2d = -1.0f;
    B.dirty = true;
}

void rlc_batch_frame_end(void) { B.used = 0; }
