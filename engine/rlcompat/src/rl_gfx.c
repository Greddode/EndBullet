// The frame and its render passes (raylib BeginDrawing / ClearBackground / EndDrawing,
// texture, 2D, 3D and scissor modes) on sokol_gfx. A pass begins lazily, when something is
// first drawn into it; ClearBackground before that becomes the pass's clear colour, and a
// clear after drawing ends the pass so the next one starts cleared. Leaving a render texture
// ends its pass; going back to the screen begins a new one that keeps what was drawn.
#include "rl_gfx.h"
#include "rlcompat.h"
#include "rlgl.h"
#include "raymath.h"
#include "sokol_glue.h"
#include "sokol_app.h"

static struct {
    unsigned target;                 // 0: the screen, or the render texture's id
    bool in_pass, committed;         // committed: this frame reached EndDrawing
    bool clear_next;                 // the next pass clears (else it keeps the contents)
    sg_color clear;
} gfx;

void rlc_gfx_init(void) {
    sg_setup(&(sg_desc){
        .environment = sglue_environment(),
        .logger.func = rlc_sokol_log,
        // Room for whole game worlds: a mesh has up to 7 buffers, a texture an image, a view
        // and a sampler (sokol's defaults suit small demos)
        .buffer_pool_size = 65000,
        .image_pool_size = 8192,
        .view_pool_size = 16384,
        .sampler_pool_size = 8192,
        .shader_pool_size = 256,
        .pipeline_pool_size = 2048,
    });
    rlc_textures_init();
    rlc_batch_init();
    rlc_mesh_init();
}

void rlc_gfx_shutdown(void) {
    UnloadFontDefault();
    rlc_mesh_shutdown();
    rlc_batch_shutdown();
    rlc_textures_shutdown();
    sg_shutdown();
}

static sg_color to_sg(Color c) { return (sg_color){ c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f }; }

RlcTarget rlc_pass_target(void) {
    RlcTexture *t = gfx.target ? rlc_texture(gfx.target) : NULL;
#if defined(SOKOL_D3D11)
    if (t) return (RlcTarget){ t->width, t->height, 1, t->format ? t->format : SG_PIXELFORMAT_RGBA8, SG_PIXELFORMAT_DEPTH, true };
#else
    if (t) return (RlcTarget){ t->width, t->height, 1, t->format ? t->format : SG_PIXELFORMAT_RGBA8, SG_PIXELFORMAT_DEPTH, false };
#endif
    sg_environment env = sglue_environment();
    return (RlcTarget){ sapp_width(), sapp_height(), env.defaults.sample_count,
                        env.defaults.color_format, env.defaults.depth_format, false };
}

