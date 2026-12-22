// Drawing a mesh (Render_Draw), and the pipelines and standard uniforms the batch shares.
#include "render_internal.h"
#include "raymath.h"

// Pipelines live with their shader, keyed by everything they bake in
sg_pipeline r_pipeline(RShader *s, const RenderState *st, RTarget t, bool batch, bool lines, unsigned missing, bool indexed) {
    uint64_t key = (uint64_t)batch | (uint64_t)lines << 1 | (uint64_t)(missing & 63) << 2 | (uint64_t)indexed << 8 |
                   (uint64_t)st->depth_test << 9 | (uint64_t)st->depth_write << 10 | (uint64_t)(st->cull & 3) << 11 |
                   (uint64_t)(st->blend & 15) << 13 | (uint64_t)(t.color & 127) << 17 | (uint64_t)(t.depth & 127) << 24 |
                   (uint64_t)(t.sample_count & 31) << 31 | (uint64_t)t.flipped << 36;
    for (int i = 0; i < s->npipes; i++) if (s->pipes[i].key == key) return s->pipes[i].pip;
    sg_pipeline_desc d = {
        .shader = s->shd,
        .primitive_type = lines ? SG_PRIMITIVETYPE_LINES : SG_PRIMITIVETYPE_TRIANGLES,
        .index_type = indexed ? SG_INDEXTYPE_UINT16 : SG_INDEXTYPE_NONE,
        .cull_mode = st->cull == RENDER_CULL_FRONT ? SG_CULLMODE_FRONT : st->cull == RENDER_CULL_BACK ? SG_CULLMODE_BACK : SG_CULLMODE_NONE,
        .face_winding = t.flipped ? SG_FACEWINDING_CW : SG_FACEWINDING_CCW,
        .depth = { .pixel_format = t.depth, .compare = st->depth_test ? SG_COMPAREFUNC_LESS_EQUAL : SG_COMPAREFUNC_ALWAYS,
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
        if (batch || (missing & (1u << a))) d.layout.buffers[slot].step_func = SG_VERTEXSTEP_PER_INSTANCE;
    }
    if (batch) d.layout.buffers[0].stride = (int)sizeof(RenderVertex);
    sg_pipeline p = sg_make_pipeline(&d);
    if (s->npipes < R_MAX_PIPES) s->pipes[s->npipes++] = (RPipe){ key, p };
    else { sg_destroy_pipeline(s->pipes[0].pip); s->pipes[0] = (RPipe){ key, p }; }
    return p;
}

static void put_matrix(RShader *s, RenderRole r, Matrix m) { r_shader_put(s, s->role[r], MatrixToFloatV(m).v, 64); }

void r_apply_uniforms(RShader *s, Matrix model, Matrix view, Matrix projection, RTarget t) {
    Matrix mvp = MatrixMultiply(MatrixMultiply(model, view), projection);
    put_matrix(s, RENDER_ROLE_MVP, r_clip(mvp, t));
    put_matrix(s, RENDER_ROLE_PROJECTION, r_clip(projection, t));
    put_matrix(s, RENDER_ROLE_VIEW, view);
    put_matrix(s, RENDER_ROLE_MODEL, model);
    if (s->role[RENDER_ROLE_NORMAL] >= 0) put_matrix(s, RENDER_ROLE_NORMAL, MatrixTranspose(MatrixInvert(model)));
    for (int b = 0; b < s->nblocks; b++) sg_apply_uniforms(b, &(sg_range){ s->blob + s->block_off[b], (size_t)s->block_size[b] });
}

void Render_Draw(const RenderDraw *d) {
    RShader *s = d ? r_shader(d->shader.id) : NULL;
    RBuf *pos = d ? r_buffer(d->attrs[RENDER_ATTR_POSITION].id) : NULL;
    if (!s || !pos || d->count <= 0) return;
    r_batch_flush();                            // what was drawn before stays before
    r_pass_ensure();
    RTarget t = r_target();

    sg_bindings bind = { 0 };
    unsigned missing = 0;
    for (int i = 0; i < s->na; i++) {
        RBuf *b = r_buffer(d->attrs[s->attr[i]].id);
        if (b) bind.vertex_buffers[i] = r_bindable(b);
        else { bind.vertex_buffers[i] = r_default_attr(s->attr[i]); missing |= 1u << s->attr[i]; }
    }
    RBuf *ib = r_buffer(d->indices.id);
    if (ib) bind.index_buffer = ib->buf;
    for (int k = 0; k < s->ni; k++) {
        uint32_t want = d->images[k].id ? d->images[k].id : s->image_val[k] ? s->image_val[k] : r_white();
        RImage *img = r_image(r_shader_image(s, k, want));
        bind.views[k] = img->view;
        bind.samplers[k] = img->sampler;
    }
    if (d->diffuse) r_shader_put(s, s->role[RENDER_ROLE_DIFFUSE], d->diffuse, 16);
    if (d->specular) r_shader_put(s, s->role[RENDER_ROLE_SPECULAR], d->specular, 16);

    const RenderState *st = r_state();
    sg_apply_pipeline(r_pipeline(s, st, t, false, false, missing, ib != NULL));
    if (st->scissor) sg_apply_scissor_rect(st->sx, st->sy, st->sw, st->sh, !t.flipped);
    sg_apply_bindings(&bind);
    r_apply_uniforms(s, d->model, Render_View(), Render_Projection(), t);
    if (st->wire) r_wire(true);
    sg_draw(0, d->count, d->instances > 1 ? d->instances : 1);
    if (st->wire) r_wire(false);
    if (st->scissor) sg_apply_scissor_rect(0, 0, t.width, t.height, true);
}
