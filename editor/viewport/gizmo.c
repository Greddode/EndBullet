#include "app/editor.h"
#include "ui/nk_palette.h"
#include "engine/draw3d.h"
#include "engine/render.h"
#include "app/prefs.h"
#include "viewport/snap.h"
#include <raymath.h>
#include <math.h>
#include <string.h>

// Move, rotate and scale handles on the primary selection; a drag changes every selected
// entity (each about its own centre for rotate and scale). Snapping (snap.h, the viewport's
// Snap button, Y) uses the steps in the prefs; Ctrl flips it for one drag. A snapping move
// draws its grid. Shift with the scale handles scales evenly. A whole drag is one
// undo step. W / E / R pick the mode (viewport.c).

#define MAX_DRAG 256

static GizmoMode mode;
static int  hot = -1, active = -1;       // axis 0..2 under the mouse / being dragged
static Vector3 origin;                   // the gizmo's centre in the world
static float size;                       // its length in metres (steady on screen)
static bool  flat;                       // a straight-on 2D view: x and y handles, the z ring
static float drag_start;                 // axis position or angle where the drag began
// The handles' centre and size when the drag began. The drag is measured against these, not
// against the moving selection: measuring from where the object is now fed each frame's
// move back into the next and made it jump back and forth.
static Vector3 drag_origin;
static float drag_size, last_amount;
static Entity drag_e[MAX_DRAG];
static CTransform drag_t[MAX_DRAG];       // their transforms when the drag began
static Vector3 drag_world[MAX_DRAG];
static int drag_n;

