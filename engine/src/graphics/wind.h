#ifndef ENGINE_WIND_INTERNAL_H
#define ENGINE_WIND_INTERNAL_H
// The shader side of wind.h. A vertex shader has WIND_UNIFORMS among its uniforms (in HLSL inside its cbuffer) and WIND_VS after
// them, and calls eb_wind(world position, where the thing stands, its scale).
#include "engine/render.h"
#include "engine/wind.h"
#include "graphics/environment.h"

// ebWind[0]: direction x, z, strength, seconds.  ebWind[1]: gusts
// matWind: how far it leans, how much its leaves tremble, its height (metres at scale 1), where its foot is (in heights above its origin)
#if defined(RLC_HLSL)
#define WIND_UNIFORMS "float4 ebWind[2]; float4 matWind;"
#else
#define WIND_UNIFORMS "uniform vec4 ebWind[2]; uniform vec4 matWind;"
#endif
// eb_vary: 0..1 for the thing standing at root: patches some 15 metres wide, and a little of its own
#define WIND_VS \
    "float eb_vary(" V3 " root) { float own = sin(dot(floor(root.xz * 8.0), " V2 "(12.9898, 78.233))) * 437.585;\n" \
    "    return clamp(0.5 + 0.28 * sin(root.x * 0.21 + 1.3 * sin(root.z * 0.17)) + 0.22 * sin(root.z * 0.31 + 1.7 * sin(root.x * 0.13)) + (own - floor(own) - 0.5) * 0.6, 0.0, 1.0); }\n" \
    "float eb_gust(" V3 " root) { return 0.5 + 0.5 * sin(ebWind[0].w * 0.8 - dot(root.xz, ebWind[0].xy) * 0.15 + 1.7 * sin(root.x * 0.061 + root.z * 0.047 + ebWind[0].w * 0.13)); }\n" \
    V3 " eb_wind(" V3 " p, " V3 " root, float size) {\n" \
    "    if (matWind.x + matWind.y <= 0.0 || ebWind[0].z <= 0.0) return p;\n" \
    "    float t = ebWind[0].w, H = max(matWind.z * size, 0.01), h = clamp((p.y - root.y) / H - matWind.w, 0.0, 1.5), gust = eb_gust(root);\n" \
    "    float push = ebWind[0].z * (1.0 - ebWind[1].x + ebWind[1].x * 2.0 * gust * gust + 0.2 * sin(t * 2.3 + root.x * 1.3 + root.z * 0.9));\n" \
    "    float k = matWind.x * push * h * h * H * 0.25; k = k / (1.0 + abs(k) / (0.7 * H));\n" \
    "    float f = matWind.y * min(ebWind[0].z, 2.0) * min(h * 3.0, 1.0) * min(0.05, H * 0.06);\n" \
    "    " V3 " shake = sin(" V3 "(t * 5.3, t * 4.1, t * 6.1) + " V3 "(dot(p, " V3 "(3.1, 4.3, 2.7)), dot(p, " V3 "(2.3, 3.9, 4.9)), dot(p, " V3 "(4.7, 2.9, 3.3)))) * f;\n" \
    "    p.xz += ebWind[0].xy * k; p.y -= min(k * k / max(2.0 * h * H, 0.001), abs(k));\n" \
    "    return p + shake;\n" \
    "}\n"

typedef struct { int wind, mat; } WindLocs;
void Wind_Locate(RenderShader s, WindLocs *l);
Vector2 Wind_Direction(void);                                                    // x and z, 1 long
void Wind_Collect(const World *world);                                          // once a frame, and before shadows are drawn
void Wind_Apply(RenderShader s, const WindLocs *l, const float material[4]);     // the uniforms of the next draw
#endif
