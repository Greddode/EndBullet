// The Voxel Tools panel (the tool itself is viewport/voxel_tool.c).
#include "ui/nk_panels.h"
#include "app/editor.h"
#include "ui/nk_config.h"
#include "engine/voxelworld.h"
#include <stdio.h>

#define ROW 24

static const struct nk_color dim = { 150, 150, 150, 255 };

static void line(struct nk_context *ctx, const char *text, struct nk_color color) {
    nk_layout_row_dynamic(ctx, ROW - 4, 1);
    nk_label_colored(ctx, text, NK_TEXT_LEFT, color);
}

void NkVoxelTools_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    Entity target = VoxelTool_Target();
    if (target == ENTITY_NULL) {
        line(ctx, "The scene has no VoxelWorld.", dim);
        line(ctx, "Add one to an entity (Add component).", dim);
        return;
    }
    VoxelToolSettings *s = VoxelTool_Settings();
    char text[96];
    snprintf(text, sizeof text, "World: %s", Scene_Name(ed.world, target));
    line(ctx, text, nk_rgb(120, 170, 240));

    static const char *modes[] = { "Dig", "Build" };
    nk_layout_row_dynamic(ctx, ROW, 2);
    for (int i = 0; i < 2; i++) {
        bool on = s->mode == i;
        if (nk_selectable_label(ctx, modes[i], NK_TEXT_CENTERED, &on) && on) { s->mode = i; ed.tool = TOOL_VOXELS; }
    }
    nk_layout_row_begin(ctx, NK_DYNAMIC, ROW, 3);
    nk_layout_row_push(ctx, 0.28f);
    nk_label(ctx, "Radius", NK_TEXT_LEFT);
    nk_layout_row_push(ctx, 0.47f);
    nk_slider_float(ctx, 1.0f, &s->radius, 12.0f, 0.1f);
    nk_layout_row_push(ctx, 0.25f);
    snprintf(text, sizeof text, "%.1f m", s->radius);
    nk_label(ctx, text, NK_TEXT_RIGHT);
    nk_layout_row_end(ctx);
    if (s->mode == VOXEL_TOOL_BUILD) {
        nk_layout_row_begin(ctx, NK_DYNAMIC, ROW, 2);
        nk_layout_row_push(ctx, 0.5f);
        nk_label(ctx, "Material", NK_TEXT_LEFT);
        nk_layout_row_push(ctx, 0.5f);
        nk_property_int(ctx, "#", 1, &s->material, 4095, 1, 1);
        nk_layout_row_end(ctx);
        line(ctx, "Material 1 is the ground.", dim);
    }
    line(ctx, "Hold the left mouse in the view to brush.", dim);
    line(ctx, "Edits are kept in the world's .voxels file.", dim);
    nk_layout_row_dynamic(ctx, ROW, 1);
    if (nk_button_label(ctx, "Save edits now") && !VoxelWorld_SaveEdits(ed.world, target))
        line(ctx, "Nothing saved: set Edits on the VoxelWorld.", dim);
}
