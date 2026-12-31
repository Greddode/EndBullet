#include "app/editor.h"
#include "ui/nk_palette.h"
#include "engine/spline.h"
#include <stdlib.h>
#include "engine/draw3d.h"
#include "engine/log.h"
#include "engine/scatter.h"
#include "undo/command.h"
#include <raymath.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

// Sculpting and painting. Left mouse in the view applies the brush; each press-to-release
// is one undo step. Shift swaps Raise and Lower. Ctrl+click picks the Flatten height.

static TerrainToolSettings set = {
    .op = TERRAIN_BRUSH_RAISE, .radius = 12.0f, .strength = 6.0f, .falloff = 0.6f, .layer = 1,
    .size_choice = 2, .world_choice = 3, .stream_radius = 1, .new_spacing = 1.0f, .road_width = 5.0f, .road_shoulder = 6.0f, .road_level = true,
    .import_path = "assets/heightmap.png", .import_max = 120.0f,
    .scatter_density = 5.0f, .scatter_min = 0.8f, .scatter_max = 1.2f, .scatter_slope = 35.0f,
};
static bool    stroking, has_hit;
static float   stroke_h;                         // Level: the ground height where the stroke began
#define ROAD_MAX 2048
static Vector3 road[ROAD_MAX];
static int     road_n;
static Vector3 hit;
static const int sizes[] = { 128, 256, 512, 1024, 2048 };
static const int world_sizes[] = { 2, 4, 8, 16 };
#define REGION_CELLS 512

TerrainToolSettings *TerrainTool_Settings(void) { return &set; }
int TerrainTool_SizeCells(int choice) { return sizes[choice >= 0 && choice < 5 ? choice : 2]; }

void TerrainTool_Init(void) {}

static void scatter_end(void);

void TerrainTool_ResetStroke(void) {
    scatter_end();
    if (stroking && ed.terrain) {
        TerrainUndo *u = Terrain_EndEdit(ed.terrain);
        if (u) { History_Push(u); Editor_MarkDirty(); }
    }
    stroking = false;
}

static TerrainBrush brush(void) {
    TerrainBrush b = { (TerrainBrushOp)set.op, { hit.x, hit.z }, set.radius, set.strength, set.falloff,
                       set.op == TERRAIN_BRUSH_LEVEL ? stroke_h : set.flatten_h, set.layer };
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    if (shift && b.op == TERRAIN_BRUSH_RAISE) b.op = TERRAIN_BRUSH_LOWER;
    else if (shift && b.op == TERRAIN_BRUSH_LOWER) b.op = TERRAIN_BRUSH_RAISE;
    else if (shift && b.op == TERRAIN_BRUSH_HOLE) b.op = TERRAIN_BRUSH_FILL;
    else if (shift && b.op == TERRAIN_BRUSH_FILL) b.op = TERRAIN_BRUSH_HOLE;
    return b;
}

void TerrainTool_SetOp(int op) {
    if (op < 0 || op > TERRAIN_OP_ROAD) return;
    set.op = op;
    ed.tool = TOOL_TERRAIN;
}

void TerrainTool_ScaleRadius(float factor) { set.radius = fminf(200.0f, fmaxf(1.0f, set.radius * factor)); }

// ---------- The scatter brush ----------
// Left mouse places copies of the Scatter component's model inside the ring (density per 100 m2, the
// scale range, the steepest ground); Shift removes them. One press to release is one undo step: the
// set before and after are kept.

typedef struct { char path[192]; ScatterInstance *before, *after; int nb, na; } ScatterEdit;

static void scatter_put(const ScatterEdit *e, const ScatterInstance *items, int n) {
    ScatterSet *s = Scatter_Get(ed.project.root, e->path);
    ScatterSet_Replace(s, items, n);
}
static bool scatter_redo(void *d) { scatter_put(d, ((ScatterEdit *)d)->after, ((ScatterEdit *)d)->na); return true; }
static void scatter_undo(void *d) { scatter_put(d, ((ScatterEdit *)d)->before, ((ScatterEdit *)d)->nb); }
static void scatter_free(void *d) { ScatterEdit *e = d; free(e->before); free(e->after); }
static long long scatter_bytes(const void *d) { const ScatterEdit *e = d; return (long long)(e->nb + e->na) * (long long)sizeof(ScatterInstance); }
static const CommandType scatter_cmd = { "Scatter", NULL, scatter_redo, scatter_undo, NULL, scatter_free, scatter_bytes };

