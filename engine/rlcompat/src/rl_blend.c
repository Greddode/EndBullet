// Blend modes (BeginBlendMode, rlSetBlendMode, rlSetBlendFactors...): sokol bakes blending
// into pipelines, so each distinct blend state gets a small id that the batch's and the
// meshes' pipeline keys include. GL factor and equation values map to sokol's.
#include "rl_gfx.h"
#include "rlgl.h"
#include <string.h>

#define MAX_BLENDS 16

static struct {
    int mode;
    bool off;                                   // rlDisableColorBlend
    int src, dst, eq;                           // rlSetBlendFactors (GL values)
    int src_rgb, dst_rgb, src_a, dst_a, eq_rgb, eq_a;   // rlSetBlendFactorsSeparate
    sg_blend_state states[MAX_BLENDS];
    int count, current;
} L = { .src = RL_SRC_ALPHA, .dst = RL_ONE_MINUS_SRC_ALPHA, .eq = RL_FUNC_ADD,
        .src_rgb = RL_SRC_ALPHA, .dst_rgb = RL_ONE_MINUS_SRC_ALPHA, .src_a = RL_ONE, .dst_a = RL_ONE_MINUS_SRC_ALPHA,
        .eq_rgb = RL_FUNC_ADD, .eq_a = RL_FUNC_ADD, .current = -1 };

static sg_blend_factor factor(int gl) {
    switch (gl) {
    case RL_ZERO: return SG_BLENDFACTOR_ZERO;
    case RL_ONE: return SG_BLENDFACTOR_ONE;
    case RL_SRC_COLOR: return SG_BLENDFACTOR_SRC_COLOR;
    case RL_ONE_MINUS_SRC_COLOR: return SG_BLENDFACTOR_ONE_MINUS_SRC_COLOR;
    case RL_SRC_ALPHA: return SG_BLENDFACTOR_SRC_ALPHA;
    case RL_ONE_MINUS_SRC_ALPHA: return SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    case RL_DST_ALPHA: return SG_BLENDFACTOR_DST_ALPHA;
    case RL_ONE_MINUS_DST_ALPHA: return SG_BLENDFACTOR_ONE_MINUS_DST_ALPHA;
    case RL_DST_COLOR: return SG_BLENDFACTOR_DST_COLOR;
    case RL_ONE_MINUS_DST_COLOR: return SG_BLENDFACTOR_ONE_MINUS_DST_COLOR;
    case RL_SRC_ALPHA_SATURATE: return SG_BLENDFACTOR_SRC_ALPHA_SATURATED;
    case RL_CONSTANT_COLOR: return SG_BLENDFACTOR_BLEND_COLOR;
    case RL_ONE_MINUS_CONSTANT_COLOR: return SG_BLENDFACTOR_ONE_MINUS_BLEND_COLOR;
    case RL_CONSTANT_ALPHA: return SG_BLENDFACTOR_BLEND_ALPHA;
    case RL_ONE_MINUS_CONSTANT_ALPHA: return SG_BLENDFACTOR_ONE_MINUS_BLEND_ALPHA;
    default: TRACELOG(LOG_WARNING, "RLCOMPAT: Unknown blend factor 0x%x", gl); return SG_BLENDFACTOR_ONE;
    }
}

static sg_blend_op op(int gl) {
    switch (gl) {
    case RL_FUNC_ADD: return SG_BLENDOP_ADD;
    case RL_FUNC_SUBTRACT: return SG_BLENDOP_SUBTRACT;
    case RL_FUNC_REVERSE_SUBTRACT: return SG_BLENDOP_REVERSE_SUBTRACT;
    case RL_MIN: return SG_BLENDOP_MIN;
    case RL_MAX: return SG_BLENDOP_MAX;
    default: TRACELOG(LOG_WARNING, "RLCOMPAT: Unknown blend equation 0x%x", gl); return SG_BLENDOP_ADD;
    }
}

static sg_blend_state make(int src, int dst, int eq, int src_a, int dst_a, int eq_a) {
    return (sg_blend_state){ .enabled = true,
        .src_factor_rgb = factor(src), .dst_factor_rgb = factor(dst), .op_rgb = op(eq),
        .src_factor_alpha = factor(src_a), .dst_factor_alpha = factor(dst_a), .op_alpha = op(eq_a) };
}

static sg_blend_state state(void) {
    if (L.off) return (sg_blend_state){ 0 };
    switch (L.mode) {
    case RL_BLEND_ADDITIVE: return make(RL_SRC_ALPHA, RL_ONE, RL_FUNC_ADD, RL_SRC_ALPHA, RL_ONE, RL_FUNC_ADD);
    case RL_BLEND_MULTIPLIED: return make(RL_DST_COLOR, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD, RL_DST_COLOR, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD);
    case RL_BLEND_ADD_COLORS: return make(RL_ONE, RL_ONE, RL_FUNC_ADD, RL_ONE, RL_ONE, RL_FUNC_ADD);
    case RL_BLEND_SUBTRACT_COLORS: return make(RL_ONE, RL_ONE, RL_FUNC_SUBTRACT, RL_ONE, RL_ONE, RL_FUNC_SUBTRACT);
    case RL_BLEND_ALPHA_PREMULTIPLY: return make(RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD, RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD);
    case RL_BLEND_CUSTOM: return make(L.src, L.dst, L.eq, L.src, L.dst, L.eq);
    case RL_BLEND_CUSTOM_SEPARATE: return make(L.src_rgb, L.dst_rgb, L.eq_rgb, L.src_a, L.dst_a, L.eq_a);
    default: return make(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD, RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD);
    }
}

// The current blend state's id (0 is raylib's default alpha blending)
int rlc_blend_id(void) {
    if (L.current >= 0) return L.current;
    sg_blend_state s = state();
    for (int i = 0; i < L.count; i++) if (memcmp(&L.states[i], &s, sizeof s) == 0) return L.current = i;
    if (L.count == MAX_BLENDS) { TRACELOG(LOG_WARNING, "RLCOMPAT: Too many blend states, using the last"); return L.current = L.count - 1; }
    L.states[L.count] = s;
    return L.current = L.count++;
}

sg_blend_state rlc_blend(int id) { return id >= 0 && id < L.count ? L.states[id] : state(); }

// A change draws what the batch holds first, as rlgl does
static void changed(void) { rlDrawRenderBatchActive(); L.current = -1; }

void rlSetBlendMode(int mode) {
    if (mode == L.mode && mode != RL_BLEND_CUSTOM && mode != RL_BLEND_CUSTOM_SEPARATE) return;
    changed();
    L.mode = mode;
}

void rlSetBlendFactors(int glSrcFactor, int glDstFactor, int glEquation) {
    changed();
    L.src = glSrcFactor; L.dst = glDstFactor; L.eq = glEquation;
}

void rlSetBlendFactorsSeparate(int glSrcRGB, int glDstRGB, int glSrcAlpha, int glDstAlpha, int glEqRGB, int glEqAlpha) {
    changed();
    L.src_rgb = glSrcRGB; L.dst_rgb = glDstRGB; L.src_a = glSrcAlpha; L.dst_a = glDstAlpha;
    L.eq_rgb = glEqRGB; L.eq_a = glEqAlpha;
}

void rlEnableColorBlend(void) { if (L.off) { changed(); L.off = false; } }
void rlDisableColorBlend(void) { if (!L.off) { changed(); L.off = true; } }

void BeginBlendMode(int mode) { rlSetBlendMode(mode); }
void EndBlendMode(void) { rlSetBlendMode(RL_BLEND_ALPHA); }
