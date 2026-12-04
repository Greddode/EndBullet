// Blend modes: sokol bakes blending into pipelines, so each distinct blend state gets a small
// id (RenderState.blend) that pipeline keys include. Id 0 is alpha blending.
#include "render_internal.h"

#define MAX_BLENDS 16

static struct { sg_blend_state states[MAX_BLENDS]; int count; } L;

static sg_blend_factor factor(int f) {
    static const sg_blend_factor F[] = {
        SG_BLENDFACTOR_ZERO, SG_BLENDFACTOR_ONE, SG_BLENDFACTOR_SRC_COLOR, SG_BLENDFACTOR_ONE_MINUS_SRC_COLOR,
        SG_BLENDFACTOR_SRC_ALPHA, SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SG_BLENDFACTOR_DST_ALPHA,
        SG_BLENDFACTOR_ONE_MINUS_DST_ALPHA, SG_BLENDFACTOR_DST_COLOR, SG_BLENDFACTOR_ONE_MINUS_DST_COLOR,
        SG_BLENDFACTOR_SRC_ALPHA_SATURATED, SG_BLENDFACTOR_BLEND_COLOR, SG_BLENDFACTOR_ONE_MINUS_BLEND_COLOR,
        SG_BLENDFACTOR_BLEND_ALPHA, SG_BLENDFACTOR_ONE_MINUS_BLEND_ALPHA,
    };
    return f >= 0 && f < (int)(sizeof F / sizeof F[0]) ? F[f] : SG_BLENDFACTOR_ONE;
}

static sg_blend_op op(int o) {
    static const sg_blend_op O[] = { SG_BLENDOP_ADD, SG_BLENDOP_SUBTRACT, SG_BLENDOP_REVERSE_SUBTRACT, SG_BLENDOP_MIN, SG_BLENDOP_MAX };
    return o >= 0 && o < (int)(sizeof O / sizeof O[0]) ? O[o] : SG_BLENDOP_ADD;
}

static bool same(const sg_blend_state *a, const sg_blend_state *b) {
    return a->enabled == b->enabled && a->src_factor_rgb == b->src_factor_rgb && a->dst_factor_rgb == b->dst_factor_rgb &&
           a->op_rgb == b->op_rgb && a->src_factor_alpha == b->src_factor_alpha && a->dst_factor_alpha == b->dst_factor_alpha &&
           a->op_alpha == b->op_alpha;
}

uint8_t Render_Blend(RenderBlend b) {
    sg_blend_state s = { 0 };
    if (b.enabled)
        s = (sg_blend_state){ .enabled = true,
            .src_factor_rgb = factor(b.src_rgb), .dst_factor_rgb = factor(b.dst_rgb), .op_rgb = op(b.op_rgb),
            .src_factor_alpha = factor(b.src_alpha), .dst_factor_alpha = factor(b.dst_alpha), .op_alpha = op(b.op_alpha) };
    for (int i = 0; i < L.count; i++) if (same(&L.states[i], &s)) return (uint8_t)i;
    if (L.count == MAX_BLENDS) { R_LOG(RENDER_LOG_WARNING, "RENDER: Too many blend states, using the last"); return (uint8_t)(L.count - 1); }
    L.states[L.count] = s;
    return (uint8_t)L.count++;
}

sg_blend_state r_blend(int id) { return id >= 0 && id < L.count ? L.states[id] : L.states[0]; }

void r_blends_init(void) {
    L.count = 0;
    Render_Blend((RenderBlend){ true, RENDER_SRC_ALPHA, RENDER_ONE_MINUS_SRC_ALPHA, RENDER_ADD,
                                RENDER_SRC_ALPHA, RENDER_ONE_MINUS_SRC_ALPHA, RENDER_ADD });
}
