// The frame (raylib BeginDrawing / ClearBackground / EndDrawing) on sokol_gfx. The screen's
// render pass begins lazily, at the first draw or at EndDrawing, so ClearBackground before
// any drawing becomes the pass's clear colour.
#include "rl_internal.h"
#include "sokol_gfx.h"
#include "sokol_glue.h"
#include "sokol_app.h"

static struct {
    bool in_pass, committed;     // committed: this frame reached EndDrawing
    sg_color clear;
} gfx;

void rlc_gfx_init(void) {
    sg_setup(&(sg_desc){
        .environment = sglue_environment(),
        .logger.func = rlc_sokol_log,
    });
}

void rlc_gfx_shutdown(void) { sg_shutdown(); }

static sg_color to_sg(Color c) { return (sg_color){ c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f }; }

// Starts the screen's pass if it has not started yet
static void begin_pass(void) {
    if (gfx.in_pass) return;
    sg_pass_action action = {
        .colors[0] = { .load_action = SG_LOADACTION_CLEAR, .clear_value = gfx.clear },
        .depth = { .load_action = SG_LOADACTION_CLEAR, .clear_value = 1.0f },
        .stencil = { .load_action = SG_LOADACTION_CLEAR },
    };
    sg_begin_pass(&(sg_pass){ .action = action, .swapchain = sglue_swapchain() });
    gfx.in_pass = true;
}

void BeginDrawing(void) {
    gfx.clear = (sg_color){ 0, 0, 0, 1 };
}

void ClearBackground(Color color) {
    if (!gfx.in_pass) { gfx.clear = to_sg(color); return; }
    // Mid-frame clears come with the 2D batcher (a full-screen quad)
}

void EndDrawing(void) {
    begin_pass();
    sg_end_pass();
    sg_commit();
    gfx.in_pass = false;
    gfx.committed = true;
}

void rlc_gfx_end_frame(void) {
    if (!gfx.committed) EndDrawing();
    gfx.committed = false;
}
