// The mesh tool in the 3D view: picking vertices, edges and faces, box selection, and the
// move / rotate / scale handles on the selection (mesh_tool.h)
#include "addons/mesh_tool/mesh_tool.h"
#include "engine/draw3d.h"
#include "engine/render.h"
#include <raymath.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PICK_PX 10.0f

typedef enum { DRAG_NONE, DRAG_PRESS, DRAG_HANDLE } DragState;

static struct {
    DragState state;
    Vector2   press;              // where the button went down (view pixels)
    int       axis;               // 0 1 2 (3: scale all)
    int       mode;               // 0 move 1 rotate 2 scale
    float     start;              // the axis parameter or angle at the press
    Vector3   start_vec;          // rotate: from the pivot to the press, in the plane
    Vector3   pivot;              // world
    EditMesh *before;             // the mesh at the press
    int      *verts; int nv;      // what moves
    int       hover_axis;         // -1: none
} drag = { .hover_axis = -1 };

void MeshTool_ViewReset(void) {
    EditMesh_Free(drag.before);
    free(drag.verts);
    memset(&drag, 0, sizeof drag);
    drag.hover_axis = -1;
}

static const Vector3 AXES[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
static const Color AXIS_COLORS[3] = { { 230, 70, 70, 255 }, { 90, 210, 90, 255 }, { 80, 130, 240, 255 } };

static bool to_screen(const AddonView *v, Vector3 p, Vector2 *out) {
    Vector3 fwd = Vector3Subtract(v->camera.target, v->camera.position);
    if (Vector3DotProduct(Vector3Subtract(p, v->camera.position), fwd) <= 0) return false;
    *out = GetWorldToScreenEx(p, v->camera, (int)v->width, (int)v->height);
    return true;
}

static float seg_dist(Vector2 p, Vector2 a, Vector2 b) {
    Vector2 ab = Vector2Subtract(b, a);
    float l2 = Vector2LengthSqr(ab);
    float t = l2 > 0 ? Clamp(Vector2DotProduct(Vector2Subtract(p, a), ab) / l2, 0, 1) : 0;
    return Vector2Distance(p, Vector2Add(a, Vector2Scale(ab, t)));
}

static Ray local_ray(Ray r, Matrix inv) {
    Vector3 o = Vector3Transform(r.position, inv);
    Vector3 d = Vector3Subtract(Vector3Transform(Vector3Add(r.position, r.direction), inv), o);
    return (Ray){ o, d };
}

// Whether a world point is hidden behind a face of the mesh, seen from the camera
static bool hidden(const AddonView *v, const EditMesh *mesh, Matrix M, Matrix inv, Vector3 world) {
    Vector3 eye = v->camera.position, d = Vector3Subtract(world, eye);
    float len = Vector3Length(d);
    if (len < 1e-4f) return false;
    Ray lr = local_ray((Ray){ eye, Vector3Scale(d, 1.0f / len) }, inv);
    float t;
    if (EditMesh_RayFace(mesh, lr, &t) < 0) return false;
    Vector3 hit = Vector3Transform(Vector3Add(lr.position, Vector3Scale(lr.direction, t)), M);
    return Vector3Distance(eye, hit) < len - 0.01f * len - 1e-3f;
}

// ---------- Selection ----------

static int find_int(const int *a, int n, int v) { for (int i = 0; i < n; i++) if (a[i] == v) return i; return -1; }
static int find_edge(EMEdge e) { for (int i = 0; i < mt.ne; i++) if (mt.edges[i].a == e.a && mt.edges[i].b == e.b) return i; return -1; }

static void toggle_int(int *a, int *n, int v, bool add_only) {
    int at = find_int(a, *n, v);
    if (at >= 0) { if (!add_only) a[at] = a[--*n]; return; }
    if (*n < MT_MAX_SEL) a[(*n)++] = v;
}
static void toggle_edge(EMEdge e, bool add_only) {
    int at = find_edge(e);
    if (at >= 0) { if (!add_only) mt.edges[at] = mt.edges[--mt.ne]; return; }
    if (mt.ne < MT_MAX_SEL) mt.edges[mt.ne++] = e;
}

static void click_pick(const AddonView *v, const EditMesh *mesh, Matrix M, bool shift) {
    Matrix inv = MatrixInvert(M);
    if (!shift) MeshTool_ClearSelection();
    if (mt.mode == MT_FACE) {
        int f = EditMesh_RayFace(mesh, local_ray(v->mouse_ray, inv), NULL);
        if (f >= 0) toggle_int(mt.faces, &mt.nf, f, false);
    } else if (mt.mode == MT_VERTEX) {
        int best = -1;
        float best_d = PICK_PX;
        for (int i = 0; i < mesh->vert_count; i++) {
            Vector3 w = Vector3Transform(mesh->verts[i], M);
            Vector2 s;
            if (!to_screen(v, w, &s)) continue;
            float d = Vector2Distance(s, v->mouse);
            if (d < best_d && !hidden(v, mesh, M, inv, w)) { best_d = d; best = i; }
        }
        if (best >= 0) toggle_int(mt.verts, &mt.nv, best, false);
    } else if (mt.mode == MT_EDGE) {
        EMEdge *e;
        int n = EditMesh_Edges(mesh, &e), best = -1;
        float best_d = PICK_PX;
        for (int i = 0; i < n; i++) {
            Vector3 a = Vector3Transform(mesh->verts[e[i].a], M), b = Vector3Transform(mesh->verts[e[i].b], M);
            Vector2 sa, sb;
            if (!to_screen(v, a, &sa) || !to_screen(v, b, &sb)) continue;
            float d = seg_dist(v->mouse, sa, sb);
            if (d < best_d && !hidden(v, mesh, M, inv, Vector3Scale(Vector3Add(a, b), 0.5f))) { best_d = d; best = i; }
        }
        if (best >= 0) toggle_edge(e[best], false);
        free(e);
    }
}

static bool in_box(Vector2 p, Vector2 a, Vector2 b) {
    return p.x >= fminf(a.x, b.x) && p.x <= fmaxf(a.x, b.x) && p.y >= fminf(a.y, b.y) && p.y <= fmaxf(a.y, b.y);
}

static void box_pick(const AddonView *v, const EditMesh *mesh, Matrix M, bool shift) {
    if (!shift) MeshTool_ClearSelection();
    Vector2 a = drag.press, b = v->mouse, s;
    if (mt.mode == MT_VERTEX) {
        for (int i = 0; i < mesh->vert_count; i++)
            if (to_screen(v, Vector3Transform(mesh->verts[i], M), &s) && in_box(s, a, b)) toggle_int(mt.verts, &mt.nv, i, true);
    } else if (mt.mode == MT_FACE) {
        for (int f = 0; f < mesh->face_count; f++)
            if (to_screen(v, Vector3Transform(EditMesh_FaceCenter(mesh, f), M), &s) && in_box(s, a, b)) toggle_int(mt.faces, &mt.nf, f, true);
    } else if (mt.mode == MT_EDGE) {
        EMEdge *e;
        int n = EditMesh_Edges(mesh, &e);
        for (int i = 0; i < n; i++) {
            Vector3 mid = Vector3Scale(Vector3Add(mesh->verts[e[i].a], mesh->verts[e[i].b]), 0.5f);
            if (to_screen(v, Vector3Transform(mid, M), &s) && in_box(s, a, b)) toggle_edge(e[i], true);
        }
        free(e);
    }
}

// ---------- Handles ----------

static bool pivot_of(const EditMesh *mesh, Matrix M, Vector3 *out) {
    int *verts, n = MeshTool_SelectedVerts(&verts);
    Vector3 c = { 0 };
    for (int i = 0; i < n; i++) c = Vector3Add(c, Vector3Transform(mesh->verts[verts[i]], M));
    free(verts);
    if (!n) return false;
    *out = Vector3Scale(c, 1.0f / (float)n);
    return true;
}

static float handle_len(const AddonView *v, Vector3 pivot) { return Vector3Distance(v->camera.position, pivot) * 0.16f; }

static void ring_point(Vector3 c, int axis, float r, float a, Vector3 *out) {
    Vector3 u = AXES[(axis + 1) % 3], w = AXES[(axis + 2) % 3];
    *out = Vector3Add(c, Vector3Add(Vector3Scale(u, cosf(a) * r), Vector3Scale(w, sinf(a) * r)));
}

// The handle under the mouse: 0..2 an axis, 3 the centre (scale all), -1 none
static int handle_at(const AddonView *v, Vector3 pivot, int mode) {
    float L = handle_len(v, pivot);
    Vector2 sp, s2;
    if (!to_screen(v, pivot, &sp)) return -1;
    if (mode == 2 && Vector2Distance(sp, v->mouse) < 9) return 3;
    int best = -1;
    float best_d = 8;
    for (int a = 0; a < 3; a++) {
        if (mode == 1) {
            Vector3 p0, p1;
            for (int k = 0; k < 48; k++) {
                ring_point(pivot, a, L, 2 * PI * (float)k / 48, &p0);
                ring_point(pivot, a, L, 2 * PI * (float)(k + 1) / 48, &p1);
                Vector2 s0, s1;
                if (!to_screen(v, p0, &s0) || !to_screen(v, p1, &s1)) continue;
                float d = seg_dist(v->mouse, s0, s1);
                if (d < best_d) { best_d = d; best = a; }
            }
        } else if (to_screen(v, Vector3Add(pivot, Vector3Scale(AXES[a], L)), &s2)) {
            float d = seg_dist(v->mouse, sp, s2);
            if (d < best_d) { best_d = d; best = a; }
        }
    }
    return best;
}

// Where the mouse ray passes closest to the line pivot + s * axis
static float axis_param(Ray r, Vector3 p, Vector3 a) {
    Vector3 w0 = Vector3Subtract(p, r.position);
    float b = Vector3DotProduct(a, r.direction), c = Vector3DotProduct(r.direction, r.direction);
    float d = Vector3DotProduct(a, w0), e = Vector3DotProduct(r.direction, w0);
    float den = c - b * b;
    return fabsf(den) < 1e-8f ? 0 : (b * e - c * d) / den;
}

static bool plane_vec(Ray r, Vector3 p, Vector3 n, Vector3 *out) {
    float den = Vector3DotProduct(r.direction, n);
    if (fabsf(den) < 1e-6f) return false;
    float t = Vector3DotProduct(Vector3Subtract(p, r.position), n) / den;
    *out = Vector3Subtract(Vector3Add(r.position, Vector3Scale(r.direction, t)), p);
    return true;
}

static float snap(float v, float step, bool on) { return on && step > 0 ? roundf(v / step) * step : v; }

// The world-space change the drag makes now
static Matrix drag_matrix(const AddonView *v, bool snapping) {
    Vector3 p = drag.pivot;
    Matrix W = MatrixIdentity();
    if (drag.mode == 0) {
        float s = axis_param(v->mouse_ray, p, AXES[drag.axis]) - drag.start;
        Vector3 d = Vector3Scale(AXES[drag.axis], snap(s, mt.snap, snapping));
        return MatrixTranslate(d.x, d.y, d.z);
    }
    if (drag.mode == 1) {
        Vector3 now;
        if (!plane_vec(v->mouse_ray, p, AXES[drag.axis], &now) || Vector3LengthSqr(now) < 1e-10f) return W;
        Vector3 a = Vector3Normalize(drag.start_vec), b = Vector3Normalize(now);
        float ang = atan2f(Vector3DotProduct(Vector3CrossProduct(a, b), AXES[drag.axis]), Vector3DotProduct(a, b));
        ang = snap(ang, 15.0f * DEG2RAD, snapping);
        W = MatrixRotate(AXES[drag.axis], ang);
    } else {
        float k;
        if (drag.axis == 3) k = 1.0f + (v->mouse.x - drag.press.x - (v->mouse.y - drag.press.y)) * 0.01f;
        else k = drag.start != 0 ? axis_param(v->mouse_ray, p, AXES[drag.axis]) / drag.start : 1.0f;
        k = snap(k, 0.1f, snapping);
        if (fabsf(k) < 0.001f) k = 0.001f;
        Vector3 s = { 1, 1, 1 };
        if (drag.axis == 3) s = (Vector3){ k, k, k };
        else if (drag.axis == 0) s.x = k; else if (drag.axis == 1) s.y = k; else s.z = k;
        W = MatrixScale(s.x, s.y, s.z);
    }
    return MatrixMultiply(MatrixMultiply(MatrixTranslate(-p.x, -p.y, -p.z), W), MatrixTranslate(p.x, p.y, p.z));
}

// ---------- The tool ----------

// ---------- Cut ----------

// Where a cut click would go: a vertex, or a point on an edge
static struct { int kind; int vertex; EMEdge edge; float t; Vector3 world; } cut_hover;   // kind 0 none 1 vertex 2 edge

void MeshTool_SetCutting(bool on) {
    mt.cutting = on;
    mt.cut_last = -1;
    cut_hover.kind = 0;
    if (on) MeshTool_ClearSelection();
}

// The parameter on segment a-b closest to the ray
static float ray_segment_t(Ray r, Vector3 a, Vector3 b) {
    Vector3 u = Vector3Subtract(b, a), v = r.direction, w = Vector3Subtract(a, r.position);
    float uu = Vector3DotProduct(u, u), uv = Vector3DotProduct(u, v), vv = Vector3DotProduct(v, v);
    float uw = Vector3DotProduct(u, w), vw = Vector3DotProduct(v, w), den = uu * vv - uv * uv;
    if (uu < 1e-12f || fabsf(den) < 1e-12f) return 0.5f;
    return Clamp((uv * vw - vv * uw) / den, 0, 1);
}

static void cut_find(const AddonView *v, const EditMesh *mesh, Matrix M) {
    Matrix inv = MatrixInvert(M);
    cut_hover.kind = 0;
    float best_d = PICK_PX;
    for (int i = 0; i < mesh->vert_count; i++) {
        Vector3 w = Vector3Transform(mesh->verts[i], M);
        Vector2 s;
        if (!to_screen(v, w, &s)) continue;
        float d = Vector2Distance(s, v->mouse);
        if (d < best_d && !hidden(v, mesh, M, inv, w)) { best_d = d; cut_hover.kind = 1; cut_hover.vertex = i; cut_hover.world = w; }
    }
    if (cut_hover.kind) return;
    EMEdge *e;
    int n = EditMesh_Edges(mesh, &e);
    best_d = PICK_PX;
    for (int i = 0; i < n; i++) {
        Vector3 a = Vector3Transform(mesh->verts[e[i].a], M), b = Vector3Transform(mesh->verts[e[i].b], M);
        Vector2 sa, sb;
        if (!to_screen(v, a, &sa) || !to_screen(v, b, &sb)) continue;
        float d = seg_dist(v->mouse, sa, sb);
        if (d >= best_d) continue;
        float t = ray_segment_t(v->mouse_ray, a, b);
        if (mt.snap > 0 && (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL))) {
            float len = Vector3Distance(a, b);                // Ctrl: whole snap steps along the edge
            if (len > 1e-6f) t = Clamp(roundf(t * len / mt.snap) * mt.snap / len, 0, 1);
        }
        Vector3 p = Vector3Lerp(a, b, t);
        if (hidden(v, mesh, M, inv, p)) continue;
        best_d = d;
        cut_hover.kind = 2; cut_hover.vertex = -1; cut_hover.edge = e[i]; cut_hover.t = t; cut_hover.world = p;
    }
    free(e);
    if (cut_hover.kind == 2 && (cut_hover.t < 1e-4f || cut_hover.t > 1 - 1e-4f)) {   // an end: that vertex
        cut_hover.vertex = cut_hover.t < 0.5f ? cut_hover.edge.a : cut_hover.edge.b;
        cut_hover.kind = 1;
    }
}

