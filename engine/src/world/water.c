#include "engine/water.h"
#include "engine/scene.h"

static const FieldInfo fields[] = {
    REFLECT_FIELD(CWater, size, FIELD_VEC2, .min = 1, .max = 20000, .step = 1, .tooltip = "Metres across (x, z), centred on the entity; its height is the surface"),
    REFLECT_FIELD(CWater, color, FIELD_COLOR, .tooltip = "The water's tint"),
    REFLECT_FIELD(CWater, opacity, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .tooltip = "0 = clear, 1 = hides what is below"),
};

static const CWater defaults = { { 200, 200 }, { 40, 110, 140, 255 }, 0.65f };

const TypeInfo CWaterType = REFLECT_NAMED_TYPE(CWater, "Water", fields, &defaults,
                                               .tooltip = "A flat sheet of see-through water at this entity's height");

float Water_LevelAt(const World *world, float x, float z) {
    ComponentId ids[] = { World_FindComponent(world, CWaterType.name), World_FindComponent(world, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return WATER_NONE;
    float best = WATER_NONE;
    for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q);) {
        const CWater *c = q.data[0];
        const Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
        if (x < m.m12 - c->size.x * 0.5f || x > m.m12 + c->size.x * 0.5f ||
            z < m.m14 - c->size.y * 0.5f || z > m.m14 + c->size.y * 0.5f) continue;
        if (m.m13 > best) best = m.m13;
    }
    return best;
}

float Water_Depth(const World *world, Vector3 p) {
    float level = Water_LevelAt(world, p.x, p.z);
    return level > WATER_NONE && p.y < level ? level - p.y : 0.0f;
}

bool Water_Contains(const World *world, Vector3 p) { return Water_Depth(world, p) > 0.0f; }
