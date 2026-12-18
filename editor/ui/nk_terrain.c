// The Terrain Tools and Terrain panels on Nuklear (the tool itself is terrain_tool.c).
#include "ui/nk_panels.h"
#include "app/editor.h"
#include "app/actions.h"
#include "ui/nk_config.h"
#include "assets/thumbs.h"
#include "scene/inspector.h"
#include "engine/assets.h"
#include "engine/reflect.h"
#include <stdio.h>
#include <string.h>

#define ROW 24

static const struct nk_color dim = { 150, 150, 150, 255 };
static double confirm_until;          // "click again" window for Create

static void heading(struct nk_context *ctx, const char *text) {
    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_label_colored(ctx, text, NK_TEXT_LEFT, nk_rgb(120, 170, 240));
}

static void hint(struct nk_context *ctx, const char *text) {
    nk_layout_row_dynamic(ctx, ROW - 4, 1);
    nk_label_colored(ctx, text, NK_TEXT_LEFT, dim);
}

static bool slider(struct nk_context *ctx, const char *label, float *v, float lo, float hi, const char *fmt) {
    float before = *v;
    char text[32];
    snprintf(text, sizeof text, fmt, *v);
    nk_layout_row_begin(ctx, NK_DYNAMIC, ROW, 3);
    nk_layout_row_push(ctx, 0.28f);
    nk_label(ctx, label, NK_TEXT_LEFT);
    nk_layout_row_push(ctx, 0.47f);
    nk_slider_float(ctx, lo, v, hi, (hi - lo) / 200.0f);
    nk_layout_row_push(ctx, 0.25f);
    nk_label(ctx, text, NK_TEXT_RIGHT);
    nk_layout_row_end(ctx);
    return *v != before;
}

// A layer's texture as a thumbnail (an asset reference is looked up first)
static bool layer_thumb(const Terrain *t, int layer, struct nk_image *out) {
    const char *tex = Terrain_LayerTexture(t, layer);
    if (!tex[0]) return false;
    const char *rel = Asset_IsRef(tex) ? Assets_Resolve(ed.project.root, tex) : tex;
    return rel && rel[0] && Thumbs_Get(rel, out);
}

typedef struct { char texture[TERRAIN_PATH_MAX]; char surface[TERRAIN_SURFACE_MAX]; } LayerLook;
static const FieldInfo layer_fields[] = {
    REFLECT_FIELD(LayerLook, texture, FIELD_ASSET, .tooltip = "A picture from the Files panel (empty: plain colour)"),
    REFLECT_FIELD(LayerLook, surface, FIELD_STRING, .tooltip = "What this ground is called in scripts: Terrain.SurfaceAt gives it (footsteps, foliage)"),
};
static const TypeInfo LayerLookType = REFLECT_NAMED_TYPE(LayerLook, "TerrainLayer", layer_fields, NULL);

static void layer_picker(struct nk_context *ctx, Terrain *t, int *layer) {
    static const char *names[TERRAIN_LAYERS] = { "Grass", "Dirt", "Rock", "Sand" };
    nk_layout_row_dynamic(ctx, ROW - 6, TERRAIN_LAYERS);
    nk_layout_row_dynamic(ctx, 48, TERRAIN_LAYERS);
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        Color c = Terrain_LayerTint(t, i);
        struct nk_image img;
        if (layer_thumb(t, i, &img) ? nk_button_image(ctx, img) : nk_button_color(ctx, nk_rgb(c.r, c.g, c.b))) *layer = i;
    }
    nk_layout_row_dynamic(ctx, ROW, TERRAIN_LAYERS);
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        bool on = i == *layer;
        if (nk_selectable_label(ctx, names[i], NK_TEXT_CENTERED, &on) && on) *layer = i;
    }
}

