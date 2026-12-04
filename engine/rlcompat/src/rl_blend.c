// Blend modes (BeginBlendMode, rlSetBlendMode, rlSetBlendFactors...) as eb_render blend
// states: GL factor and equation values map to eb_render's, and each change sets the current
// RenderState's blend.
#include "rl_gfx.h"
#include "rlgl.h"

static struct {
    int mode;
    bool off;                                   // rlDisableColorBlend
    int src, dst, eq;                           // rlSetBlendFactors (GL values)
    int src_rgb, dst_rgb, src_a, dst_a, eq_rgb, eq_a;   // rlSetBlendFactorsSeparate
} L = { .src = RL_SRC_ALPHA, .dst = RL_ONE_MINUS_SRC_ALPHA, .eq = RL_FUNC_ADD,
        .src_rgb = RL_SRC_ALPHA, .dst_rgb = RL_ONE_MINUS_SRC_ALPHA, .src_a = RL_ONE, .dst_a = RL_ONE_MINUS_SRC_ALPHA,
        .eq_rgb = RL_FUNC_ADD, .eq_a = RL_FUNC_ADD };

static uint8_t factor(int gl) {
    switch (gl) {
    case RL_ZERO: return RENDER_ZERO;
    case RL_ONE: return RENDER_ONE;
    case RL_SRC_COLOR: return RENDER_SRC_COLOR;
    case RL_ONE_MINUS_SRC_COLOR: return RENDER_ONE_MINUS_SRC_COLOR;
    case RL_SRC_ALPHA: return RENDER_SRC_ALPHA;
    case RL_ONE_MINUS_SRC_ALPHA: return RENDER_ONE_MINUS_SRC_ALPHA;
    case RL_DST_ALPHA: return RENDER_DST_ALPHA;
    case RL_ONE_MINUS_DST_ALPHA: return RENDER_ONE_MINUS_DST_ALPHA;
    case RL_DST_COLOR: return RENDER_DST_COLOR;
    case RL_ONE_MINUS_DST_COLOR: return RENDER_ONE_MINUS_DST_COLOR;
    case RL_SRC_ALPHA_SATURATE: return RENDER_SRC_ALPHA_SATURATE;
    case RL_CONSTANT_COLOR: return RENDER_CONSTANT_COLOR;
    case RL_ONE_MINUS_CONSTANT_COLOR: return RENDER_ONE_MINUS_CONSTANT_COLOR;
    case RL_CONSTANT_ALPHA: return RENDER_CONSTANT_ALPHA;
    case RL_ONE_MINUS_CONSTANT_ALPHA: return RENDER_ONE_MINUS_CONSTANT_ALPHA;
    default: TRACELOG(LOG_WARNING, "RLCOMPAT: Unknown blend factor 0x%x", gl); return RENDER_ONE;
    }
}

static uint8_t op(int gl) {
    switch (gl) {
    case RL_FUNC_ADD: return RENDER_ADD;
    case RL_FUNC_SUBTRACT: return RENDER_SUBTRACT;
    case RL_FUNC_REVERSE_SUBTRACT: return RENDER_REVERSE_SUBTRACT;
    case RL_MIN: return RENDER_MIN;
    case RL_MAX: return RENDER_MAX;
    default: TRACELOG(LOG_WARNING, "RLCOMPAT: Unknown blend equation 0x%x", gl); return RENDER_ADD;
    }
}

static RenderBlend make(int src, int dst, int eq, int src_a, int dst_a, int eq_a) {
    return (RenderBlend){ true, factor(src), factor(dst), op(eq), factor(src_a), factor(dst_a), op(eq_a) };
}

static RenderBlend state(void) {
    if (L.off) return (RenderBlend){ 0 };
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

// A change sets the current state's blend (the batch records it with each command)
static void changed(void) {
    RenderState s = Render_GetState();
    s.blend = Render_Blend(state());
    Render_SetState(s);
}

void rlSetBlendMode(int mode) {
    if (mode == L.mode && mode != RL_BLEND_CUSTOM && mode != RL_BLEND_CUSTOM_SEPARATE) return;
    L.mode = mode;
    changed();
}

void rlSetBlendFactors(int glSrcFactor, int glDstFactor, int glEquation) {
    L.src = glSrcFactor; L.dst = glDstFactor; L.eq = glEquation;
    changed();
}

void rlSetBlendFactorsSeparate(int glSrcRGB, int glDstRGB, int glSrcAlpha, int glDstAlpha, int glEqRGB, int glEqAlpha) {
    L.src_rgb = glSrcRGB; L.dst_rgb = glDstRGB; L.src_a = glSrcAlpha; L.dst_a = glDstAlpha;
    L.eq_rgb = glEqRGB; L.eq_a = glEqAlpha;
    changed();
}

void rlEnableColorBlend(void) { if (L.off) { L.off = false; changed(); } }
void rlDisableColorBlend(void) { if (!L.off) { L.off = true; changed(); } }

void BeginBlendMode(int mode) { rlSetBlendMode(mode); }
void EndBlendMode(void) { rlSetBlendMode(RL_BLEND_ALPHA); }
