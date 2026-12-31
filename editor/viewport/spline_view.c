#include "app/editor.h"
#include "ui/nk_palette.h"
#include "engine/draw3d.h"
#include "engine/render.h"
#include "engine/spline.h"
#include "engine/splinemesh.h"
#include <raymath.h>
#include <math.h>
#include <string.h>

// Splines in the viewport (engine/spline.h). A Spline entity's curve is drawn (orange when it is
// selected, a thinner line for the others that have 'show' on), with a handle at every point:
//   click a point        selects it; its handles show (the curve leaves along one and arrives along the other)
//   drag a point         moves it along the ground (over the terrain, else at its own height); Shift lifts it
//   drag a handle        bends the curve there (the other handle mirrors it)
//   Ctrl+click the curve adds a point where you clicked; Ctrl+click elsewhere adds one at the end
//   Delete               removes the selected point (when the mouse is over the view)
// Click the curve itself to select its entity. A drag is one undo step.

#define PICK_PIXELS 11.0f
static Entity edit_entity;
static int    sel_point = -1;
typedef enum { DRAG_NONE, DRAG_POINT, DRAG_HANDLE_OUT, DRAG_HANDLE_IN } DragKind;
static DragKind drag;
static float  drag_height;                  // how far above the ground the point was grabbed
static Camera3D cam_now;
static Rectangle view;
static bool   have_view;

static Color ORANGE_SEL = { 255, 170, 40, 255 }, ORANGE_DIM = { 200, 130, 40, 150 }, HANDLE = { 120, 200, 255, 255 };

static ComponentId spline_id(void) { return ed.world ? World_FindComponent(ed.world, "Spline") : COMPONENT_NONE; }

static CSpline *spline_of(Entity e) {
    ComponentId id = spline_id();
    return id != COMPONENT_NONE && e && World_IsAlive(ed.world, e) ? World_GetRaw(ed.world, e, id) : NULL;
}

int SplineView_SelectedPoint(Entity e) { return e == edit_entity ? sel_point : -1; }
void SplineView_SelectPoint(Entity e, int i) { edit_entity = e; sel_point = i; }

static bool to_screen(Vector3 p, Vector2 *out) {
    if (!have_view) return false;
    Vector3 f = Vector3Subtract(cam_now.target, cam_now.position);
    if (Vector3DotProduct(Vector3Subtract(p, cam_now.position), f) <= 0.05f) return false;
    *out = GetWorldToScreenEx(p, cam_now, (int)view.width, (int)view.height);
    return true;
}

static Vector2 mouse_in_view(void) {
    Vector2 m = GetMousePosition();
    return (Vector2){ m.x - view.x, m.y - view.y };
}

static float world_size_for_pixels(Vector3 p, float pixels) {       // how long that many pixels are, at p
    float dist = Vector3Distance(cam_now.position, p);
    return pixels * 2.0f * tanf(cam_now.fovy * 0.5f * DEG2RAD) * dist / fmaxf(view.height, 1.0f);
}

static void to_local(Matrix world, Vector3 w, Vector3 *local) { *local = Vector3Transform(w, MatrixInvert(world)); }

// ---------- Drawing ----------

static void draw_one(Entity e, bool selected) {
    CSpline w;
    Matrix m;
    if (!Spline_ToWorld(ed.world, e, &w, &m) || w.count < 1) return;
    SplineLine line;
    if (!SplineLine_Build(&line, &w, 0.5f)) return;
    Color c = selected ? ORANGE_SEL : ORANGE_DIM;
    for (int i = 0; i + 1 < line.n; i++) Draw3D_Line(line.pos[i], line.pos[i + 1], c);
    SplineLine_Free(&line);
    bool mine = selected && e == edit_entity;
    for (int i = 0; i < w.count; i++) {
        float r = world_size_for_pixels(w.points[i], selected ? 6.0f : 3.5f);
        Color pc = i == 0 ? Pal_Raylib(Pal()->green) : i == w.count - 1 && !w.closed ? Pal_Raylib(Pal()->red) : c;
        if (mine && i == sel_point) pc = Pal_Raylib(Pal()->yellow);
        Draw3D_Sphere(w.points[i], r, pc);
        if (mine && i == sel_point && !w.corner[i]) {
            Vector3 h = Spline_Handle(&w, i);
            Vector3 out = Vector3Add(w.points[i], h), in = Vector3Subtract(w.points[i], h);
            Draw3D_Line(in, out, HANDLE);
            float hr = world_size_for_pixels(out, 5.0f);
            Draw3D_Sphere(out, hr, HANDLE);
            Draw3D_Sphere(in, hr, HANDLE);
        }
    }
}

void SplineView_Draw(void) {
    ComponentId id = spline_id();
    if (id == COMPONENT_NONE) return;
    bool cleared = false;
    for (Query q = World_Query(ed.world, &id, 1); Query_Next(&q);) {
        const CSpline *s = q.data[0];
        bool selected = Selection_Has(q.entity);
        if (!selected && !s->show) continue;
        if (!cleared) { Render_ClearDepth(); cleared = true; }       // curves and points show through the walls built on them
        draw_one(q.entity, selected);
    }
}

