#include "editor.h"
#include "raygui.h"
#include "engine/log.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// Sculpting and painting. Left mouse in the view applies the brush; each press-to-release
// is one undo step. Shift swaps Raise and Lower. Ctrl+click picks the Flatten height.

static TerrainToolSettings set = {
    .op = TERRAIN_BRUSH_RAISE, .radius = 12.0f, .strength = 6.0f, .falloff = 0.6f, .layer = 1,
    .size_choice = 2, .new_spacing = 1.0f, .import_path = "assets/heightmap.png", .import_max = 120.0f,
};
static bool    stroking, has_hit;
static Vector3 hit;
static const int sizes[] = { 128, 256, 512, 1024, 2048 };
static bool  size_editing, import_editing;     // (raygui panels)
static double confirm_until;                   // "click again" window for Create

TerrainToolSettings *TerrainTool_Settings(void) { return &set; }
int TerrainTool_SizeCells(int choice) { return sizes[choice >= 0 && choice < 5 ? choice : 2]; }

void TerrainTool_Init(void) {}

void TerrainTool_ResetStroke(void) {
    if (stroking && ed.terrain) History_Push(Terrain_EndEdit(ed.terrain));
    stroking = false;
}

static TerrainBrush brush(void) {
    TerrainBrush b = { (TerrainBrushOp)set.op, { hit.x, hit.z }, set.radius, set.strength, set.falloff, set.flatten_h, set.layer };
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    if (shift && b.op == TERRAIN_BRUSH_RAISE) b.op = TERRAIN_BRUSH_LOWER;
    else if (shift && b.op == TERRAIN_BRUSH_LOWER) b.op = TERRAIN_BRUSH_RAISE;
    return b;
}

bool TerrainTool_HandleKeys(void) {
    if (Editor_TextEditing() || Viewport_Flying() || Play_IsPlaying()) return false;
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    if (ctrl) return false;
    if (ed.tool == TOOL_TERRAIN && IsKeyPressed(KEY_ESCAPE)) { TerrainTool_ResetStroke(); ed.tool = TOOL_SELECT; return true; }
    if (IsKeyPressed(KEY_LEFT_BRACKET))  { set.radius = fmaxf(1.0f, set.radius / 1.2f); return true; }
    if (IsKeyPressed(KEY_RIGHT_BRACKET)) { set.radius = fminf(200.0f, set.radius * 1.2f); return true; }
    for (int i = 0; i < TERRAIN_BRUSH_COUNT; i++)
        if (IsKeyPressed(KEY_ONE + i)) { set.op = i; ed.tool = TOOL_TERRAIN; return true; }
    return false;
}

void TerrainTool_Frame(Terrain *t, float dt) {
    has_hit = false;
    if (!t || Play_IsPlaying()) return;
    if (Viewport_Hovered() && !Viewport_Flying())
        has_hit = Terrain_Raycast(t, Viewport_MouseRay(), 8000.0f, &hit);

    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    if (has_hit && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        if (ctrl) {
            set.flatten_h = hit.y;
        } else {
            Terrain_BeginEdit(t);
            stroking = true;
        }
    }
    if (stroking) {
        if (has_hit && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            TerrainBrush b = brush();
            Terrain_ApplyBrush(t, &b, dt);
        }
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            TerrainUndo *u = Terrain_EndEdit(t);
            if (u) { History_Push(u); ed.dirty = true; }
            stroking = false;
        }
    }
    Terrain_SetWireframe(set.wire);
}

static void ring(Terrain *t, float r, Color c) {
    const int N = 72;
    Vector3 prev = { 0 };
    for (int i = 0; i <= N; i++) {
        float a = (float)i / N * 2.0f * PI;
        float x = hit.x + cosf(a) * r, z = hit.z + sinf(a) * r;
        Vector3 p = { x, Terrain_HeightAt(t, x, z) + 0.2f, z };
        if (i > 0) DrawLine3D(prev, p, c);
        prev = p;
    }
}

void TerrainTool_Draw3D(Terrain *t) {
    if (!has_hit) return;
    Color c = set.op == TERRAIN_BRUSH_PAINT ? Terrain_LayerTint(t, set.layer) : (Color){ 255, 220, 80, 255 };
    c = ColorBrightness(c, 0.3f);
    ring(t, set.radius, c);
    if (set.falloff < 0.98f) ring(t, set.radius * (1.0f - set.falloff), Fade(c, 0.6f));
    DrawLine3D(hit, Vector3Add(hit, Vector3Scale(Terrain_NormalAt(t, hit.x, hit.z), 2.0f)), c);
}