static const Vector3 AXES[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
#define AXIS_COLORS ((const Color[3]){ Pal_Raylib(Pal()->red), Pal_Raylib(Pal()->green), Pal_Raylib(Pal()->blue) })

void      Gizmo_SetMode(GizmoMode m) { if (active < 0) mode = m; }
GizmoMode Gizmo_Mode(void)            { return mode; }
bool      Gizmo_Busy(void)            { return active >= 0; }

// Where along the line (o + t*axis) the ray passes closest
static float axis_param(Ray ray, Vector3 o, Vector3 axis, float *ray_dist) {
    Vector3 w = Vector3Subtract(o, ray.position);
    Vector3 d = Vector3Normalize(ray.direction);
    float b = Vector3DotProduct(axis, d), dd = Vector3DotProduct(axis, w), e = Vector3DotProduct(d, w);
    float den = 1 - b * b;
    if (fabsf(den) < 1e-5f) { if (ray_dist) *ray_dist = 1e30f; return NAN; }
    float t = (b * e - dd) / den;                 // along the axis
    float s = (e - b * dd) / den;                 // along the ray
    if (ray_dist) {
        Vector3 pa = Vector3Add(o, Vector3Scale(axis, t)), pr = Vector3Add(ray.position, Vector3Scale(d, s));
        *ray_dist = s < 0 ? 1e30f : Vector3Distance(pa, pr);
    }
    return t;
}

static bool ray_plane(Ray ray, Vector3 o, Vector3 n, Vector3 *hit) {
    float den = Vector3DotProduct(n, ray.direction);
    if (fabsf(den) < 1e-6f) return false;
    float t = Vector3DotProduct(Vector3Subtract(o, ray.position), n) / den;
    if (t < 0) return false;
    *hit = Vector3Add(ray.position, Vector3Scale(ray.direction, t));
    return true;
}

static float ring_angle(Vector3 p, Vector3 centre, int axis) {
    Vector3 u = AXES[(axis + 1) % 3], v = AXES[(axis + 2) % 3];
    Vector3 d = Vector3Subtract(p, centre);
    return atan2f(Vector3DotProduct(d, v), Vector3DotProduct(d, u));
}

static int pick_handle(Ray ray) {
    int best = -1;
    float best_d = size * 0.09f;
    for (int a = 0; a < 3; a++) {
        if (flat && (mode == GIZMO_ROTATE ? a != 2 : a == 2)) continue;
        if (mode == GIZMO_ROTATE) {
            Vector3 hit;
            if (!ray_plane(ray, origin, AXES[a], &hit)) continue;
            float d = fabsf(Vector3Distance(hit, origin) - size);
            if (d < best_d) { best_d = d; best = a; }
        } else {
            float rd, t = axis_param(ray, origin, AXES[a], &rd);
            if (t > 0.15f * size && t < 1.15f * size && rd < best_d) { best_d = rd; best = a; }
        }
    }
    return best;
}

static bool drag_snapping;               // this drag snaps (shown as a grid)

static void begin_drag(Ray ray) {
    drag_n = Selection_Roots(drag_e, MAX_DRAG);
    for (int i = 0; i < drag_n; i++) {
        CTransform *t = World_GetRaw(ed.world, drag_e[i], ed.ids.transform);
        if (t) drag_t[i] = *t;
        drag_world[i] = Scene_WorldPosition(ed.world, drag_e[i]);
    }
    drag_origin = origin;
    drag_size = size;
    last_amount = 0;
    drag_snapping = false;
    if (mode == GIZMO_ROTATE) {
        Vector3 hit;
        drag_start = ray_plane(ray, origin, AXES[active], &hit) ? ring_angle(hit, origin, active) : 0;
    } else {
        drag_start = axis_param(ray, origin, AXES[active], NULL);
        if (isnan(drag_start)) drag_start = 0;
    }
}

// How far along the axis the mouse is, measured from the drag's start. Seen nearly end-on
// an axis gives wild answers for tiny mouse moves: a step that big is ignored.
static bool axis_amount(Ray ray, float *out) {
    Vector3 d = Vector3Normalize(ray.direction);
    if (fabsf(Vector3DotProduct(d, AXES[active])) > 0.985f) return false;   // within ~10 degrees of end-on
    float t = axis_param(ray, drag_origin, AXES[active], NULL);
    if (isnan(t)) return false;
    float amount = t - drag_start;
    float reach = Vector3Distance(ray.position, drag_origin) * 4.0f + 10.0f;
    if (fabsf(amount) > reach) return false;           // the ray barely meets the axis
    *out = amount;
    return true;
}

// A world direction in the frame of e's parent
static Vector3 to_parent_frame(Entity entity, Vector3 dir) {
    Entity p = Scene_Parent(ed.world, entity);
    if (!p) return dir;
    Matrix inv = MatrixInvert(Scene_WorldMatrix(ed.world, p));
    inv.m12 = inv.m13 = inv.m14 = 0;
    return Vector3Normalize(Vector3Transform(dir, inv));
}

static void apply_drag(Ray ray) {
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    float amount;
    EditorPrefs *pf = Prefs();
    drag_snapping = Snap_Active(pf->snap_on, ctrl);
    if (mode == GIZMO_ROTATE) {
        Vector3 hit;
        if (!ray_plane(ray, drag_origin, AXES[active], &hit)) return;
        amount = ring_angle(hit, drag_origin, active) - drag_start;
        if (drag_snapping) amount = Snap_Rotate(amount, pf->snap_rotate);
    } else {
        if (!axis_amount(ray, &amount)) amount = last_amount;   // keep the last good place
        last_amount = amount;
        if (mode == GIZMO_MOVE && drag_snapping) {
            const float *o = &drag_origin.x;
            amount = Snap_Move(amount, o[active], pf->snap_move, pf->snap_world_grid);
        }
    }
    for (int i = 0; i < drag_n; i++) {
        CTransform *t = World_GetRaw(ed.world, drag_e[i], ed.ids.transform);
        if (!t) continue;
        CTransform before = *t;
        *t = drag_t[i];
        if (mode == GIZMO_MOVE) {
            Vector3 p = Vector3Add(drag_world[i], Vector3Scale(AXES[active], amount));
            Scene_SetWorldPosition(ed.world, drag_e[i], p);
        } else if (mode == GIZMO_ROTATE) {
            Vector3 axis = to_parent_frame(drag_e[i], AXES[active]);
            t->rotation = QuaternionNormalize(QuaternionMultiply(QuaternionFromAxisAngle(axis, amount), drag_t[i].rotation));
        } else {
            float f = 1 + amount / drag_size;
            if (f < 0.01f) f = 0.01f;
            // snapping works on the scale value itself in whole steps (1.4, 1.5, ...), not on the factor
            float *from = &drag_t[i].scale.x;
            float base = shift ? from[active < 0 ? 0 : active] : from[active];
            if (drag_snapping && base > 0.0001f) f = Snap_Scale(base * f, pf->snap_scale) / base;
            if (shift) t->scale = Vector3Scale(drag_t[i].scale, f);
            else if (active == 0) t->scale.x = drag_t[i].scale.x * f;
            else if (active == 1) t->scale.y = drag_t[i].scale.y * f;
            else t->scale.z = drag_t[i].scale.z * f;
        }
        History_Values(drag_e[i], ed.ids.transform, &before, t, sizeof *t);
    }
}

bool Gizmo_Frame(Camera3D cam, Ray mouse, bool hovered) {
    Entity entity = Selection_Primary();
    if (!entity || !ed.world) {
        if (active >= 0) History_End();
        hot = active = -1;
        return false;
    }
    origin = Scene_WorldPosition(ed.world, entity);
    flat = cam.projection == CAMERA_ORTHOGRAPHIC;
    size = flat ? cam.fovy * 0.12f : Vector3Distance(cam.position, origin) * 0.16f;
    if (size < 0.05f) size = 0.05f;
    if (active >= 0) {
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) { active = -1; History_End(); return true; }
        apply_drag(mouse);
        Scene_UpdateTransforms(ed.world);
        return true;
    }
    hot = hovered ? pick_handle(mouse) : -1;
    if (hot >= 0 && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        active = hot;
        static const char *labels[] = { "Move", "Rotate", "Scale" };
        History_Begin(labels[mode]);              // the whole drag is one step
        begin_drag(mouse);
        return true;
    }
    return hot >= 0;
}