// ---------- Picking ----------

// The entity whose curve is under the mouse (within a few pixels), or none
Entity SplineView_PickCurve(void) {
    ComponentId id = spline_id();
    if (id == COMPONENT_NONE || !have_view) return ENTITY_NULL;
    Vector2 m = mouse_in_view();
    Entity best = ENTITY_NULL;
    float best_d = 8.0f;
    for (Query q = World_Query(ed.world, &id, 1); Query_Next(&q);) {
        CSpline w;
        if (!Spline_ToWorld(ed.world, q.entity, &w, NULL) || w.count < 1) continue;
        SplineLine line;
        if (!SplineLine_Build(&line, &w, 1.0f)) continue;
        Vector2 prev = { 0 };
        bool have_prev = false;
        for (int i = 0; i < line.n; i++) {
            Vector2 s;
            if (!to_screen(line.pos[i], &s)) { have_prev = false; continue; }
            if (have_prev) {
                Vector2 e = Vector2Subtract(s, prev);
                float len2 = e.x * e.x + e.y * e.y;
                float t = len2 > 1e-6f ? Clamp(((m.x - prev.x) * e.x + (m.y - prev.y) * e.y) / len2, 0, 1) : 0;
                float d = Vector2Distance(m, (Vector2){ prev.x + e.x * t, prev.y + e.y * t });
                if (d < best_d) { best_d = d; best = q.entity; }
            }
            prev = s;
            have_prev = true;
        }
        SplineLine_Free(&line);
    }
    return best;
}

// ---------- Editing ----------

static bool ground_under_mouse(Ray ray, Vector3 *hit) {
    return ed.terrain && Terrain_Raycast(ed.terrain, ray, 8000.0f, hit);
}

static bool plane_hit(Ray ray, Vector3 origin, Vector3 normal, Vector3 *hit) {
    float den = Vector3DotProduct(normal, ray.direction);
    if (fabsf(den) < 1e-5f) return false;
    float t = Vector3DotProduct(Vector3Subtract(origin, ray.position), normal) / den;
    if (t < 0) return false;
    *hit = Vector3Add(ray.position, Vector3Scale(ray.direction, t));
    return true;
}

// Where a dragged thing at 'from' goes for this mouse ray: along the ground, or (Shift) straight up and down
static Vector3 drag_target(Ray ray, Vector3 from, bool lift, bool follow_ground) {
    Vector3 hit;
    if (lift) {
        Vector3 f = Vector3Subtract(cam_now.target, cam_now.position);
        Vector3 n = Vector3Normalize((Vector3){ f.x, 0, f.z });
        if (plane_hit(ray, from, n, &hit)) return (Vector3){ from.x, hit.y, from.z };
        return from;
    }
    if (follow_ground && ground_under_mouse(ray, &hit)) return (Vector3){ hit.x, hit.y + drag_height, hit.z };
    if (plane_hit(ray, from, (Vector3){ 0, 1, 0 }, &hit)) return hit;
    return from;
}

static void finish_change(Entity e, const CSpline *before) {
    ComponentId id = spline_id();
    CSpline *s = spline_of(e);
    if (s) History_Values(e, id, before, s, sizeof *s);
}

// The handle currently in effect as a world point (out: ahead of the point, else behind it)
static Vector3 handle_point(const CSpline *w, int i, bool out) {
    Vector3 h = Spline_Handle(w, i);
    return out ? Vector3Add(w->points[i], h) : Vector3Subtract(w->points[i], h);
}

static bool pick_point(const CSpline *w, bool handles, int *point, DragKind *kind) {
    Vector2 m = mouse_in_view();
    float best = PICK_PIXELS;
    bool found = false;
    for (int i = 0; i < w->count; i++) {
        Vector2 s;
        if (to_screen(w->points[i], &s)) {
            float d = Vector2Distance(m, s);
            if (d < best) { best = d; *point = i; *kind = DRAG_POINT; found = true; }
        }
        if (handles && i == sel_point && !w->corner[i]) {                    // the selected point's handles win a tie
            for (int k = 0; k < 2; k++) {
                if (to_screen(handle_point(w, i, k == 0), &s)) {
                    float d = Vector2Distance(m, s) - 2.0f;
                    if (d < best) { best = d; *point = i; *kind = k == 0 ? DRAG_HANDLE_OUT : DRAG_HANDLE_IN; found = true; }
                }
            }
        }
    }
    return found;
}

