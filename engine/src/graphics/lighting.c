// Lights (lighting.h): the Light component, gathering a scene's lights each frame, and the
// shader code that shades with them (lighting_internal.h).
#include "engine/lighting.h"
#include "engine/sky.h"
#include "engine/scene.h"
#include "engine/terrain.h"
#include "graphics/lighting_internal.h"
#include "graphics/shadows_internal.h"
#include "graphics/local_shadows.h"
#include "graphics/lamp_grid.h"
#include "graphics/light_volume.h"
#include <raymath.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char *const type_names[] = { "Directional", "Point", "Spot", "Area" };
static const char *const shadow_names[] = { "Off", "Hard", "Soft" };
static const char *const mode_names[] = { "Realtime", "Baked" };

static const FieldInfo fields[] = {
    REFLECT_FIELD(CLight, type, FIELD_ENUM, .enum_names = type_names, .enum_count = 4,
                  .tooltip = "Directional: the sun. Point: a bulb. Spot: a cone. Area: a glowing rectangle"),
    REFLECT_FIELD(CLight, color, FIELD_COLOR),
    REFLECT_FIELD(CLight, intensity, FIELD_F32, .min = 0, .max = 100, .step = 0.05f),
    REFLECT_FIELD(CLight, range, FIELD_F32, .min = 0.1f, .max = 1000, .step = 0.1f, .visible_if = "type!=Directional",
                  .tooltip = "Metres; the light fades to nothing there"),
    REFLECT_FIELD(CLight, spot_angle, FIELD_F32, .min = 1, .max = 179, .step = 0.5f, .visible_if = "type==Spot",
                  .tooltip = "The cone's full width, degrees"),
    REFLECT_FIELD(CLight, spot_softness, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider",
                  .visible_if = "type==Spot", .tooltip = "How much of the cone's edge fades out"),
    REFLECT_FIELD(CLight, area_size, FIELD_VEC2, .step = 0.05f, .visible_if = "type==Area", .tooltip = "Width and height, metres"),
    REFLECT_FIELD(CLight, ambient, FIELD_COLOR, .visible_if = "type==Directional", .tooltip = "Light from the sky, on everything; a Sky with Light above 0 takes its place"),
    REFLECT_FIELD(CLight, ambient_intensity, FIELD_F32, .min = 0, .max = 10, .step = 0.01f, .visible_if = "type==Directional"),
    REFLECT_FIELD(CLight, shadows, FIELD_ENUM, .enum_names = shadow_names, .enum_count = 3, .visible_if = "type==Directional",
                  .tooltip = "Hard: sharp edges. Soft: blurred edges"),
    REFLECT_FIELD(CLight, shadow_mode, FIELD_ENUM, .enum_names = mode_names, .enum_count = 2, .visible_if = "type==Directional",
                  .tooltip = "Realtime: follows moving things, near the camera. Baked: worked out once for the whole scene"),
    REFLECT_FIELD(CLight, shadow_strength, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider",
                  .tooltip = "How dark the shadows are"),
    REFLECT_FIELD(CLight, cast_shadows, FIELD_BOOL, .visible_if = "type!=Directional",
                  .tooltip = "Point and spot lights: things block the light. Costs frame time: only the nearest few lights that ask get shadows"),
    REFLECT_FIELD(CLight, shadow_cascades, FIELD_I32, .min = 1, .max = 3, .visible_if = "type==Directional",
                  .tooltip = "Realtime shadows in this many maps, each for a longer stretch from the camera: sharp near and far, at this many depth passes"),
    REFLECT_FIELD(CLight, shadow_distance, FIELD_F32, .min = 10, .max = 2000, .step = 1, .visible_if = "type==Directional",
                  .tooltip = "Realtime shadows reach this far from the camera"),
    REFLECT_FIELD(CLight, flare, FIELD_F32, .min = 0, .max = 10, .step = 0.05f, .visible_if = "type!=Directional",
                  .tooltip = "A lens flare this strong. Needs a PostFx with Flares on (the sun then has one by itself)"),
    REFLECT_FIELD(CLight, baked, FIELD_BOOL, .visible_if = "type!=Directional",
                  .tooltip = "Its light and shadows are baked into the LightVolumes, and it costs nothing afterwards. For lamps that never move or change"),
};