static bool scatter_stroking;
static ScatterSet *scatter_set;
static ScatterInstance *scatter_before;
static int scatter_before_n;
static Vector3 scatter_last;
static unsigned scatter_seed = 1;

Entity TerrainTool_ScatterTarget(void) {
    if (!ed.world) return ENTITY_NULL;
    ComponentId id = World_FindComponent(ed.world, CScatterType.name);
    if (id == COMPONENT_NONE) return ENTITY_NULL;
    Entity sel = Selection_Primary();
    if (sel && World_GetRaw(ed.world, sel, id)) return sel;
    Query q = World_Query(ed.world, &id, 1);
    return Query_Next(&q) ? q.entity : ENTITY_NULL;
}

static void scatter_end(void) {
    if (!scatter_stroking) return;
    scatter_stroking = false;
    if (scatter_set) {
        ScatterEdit e = { 0 };
        snprintf(e.path, sizeof e.path, "%s", ScatterSet_Path(scatter_set));
        e.nb = scatter_before_n;
        e.na = ScatterSet_Count(scatter_set);
        e.before = scatter_before;
        e.after = e.na ? malloc((size_t)e.na * sizeof *e.after) : NULL;
        scatter_before = NULL;
        bool changed = e.na != e.nb || (e.na && memcmp(ScatterSet_Items(scatter_set), e.before, (size_t)e.na * sizeof *e.after) != 0);
        if (e.na && e.after) memcpy(e.after, ScatterSet_Items(scatter_set), (size_t)e.na * sizeof *e.after);
        if (!changed) { free(e.before); free(e.after); return; }
        if (Command_Run(&scatter_cmd, &e, sizeof e)) Editor_MarkDirty();      // the history owns e's arrays now (even if it refuses)
        return;
    }
    free(scatter_before);
    scatter_before = NULL;
}

static void scatter_frame(Terrain *terrain) {
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && has_hit && !scatter_stroking) {
        Entity entity = TerrainTool_ScatterTarget();
        const CScatter *c = entity ? World_GetRaw(ed.world, entity, World_FindComponent(ed.world, CScatterType.name)) : NULL;
        if (!c) { Log_Warning("Add a Scatter component to an entity first (Inspector > Add component > Scatter)"); return; }
        scatter_set = Scatter_Get(ed.project.root, c->data);
        if (!scatter_set) return;
        scatter_before_n = ScatterSet_Count(scatter_set);
        scatter_before = scatter_before_n ? malloc((size_t)scatter_before_n * sizeof *scatter_before) : NULL;
        if (scatter_before_n && scatter_before) memcpy(scatter_before, ScatterSet_Items(scatter_set), (size_t)scatter_before_n * sizeof *scatter_before);
        scatter_stroking = true;
        scatter_last = (Vector3){ 1e30f, 0, 1e30f };
    }
    if (!scatter_stroking) return;
    if (has_hit && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        float dx = hit.x - scatter_last.x, dz = hit.z - scatter_last.z;
        if (dx * dx + dz * dz >= set.radius * set.radius * 0.25f) {         // a dab every half radius
            scatter_last = hit;
            bool erase = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
            if (erase) {
                ScatterSet_Erase(scatter_set, hit.x, hit.z, set.radius);
            } else {
                ScatterRules r = { .density = set.scatter_density, .min_scale = set.scatter_min, .max_scale = set.scatter_max,
                                   .max_slope = set.scatter_slope, .min_height = 0, .max_height = 0,
                                   .min_spacing = set.scatter_spacing, .seed = scatter_seed++ };
                Scatter_FillCircle(scatter_set, terrain, hit.x, hit.z, set.radius, &r);
            }
        }
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) scatter_end();
}

int  TerrainTool_RoadPoints(void) { return road_n; }
void TerrainTool_RoadClear(void) { road_n = 0; }
void TerrainTool_RoadBack(void) { if (road_n > 0) road_n--; }

// The curve of a spline as road points, in the world, about every half metre
static bool spline_points(Entity entity, Vector3 **out, int *n) {
    CSpline w;
    if (!ed.world || !Spline_ToWorld(ed.world, entity, &w, NULL) || w.count < 2) return false;
    SplineLine line;
    if (!SplineLine_Build(&line, &w, 0.5f)) return false;
    *out = line.pos;                                      // the caller frees it; the other arrays go now
    *n = line.n;
    free(line.dir); free(line.dist); free(line.at_point);
    return true;
}

