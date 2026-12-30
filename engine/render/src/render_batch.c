// The immediate batch (Render_Vertices): vertices are recorded with their state (image,
// shader, matrices, depth, culling, scissor, blend) as commands, and drawn when the batch is
// flushed: at the end of a pass, before a mesh is drawn, or on Render_Flush.
#include "render_internal.h"
#include "raymath.h"
#include <stdlib.h>
#include <string.h>

#define BUFFER_VERTS (6 * 32768)            // one transient vertex buffer: 4.5 MB

typedef struct {
    int first, count, mats;
    uint32_t image, shader;
    bool lines;
    RenderState st;
} Cmd;

typedef struct { Matrix view, projection; } Mats;

static struct {
    bool dirty;                                  // state changed since the last command
    uint32_t shader;                             // Render_SetBatchShader (0: built in)
    uint32_t flushes;
    RenderShader builtin;
    RenderVertex *verts; int vcount, vcap;
    Cmd *cmds;  int ccount, ccap;
    Mats *mats; int mcount, mcap;
    sg_buffer bufs[64]; int nbufs, used;
} B;

#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float4 vertexColor : COLOR0; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float4 color : COLOR0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.uv = i.vertexTexCoord; o.color = i.vertexColor; o.pos = mul(mvp, float4(i.vertexPosition, 1.0)); return o; }\n";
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

void r_batch_init(void) {
    memset(&B, 0, sizeof B);
    B.dirty = true;
    B.builtin = Render_LoadShader(VS, FS);
}

void r_batch_shutdown(void) {
    free(B.verts); free(B.cmds); free(B.mats);
    memset(&B, 0, sizeof B);                     // sg_shutdown frees the GPU objects
}

bool r_batch_pending(void) { return B.vcount > 0; }
void r_batch_dirty(void) { B.dirty = true; }
void r_batch_frame_end(void) { B.used = 0; }
uint32_t Render_FlushCount(void) { return B.flushes; }

void Render_SetBatchShader(RenderShader s) {
    uint32_t want = r_shader(s.id) && s.id != B.builtin.id ? s.id : 0;
    if (want != B.shader) { B.shader = want; B.dirty = true; }
}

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

static bool same_state(const RenderState *a, const RenderState *b) {
    return a->depth_test == b->depth_test && a->depth_write == b->depth_write && a->depth_beyond == b->depth_beyond && a->cull == b->cull && a->blend == b->blend &&
           a->scissor == b->scissor && (!a->scissor || (a->sx == b->sx && a->sy == b->sy && a->sw == b->sw && a->sh == b->sh));
}

static bool open_cmd(bool lines, uint32_t image) {
    B.dirty = false;
    Mats m = { Render_View(), Render_Projection() };
    if (B.mcount == 0 || memcmp(&B.mats[B.mcount - 1], &m, sizeof m) != 0) {
        Mats *ms = grow(B.mats, &B.mcap, B.mcount + 1, sizeof *ms);
        if (!ms) return false;
        B.mats = ms;
        B.mats[B.mcount++] = m;
    }
    Cmd c = { .first = B.vcount, .mats = B.mcount - 1, .image = image, .shader = B.shader, .lines = lines, .st = *r_state() };
    if (B.ccount > 0) {
        const Cmd *p = &B.cmds[B.ccount - 1];
        if (p->mats == c.mats && p->image == c.image && p->shader == c.shader && p->lines == c.lines && same_state(&p->st, &c.st)) return true;
    }
    Cmd *cs = grow(B.cmds, &B.ccap, B.ccount + 1, sizeof *cs);
    if (!cs) return false;
    B.cmds = cs;
    B.cmds[B.ccount++] = c;
    return true;
}

void Render_Vertices(RenderPrim prim, RenderImage image, const RenderVertex *v, int n) {
    if (!v || n <= 0) return;
    bool lines = prim == RENDER_LINES;
    uint32_t img = image.id ? image.id : r_white();
    if (B.dirty || B.ccount == 0) { if (!open_cmd(lines, img)) return; }
    else {
        const Cmd *last = &B.cmds[B.ccount - 1];
        if ((last->lines != lines || last->image != img) && !open_cmd(lines, img)) return;
    }
    RenderVertex *vs = grow(B.verts, &B.vcap, B.vcount + n, sizeof *vs);
    if (!vs) return;
    B.verts = vs;
    memcpy(B.verts + B.vcount, v, (size_t)n * sizeof *v);
    // Far from the origin, vertices are kept relative to the camera (the view loses its translation at the draw)
    double eye[3];
    if (r_view_eye(Render_View(), eye))
        for (int i = 0; i < n; i++) {
            RenderVertex *q = &B.verts[B.vcount + i];
            q->x = (float)((double)q->x - eye[0]); q->y = (float)((double)q->y - eye[1]); q->z = (float)((double)q->z - eye[2]);
        }
    B.vcount += n;
    B.cmds[B.ccount - 1].count += n;
}