void Gizmo_Draw3D(Camera3D cam) {
    (void)cam;
    if (!Selection_Primary() || !ed.world) return;
    RenderState saved = Render_GetState(), over = saved;
    over.depth_test = false;                      // the handles show through everything
    Render_SetState(over);
    for (int a = 0; a < 3; a++) {
        if (flat && (mode == GIZMO_ROTATE ? a != 2 : a == 2)) continue;
        bool lit = a == active || (active < 0 && a == hot);
        Color c = lit ? Pal_Raylib(Pal()->yellow) : AXIS_COLORS[a];
        if (mode == GIZMO_ROTATE) {
            // A ring around the axis
            Vector3 u = AXES[(a + 1) % 3], v = AXES[(a + 2) % 3];
            Vector3 prev = Vector3Add(origin, Vector3Scale(u, size));
            for (int k = 1; k <= 48; k++) {
                float ang = k * 2 * PI / 48;
                Vector3 p = Vector3Add(origin, Vector3Add(Vector3Scale(u, cosf(ang) * size), Vector3Scale(v, sinf(ang) * size)));
                Draw3D_Line(prev, p, c);
                prev = p;
            }
        } else {
            Vector3 tip = Vector3Add(origin, Vector3Scale(AXES[a], size));
            Draw3D_Cylinder(origin, tip, size * 0.012f, size * 0.012f, 6, c);
            if (mode == GIZMO_MOVE) Draw3D_Cylinder(tip, Vector3Add(tip, Vector3Scale(AXES[a], size * 0.18f)), size * 0.05f, 0, 10, c);
            else Draw3D_Cube(tip, (Vector3){ size * 0.08f, size * 0.08f, size * 0.08f }, c);
        }
    }
    Draw3D_Sphere(origin, size * 0.03f, RAYWHITE);
    if (active >= 0 && mode == GIZMO_MOVE && drag_snapping && active != 1 && !flat) {
        // The grid the move snaps to: the lines of the step around the handles' centre
        EditorPrefs *pf = Prefs();
        float step = pf->snap_move > 0.01f ? pf->snap_move : 0.01f;
        const int N = 6;
        float cx = pf->snap_world_grid ? Snap_Step(origin.x, step) : origin.x;
        float cz = pf->snap_world_grid ? Snap_Step(origin.z, step) : origin.z;
        Color g = { 255, 255, 255, 70 };
        for (int i = -N; i <= N; i++) {
            Draw3D_Line((Vector3){ cx + i * step, origin.y, cz - N * step }, (Vector3){ cx + i * step, origin.y, cz + N * step }, g);
            Draw3D_Line((Vector3){ cx - N * step, origin.y, cz + i * step }, (Vector3){ cx + N * step, origin.y, cz + i * step }, g);
        }
    }
    Render_SetState(saved);
}