static void drag_frame(Ray ray) {
    CSpline *s = spline_of(edit_entity);
    if (!s || sel_point < 0 || sel_point >= s->count || !IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        if (drag != DRAG_NONE) { History_End(); Editor_MarkDirty(); }
        drag = DRAG_NONE;
        return;
    }
    bool lift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    Matrix m = Scene_WorldMatrix(ed.world, edit_entity);
    CSpline before = *s;
    if (drag == DRAG_POINT) {
        Vector3 cur = Vector3Transform(s->points[sel_point], m);
        Vector3 target = drag_target(ray, cur, lift, true);
        if (lift && ed.terrain) drag_height = target.y - Terrain_HeightAt(ed.terrain, target.x, target.z);
        Vector3 local;
        to_local(m, target, &local);
        s->points[sel_point] = local;
    } else {
        bool out = drag == DRAG_HANDLE_OUT;
        Vector3 p_world = Vector3Transform(s->points[sel_point], m);
        Vector3 h_world = Vector3Transform(Vector3Add(s->points[sel_point], Spline_Handle(s, sel_point)), m);
        Vector3 from = out ? h_world : Vector3Subtract(p_world, Vector3Subtract(h_world, p_world));
        Vector3 target = drag_target(ray, from, lift, false);
        Vector3 local;
        to_local(m, target, &local);
        Vector3 h = Vector3Subtract(local, s->points[sel_point]);
        s->handles[sel_point] = out ? h : Vector3Negate(h);
        if (Vector3Length(s->handles[sel_point]) < 0.02f) s->handles[sel_point] = (Vector3){ 0.02f, 0, 0 };   // zero would mean automatic
    }
    finish_change(edit_entity, &before);
}

static bool ctrl_down(void) { return IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL); }

bool SplineView_Frame(Camera3D cam, Ray ray, bool usable) {
    cam_now = cam;
    have_view = Viewport_ScreenRect(&view);
    Entity primary = Selection_Primary();
    if (drag != DRAG_NONE) {
        drag_frame(ray);
        return true;
    }
    if (primary != edit_entity) { edit_entity = primary; sel_point = -1; }
    CSpline *s = spline_of(primary);
    if (!s || !usable || !have_view || !IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) return false;
    CSpline w;
    Matrix m;
    if (!Spline_ToWorld(ed.world, primary, &w, &m)) return false;

    int point = -1;
    DragKind kind = DRAG_NONE;
    if (pick_point(&w, true, &point, &kind)) {
        sel_point = point;
        drag = kind;
        Vector3 g = w.points[point];
        drag_height = ed.terrain ? g.y - Terrain_HeightAt(ed.terrain, g.x, g.z) : 0;
        if (kind != DRAG_POINT) drag_height = 0;
        History_Begin(kind == DRAG_POINT ? "Move spline point" : "Bend spline");
        return true;
    }
    if (!ctrl_down()) return false;

    // Ctrl+click: a point on the curve, or one more at the end
    Entity hit_entity = Scene_Pick(ed.world, ed.models, ray, NULL);
    if (hit_entity && hit_entity != primary) return false;       // the click was for something else
    CSpline before = *s;
    if (SplineView_PickCurve() == primary && s->count >= 2) {
        Vector3 on_curve;
        if (!ground_under_mouse(ray, &on_curve)) on_curve = Vector3Add(ray.position, Vector3Scale(ray.direction, Vector3Distance(ray.position, w.points[0])));
        // the nearest point on the curve to the mouse ray: found among its samples
        SplineLine line;
        if (!SplineLine_Build(&line, &w, 0.25f)) return false;
        Vector2 mv = mouse_in_view();
        float best = 1e30f;
        Vector3 at = w.points[0];
        for (int i = 0; i < line.n; i++) {
            Vector2 sc;
            if (!to_screen(line.pos[i], &sc)) continue;
            float d = Vector2Distance(mv, sc);
            if (d < best) { best = d; at = line.pos[i]; }
        }
        SplineLine_Free(&line);
        History_Begin("Add spline point");
        int index = SplineData_InsertNear(s, Vector3Transform(at, MatrixInvert(m)));
        if (index >= 0) { sel_point = index; finish_change(primary, &before); Editor_MarkDirty(); }
        History_End();
        return true;
    }
    Vector3 ground;
    if (!ground_under_mouse(ray, &ground)) {
        Vector3 base = s->count > 0 ? Vector3Transform(s->points[s->count - 1], m) : Scene_WorldPosition(ed.world, primary);
        if (!plane_hit(ray, base, (Vector3){ 0, 1, 0 }, &ground)) return true;
    }
    History_Begin("Add spline point");
    Vector3 local;
    to_local(m, ground, &local);
    if (SplineData_Insert(s, s->count, local)) { sel_point = s->count - 1; finish_change(primary, &before); Editor_MarkDirty(); }
    History_End();
    return true;
}

bool SplineView_DeleteSelectedPoint(void) {
    if (!Viewport_Hovered() || sel_point < 0) return false;
    Entity e = Selection_Primary();
    CSpline *s = spline_of(e);
    if (!s || e != edit_entity || sel_point >= s->count) return false;
    CSpline before = *s;
    History_Begin("Remove spline point");
    if (SplineData_Remove(s, sel_point)) {
        finish_change(e, &before);
        if (sel_point >= s->count) sel_point = s->count - 1;
        Editor_MarkDirty();
    }
    History_End();
    return true;
}

Entity SplineView_Selected(void) { Entity e = Selection_Primary(); return spline_of(e) ? e : ENTITY_NULL; }
