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
void Environment_Swap(void);             // a second set of everything, for a small scene drawn beside the real one: swap, draw it, swap back
void MaterialPreview_Unload(void);       // (material_preview.c)
bool Environment_Capturing(void);        // the scene is being drawn for a probe

// The last frame's picture, for reflections of what is on the screen (postfx.c). Want: before the frame's lights, every frame it is
// wanted (reach: how far a ray goes, metres). Place: where to draw it, at the frame's end: an image, the rows from *y, *w x *h
// pixels (false: nowhere). Taken: it is drawn, seen by this camera.
void Environment_WantScreen(int width, int height, float reach);
bool Environment_ScreenPlace(RenderImage *atlas, int *atlas_width, int *atlas_height, int *y, int *w, int *h);
void Environment_ScreenTaken(Matrix view_projection);

// The table of lamps (lamp_grid.h), which the lit shaders read from the atlas too. Want: before Environment_Update, whether there are
// any. Put: rows of LAMP_WIDTH x 4 numbers; first: where they start (false: they could not be put there).
void Environment_WantLamps(bool any);
bool Environment_PutLamps(const float *table, int rows, int *first);

struct CSky;
bool environment_draw_sky(const struct CSky *sky, const char *root);   // the background, where the picture is worked out (Gradient); false: no shader

// The air of a realistic sky: the colour it gives sunlight on its way down, and its own along d (as the background shows it)
Vector3 Air_Sun(Vector3 to_sun, float haze);
Vector3 Air_Color(Vector3 d, Vector3 to_sun, float haze);

typedef struct { int strength, grid_fine, cloud, atlas_size, pos, row_x, row_y, row_z, half, info, map, grid_x, grid_y, grid_z, grid_half, grid_size, grid_info, screen, screen_row; } EnvironmentLocs;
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
        "    float4 ebProbeZ[" ENV_XSTR(ENV_PROBES) "]; float4 ebProbeHalf[" ENV_XSTR(ENV_PROBES) "]; float4 ebProbeInfo[" ENV_XSTR(ENV_PROBES) "];\n" \
        "    float4 ebGridX[4]; float4 ebGridY[4]; float4 ebGridZ[4]; float4 ebGridHalf[4]; float4 ebGridSize[4]; float4 ebGridInfo[4]; float4 ebGridFine[8];\n" \
        "    float4 ebScreen; float4 ebScreenRow[4]; float4 ebCloud[2];\n"
    #define ENV_TAP \
        "Texture2D envMap : register(t15); SamplerState envMap_smp : register(s10);\n" \
        "float4 eb_env_tap4(float2 at) { return envMap.SampleLevel(envMap_smp, at, 0); }\n" \
        "float3 eb_env_tap(float2 at) { return eb_env_tap4(at).rgb; }\n" \
        "float4 eb_env_texel(int x, int y) { return envMap.Load(int3(x, y, 0)); }\n" \
        "static float4 ebSkin = float4(0.0, 0.0, 0.0, 0.0);\n" \
        "#define EB_DDX ddx\n#define EB_DDY ddy\n"
    // Looks that go with a surface's lighting, set per pixel by the shader that draws it (eb_surface); the defaults change nothing.
    // ebAniso: the direction of the grain (a unit vector) and how much the highlight stretches, -1..1 (0: none). ebSheen: the colour of a fuzzy
    // rim of light (cloth), its roughness. ebDielectric: how much a non-metal reflects looking straight at it (0.04 = index of refraction 1.5)
    #define LOOK_FS \
        "static float4 ebAniso = float4(0.0, 0.0, 0.0, 0.0); static float4 ebSheen = float4(0.0, 0.0, 0.0, 0.5); static float ebDielectric = 0.04;\n"