static const CLight defaults = {
    .type = LIGHT_POINT, .color = { 255, 244, 228, 255 }, .intensity = 3, .range = 10, .spot_angle = 50,
    .spot_softness = 0.3f, .area_size = { 2, 1 }, .ambient = { 90, 102, 122, 255 }, .ambient_intensity = 1,
    .shadows = SHADOWS_SOFT, .shadow_mode = SHADOWS_REALTIME, .shadow_strength = 0.85f, .shadow_distance = 120, .shadow_cascades = 1,
    .cast_shadows = false,
};

const TypeInfo CLightType = REFLECT_NAMED_TYPE(CLight, "Light", fields, &defaults,
                                               .tooltip = "Lights the scene: sun, bulb, spotlight or panel");

float Light_DefaultIntensity(LightType type) {
    switch (type) {
    case LIGHT_DIRECTIONAL: return 1;
    case LIGHT_SPOT:        return 8;
    case LIGHT_AREA:        return 4;
    default:                return 3;
    }
}

// ---------- Gathering ----------

typedef struct { float pos[4], color[4], dir[4], right[4], up[4]; float shadow[4]; float dist; LampReach reach; } GpuLight;   // shadow: first tile or -1, strength, wanted, full spot angle

#define LIGHT_STR_(x) #x
#define LIGHT_XSTR(x) LIGHT_STR_(x)
#define LAMP_CELLS_STR "8192"          // LAMP_CELLS
_Static_assert(LAMP_CELLS == 8192 && LAMP_WIDTH == 768 && LAMP_TEXELS == 6 && LAMP_LEVELS == 4, "the shader below has these numbers");
#define LOCAL_TILES_STR LIGHT_XSTR(LOCAL_SHADOW_TILES)
#define GATHER_MAX 8192                 // lights looked at each frame; the nearest LIGHT_MAX of them are used

static GpuLight lights[LIGHT_MAX];
static int      light_total;
static int      light_count;
static bool     has_sun;
static Vector3  sun_dir_now;
static CLight   sun_light;
static Entity   sun_entity;
static float    table[LAMP_ROWS * LAMP_WIDTH * 4];    // the lamps as the shaders read them (lamp_grid.h)
static LampGrid grid;
static Vector3  grid_eye, grid_base;
static bool     lamps_up;                              // the table is on the GPU
static int      lamps_row;

static Vector3 col3(Color c, float k) { return (Vector3){ c.r / 255.0f * k, c.g / 255.0f * k, c.b / 255.0f * k }; }

static int by_distance(const void *a, const void *b) {
    float x = ((const GpuLight *)a)->dist, y = ((const GpuLight *)b)->dist;
    return (x > y) - (x < y);
}

