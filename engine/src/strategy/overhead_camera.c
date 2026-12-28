// The overhead camera rig (strategy.h): pans, zooms to the cursor, turns and stays inside the map.
#include "engine/strategy.h"
#include "engine/gui.h"
#include "engine/input.h"
#include "engine/scene.h"
#include <math.h>
#include <string.h>

#define DEG (3.14159265358979f / 180.0f)

static const FieldInfo rig_fields[] = {
    REFLECT_FIELD(COverheadCamera, focus, FIELD_VEC3, .tooltip = "The ground point in the middle of the view"),
    REFLECT_FIELD(COverheadCamera, yaw, FIELD_F32, .min = -360, .max = 360, .step = 1, .tooltip = "Degrees, clockwise from above; 0 looks along -Z"),
    REFLECT_FIELD(COverheadCamera, pitch, FIELD_F32, .min = 5, .max = 89, .step = 1, .tooltip = "Degrees down from level"),
    REFLECT_FIELD(COverheadCamera, distance, FIELD_F32, .min = 1, .max = 5000, .step = 1, .tooltip = "Metres from the focus"),
    REFLECT_FIELD(COverheadCamera, pan_speed, FIELD_F32, .min = 0, .max = 10, .step = 0.05f, .tooltip = "Metres a second per metre of distance"),
    REFLECT_FIELD(COverheadCamera, edge_margin, FIELD_F32, .min = 0, .max = 200, .step = 1, .tooltip = "The mouse this many pixels from the view's edge pans (0: off)"),
    REFLECT_FIELD(COverheadCamera, rotate_speed, FIELD_F32, .min = 0, .max = 360, .step = 1, .tooltip = "Degrees a second for Q and E"),
    REFLECT_FIELD(COverheadCamera, zoom_min, FIELD_F32, .min = 1, .max = 5000, .step = 1, .tooltip = "Closest distance"),
    REFLECT_FIELD(COverheadCamera, zoom_max, FIELD_F32, .min = 1, .max = 5000, .step = 1, .tooltip = "Farthest distance"),
    REFLECT_FIELD(COverheadCamera, zoom_step, FIELD_F32, .min = 0.01f, .max = 0.5f, .step = 0.01f, .tooltip = "How much of the distance a wheel notch changes"),
    REFLECT_FIELD(COverheadCamera, min_x, FIELD_F32, .step = 1, .tooltip = "Where the focus may go (all four 0: the terrain's edges)"),
    REFLECT_FIELD(COverheadCamera, min_z, FIELD_F32, .step = 1),
    REFLECT_FIELD(COverheadCamera, max_x, FIELD_F32, .step = 1),
    REFLECT_FIELD(COverheadCamera, max_z, FIELD_F32, .step = 1),
    REFLECT_FIELD(COverheadCamera, enabled, FIELD_BOOL),
    REFLECT_FIELD(COverheadCamera, keys, FIELD_BOOL, .tooltip = "WASD and the arrow keys pan, Q and E turn"),
    REFLECT_FIELD(COverheadCamera, zoom_to_cursor, FIELD_BOOL, .tooltip = "The wheel zooms toward the point under the mouse"),
    REFLECT_FIELD(COverheadCamera, clamp, FIELD_BOOL, .tooltip = "The focus stays inside the map"),
    REFLECT_FIELD(COverheadCamera, follow_ground, FIELD_BOOL, .tooltip = "The focus follows the terrain's height"),
};
static const COverheadCamera rig_defaults = { .yaw = 0, .pitch = 55, .distance = 40, .pan_speed = 1.0f, .edge_margin = 12, .rotate_speed = 90,
    .zoom_min = 8, .zoom_max = 160, .zoom_step = 0.12f, .enabled = true, .keys = true, .zoom_to_cursor = true, .clamp = true, .follow_ground = true };
const TypeInfo COverheadCameraType = REFLECT_NAMED_TYPE(COverheadCamera, "OverheadCamera", rig_fields, &rig_defaults,
    .tooltip = "On a Camera: looks down at the map and is moved with the keys, the screen edges and the wheel, inside the map");

// ---------- The rig's pose ----------

