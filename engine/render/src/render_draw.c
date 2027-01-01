// Drawing a mesh (Render_Draw), and the pipelines and standard uniforms the batch shares.
#include "render_internal.h"
#include "raymath.h"
#include <math.h>

// Pipelines live with their shader, keyed by everything they bake in
sg_pipeline r_pipeline(RShader *s, const RenderState *st, RTarget t, bool batch, bool lines, unsigned missing, bool indexed, unsigned per_instance) {
    uint64_t key = (uint64_t)batch | (uint64_t)lines << 1 | (uint64_t)(missing & 63) << 2 | (uint64_t)((missing >> 6) & 3) << 38 | (uint64_t)indexed << 8 |
                   (uint64_t)st->depth_test << 9 | (uint64_t)st->depth_write << 10 | (uint64_t)(st->cull & 3) << 11 |
                   (uint64_t)(st->blend & 15) << 13 | (uint64_t)(t.color & 127) << 17 | (uint64_t)(t.depth & 127) << 24 |
                   (uint64_t)(t.sample_count & 31) << 31 | (uint64_t)t.flipped << 36 | (uint64_t)(per_instance & 255) << 40 |
                   (uint64_t)st->depth_beyond << 48;
    for (int i = 0; i < s->npipes; i++) if (s->pipes[i].key == key) return s->pipes[i].pip;
    sg_pipeline_desc d = {
        .shader = s->shd,
        .primitive_type = lines ? SG_PRIMITIVETYPE_LINES : SG_PRIMITIVETYPE_TRIANGLES,
        .index_type = indexed ? SG_INDEXTYPE_UINT16 : SG_INDEXTYPE_NONE,
        .cull_mode = st->cull == RENDER_CULL_FRONT ? SG_CULLMODE_FRONT : st->cull == RENDER_CULL_BACK ? SG_CULLMODE_BACK : SG_CULLMODE_NONE,
        .face_winding = t.flipped ? SG_FACEWINDING_CW : SG_FACEWINDING_CCW,
        .depth = { .pixel_format = t.depth, .compare = !st->depth_test ? SG_COMPAREFUNC_ALWAYS : st->depth_beyond ? SG_COMPAREFUNC_GREATER : SG_COMPAREFUNC_LESS_EQUAL,
                   .write_enabled = st->depth_test && st->depth_write },
        .colors[0] = { .pixel_format = t.color, .blend = r_blend(st->blend) },
        .sample_count = t.sample_count,
        .label = "eb_render",
    };
    for (int i = 0; i < s->na; i++) {
        int a = s->attr[i];
        if (batch && (a == RENDER_ATTR_POSITION || a == RENDER_ATTR_TEXCOORD || a == RENDER_ATTR_COLOR)) {
            // the batch's interleaved vertices (RenderVertex)
            int offset = a == RENDER_ATTR_POSITION ? 0 : a == RENDER_ATTR_TEXCOORD ? 12 : 20;
            d.layout.attrs[i] = (sg_vertex_attr_state){ .buffer_index = 0, .offset = offset, .format = R_ATTR_FORMATS[a] };
            continue;
        }
        int slot = batch ? i + 1 : i;
        d.layout.attrs[i] = (sg_vertex_attr_state){ .buffer_index = slot, .format = R_ATTR_FORMATS[a] };
        if (batch || (missing & (1u << a)) || (per_instance & (1u << a))) d.layout.buffers[slot].step_func = SG_VERTEXSTEP_PER_INSTANCE;
        if (!batch && (missing & (1u << a))) d.layout.buffers[slot].step_rate = 0x7fffffff;      // a constant: it never moves on to the next instance's value
    }
    if (batch) d.layout.buffers[0].stride = (int)sizeof(RenderVertex);
    sg_pipeline p = sg_make_pipeline(&d);
    if (s->npipes < R_MAX_PIPES) s->pipes[s->npipes++] = (RPipe){ key, p };
    else { sg_destroy_pipeline(s->pipes[0].pip); s->pipes[0] = (RPipe){ key, p }; }
    return p;
}

static void put_matrix(RShader *s, RenderRole r, Matrix m) { r_shader_put(s, s->role[r], MatrixToFloatV(m).v, 64); }

#define RELATIVE_FROM 1024.0   // metres from the origin; nearer than this nothing is gained

bool r_view_eye(Matrix view, double eye[3]) {
    // The rows of the view's rotation must be unit length and at right angles
    const double r[3][3] = { { view.m0, view.m4, view.m8 }, { view.m1, view.m5, view.m9 }, { view.m2, view.m6, view.m10 } };
    for (int i = 0; i < 3; i++) {
        double len = r[i][0]*r[i][0] + r[i][1]*r[i][1] + r[i][2]*r[i][2];
        if (fabs(len - 1.0) > 1e-3) return false;
        for (int j = i + 1; j < 3; j++)
            if (fabs(r[i][0]*r[j][0] + r[i][1]*r[j][1] + r[i][2]*r[j][2]) > 1e-3) return false;
    }
    // view = R * (p - eye), so the translation is -R*eye and the eye is -R^T * translation
    double tx = view.m12, ty = view.m13, tz = view.m14;
    eye[0] = -(r[0][0]*tx + r[1][0]*ty + r[2][0]*tz);
    eye[1] = -(r[0][1]*tx + r[1][1]*ty + r[2][1]*tz);
    eye[2] = -(r[0][2]*tx + r[1][2]*ty + r[2][2]*tz);
    return fabs(eye[0]) >= RELATIVE_FROM || fabs(eye[1]) >= RELATIVE_FROM || fabs(eye[2]) >= RELATIVE_FROM;
}