void Lighting_Collect(const World *world, Vector3 eye) {
    light_count = 0;
    has_sun = lamps_up = false;
    grid_eye = eye;
    ComponentId lid = world ? World_FindComponent(world, "Light") : COMPONENT_NONE;
    ComponentId wid = world ? World_FindComponent(world, "WorldTransform") : COMPONENT_NONE;
    if (lid == COMPONENT_NONE || wid == COMPONENT_NONE) return;
    static GpuLight all[GATHER_MAX];
    int n = 0;
    light_total = 0;
    bool in_volumes = LightVolume_Any(world);
    ComponentId ids[] = { lid, wid };
    for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q);) {
        const CLight *l = q.data[0];
        Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
        Vector3 pos = { m.m12, m.m13, m.m14 };
        Vector3 fwd = Vector3Normalize((Vector3){ -m.m8, -m.m9, -m.m10 });
        if (l->type == LIGHT_DIRECTIONAL) {
            if (!has_sun) { has_sun = true; sun_dir_now = fwd; sun_light = *l; sun_entity = q.entity; }
            continue;
        }
        if (l->intensity <= 0 || (l->baked && in_volumes)) continue;
        light_total++;
        if (n == GATHER_MAX) continue;
        GpuLight *g = &all[n++];
        Vector3 c = col3(l->color, l->intensity);
        Vector3 right = Vector3Normalize((Vector3){ m.m0, m.m1, m.m2 }), up = Vector3Normalize((Vector3){ m.m4, m.m5, m.m6 });
        float outer = cosf(fminf(l->spot_angle, 179.0f) * 0.5f * DEG2RAD);
        float inner = cosf(fminf(l->spot_angle, 179.0f) * 0.5f * (1.0f - Clamp(l->spot_softness, 0, 1)) * DEG2RAD);
        float hw = l->area_size.x * 0.5f, hh = l->area_size.y * 0.5f;
        memcpy(g->pos, (float[4]){ pos.x, pos.y, pos.z, fmaxf(l->range, 0.1f) }, 16);
        memcpy(g->color, (float[4]){ c.x, c.y, c.z, (float)l->type }, 16);
        memcpy(g->dir, (float[4]){ fwd.x, fwd.y, fwd.z, outer }, 16);
        memcpy(g->right, (float[4]){ right.x * hw, right.y * hw, right.z * hw, inner }, 16);
        memcpy(g->up, (float[4]){ up.x * hh, up.y * hh, up.z * hh, 0 }, 16);
        memcpy(g->shadow, (float[4]){ -1, l->shadow_strength, (l->cast_shadows && l->type != LIGHT_AREA) ? 1.0f : 0.0f,
                                      fminf(l->spot_angle, 170.0f) }, 16);
        g->reach = (LampReach){ pos, g->pos[3] };
        if (l->type == LIGHT_AREA) g->reach.reach += sqrtf(hw * hw + hh * hh);
        if (l->type == LIGHT_SPOT) {                             // the smallest sphere round the cone
            bool wide = outer < 0.70710678f;
            float half = wide ? g->pos[3] * outer : g->pos[3] * 0.5f / outer;
            g->reach = (LampReach){ Vector3Add(pos, Vector3Scale(fwd, half)), wide ? g->pos[3] * sqrtf(1 - outer * outer) : half };
        }
        g->dist = Vector3Distance(g->reach.at, eye) - g->reach.reach;          // reaching the camera counts
    }
    const CSky *sky = has_sun ? Sky_Find(world) : NULL;
    if (sky && sky->mode == SKY_REALISTIC && sky->color_sun) {       // red when it is low, none once it has set
        const Vector3 k = Air_Sun(Vector3Negate(sun_dir_now), sky->haze);
        sun_light.color.r = (unsigned char)((float)sun_light.color.r * k.x);
        sun_light.color.g = (unsigned char)((float)sun_light.color.g * k.y);
        sun_light.color.b = (unsigned char)((float)sun_light.color.b * k.z);
    }
    if (n > LIGHT_MAX) qsort(all, (size_t)n, sizeof all[0], by_distance);
    light_count = n < LIGHT_MAX ? n : LIGHT_MAX;
    memcpy(lights, all, sizeof all[0] * (size_t)light_count);
}

// Four metres and what is left: both exact as 16-bit floats, as far as 8 km
static void split(const float *v, Vector3 base, float *coarse, float *fine) {
    float d[3] = { v[0] - base.x, v[1] - base.y, v[2] - base.z };
    for (int a = 0; a < 3; a++) { coarse[a] = roundf(d[a] / 4) * 4; fine[a] = d[a] - coarse[a]; }
}

void Lighting_Upload(void) {
    if (light_count == 0 || lamps_up) return;
    static LampReach reach[LIGHT_MAX];
    for (int i = 0; i < light_count; i++) reach[i] = lights[i].reach;
    LampGrid_Build(reach, light_count, grid_eye, table, &grid);
    grid_base = (Vector3){ floorf(grid_eye.x / 64) * 64, floorf(grid_eye.y / 64) * 64, floorf(grid_eye.z / 64) * 64 };
    for (int i = 0; i < light_count; i++) {
        const GpuLight *g = &lights[i];
        float *t = table + (LAMP_CELLS + i * LAMP_TEXELS) * 4;
        split(g->pos, grid_base, t, t + 4);
        t[3] = g->pos[3]; t[7] = g->color[3];
        memcpy(t + 8, g->color, 12); t[11] = g->shadow[0];
        memcpy(t + 12, g->dir, 16);
        memcpy(t + 16, g->right, 16);
        memcpy(t + 20, g->up, 12); t[23] = g->shadow[1];
    }
    lamps_up = Environment_PutLamps(table, grid.rows, &lamps_row);
}

bool Lighting_Sun(Vector3 *dir, const CLight **light, Entity *entity) {
    if (!has_sun) return false;
    if (dir) *dir = sun_dir_now;
    if (light) *light = &sun_light;
    if (entity) *entity = sun_entity;
    return true;
}

int Lighting_Count(void) { return light_count; }

