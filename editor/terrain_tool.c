#include "editor.h"
#include "engine/draw3d.h"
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
            if (u) { History_Push(u); Editor_MarkDirty(); }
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
        if (i > 0) Draw3D_Line(prev, p, c);
        prev = p;
    }
}

void TerrainTool_Draw3D(Terrain *t) {
    if (!has_hit) return;
    Color c = set.op == TERRAIN_BRUSH_PAINT ? Terrain_LayerTint(t, set.layer) : (Color){ 255, 220, 80, 255 };
    c = ColorBrightness(c, 0.3f);
    ring(t, set.radius, c);
    if (set.falloff < 0.98f) ring(t, set.radius * (1.0f - set.falloff), Fade(c, 0.6f));
    Draw3D_Line(hit, Vector3Add(hit, Vector3Scale(Terrain_NormalAt(t, hit.x, hit.z), 2.0f)), c);
}

void TerrainTool_CreateNew(void) {
    Terrain *t = Terrain_Create(sizes[set.size_choice], set.new_spacing);
    if (!t) { Log_Error("Could not create the terrain"); return; }
    Editor_ReplaceTerrain(t);
    Editor_MarkDirty();
}

void TerrainTool_ImportHeights(void) {
    const char *path = set.import_path[0] == '/' ? set.import_path : Project_Path(&ed.project, set.import_path);
    Image img = LoadImage(path);
    if (!img.data) { Log_Error("Heightmap not found: %s", path); return; }
    Terrain_BeginEdit(ed.terrain);
    Terrain_ImportHeights(ed.terrain, img, set.import_min, set.import_max);
    TerrainUndo *u = Terrain_EndEdit(ed.terrain);
    if (u) { History_Push(u); Editor_MarkDirty(); }
    UnloadImage(img);
    Log_Info("Imported heights from %s (%.0f to %.0f m)", path, set.import_min, set.import_max);
}