// raylib's matrices make OpenGL's clip space. D3D11 wants depth 0..1 instead of -1..1; and a
// render texture there is drawn upside down, so its rows lie as GL leaves them and code that
// draws one flipped (as raylib's examples do) shows it the right way up.
Matrix rlc_clip(Matrix m, RlcTarget t) {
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

void rlc_pass_ensure(void) {
    if (gfx.in_pass) return;
    sg_load_action load = gfx.clear_next ? SG_LOADACTION_CLEAR : SG_LOADACTION_LOAD;
    sg_pass_action action = {
        .colors[0] = { .load_action = load, .clear_value = gfx.clear },
        .depth = { .load_action = load, .clear_value = 1.0f },
        .stencil = { .load_action = load },
    };
    RlcTexture *t = gfx.target ? rlc_texture(gfx.target) : NULL;
    if (t) sg_begin_pass(&(sg_pass){ .action = action, .attachments = { .colors[0] = t->color_att, .depth_stencil = t->depth_att } });
    else sg_begin_pass(&(sg_pass){ .action = action, .swapchain = sglue_swapchain() });
    gfx.in_pass = true;
    gfx.clear_next = false;
}

// Draws what is batched (and a clear still to do) and ends the pass
static void end_pass(void) {
    if (gfx.clear_next) rlc_pass_ensure();
    rlDrawRenderBatchActive();
    if (gfx.in_pass) sg_end_pass();
    gfx.in_pass = false;
}

static void screen_matrices(int w, int h) {
    rlMatrixMode(RL_PROJECTION);
    rlLoadIdentity();
    rlOrtho(0, w, h, 0, 0.0f, 1.0f);
    rlMatrixMode(RL_MODELVIEW);
    rlLoadIdentity();
}

void BeginDrawing(void) {
    gfx.target = 0;
    gfx.clear_next = true;
    gfx.clear = (sg_color){ 0, 0, 0, 1 };
    screen_matrices(sapp_width(), sapp_height());
}

void ClearBackground(Color color) {
    if (rlc_batch_pending() || gfx.in_pass) end_pass();     // what came before stays under the clear
    gfx.clear_next = true;
    gfx.clear = to_sg(color);
}

void EndDrawing(void) {
    if (gfx.target) EndTextureMode();
    rlDrawRenderBatchActive();
    rlc_pass_ensure();               // the screen gets a pass even when nothing was drawn
    sg_end_pass();
    gfx.in_pass = false;
    sg_commit();
    rlc_batch_frame_end();
    rlc_mesh_frame_end();
    gfx.committed = true;
}

void RLC_BeginScreenPass(void) {
    if (gfx.target) EndTextureMode();
    rlDrawRenderBatchActive();
    rlc_pass_ensure();
}

void rlc_gfx_end_frame(void) {
    if (!gfx.committed) EndDrawing();
    gfx.committed = false;
}

void BeginTextureMode(RenderTexture2D target) {
    end_pass();
    RlcTexture *t = rlc_texture(target.id);
    if (!t || !t->target) { TRACELOG(LOG_WARNING, "RLCOMPAT: BeginTextureMode: not a render texture"); return; }
    gfx.target = target.id;
    gfx.clear_next = false;
    screen_matrices(t->width, t->height);
}

void EndTextureMode(void) {
    end_pass();
    gfx.target = 0;
    gfx.clear_next = false;
    screen_matrices(sapp_width(), sapp_height());
}

void BeginMode2D(Camera2D camera) {
    rlLoadIdentity();
    rlMultMatrixf(MatrixToFloat(GetCameraMatrix2D(camera)));
}

void EndMode2D(void) { rlLoadIdentity(); }

void BeginMode3D(Camera3D camera) {
    RlcTarget t = rlc_pass_target();
    rlMatrixMode(RL_PROJECTION);
    rlPushMatrix();
    rlLoadIdentity();
    double aspect = (double)t.width / (double)(t.height > 0 ? t.height : 1);
    if (camera.projection == CAMERA_PERSPECTIVE) {
        double top = rlGetCullDistanceNear() * tan(camera.fovy * 0.5 * DEG2RAD);
        double right = top * aspect;
        rlFrustum(-right, right, -top, top, rlGetCullDistanceNear(), rlGetCullDistanceFar());
    } else {
        double top = camera.fovy / 2.0;
        double right = top * aspect;
        rlOrtho(-right, right, -top, top, rlGetCullDistanceNear(), rlGetCullDistanceFar());
    }
    rlMatrixMode(RL_MODELVIEW);
    rlLoadIdentity();
    rlMultMatrixf(MatrixToFloat(MatrixLookAt(camera.position, camera.target, camera.up)));
    rlEnableDepthTest();
}

void EndMode3D(void) {
    rlMatrixMode(RL_PROJECTION);
    rlPopMatrix();
    rlMatrixMode(RL_MODELVIEW);
    rlLoadIdentity();
    rlDisableDepthTest();
}

void BeginScissorMode(int x, int y, int width, int height) {
    rlEnableScissorTest();
    rlScissor(x, y, width, height);             // top-left origin, as given
}

void EndScissorMode(void) { rlDisableScissorTest(); }

Matrix GetCameraMatrix(Camera camera) { return MatrixLookAt(camera.position, camera.target, camera.up); }

Matrix GetCameraMatrix2D(Camera2D camera) {
    Matrix origin = MatrixTranslate(-camera.target.x, -camera.target.y, 0.0f);
    Matrix rotation = MatrixRotate((Vector3){ 0.0f, 0.0f, 1.0f }, camera.rotation * DEG2RAD);
    Matrix scale = MatrixScale(camera.zoom, camera.zoom, 1.0f);
    Matrix translation = MatrixTranslate(camera.offset.x, camera.offset.y, 0.0f);
    return MatrixMultiply(MatrixMultiply(origin, MatrixMultiply(scale, rotation)), translation);
}