bool Lighting_Local(int i, LocalLight *out) {
    if (i < 0 || i >= light_count) return false;
    const GpuLight *g = &lights[i];
    *out = (LocalLight){ .pos = { g->pos[0], g->pos[1], g->pos[2] }, .dir = { g->dir[0], g->dir[1], g->dir[2] },
                         .range = g->pos[3], .spot_angle = g->shadow[3], .point = g->color[3] < 1.5f,
                         .wanted = g->shadow[2] > 0.5f && g->shadow[1] > 0, .dist = g->dist };
    return true;
}
void Lighting_SetShadowTile(int i, int first_tile) {
    if (i < 0 || i >= light_count || lights[i].shadow[0] == (float)first_tile) return;
    lights[i].shadow[0] = (float)first_tile;
    lamps_up = false;
}
int Lighting_Total(void) { return light_total; }

// ---------- Shaders ----------

// Every light on a point, one source for both languages (V3 and so on: environment.h). The lamps come from the table that
// lamp_grid.h describes: the cell P is in, its list, and six texels for each lamp in it.
#define LIT_FS \
    "float eb_shadow(" V3 " P, " V3 " N) { return eb_shadow_soft(P, N, ebShadow.y > 1.5 ? 2 : 0); }\n" \
    V4 " eb_lamp(int i) { return eb_env_texel(i % 768, int(ebCount.y + 0.5) + i / 768); }\n" \
    "int eb_lamp_cell(" V3 " P) {\n" \
    "    for (int l = 0; l < 4; l++) {\n" \
    "        " V3 " c = floor((P - ebLampGrid[l].xyz) / ebLampGrid[l].w); if (l == 3) c = clamp(c, " V3 "(0.0, 0.0, 0.0), " V3 "(15.0, 7.0, 15.0));\n" \
    "        if (c.x >= 0.0 && c.y >= 0.0 && c.z >= 0.0 && c.x < 16.0 && c.y < 8.0 && c.z < 16.0) return l * 2048 + int(c.y) * 256 + int(c.z) * 16 + int(c.x);\n" \
    "    }\n" \
    "    return 0;\n" \
    "}\n" \
    V3 " eb_lamps(" V3 " albedo, float metallic, float rough, " V3 " N, " V3 " V, " V3 " P, " V3 " coat, " V3 " Ng) {\n" \
    "    " V3 " c = " V3 "(0.0, 0.0, 0.0); if (ebCount.x < 0.5) return c;\n" \
    "    " V4 " cell = eb_lamp(eb_lamp_cell(P)), four = " V4 "(0.0, 0.0, 0.0, 0.0); int list = int(cell.y + 0.5) * 768 + int(cell.x + 0.5), many = int(cell.z + 0.5);\n" \
    "    for (int n = 0; n < many; n++) {\n" \
    "        int k = n % 4; if (k == 0) four = eb_lamp(list + n / 4);\n" \
    "        int i = " LAMP_CELLS_STR " + int((k == 0 ? four.x : k == 1 ? four.y : k == 2 ? four.z : four.w) + 0.5) * 6;\n" \
    /* its place, less ebLampBase, in two parts (coarse and fine: the numbers are 16 bits) with the range and the kind */ \
    "        " V4 " a = eb_lamp(i), b = eb_lamp(i + 1); float type = b.w, f = 1.0; " V3 " toP = (P - ebLampBase.xyz) - a.xyz - b.xyz, Lp = -toP;\n"  \
    "        " V4 " dir = " V4 "(0.0, 0.0, 0.0, 0.0); if (type > 1.5) dir = eb_lamp(i + 3);\n" \
    "        if (type > 2.5) {\n"                 /* a rectangle: from its nearest point */ \
    "            float side = dot(toP, dir.xyz); if (side <= 0.0) continue;\n" \
    "            " V3 " rx = eb_lamp(i + 4).xyz, ry = eb_lamp(i + 5).xyz, q = toP - dir.xyz * side;\n" \
    "            Lp += rx * clamp(dot(q, rx) / max(dot(rx, rx), 1e-6), -1.0, 1.0) + ry * clamp(dot(q, ry) / max(dot(ry, ry), 1e-6), -1.0, 1.0);\n" \
    "            f = clamp(side / max(length(Lp), 1e-3), 0.0, 1.0);\n" \
    "        }\n" \
    "        float d = length(Lp); if (d >= a.w) continue; " V3 " L = Lp / max(d, 1e-4);\n" \
    "        float x = d / a.w, w = clamp(1.0 - x * x * x * x, 0.0, 1.0); f *= w * w / (d * d + 1.0);\n" \
    "        if (type > 1.5 && type < 2.5) f *= smoothstep(dir.w, max(eb_lamp(i + 4).w, dir.w + 1e-3), dot(-L, dir.xyz));\n" \
    "        if (f <= 0.0) continue;\n" \
    "        " V4 " colour = eb_lamp(i + 2);\n"   /* and its first shadow map, or -1 */ \
    "        " V3 " bright = colour.rgb * f;\n" \
    "        if (type < 2.5 && colour.w > -0.5) bright *= eb_bleed(eb_local_shadow_soft(colour.w, eb_lamp(i + 5).w, type, toP, P, (coat.z > 0.0 && dot(N, L) < 0.0 ? -N : N) * (1.0 + 2.0 * ebSkin.w), 1), 1.0 - eb_lamp(i + 5).w);\n" \
    "        c += eb_direct(albedo, metallic, rough, N, V, L, bright, coat, Ng);\n" \
    "    }\n" \
    "    return c;\n" \
    "}\n" \
    /* eb_lit with occlusion (1: open), a clear layer (coat: strength, roughness, on the normal Ng) and thin things light comes through (coat.z) */ \
    V3 " eb_lit_full(" V3 " albedo, float metallic, float rough, " V3 " N, " V3 " P, float occlusion, " V3 " coat, " V3 " Ng) {\n" \
    "    " V3 " V = normalize(ebView.xyz - P);\n" \
    "    " V3 " c = eb_ambient(albedo, metallic, rough, N, P, V, occlusion, coat.xy, Ng);\n" \
    "    " V3 " toSun = -normalize(ebSunDir.xyz); " V3 " Ns = coat.z > 0.0 && dot(N, toSun) < 0.0 ? -N : N;\n" \
    "    c += eb_direct(albedo, metallic, rough, N, V, toSun, ebSunColor.rgb * eb_cloud_shade(P), coat, Ng) * eb_bleed(eb_shadow(P, Ns * (1.0 + 2.0 * ebSkin.w)), 1.0 - ebShadow.x);\n" \
    "    return c + eb_lamps(albedo, metallic, rough, N, V, P, coat, Ng);\n" \
    "}\n"