static void cut_frame(const AddonView *v, OpenMesh *o, Matrix M) {
    EditMesh *mesh = o->mesh;
    if (mt.cut_last >= mesh->vert_count) mt.cut_last = -1;   // undone under us
    if (!v->hovered || v->busy) { cut_hover.kind = 0; return; }
    cut_find(v, mesh, M);
    if (!IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || !cut_hover.kind) return;
    EditMesh *before = EditMesh_Copy(mesh);
    int at = cut_hover.kind == 1 ? cut_hover.vertex : EditMesh_SplitEdge(mesh, cut_hover.edge, cut_hover.t);
    if (at < 0) { EditMesh_Free(before); return; }
    if (mt.cut_last >= 0 && mt.cut_last != at) {
        int pair[2] = { mt.cut_last, at };
        EditMesh_ConnectVertices(mesh, pair, 2);                // nothing if they share no face: a new start
    }
    mt.cut_last = at < mesh->vert_count ? at : -1;
    MeshTool_Record(o, before, "Mesh: cut");
    cut_hover.kind = 0;
}

void MeshTool_ViewFrame(const AddonView *v) {
    OpenMesh *o = MeshTool_Target();
    if (!o) { MeshTool_ViewReset(); return; }
    EditMesh *mesh = o->mesh;
    Matrix M = MeshTool_TargetMatrix();
    if (mt.cutting) { cut_frame(v, o, M); return; }
    if (mt.mode == MT_SCULPT) { MeshTool_SculptFrame(v, o, M); return; }
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    Vector3 pivot;
    bool has_pivot = pivot_of(mesh, M, &pivot);
    int gmode = mt_api->gizmo_mode();

    if (drag.state == DRAG_HANDLE) {
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            EditMesh *before = drag.before;
            drag.before = NULL;
            static const char *labels[3] = { "Mesh: move", "Mesh: rotate", "Mesh: scale" };
            MeshTool_Record(o, before, labels[drag.mode]);
            free(drag.verts);
            drag.verts = NULL;
            drag.state = DRAG_NONE;
            return;
        }
        Matrix L = MatrixMultiply(MatrixMultiply(M, drag_matrix(v, ctrl)), MatrixInvert(M));
        for (int i = 0; i < drag.nv; i++)
            mesh->verts[drag.verts[i]] = Vector3Transform(drag.before->verts[drag.verts[i]], L);
        mesh->version++;
        MeshTool_Changed(o);
        return;
    }
    if (drag.state == DRAG_PRESS) {
        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) return;
        drag.state = DRAG_NONE;
        if (Vector2Distance(drag.press, v->mouse) < 4) click_pick(v, mesh, M, shift);
        else box_pick(v, mesh, M, shift);
        return;
    }
    drag.hover_axis = has_pivot && v->hovered && !v->busy ? handle_at(v, pivot, gmode) : -1;
    if (!v->hovered || v->busy || !IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) return;
    if (drag.hover_axis >= 0) {
        drag.state = DRAG_HANDLE;
        drag.mode = gmode;
        drag.axis = drag.hover_axis;
        drag.pivot = pivot;
        drag.press = v->mouse;
        drag.before = EditMesh_Copy(mesh);
        drag.nv = MeshTool_SelectedVerts(&drag.verts);
        if (drag.axis < 3) drag.start = axis_param(v->mouse_ray, pivot, AXES[drag.axis]);
        if (drag.mode == 1 && drag.axis < 3 && !plane_vec(v->mouse_ray, pivot, AXES[drag.axis], &drag.start_vec)) drag.start_vec = AXES[(drag.axis + 1) % 3];
        if (!drag.before || !drag.nv) { MeshTool_ViewReset(); }
        return;
    }
    drag.state = DRAG_PRESS;
    drag.press = v->mouse;
}

