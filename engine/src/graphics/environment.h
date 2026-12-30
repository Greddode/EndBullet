#ifndef ENGINE_ENVIRONMENT_H
#define ENGINE_ENVIRONMENT_H
// The light around things: the sky's (sky.h) and the reflection probes' (reflection_probe.h).
//
// Every surrounding is kept in one image, the atlas: a slot for the sky and one per probe in use.
// A slot holds the picture of all directions as an octahedral map (the sphere unfolded onto a
// square), once sharp, five times blurred as rougher and rougher surfaces reflect it, and once as
// the light that falls on a matte surface. The lit shaders read it with eb_env (ENVIRONMENT_FS,
// inside LIGHTING_FS). One image rather than cube maps, so any number of surroundings costs a
// shader one texture, and the drawing layer needs nothing new.
#include "engine/ecs.h"
#include "engine/render.h"
#include "engine/scene_render.h"
#include "engine/reflection_probe.h"
#include <raylib.h>

struct Terrain;

#define ENV_PROBES 11                    // used at a time (the atlas has this many slots, and the sky's)
#define ENV_STR_(x) #x
#define ENV_XSTR(x) ENV_STR_(x)

// Before the frame's lights and shadows: brings the sky's slot up to date and captures probes
// that are due (drawing the scene, with lights and shadows of its own).
void Environment_Update(const World *world, ModelCache *c, const char *root, struct Terrain *terrain, Vector3 eye);   // root: the project's folder
void Environment_Unload(void);
bool Environment_Capturing(void);        // the scene is being drawn for a probe

struct CSky;
bool environment_draw_sky(const struct CSky *sky, const char *root);   // the background, where the picture is worked out (Gradient); false: no shader

typedef struct { int strength, atlas_size, pos, row_x, row_y, row_z, half, info, map; } EnvironmentLocs;
void Environment_Locate(RenderShader s, EnvironmentLocs *l);
void Environment_Apply(RenderShader s, const EnvironmentLocs *l);

// The octahedral map: a direction as a point of the unit square, and back (points outside the square are
// wrapped over its edges). The shaders do the same.
Vector2 Environment_Encode(Vector3 dir);
Vector3 Environment_Decode(Vector2 at);

// ---------- Shader text, one source for both languages ----------
#if defined(RLC_HLSL)
    #define V2 "float2"
    #define V3 "float3"
    #define V4 "float4"
    #define ENV_UNIFORMS \
        "    float4 ebEnv; float4 ebEnvAtlas; float4 ebProbePos[" ENV_XSTR(ENV_PROBES) "]; float4 ebProbeX[" ENV_XSTR(ENV_PROBES) "]; float4 ebProbeY[" ENV_XSTR(ENV_PROBES) "];\n" \
        "    float4 ebProbeZ[" ENV_XSTR(ENV_PROBES) "]; float4 ebProbeHalf[" ENV_XSTR(ENV_PROBES) "]; float4 ebProbeInfo[" ENV_XSTR(ENV_PROBES) "];\n"
    #define ENV_TAP \
        "Texture2D envMap : register(t15); SamplerState envMap_smp : register(s10);\n" \
        "float3 eb_env_tap(float2 at) { return envMap.SampleLevel(envMap_smp, at, 0).rgb; }\n"
#else
    #define V2 "vec2"
    #define V3 "vec3"
    #define V4 "vec4"
    #define ENV_UNIFORMS \
        "uniform vec4 ebEnv; uniform vec4 ebEnvAtlas; uniform vec4 ebProbePos[" ENV_XSTR(ENV_PROBES) "]; uniform vec4 ebProbeX[" ENV_XSTR(ENV_PROBES) "]; uniform vec4 ebProbeY[" ENV_XSTR(ENV_PROBES) "];\n" \
        "uniform vec4 ebProbeZ[" ENV_XSTR(ENV_PROBES) "]; uniform vec4 ebProbeHalf[" ENV_XSTR(ENV_PROBES) "]; uniform vec4 ebProbeInfo[" ENV_XSTR(ENV_PROBES) "];\n"
    #define ENV_TAP \
        "uniform sampler2D envMap;\n" \
        "vec3 eb_env_tap(vec2 at) { return textureLod(envMap, at, 0.0).rgb; }\n"
#endif

// A direction to the unit square
#define OCT_FS \
    V2 " eb_oct(" V3 " d) {\n" \
    "    d /= abs(d.x) + abs(d.y) + abs(d.z);\n" \
    "    " V2 " p = " V2 "(d.x, d.z);\n" \
    "    if (d.y < 0.0) p = " V2 "((1.0 - abs(d.z)) * (d.x >= 0.0 ? 1.0 : -1.0), (1.0 - abs(d.x)) * (d.z >= 0.0 ? 1.0 : -1.0));\n" \
    "    return p * 0.5 + 0.5;\n" \
    "}\n"

// Where the maps lie inside a slot of ENV_SLOT_W x ENV_SLOT_H (each has a border of one pixel): level 0 is sharp, 1 to 5
// are for roughness 0.2 to 1, 6 is the light on a matte surface
#define ENV_SLOT_W 768
#define ENV_SLOT_H 512
#define ENV_LEVELS 7
#define ENV_PLACE_FS \
    V3 " eb_env_place(int level) {\n"      /* x, y, size */ \
    "    if (level == 0) return " V3 "(0.0, 0.0, 512.0);\n" \
    "    if (level == 1) return " V3 "(512.0, 0.0, 256.0);\n" \
    "    if (level == 2) return " V3 "(512.0, 256.0, 128.0);\n" \
    "    if (level == 3) return " V3 "(640.0, 256.0, 128.0);\n" \
    "    if (level == 4) return " V3 "(512.0, 384.0, 64.0);\n" \
    "    if (level == 5) return " V3 "(576.0, 384.0, 64.0);\n" \
    "    return " V3 "(640.0, 384.0, 64.0);\n" \
    "}\n"

