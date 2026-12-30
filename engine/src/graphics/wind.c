#include "graphics/wind.h"
#include <math.h>
#include <raylib.h>

static const FieldInfo fields[] = {
    REFLECT_FIELD(CWind, direction, FIELD_F32, .min = -360, .max = 360, .step = 5, .tooltip = "Degrees it blows towards: 0 is +z, 90 is +x"),
    REFLECT_FIELD(CWind, strength, FIELD_F32, .min = 0, .max = 3, .step = 0.05f, .drawer = "slider", .tooltip = "0 still, 0.5 a breeze, 1 windy, 2 a storm"),
    REFLECT_FIELD(CWind, gusts, FIELD_F32, .min = 0, .max = 1, .step = 0.05f, .drawer = "slider", .tooltip = "0 blows evenly, 1 comes and goes in waves"),
    REFLECT_FIELD(CWind, speed, FIELD_F32, .min = 0, .max = 3, .step = 0.05f, .drawer = "slider", .tooltip = "How quickly things sway"),
};
static const CWind defaults = { .direction = 60, .strength = 0.5f, .gusts = 0.5f, .speed = 1 };
const TypeInfo CWindType = REFLECT_NAMED_TYPE(CWind, "Wind", fields, &defaults, .tooltip = "How the air moves: grass, and materials with Wind, sway in it");

static float now[8];                    // as ebWind has it
static double clock_at, phase;          // the phase moves on by speed, so changing the speed does not make things jump

static CWind wind_of(const World *world) {
    ComponentId id = world ? World_FindComponent(world, CWindType.name) : COMPONENT_NONE;
    if (id != COMPONENT_NONE) for (Query q = World_Query((World *)world, &id, 1); Query_Next(&q);) return *(const CWind *)q.data[0];
    return defaults;
}

void Wind_Collect(const World *world) {
    CWind w = wind_of(world);
    double t = GetTime(), step = t - clock_at;
    if (step < 0 || step > 1) step = 0;
    clock_at = t;
    phase = fmod(phase + step * (double)w.speed, 7200.0);
    now[0] = sinf(w.direction * DEG2RAD);
    now[1] = cosf(w.direction * DEG2RAD);
    now[2] = fmaxf(w.strength, 0);
    now[3] = (float)phase;
    now[4] = w.gusts < 0 ? 0 : w.gusts > 1 ? 1 : w.gusts;
}

Vector2 Wind_Direction(void) { return now[0] == 0 && now[1] == 0 ? (Vector2){ 0, 1 } : (Vector2){ now[0], now[1] }; }

void Wind_Locate(RenderShader s, WindLocs *l) {
    l->wind = Render_ShaderLocation(s, "ebWind");
    l->mat = Render_ShaderLocation(s, "matWind");
}

void Wind_Apply(RenderShader s, const WindLocs *l, const float material[4]) {
    if (l->wind >= 0) Render_SetUniform(s, l->wind, now, 32);
    if (l->mat >= 0) Render_SetUniform(s, l->mat, material, 16);
}

Vector3 Wind_At(const World *world, Vector3 p) {
    CWind w = wind_of(world);
    float x = sinf(w.direction * DEG2RAD), z = cosf(w.direction * DEG2RAD), t = (float)phase;
    float gust = 0.5f + 0.5f * sinf(t * 0.8f - (p.x * x + p.z * z) * 0.15f + 1.7f * sinf(p.x * 0.061f + p.z * 0.047f + t * 0.13f));     // eb_gust
    float g = w.gusts < 0 ? 0 : w.gusts > 1 ? 1 : w.gusts, k = fmaxf(w.strength, 0) * (1 - g + g * 2 * gust * gust);
    return (Vector3){ x * k, 0, z * k };
}