// ---------- Panels ----------

static void slider(Column *c, const char *label, float *v, float lo, float hi, const char *fmt) {
    Rectangle row = Col_Row(c, ROW_H);
    float lw = 110;
    Ed_TextIn(label, (Rectangle){ row.x, row.y, lw, row.height }, Ed_Color(TEXT_COLOR_NORMAL));
    Rectangle s = { row.x + lw, row.y, row.width - lw, row.height };
    GuiSliderBar(s, NULL, NULL, v, lo, hi);
    char text[32];
    snprintf(text, sizeof text, fmt, *v);
    float w = MeasureTextEx(GuiGetFont(), text, Ed_TextSize(), 2).x;
    Ed_Text(text, s.x + s.width - w - 8, s.y + (s.height - Ed_TextSize()) * 0.5f, Ed_Color(TEXT_COLOR_NORMAL));
}

static void hint(Column *c, const char *text) {
    Ed_TextIn(text, Col_Row(c, ROW_H - 8), Ed_Color(TEXT_COLOR_DISABLED));
}

static void layer_picker(Column *c, Terrain *t) {
    static const char *names[TERRAIN_LAYERS] = { "Grass", "Dirt", "Rock", "Sand" };
    Rectangle row = Col_Row(c, ROW_H + 8);
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        Rectangle r = Col_Split(row, TERRAIN_LAYERS, i, 6);
        bool over = CheckCollisionPointRec(GetMousePosition(), r) && !GuiIsLocked();
        if (over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) set.layer = i;
        DrawRectangleRec(r, Terrain_LayerTint(t, i));
        DrawRectangleLinesEx(r, i == set.layer ? 3 : 1, i == set.layer ? Ed_Color(BORDER_COLOR_FOCUSED) : Ed_Color(BORDER_COLOR_NORMAL));
        float w = MeasureTextEx(GuiGetFont(), names[i], Ed_TextSize(), 2).x;
        Ed_Text(names[i], r.x + (r.width - w) / 2 + 1, r.y + (r.height - Ed_TextSize()) / 2 + 1, (Color){ 0, 0, 0, 160 });
        Ed_Text(names[i], r.x + (r.width - w) / 2, r.y + (r.height - Ed_TextSize()) / 2, WHITE);
    }
}

void TerrainTool_ToolsPanel(Rectangle area, void *user) {
    (void)user;
    Terrain *t = ed.terrain;
    if (!t) return;
    Column c = Col_Begin(area);
    Col_Heading(&c, "Brush");
    Rectangle grid = Col_Row(&c, ROW_H * 2 + 4);
    GuiSetStyle(TOGGLE, GROUP_PADDING, 4);
    float bw = (grid.width - 8) / 3;
    GuiToggleGroup((Rectangle){ grid.x, grid.y, bw, ROW_H }, "Raise;Lower;Smooth\nFlatten;Noise;Paint", &set.op);

    Col_Gap(&c, 4);
    slider(&c, "Radius", &set.radius, 1, 200, "%.1f m");
    slider(&c, "Strength", &set.strength, 0.1f, 30, "%.1f");
    slider(&c, "Falloff", &set.falloff, 0, 1, "%.2f");
    if (set.op == TERRAIN_BRUSH_FLATTEN) {
        slider(&c, "Height", &set.flatten_h, -200, 800, "%.1f m");
        hint(&c, "Ctrl+click: pick height");
    }
    if (set.op == TERRAIN_BRUSH_PAINT) {
        Col_Heading(&c, "Paint layer");
        layer_picker(&c, t);
    }
    Col_Heading(&c, "View");
    Rectangle wr = Col_Row(&c, ROW_H - 6);
    GuiCheckBox((Rectangle){ wr.x, wr.y + 2, wr.height - 4, wr.height - 4 }, "Wireframe", &set.wire);

    Col_Heading(&c, "Keys");
    hint(&c, "Left mouse: brush");
    hint(&c, "Shift: swap raise/lower");
    hint(&c, "1-6: tool  [ ]: size");
    hint(&c, "Ctrl+Z/Y: undo/redo");
}

