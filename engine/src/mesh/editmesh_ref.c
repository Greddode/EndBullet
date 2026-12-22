// The EditMeshRef component and its system, EditMesh_Sync (editmesh.h)
#include "engine/editmesh.h"
#include "engine/scene.h"
#include "engine/physics.h"
#include "engine/scene_render.h"
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const collider_names[] = { "None", "Box", "Mesh" };
static const FieldInfo editmesh_ref_fields[] = {
    REFLECT_FIELD(CEditMeshRef, mesh, FIELD_ASSET, .tooltip = "The editable mesh (.emesh) this entity draws; the mesh tool edits it"),
    REFLECT_FIELD(CEditMeshRef, collider, FIELD_ENUM, .enum_names = collider_names, .enum_count = 3,
                  .tooltip = "Gives the entity a Collider of this shape when it has none (Box fits the mesh); None leaves colliders alone"),
};
const TypeInfo CEditMeshRefType = REFLECT_NAMED_TYPE(CEditMeshRef, "EditMeshRef", editmesh_ref_fields, NULL,
    .tooltip = "An editable mesh: drawn through this entity's Model, edited with the mesh tool");

int EditMesh_Sync(World *world, ModelCache *models) {
    if (!world) return 0;
    ComponentId ref_id = World_FindComponent(world, "EditMeshRef");
    if (ref_id == COMPONENT_NONE || World_ComponentCount(world, ref_id) == 0) return 0;
    ComponentId model_id = World_RegisterComponent(world, &CModelType);
    ComponentId col_id = World_RegisterComponent(world, &CColliderType);
    uint32_t n = World_ComponentCount(world, ref_id), k = 0;
    Entity *list = malloc((size_t)n * sizeof *list);
    if (!list) return 0;
    for (Query q = World_Query(world, &ref_id, 1); Query_Next(&q);) if (k < n) list[k++] = q.entity;
    int changed = 0;
    for (uint32_t i = 0; i < k; i++) {
        Entity entity = list[i];
        CEditMeshRef ref = *(const CEditMeshRef *)World_GetRaw(world, entity, ref_id);
        bool did = false;
        CModel *m = World_GetRaw(world, entity, model_id);
        if (!m) {
            if ((m = World_AddRaw(world, entity, model_id))) { Reflect_SetDefaults(&CModelType, m); m->tint = WHITE; m->path[0] = '\0'; }
            did = true;
        }
        if (m && strcmp(m->path, ref.mesh) != 0) { snprintf(m->path, sizeof m->path, "%s", ref.mesh); did = true; }
        if (ref.collider != EDITMESH_COLLIDER_NONE && ref.mesh[0] && !World_Has(world, entity, col_id)) {
            CCollider *c = World_AddRaw(world, entity, col_id);
            if (c) {
                Reflect_SetDefaults(&CColliderType, c);
                if (ref.collider == EDITMESH_COLLIDER_MESH) c->shape = PHYS_SHAPE_MESH;
                else {
                    BoundingBox b = models ? ModelCache_Bounds(models, ref.mesh) : (BoundingBox){ { -0.5f, 0, -0.5f }, { 0.5f, 1, 0.5f } };
                    c->shape = PHYS_SHAPE_BOX;
                    c->half_extents = Vector3Scale(Vector3Subtract(b.max, b.min), 0.5f);
                    c->offset = Vector3Scale(Vector3Add(b.min, b.max), 0.5f);
                }
                did = true;
            }
        }
        if (did) changed++;
    }
    free(list);
    return changed;
}
