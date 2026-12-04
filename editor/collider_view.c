#include "editor.h"
#include "engine/physics.h"
#include <raymath.h>

// Colliders in the viewport, as green wireframes: spheres, capsules and boxes always, a
// mesh collider's triangles while its entity is selected (a big mesh is a lot of lines).
// Triggers are drawn paler.

#define MESH_MAX_TRIS 20000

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
            if (!(i & b)) DrawLine3D(k[i], k[i | b], c);
}

static void draw_mesh(ModelCache *models, const CCollider *cc, const char *model_path, Matrix m, Color c) {
    const Vector3 *v = NULL;
    int n = ModelCache_Triangles(models, cc->mesh[0] ? cc->mesh : model_path, &v);
    if (n > MESH_MAX_TRIS) n = MESH_MAX_TRIS;
    Matrix off = MatrixMultiply(MatrixTranslate(cc->offset.x, cc->offset.y, cc->offset.z), m);
    for (int i = 0; i < n; i++) {
        Vector3 a = Vector3Transform(v[3 * i], off), b = Vector3Transform(v[3 * i + 1], off),
                d = Vector3Transform(v[3 * i + 2], off);
        DrawLine3D(a, b, c); DrawLine3D(b, d, c); DrawLine3D(d, a, c);
    }
}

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
            draw_mesh(ed.models, cc, model ? model->path : "", m, c);
            continue;
        }
        PhysicsShape s = Physics_ColliderShape(cc, m);
        switch (s.type) {
        case PHYS_SHAPE_SPHERE:  DrawSphereWires(s.a, s.radius, 8, 12, c); break;
        case PHYS_SHAPE_CAPSULE: DrawCapsuleWires(s.a, s.b, s.radius, 12, 4, c); break;
        default:                 draw_box(&s, c); break;
        }
    }
}
