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
static int    confirm_what;           // which button it is for: 0 a terrain, 1 a world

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
static bool layer_thumb(const Terrain *terrain, int layer, struct nk_image *out) {
    const char *tex = Terrain_LayerTexture(terrain, layer);
    if (!tex[0]) return false;
    const char *rel = Asset_IsRef(tex) ? Assets_Resolve(ed.project.root, tex) : tex;
    return rel && rel[0] && Thumbs_Get(rel, out);
}

typedef struct { char texture[TERRAIN_PATH_MAX]; char surface[TERRAIN_SURFACE_MAX]; } LayerLook;
static const FieldInfo layer_fields[] = {
    REFLECT_FIELD(LayerLook, texture, FIELD_ASSET, .tooltip = "A picture, or a material (.mat) for bumps, roughness and height too (empty: plain colour)"),
    REFLECT_FIELD(LayerLook, surface, FIELD_STRING, .tooltip = "What this ground is called in scripts: Terrain.SurfaceAt gives it (footsteps, foliage)"),
};
static const TypeInfo LayerLookType = REFLECT_NAMED_TYPE(LayerLook, "TerrainLayer", layer_fields, NULL);

static void layer_picker(struct nk_context *ctx, Terrain *terrain, int *layer) {
    for (int row = 0; row < TERRAIN_LAYERS; row += 4) {
        nk_layout_row_dynamic(ctx, 48, 4);
        for (int i = row; i < row + 4; i++) {
            Color c = Terrain_LayerTint(terrain, i);
            struct nk_image img;
            if (layer_thumb(terrain, i, &img) ? nk_button_image(ctx, img) : nk_button_color(ctx, nk_rgb(c.r, c.g, c.b))) *layer = i;
        }
        nk_layout_row_dynamic(ctx, ROW, 4);
        for (int i = row; i < row + 4; i++) {
            bool on = i == *layer;
            char name[TERRAIN_SURFACE_MAX];
            snprintf(name, sizeof name, "%s", Terrain_LayerSurface(terrain, i));
            if (name[0] >= 'a' && name[0] <= 'z') name[0] = (char)(name[0] - 'a' + 'A');
            if (nk_selectable_label(ctx, name[0] ? name : "-", NK_TEXT_CENTERED, &on) && on) *layer = i;
        }
    }
}

// The world's regions as a grid (north up is +Z down the screen): what each is, the camera, and a click flies there
static void region_overview(struct nk_context *ctx, Terrain *terrain) {
    int n = Terrain_Regions(terrain);
    float side = nk_window_get_content_region_size(ctx).x - 20.0f;
    side = side < 120 ? 120 : side > 380 ? 380 : side;
    nk_layout_row_static(ctx, side, (int)side, 1);
    struct nk_rect box;
    if (nk_widget(&box, ctx) == NK_WIDGET_INVALID) return;
    struct nk_command_buffer *cv = nk_window_get_canvas(ctx);
    float cell = box.w / n;
    int ex = 0, ez = 0;
    Vector3 eye = Viewport_Eye();
    Terrain_RegionAt(terrain, eye.x, eye.z, &ex, &ez);
    int hover_x = -1, hover_z = -1;
    for (int rz = 0; rz < n; rz++)
        for (int rx = 0; rx < n; rx++) {
            struct nk_rect r = nk_rect(box.x + rx * cell, box.y + rz * cell, cell - 1, cell - 1);
            static const struct nk_color col[] = {
                { 38, 40, 46, 255 },        // empty
                { 70, 86, 120, 255 },       // on disk
                { 190, 170, 70, 255 },      // loading
                { 80, 160, 90, 255 },       // loaded
                { 230, 130, 50, 255 },      // changed
                { 200, 60, 60, 255 },       // would not read
            };
            nk_fill_rect(cv, r, 0, col[Terrain_RegionState(terrain, rx, rz)]);
            if (nk_input_is_mouse_hovering_rect(&ctx->input, r)) { hover_x = rx; hover_z = rz; }
            if (nk_input_mouse_clicked(&ctx->input, NK_BUTTON_LEFT, r)) TerrainTool_JumpToRegion(rx, rz);
        }
    nk_stroke_rect(cv, nk_rect(box.x + ex * cell - 1, box.y + ez * cell - 1, cell + 1, cell + 1), 0, 2, nk_rgb(255, 255, 255));
    if (hover_x >= 0) {
        static const char *const names[] = { "empty (flat)", "on disk", "loading", "loaded", "changed, not saved", "unreadable" };
        char tip[96];
        snprintf(tip, sizeof tip, "Region %d, %d: %s. Click to fly there", hover_x, hover_z, names[Terrain_RegionState(terrain, hover_x, hover_z)]);
        nk_tooltip(ctx, tip);
    }
}