// --- Drawing ---

static sg_buffer next_buffer(void) {
    if (B.used == B.nbufs) {
        if (B.nbufs == (int)(sizeof B.bufs / sizeof B.bufs[0])) return (sg_buffer){ 0 };
        B.bufs[B.nbufs++] = sg_make_buffer(&(sg_buffer_desc){
            .usage = { .vertex_buffer = true, .write_transient = true },
            .size = BUFFER_VERTS * sizeof(RenderVertex),
            .label = "eb_render batch",
        });
    }
    return B.bufs[B.used++];
}

// The command's textures (its image where the shader's main texture is), the one-value
// buffers for attributes the batch lacks, and the standard uniforms
static void bind_and_set(RShader *s, const Cmd *c, sg_bindings *bind) {
    int main = s->role[RENDER_ROLE_TEXTURE] >= RENDER_IMAGE_LOC ? s->role[RENDER_ROLE_TEXTURE] - RENDER_IMAGE_LOC : 0;
    for (int k = 0; k < s->ni; k++) {
        uint32_t id = k == main ? c->image : s->image_val[k] ? s->image_val[k] : r_white();
        RImage *x = r_image(r_shader_image(s, k, id));
        bind->views[k] = x->view;
        bind->samplers[s->image_smp[k]] = x->sampler;
    }
    for (int i = 0; i < s->na; i++) {
        int a = s->attr[i];
        if (a != RENDER_ATTR_POSITION && a != RENDER_ATTR_TEXCOORD && a != RENDER_ATTR_COLOR) bind->vertex_buffers[i + 1] = r_default_attr(a);
    }
    static const float white[4] = { 1, 1, 1, 1 };
    r_shader_put(s, s->role[RENDER_ROLE_DIFFUSE], white, 16);
}

void r_batch_flush(void) {
    if (B.vcount == 0) { B.ccount = B.mcount = 0; return; }
    r_pass_ensure();
    RTarget t = r_target();
    sg_buffer buf = { 0 };
    int chunk_start = 0, chunk_end = 0;
    bool scissor_on = false;
    for (int i = 0; i < B.ccount; i++) {
        const Cmd *c = &B.cmds[i];
        if (c->count == 0) continue;
        int prim = c->lines ? 2 : 3;
        RShader *s = r_shader(c->shader);
        if (!s) s = r_shader(B.builtin.id);
        if (!s) break;
        sg_apply_pipeline(r_pipeline(s, &c->st, t, true, c->lines, 0, false, 0));
        if (c->st.scissor) sg_apply_scissor_rect(c->st.sx, c->st.sy, c->st.sw, c->st.sh, !t.flipped);   // flipped: as GL would
        else if (scissor_on) sg_apply_scissor_rect(0, 0, t.width, t.height, true);
        scissor_on = c->st.scissor;
        sg_bindings bind = { 0 };
        bind_and_set(s, c, &bind);
        const Mats *m = &B.mats[c->mats];
        bool uniforms_set = false;
        for (int done = 0; done < c->count;) {
            int pos = c->first + done;
            if (!buf.id || chunk_end - pos < prim) {         // upload the next stretch of vertices
                buf = next_buffer();
                if (!buf.id) { R_LOG(RENDER_LOG_WARNING, "RENDER: too many vertices this frame"); goto out; }
                chunk_start = pos;
                chunk_end = pos + (B.vcount - pos < BUFFER_VERTS ? B.vcount - pos : BUFFER_VERTS);
                sg_write_buffer_transient(&(sg_write_buffer_desc){
                    .src.data = { B.verts + chunk_start, (size_t)(chunk_end - chunk_start) * sizeof(RenderVertex) },
                    .dst.buffer = buf });
            }
            int n = c->count - done;
            if (n > chunk_end - pos) n = (chunk_end - pos) / prim * prim;
            bind.vertex_buffers[0] = buf;
            sg_apply_bindings(&bind);
            if (!uniforms_set) {
                double eye[3];
                Matrix view = r_view_eye(m->view, eye) ? r_view_without_eye(m->view) : m->view;   // vertices were made relative to the eye
                r_apply_uniforms(s, MatrixIdentity(), view, m->projection, t);
                uniforms_set = true;
            }
            sg_draw(pos - chunk_start, n, 1);
            done += n;
        }
    }
    if (scissor_on) sg_apply_scissor_rect(0, 0, t.width, t.height, true);
out:
    B.vcount = B.ccount = B.mcount = 0;
    B.dirty = true;
    B.flushes++;
}
