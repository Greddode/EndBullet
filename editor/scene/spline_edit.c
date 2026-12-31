#include "app/editor.h"
#include "ui/nk_palette.h"
#include "scene/inspector.h"
#include "ui/nk_config.h"
#include "ui/nk_panels.h"
#include "undo/scene_cmd.h"
#include "engine/spline.h"
#include "engine/splinemesh.h"
#include "engine/physics.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// Splines in the editor: creating them (the viewport's Create menu), and the Inspector's extras
// for the Spline and SplineMesh components. Dragging points is spline_view.c.

// ---------- Creating ----------

// 0 curve, 1 wall, 2 road, 3 pipe
Entity SceneEdit_CreateSpline(int preset, Vector3 at) {
    static const char *names[] = { "Spline", "Wall", "Road", "Pipe" };
    if (!ed.world || preset < 0 || preset > 3) return ENTITY_NULL;
    Entity entity = Scene_Create(ed.world, names[preset], ENTITY_NULL);
    if (!entity) return ENTITY_NULL;
    Scene_SetWorldPosition(ed.world, entity, at);
    CSpline *s = World_AddRaw(ed.world, entity, World_RegisterComponent(ed.world, &CSplineType));
    if (s) {
        Reflect_SetDefaults(&CSplineType, s);
        static const Vector3 shape[4] = { { -12, 0, 0 }, { -4, 0, 5 }, { 4, 0, -5 }, { 12, 0, 0 } };   // a gentle S
        for (int i = 0; i < 4; i++) {
            Vector3 p = shape[i];
            if (ed.terrain && preset != 3) p.y = Terrain_HeightAt(ed.terrain, at.x + p.x, at.z + p.z) - at.y;
            SplineData_Insert(s, i, p);
        }
    }
    if (preset > 0) {
        CSplineMesh *m = World_AddRaw(ed.world, entity, World_RegisterComponent(ed.world, &CSplineMeshType));
        if (m) {
            Reflect_SetDefaults(&CSplineMeshType, m);
            if (preset == 1) { m->kind = SPLINE_MESH_BOX; m->width = 1.5f; m->height = 4; m->collider = SPLINE_COLLIDER_MESH; }
            if (preset == 2) { m->kind = SPLINE_MESH_RIBBON; m->width = 5; m->drape = ed.terrain != NULL; }
            if (preset == 3) { m->kind = SPLINE_MESH_PIPE; m->width = 0.6f; m->offset = 1; }
        }
    }
    Scene_UpdateTransforms(ed.world);
    History_Begin("Create spline");
    SceneCmd_Created(&ed.world, entity);
    Selection_Set(entity);
    History_End();
    if (!Play_IsPlaying()) Editor_MarkDirty();
    return entity;
}

// ---------- Spline: the Inspector's extras ----------

static bool prop3(struct nk_context *ctx, const char *label, Vector3 *v, float step) {
    bool changed = false;
    nk_layout_row_dynamic(ctx, 22, 1);
    nk_label(ctx, label, NK_TEXT_LEFT);
    nk_layout_row_dynamic(ctx, 24, 3);
    float *f[3] = { &v->x, &v->y, &v->z };
    static const char *names[3] = { "#X:", "#Y:", "#Z:" };
    for (int i = 0; i < 3; i++) {
        float before = *f[i], val = before;
        nk_property_float(ctx, names[i], -100000.0f, &val, 100000.0f, step, step * 0.05f);
        if (val != before) { *f[i] = val; changed = true; }
    }
    return changed;
}