#else
    #define V2 "vec2"
    #define V3 "vec3"
    #define V4 "vec4"
    #define ENV_UNIFORMS \
        "uniform vec4 ebEnv; uniform vec4 ebEnvAtlas; uniform vec4 ebProbePos[" ENV_XSTR(ENV_PROBES) "]; uniform vec4 ebProbeX[" ENV_XSTR(ENV_PROBES) "]; uniform vec4 ebProbeY[" ENV_XSTR(ENV_PROBES) "];\n" \
        "uniform vec4 ebProbeZ[" ENV_XSTR(ENV_PROBES) "]; uniform vec4 ebProbeHalf[" ENV_XSTR(ENV_PROBES) "]; uniform vec4 ebProbeInfo[" ENV_XSTR(ENV_PROBES) "];\n" \
        "uniform vec4 ebGridX[4]; uniform vec4 ebGridY[4]; uniform vec4 ebGridZ[4]; uniform vec4 ebGridHalf[4]; uniform vec4 ebGridSize[4]; uniform vec4 ebGridInfo[4]; uniform vec4 ebGridFine[8];\n" \
        "uniform vec4 ebScreen; uniform vec4 ebScreenRow[4]; uniform vec4 ebCloud[2];\n"
    #define ENV_TAP \
        "uniform sampler2D envMap;\n" \
        "vec4 eb_env_tap4(vec2 at) { return textureLod(envMap, at, 0.0); }\n" \
        "vec3 eb_env_tap(vec2 at) { return eb_env_tap4(at).rgb; }\n" \
        "vec4 eb_env_texel(int x, int y) { return texelFetch(envMap, ivec2(x, y), 0); }\n" \
        "vec4 ebSkin = vec4(0.0);\n" \
        "#define EB_DDX dFdx\n#define EB_DDY dFdy\n"
    #define LOOK_FS \
        "vec4 ebAniso = vec4(0.0); vec4 ebSheen = vec4(0.0, 0.0, 0.0, 0.5); float ebDielectric = 0.04;\n"
#endif


// The light one lamp gives a surface on its first layer: the Cook-Torrance highlight (GGX), stretched along a grain when ebAniso says so,
// topped up for the light a rough surface loses between its bumps (the same fit eb_give_back uses for the light from all around), and the
// matte part. Fuzzy cloth light is eb_sheen_light.
#define BRDF_FS \
    V3 " eb_brdf(" V3 " albedo, float metallic, float rough, " V3 " N, " V3 " V, " V3 " L, " V3 " radiance) {\n" \
    "    float NdL = max(dot(N, L), 0.0); if (NdL <= 0.0) return " V3 "(0.0, 0.0, 0.0);\n" \
    "    " V3 " H = normalize(V + L); float NdV = max(dot(N, V), 1e-4); float NdH = max(dot(N, H), 0.0); float VdH = max(dot(V, H), 0.0);\n" \
    "    float a = max(rough * rough, 0.002);\n" \
    "    " V3 " F0 = " V3 "(ebDielectric, ebDielectric, ebDielectric) * (1.0 - metallic) + albedo * metallic; " V3 " F = F0 + (1.0 - F0) * pow(1.0 - VdH, 5.0);\n" \
    "    " V3 " spec;\n" \
    "    if (ebAniso.w != 0.0) {\n" \
    /* a different roughness along the grain (t) and across it (b) */ \
    "        " V3 " t = ebAniso.xyz; t = normalize(t - N * dot(N, t)); " V3 " b = cross(N, t);\n" \
    "        float at = max(a * (1.0 + ebAniso.w), 0.002), ab = max(a * (1.0 - ebAniso.w), 0.002), th = dot(t, H), bh = dot(b, H);\n" \
    "        float dn = th * th / (at * at) + bh * bh / (ab * ab) + NdH * NdH; float D = 1.0 / (3.14159 * at * ab * dn * dn);\n" \
    "        float lv = NdL * length(" V3 "(at * dot(t, V), ab * dot(b, V), NdV)), ll = NdV * length(" V3 "(at * dot(t, L), ab * dot(b, L), NdL));\n" \
    "        spec = D * (0.5 / max(lv + ll, 1e-4)) * F;\n" \
    "    } else {\n" \
    "        float a2 = a * a; float dn = NdH * NdH * (a2 - 1.0) + 1.0; float D = a2 / (3.14159 * dn * dn);\n" \
    "        float k = (rough + 1.0) * (rough + 1.0) / 8.0; float G = (NdV / (NdV * (1.0 - k) + k)) * (NdL / (NdL * (1.0 - k) + k));\n" \
    "        spec = D * G * F / (4.0 * NdV * NdL + 1e-4);\n" \
    "    }\n" \
    "    spec *= 1.0 + F0 * (1.0 / max(1.0 - 0.55 * rough, 0.05) - 1.0);\n" \
    "    " V3 " kd = (1.0 - F) * (1.0 - metallic);\n" \
    "    return (kd * albedo + spec * 3.14159) * radiance * NdL;\n" \
    "}\n" \
    /* Cloth, velvet, dust: a soft rim of light where the surface turns away. Charlie's distribution (rough = how wide) with a simple visibility */ \
    V3 " eb_sheen_light(" V3 " N, " V3 " V, " V3 " L, " V3 " radiance) {\n" \
    "    float NdL = max(dot(N, L), 0.0); if (NdL <= 0.0) return " V3 "(0.0, 0.0, 0.0);\n" \
    "    " V3 " H = normalize(V + L); float NdV = max(dot(N, V), 1e-4); float NdH = max(dot(N, H), 0.0);\n" \
    "    float r = max(ebSheen.w, 0.07), inv = 1.0 / (r * r), sin2 = max(1.0 - NdH * NdH, 0.0078);\n" \
    "    float D = (2.0 + inv) * pow(sin2, inv * 0.5) / 6.28318, Vis = 1.0 / (4.0 * (NdL + NdV - NdL * NdV));\n" \
    "    return ebSheen.rgb * (D * Vis * 3.14159) * radiance * NdL;\n" \
    "}\n"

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