bool TerrainTool_RoadFromSpline(Entity spline) {
    Vector3 *pts;
    int n;
    if (!spline_points(spline, &pts, &n)) return false;
    road_n = 0;
    int stride = n > ROAD_MAX ? (n + ROAD_MAX - 1) / ROAD_MAX : 1;       // a very long curve: every few samples
    for (int i = 0; i < n && road_n < ROAD_MAX; i += stride) road[road_n++] = pts[i];
    if (road_n < ROAD_MAX && (n - 1) % stride) road[road_n++] = pts[n - 1];
    free(pts);
    ed.tool = TOOL_TERRAIN;
    set.op = TERRAIN_OP_ROAD;
    return true;
}

bool TerrainTool_RoadAlong(Entity spline, float width, float shoulder, int layer, bool level) {
    if (!ed.terrain || Play_IsPlaying()) return false;
    Vector3 *pts;
    int n;
    if (!spline_points(spline, &pts, &n)) return false;
    TerrainRoad r = { width, shoulder, layer, level };
    Terrain_BeginEdit(ed.terrain);
    Terrain_ApplyRoad(ed.terrain, pts, n, &r);
    TerrainUndo *u = Terrain_EndEdit(ed.terrain);
    free(pts);
    if (u) { History_Push(u); Editor_MarkDirty(); }
    return true;
}

void TerrainTool_RoadApply(void) {
    if (!ed.terrain || road_n < 2) return;
    TerrainRoad r = { set.road_width, set.road_shoulder, set.layer, set.road_level };
    Terrain_BeginEdit(ed.terrain);
    Terrain_ApplyRoad(ed.terrain, road, road_n, &r);
    TerrainUndo *u = Terrain_EndEdit(ed.terrain);
    if (u) { History_Push(u); Editor_MarkDirty(); }
    road_n = 0;
}

void TerrainTool_Frame(Terrain *terrain, float dt) {
    has_hit = false;
    if (!terrain || Play_IsPlaying()) return;
    if (Viewport_Hovered() && !Viewport_Flying())
        has_hit = Terrain_Raycast(terrain, Viewport_MouseRay(), 8000.0f, &hit);

    if (set.scatter) { scatter_frame(terrain); return; }
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    if (set.op == TERRAIN_OP_ROAD) {
        if (has_hit && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && road_n < ROAD_MAX) road[road_n++] = hit;
        if (IsKeyPressed(KEY_ENTER)) TerrainTool_RoadApply();
        if (IsKeyPressed(KEY_BACKSPACE)) TerrainTool_RoadBack();
        if (IsKeyPressed(KEY_ESCAPE)) TerrainTool_RoadClear();
        Terrain_SetWireframe(set.wire);
        return;
    }
    if (has_hit && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        if (ctrl) {
            set.flatten_h = hit.y;
        } else {
            Terrain_BeginEdit(terrain);
            stroking = true;
            stroke_h = hit.y;
        }
    }
    if (stroking) {
        if (has_hit && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            TerrainBrush b = brush();
            Terrain_ApplyBrush(terrain, &b, dt);
        }
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            TerrainUndo *u = Terrain_EndEdit(terrain);
            if (u) { History_Push(u); Editor_MarkDirty(); }
            stroking = false;
        }
    }
    Terrain_SetWireframe(set.wire);
}

static void ring(Terrain *terrain, float r, Color c) {
    const int N = 72;
    Vector3 prev = { 0 };
    for (int i = 0; i <= N; i++) {
        float a = (float)i / N * 2.0f * PI;
        float x = hit.x + cosf(a) * r, z = hit.z + sinf(a) * r;
        Vector3 p = { x, Terrain_HeightAt(terrain, x, z) + 0.2f, z };
        if (i > 0) Draw3D_Line(prev, p, c);
        prev = p;
    }
}