void NkTerrainTools_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    Terrain *terrain = ed.terrain;
    if (!terrain) { nk_layout_row_dynamic(ctx, ROW, 1); nk_label_colored(ctx, "The scene has no terrain.", NK_TEXT_LEFT, dim); return; }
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
        NkCheckbox(ctx, "Level the ground", &s->road_level);
        heading(ctx, "Paint layer");
        layer_picker(ctx, terrain, &s->layer);
        char pts[64];
        snprintf(pts, sizeof pts, "%d points", TerrainTool_RoadPoints());
        hint(ctx, pts);
        nk_layout_row_dynamic(ctx, ROW, 3);
        if (nk_button_label(ctx, "Lay road (Enter)")) TerrainTool_RoadApply();
        if (nk_button_label(ctx, "Back (Backspace)")) TerrainTool_RoadBack();
        if (nk_button_label(ctx, "Clear (Esc)")) TerrainTool_RoadClear();
        Entity spline = SplineView_Selected();
        if (spline) {
            nk_layout_row_dynamic(ctx, ROW, 1);
            if (nk_button_label(ctx, "Use the selected spline")) TerrainTool_RoadFromSpline(spline);
        }
        hint(ctx, "Click the terrain to add points along the road, or take a spline's curve");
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
        layer_picker(ctx, terrain, &s->layer);
    }
    heading(ctx, "Scatter (trees, grass, rocks)");
    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_bool sc = s->scatter;
    if (NkCheckbox(ctx, "Brush places Scatter copies", &sc)) { s->scatter = sc; ed.tool = TOOL_TERRAIN; }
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
    NkCheckbox(ctx, "Wireframe", &s->wire);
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
    Terrain *terrain = ed.terrain;
    if (!terrain) { nk_layout_row_dynamic(ctx, ROW, 1); nk_label_colored(ctx, "The scene has no terrain.", NK_TEXT_LEFT, dim); return; }
    TerrainToolSettings *s = TerrainTool_Settings();
    char text[160];

    heading(ctx, "This terrain");
    nk_layout_row_dynamic(ctx, ROW - 4, 1);
    snprintf(text, sizeof text, "%d x %d cells, %.2g m apart", Terrain_Cells(terrain), Terrain_Cells(terrain), Terrain_Spacing(terrain));
    nk_label(ctx, text, NK_TEXT_LEFT);
    snprintf(text, sizeof text, "%.0f x %.0f m", Terrain_Size(terrain), Terrain_Size(terrain));
    nk_label_colored(ctx, text, NK_TEXT_LEFT, dim);

    bool streamed = Terrain_IsStreamed(terrain);
    if (streamed) {
        int n = Terrain_Regions(terrain);
        TerrainStreamInfo info = Terrain_StreamInfo(terrain);
        heading(ctx, "Regions");
        snprintf(text, sizeof text, "%d x %d regions of %d cells. %d in memory (%.0f MB), %d changed", n, n, Terrain_RegionCells(terrain),
                 info.loaded, info.bytes / 1048576.0, info.dirty);
        hint(ctx, text);
        region_overview(ctx, terrain);
        hint(ctx, "Green loaded, blue on disk, dark empty, orange changed. White frame: the camera");
        if (slider(ctx, "Kept loaded", &s->stream_radius, 0, 3, "%.0f")) {
            s->stream_radius = (float)(int)(s->stream_radius + 0.5f);
            Terrain_StreamSettings(terrain, (int)s->stream_radius, 1, 8, true);
        }
        hint(ctx, "Regions each way around the camera; 1 is 3 x 3");
    }

    heading(ctx, "Layer look");
    layer_picker(ctx, terrain, &s->layer);
    LayerLook look;
    snprintf(look.texture, sizeof look.texture, "%s", Terrain_LayerTexture(terrain, s->layer));
    snprintf(look.surface, sizeof look.surface, "%s", Terrain_LayerSurface(terrain, s->layer));
    bool had = look.texture[0] != 0;
    if (NkInspector_Fields(ctx, &LayerLookType, &look)) {
        Terrain_SetLayerTexture(terrain, s->layer, look.texture);
        Terrain_SetLayerSurface(terrain, s->layer, look.surface);
        if (!had && look.texture[0]) Terrain_SetLayerTint(terrain, s->layer, WHITE);  // show the picture as it is
        Editor_MarkDirty();
    }
    hint(ctx, "The colour below tints the texture.");
    Color tint = Terrain_LayerTint(terrain, s->layer);
    struct nk_colorf cf = nk_color_cf(nk_rgb(tint.r, tint.g, tint.b));
    nk_layout_row_dynamic(ctx, 120, 1);
    if (nk_color_pick(ctx, &cf, NK_RGB)) {
        struct nk_color n = nk_rgb_cf(cf);
        Terrain_SetLayerTint(terrain, s->layer, (Color){ n.r, n.g, n.b, tint.a });
        Editor_MarkDirty();
    }
    float tiling = 1.0f / Terrain_LayerTiling(terrain, s->layer);
    if (slider(ctx, "Repeat", &tiling, 0.5f, 32, "%.1f m")) {
        Terrain_SetLayerTiling(terrain, s->layer, 1.0f / tiling);
        Editor_MarkDirty();
    }

    heading(ctx, "All layers");
    TerrainGround ground = Terrain_Ground(terrain);
    bool changed = slider(ctx, "Blend", &ground.blend, 0, 1, "%.2f");
    hint(ctx, "How much stones stand out of the sand where two layers meet");
    changed = slider(ctx, "Cliffs", &ground.cliffs, 0, 1, "%.2f") || changed;
    hint(ctx, "Pictures seen from the side on steep ground: not stretched");
    changed = slider(ctx, "Variation", &ground.variation, 0, 1, "%.2f") || changed;
    hint(ctx, "Hides that the pictures repeat");
    if (changed) { Terrain_SetGround(terrain, ground); Editor_MarkDirty(); }

    heading(ctx, "Import heightmap");
    if (streamed) hint(ctx, "Over the whole world; written as it goes (no undo)");
    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, s->import_path, sizeof s->import_path, nk_filter_default);
    slider(ctx, "Lowest", &s->import_min, -200, 200, "%.0f m");
    slider(ctx, "Highest", &s->import_max, 0, 1000, "%.0f m");
    nk_layout_row_dynamic(ctx, ROW + 4, 1);
    if (nk_button_label(ctx, streamed ? "Import" : "Import (can be undone)")) TerrainTool_ImportHeights();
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
    bool armed = GetTime() < confirm_until && confirm_what == 0;
    nk_layout_row_dynamic(ctx, ROW + 4, 1);
    if (nk_button_label(ctx, armed ? "Click again: replaces this terrain" : "Create new terrain")) {
        if (armed) { TerrainTool_CreateNew(); confirm_until = 0; }
        else { confirm_until = GetTime() + 3.0; confirm_what = 0; }
    }

    heading(ctx, "Streamed world");
    hint(ctx, "Terrain bigger than memory: regions of 512 m, loaded around the camera");
    static const char *worlds[] = { "2 x 2  (1 km)", "4 x 4  (2 km)", "8 x 8  (4 km)", "16 x 16  (8 km)" };
    nk_layout_row_begin(ctx, NK_DYNAMIC, ROW, 2);
    nk_layout_row_push(ctx, 0.28f);
    nk_label(ctx, "Regions", NK_TEXT_LEFT);
    nk_layout_row_push(ctx, 0.72f);
    s->world_choice = nk_combo(ctx, worlds, 4, s->world_choice, ROW, NkDropSize(ctx, 180, 160));
    nk_layout_row_end(ctx);
    bool armed_world = GetTime() < confirm_until && confirm_what == 1;
    nk_layout_row_dynamic(ctx, ROW + 4, 1);
    if (nk_button_label(ctx, armed_world ? "Click again: replaces this terrain" : "Create empty world")) {
        if (armed_world) { TerrainTool_NewWorld(); confirm_until = 0; }
        else { confirm_until = GetTime() + 3.0; confirm_what = 1; }
    }
    if (!streamed) {
        nk_layout_row_dynamic(ctx, ROW + 4, 1);
        if (nk_button_label(ctx, "Make this terrain region 0, 0 of a world")) TerrainTool_ConvertToWorld();
        hint(ctx, "Keeps the ground, holes, paint and layers");
    }
}