Matrix r_view_without_eye(Matrix view) {
    view.m12 = view.m13 = view.m14 = 0.0f;
    return view;
}

bool r_camera_relative(Matrix model, Matrix view, Matrix *model_out, Matrix *view_out) {
    double eye[3];
    if (!r_view_eye(view, eye)) return false;
    *model_out = model;
    model_out->m12 = (float)((double)model.m12 - eye[0]);
    model_out->m13 = (float)((double)model.m13 - eye[1]);
    model_out->m14 = (float)((double)model.m14 - eye[2]);
    *view_out = r_view_without_eye(view);
    return true;
}

void r_apply_uniforms(RShader *s, Matrix model, Matrix view, Matrix projection, RTarget t) {
    Matrix rel_model, rel_view;
    Matrix mvp = r_camera_relative(model, view, &rel_model, &rel_view)
        ? MatrixMultiply(MatrixMultiply(rel_model, rel_view), projection)
        : MatrixMultiply(MatrixMultiply(model, view), projection);
    put_matrix(s, RENDER_ROLE_MVP, r_clip(mvp, t));
    put_matrix(s, RENDER_ROLE_PROJECTION, r_clip(projection, t));
    put_matrix(s, RENDER_ROLE_VIEW, view);
    put_matrix(s, RENDER_ROLE_MODEL, model);
    if (s->role[RENDER_ROLE_NORMAL] >= 0) put_matrix(s, RENDER_ROLE_NORMAL, MatrixTranspose(MatrixInvert(model)));
    for (int b = 0; b < s->nblocks; b++) sg_apply_uniforms(b, &(sg_range){ s->blob + s->block_off[b], (size_t)s->block_size[b] });
}

static int phase_now;
static RenderPhaseStats phase_stats[8];
void             Render_SetPhase(int phase) { phase_now = phase >= 0 && phase < 8 ? phase : 0; }
RenderPhaseStats Render_PhaseStats(int phase) { return phase >= 0 && phase < 8 ? phase_stats[phase] : (RenderPhaseStats){ 0 }; }
void             Render_ResetPhaseStats(void) { for (int i = 0; i < 8; i++) phase_stats[i] = (RenderPhaseStats){ 0 }; }

void Render_Draw(const RenderDraw *d) {
    RShader *s = d ? r_shader(d->shader.id) : NULL;
    RBuf *pos = d ? r_buffer(d->attrs[RENDER_ATTR_POSITION].id) : NULL;
    if (!s || !pos || d->count <= 0) return;
    phase_stats[phase_now].draws++;
    phase_stats[phase_now].triangles += (long)(d->count / 3) * (d->instances > 1 ? d->instances : 1);
    r_batch_flush();                            // what was drawn before stays before
    r_pass_ensure();
    RTarget t = r_target();

    sg_bindings bind = { 0 };
    unsigned missing = 0, inst = 0;
    for (int i = 0; i < s->na; i++) {
        // sokol draws instances only when the pipeline has a per-instance attribute, so a shader that is drawn
        // many times declares vertexTangent (unused) and it is always the constant one then
        // (unless the game gave that attribute per-instance values of its own: instance_attrs)
        bool own = (d->instance_attrs >> s->attr[i]) & 1;
        RBuf *b = d->instances > 1 && s->attr[i] == RENDER_ATTR_TANGENT && !own ? NULL : r_buffer(d->attrs[s->attr[i]].id);
        if (b) { bind.vertex_buffers[i] = r_bindable(b); if (own && d->instances > 1) inst |= 1u << s->attr[i]; }
        else { bind.vertex_buffers[i] = r_default_attr(s->attr[i]); missing |= 1u << s->attr[i]; }
    }
    RBuf *ib = r_buffer(d->indices.id);
    if (ib) bind.index_buffer = ib->buf;
    for (int k = 0; k < s->ni; k++) {
        uint32_t want = d->images[k].id ? d->images[k].id : s->image_val[k] ? s->image_val[k] : r_white();
        RImage *img = r_image(r_shader_image(s, k, want));
        bind.views[k] = img->view;
        bind.samplers[s->image_smp[k]] = img->sampler;
    }
    if (d->diffuse) r_shader_put(s, s->role[RENDER_ROLE_DIFFUSE], d->diffuse, 16);
    if (d->specular) r_shader_put(s, s->role[RENDER_ROLE_SPECULAR], d->specular, 16);

    const RenderState *st = r_state();
    sg_apply_pipeline(r_pipeline(s, st, t, false, false, missing, ib != NULL, inst));
    if (st->scissor) sg_apply_scissor_rect(st->sx, st->sy, st->sw, st->sh, !t.flipped);
    sg_apply_bindings(&bind);
    r_apply_uniforms(s, d->model, Render_View(), Render_Projection(), t);
    if (st->wire) r_wire(true);
    sg_draw(0, d->count, d->instances > 1 ? d->instances : 1);
    if (st->wire) r_wire(false);
    if (st->scissor) sg_apply_scissor_rect(0, 0, t.width, t.height, true);
}