static Vector3 forward_of(float yaw, float pitch) {
    float y = yaw * DEG, p = pitch * DEG;
    return (Vector3){ sinf(y) * cosf(p), -sinf(p), -cosf(y) * cosf(p) };
}

static Vector3 eye_of(const COverheadCamera *r) {
    Vector3 f = forward_of(r->yaw, r->pitch);
    return (Vector3){ r->focus.x - f.x * r->distance, r->focus.y - f.y * r->distance, r->focus.z - f.z * r->distance };
}

static Vector3 cross(Vector3 a, Vector3 b) { return (Vector3){ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
static Vector3 norm(Vector3 v) { float l = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z); return l > 1e-9f ? (Vector3){ v.x / l, v.y / l, v.z / l } : v; }

// The ray through pixel (x, y) of a w x h view, for a camera at 'eye' looking along 'f'
static Ray ray_through(Vector3 eye, Vector3 f, float fov_deg, float x, float y, float w, float h) {
    if (w <= 0 || h <= 0) { w = 16; h = 9; }
    Vector3 right = norm(cross(f, (Vector3){ 0, 1, 0 }));
    Vector3 up = cross(right, f);
    float t = tanf(fov_deg * DEG * 0.5f);
    float nx = (2.0f * x / w - 1.0f) * t * (w / h), ny = (1.0f - 2.0f * y / h) * t;
    Vector3 d = { f.x + right.x * nx + up.x * ny, f.y + right.y * nx + up.y * ny, f.z + right.z * nx + up.z * ny };
    return (Ray){ eye, norm(d) };
}

static bool hit_ground(const Terrain *terrain, Ray ray, float plane_y, Vector3 *hit) {
    if (terrain && Terrain_Raycast(terrain, ray, 20000.0f, hit)) return true;
    if (ray.direction.y >= -1e-4f) return false;
    float t = (plane_y - ray.position.y) / ray.direction.y;
    if (t < 0) return false;
    *hit = (Vector3){ ray.position.x + ray.direction.x * t, plane_y, ray.position.z + ray.direction.z * t };
    return true;
}

static float fov_of(const World *world, Entity e) {
    ComponentId cam = World_FindComponent(world, "Camera");
    const CCamera *c = cam == COMPONENT_NONE ? NULL : World_GetRaw(world, e, cam);
    return c && c->fov > 1 ? c->fov : 60.0f;
}

static void bounds_of(const COverheadCamera *r, const Terrain *terrain, float *x0, float *z0, float *x1, float *z1) {
    if (r->min_x == 0 && r->min_z == 0 && r->max_x == 0 && r->max_z == 0 && terrain) {
        Vector3 c = Terrain_Center(terrain);
        float h = Terrain_Size(terrain) * 0.5f;
        *x0 = c.x - h; *x1 = c.x + h; *z0 = c.z - h; *z1 = c.z + h;
    } else {
        *x0 = r->min_x; *x1 = r->max_x; *z0 = r->min_z; *z1 = r->max_z;
    }
}

static void keep_inside(COverheadCamera *r, const Terrain *terrain) {
    if (r->clamp) {
        float x0, z0, x1, z1;
        bounds_of(r, terrain, &x0, &z0, &x1, &z1);
        if (x1 > x0) r->focus.x = fminf(fmaxf(r->focus.x, x0), x1);
        if (z1 > z0) r->focus.z = fminf(fmaxf(r->focus.z, z0), z1);
    }
    if (r->follow_ground && terrain) r->focus.y = Terrain_HeightAt(terrain, r->focus.x, r->focus.z);
}

static void write_pose(World *world, Entity e, const COverheadCamera *r) {
    ComponentId tid = World_FindComponent(world, "Transform");
    CTransform *t = tid == COMPONENT_NONE ? NULL : World_GetRaw(world, e, tid);
    if (!t) return;
    Vector3 eye = eye_of(r), f = forward_of(r->yaw, r->pitch);
    Vector3 right = norm(cross(f, (Vector3){ 0, 1, 0 })), up = cross(right, f);
    // the rotation whose -Z is f and +Y is up: columns right, up, -f
    float m00 = right.x, m01 = up.x, m02 = -f.x, m10 = right.y, m11 = up.y, m12 = -f.y, m20 = right.z, m21 = up.z, m22 = -f.z;
    Quaternion q;
    float tr = m00 + m11 + m22;
    if (tr > 0) { float s = sqrtf(tr + 1.0f) * 2; q = (Quaternion){ (m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25f * s }; }
    else if (m00 > m11 && m00 > m22) { float s = sqrtf(1.0f + m00 - m11 - m22) * 2; q = (Quaternion){ 0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s }; }
    else if (m11 > m22) { float s = sqrtf(1.0f + m11 - m00 - m22) * 2; q = (Quaternion){ (m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s }; }
    else { float s = sqrtf(1.0f + m22 - m00 - m11) * 2; q = (Quaternion){ (m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s }; }
    t->position = eye;
    t->rotation = q;
}

// ---------- Moving it ----------

static void step_one(World *world, Entity e, COverheadCamera *r, const Terrain *terrain, float dt, const OverheadInput *in) {
    float lo = r->zoom_min > 0 ? r->zoom_min : 1, hi = r->zoom_max > lo ? r->zoom_max : lo;
    r->yaw += in->yaw_delta + in->rotate * r->rotate_speed * dt;
    r->yaw = fmodf(r->yaw, 360.0f);
    float y = r->yaw * DEG;
    Vector3 fwd = { sinf(y), 0, -cosf(y) }, right = { cosf(y), 0, sinf(y) };
    float px = in->pan_x, pz = in->pan_z, len = sqrtf(px * px + pz * pz);
    if (len > 1) { px /= len; pz /= len; }
    float speed = r->pan_speed * r->distance * dt;
    r->focus.x += (right.x * px + fwd.x * pz) * speed;
    r->focus.z += (right.z * px + fwd.z * pz) * speed;
    keep_inside(r, terrain);

    if (in->zoom != 0) {
        float fov = fov_of(world, e);
        Vector3 before = { 0 }, after = { 0 };
        bool aim = r->zoom_to_cursor && in->has_cursor;
        if (aim) {
            Vector3 f = forward_of(r->yaw, r->pitch);
            aim = hit_ground(terrain, ray_through(eye_of(r), f, fov, in->cursor.x, in->cursor.y, in->view_w, in->view_h), r->focus.y, &before);
        }
        float d = r->distance * powf(1.0f - r->zoom_step, in->zoom);
        r->distance = fminf(fmaxf(d, lo), hi);
        if (aim) {
            Vector3 f = forward_of(r->yaw, r->pitch);
            if (hit_ground(terrain, ray_through(eye_of(r), f, fov, in->cursor.x, in->cursor.y, in->view_w, in->view_h), r->focus.y, &after)) {
                r->focus.x += before.x - after.x;
                r->focus.z += before.z - after.z;
            }
        }
        keep_inside(r, terrain);
    }
    r->distance = fminf(fmaxf(r->distance, lo), hi);
    write_pose(world, e, r);
}

void OverheadCamera_Step(World *world, const Terrain *terrain, float dt, const OverheadInput *in) {
    ComponentId id = World_FindComponent(world, "OverheadCamera");
    if (id == COMPONENT_NONE) return;
    for (Query q = World_Query(world, &id, 1); Query_Next(&q);) {
        COverheadCamera *r = q.data[0];
        if (!r->enabled) continue;
        step_one(world, q.entity, r, terrain, dt, in);
    }
}

void OverheadCamera_Update(World *world, const Terrain *terrain, float dt, float view_w, float view_h) {
    ComponentId id = World_FindComponent(world, "OverheadCamera");
    if (id == COMPONENT_NONE) return;
    OverheadInput in = { .view_w = view_w, .view_h = view_h };
    Vector2 m = GetMousePosition();
    Rectangle view = Gui_ViewArea();
    if (view.width <= 0 || view.height <= 0) view = (Rectangle){ 0, 0, view_w, view_h };
    bool inside = m.x >= view.x && m.y >= view.y && m.x < view.x + view.width && m.y < view.y + view.height;
    bool over_ui = Gui_WantsMouse();
    bool typing = Gui_WantsKeyboard();
    float margin = 0;
    for (Query q = World_Query(world, &id, 1); Query_Next(&q);) {
        const COverheadCamera *r = q.data[0];
        if (!r->enabled) continue;
        margin = r->edge_margin;
        if (r->keys && !typing) {
            in.pan_x = (Input_KeyDown(KEY_D) || Input_KeyDown(KEY_RIGHT) ? 1.0f : 0) - (Input_KeyDown(KEY_A) || Input_KeyDown(KEY_LEFT) ? 1.0f : 0);
            in.pan_z = (Input_KeyDown(KEY_W) || Input_KeyDown(KEY_UP) ? 1.0f : 0) - (Input_KeyDown(KEY_S) || Input_KeyDown(KEY_DOWN) ? 1.0f : 0);
            in.rotate = (Input_KeyDown(KEY_E) ? 1.0f : 0) - (Input_KeyDown(KEY_Q) ? 1.0f : 0);
        }
        break;
    }
    if (inside && !over_ui) {
        float mx = m.x - view.x, my = m.y - view.y;
        in.has_cursor = true;
        in.cursor = (Vector2){ mx, my };
        if (margin > 0) {
            if (mx < margin) in.pan_x -= 1; else if (mx > view.width - margin) in.pan_x += 1;
            if (my < margin) in.pan_z += 1; else if (my > view.height - margin) in.pan_z -= 1;
        }
        in.zoom = GetMouseWheelMove();
    }
    if (Input_MouseDown(MOUSE_BUTTON_MIDDLE) && !over_ui) in.yaw_delta = GetMouseDelta().x * 0.3f;
    OverheadCamera_Step(world, terrain, dt, &in);
}

// ---------- Where the screen looks ----------

bool OverheadCamera_GroundAtView(const World *world, const Terrain *terrain, float x, float y, float view_w, float view_h, Vector3 *hit) {
    ComponentId id = World_FindComponent(world, "OverheadCamera");
    if (id != COMPONENT_NONE) {
        for (Query q = World_Query((World *)world, &id, 1); Query_Next(&q);) {
            const COverheadCamera *r = q.data[0];
            if (!r->enabled) continue;
            Ray ray = ray_through(eye_of(r), forward_of(r->yaw, r->pitch), fov_of(world, q.entity), x, y, view_w, view_h);
            return hit_ground(terrain, ray, r->focus.y, hit);
        }
    }
    Camera3D cam;
    if (Scene_MainCamera(world, &cam) == ENTITY_NULL) return false;
    Vector3 f = norm((Vector3){ cam.target.x - cam.position.x, cam.target.y - cam.position.y, cam.target.z - cam.position.z });
    return hit_ground(terrain, ray_through(cam.position, f, cam.fovy, x, y, view_w, view_h), 0, hit);
}

bool OverheadCamera_GroundAt(const World *world, const Terrain *terrain, float x, float y, float view_w, float view_h, Vector3 *hit) {
    return OverheadCamera_GroundAtView(world, terrain, x, y, view_w, view_h, hit);
}

bool OverheadCamera_CursorGround(const World *world, const Terrain *terrain, Vector3 *hit) {
    Vector2 m = GetMousePosition();
    Rectangle view = Gui_ViewArea();
    if (view.width <= 0 || view.height <= 0) view = (Rectangle){ 0, 0, (float)GetScreenWidth(), (float)GetScreenHeight() };
    if (m.x < view.x || m.y < view.y || m.x >= view.x + view.width || m.y >= view.y + view.height) return false;
    return OverheadCamera_GroundAtView(world, terrain, m.x - view.x, m.y - view.y, view.width, view.height, hit);
}

bool OverheadCamera_LookAt(World *world, const Terrain *terrain, float x, float z) {
    ComponentId id = World_FindComponent(world, "OverheadCamera");
    if (id == COMPONENT_NONE) return false;
    for (Query q = World_Query(world, &id, 1); Query_Next(&q);) {
        COverheadCamera *r = q.data[0];
        r->focus.x = x; r->focus.z = z;
        keep_inside(r, terrain);
        write_pose(world, q.entity, r);
        return true;
    }
    return false;
}