void NkTerrainTools_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    Terrain *t = ed.terrain;
    if (!t) { nk_layout_row_dynamic(ctx, ROW, 1); nk_label_colored(ctx, "The scene has no terrain.", NK_TEXT_LEFT, dim); return; }
    TerrainToolSettings *s = TerrainTool_Settings();
    static const char *ops[] = { "Raise", "Lower", "Smooth", "Flatten", "Noise", "Paint", "Hole", "Fill", "Level", "Road" };
    heading(ctx, "Brush");
    for (int row = 0; row < 2; row++) {
        nk_layout_row_dynamic(ctx, ROW, 5);
        for (int i = row * 5; i < row * 5 + 5; i++) {
            bool on = s->op == i;
            if (nk_selectable_label(ctx, ops[i], NK_TEXT_CENTERED, &on) && on) { s->op = i; ed.tool = TOOL_TERRAIN; }
        }
    }
    if (s->op == TERRAIN_OP_ROAD) {
        slider(ctx, "Width", &s->road_width, 1, 40, "%.1f m");
        slider(ctx, "Shoulder", &s->road_shoulder, 0, 40, "%.1f m");
        nk_layout_row_dynamic(ctx, ROW, 1);
        nk_checkbox_label(ctx, "Level the ground", &s->road_level);
        heading(ctx, "Paint layer");
        layer_picker(ctx, t, &s->layer);
        char pts[64];
        snprintf(pts, sizeof pts, "%d points", TerrainTool_RoadPoints());
        hint(ctx, pts);
        nk_layout_row_dynamic(ctx, ROW, 3);
        if (nk_button_label(ctx, "Lay road (Enter)")) TerrainTool_RoadApply();
        if (nk_button_label(ctx, "Back (Backspace)")) TerrainTool_RoadBack();
        if (nk_button_label(ctx, "Clear (Esc)")) TerrainTool_RoadClear();
        hint(ctx, "Click the terrain to add points along the road");
        return;
    }
    slider(ctx, "Radius", &s->radius, 1, 200, "%.1f m");
    bool holes = s->op == TERRAIN_BRUSH_HOLE || s->op == TERRAIN_BRUSH_FILL;
    if (s->op == TERRAIN_BRUSH_LEVEL) {
        hint(ctx, "Flat at the height where you click, edges blend by Falloff");
        slider(ctx, "Falloff", &s->falloff, 0, 1, "%.2f");
    } else if (holes) hint(ctx, s->op == TERRAIN_BRUSH_HOLE ? "Cuts whole cells out of the ground" : "Closes holes again");
    else {
        slider(ctx, "Strength", &s->strength, 0.1f, 30, "%.1f");
        slider(ctx, "Falloff", &s->falloff, 0, 1, "%.2f");
    }
    if (s->op == TERRAIN_BRUSH_FLATTEN) {
        slider(ctx, "Height", &s->flatten_h, -200, 800, "%.1f m");
        hint(ctx, "Ctrl+click: pick height");
    }
    if (s->op == TERRAIN_BRUSH_PAINT) {
        heading(ctx, "Paint layer");
        layer_picker(ctx, t, &s->layer);
    }
    heading(ctx, "Scatter (trees, grass, rocks)");
    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_bool sc = s->scatter;
    if (nk_checkbox_label(ctx, "Brush places Scatter copies", &sc)) { s->scatter = sc; ed.tool = TOOL_TERRAIN; }
    if (s->scatter) {
        slider(ctx, "Density", &s->scatter_density, 0.1f, 100, "%.1f per 100 m2");
        slider(ctx, "Smallest", &s->scatter_min, 0.1f, 5, "%.2f x");
        slider(ctx, "Largest", &s->scatter_max, 0.1f, 5, "%.2f x");
        slider(ctx, "Steepest", &s->scatter_slope, 1, 90, "%.0f degrees");
        slider(ctx, "Spacing", &s->scatter_spacing, 0, 20, "%.1f m");
        hint(ctx, "Shift: remove copies. Works on the selected");
        hint(ctx, "entity's Scatter component, or the first one.");
    }
    heading(ctx, "View");
    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_checkbox_label(ctx, "Wireframe", &s->wire);
    heading(ctx, "Keys");
    hint(ctx, "Left mouse: brush");
    hint(ctx, "Shift: swap raise/lower, hole/fill");
    // shortcuts.cfg can change them (Actions_KeyText reuses one buffer, so copied one by one)
    static const char *const ids[] = { "terrain.raise", "terrain.paint", "terrain.smaller", "terrain.larger" };
    char k[4][32], keys[160];
    for (int i = 0; i < 4; i++) snprintf(k[i], sizeof k[i], "%s", Actions_KeyText(ids[i]));
    snprintf(keys, sizeof keys, "%s-%s: tool  %s %s: size", k[0], k[1], k[2], k[3]);
    hint(ctx, keys);
    hint(ctx, "Ctrl+Z/Y: undo/redo");
}