static void line(Vector3 a, Vector3 b, Color c) { Draw3D_Line(a, b, c); }

void MeshTool_ViewDraw(const AddonView *v) {
    OpenMesh *o = MeshTool_Target();
    if (!o) return;
    const EditMesh *mesh = o->mesh;
    Matrix M = MeshTool_TargetMatrix();
    Vector3 eye = v->camera.position;
    // toward the eye a little, so lines on faces are not lost in them
    #define LIFT(p) Vector3Lerp((p), eye, 0.004f)
    EMEdge *e;
    int n = EditMesh_Edges(mesh, &e);
    Color wire = mt.mode == MT_SCULPT ? (Color){ 120, 200, 255, 70 } : (Color){ 120, 200, 255, 255 };
    for (int i = 0; i < n; i++)
        line(LIFT(Vector3Transform(mesh->verts[e[i].a], M)), LIFT(Vector3Transform(mesh->verts[e[i].b], M)), wire);
    free(e);
    if (mt.mode == MT_SCULPT) { MeshTool_SculptDraw(v, o, M); return; }
    RenderState saved = Render_GetState(), over = saved;
    over.depth_test = false;
    Render_SetState(over);
    Color sel = { 255, 170, 40, 255 };
    if (mt.cutting) {
        Vector3 last = { 0 };
        bool has_last = mt.cut_last >= 0 && mt.cut_last < mesh->vert_count;
        if (has_last) {
            last = Vector3Transform(mesh->verts[mt.cut_last], M);
            float s = Vector3Distance(eye, last) * 0.008f;
            Draw3D_Cube(last, (Vector3){ s, s, s }, sel);
        }
        if (cut_hover.kind) {
            float s = Vector3Distance(eye, cut_hover.world) * 0.008f;
            Draw3D_Cube(cut_hover.world, (Vector3){ s, s, s }, (Color){ 255, 255, 255, 255 });
            if (has_last) line(last, cut_hover.world, (Color){ 255, 255, 255, 255 });
        }
        Render_SetState(saved);
        return;
    }
    if (mt.mode == MT_VERTEX) {
        for (int i = 0; i < mesh->vert_count; i++) {
            Vector3 p = Vector3Transform(mesh->verts[i], M);
            float s = Vector3Distance(eye, p) * 0.006f;
            bool on = find_int(mt.verts, mt.nv, i) >= 0;
            Draw3D_Cube(p, (Vector3){ s, s, s }, on ? sel : (Color){ 40, 60, 90, 255 });
        }
    }
    for (int i = 0; i < mt.ne; i++)
        if (mt.edges[i].a < mesh->vert_count && mt.edges[i].b < mesh->vert_count) {
            Vector3 a = Vector3Transform(mesh->verts[mt.edges[i].a], M), b = Vector3Transform(mesh->verts[mt.edges[i].b], M);
            line(a, b, sel);
            line(Vector3Add(a, (Vector3){ 0, 0.003f, 0 }), Vector3Add(b, (Vector3){ 0, 0.003f, 0 }), sel);
        }
    for (int i = 0; i < mt.nf; i++) {
        int f = mt.faces[i];
        if (f >= mesh->face_count) continue;
        Vector3 c = Vector3Transform(EditMesh_FaceCenter(mesh, f), M);
        for (int k = 0; k < mesh->faces[f].count; k++) {
            Vector3 a = Vector3Transform(mesh->verts[EditMesh_FaceVertex(mesh, f, k)], M);
            Vector3 b = Vector3Transform(mesh->verts[EditMesh_FaceVertex(mesh, f, k + 1)], M);
            line(a, b, sel);
            line(Vector3Lerp(a, c, 0.06f), Vector3Lerp(b, c, 0.06f), sel);   // a second line just inside: thicker
        }
        float s = Vector3Distance(eye, c) * 0.006f;
        Draw3D_Cube(c, (Vector3){ s, s, s }, sel);
    }
    // the box being dragged
    if (drag.state == DRAG_PRESS && Vector2Distance(drag.press, v->mouse) >= 4) {
        Vector2 k[4] = { drag.press, { v->mouse.x, drag.press.y }, v->mouse, { drag.press.x, v->mouse.y } };
        Vector3 w[4];
        for (int i = 0; i < 4; i++) {
            Ray r = GetScreenToWorldRayEx(k[i], v->camera, (int)v->width, (int)v->height);
            w[i] = Vector3Add(r.position, Vector3Scale(r.direction, 0.5f));
        }
        for (int i = 0; i < 4; i++) line(w[i], w[(i + 1) % 4], (Color){ 255, 255, 255, 255 });
    }
    // the handles
    Vector3 pivot;
    if (drag.state == DRAG_HANDLE) pivot = drag.pivot;
    else if (!pivot_of(mesh, M, &pivot)) { Render_SetState(saved); return; }
    int mode = drag.state == DRAG_HANDLE ? drag.mode : mt_api->gizmo_mode();
    int lit = drag.state == DRAG_HANDLE ? drag.axis : drag.hover_axis;
    float L = handle_len(v, pivot);
    for (int a = 0; a < 3; a++) {
        Color c = a == lit ? (Color){ 255, 240, 120, 255 } : AXIS_COLORS[a];
        if (mode == 1) {
            Vector3 p0, p1;
            for (int k = 0; k < 48; k++) {
                ring_point(pivot, a, L, 2 * PI * (float)k / 48, &p0);
                ring_point(pivot, a, L, 2 * PI * (float)(k + 1) / 48, &p1);
                line(p0, p1, c);
            }
        } else {
            Vector3 end = Vector3Add(pivot, Vector3Scale(AXES[a], L));
            line(pivot, end, c);
            if (mode == 2) Draw3D_Cube(end, (Vector3){ L * 0.08f, L * 0.08f, L * 0.08f }, c);
            else Draw3D_Cylinder(Vector3Add(pivot, Vector3Scale(AXES[a], L * 0.82f)), end, L * 0.05f, 0, 10, c);
        }
    }
    if (mode == 2) Draw3D_Cube(pivot, (Vector3){ L * 0.1f, L * 0.1f, L * 0.1f }, lit == 3 ? (Color){ 255, 240, 120, 255 } : (Color){ 230, 230, 230, 255 });
    Render_SetState(saved);
    #undef LIFT
}
