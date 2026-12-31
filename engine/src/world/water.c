#include "engine/water.h"
#include "engine/scene.h"
#include "graphics/wind.h"
#include <math.h>

static const FieldInfo fields[] = {
    REFLECT_FIELD(CWater, size, FIELD_VEC2, .min = 1, .max = 20000, .step = 1, .tooltip = "Metres across (x, z), centred on the entity; its height is the surface"),
    REFLECT_FIELD(CWater, color, FIELD_COLOR, .tooltip = "The water's tint: with Clarity, the colour that gets furthest through it"),
    REFLECT_FIELD(CWater, opacity, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .visible_if = "clarity==0", .tooltip = "0 = clear, 1 = hides what is below"),
    REFLECT_FIELD(CWater, clarity, FIELD_F32, .min = 0, .max = 200, .step = 0.1f, .tooltip = "Metres one sees into it: 1 a muddy river, 5 a lake, 25 a clear sea. 0: a plain, calm sheet"),
    REFLECT_FIELD(CWater, deep_color, FIELD_COLOR, .visible_if = "clarity!=0", .tooltip = "What comes back from its depth"),
    REFLECT_FIELD(CWater, ripples, FIELD_F32, .min = 0, .max = 3, .step = 0.05f, .visible_if = "clarity!=0", .tooltip = "Small waves"),
    REFLECT_FIELD(CWater, waves, FIELD_F32, .min = 0, .max = 20, .step = 0.05f, .visible_if = "clarity!=0", .tooltip = "Metres from the lowest to the highest wave, about"),
    REFLECT_FIELD(CWater, wave_length, FIELD_F32, .min = 1, .max = 400, .step = 0.5f, .visible_if = "waves!=0", .tooltip = "Metres from one large wave to the next. They run the way the Wind blows"),
    REFLECT_FIELD(CWater, flow, FIELD_VEC2, .step = 0.05f, .visible_if = "clarity!=0", .tooltip = "Metres a second, x and z: a river"),
    REFLECT_FIELD(CWater, foam, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .visible_if = "clarity!=0", .drawer = "slider", .tooltip = "At the shore, and on high waves"),
    REFLECT_FIELD(CWater, caustics, FIELD_F32, .min = 0, .max = 2, .step = 0.01f, .visible_if = "clarity!=0", .drawer = "slider", .tooltip = "Moving lines of sunlight on the ground below"),
};

static const CWater defaults = { .size = { 200, 200 }, .color = { 40, 110, 140, 255 }, .opacity = 0.65f,
                                 .deep_color = { 12, 44, 52, 255 }, .ripples = 1, .wave_length = 14, .foam = 0.8f, .caustics = 0.6f };

const TypeInfo CWaterType = REFLECT_NAMED_TYPE(CWater, "Water", fields, &defaults,
                                               .tooltip = "A flat sheet of see-through water at this entity's height");

void Water_Waves(const CWater *w, double t, float out[20]) {
    // Each: how far it turns from the wind, its length and height as parts of the largest one's
    static const float kind[5][3] = { { 0, 1, 1 }, { 0.6f, 0.71f, 0.62f }, { -0.45f, 0.47f, 0.45f }, { 1.1f, 0.31f, 0.26f }, { -0.95f, 0.21f, 0.18f } };
    const Vector2 wind = Wind_Direction();
    const float way = atan2f(wind.x, wind.y), length = fmaxf(w->wave_length, 0.5f);
    for (int i = 0; i < 5; i++) {
        const float k = 2 * PI / (length * kind[i][1]), a = way + kind[i][0];
        out[i * 4] = sinf(a) * k;
        out[i * 4 + 1] = cosf(a) * k;
        out[i * 4 + 2] = fmaxf(w->waves, 0) * kind[i][2] * 0.55f;
        out[i * 4 + 3] = (float)fmod(t * sqrt(9.81 * (double)k), 2 * PI);
    }
}

static const CWater *highest(const World *world, float x, float z, float *level) {
    ComponentId ids[] = { World_FindComponent(world, CWaterType.name), World_FindComponent(world, "WorldTransform") };
    const CWater *best = NULL;
    *level = WATER_NONE;
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return NULL;
    for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q);) {
        const CWater *c = q.data[0];
        const Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
        if (x < m.m12 - c->size.x * 0.5f || x > m.m12 + c->size.x * 0.5f ||
            z < m.m14 - c->size.y * 0.5f || z > m.m14 + c->size.y * 0.5f) continue;
        if (m.m13 > *level) { *level = m.m13; best = c; }
    }
    return best;
}

float Water_WaveAt(const World *world, float x, float z) {
    float level;
    const CWater *w = highest(world, x, z, &level);
    if (!w || w->clarity <= 0 || w->waves <= 0) return level;
    const double t = GetTime();
    float k[20];
    Water_Waves(w, t, k);
    x -= (float)fmod((double)w->flow.x * t, 1e5);
    z -= (float)fmod((double)w->flow.y * t, 1e5);
    for (int i = 0; i < 5; i++) level += k[i * 4 + 2] * (expf(sinf(k[i * 4] * x + k[i * 4 + 1] * z - k[i * 4 + 3]) - 1) - 0.466f);
    return level;
}

const CWater *Water_Around(const World *world, Vector3 p, float *depth) {
    float level = 0;
    const CWater *w = world ? highest(world, p.x, p.z, &level) : NULL;
    if (!w || w->clarity <= 0 || p.y >= level + w->waves) return NULL;
    level = Water_WaveAt(world, p.x, p.z);
    *depth = level - p.y;
    return p.y < level ? w : NULL;
}

float Water_LevelAt(const World *world, float x, float z) {
    float level;
    highest(world, x, z, &level);
    return level;
}

float Water_Depth(const World *world, Vector3 p) {
    float level = Water_LevelAt(world, p.x, p.z);
    return level > WATER_NONE && p.y < level ? level - p.y : 0.0f;
}

bool Water_Contains(const World *world, Vector3 p) { return Water_Depth(world, p) > 0.0f; }