#if defined(RLC_HLSL)
// A target's rows lie as OpenGL leaves them (r_clip in render.c), so a shadow map is read with v running up, as in GLSL; the depth
// it holds is what the depth shaders write, 0 to 1.
const char *const LIGHTING_FS =
    "cbuffer eb_lights : register(b1) {\n"
    "    float4 ebSunDir; float4 ebSunColor; float4 ebAmbient; float4 ebFog; float4 ebView; float4 ebCount;\n"
    "    float4 ebLampBase; float4 ebLampGrid[4];\n"
    "    float4x4 ebShadowVP[3]; float4 ebShadow; float4 ebCascade; float4 ebCascadeB;\n"
    "    float4x4 ebLocalVP[" LOCAL_TILES_STR "];\n"
    ENV_UNIFORMS
    "};\n"
    "Texture2D shadowMap : register(t7); SamplerState shadowMap_smp : register(s7);\n"
    "Texture2D shadowMap1 : register(t9);\n"
    "Texture2D shadowMap2 : register(t10);\n"
    "Texture2D localShadowMap : register(t8);\n"
    "float3 eb_brdf(float3 albedo, float metallic, float rough, float3 N, float3 V, float3 L, float3 radiance) {\n"
    "    float NdL = max(dot(N, L), 0.0); if (NdL <= 0.0) return float3(0.0, 0.0, 0.0);\n"
    "    float3 H = normalize(V + L); float NdV = max(dot(N, V), 1e-4); float NdH = max(dot(N, H), 0.0); float VdH = max(dot(V, H), 0.0);\n"
    "    float a = max(rough * rough, 0.002); float a2 = a * a; float dn = NdH * NdH * (a2 - 1.0) + 1.0; float D = a2 / (3.14159 * dn * dn);\n"
    "    float k = (rough + 1.0) * (rough + 1.0) / 8.0; float G = (NdV / (NdV * (1.0 - k) + k)) * (NdL / (NdL * (1.0 - k) + k));\n"
    "    float3 F0 = lerp(float3(0.04, 0.04, 0.04), albedo, metallic); float3 F = F0 + (1.0 - F0) * pow(1.0 - VdH, 5.0);\n"
    "    float3 spec = D * G * F / (4.0 * NdV * NdL + 1e-4); float3 kd = (1.0 - F) * (1.0 - metallic);\n"
    "    return (kd * albedo + spec * 3.14159) * radiance * NdL;\n"
    "}\n"
    ENVIRONMENT_FS
    "float eb_shadow_soft(float3 P, float3 N, int r) {\n"
    "    if (ebShadow.y < 0.5) return 1.0;\n"
    "    float dist = length(P - ebView.xyz); int c = 0;\n"
    "    if (ebCascade.x > 1.5 && dist > ebCascade.y) c = 1;\n"
    "    if (ebCascade.x > 2.5 && dist > ebCascade.z) c = 2;\n"
    "    float4 s = mul(ebShadowVP[c], float4(P + N * ebShadow.w * (c == 0 ? 1.0 : c == 1 ? ebCascadeB.y : ebCascadeB.z), 1.0)); s.xyz /= s.w;\n"
    "    float2 uv = s.xy * 0.5 + 0.5; float z = s.z * 0.5 + 0.5;\n"
    "    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0 || z > 1.0) return 1.0;\n"
    "    float lit = 0.0; float n = 0.0;\n"
    "    for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) {\n"
    "        float2 q = uv + float2(x, y) * ebShadow.z; float d;\n"
    "        if (c == 0) d = shadowMap.SampleLevel(shadowMap_smp, q, 0).r; else if (c == 1) d = shadowMap1.SampleLevel(shadowMap_smp, q, 0).r; else d = shadowMap2.SampleLevel(shadowMap_smp, q, 0).r;\n"
    "        lit += z - 0.0015 <= d ? 1.0 : 0.0; n += 1.0;\n"
    "    }\n"
    "    return lerp(1.0, lit / n, ebShadow.x);\n"
    "}\n"
    "float eb_local_shadow_soft(float first, float strength, float type, float3 toP, float3 P, float3 N, int r) {\n"
    "    int tile = int(first + 0.5);\n"
    "    if (type < 1.5) {\n"
    "        float3 a = abs(toP); int face;\n"
    "        if (a.x >= a.y && a.x >= a.z) face = toP.x > 0.0 ? 0 : 1; else if (a.y >= a.z) face = toP.y > 0.0 ? 2 : 3; else face = toP.z > 0.0 ? 4 : 5;\n"
    "        tile += face;\n"
    "    }\n"
    "    float4 s = mul(ebLocalVP[tile], float4(P + N * 0.04, 1.0)); if (s.w <= 0.05) return 1.0;\n"
    "    float2 ndc = s.xy / s.w; if (abs(ndc.x) > 1.0 || abs(ndc.y) > 1.0) return 1.0;\n"
    "    float2 an = ndc * 0.25 + float2(-0.75 + 0.5 * (float)(tile % 4), -0.75 + 0.5 * (float)(tile / 4));\n"
    "    float2 uv = an * 0.5 + 0.5; float z = s.w * 0.01;\n"
    "    float lit = 0.0;\n"
    "    for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) {\n"
    "        float d = localShadowMap.SampleLevel(shadowMap_smp, uv + float2(x, y) / 2048.0, 0).r;\n"
    "        lit += z - 0.0006 - z * 0.012 <= d ? 1.0 : 0.0;\n"
    "    }\n"
    "    return lerp(1.0, lit / float((2 * r + 1) * (2 * r + 1)), strength);\n"
    "}\n"
    LIT_FS
    "float3 eb_lit(float3 albedo, float metallic, float rough, float3 N, float3 P) { return eb_lit_full(albedo, metallic, rough, N, P, 1.0, float3(0.0, 0.1, 0.0), N); }\n"
    "float3 eb_fog(float3 c, float3 P) { float f = 1.0 - exp(-ebFog.w * max(length(ebView.xyz - P) - ebView.w, 0.0)); return lerp(c, ebFog.rgb, saturate(f)); }\n";
