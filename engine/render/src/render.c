// eb_render's lifetime, frame, targets and passes, matrices and state (render.h).
// A pass begins lazily, when something is first drawn into it; Render_Clear before that
// becomes the pass's clear colour, and a clear after drawing ends the pass so the next one
// starts cleared. Changing the target ends its pass; going back to the screen begins a new
// one that keeps what was drawn.
#include "render_internal.h"
#include "raymath.h"
#include "sokol_app.h"
#include "sokol_glue.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static struct {
    RenderDesc desc;
    bool ready;
    uint32_t target;                 // 0: the screen
    bool in_pass, clear_next, clear_depth_next;        // clear_next: the next pass clears (else it keeps the contents)
    sg_color clear;
    Matrix view, projection;
    uint32_t shift_target;              // Render_SetShift
    float shift_x, shift_y;
    RenderState state;
} R;

void Render_Log(int level, const char *fmt, ...) {
    char text[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    if (R.desc.log) R.desc.log(level, text);
    else fprintf(stderr, "%s: %s\n", level == RENDER_LOG_ERROR ? "ERROR" : level == RENDER_LOG_WARNING ? "WARNING" : "INFO", text);
}

static void sokol_log(const char *tag, uint32_t level, uint32_t item, const char *message,
                      uint32_t line, const char *file, void *user) {
    (void)user;
    // a shader that does not use one of the values it declares: nothing is wrong, and there are dozens per shader
    if (item == SG_LOGITEM_GL_UNIFORMBLOCK_NAME_NOT_FOUND_IN_SHADER || item == SG_LOGITEM_GL_IMAGE_SAMPLER_NAME_NOT_FOUND_IN_SHADER) return;
    int type = level <= 1 ? RENDER_LOG_ERROR : level == 2 ? RENDER_LOG_WARNING : RENDER_LOG_INFO;
    if (message) Render_Log(type, "%s: %s", tag ? tag : "sokol", message);
    else Render_Log(type, "%s: error %u (%s:%u)", tag ? tag : "sokol", item, file ? file : "?", line);
}

bool Render_Init(const RenderDesc *desc) {
    if (R.ready) return true;
    memset(&R, 0, sizeof R);
    if (desc) R.desc = *desc;
    sg_setup(&(sg_desc){
        .environment = sglue_environment(),
        .logger.func = sokol_log,
        // Room for whole game worlds: a mesh has up to 7 buffers, an image an image, a view
        // and a sampler (sokol's defaults suit small demos)
        .buffer_pool_size = 65000,
        .image_pool_size = 8192,
        .view_pool_size = 16384,
        .sampler_pool_size = 8192,
        .shader_pool_size = 256,
        .pipeline_pool_size = 2048,
    });
    if (!sg_isvalid()) return false;
    R.view = R.projection = MatrixIdentity();
    R.state = (RenderState){ .depth_write = true, .cull = RENDER_CULL_BACK };
    r_blends_init();
    r_images_init();
    r_buffers_init();
    r_batch_init();
    R.ready = true;
    return true;
}

void Render_Shutdown(void) {
    if (!R.ready) return;
    r_batch_shutdown();
    r_shaders_shutdown();
    r_buffers_shutdown();
    r_images_shutdown();
    sg_shutdown();
    R.ready = false;
}

// --- Targets ---

RTarget r_target(void) {
    RImage *t = R.target ? r_image(R.target) : NULL;
#if defined(SOKOL_D3D11)
    if (t) return (RTarget){ t->width, t->height, 1, t->format, SG_PIXELFORMAT_DEPTH, true };
#else
    if (t) return (RTarget){ t->width, t->height, 1, t->format, SG_PIXELFORMAT_DEPTH, false };
#endif
    sg_environment env = sglue_environment();
    return (RTarget){ sapp_width(), sapp_height(), env.defaults.sample_count,
                      env.defaults.color_format, env.defaults.depth_format, false };
}

// Matrices are made for OpenGL's clip space. D3D11 wants depth 0..1 instead of -1..1; and a
// target there is drawn upside down, so its rows lie as GL leaves them and code that draws
// one flipped (as raylib's examples do) shows it the right way up on both.
Matrix r_clip(Matrix m, RTarget t) {
    if (R.shift_target && R.shift_target == R.target) {
        Matrix by = MatrixIdentity();           // clip x += shift * w
        by.m12 = R.shift_x;
        by.m13 = R.shift_y;
        m = MatrixMultiply(m, by);
    }
#if defined(SOKOL_D3D11)
    Matrix fix = MatrixIdentity();
    fix.m10 = 0.5f;                             // z' = (z + w) / 2
    fix.m14 = 0.5f;
    if (t.flipped) fix.m5 = -1.0f;
    return MatrixMultiply(m, fix);
#else
    (void)t;
    return m;
#endif
}

void r_pass_ensure(void) {
    if (R.in_pass) return;
    sg_load_action load = R.clear_next ? SG_LOADACTION_CLEAR : SG_LOADACTION_LOAD;
    sg_load_action depth_load = (R.clear_next || R.clear_depth_next) ? SG_LOADACTION_CLEAR : SG_LOADACTION_LOAD;
    sg_pass_action action = {
        .colors[0] = { .load_action = load, .clear_value = R.clear },
        .depth = { .load_action = depth_load, .clear_value = 1.0f },
        .stencil = { .load_action = load },
    };
    RImage *t = R.target ? r_image(R.target) : NULL;
    if (t) sg_begin_pass(&(sg_pass){ .action = action, .attachments = { .colors[0] = t->color_att, .depth_stencil = t->depth_att } });
    else sg_begin_pass(&(sg_pass){ .action = action, .swapchain = sglue_swapchain() });
    R.in_pass = true;
    R.clear_next = false;
    R.clear_depth_next = false;
}

// Draws what is batched (and a clear still to do) and ends the pass
static void end_pass(void) {
    if (R.clear_next || R.clear_depth_next) r_pass_ensure();
    r_batch_flush();
    if (R.in_pass) sg_end_pass();
    R.in_pass = false;
}

static void pixel_matrices(void) {
    RTarget t = r_target();
    R.projection = MatrixOrtho(0, t.width, t.height, 0, 0.0, 1.0);
    R.view = MatrixIdentity();
    r_batch_dirty();
}

void Render_BeginFrame(void) {
    R.target = 0;
    R.clear_next = true;
    R.clear = (sg_color){ 0, 0, 0, 1 };
    pixel_matrices();
}

void Render_EndFrame(void) {
    if (R.target) Render_SetTarget((RenderImage){ 0 });
    r_batch_flush();
    r_pass_ensure();                 // the screen gets a pass even when nothing was drawn
    sg_end_pass();
    R.in_pass = false;
    sg_commit();
    r_batch_frame_end();
    r_buffers_frame_end();
}

void Render_SetTarget(RenderImage target) {
    end_pass();
    RImage *t = target.id ? r_image(target.id) : NULL;
    if (target.id && (!t || !t->target)) { R_LOG(RENDER_LOG_WARNING, "RENDER: [ID %u] Not a render target", target.id); return; }
    R.target = target.id;
    R.clear_next = false;
    R.clear_depth_next = false;
    pixel_matrices();
}

RenderImage Render_Target(void) { return (RenderImage){ R.target }; }

void Render_TargetSize(int *width, int *height) {
    RTarget t = r_target();
    if (width) *width = t.width;
    if (height) *height = t.height;
}

void Render_Clear(Color c) {
    if (r_batch_pending() || R.in_pass) end_pass();     // what came before stays under the clear
    R.clear_next = true;
    R.clear = (sg_color){ c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f };
}

void Render_ClearDepth(void) {
    if (r_batch_pending() || R.in_pass) end_pass();     // what came before stays, colours and all
    R.clear_depth_next = true;
}

void Render_Flush(void) { r_batch_flush(); }

void Render_BeginNative(void) {
    r_batch_flush();
    r_pass_ensure();
}

// --- Matrices and state ---

void   Render_SetView(Matrix m) { R.view = m; r_batch_dirty(); }
void   Render_SetProjection(Matrix m) { R.projection = m; r_batch_dirty(); }
void   Render_SetShift(RenderImage target, float x, float y) {
    r_batch_dirty();
    R.shift_target = target.id;
    R.shift_x = x;
    R.shift_y = y;
}
Matrix Render_View(void) { return R.view; }
Matrix Render_Projection(void) { return R.projection; }

RenderState Render_GetState(void) { return R.state; }
const RenderState *r_state(void) { return &R.state; }

void Render_SetState(RenderState s) {
    if (!s.scissor) s.sx = s.sy = s.sw = s.sh = 0;
    const RenderState *o = &R.state;
    if (s.depth_test == o->depth_test && s.depth_write == o->depth_write && s.wire == o->wire && s.depth_beyond == o->depth_beyond && s.scissor == o->scissor &&
        s.cull == o->cull && s.blend == o->blend && s.sx == o->sx && s.sy == o->sy && s.sw == o->sw && s.sh == o->sh) return;
    R.state = s;
    r_batch_dirty();
}