void TerrainTool_Draw3D(Terrain *terrain) {
    if (set.op == TERRAIN_OP_ROAD) {
        Color rc = { 255, 200, 60, 255 };
        for (int i = 0; i < road_n; i++) {
            Vector3 p = Vector3Add(road[i], (Vector3){ 0, 0.3f, 0 });
            Draw3D_Sphere(p, 0.4f, rc);
            if (i > 0) Draw3D_Line(Vector3Add(road[i - 1], (Vector3){ 0, 0.3f, 0 }), p, rc);
        }
        if (has_hit && road_n > 0) Draw3D_Line(Vector3Add(road[road_n - 1], (Vector3){ 0, 0.3f, 0 }), Vector3Add(hit, (Vector3){ 0, 0.3f, 0 }), Fade(rc, 0.5f));
        if (has_hit) ring(terrain, set.road_width * 0.5f, Fade(rc, 0.8f));
        return;
    }
    if (!has_hit) return;
    Color c = set.scatter ? Pal_Raylib(Pal()->green) : set.op == TERRAIN_BRUSH_PAINT ? Terrain_LayerTint(terrain, set.layer) : Pal_Raylib(Pal()->yellow);
    c = ColorBrightness(c, 0.3f);
    ring(terrain, set.radius, c);
    if (set.falloff < 0.98f) ring(terrain, set.radius * (1.0f - set.falloff), Fade(c, 0.6f));
    Draw3D_Line(hit, Vector3Add(hit, Vector3Scale(Terrain_NormalAt(terrain, hit.x, hit.z), 2.0f)), c);
}

void TerrainTool_CreateNew(void) {
    Terrain *terrain = Terrain_Create(sizes[set.size_choice], set.new_spacing);
    if (!terrain) { Log_Error("Could not create the terrain"); return; }
    Terrain_SetGround(terrain, TERRAIN_GROUND_NEW);
    Editor_ReplaceTerrain(terrain);
    Editor_MarkDirty();
}

int TerrainTool_WorldRegions(int choice) { return world_sizes[choice >= 0 && choice < 4 ? choice : 3]; }

void TerrainTool_NewWorld(void) {
    Terrain *terrain = Terrain_CreateWorld(TerrainTool_WorldRegions(set.world_choice), REGION_CELLS, set.new_spacing);
    if (!terrain) { Log_Error("Could not create the world"); return; }
    Terrain_SetGround(terrain, TERRAIN_GROUND_NEW);
    Terrain_StreamSettings(terrain, (int)set.stream_radius, 1, 8, true);
    Editor_ReplaceTerrain(terrain);
    Editor_MarkDirty();
}

void TerrainTool_ConvertToWorld(void) {
    if (!ed.terrain || Terrain_IsStreamed(ed.terrain)) return;
    int need = (Terrain_Cells(ed.terrain) + REGION_CELLS - 1) / REGION_CELLS;
    int n = TerrainTool_WorldRegions(set.world_choice);
    if (n < need) { Log_Error("This terrain needs at least %d x %d regions", need, need); return; }
    Terrain *w = Terrain_MakeWorld(ed.terrain, n, REGION_CELLS, 0, 0);
    if (!w) { Log_Error("Could not turn the terrain into a world"); return; }
    Terrain_StreamSettings(w, (int)set.stream_radius, 1, 8, true);
    Editor_ReplaceTerrain(w);
    Editor_MarkDirty();
    Log_Info("The terrain is now a streamed world of %d x %d regions (save the project to write them)", n, n);
}

void TerrainTool_JumpToRegion(int rx, int rz) {
    if (!ed.terrain) return;
    float rs = Terrain_Size(ed.terrain) / Terrain_Regions(ed.terrain);
    Vector3 at = { (rx + 0.5f) * rs, 0.0f, (rz + 0.5f) * rs };
    if (Terrain_IsLoadedAt(ed.terrain, at.x, at.z)) at.y = Terrain_HeightAt(ed.terrain, at.x, at.z);
    Viewport_FocusOn(at);
}

void TerrainTool_ImportHeights(void) {
    const char *path = set.import_path[0] == '/' ? set.import_path : Project_Path(&ed.project, set.import_path);
    Terrain_BeginEdit(ed.terrain);
    bool ok = Terrain_ImportHeightFile(ed.terrain, path, set.import_min, set.import_max);
    TerrainUndo *u = Terrain_EndEdit(ed.terrain);
    if (u) { History_Push(u); Editor_MarkDirty(); }
    if (!ok) return;
    if (Terrain_IsStreamed(ed.terrain)) { Editor_MarkDirty(); Log_Info("A streamed world's import is written as it goes and cannot be undone"); }
    Log_Info("Imported heights from %s (%.0f to %.0f m)", path, set.import_min, set.import_max);
}