#else
const char *const LIGHTING_FS =
    "uniform vec4 ebSunDir;\n"
    "uniform vec4 ebSunColor;\n"
    "uniform vec4 ebAmbient;\n"
    "uniform vec4 ebFog;\n"
    "uniform vec4 ebView;\n"
    "uniform vec4 ebCount;\n"
    "uniform vec4 ebLampBase;\n"
    "uniform vec4 ebLampGrid[4];\n"
    "uniform mat4 ebShadowVP[3];\n"
    "uniform vec4 ebShadow;\n"
    "uniform vec4 ebCascade;\n"
    "uniform vec4 ebCascadeB;\n"
    "uniform sampler2D shadowMap;\n"
    "uniform sampler2D shadowMap1;\n"
    "uniform sampler2D shadowMap2;\n"
    "uniform mat4 ebLocalVP[" LOCAL_TILES_STR "];\n"
    "uniform sampler2D localShadowMap;\n"
    ENV_UNIFORMS
    "vec3 eb_brdf(vec3 albedo, float metallic, float rough, vec3 N, vec3 V, vec3 L, vec3 radiance) {\n"
    "    float NdL = max(dot(N, L), 0.0); if (NdL <= 0.0) return vec3(0.0);\n"
    "    vec3 H = normalize(V + L); float NdV = max(dot(N, V), 1e-4); float NdH = max(dot(N, H), 0.0); float VdH = max(dot(V, H), 0.0);\n"
    "    float a = max(rough * rough, 0.002); float a2 = a * a; float dn = NdH * NdH * (a2 - 1.0) + 1.0; float D = a2 / (3.14159 * dn * dn);\n"
    "    float k = (rough + 1.0) * (rough + 1.0) / 8.0; float G = (NdV / (NdV * (1.0 - k) + k)) * (NdL / (NdL * (1.0 - k) + k));\n"
    "    vec3 F0 = mix(vec3(0.04), albedo, metallic); vec3 F = F0 + (1.0 - F0) * pow(1.0 - VdH, 5.0);\n"
    "    vec3 spec = D * G * F / (4.0 * NdV * NdL + 1e-4); vec3 kd = (1.0 - F) * (1.0 - metallic);\n"
    "    return (kd * albedo + spec * 3.14159) * radiance * NdL;\n"
    "}\n"
    ENVIRONMENT_FS
    "float eb_shadow_soft(vec3 P, vec3 N, int r) {\n"
    "    if (ebShadow.y < 0.5) return 1.0;\n"
    "    float dist = length(P - ebView.xyz); int c = 0;\n"
    "    if (ebCascade.x > 1.5 && dist > ebCascade.y) c = 1;\n"
    "    if (ebCascade.x > 2.5 && dist > ebCascade.z) c = 2;\n"
    "    vec4 s = ebShadowVP[c] * vec4(P + N * ebShadow.w * (c == 0 ? 1.0 : c == 1 ? ebCascadeB.y : ebCascadeB.z), 1.0); s.xyz /= s.w;\n"
    "    vec2 uv = s.xy * 0.5 + 0.5; float z = s.z * 0.5 + 0.5;\n"
    "    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0 || z > 1.0) return 1.0;\n"
    "    float lit = 0.0; float n = 0.0;\n"
    "    for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) {\n"
    "        vec2 q = uv + vec2(x, y) * ebShadow.z; float d;\n"
    "        if (c == 0) d = textureLod(shadowMap, q, 0.0).r; else if (c == 1) d = textureLod(shadowMap1, q, 0.0).r; else d = textureLod(shadowMap2, q, 0.0).r;\n"
    "        lit += z - 0.0015 <= d ? 1.0 : 0.0; n += 1.0;\n"
    "    }\n"
    "    return mix(1.0, lit / n, ebShadow.x);\n"
    "}\n"
    "float eb_local_shadow_soft(float first, float strength, float type, vec3 toP, vec3 P, vec3 N, int r) {\n"
    "    int tile = int(first + 0.5);\n"
    "    if (type < 1.5) {\n"
    "        vec3 a = abs(toP); int face;\n"
    "        if (a.x >= a.y && a.x >= a.z) face = toP.x > 0.0 ? 0 : 1; else if (a.y >= a.z) face = toP.y > 0.0 ? 2 : 3; else face = toP.z > 0.0 ? 4 : 5;\n"
    "        tile += face;\n"
    "    }\n"
    "    vec4 s = ebLocalVP[tile] * vec4(P + N * 0.04, 1.0); if (s.w <= 0.05) return 1.0;\n"
    "    vec2 ndc = s.xy / s.w; if (abs(ndc.x) > 1.0 || abs(ndc.y) > 1.0) return 1.0;\n"
    "    vec2 an = ndc * 0.25 + vec2(-0.75 + 0.5 * float(tile % 4), -0.75 + 0.5 * float(tile / 4));\n"
    "    vec2 uv = an * 0.5 + 0.5; float z = s.w * 0.01;\n"
    "    float lit = 0.0;\n"
    "    for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) {\n"
    "        float d = textureLod(localShadowMap, uv + vec2(x, y) / 2048.0, 0.0).r;\n"
    "        lit += z - 0.0006 - z * 0.012 <= d ? 1.0 : 0.0;\n"
    "    }\n"
    "    return mix(1.0, lit / float((2 * r + 1) * (2 * r + 1)), strength);\n"
    "}\n"
    LIT_FS
    "vec3 eb_lit(vec3 albedo, float metallic, float rough, vec3 N, vec3 P) { return eb_lit_full(albedo, metallic, rough, N, P, 1.0, vec3(0.0, 0.1, 0.0), N); }\n"
    "vec3 eb_fog(vec3 c, vec3 P) { float f = 1.0 - exp(-ebFog.w * max(length(ebView.xyz - P) - ebView.w, 0.0)); return mix(c, ebFog.rgb, clamp(f, 0.0, 1.0)); }\n";
