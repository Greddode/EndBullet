// The mesh tool's sculpt mode (4 over the view): a round brush on the mesh's surface that
// raises, lowers, smooths, flattens, pinches or paints vertex colours while the left button is
// held. Ctrl swaps Raise and Lower, Shift smooths, [ and ] size the brush. Each stroke is one
// undo step. (mesh_tool.h; the brushes are EditMesh_Brush in engine/editmesh.h)
#include "addons/mesh_tool/mesh_tool.h"
#include "ui/nk_palette.h"
#include "engine/draw3d.h"
#include "engine/render.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
    bool      on_surface;         // the brush is over the mesh
    Vector3   world, normal;      // where, and the surface's normal there (world)
    EditMesh *before;             // the mesh when the stroke started
    char      ref[128];           // the stroke's mesh
} sc;

static const char *const brush_names[EDITMESH_BRUSH_COUNT] = { "Raise", "Lower", "Smooth", "Flatten", "Pinch", "Paint" };

const char *MeshTool_BrushName(int mode) { return mode >= 0 && mode < EDITMESH_BRUSH_COUNT ? brush_names[mode] : "?"; }

bool MeshTool_SculptStroking(void) { return sc.before != NULL; }

void MeshTool_BrushResize(float factor) {
    mt.brush_radius = Clamp(mt.brush_radius * factor, 0.01f, 1000.0f);
}

static void end_stroke(void) {
    if (!sc.before) return;
    EditMesh *before = sc.before;
    sc.before = NULL;
    OpenMesh *o = MeshTool_Open(sc.ref);
    if (o) {
        char label[48];
        snprintf(label, sizeof label, "Mesh: %s brush", MeshTool_BrushName(mt.brush));
        MeshTool_Record(o, before, label);
    } else EditMesh_Free(before);
}

void MeshTool_SculptReset(void) {
    end_stroke();
    sc.on_surface = false;
}

static Ray local_ray(Ray r, Matrix inv) {
    Vector3 o = Vector3Transform(r.position, inv);
    Vector3 d = Vector3Subtract(Vector3Transform(Vector3Add(r.position, r.direction), inv), o);
    return (Ray){ o, d };
}

// How much the matrix scales lengths (on average)
static float matrix_scale(Matrix M) {
    float x = Vector3Length((Vector3){ M.m0, M.m1, M.m2 }), y = Vector3Length((Vector3){ M.m4, M.m5, M.m6 });
    float z = Vector3Length((Vector3){ M.m8, M.m9, M.m10 });
    float s = (x + y + z) / 3.0f;
    return s > 1e-6f ? s : 1.0f;
}

void MeshTool_SculptFrame(const AddonView *v, OpenMesh *o, Matrix M) {
    EditMesh *mesh = o->mesh;
    Matrix inv = MatrixInvert(M);
    sc.on_surface = false;
    bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    if (!down || strcmp(sc.ref, o->ref) != 0) end_stroke();
    if (!v->hovered || v->busy) return;
    Ray lr = local_ray(v->mouse_ray, inv);
    float t;
    int f = EditMesh_RayFace(mesh, lr, &t);
    if (f < 0) return;
    Vector3 hit = Vector3Add(lr.position, Vector3Scale(lr.direction, t));
    Vector3 ln = EditMesh_FaceNormal(mesh, f);
    sc.on_surface = true;
    sc.world = Vector3Transform(hit, M);
    Vector3 wn = Vector3Subtract(Vector3Transform(Vector3Add(hit, ln), M), sc.world);
    sc.normal = Vector3LengthSqr(wn) > 1e-12f ? Vector3Normalize(wn) : (Vector3){ 0, 1, 0 };
    if (!down) return;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !sc.before) {
        sc.before = EditMesh_Copy(mesh);
        snprintf(sc.ref, sizeof sc.ref, "%s", o->ref);
    }
    if (!sc.before) return;                                   // pressed off the mesh: no stroke
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    int mode = mt.brush;
    if (shift) mode = EDITMESH_BRUSH_SMOOTH;
    else if (ctrl && mode == EDITMESH_BRUSH_RAISE) mode = EDITMESH_BRUSH_LOWER;
    else if (ctrl && mode == EDITMESH_BRUSH_LOWER) mode = EDITMESH_BRUSH_RAISE;
    float dt = GetFrameTime();
    if (dt <= 0 || dt > 0.1f) dt = 1.0f / 60.0f;
    float scale = matrix_scale(M), radius = mt.brush_radius / scale;
    EditMeshBrush b = { mode, hit, ln, radius, 0, mt.brush_hardness, mt.brush_color };
    if (mode == EDITMESH_BRUSH_RAISE || mode == EDITMESH_BRUSH_LOWER)
        b.strength = mt.brush_strength * radius * dt;          // full strength: a radius a second
    else
        b.strength = fminf(1.0f, mt.brush_strength * dt * 8.0f);
    if (EditMesh_Brush(mesh, &b) > 0) MeshTool_Changed(o);
}

void MeshTool_SculptDraw(const AddonView *v, OpenMesh *o, Matrix M) {
    (void)o; (void)M;
    if (!sc.on_surface) return;
    Vector3 n = sc.normal;
    Vector3 a = fabsf(n.y) < 0.9f ? (Vector3){ 0, 1, 0 } : (Vector3){ 1, 0, 0 };
    Vector3 u = Vector3Normalize(Vector3CrossProduct(a, n)), w = Vector3CrossProduct(n, u);
    Vector3 c = Vector3Add(sc.world, Vector3Scale(n, 0.002f * Vector3Distance(v->camera.position, sc.world)));
    Color col = mt.brush == EDITMESH_BRUSH_PAINT ? mt.brush_color : Pal_Raylib(Pal()->text);
    col.a = 255;
    for (int ring = 0; ring < 2; ring++) {
        float r = ring == 0 ? mt.brush_radius : mt.brush_radius * Clamp(mt.brush_hardness, 0.02f, 1.0f);
        Color k = ring == 0 ? col : (Color){ col.r, col.g, col.b, 140 };
        for (int i = 0; i < 48; i++) {
            float t0 = 2 * PI * (float)i / 48, t1 = 2 * PI * (float)(i + 1) / 48;
            Vector3 p0 = Vector3Add(c, Vector3Add(Vector3Scale(u, cosf(t0) * r), Vector3Scale(w, sinf(t0) * r)));
            Vector3 p1 = Vector3Add(c, Vector3Add(Vector3Scale(u, cosf(t1) * r), Vector3Scale(w, sinf(t1) * r)));
            Draw3D_Line(p0, p1, k);
        }
    }
    Draw3D_Line(c, Vector3Add(c, Vector3Scale(n, mt.brush_radius * 0.5f)), col);
}