static bool spline_drawer(struct nk_context *ctx, Entity entity, void *data) {
    CSpline *s = data;
    bool changed = false;
    nk_layout_row_dynamic(ctx, 26, 2);
    if (nk_button_label(ctx, "Reverse")) { SplineData_Reverse(s); changed = true; }
    if (nk_button_label(ctx, "Smooth everything")) {
        memset(s->handles, 0, sizeof s->handles);
        memset(s->corner, 0, sizeof s->corner);
        changed = true;
    }
    nk_layout_row_dynamic(ctx, 26, 2);
    if (nk_button_label(ctx, "Lay on the ground") && ed.terrain) {
        Matrix m = Scene_WorldMatrix(ed.world, entity), inv = MatrixInvert(m);
        for (int i = 0; i < s->count; i++) {
            Vector3 w = Vector3Transform(s->points[i], m);
            w.y = Terrain_HeightAt(ed.terrain, w.x, w.z);
            s->points[i] = Vector3Transform(w, inv);
        }
        changed = true;
    }
    if (nk_button_label(ctx, "Add a point") && s->count < SPLINE_MAX_POINTS) {
        Vector3 end = s->count ? s->points[s->count - 1] : (Vector3){ 0 };
        Vector3 dir = { 4, 0, 0 };
        if (s->count >= 2) dir = Vector3Scale(Vector3Normalize(Vector3Subtract(end, s->points[s->count - 2])), 4);
        SplineData_Insert(s, s->count, Vector3Add(end, dir));
        SplineView_SelectPoint(entity, s->count - 1);
        changed = true;
    }
    int sel = SplineView_SelectedPoint(entity);
    if (sel >= 0 && sel < s->count) {
        char title[48];
        snprintf(title, sizeof title, "Point %d of %d", sel + 1, s->count);
        nk_layout_row_dynamic(ctx, 22, 1);
        nk_label_colored(ctx, title, NK_TEXT_LEFT, Pal()->yellow);
        nk_layout_row_dynamic(ctx, 24, 1);
        bool corner = s->corner[sel];
        if (NkCheckbox(ctx, "Corner (no smoothing here)", &corner) || corner != s->corner[sel]) { s->corner[sel] = corner; changed = true; }
        changed |= prop3(ctx, "Position", &s->points[sel], 0.5f);
        if (!s->corner[sel]) {
            Vector3 h = Spline_Handle(s, sel);
            bool automatic = s->handles[sel].x == 0 && s->handles[sel].y == 0 && s->handles[sel].z == 0;
            if (prop3(ctx, automatic ? "Handle (automatic: change it to take over)" : "Handle", &h, 0.25f)) { s->handles[sel] = h; changed = true; }
            nk_layout_row_dynamic(ctx, 26, 1);
            if (!automatic && nk_button_label(ctx, "Automatic handle")) { s->handles[sel] = (Vector3){ 0 }; changed = true; }
        }
        nk_layout_row_dynamic(ctx, 26, 2);
        if (nk_button_label(ctx, "Remove point") && SplineData_Remove(s, sel)) { SplineView_SelectPoint(entity, sel - 1); changed = true; }
        if (nk_button_label(ctx, "Add after it") && s->count < SPLINE_MAX_POINTS) {
            Vector3 next = sel + 1 < s->count ? s->points[sel + 1] : Vector3Add(s->points[sel], (Vector3){ 4, 0, 0 });
            if (SplineData_Insert(s, sel + 1, Vector3Scale(Vector3Add(s->points[sel], next), 0.5f))) { SplineView_SelectPoint(entity, sel + 1); changed = true; }
        }
    } else {
        nk_layout_row_dynamic(ctx, 38, 1);
        nk_label_wrap(ctx, "Click a point in the 3D view to select it. Drag points and handles; Shift lifts. Ctrl+click adds a point; Delete removes one.");
    }
    return changed;
}

// ---------- SplineMesh: rebuilding, and levelling the terrain under it ----------

static float road_shoulder = 6;
static int   road_layer = -1;
static bool  road_level = true;

static bool mesh_drawer(struct nk_context *ctx, Entity entity, void *data) {
    CSplineMesh *m = data;
    bool changed = false;
    bool piece_kind = m->kind == SPLINE_MESH_BEND || m->kind == SPLINE_MESH_REPEAT;
    if (!World_FindComponent(ed.world, "Spline") || !World_Has(ed.world, entity, World_FindComponent(ed.world, "Spline"))) {
        nk_layout_row_dynamic(ctx, 38, 1);
        nk_label_wrap(ctx, "A SplineMesh builds along this entity's Spline: add a Spline component to give it a curve.");
        return false;
    }
    if (piece_kind && !m->piece[0]) {
        nk_layout_row_dynamic(ctx, 38, 1);
        nk_label_wrap(ctx, "Choose a model for 'piece' (type its path or pick it from the Files panel).");
    }
    nk_layout_row_dynamic(ctx, 26, 1);
    if (nk_button_label(ctx, "Rebuild")) { m->built = 0; changed = true; }
    if (ed.terrain && m->kind != SPLINE_MESH_BEND && m->kind != SPLINE_MESH_REPEAT) {
        nk_layout_row_dynamic(ctx, 22, 1);
        nk_label(ctx, "Shape the terrain along the curve", NK_TEXT_LEFT);
        nk_layout_row_dynamic(ctx, 24, 1);
        nk_property_float(ctx, "Shoulder", 0, &road_shoulder, 40, 0.5f, 0.1f);
        nk_property_int(ctx, "Paint layer (-1: none)", -1, &road_layer, 3, 1, 1);
        NkCheckbox(ctx, "Level the ground", &road_level);
        nk_layout_row_dynamic(ctx, 26, 1);
        if (nk_button_label(ctx, "Level and paint the terrain") && !Play_IsPlaying())
            TerrainTool_RoadAlong(entity, m->width, road_shoulder, road_layer, road_level);
    }
    return changed;
}

void SplineEdit_Register(void) {
    Inspector_AddComponentDrawer("Spline", spline_drawer);
    Inspector_AddComponentDrawer("SplineMesh", mesh_drawer);
}
