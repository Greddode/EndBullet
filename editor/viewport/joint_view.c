#include "app/editor.h"
#include "ui/nk_palette.h"
#include "engine/draw3d.h"
#include "engine/physics.h"
#include <raymath.h>
#include <math.h>

// Joints in the viewport, as orange drawings at the joint entity: a cross where it is, the
// hinge or slide axis, the range a limit allows, the rope's or spring's line, and a thin line
// to each body it joins. A broken joint is grey. The drawing follows the entity, so move and
// turn the joint entity with the usual tools to place a joint.

static Vector3 world_pos(Entity e) {
    const CWorldTransform *wt = e ? World_GetRaw(ed.world, e, ed.ids.world_transform) : NULL;
    return wt ? (Vector3){ wt->matrix.m12, wt->matrix.m13, wt->matrix.m14 } : (Vector3){ 0 };
}

static void cross(Vector3 p, float s, Color c) {
    Draw3D_Line(Vector3Subtract(p, (Vector3){ s, 0, 0 }), Vector3Add(p, (Vector3){ s, 0, 0 }), c);
    Draw3D_Line(Vector3Subtract(p, (Vector3){ 0, s, 0 }), Vector3Add(p, (Vector3){ 0, s, 0 }), c);
    Draw3D_Line(Vector3Subtract(p, (Vector3){ 0, 0, s }), Vector3Add(p, (Vector3){ 0, 0, s }), c);
}

// An arc round 'axis' from angle a0 to a1, starting from 'zero' (a unit vector across the axis)
static void arc(Vector3 centre, Vector3 axis, Vector3 zero, float r, float a0, float a1, Color c) {
    int steps = (int)(fabsf(a1 - a0) / 0.15f) + 2;
    Vector3 prev = {0};
    for (int i = 0; i <= steps; i++) {
        float a = a0 + (a1 - a0) * (float)i / (float)steps;
        Vector3 d = Vector3RotateByAxisAngle(zero, axis, a);
        Vector3 p = Vector3Add(centre, Vector3Scale(d, r));
        if (i) Draw3D_Line(prev, p, c);
        prev = p;
    }
}

static void zigzag(Vector3 a, Vector3 b, Color c) {
    Vector3 d = Vector3Subtract(b, a);
    float len = Vector3Length(d);
    if (len < 1e-4f) return;
    Vector3 n = Vector3Scale(d, 1 / len), side = Vector3Normalize(Vector3Perpendicular(n));
    float w = fminf(0.12f, len * 0.1f);
    Vector3 prev = a;
    for (int i = 1; i <= 10; i++) {
        Vector3 p = Vector3Add(a, Vector3Scale(d, (float)i / 10));
        if (i < 10) p = Vector3Add(p, Vector3Scale(side, (i & 1) ? w : -w));
        Draw3D_Line(prev, p, c);
        prev = p;
    }
}

void JointView_Draw(void) {
    ComponentId joint_id = World_FindComponent(ed.world, "Joint");
    if (!joint_id) return;
    ComponentId ids[] = { joint_id, ed.ids.world_transform };
    for (Query q = World_Query(ed.world, ids, 2); Query_Next(&q);) {
        const CJoint *j = q.data[0];
        Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
        bool selected = Selection_Has(q.entity);
        Color c = j->broken ? Pal_Raylib(Pal_Alpha(Pal()->overlay1, 200)) : selected ? (Color){ 255, 190, 60, 255 } : Pal_Raylib(Pal_Alpha(Pal()->orange, 220));
        Color thin = { c.r, c.g, c.b, 90 };
        Vector3 p = { m.m12, m.m13, m.m14 };
        Vector3 axis = Vector3Normalize((Vector3){ m.m4, m.m5, m.m6 });
        Vector3 across = Vector3Normalize((Vector3){ m.m0, m.m1, m.m2 });
        cross(p, 0.08f, c);
        if (j->a) Draw3D_Line(p, world_pos(j->a), thin);
        if (j->b) Draw3D_Line(p, world_pos(j->b), thin);
        switch (j->type) {
        case PHYS_JOINT_HINGE:
            Draw3D_Line(Vector3Subtract(p, Vector3Scale(axis, 0.3f)), Vector3Add(p, Vector3Scale(axis, 0.3f)), c);
            if (j->limit) {
                arc(p, axis, across, 0.35f, j->angle_min, j->angle_max, c);
                Draw3D_Line(p, Vector3Add(p, Vector3Scale(Vector3RotateByAxisAngle(across, axis, j->angle_min), 0.35f)), thin);
                Draw3D_Line(p, Vector3Add(p, Vector3Scale(Vector3RotateByAxisAngle(across, axis, j->angle_max), 0.35f)), thin);
            } else {
                arc(p, axis, across, 0.3f, 0, 2 * PI, thin);
            }
            break;
        case PHYS_JOINT_SLIDER: {
            float lo = j->limit ? j->distance_min : -0.5f, hi = j->limit ? j->distance_max : 0.5f;
            Draw3D_Line(Vector3Add(p, Vector3Scale(axis, lo)), Vector3Add(p, Vector3Scale(axis, hi)), c);
            cross(Vector3Add(p, Vector3Scale(axis, lo)), 0.04f, c);
            cross(Vector3Add(p, Vector3Scale(axis, hi)), 0.04f, c);
            break;
        }
        case PHYS_JOINT_BALL:
            arc(p, (Vector3){ 0, 1, 0 }, (Vector3){ 1, 0, 0 }, 0.2f, 0, 2 * PI, thin);
            arc(p, (Vector3){ 1, 0, 0 }, (Vector3){ 0, 1, 0 }, 0.2f, 0, 2 * PI, thin);
            break;
        case PHYS_JOINT_FIXED:
            Draw3D_Line(Vector3Subtract(p, Vector3Scale(axis, 0.15f)), Vector3Add(p, Vector3Scale(axis, 0.15f)), c);
            break;
        case PHYS_JOINT_ROPE:
        case PHYS_JOINT_SPRING: {
            const CWorldTransform *bt = j->b ? World_GetRaw(ed.world, j->b, ed.ids.world_transform) : NULL;
            Vector3 far = bt ? Vector3Transform(j->anchor_b, bt->matrix) : j->anchor_b;
            if (j->type == PHYS_JOINT_ROPE) Draw3D_Line(p, far, c);
            else zigzag(p, far, c);
            cross(far, 0.05f, c);
            break;
        }
        default: break;
        }
    }
}