void NkTerrain_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    Terrain *t = ed.terrain;
    if (!t) { nk_layout_row_dynamic(ctx, ROW, 1); nk_label_colored(ctx, "The scene has no terrain.", NK_TEXT_LEFT, dim); return; }
    TerrainToolSettings *s = TerrainTool_Settings();
    char text[160];

    heading(ctx, "This terrain");
    nk_layout_row_dynamic(ctx, ROW - 4, 1);
    snprintf(text, sizeof text, "%d x %d cells, %.2g m apart", Terrain_Cells(t), Terrain_Cells(t), Terrain_Spacing(t));
    nk_label(ctx, text, NK_TEXT_LEFT);
    snprintf(text, sizeof text, "%.0f x %.0f m", Terrain_Size(t), Terrain_Size(t));
    nk_label_colored(ctx, text, NK_TEXT_LEFT, dim);

    heading(ctx, "Layer look");
    layer_picker(ctx, t, &s->layer);
    LayerLook look;
    snprintf(look.texture, sizeof look.texture, "%s", Terrain_LayerTexture(t, s->layer));
    snprintf(look.surface, sizeof look.surface, "%s", Terrain_LayerSurface(t, s->layer));
    bool had = look.texture[0] != 0;
    if (NkInspector_Fields(ctx, &LayerLookType, &look)) {
        Terrain_SetLayerTexture(t, s->layer, look.texture);
        Terrain_SetLayerSurface(t, s->layer, look.surface);
        if (!had && look.texture[0]) Terrain_SetLayerTint(t, s->layer, WHITE);  // show the picture as it is
        Editor_MarkDirty();
    }
    hint(ctx, "The colour below tints the texture.");
    Color tint = Terrain_LayerTint(t, s->layer);
    struct nk_colorf cf = nk_color_cf(nk_rgb(tint.r, tint.g, tint.b));
    nk_layout_row_dynamic(ctx, 120, 1);
    if (nk_color_pick(ctx, &cf, NK_RGB)) {
        struct nk_color n = nk_rgb_cf(cf);
        Terrain_SetLayerTint(t, s->layer, (Color){ n.r, n.g, n.b, tint.a });
        Editor_MarkDirty();
    }
    float tiling = 1.0f / Terrain_LayerTiling(t, s->layer);
    if (slider(ctx, "Repeat", &tiling, 0.5f, 32, "%.1f m")) {
        Terrain_SetLayerTiling(t, s->layer, 1.0f / tiling);
        Editor_MarkDirty();
    }

    heading(ctx, "Import heightmap");
    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, s->import_path, sizeof s->import_path, nk_filter_default);
    slider(ctx, "Lowest", &s->import_min, -200, 200, "%.0f m");
    slider(ctx, "Highest", &s->import_max, 0, 1000, "%.0f m");
    nk_layout_row_dynamic(ctx, ROW + 4, 1);
    if (nk_button_label(ctx, "Import (can be undone)")) TerrainTool_ImportHeights();
    hint(ctx, "Gray PNG, from project folder");

    heading(ctx, "New terrain");
    static const char *cells[] = { "128", "256", "512", "1024", "2048" };
    nk_layout_row_begin(ctx, NK_DYNAMIC, ROW, 2);
    nk_layout_row_push(ctx, 0.28f);
    nk_label(ctx, "Cells", NK_TEXT_LEFT);
    nk_layout_row_push(ctx, 0.72f);
    s->size_choice = nk_combo(ctx, cells, 5, s->size_choice, ROW, NkDropSize(ctx, 160, 160));
    nk_layout_row_end(ctx);
    slider(ctx, "Spacing", &s->new_spacing, 0.25f, 4, "%.2f m");
    float size = TerrainTool_SizeCells(s->size_choice) * s->new_spacing;
    snprintf(text, sizeof text, "%.0f x %.0f m", size, size);
    hint(ctx, text);
    bool armed = GetTime() < confirm_until;
    nk_layout_row_dynamic(ctx, ROW + 4, 1);
    if (nk_button_label(ctx, armed ? "Click again: replaces this terrain" : "Create new terrain")) {
        if (armed) { TerrainTool_CreateNew(); confirm_until = 0; }
        else confirm_until = GetTime() + 3.0;
    }
}