// eb_ambient: the light from all around on a point P with normal N, seen from V; eb_direct: a lamp's. ebEnv: x the sky's light, y its reflections
// (both 0: the flat ambient colour), z how many probes, w how many boxes of baked light. ebEnvAtlas: 1 / size, slots per row.
#define ENVIRONMENT_FS \
    ENV_TAP OCT_FS ENV_PLACE_FS \
    /* How much sun the clouds let through to P. ebCloud: the picture's middle (x, z), 1 / its metres, strength; the sun's slope, its first row */ \
    "float eb_cloud_shade(" V3 " P) {\n" \
    "    if (ebCloud[0].w <= 0.0) return 1.0;\n" \
    "    " V2 " q = (P.xz - ebCloud[1].xy * P.y - ebCloud[0].xy) * ebCloud[0].z, e = abs(q);\n" \
    "    float s = eb_env_tap((clamp(q + 0.5, 0.0, 1.0) * 254.0 + 1.0 + " V2 "(0.0, ebCloud[1].z)) * ebEnvAtlas.xy).r, k = clamp((0.5 - max(e.x, e.y)) * 10.0, 0.0, 1.0);\n" \
    "    return 1.0 - ebCloud[0].w * (1.0 - (s * k + 0.6 * (1.0 - k)));\n" \
    "}\n" \
    V3 " eb_env_read(float slot, " V3 " dir, int level) {\n" \
    "    " V3 " at = eb_env_place(level); float row = floor(slot / ebEnvAtlas.z);\n" \
    "    " V2 " corner = " V2 "((slot - row * ebEnvAtlas.z) * 768.0, row * 512.0) + at.xy;\n" \
    "    return eb_env_tap((corner + 1.0 + eb_oct(dir) * (at.z - 2.0)) * ebEnvAtlas.xy);\n" \
    "}\n" \
    V3 " eb_env_mirror(float slot, " V3 " dir, float rough) {\n" \
    "    float x = clamp(rough, 0.0, 1.0) * 5.0; int a = int(min(floor(x), 4.0)); float k = x - float(a);\n" \
    "    return eb_env_read(slot, dir, a) * (1.0 - k) + eb_env_read(slot, dir, a + 1) * k;\n" \
    "}\n" \
    /* Baked light (light_volume.h) on a matte surface at P facing N; returns how much of it there is, 0 to 1. Each box is a grid of \
       points with the light on six sides, laid out in the atlas in tiles of one level each; alpha 0 marks points inside walls */ \
    /* By how much a box's light is multiplied where a surface was baked finely (light_volume.h's tiles). l: P in the box, m: the way it faces */ \
    V3 " eb_fine(int i, " V3 " l, " V3 " m) {\n" \
    "    " V4 " a = ebGridFine[i * 2], b = ebGridFine[i * 2 + 1]; " V3 " q = (l + ebGridHalf[i].xyz) * a.w, c = clamp(floor(q), " V3 "(0.0, 0.0, 0.0), a.xyz - 1.0), f = clamp(q - c, 0.0, 1.0);\n" \
    "    " V3 " w = max(m * m - 0.12, " V3 "(0.0, 0.0, 0.0)), sum = " V3 "(0.0, 0.0, 0.0); w /= max(w.x + w.y + w.z, 1e-4);\n" \
    "    int wide = int(1.0 / ebEnvAtlas.x + 0.5), first = int((c.y * a.z + c.z) * a.x + c.x + 0.5), all = int(a.x * a.y * a.z + 0.5);\n" \
    "    for (int k = 0; k < 3; k++) {\n" \
    "        float part = k == 0 ? w.x : k == 1 ? w.y : w.z, side = k == 0 ? m.x : k == 1 ? m.y : m.z, deep = k == 0 ? f.x : k == 1 ? f.y : f.z; if (part <= 0.001) continue;\n" \
    "        int at = first + k * all, row = at / wide; " V4 " e = floor(eb_env_texel(at - row * wide, int(b.x + 0.5) + row) * 255.0 + 0.5);\n" \
    "        float t = side < 0.0 ? e.b + e.a * 256.0 : e.r + e.g * 256.0; if (t < 0.5) { sum += part; continue; }\n" \
    "        t -= 1.0; float line_ = floor((t + 0.5) / b.z); " V2 " u = k == 0 ? f.zy : k == 1 ? f.xz : f.xy;\n" \
    "        " V4 " s = eb_env_tap4((" V2 "(t - line_ * b.z, line_) * 8.0 + 0.5 + u * 7.0 + " V2 "(0.0, b.y)) * ebEnvAtlas.xy);\n" \
    "        float near_ = clamp(2.5 - abs(s.a * (1.0 + 4.0 / 7.0) - 2.0 / 7.0 - deep) * 7.0, 0.0, 1.0);\n"      /* (something else that passes by keeps the grid's light) */ \
    "        sum += part * (1.0 + (s.rgb * s.rgb * 4.0 - 1.0) * near_);\n" \
    "    }\n" \
    "    return sum;\n" \
    "}\n" \
    "float eb_grid(" V3 " N, " V3 " P, out " V3 " light, " V3 " Ng) {\n" \
    "    light = " V3 "(0.0, 0.0, 0.0); float rest = 1.0; int grids = int(ebEnv.w); " V4 " h = " V4 "(P, 1.0);\n" \
    "    for (int i = 0; i < 4; i++) {\n" \
    "        if (i >= grids || rest < 0.004) break;\n" \
    "        " V3 " l = " V3 "(dot(ebGridX[i], h), dot(ebGridY[i], h), dot(ebGridZ[i], h)), l0 = l;\n" \
    "        l += " V3 "(dot(ebGridX[i].xyz, N), dot(ebGridY[i].xyz, N), dot(ebGridZ[i].xyz, N)) * ebGridInfo[i].z;\n" \
    "        " V3 " in_ = ebGridHalf[i].xyz - abs(l); float edge = min(in_.x, min(in_.y, in_.z)); if (edge <= 0.0) continue;\n" \
    "        " V3 " g = clamp((l / ebGridHalf[i].xyz) * 0.5 + 0.5, 0.0, 1.0) * (ebGridSize[i].xyz - 1.0);\n" \
    "        float level = min(floor(g.y), ebGridSize[i].y - 2.0), up = g.y - level; " V4 " sum = " V4 "(0.0, 0.0, 0.0, 0.0);\n" \
    "        for (int k = 0; k < 6; k++) {\n"       /* three sides on two levels */ \
    "            float n = k < 2 ? N.x : k < 4 ? N.y : N.z, over = (k == 1 || k == 3 || k == 5) ? 1.0 : 0.0;\n" \
    "            float side = (k < 2 ? 0.0 : k < 4 ? 2.0 : 4.0) + (n < 0.0 ? 1.0 : 0.0), tile = side * ebGridSize[i].y + level + over;\n" \
    "            float row = floor((tile + 0.5) / ebGridInfo[i].x), col = tile - row * ebGridInfo[i].x;\n" \
    "            " V2 " at = " V2 "(col * ebGridSize[i].x + g.x, ebGridSize[i].w + row * ebGridSize[i].z + g.z) + 0.5;\n" \
    "            sum += eb_env_tap4(at * ebEnvAtlas.xy) * (n * n * (over > 0.5 ? up : 1.0 - up));\n" \
    "        }\n" \
    "        if (sum.a < 0.001) continue;\n" \
    "        float w = rest * clamp(edge / max(ebGridHalf[i].w, 0.001), 0.0, 1.0); sum.rgb /= sum.a;\n" \
    "        if (ebGridFine[i * 2].w > 0.0) sum.rgb = max((sum.rgb + 0.02) * eb_fine(i, l0, " V3 "(dot(ebGridX[i].xyz, Ng), dot(ebGridY[i].xyz, Ng), dot(ebGridZ[i].xyz, Ng))) - 0.02, 0.0);\n" \
    "        light += sum.rgb * (w * ebGridInfo[i].y); rest -= w;\n" \
    "    }\n" \
    "    return 1.0 - rest;\n" \
    "}\n" \
    /* What is around P: the light on a matte surface facing N, and what a mirror of this roughness facing N shows. Returns \
       how much of the flat ambient colour is still wanted (1: nothing else is here) */ \
    "float eb_around(" V3 " N, " V3 " P, " V3 " V, float rough, out " V3 " matte, out " V3 " mirror, " V3 " Ng) {\n" \
    "    matte = " V3 "(0.0, 0.0, 0.0); mirror = matte; float rest = 1.0; int probes = int(ebEnv.z);\n" \
    "    if (ebEnv.x <= 0.0 && probes == 0 && ebEnv.w < 0.5) return rest;\n" \
    "    " V3 " R = reflect(-V, N);\n" \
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
    "    " V3 " baked = matte; float w = ebEnv.w > 0.5 ? eb_grid(N, P, baked, Ng) : 0.0; baked /= max(w, 0.001);\n" \
    "    if (ebEnv.x > 0.0) {\n" \
    "        " V3 " open_ = eb_env_read(0.0, N, 6) * ebEnv.x, lum = " V3 "(0.3, 0.6, 0.1);\n"      /* the sky is reflected as much as it is seen */ \
    "        float seen = 1.0 - w + w * clamp(dot(baked, lum) / max(dot(open_, lum), 0.001), 0.0, 1.0);\n" \
    "        matte += open_ * rest; mirror += eb_env_mirror(0.0, R, rough) * (rest * seen * ebEnv.y); rest = 0.0;\n" \
    "    }\n" \
    "    mirror += baked * (rest * w); rest *= 1.0 - w; matte = matte * (1.0 - w) + baked * w;\n" \
    "    return rest;\n" \
    "}\n" \
    /* What the ray from P along R meets in the last frame's picture (it lies in the atlas, the distance in its alpha): puts it over \
       mirror and returns how much of it there is. ebScreen: first row, width, height in pixels, how far a ray goes (0: off); \
       ebScreenRow: that frame's camera */ \
    V3 " eb_screen_at(" V3 " p) {\n"                 /* where a point showed, and how far it was */ \
    "    " V4 " h = " V4 "(p, 1.0); float w = dot(ebScreenRow[3], h);\n" \
    "    return " V3 "(" V2 "(dot(ebScreenRow[0], h), dot(ebScreenRow[1], h)) / max(w, 0.0001) * 0.5 + 0.5, w);\n" \
    "}\n" \
    V4 " eb_screen_tap(" V2 " uv, float whole) {\n"    /* whole 1: one pixel as it is, for the distance; 0: blended */ \
    "    " V2 " px = clamp(uv * ebScreen.yz, " V2 "(0.5, 0.5), ebScreen.yz - 0.5);\n" \
    "    if (whole > 0.5) px = floor(px) + 0.5;\n" \
    "    return eb_env_tap4((px + " V2 "(0.0, ebScreen.x)) * ebEnvAtlas.xy);\n" \
    "}\n" \
    "float eb_screen(" V3 " P, " V3 " N, " V3 " R, float rough, inout " V3 " mirror) {\n" \
    "    if (ebScreen.w <= 0.0 || rough > 0.6) return 0.0;\n" \
    "    " V3 " a = eb_screen_at(P); if (a.z <= 0.05) return 0.0;\n" \
    "    float back = clamp(1.0 - 2.5 * dot(R, normalize(ebView.xyz - P)), 0.0, 1.0); if (back <= 0.0) return 0.0;\n"   /* what faces away is not in the picture */ \
    "    " V3 " from = P + N * (0.01 + 0.002 * a.z); a = eb_screen_at(from);\n" \
    "    float far_ = ebScreen.w, turn = dot(ebScreenRow[3].xyz, R); if (a.z + turn * far_ < 0.1) far_ = (a.z - 0.1) / max(-turn, 1e-5);\n" \
    "    " V3 " b = eb_screen_at(from + R * far_); if (a.z <= 0.05 || far_ <= 0.0) return 0.0;\n" \
    /* even steps along its line on the screen, up to the edge: 1 / distance and way / distance are straight lines there */ \
    "    " V2 " go = b.xy - a.xy, room = " V2 "(go.x > 0.0 ? 1.0 - a.x : a.x, go.y > 0.0 ? 1.0 - a.y : a.y) / max(abs(go), " V2 "(1e-6, 1e-6));\n" \
    "    float most = clamp(min(room.x, room.y), 0.0, 1.0), ia = 1.0 / a.z, ib = 1.0 / b.z;\n" \
    "    float before = 0.0, hit = -1.0, was = a.z;\n" \
    "    for (int i = 1; i <= 48; i++) {\n" \
    "        float u = most * float(i) / 48.0, w = 1.0 / (ia + (ib - ia) * u), d = eb_screen_tap(a.xy + go * u, 1.0).a;\n" \
    "        if (d > 0.0 && max(w, was) > d && min(w, was) < d + 0.15 + 0.02 * d) { hit = u; break; }\n" \
    "        before = u; was = w;\n" \
    "    }\n" \
    "    if (hit < 0.0) return 0.0;\n" \
    "    for (int j = 0; j < 6; j++) {\n"               /* closer: halve the last step */ \
    "        float u = (before + hit) * 0.5, d = eb_screen_tap(a.xy + go * u, 1.0).a;\n" \
    "        if (d > 0.0 && 1.0 / (ia + (ib - ia) * u) > d) hit = u; else before = u;\n" \
    "    }\n" \
    "    " V2 " e = a.xy + go * hit; float w = 1.0 / (ia + (ib - ia) * hit), way = far_ * hit * ib * w, d = eb_screen_tap(e, 1.0).a; if (d <= 0.0) return 0.0;\n" \
    "    float k = back * clamp(2.0 - abs(w - d) / (0.1 + 0.015 * d), 0.0, 1.0);\n" \
    "    " V3 " c = eb_screen_tap(e, 0.0).rgb;\n" \
    "    float wide = rough * rough * 1.2 * way / max(w, 0.05);\n"         /* a rough surface sees a blur that grows with the way */ \
    "    if (wide * ebScreen.z > 1.0) {\n" \
    "        float total = 1.0;\n" \
    "        for (int k = 0; k < 12; k++) {\n" \
    "            float an = float(k) * 2.39996323, r = sqrt((float(k) + 0.5) / 12.0) * wide;\n" \
    "            " V4 " s = eb_screen_tap(e + " V2 "(cos(an) * ebScreen.z / ebScreen.y, sin(an)) * r, 0.0); if (s.a <= 0.0) continue; c += s.rgb; total += 1.0;\n" \
    "        }\n" \
    "        c /= total;\n" \
    "    }\n" \
    "    " V2 " rim = min(e, 1.0 - e); k *= clamp(min(rim.x, rim.y) * 10.0, 0.0, 1.0);\n" \
    "    k *= clamp((1.0 - way / ebScreen.w) * 4.0, 0.0, 1.0) * clamp((0.6 - rough) * 5.0, 0.0, 1.0);\n" \
    "    mirror = mirror * (1.0 - k) + c * k; return k;\n" \
    "}\n" \
    /* Skin, wax, marble: light spreads under the surface, one colour further than another. ebSkin: how much each colour does, and how far \
       that is against how round the surface is (0: not such a surface). radius: metres */ \
    "void eb_set_skin(float amount, " V3 " color, float radius, " V3 " Ng, " V3 " P) {\n" \
    "    ebSkin = " V4 "(0.0, 0.0, 0.0, 0.0); if (amount <= 0.0) return;\n" \
    "    float bend = max(length(EB_DDX(Ng)) / max(length(EB_DDX(P)), 1e-6), length(EB_DDY(Ng)) / max(length(EB_DDY(P)), 1e-6));\n" \
    "    ebSkin = " V4 "(color * amount, 0.4 + 0.6 * bend * radius * 4.0 / (1.0 + bend * radius * 4.0));\n" \
    "}\n" \
    /* a shadow's edge, or a crease, on such a surface: the colour that spreads furthest gets into it. dark: how light the darkest is */ \
    V3 " eb_bleed(float lit, float dark) {\n" \
    "    " V3 " c = " V3 "(lit, lit, lit); if (ebSkin.w <= 0.0 || dark > 0.999) return c;\n" \
    "    float t = max((lit - dark) / (1.0 - dark), 1e-5); return dark + (1.0 - dark) * pow(" V3 "(t, t, t), 1.0 / (1.0 + ebSkin.rgb * 1.5));\n" \
    "}\n" \
    V3 " eb_skin(" V3 " albedo, float rough, " V3 " N, " V3 " V, " V3 " L, " V3 " radiance, " V3 " Ng) {\n" \
    /* small bumps are blurred away for that colour, and it goes on past where the surface turns from the light */ \
    "    " V3 " black = " V3 "(0.0, 0.0, 0.0), soft = ebSkin.rgb * 0.8, wide = ebSkin.rgb * (ebSkin.w * 0.5), d = dot(N, L) * (1.0 - soft) + dot(Ng, L) * soft;\n" \
    "    d = clamp((d + wide) / (1.0 + wide), 0.0, 1.0);\n" \
    /* two highlights: the oily film's and a broad one */ \
    "    return albedo * radiance * d * 0.96 + eb_brdf(black, 0.0, rough * 0.7, N, V, L, radiance) * 0.25 + eb_brdf(black, 0.0, min(rough * 1.2, 1.0), N, V, L, radiance) * 0.75;\n" \
    "}\n" \
    /* How much of the surroundings a surface of this roughness gives back at this angle (Karis' fit) */ \
    V3 " eb_give_back(" V3 " F0, float rough, float NdV) {\n" \
    "    " V4 " q = " V4 "(-1.0, -0.0275, -0.572, 0.022) * rough + " V4 "(1.0, 0.0425, 1.04, -0.04);\n" \
    "    float e = min(q.x * q.x, exp2(-9.28 * NdV)) * q.x + q.y; float whole = q.z + q.w; " V3 " F = F0 * (-1.04 * e + q.z) + (1.04 * e + q.w);\n" \
    "    return F * (1.0 + F0 * (1.0 / max(whole, 0.05) - 1.0));\n"      /* and the light that bounces between the bumps first */ \
    "}\n" \
    /* occlusion: 1 = open, 0 = no light from around gets there. coat: a clear layer's strength and roughness, on the normal Ng */ \
    V3 " eb_ambient(" V3 " albedo, float metallic, float rough, " V3 " N, " V3 " P, " V3 " V, float occlusion, " V2 " coat, " V3 " Ng) {\n" \
    "    " V3 " F0 = " V3 "(ebDielectric, ebDielectric, ebDielectric) * (1.0 - metallic) + albedo * metallic; float NdV = clamp(dot(N, V), 0.0, 1.0);\n" \
    "    " V3 " matte; " V3 " mirror; float rest = eb_around(N, P, V, rough, matte, mirror, Ng); " V3 " F = eb_give_back(F0, rough, NdV);\n" \
    "    float met = eb_screen(P, N, reflect(-V, N), rough, mirror);\n" \
    "    " V3 " flat_ = albedo * ebAmbient.rgb * (1.0 - 0.6 * metallic * (1.0 - met)) * (1.0 - metallic * met) + F0 * ebAmbient.rgb * ((1.2 - rough) * (1.0 - met));\n" \
    /* (a crease hides less of a sharp reflection than of soft light: Lagarde's fit) */ \
    "    float hidden = clamp(pow(NdV + occlusion, exp2(-16.0 * rough - 1.0)) - 1.0 + occlusion, 0.0, 1.0);\n" \
    "    " V3 " c = (flat_ * rest + matte * albedo * (1.0 - F) * (1.0 - metallic)) * eb_bleed(occlusion, 0.0) + mirror * F * hidden;\n" \
    "    if (coat.x > 0.0) {\n" \
    "        float Fc = eb_give_back(" V3 "(0.04, 0.04, 0.04), coat.y, clamp(dot(Ng, V), 0.0, 1.0)).x * coat.x;\n" \
    "        rest = eb_around(Ng, P, V, coat.y, matte, mirror, Ng); rest *= 1.0 - eb_screen(P, Ng, reflect(-V, Ng), coat.y, mirror); c = c * (1.0 - Fc) + (mirror + ebAmbient.rgb * rest) * (Fc * hidden);\n" \
    "    }\n" \
    /* fuzzy cloth: a soft rim of the light from all around where the surface turns away */ \
    "    c += ebSheen.rgb * ebAmbient.rgb * (pow(1.0 - NdV, 3.0) * occlusion);\n" \
    "    return c;\n" \
    "}\n" \
    /* The light one lamp gives: eb_brdf, a clear layer over it, and light that comes through a thin thing from behind */ \
    V3 " eb_direct(" V3 " albedo, float metallic, float rough, " V3 " N, " V3 " V, " V3 " L, " V3 " radiance, " V3 " coat, " V3 " Ng) {\n" \
    "    " V3 " c, through = albedo;\n" \
    "    if (ebSkin.w > 0.0) { c = eb_skin(albedo, rough, N, V, L, radiance, Ng); through *= ebSkin.rgb / max(max(ebSkin.r, max(ebSkin.g, ebSkin.b)), 1e-4); }\n" \
    "    else c = eb_brdf(albedo, metallic, rough, N, V, L, radiance);\n" \
    "    c += eb_sheen_light(N, V, L, radiance);\n" \
    "    if (coat.x > 0.0) {\n" \
    "        " V3 " black = " V3 "(0.0, 0.0, 0.0); float Fc = coat.x * (0.04 + 0.96 * pow(1.0 - max(dot(V, normalize(V + L)), 0.0), 5.0)), grain = ebAniso.w; ebAniso.w = 0.0;\n" \
    "        c = c * (1.0 - Fc) + eb_brdf(black, 0.0, coat.y, Ng, V, L, radiance) * coat.x; ebAniso.w = grain;\n" \
    "    }\n" \
    "    if (coat.z > 0.0) c += through * radiance * (coat.z * (1.0 - metallic) * max(-dot(N, L), 0.0));\n" \
    "    return c;\n" \
    "}\n"
#endif