#endif

void Lighting_Locate(RenderShader s, LightingLocs *l) {
    l->sun_dir = Render_ShaderLocation(s, "ebSunDir");
    l->sun_color = Render_ShaderLocation(s, "ebSunColor");
    l->ambient = Render_ShaderLocation(s, "ebAmbient");
    l->fog = Render_ShaderLocation(s, "ebFog");
    l->view = Render_ShaderLocation(s, "ebView");
    l->count = Render_ShaderLocation(s, "ebCount");
    l->lamp_base = Render_ShaderLocation(s, "ebLampBase");
    l->lamp_grid = Render_ShaderLocation(s, "ebLampGrid");
    l->shadow_vp = Render_ShaderLocation(s, "ebShadowVP");
    l->shadow = Render_ShaderLocation(s, "ebShadow");
    l->shadow_map = Render_ShaderLocation(s, "shadowMap");
    l->shadow_map1 = Render_ShaderLocation(s, "shadowMap1");
    l->shadow_map2 = Render_ShaderLocation(s, "shadowMap2");
    l->cascade = Render_ShaderLocation(s, "ebCascade");
    l->cascade_b = Render_ShaderLocation(s, "ebCascadeB");
    l->local_vp = Render_ShaderLocation(s, "ebLocalVP");
    l->local_map = Render_ShaderLocation(s, "localShadowMap");
    Environment_Locate(s, &l->env);
}