void TerrainTool_CreateNew(void) {
    Terrain *t = Terrain_Create(sizes[set.size_choice], set.new_spacing);
    if (!t) { Log_Error("Could not create the terrain"); return; }
    Editor_ReplaceTerrain(t);
    ed.dirty = true;
}

void TerrainTool_ImportHeights(void) {
    const char *path = set.import_path[0] == '/' ? set.import_path : Project_Path(&ed.project, set.import_path);
    Image img = LoadImage(path);
    if (!img.data) { Log_Error("Heightmap not found: %s", path); return; }
    Terrain_BeginEdit(ed.terrain);
    Terrain_ImportHeights(ed.terrain, img, set.import_min, set.import_max);
    TerrainUndo *u = Terrain_EndEdit(ed.terrain);
    if (u) { History_Push(u); ed.dirty = true; }
    UnloadImage(img);
    Log_Info("Imported heights from %s (%.0f to %.0f m)", path, set.import_min, set.import_max);
}

void TerrainTool_TerrainPanel(Rectangle area, void *user) {
    (void)user;
    Terrain *t = ed.terrain;
    if (!t) return;
    Column c = Col_Begin(area);
    char text[160];

    Col_Heading(&c, "This terrain");
    snprintf(text, sizeof text, "%d x %d cells, %.2g m apart", Terrain_Cells(t), Terrain_Cells(t), Terrain_Spacing(t));
    Ed_TextIn(text, Col_Row(&c, ROW_H - 6), Ed_Color(TEXT_COLOR_NORMAL));
    snprintf(text, sizeof text, "%.0f x %.0f m", Terrain_Size(t), Terrain_Size(t));
    Ed_TextIn(text, Col_Row(&c, ROW_H - 6), Ed_Color(TEXT_COLOR_DISABLED));

    Col_Heading(&c, "Layer look");
    layer_picker(&c, t);
    Color tint = Terrain_LayerTint(t, set.layer);
    Rectangle pick = Col_Row(&c, 120);
    pick.width -= 30;                                   // room for the hue bar
    Color before = tint;
    GuiColorPicker(pick, NULL, &tint);
    if (memcmp(&before, &tint, sizeof tint) != 0) { Terrain_SetLayerTint(t, set.layer, tint); ed.dirty = true; }
    float tiling = 1.0f / Terrain_LayerTiling(t, set.layer);
    float was = tiling;
    slider(&c, "Repeat", &tiling, 0.5f, 32, "every %.1f m");
    if (tiling != was) { Terrain_SetLayer(t, set.layer, (Texture2D){ 0 }, tint, 1.0f / tiling); ed.dirty = true; }

    Col_Heading(&c, "Import heightmap");
    Rectangle row = Col_Row(&c, ROW_H);
    Ed_TextBox(row, set.import_path, sizeof set.import_path, &import_editing);
    slider(&c, "Lowest", &set.import_min, -200, 200, "%.0f m");
    slider(&c, "Highest", &set.import_max, 0, 1000, "%.0f m");
    if (GuiButton(Col_Row(&c, ROW_H), "Import (can be undone)")) TerrainTool_ImportHeights();
    hint(&c, "Gray PNG, from project folder");

    Col_Heading(&c, "New terrain");
    Rectangle size_row = Col_Row(&c, ROW_H);
    slider(&c, "Spacing", &set.new_spacing, 0.25f, 4, "%.2f m");
    snprintf(text, sizeof text, "%.0f x %.0f m", sizes[set.size_choice] * set.new_spacing, sizes[set.size_choice] * set.new_spacing);
    Ed_TextIn(text, Col_Row(&c, ROW_H - 6), Ed_Color(TEXT_COLOR_DISABLED));
    bool armed = GetTime() < confirm_until;
    if (GuiButton(Col_Row(&c, ROW_H), armed ? "Click again: replaces this terrain" : "Create new terrain")) {
        if (armed) { TerrainTool_CreateNew(); confirm_until = 0; }
        else confirm_until = GetTime() + 3.0;
    }

    // The dropdown last, so its open list draws over the controls below it
    Ed_TextIn("Cells", (Rectangle){ size_row.x, size_row.y, 110, size_row.height }, Ed_Color(TEXT_COLOR_NORMAL));
    if (GuiDropdownBox((Rectangle){ size_row.x + 110, size_row.y, size_row.width - 110, size_row.height },
                       "128;256;512;1024;2048", &set.size_choice, size_editing))
        size_editing = !size_editing;
}