// eb_ambient: the light from all around on a point P with normal N, seen from V. ebEnv: x the sky's light, y its reflections
// (both 0: the flat ambient colour), z how many probes. ebEnvAtlas: 1 / size, slots per row.
#define ENVIRONMENT_FS \
    ENV_TAP OCT_FS ENV_PLACE_FS \
    V3 " eb_env_read(float slot, " V3 " dir, int level) {\n" \
    "    " V3 " at = eb_env_place(level); float row = floor(slot / ebEnvAtlas.z);\n" \
    "    " V2 " corner = " V2 "((slot - row * ebEnvAtlas.z) * 768.0, row * 512.0) + at.xy;\n" \
    "    return eb_env_tap((corner + 1.0 + eb_oct(dir) * (at.z - 2.0)) * ebEnvAtlas.xy);\n" \
    "}\n" \
    V3 " eb_env_mirror(float slot, " V3 " dir, float rough) {\n" \
    "    float x = clamp(rough, 0.0, 1.0) * 5.0; int a = int(min(floor(x), 4.0)); float k = x - float(a);\n" \
    "    return eb_env_read(slot, dir, a) * (1.0 - k) + eb_env_read(slot, dir, a + 1) * k;\n" \
    "}\n" \
    V3 " eb_ambient(" V3 " albedo, float metallic, float rough, " V3 " N, " V3 " P, " V3 " V) {\n" \
    "    " V3 " F0 = " V3 "(0.04, 0.04, 0.04) * (1.0 - metallic) + albedo * metallic;\n" \
    "    " V3 " flat_ = albedo * ebAmbient.rgb * (1.0 - 0.6 * metallic) + F0 * ebAmbient.rgb * (1.2 - rough);\n" \
    "    int probes = int(ebEnv.z);\n" \
    "    if (ebEnv.x <= 0.0 && probes == 0) return flat_;\n" \
    "    " V3 " R = reflect(-V, N); " V3 " matte = " V3 "(0.0, 0.0, 0.0); " V3 " mirror = matte; float rest = 1.0;\n" \
    "    for (int i = 0; i < " ENV_XSTR(ENV_PROBES) "; i++) {\n" \
    "        if (i >= probes || rest < 0.004) break;\n" \
    "        " V4 " h = " V4 "(P, 1.0); " V3 " l = " V3 "(dot(ebProbeX[i], h), dot(ebProbeY[i], h), dot(ebProbeZ[i], h));\n" \
    "        " V3 " in_ = ebProbeHalf[i].xyz - abs(l); float edge = min(in_.x, min(in_.y, in_.z)); if (edge <= 0.0) continue;\n" \
    "        float w = rest * clamp(edge / max(ebProbeHalf[i].w, 0.001), 0.0, 1.0); " V3 " D = R;\n" \
    "        if (ebProbeInfo[i].y > 0.5) {\n"   /* aim at the point of the box the ray meets, seen from where the probe is */ \
    "            " V3 " r = " V3 "(dot(ebProbeX[i].xyz, R), dot(ebProbeY[i].xyz, R), dot(ebProbeZ[i].xyz, R));\n" \
    "            " V3 " g = max(abs(r), " V3 "(1e-5, 1e-5, 1e-5)); " V3 " s = " V3 "(r.x < 0.0 ? -1.0 : 1.0, r.y < 0.0 ? -1.0 : 1.0, r.z < 0.0 ? -1.0 : 1.0);\n" \
    "            " V3 " t = (ebProbeHalf[i].xyz - l * s) / g;\n" \
    "            D = P + R * min(t.x, min(t.y, t.z)) - ebProbePos[i].xyz;\n" \
    "        }\n" \
    "        matte += eb_env_read(ebProbePos[i].w, N, 6) * (w * ebProbeInfo[i].x);\n" \
    "        mirror += eb_env_mirror(ebProbePos[i].w, D, rough) * (w * ebProbeInfo[i].x); rest -= w;\n" \
    "    }\n" \
    "    if (ebEnv.x > 0.0) {\n" \
    "        matte += eb_env_read(0.0, N, 6) * (rest * ebEnv.x); mirror += eb_env_mirror(0.0, R, rough) * (rest * ebEnv.y); rest = 0.0;\n" \
    "    }\n" \
    /* how much of the surroundings a surface of this roughness gives back at this angle (Karis' fit) */ \
    "    float NdV = clamp(dot(N, V), 0.0, 1.0); " V4 " q = " V4 "(-1.0, -0.0275, -0.572, 0.022) * rough + " V4 "(1.0, 0.0425, 1.04, -0.04);\n" \
    "    float e = min(q.x * q.x, exp2(-9.28 * NdV)) * q.x + q.y; float whole = q.z + q.w; " V3 " F = F0 * (-1.04 * e + q.z) + (1.04 * e + q.w);\n" \
    "    F *= 1.0 + F0 * (1.0 / max(whole, 0.05) - 1.0);\n"      /* and the light that bounces between the bumps first */ \
    "    return flat_ * rest + matte * albedo * (1.0 - F) * (1.0 - metallic) + mirror * F;\n" \
    "}\n"
#endif