void Lighting_Apply(RenderShader s, const LightingLocs *l, Vector3 eye) {
    Vector3 dir, sun, amb, fog;
    float fog_density;
    Terrain_GetLighting(&dir, &sun, &amb);
    Terrain_GetFog(&fog, &fog_density);
    if (has_sun) {
        dir = sun_dir_now;
        sun = col3(sun_light.color, sun_light.intensity);
        amb = col3(sun_light.ambient, sun_light.ambient_intensity);
    }
    float v[4];
    memcpy(v, (float[4]){ dir.x, dir.y, dir.z, 0 }, 16); Render_SetUniform(s, l->sun_dir, v, 16);
    memcpy(v, (float[4]){ sun.x, sun.y, sun.z, 0 }, 16); Render_SetUniform(s, l->sun_color, v, 16);
    memcpy(v, (float[4]){ amb.x, amb.y, amb.z, 0 }, 16); Render_SetUniform(s, l->ambient, v, 16);
    memcpy(v, (float[4]){ fog.x, fog.y, fog.z, fog_density }, 16); Render_SetUniform(s, l->fog, v, 16);
    memcpy(v, (float[4]){ eye.x, eye.y, eye.z, Terrain_FogStart() }, 16); Render_SetUniform(s, l->view, v, 16);
    memcpy(v, (float[4]){ lamps_up ? (float)light_count : 0, (float)lamps_row, 0, 0 }, 16); Render_SetUniform(s, l->count, v, 16);
    if (lamps_up) {
        memcpy(v, (float[4]){ grid_base.x, grid_base.y, grid_base.z, 0 }, 16); Render_SetUniform(s, l->lamp_base, v, 16);
        Render_SetUniform(s, l->lamp_grid, grid.level, (int)sizeof grid.level);
    }
    Shadows_Apply(s, l);
    LocalShadows_Apply(s, l->local_vp, l->local_map);
    Environment_Apply(s, &l->env);
}
