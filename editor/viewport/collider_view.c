#include "app/editor.h"
#include "engine/draw3d.h"
#include "engine/physics.h"
#include <raymath.h>
#include <math.h>
#include <string.h>

// Colliders in the viewport, as green wireframes: spheres, capsules and boxes always, a
// mesh collider's triangles while its entity is selected (a big mesh is a lot of lines).
// Triggers are drawn paler.

#define MESH_MAX_TRIS 20000

// A circle round c in the plane of the unit vectors a and b; half = only the half toward +b
static void circle(Vector3 c, Vector3 a, Vector3 b, float r, bool half, Color col) {
    const int N = 32;
    int steps = half ? N / 2 : N;
    Vector3 prev = Vector3Add(c, Vector3Scale(a, r));
    for (int i = 1; i <= steps; i++) {
        float t = 2.0f * PI * (float)i / (float)N;
        Vector3 p = Vector3Add(c, Vector3Add(Vector3Scale(a, r * cosf(t)), Vector3Scale(b, r * sinf(t))));
        Draw3D_Line(prev, p, col);
        prev = p;
    }
}

static void draw_sphere(Vector3 c, float r, Color col) {
    Vector3 x = { 1, 0, 0 }, y = { 0, 1, 0 }, z = { 0, 0, 1 };
    circle(c, x, z, r, false, col);
    circle(c, x, y, r, false, col);
    circle(c, z, y, r, false, col);
}

// Two rings at the ends of the straight part, four lines along it and a half circle over
// each end, both ways
static void draw_capsule(Vector3 a, Vector3 b, float r, Color col) {
    Vector3 up = Vector3Subtract(b, a);
    float len = Vector3Length(up);
    up = len > 1e-6f ? Vector3Scale(up, 1.0f / len) : (Vector3){ 0, 1, 0 };
    Vector3 x = Vector3Normalize(Vector3Perpendicular(up)), z = Vector3CrossProduct(up, x);
    circle(a, x, z, r, false, col);
    circle(b, x, z, r, false, col);
    Vector3 side[4] = { x, z, Vector3Negate(x), Vector3Negate(z) };
    for (int i = 0; i < 4; i++)
        Draw3D_Line(Vector3Add(a, Vector3Scale(side[i], r)), Vector3Add(b, Vector3Scale(side[i], r)), col);
    circle(b, x, up, r, true, col);
    circle(b, z, up, r, true, col);
    circle(a, x, Vector3Negate(up), r, true, col);
    circle(a, z, Vector3Negate(up), r, true, col);
}

static void draw_box(const PhysicsShape *s, Color c) {
    Vector3 ax[3] = { Vector3RotateByQuaternion((Vector3){ s->half_extents.x, 0, 0 }, s->rotation),
                      Vector3RotateByQuaternion((Vector3){ 0, s->half_extents.y, 0 }, s->rotation),
                      Vector3RotateByQuaternion((Vector3){ 0, 0, s->half_extents.z }, s->rotation) };
    Vector3 k[8];
    for (int i = 0; i < 8; i++)
        k[i] = Vector3Add(s->a, Vector3Add(Vector3Scale(ax[0], (i & 1) ? 1.0f : -1.0f),
               Vector3Add(Vector3Scale(ax[1], (i & 2) ? 1.0f : -1.0f), Vector3Scale(ax[2], (i & 4) ? 1.0f : -1.0f))));
    for (int i = 0; i < 8; i++)
        for (int b = 1; b < 8; b <<= 1)
            if (!(i & b)) Draw3D_Line(k[i], k[i | b], c);
}

static void draw_mesh(ModelCache *models, const CCollider *cc, const char *model_path, Matrix m, Color c) {
    const Vector3 *v = NULL;
    int n = ModelCache_Triangles(models, cc->mesh[0] ? cc->mesh : model_path, &v);
    if (n > MESH_MAX_TRIS) n = MESH_MAX_TRIS;
    for (int i = 0; i < n; i++) {
        Vector3 a = Vector3Transform(v[3 * i], m), b = Vector3Transform(v[3 * i + 1], m),
                d = Vector3Transform(v[3 * i + 2], m);
        Draw3D_Line(a, b, c); Draw3D_Line(b, d, c); Draw3D_Line(d, a, c);
    }
}

static bool in_play;
void ColliderView_ShowInPlay(bool on) { in_play = on; }
bool ColliderView_ShownInPlay(void) { return in_play; }

void ColliderView_Draw(void) {
    ComponentId col_id = World_FindComponent(ed.world, "Collider");
    if (!col_id) return;
    ComponentId ids[] = { col_id, ed.ids.world_transform };
    for (Query q = World_Query(ed.world, ids, 2); Query_Next(&q);) {
        const CCollider *cc = q.data[0];
        Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
        Color c = cc->is_trigger ? (Color){ 150, 240, 170, 160 } : (Color){ 60, 220, 90, 255 };
        if (cc->shape == PHYS_SHAPE_MESH) {
            if (!Selection_Has(q.entity)) continue;
            const CModel *model = World_GetRaw(ed.world, q.entity, ed.ids.model);
            if (model && strncmp(model->path, "gen:", 4) == 0) continue;     // a generated mesh (a spline's) is its own outline
            draw_mesh(ed.models, cc, model ? model->path : "", m, c);
            continue;
        }
        PhysicsShape s = Physics_ColliderShape(cc, m);
        switch (s.type) {
        case PHYS_SHAPE_SPHERE:  draw_sphere(s.a, s.radius, c); break;
        case PHYS_SHAPE_CAPSULE: draw_capsule(s.a, s.b, s.radius, c); break;
        default:                 draw_box(&s, c); break;
        }
    }
}
