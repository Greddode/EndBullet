#include "engine/camera_rail.h"
#include "engine/scene.h"
#include "engine/spline.h"
#include <raymath.h>
#include <math.h>

static const char *const ease_names[] = { "Linear", "Ease in", "Ease out", "Ease in-out" };
static const FieldInfo rail_fields[] = {
    REFLECT_FIELD(CCameraRail, path, FIELD_ENTITY, .tooltip = "The entity with the Spline it flies along"),
    REFLECT_FIELD(CCameraRail, look_at, FIELD_ENTITY, .tooltip = "Looks at this entity; empty: looks the way the curve goes"),
    REFLECT_FIELD(CCameraRail, duration, FIELD_F32, .min = 0.1f, .max = 600, .step = 0.5f, .tooltip = "Seconds for the whole curve"),
    REFLECT_FIELD(CCameraRail, time, FIELD_F32, .min = 0, .max = 600, .step = 0.1f, .tooltip = "Seconds flown so far; a timeline can set it"),
    REFLECT_FIELD(CCameraRail, playing, FIELD_BOOL, .tooltip = "Flies by itself"),
    REFLECT_FIELD(CCameraRail, loop, FIELD_BOOL),
    REFLECT_FIELD(CCameraRail, ease, FIELD_ENUM, .enum_names = ease_names, .enum_count = RAIL_EASE_COUNT),
    REFLECT_FIELD(CCameraRail, height, FIELD_F32, .min = -100, .max = 100, .step = 0.1f, .tooltip = "Metres above the curve"),
    REFLECT_FIELD(CCameraRail, look_ahead, FIELD_F32, .min = 0, .max = 100, .step = 0.5f, .tooltip = "Metres ahead on the curve it looks at, with nothing to look at"),
};
static const CCameraRail rail_defaults = { .duration = 10, .playing = true, .ease = RAIL_EASE_IN_OUT, .look_ahead = 4 };
const TypeInfo CCameraRailType = REFLECT_NAMED_TYPE(CCameraRail, "CameraRail", rail_fields, &rail_defaults);

ComponentId CameraRail_Register(World *world) { return World_RegisterComponent(world, &CCameraRailType); }

static float eased(int ease, float u) {
    switch (ease) {
    case RAIL_EASE_IN:     return u * u;
    case RAIL_EASE_OUT:    return 1 - (1 - u) * (1 - u);
    case RAIL_EASE_IN_OUT: return u * u * (3 - 2 * u);
    default:               return u;
    }
}

// The turn that puts a camera at `from` looking at `to` (a camera looks down its own -Z)
static Quaternion look(Vector3 from, Vector3 to, Quaternion fallback) {
    Vector3 z = Vector3Subtract(from, to);
    if (Vector3Length(z) < 1e-4f) return fallback;
    z = Vector3Normalize(z);
    Vector3 up = { 0, 1, 0 };
    Vector3 x = Vector3CrossProduct(up, z);
    if (Vector3Length(x) < 1e-4f) x = (Vector3){ 1, 0, 0 };     // straight up or down
    x = Vector3Normalize(x);
    Vector3 y = Vector3CrossProduct(z, x);
    Matrix m = MatrixIdentity();
    m.m0 = x.x; m.m4 = y.x; m.m8  = z.x;
    m.m1 = x.y; m.m5 = y.y; m.m9  = z.y;
    m.m2 = x.z; m.m6 = y.z; m.m10 = z.z;
    return QuaternionFromMatrix(m);
}

void CameraRail_Update(World *world, float dt) {
    ComponentId rid = World_FindComponent(world, "CameraRail"), tid = World_FindComponent(world, "Transform");
    if (rid == COMPONENT_NONE || tid == COMPONENT_NONE) return;
    for (Query q = World_Query(world, &rid, 1); Query_Next(&q);) {
        CCameraRail *r = q.data[0];
        CTransform *t = World_GetRaw(world, q.entity, tid);
        if (!t || !r->path || !World_IsAlive(world, r->path)) continue;
        float length = Spline_Length(world, r->path);
        if (length <= 0) continue;
        float dur = r->duration > 0.1f ? r->duration : 0.1f;
        if (r->playing && dt > 0) {
            r->time += dt;
            if (r->time >= dur) {
                if (r->loop) r->time = fmodf(r->time, dur);
                else { r->time = dur; r->playing = false; }
            }
        }
        float u = r->time / dur;
        u = u < 0 ? 0 : u > 1 ? 1 : u;
        float d = eased(r->ease, u) * length;
        Vector3 pos, dir;
        if (!Spline_PointAt(world, r->path, d, &pos, &dir)) continue;
        pos.y += r->height;
        Vector3 target;
        if (r->look_at && World_IsAlive(world, r->look_at)) target = Scene_WorldPosition(world, r->look_at);
        else {
            Vector3 ahead, adir;
            float da = d + (r->look_ahead > 0 ? r->look_ahead : 0.5f);
            if (da > length) da = length;
            if (Spline_PointAt(world, r->path, da, &ahead, &adir) && Vector3Distance(ahead, pos) > 0.05f) { ahead.y += r->height; target = ahead; }
            else target = Vector3Add(pos, dir);          // at the very end: keep the last heading
        }
        t->position = pos;
        t->rotation = look(pos, target, t->rotation);
    }
}
