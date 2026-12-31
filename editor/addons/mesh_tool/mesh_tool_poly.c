// The mesh tool's shape drawing: click points on the ground, close the outline, and it becomes
// a mesh raised to the panel's height (mesh_tool.h)
#include "addons/mesh_tool/mesh_tool.h"
#include "ui/nk_palette.h"
#include "engine/draw3d.h"
#include "engine/render.h"
#include <raymath.h>
#include <math.h>
#include <string.h>

#define MAX_POINTS 256
#define CLOSE_PX   12.0f

static struct {
    Vector3 pts[MAX_POINTS];
    int     n;
    float   y;                  // the ground plane's height (the first point's)
    Vector3 hover;              // where a click would put the next point
    bool    has_hover;
} poly;

int MeshTool_PolyCount(void) { return poly.n; }

void MeshTool_PolyCancel(void) {
    poly.n = 0;
    poly.has_hover = false;
}

static bool to_screen(const AddonView *v, Vector3 p, Vector2 *out) {
    Vector3 fwd = Vector3Subtract(v->camera.target, v->camera.position);
    if (Vector3DotProduct(Vector3Subtract(p, v->camera.position), fwd) <= 0) return false;
    *out = GetWorldToScreenEx(p, v->camera, (int)v->width, (int)v->height);
    return true;
}

// The mouse ray on the plane y = h
static bool on_plane(Ray r, float h, Vector3 *out) {
    if (fabsf(r.direction.y) < 1e-6f) return false;
    float t = (h - r.position.y) / r.direction.y;
    if (t <= 0) return false;
    *out = Vector3Add(r.position, Vector3Scale(r.direction, t));
    return true;
}

bool MeshTool_PolyFinish(void) {
    if (poly.n < 3) return false;
    Vector3 c = { 0 };
    for (int i = 0; i < poly.n; i++) c = Vector3Add(c, poly.pts[i]);
    c = Vector3Scale(c, 1.0f / (float)poly.n);
    c.y = poly.y;
    Vector2 pts[MAX_POINTS];
    for (int i = 0; i < poly.n; i++) pts[i] = (Vector2){ poly.pts[i].x - c.x, poly.pts[i].z - c.z };
    EditMesh *mesh = EditMesh_FromOutline(pts, poly.n, mt.poly_height);
    if (!mesh) { MeshTool_Log(1, "Mesh tool: that outline does not make a shape"); return false; }
    MeshTool_PolyCancel();
    Entity entity = MeshTool_CreateEntity(mesh, "Shape", c);
    mt_api->activate_tool(NULL);
    return entity != ENTITY_NULL;
}

static void poly_frame(const AddonView *v) {
    poly.has_hover = false;
    if (!v->hovered || v->busy) return;
    if (!mt_api->text_editing()) {
        if (IsKeyPressed(KEY_BACKSPACE) && poly.n > 0) poly.n--;
    }
    float h = poly.n ? poly.y : 0;
    Vector3 p;
    if (!on_plane(v->mouse_ray, h, &p)) return;
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    if (ctrl && mt.snap > 0) { p.x = roundf(p.x / mt.snap) * mt.snap; p.z = roundf(p.z / mt.snap) * mt.snap; }
    poly.hover = p;
    poly.has_hover = true;
    if (!IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) return;
    Vector2 s, first;
    if (poly.n >= 3 && to_screen(v, poly.pts[0], &first) && to_screen(v, p, &s) && Vector2Distance(first, v->mouse) < CLOSE_PX) {
        MeshTool_PolyFinish();                                // a click on the first point closes it
        return;
    }
    if (poly.n > 0 && Vector3Distance(poly.pts[poly.n - 1], p) < 1e-4f) return;   // the same point twice
    if (poly.n == 0) poly.y = h;
    if (poly.n < MAX_POINTS) poly.pts[poly.n++] = p;
}

static void poly_draw(const AddonView *v) {
    RenderState saved = Render_GetState(), over = saved;
    over.depth_test = false;
    Render_SetState(over);
    Color c = { 255, 170, 40, 255 }, ghost = { 255, 255, 255, 255 };
    Vector3 eye = v->camera.position;
    for (int i = 0; i < poly.n; i++) {
        float s = Vector3Distance(eye, poly.pts[i]) * (i == 0 ? 0.011f : 0.007f);
        Draw3D_Cube(poly.pts[i], (Vector3){ s, s, s }, c);
        if (i > 0) Draw3D_Line(poly.pts[i - 1], poly.pts[i], c);
    }
    if (poly.has_hover) {
        float s = Vector3Distance(eye, poly.hover) * 0.007f;
        Draw3D_Cube(poly.hover, (Vector3){ s, s, s }, ghost);
        if (poly.n > 0) Draw3D_Line(poly.pts[poly.n - 1], poly.hover, ghost);
        if (poly.n >= 2) Draw3D_Line(poly.hover, poly.pts[0], Pal_Raylib(Pal_Alpha(Pal()->text, 120)));
    }
    if (mt.poly_height > 0)                                   // the outline's top
        for (int i = 1; i < poly.n; i++)
            Draw3D_Line(Vector3Add(poly.pts[i - 1], (Vector3){ 0, mt.poly_height, 0 }), Vector3Add(poly.pts[i], (Vector3){ 0, mt.poly_height, 0 }), Pal_Raylib(Pal_Alpha(Pal()->orange, 140)));
    Render_SetState(saved);
}

static void poly_activate(void) { MeshTool_PolyCancel(); mt_api->show_panel(MT_PANEL_ID); }
static void poly_deactivate(void) { MeshTool_PolyCancel(); }

const AddonTool MeshTool_PolyTool = {
    MT_POLY_ID, "Draw mesh shape",
    "Click: add a point (Ctrl: snap)   Click the first point or Enter: make it   Backspace: undo a point   Esc: cancel",
    poly_activate, poly_deactivate, poly_frame, poly_draw,
};
