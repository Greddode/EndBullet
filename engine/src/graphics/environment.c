// The sky's light and the reflection probes (environment.h, reflection_probe.h)
#include "graphics/environment.h"
#include "graphics/clouds.h"
#include "graphics/lamp_grid.h"
#include "graphics/light_volume.h"
#include "graphics/lighting_internal.h"
#include "graphics/shadows_internal.h"
#include "graphics/local_shadows.h"
#include "assets/material_cache.h"
#include "engine/lighting.h"
#include "engine/log.h"
#include "engine/profiler.h"
#include "engine/scene.h"
#include "engine/sky.h"
#include "engine/terrain.h"
#include <raymath.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char *const mode_names[] = { "Once", "Realtime" };

static const FieldInfo fields[] = {
    REFLECT_FIELD(CReflectionProbe, mode, FIELD_ENUM, .enum_names = mode_names, .enum_count = 2,
                  .tooltip = "Once: its picture is taken when the scene starts or the probe moves; costs nothing afterwards. Realtime: taken all the time, so moving things show; draws the scene once more a frame"),
    REFLECT_FIELD(CReflectionProbe, size, FIELD_VEC3, .step = 0.1f, .tooltip = "The box it lights, metres; what is inside reflects its picture"),
    REFLECT_FIELD(CReflectionProbe, blend, FIELD_F32, .min = 0, .max = 100, .step = 0.05f, .tooltip = "Metres over which it fades in from the box's walls"),
    REFLECT_FIELD(CReflectionProbe, intensity, FIELD_F32, .min = 0, .max = 8, .step = 0.01f),
    REFLECT_FIELD(CReflectionProbe, box_projection, FIELD_BOOL, .tooltip = "Reflections line up with the box's walls: for rooms. Off: as if everything were far away, for open places"),
    REFLECT_FIELD(CReflectionProbe, distance, FIELD_F32, .min = 1, .max = 6000, .step = 1, .tooltip = "Metres: how far it sees"),
};

static const CReflectionProbe defaults = {
    .mode = PROBE_ONCE, .size = { 10, 5, 10 }, .blend = 0.5f, .intensity = 1, .box_projection = true, .distance = 200,
};

const TypeInfo CReflectionProbeType = REFLECT_NAMED_TYPE(CReflectionProbe, "ReflectionProbe", fields, &defaults,
                                                         .tooltip = "Lights what is inside its box with a picture of the place, and shows it in reflections");

// ---------- Octahedral maps ----------

static float sign1(float x) { return x < 0 ? -1.0f : 1.0f; }

Vector2 Environment_Encode(Vector3 d) {
    float s = fabsf(d.x) + fabsf(d.y) + fabsf(d.z);
    if (s < 1e-20f) return (Vector2){ 0.5f, 0.5f };
    d = Vector3Scale(d, 1.0f / s);
    Vector2 p = { d.x, d.z };
    if (d.y < 0) p = (Vector2){ (1 - fabsf(d.z)) * sign1(d.x), (1 - fabsf(d.x)) * sign1(d.z) };
    return (Vector2){ p.x * 0.5f + 0.5f, p.y * 0.5f + 0.5f };
}

Vector3 Environment_Decode(Vector2 at) {
    Vector2 p = { at.x * 2 - 1, at.y * 2 - 1 };
    if (fabsf(p.x) > 1) p = (Vector2){ sign1(p.x) * (2 - fabsf(p.x)), -p.y };
    if (fabsf(p.y) > 1) p = (Vector2){ -p.x, sign1(p.y) * (2 - fabsf(p.y)) };
    Vector3 d = { p.x, 1 - fabsf(p.x) - fabsf(p.y), p.y };
    if (d.y < 0) { d.x = (1 - fabsf(p.y)) * sign1(p.x); d.z = (1 - fabsf(p.x)) * sign1(p.y); }
    return Vector3Normalize(d);
}

// ---------- The shader that makes the maps ----------

enum { PASS_SKY, PASS_FACE, PASS_SHRINK, PASS_ROUGH, PASS_MATTE, PASS_COPY, PASS_BACKGROUND, PASS_GRID };

// k[0]: pass, the source's size, the map's size, roughness.  k[1..3]: right, up, forward (a face's, or the view's rays)
// k[4..9]: the sky: colour + mode, top + turn, ground + cos of the sun's radius, tint, to the sun + glow, sun colour + 1 to draw its disc
// (a realistic sky's mode is 3, and its k[5] haze, stars)
// k[10]: the light clouds get from the sky, their height (0: none).  k[11]: their colour, how much the newer picture counts.  k[12]: how far
// they moved since each picture (clouds.h)
#define SKY_K 14
#define MAPS_FS \
    OCT_FS \
    /* How much air is between a height (in units of 'thin' metres, over which it halves by e) and space, at this slant (Schueler's fit) */ \
    "float eb_air(float X, float h, float slant) {\n" \
    "    float c = sqrt(X + h); if (slant >= 0.0) return c / (c * slant + 1.0) * exp(-h);\n" \
    "    float x0 = sqrt(1.0 - slant * slant) * (X + h), c0 = sqrt(x0); return 2.0 * c0 * exp(X - x0) - c / (1.0 - c * slant) * exp(-h);\n" \
    "}\n" \
    /* The colour of the air along d: sunlight that small and large bits of it send this way */ \
    V3 " eb_sky_air(" V3 " d, " V3 " L, float haze, float glow) {\n" \
    "    " V3 " blue = " V3 "(5.8e-6, 13.5e-6, 33.1e-6), ozone = " V3 "(0.65e-6, 1.88e-6, 0.09e-6) * 2.0; float dust = 4.0e-6 * haze, up = max(d.y, 0.0);\n" \
    "    float R = 6.371e6, far_ = min((sqrt(up * up + 2.0 * 6.0e4 / R) - up) * R, 6.0e5), c = dot(d, L), g = 0.76;\n" \
    "    float small = 0.0597 * (1.0 + c * c), large = 0.1194 * (1.0 - g * g) * (1.0 + c * c) / ((2.0 + g * g) * pow(max(1.0 + g * g - 2.0 * g * c, 1e-4), 1.5));\n" \
    "    " V3 " sum = " V3 "(0.0, 0.0, 0.0), gone = sum; float before = 0.0;\n" \
    "    for (int i = 0; i < 14; i++) {\n" \
    "        float u = (float(i) + 1.0) / 14.0, t1 = far_ * u * u, t = (before + t1) * 0.5, dt = t1 - before; before = t1;\n" \
    "        float h = up * t + t * t / (2.0 * R), slant = clamp((L.y * (R + up * t) + dot(d.xz, L.xz) * t) / (R + h), -1.0, 1.0);\n" \
    "        float a = exp(-h / 8000.0), b = exp(-h / 1200.0); " V3 " out_ = (blue + ozone) * a + dust * 1.1 * b;\n" \
    "        " V3 " sun = (blue + ozone) * (8000.0 * eb_air(R / 8000.0, h / 8000.0, slant)) + dust * 1.1 * 1200.0 * eb_air(R / 1200.0, h / 1200.0, slant);\n" \
    "        " V3 " seen = exp(-(gone + out_ * dt * 0.5)); gone += out_ * dt;\n" \
    /* and light that was sent on more than once: from everywhere, and it comes further round the earth */ \
    "        sum += seen * dt * (exp(-min(sun, " V3 "(80.0, 80.0, 80.0))) * (blue * (a * small) + dust * b * large * glow) + exp(-min(sun * 0.25, " V3 "(80.0, 80.0, 80.0))) * (blue * a + dust * b) * 0.022);\n" \
    "    }\n" \
    "    " V3 " l = 1.0 - exp(-sum * 22.0 * 1.35); return pow(max(l, " V3 "(1e-6, 1e-6, 1e-6)), " V3 "(0.4545, 0.4545, 0.4545)) + " V3 "(0.014, 0.02, 0.036);\n" \
    "}\n" \
    "float eb_star(" V3 " d) {\n" \
    "    " V3 " a = abs(d); " V2 " p = a.x > a.y && a.x > a.z ? d.yz / d.x + (d.x < 0.0 ? 7.0 : 0.0) : a.y > a.z ? d.xz / d.y + 17.0 : d.xy / d.z + (d.z < 0.0 ? 27.0 : 37.0);\n" \
    "    p *= 90.0; " V2 " at = floor(p); float n = sin(dot(at, " V2 "(127.1, 311.7))) * 43758.5; n -= floor(n); float m = sin(dot(at, " V2 "(269.5, 183.3))) * 43758.5; m -= floor(m);\n" \
    "    " V2 " o = p - at - (0.2 + 0.6 * " V2 "(m, n * 13.0 - floor(n * 13.0))); return n > 0.86 ? clamp(1.3 - dot(o, o) * 70.0, 0.0, 1.0) * (0.25 + 1.1 * m * m * m) : 0.0;\n" \
    "}\n" \
    V3 " eb_dir(" V2 " e) {\n" \
    "    " V2 " p = e * 2.0 - 1.0;\n" \
    "    if (abs(p.x) > 1.0) p = " V2 "((p.x < 0.0 ? -1.0 : 1.0) * (2.0 - abs(p.x)), -p.y);\n" \
    "    if (abs(p.y) > 1.0) p = " V2 "(-p.x, (p.y < 0.0 ? -1.0 : 1.0) * (2.0 - abs(p.y)));\n" \
    "    " V3 " d = " V3 "(p.x, 1.0 - abs(p.x) - abs(p.y), p.y);\n" \
    "    if (d.y < 0.0) { d.x = (1.0 - abs(p.y)) * (p.x < 0.0 ? -1.0 : 1.0); d.z = (1.0 - abs(p.x)) * (p.y < 0.0 ? -1.0 : 1.0); }\n" \
    "    return normalize(d);\n" \
    "}\n" \
    V3 " around(" V3 " d) { return tap((eb_oct(d) * (k[0].y - 2.0) + 1.0) / k[0].y); }\n" \
    /* a picture of the clouds (clouds.h), each place moved on since it was made */ \
    "#define cloud(MAP, d, moved) TAP_OF(MAP, eb_dome(d, moved))\n" \
    V2 " eb_dome(" V3 " d, " V2 " moved) {\n" \
    "    float t = (sqrt(d.y * d.y + 2.0 * k[10].w / 1.2e6) - d.y) * 1.2e6; " V3 " e = normalize(" V3 "(d.x * t + moved.x, max(d.y * t, 0.0), d.z * t + moved.y));\n" \
    "    return e.xz / (1.0 + e.y) * 0.49 + 0.5;\n" \
    "}\n" \
    V3 " sky(" V3 " d) {\n" \
    "    if (k[4].w > 0.5 && k[4].w < 1.5) {\n" \
    "        float a = atan2_(d.x, -d.z) - k[5].w; " V2 " at = " V2 "(a / 6.2831853 + 0.5, acos(clamp(d.y, -1.0, 1.0)) / 3.14159265);\n" \
    "        return tap(" V2 "(at.x - floor(at.x), at.y)) * k[7].rgb;\n" \
    "    }\n" \
    "    " V3 " c = k[4].rgb; float down = clamp(-d.y * 6.0, 0.0, 1.0), s = max(dot(d, k[8].xyz), 0.0);\n" \
    "    if (k[4].w > 2.5) {\n" \
    "        c = eb_sky_air(d, k[8].xyz, k[5].x, k[8].w);\n" \
    "        if (k[9].w > 0.5) {\n" \
    "            if (k[5].y > 0.0 && d.y > 0.0) c += eb_star(d) * k[5].y * clamp(1.0 - dot(c, " V3 "(1.6, 1.6, 1.6)), 0.0, 1.0) * min(d.y * 5.0, 1.0);\n" \
    "            c += k[9].rgb * (4.0 * smoothstep(k[6].w - (1.0 - k[6].w) * 0.3, k[6].w, s));\n" \
    "        }\n" \
    "    } else if (k[4].w > 1.5) {\n" \
    "        c += (k[5].rgb - c) * sqrt(clamp(d.y, 0.0, 1.0));\n" \
    "        c += k[9].rgb * (k[8].w * (0.25 * pow(s, 24.0) + 0.5 * pow(s, 400.0)));\n" \
    "        if (k[9].w > 0.5) c += k[9].rgb * (4.0 * smoothstep(k[6].w - (1.0 - k[6].w) * 0.3, k[6].w, s));\n" \
    "    }\n" \
    "    if (k[10].w > 0.0 && d.y > 0.0) {\n" \
    "        " V4 " a = cloud(cloudA, d, k[12].xy), b = cloud(cloudB, d, k[12].zw); a += (b - a) * k[11].w; a.r *= a.r * 4.0;\n" \
    "        c = c * (1.0 - a.a) + (k[9].rgb * (a.r * (0.72 + 0.9 * pow(s, 6.0) + 1.6 * pow(s, 60.0))) + k[10].rgb * a.g) * k[11].rgb;\n"       /* bright rims before the sun */ \
    "    }\n" \
    "    return c + (k[6].rgb - c) * down;\n" \
    "}\n" \
    V4 " frag(" V2 " at) {\n" \
    "    float mode = k[0].x;\n" \
    "    if (mode > 6.5 && k[0].y > 0.5) return tap4(at);\n"     /* as it is */ \
    "    if (mode > 6.5) {\n"                /* baked light: a colour and its power of two, 0 where there is none */ \
    "        " V4 " c = tap4(at); float e = floor(c.a * 255.0 + 0.5); if (e < 0.5) return " V4 "(0.0, 0.0, 0.0, 0.0);\n" \
    "        float w = e > 159.5 ? 0.02 : 1.0;\n" \
    "        return " V4 "(c.rgb * (exp2(e - (e > 159.5 ? 192.0 : 128.0)) * w), w);\n" \
    "    }\n" \
    "    if (mode > 5.5) return " V4 "(sky(normalize(k[3].xyz + k[1].xyz * at.x + k[2].xyz * at.y)), 1.0);\n" \
    "    " V2 " e = (at - 1.0) / (k[0].z - 2.0); " V3 " N = eb_dir(e);\n" \
    "    if (mode > 4.5) return " V4 "(around(N), 1.0);\n" \
    "    if (mode > 0.5 && mode < 1.5) {\n" \
    "        float f = dot(N, k[3].xyz), r = dot(N, k[1].xyz), u = dot(N, k[2].xyz);\n" \
    "        if (f < max(abs(r), abs(u)) - 0.004) discard;\n" \
    "        return " V4 "(min(tap(" V2 "(r, u) / (f * k[0].w) * 0.5 + 0.5), " V3 "(64.0, 64.0, 64.0)), 1.0);\n" \
    "    }\n" \
    "    " V3 " sum = " V3 "(0.0, 0.0, 0.0);\n" \
    "    if (mode < 2.5) {\n"               /* the sky, or the map made smaller: 4 x 4 samples a pixel */ \
    "        for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) {\n" \
    "            " V3 " d = eb_dir(e + (" V2 "(float(x), float(y)) - 1.5) * 0.25 / (k[0].z - 2.0));\n" \
    "            if (mode < 0.5) sum += sky(d); else sum += around(d);\n" \
    "        }\n" \
    "        return " V4 "(sum / 16.0, 1.0);\n" \
    "    }\n" \
    "    " V3 " T = normalize(cross(abs(N.y) < 0.9 ? " V3 "(0.0, 1.0, 0.0) : " V3 "(1.0, 0.0, 0.0), N)), B = cross(N, T);\n" \
    "    float total = 0.0, a = k[0].w * k[0].w;\n" \
    "    for (int i = 0; i < 128; i++) {\n"        /* a spiral over the lobe */ \
    "        float u1 = (float(i) + 0.5) / 128.0, phi = float(i) * 2.39996323;\n" \
    "        float c = mode > 3.5 ? sqrt(1.0 - u1) : sqrt((1.0 - u1) / (1.0 + (a * a - 1.0) * u1)), s = sqrt(max(1.0 - c * c, 0.0));\n" \
    "        " V3 " H = T * (cos(phi) * s) + B * (sin(phi) * s) + N * c;\n" \
    "        if (mode > 3.5) { sum += around(H); total += 1.0; continue; }\n" \
    "        " V3 " L = H * (2.0 * c) - N; float w = dot(L, N); if (w <= 0.0) continue;\n" \
    "        sum += around(L) * w; total += w;\n" \
    "    }\n" \
    "    return " V4 "(sum / max(total, 0.001), 1.0);\n" \
    "}\n"

#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.uv = i.vertexTexCoord; o.pos = mul(mvp, float4(i.vertexPosition, 1.0)); return o; }\n";
static const char *FS =
    "cbuffer fs_params : register(b0) { float4 k[14]; };\n"
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "Texture2D cloudA : register(t1); SamplerState cloudA_smp : register(s1);\n"
    "Texture2D cloudB : register(t2); SamplerState cloudB_smp : register(s2);\n"
    "#define TAP_OF(MAP, uv) MAP.SampleLevel(MAP##_smp, uv, 0)\n"
    "float4 tap4(float2 uv) { return texture0.SampleLevel(texture0_smp, uv, 0); }\n"
    "float3 tap(float2 uv) { return texture0.SampleLevel(texture0_smp, uv, 0).rgb; }\n"
    "float atan2_(float y, float x) { return atan2(y, x); }\n"
    MAPS_FS
    "struct ps_in { float2 uv : TEXCOORD0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return frag(i.uv); }\n";
static const char *LAMPS_FS =                   // numbers as they are, texel for texel
    "Texture2D dataLamps : register(t0);\n"
    "struct ps_in { float2 uv : TEXCOORD0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return dataLamps.Load(int3(int2(i.uv), 0)); }\n";
#else
static const char *VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord;\n"
    "uniform mat4 mvp;\n"
    "out vec2 fragTexCoord;\n"
    "void main() { fragTexCoord = vertexTexCoord; gl_Position = mvp * vec4(vertexPosition, 1.0); }\n";
static const char *FS =
    "#version 330\n"
    "in vec2 fragTexCoord; out vec4 finalColor;\n"
    "uniform sampler2D texture0; uniform vec4 k[14];\n"
    "uniform sampler2D cloudA; uniform sampler2D cloudB;\n"
    "#define TAP_OF(MAP, uv) textureLod(MAP, uv, 0.0)\n"
    "vec4 tap4(vec2 uv) { return textureLod(texture0, uv, 0.0); }\n"
    "vec3 tap(vec2 uv) { return textureLod(texture0, uv, 0.0).rgb; }\n"
    "float atan2_(float y, float x) { return atan(y, x); }\n"
    MAPS_FS
    "void main() { finalColor = frag(fragTexCoord); }\n";
static const char *LAMPS_FS =                   // numbers as they are, texel for texel
    "#version 330\n"
    "in vec2 fragTexCoord; out vec4 finalColor; uniform sampler2D dataLamps;\n"
    "void main() { finalColor = texelFetch(dataLamps, ivec2(fragTexCoord), 0); }\n";
#endif

const char *environment_vs_source(void) { return VS; }      // for tests that compile them without a GPU
const char *environment_fs_source(void) { return FS; }

// ---------- State ----------

#define FACE 256
static const int WORK[3] = { 512, 128, 32 };    // the picture being made: sharp, and smaller ones the blurring reads
static const int PLACE[ENV_LEVELS][3] = {       // as eb_env_place has them
    { 0, 0, 512 }, { 512, 0, 256 }, { 512, 256, 128 }, { 640, 256, 128 }, { 512, 384, 64 }, { 576, 384, 64 }, { 640, 384, 64 },
};
static const int COLS = 4, ROWS = 3;            // slots in the atlas once there are probes

typedef struct {
    Entity  entity;                             // ENTITY_NULL: free
    bool    done, asked, wanted;                // it has a picture; another is asked for; in use this frame
    unsigned textures;                          // MatCache_Ready() when it was taken
    Vector3 taken, seen;                        // where the picture was taken, and the probe stood last frame
    int     still;                              // frames it has not moved
} Slot;

typedef struct { Entity entity; const CReflectionProbe *p; Vector3 pos, axis[3], half; float dist, volume; int slot; } Probe;

typedef struct { float v[36]; uint32_t tex; const World *world; } SkyKey;

typedef struct {
    RenderShader shader;
    bool failed;
    int loc, loc_cloud[2];
    uint8_t opaque;
    RenderImage atlas, face, work[3];
    int cols, rows;
    SkyKey sky;
    bool sky_done;
    const World *world;
    Slot slot[ENV_PROBES];
    int job, job_face, turn;                    // the probe being taken (-1: none), its next side; whose turn it is among the realtime ones
    int captures;
    bool capturing;
    float strength[4];
    int probe_n;
    float pos[ENV_PROBES * 4], x[ENV_PROBES * 4], y[ENV_PROBES * 4], z[ENV_PROBES * 4], half[ENV_PROBES * 4], info[ENV_PROBES * 4];
    LightBox grid[LIGHT_VOLUMES];               // the baked boxes in use; their light is in the atlas below the slots, for these stamps
    int grid_n, grid_h;                         // rows of pixels there is room for
    unsigned grid_stamp[LIGHT_VOLUMES];
    float grid_x[LIGHT_VOLUMES * 4], grid_y[LIGHT_VOLUMES * 4], grid_z[LIGHT_VOLUMES * 4], grid_half[LIGHT_VOLUMES * 4], grid_size[LIGHT_VOLUMES * 4], grid_info[LIGHT_VOLUMES * 4], grid_fine[LIGHT_VOLUMES * 8];
    int screen_w, screen_h, screen_room;        // the last frame's picture (0: not wanted), below the grids; rows of pixels there is room for
    float screen_reach, screen_row[16];
    bool screen_taken;
    int cloud_room;                             // the clouds' shadows, rows below the screen's
    float cloud[8];                             // ebCloud
    int lamp_room, lamp_had, lamp_rows;                   // the lamps' rows at the very end; how many of them hold lamp_now
    float *lamp_now;                            // what is there (NULL: nothing)
} Around;
static Around E = { .job = -1 }, other = { .job = -1 };     // the scene's, and a material preview's (Environment_Swap)

void Environment_Swap(void) { Around t = E; E = other; other = t; }

bool Environment_Capturing(void) { return E.capturing; }
int  ReflectionProbe_Captures(void) { return E.captures; }

void ReflectionProbe_Capture(Entity entity) {
    for (int i = 0; i < ENV_PROBES; i++)
        if (E.slot[i].entity && (entity == ENTITY_NULL || E.slot[i].entity == entity)) E.slot[i].asked = true;
}

static bool shader_ready(void) {
    if (!E.shader.id && !E.failed) {
        E.shader = Render_LoadShader(VS, FS);
        E.failed = !E.shader.id;
        if (E.failed) Log_Error("Sky: the lighting shader did not build; no light from the sky and no reflections");
        else { E.loc = Render_ShaderLocation(E.shader, "k"); E.loc_cloud[0] = Render_ShaderLocation(E.shader, "cloudA"); E.loc_cloud[1] = Render_ShaderLocation(E.shader, "cloudB"); E.opaque = Render_Blend((RenderBlend){ 0 }); }
    }
    return E.shader.id != 0;
}

static RenderImage make_target(int w, int h) {
    RenderImage t = Render_MakeTarget(w, h, Render_TargetFormatOk(RENDER_FORMAT_RGBA16F) ? RENDER_FORMAT_RGBA16F : RENDER_FORMAT_RGBA8);
    if (t.id) {
        RenderSampling s = Render_GetSampling(t);
        s.min = s.mag = RENDER_FILTER_LINEAR;
        Render_SetSampling(t, s);
    }
    return t;
}

static int atlas_w(void) { return E.cols * ENV_SLOT_W; }
static int atlas_h(void) { return E.rows * ENV_SLOT_H + E.grid_h + E.screen_room + E.cloud_room + E.lamp_room; }

static bool cloud_wanted;
static bool images_ready(bool probes, int grid_h) {
    int cols = probes || E.cols > 1 ? COLS : 1, rows = probes || E.cols > 1 ? ROWS : 1;
    int screen = (E.screen_h + 127) / 128 * 128;        // (so that dragging a window larger does not make it new every frame)
    if (!E.atlas.id || cols != E.cols || grid_h > E.grid_h || screen > E.screen_room || E.lamp_room > E.lamp_had || (cloud_wanted && !E.cloud_room)) {
        Render_FreeImage(E.atlas);
        E.cols = cols;
        E.rows = rows;
        if (grid_h > E.grid_h) E.grid_h = grid_h;
        if (screen > E.screen_room) E.screen_room = screen;
        if (cloud_wanted) E.cloud_room = CLOUD_SHADOW;
        E.screen_taken = false;
        E.lamp_had = E.lamp_room;
        E.lamp_rows = 0;
        E.atlas = make_target(atlas_w(), atlas_h());
        memset(E.grid_stamp, 0, sizeof E.grid_stamp);
        E.sky_done = false;
        for (int i = 0; i < ENV_PROBES; i++) E.slot[i].done = false;
        E.job = -1;
        if (E.atlas.id) { Render_SetTarget(E.atlas); Render_Clear(BLACK); }
    }
    for (int i = 0; i < 3; i++) if (!E.work[i].id) E.work[i] = make_target(WORK[i], WORK[i]);
    if (probes && !E.face.id) E.face = make_target(FACE, FACE);
    return E.atlas.id && E.work[0].id && E.work[1].id && E.work[2].id && (!probes || E.face.id);
}

// ---------- Passes ----------

// Fills the square of 'size' pixels at x, y (from the corner clip space calls -1, -1) of a w x h target
static void rect(RenderShader shader, RenderImage target, int w, int h, int x, int y, int wide, int tall, float su, float sv, RenderImage source) {
    Render_SetTarget(target);
    Render_SetView(MatrixIdentity());
    Render_SetProjection(MatrixIdentity());
    RenderState st = Render_GetState();
    st.depth_test = st.depth_write = st.scissor = st.wire = false;
    st.cull = RENDER_CULL_NONE;
    st.blend = E.opaque;
    Render_SetState(st);
    Render_SetBatchShader(shader);
    float x0 = 2.0f * (float)x / (float)w - 1, x1 = 2.0f * (float)(x + wide) / (float)w - 1;
    float y0 = 2.0f * (float)y / (float)h - 1, y1 = 2.0f * (float)(y + tall) / (float)h - 1;
    RenderVertex v[6] = {
        { x0, y0, 0, 0, 0, 255, 255, 255, 255 }, { x1, y0, 0, su, 0, 255, 255, 255, 255 }, { x1, y1, 0, su, sv, 255, 255, 255, 255 },
        { x0, y0, 0, 0, 0, 255, 255, 255, 255 }, { x1, y1, 0, su, sv, 255, 255, 255, 255 }, { x0, y1, 0, 0, sv, 255, 255, 255, 255 },
    };
    Render_Vertices(RENDER_TRIANGLES, source, v, 6);
    Render_Flush();
    Render_SetBatchShader((RenderShader){ 0 });
}

static void pass_rect(RenderImage target, int w, int h, int x, int y, int wide, int tall, float su, float sv, RenderImage source, float k[SKY_K][4]) {
    Render_SetUniform(E.shader, E.loc, k, SKY_K * 16);
    rect(E.shader, target, w, h, x, y, wide, tall, su, sv, source);
}

static void pass(RenderImage target, int w, int h, int x, int y, int size, RenderImage source, int source_size, int kind, float param, float k[SKY_K][4]) {
    k[0][0] = (float)kind; k[0][1] = (float)source_size; k[0][2] = (float)size; k[0][3] = param;
    pass_rect(target, w, h, x, y, size, size, (float)size, (float)size, source, k);
}

// The picture in work[0] becomes slot's maps
static void blur_into(int slot) {
    float k[SKY_K][4] = { 0 };
    for (int i = 1; i < 3; i++) pass(E.work[i], WORK[i], WORK[i], 0, 0, WORK[i], E.work[i - 1], WORK[i - 1], PASS_SHRINK, 0, k);
    int aw = atlas_w(), ah = atlas_h();
    int sx = slot % E.cols * ENV_SLOT_W, sy = slot / E.cols * ENV_SLOT_H;
    for (int l = 0; l < ENV_LEVELS; l++) {
        int src = l == 0 ? 0 : l < 3 ? 1 : 2;
        pass(E.atlas, aw, ah, sx + PLACE[l][0], sy + PLACE[l][1], PLACE[l][2], E.work[src], WORK[src],
             l == 0 ? PASS_COPY : l == ENV_LEVELS - 1 ? PASS_MATTE : PASS_ROUGH, (float)l * 0.2f, k);
    }
}

// ---------- The sky ----------

static void put(float *v, Color c, float w) { v[0] = c.r / 255.0f; v[1] = c.g / 255.0f; v[2] = c.b / 255.0f; v[3] = w; }

static Vector3 col(Color c) { return (Vector3){ c.r / 255.0f, c.g / 255.0f, c.b / 255.0f }; }

// eb_air and eb_sky_air, for the colours the CPU needs
static float air(float X, float h, float slant) {
    const float c = sqrtf(X + h);
    if (slant >= 0) return c / (c * slant + 1) * expf(-h);
    const float x0 = sqrtf(1 - slant * slant) * (X + h);
    return 2 * sqrtf(x0) * expf(X - x0) - c / (1 - c * slant) * expf(-h);
}
static const float AIR_BLUE[3] = { 5.8e-6f, 13.5e-6f, 33.1e-6f }, AIR_OZONE[3] = { 1.3e-6f, 3.76e-6f, 0.18e-6f };
#define EARTH 6.371e6f

Vector3 Air_Sun(Vector3 to_sun, float haze) {
    float out[3];
    const float a = 8000 * air(EARTH / 8000, 0, to_sun.y), b = 1200 * air(EARTH / 1200, 0, to_sun.y) * 4.4e-6f * fmaxf(haze, 0);
    for (int i = 0; i < 3; i++) out[i] = powf(expf(-fminf((AIR_BLUE[i] + AIR_OZONE[i]) * a + b, 80)), 0.4545f);
    const float noon[3] = { 0.965f, 0.915f, 0.86f };                       // (white when it is high)
    const float set = Clamp((to_sun.y + 0.03f) / 0.05f, 0, 1);
    return (Vector3){ fminf(out[0] / noon[0], 1) * set, fminf(out[1] / noon[1], 1) * set, fminf(out[2] / noon[2], 1) * set };
}

Vector3 Air_Color(Vector3 d, Vector3 sun, float haze) {
    const float up = fmaxf(d.y, 0), dust = 4.0e-6f * fmaxf(haze, 0), reach = fminf((sqrtf(up * up + 2 * 6.0e4f / EARTH) - up) * EARTH, 6.0e5f), c = Vector3DotProduct(d, sun), g = 0.76f;
    const float small = 0.0597f * (1 + c * c), large = 0.1194f * (1 - g * g) * (1 + c * c) / ((2 + g * g) * powf(fmaxf(1 + g * g - 2 * g * c, 1e-4f), 1.5f));
    float sum[3] = { 0 }, gone[3] = { 0 }, before = 0;
    for (int i = 0; i < 14; i++) {
        const float u = (float)(i + 1) / 14, t1 = reach * u * u, t = (before + t1) * 0.5f, dt = t1 - before;
        before = t1;
        const float h = up * t + t * t / (2 * EARTH), slant = Clamp((sun.y * (EARTH + up * t) + (d.x * sun.x + d.z * sun.z) * t) / (EARTH + h), -1, 1);
        const float a = expf(-h / 8000), b = expf(-h / 1200), far_a = 8000 * air(EARTH / 8000, h / 8000, slant), far_b = 1200 * air(EARTH / 1200, h / 1200, slant);
        for (int k = 0; k < 3; k++) {
            const float out = (AIR_BLUE[k] + AIR_OZONE[k]) * a + dust * 1.1f * b, s = (AIR_BLUE[k] + AIR_OZONE[k]) * far_a + dust * 1.1f * far_b, seen = expf(-(gone[k] + out * dt * 0.5f));
            gone[k] += out * dt;
            sum[k] += seen * dt * (expf(-fminf(s, 80)) * (AIR_BLUE[k] * a * small + dust * b * large) + expf(-fminf(s * 0.25f, 80)) * (AIR_BLUE[k] * a + dust * b) * 0.022f);
        }
    }
    for (int k = 0; k < 3; k++) sum[k] = powf(fmaxf(1 - expf(-sum[k] * 22 * 1.35f), 1e-6f), 0.4545f);
    return (Vector3){ sum[0] + 0.014f, sum[1] + 0.02f, sum[2] + 0.036f };                  // (a night is not quite black)
}

Color Sky_Horizon(const CSky *s) {
    if (s->mode != SKY_REALISTIC) return s->color;
    Vector3 dir = { 0, -1, 0 }, sum = { 0 };
    Lighting_Sun(&dir, NULL, NULL);
    dir = Vector3Negate(dir);
    for (int i = 0; i < 6; i++) {                                           // all around, a little above the horizon
        const float a = (float)i * PI / 3;
        sum = Vector3Add(sum, Air_Color(Vector3Normalize((Vector3){ sinf(a), 0.05f, cosf(a) }), dir, s->haze));
    }
    return (Color){ (unsigned char)fminf(sum.x * 42.5f, 255), (unsigned char)fminf(sum.y * 42.5f, 255), (unsigned char)fminf(sum.z * 42.5f, 255), 255 };
}

static Texture2D sky_params(const CSky *s, const char *root, bool disc, float k[SKY_K][4]) {
    Texture2D tex = s->mode == SKY_PICTURE && s->texture[0] ? MatCache_Texture(root, s->texture) : (Texture2D){ 0 };
    put(k[4], s->color, tex.id ? 1.0f : s->mode == SKY_GRADIENT ? 2.0f : 0.0f);
    put(k[5], s->top, s->rotation * DEG2RAD);
    put(k[6], s->ground, cosf(Clamp(s->sun_size, 0, 90) * 0.5f * DEG2RAD));
    put(k[7], s->tint, 0);
    Vector3 dir = { 0, -1, 0 };
    const CLight *sun = NULL;
    const bool has_sun = Lighting_Sun(&dir, &sun, NULL);
    dir = Vector3Negate(dir);
    if (s->mode >= SKY_GRADIENT && has_sun) {
        float up = Clamp((dir.y + 0.1f) / 0.15f, 0, 1);            // gone once it has set
        memcpy(k[8], (float[4]){ dir.x, dir.y, dir.z, s->sun_glow * up }, 16);
        put(k[9], sun->color, disc && s->sun_size > 0 ? 1.0f : 0.0f);
    }
    if (s->mode == SKY_REALISTIC) {
        put(k[4], WHITE, 3);
        memcpy(k[5], (float[4]){ fmaxf(s->haze, 0), fmaxf(s->stars, 0) }, 16);
        if (!has_sun) dir = (Vector3){ 0, 1, 0 };
        memcpy(k[8], (float[4]){ dir.x, dir.y, dir.z, s->sun_glow / 0.6f }, 16);
        const float day = Clamp((dir.y + 0.1f) / 0.3f, 0.03f, 1);          // the ground is as dark as the sky
        for (int i = 0; i < 3; i++) k[6][i] *= day;
        k[9][3] = disc ? 1.0f : 0.0f;
        if (s->sun_size <= 0) k[6][3] = 2;
    }
    CloudLook look;
    if (Clouds_Look(s, &look)) {
        const Vector3 high = s->mode == SKY_REALISTIC ? Air_Color((Vector3){ 0, 1, 0 }, dir, s->haze) : s->mode == SKY_GRADIENT ? Vector3Lerp(col(s->color), col(s->top), 0.4f) : col(s->color);
        const float grey = (high.x + high.y + high.z) / 3;                 // from all of the sky and the ground: less blue than straight up
        memcpy(k[10], (float[4]){ (high.x + grey) * 0.55f, (high.y + grey) * 0.55f, (high.z + grey) * 0.55f, look.height }, 16);
        put(k[11], s->cloud_color, look.blend);
        if (s->mode == SKY_COLOR) put(k[9], has_sun ? sun->color : WHITE, 0);
        if (s->mode == SKY_COLOR && has_sun) memcpy(k[8], (float[4]){ dir.x, dir.y, dir.z, 0 }, 16);
        memcpy(k[12], (float[4]){ look.moved[0].x, look.moved[0].y, look.moved[1].x, look.moved[1].y }, 16);
        for (int i = 0; i < 2; i++) Render_SetUniformImage(E.shader, E.loc_cloud[i], look.map[i]);
    }
    return tex;
}

bool environment_draw_sky(const CSky *s, const char *root) {
    if (!shader_ready()) return false;
    Matrix view = Render_View(), proj = Render_Projection(), back = MatrixInvert(view);
    Vector3 right = { back.m0, back.m1, back.m2 }, up = { back.m4, back.m5, back.m6 }, fwd = { -back.m8, -back.m9, -back.m10 };
    float k[SKY_K][4] = { { PASS_BACKGROUND } };
    if (proj.m15 == 0 && proj.m0 != 0 && proj.m5 != 0) {           // perspective: the rays through the picture (an orthographic camera sees one point of the sky)
        Vector3 x = Vector3Scale(right, 1 / proj.m0), y = Vector3Scale(up, 1 / proj.m5);
        fwd = Vector3Add(fwd, Vector3Add(Vector3Scale(x, proj.m8), Vector3Scale(y, proj.m9)));
        memcpy(k[1], &x, 12);
        memcpy(k[2], &y, 12);
    }
    memcpy(k[3], &fwd, 12);
    Texture2D tex = sky_params(s, root, !E.capturing, k);
    RenderState before = Render_GetState(), st = before;
    st.depth_test = st.depth_write = st.wire = false;
    st.cull = RENDER_CULL_NONE;
    Render_Flush();
    Render_SetState(st);
    Render_SetView(MatrixIdentity());
    Render_SetProjection(MatrixIdentity());
    Render_SetUniform(E.shader, E.loc, k, SKY_K * 16);
    Render_SetBatchShader(E.shader);
    RenderVertex v[6] = {
        { -1, -1, 0, -1, -1, 255, 255, 255, 255 }, { 1, -1, 0, 1, -1, 255, 255, 255, 255 }, { 1, 1, 0, 1, 1, 255, 255, 255, 255 },
        { -1, -1, 0, -1, -1, 255, 255, 255, 255 }, { 1, 1, 0, 1, 1, 255, 255, 255, 255 }, { -1, 1, 0, -1, 1, 255, 255, 255, 255 },
    };
    Render_Vertices(RENDER_TRIANGLES, (RenderImage){ tex.id }, v, 6);
    Render_Flush();
    Render_SetBatchShader((RenderShader){ 0 });
    Render_SetView(view);
    Render_SetProjection(proj);
    Render_SetState(before);
    return true;
}

static void update_sky(const CSky *s, const char *root, const World *world) {
    float k[SKY_K][4] = { 0 };
    Texture2D tex = sky_params(s, root, false, k);
    SkyKey key;
    memset(&key, 0, sizeof key);                                   // (compared as bytes)
    memcpy(key.v, k[4], sizeof key.v);
    memset(key.v + 27, 0, 36);                                      // (the clouds move all the time: Clouds_Update says when it is worth it)
    if (s->mode == SKY_REALISTIC) for (int i = 0; i < 3; i++) key.v[16 + i] = roundf(key.v[16 + i] * 300);
    key.tex = tex.id;
    key.world = world;
    if (E.sky_done && memcmp(&key, &E.sky, sizeof key) == 0) return;
    E.sky = key;
    E.sky_done = true;
    if (E.job >= 0) E.job_face = 0;                                // it was using the same images: that picture starts again
    pass(E.work[0], WORK[0], WORK[0], 0, 0, WORK[0], (RenderImage){ tex.id }, 1, PASS_SKY, 0, k);
    blur_into(0);
}

// ---------- Probes ----------

static const Vector3 FWD[6] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
static const Vector3 UP[6]  = { { 0, 1, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 0, 0, 1 }, { 0, 1, 0 }, { 0, 1, 0 } };

static void take_side(const Probe *p, int f, const World *world, ModelCache *c, Terrain *terrain) {
    const float wide = 1.0f + 2.0f / FACE;                         // a little over 90 degrees, so the sides meet without a seam
    Render_SetTarget(E.face);
    const CSky *sky = Sky_Find(world);
    Render_Clear(sky ? Sky_Horizon(sky) : (Color){ 150, 182, 214, 255 });
    Render_SetView(MatrixLookAt(p->pos, Vector3Add(p->pos, FWD[f]), UP[f]));
    Render_SetProjection(MatrixPerspective(2.0 * atan(wide), 1.0, 0.05, fmaxf(p->p->distance, 1.0f)));
    RenderState st = Render_GetState();
    st.depth_test = st.depth_write = true;
    st.cull = RENDER_CULL_BACK;
    st.blend = 0;
    st.scissor = st.wire = false;
    Render_SetState(st);
    scene_draw_surroundings(world, c, terrain, p->pos, p->p->mode == PROBE_ONCE);
    float k[SKY_K][4] = { 0 };
    Vector3 right = Vector3CrossProduct(FWD[f], UP[f]);
    memcpy(k[1], &right, 12);
    memcpy(k[2], &UP[f], 12);
    memcpy(k[3], &FWD[f], 12);
    pass(E.work[0], WORK[0], WORK[0], 0, 0, WORK[0], E.face, FACE, PASS_FACE, wide, k);
}

static float box_distance(const Probe *p, Vector3 at) {
    Vector3 d = Vector3Subtract(at, p->pos);
    float l[3] = { fabsf(Vector3DotProduct(d, p->axis[0])) - p->half.x, fabsf(Vector3DotProduct(d, p->axis[1])) - p->half.y, fabsf(Vector3DotProduct(d, p->axis[2])) - p->half.z };
    return Vector3Length((Vector3){ fmaxf(l[0], 0), fmaxf(l[1], 0), fmaxf(l[2], 0) });
}

static int nearest(const void *a, const void *b) {
    const Probe *p = a, *q = b;
    return p->dist != q->dist ? (p->dist > q->dist) - (p->dist < q->dist) : (p->entity > q->entity) - (p->entity < q->entity);
}
static int smallest(const void *a, const void *b) {
    const Probe *p = a, *q = b;
    return p->volume != q->volume ? (p->volume > q->volume) - (p->volume < q->volume) : (p->entity > q->entity) - (p->entity < q->entity);
}

#define GATHER 512
static int gather(const World *world, Vector3 eye, Probe *out) {
    ComponentId ids[] = { World_FindComponent(world, CReflectionProbeType.name), World_FindComponent(world, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return 0;
    int n = 0;
    for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q);) {
        if (n == GATHER) continue;
        const CReflectionProbe *c = q.data[0];
        Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
        Probe *p = &out[n++];
        *p = (Probe){ .entity = q.entity, .p = c, .pos = { m.m12, m.m13, m.m14 }, .slot = -1,
                      .axis = { { m.m0, m.m1, m.m2 }, { m.m4, m.m5, m.m6 }, { m.m8, m.m9, m.m10 } } };
        float len[3];
        for (int i = 0; i < 3; i++) { len[i] = Vector3Length(p->axis[i]); p->axis[i] = Vector3Normalize(p->axis[i]); }
        p->half = (Vector3){ fabsf(c->size.x) * len[0] * 0.5f, fabsf(c->size.y) * len[1] * 0.5f, fabsf(c->size.z) * len[2] * 0.5f };
        p->volume = p->half.x * p->half.y * p->half.z;
        p->dist = box_distance(p, eye);
    }
    qsort(out, (size_t)n, sizeof *out, nearest);
    return n < ENV_PROBES ? n : ENV_PROBES;
}

// Each probe in use has a slot, and keeps it while it is
static void assign(Probe *p, int n) {
    for (int i = 0; i < ENV_PROBES; i++) E.slot[i].wanted = false;
    for (int i = 0; i < n; i++)
        for (int s = 0; s < ENV_PROBES; s++) if (E.slot[s].entity == p[i].entity) { p[i].slot = s; E.slot[s].wanted = true; }
    for (int s = 0; s < ENV_PROBES; s++) if (!E.slot[s].wanted && E.slot[s].entity) { E.slot[s] = (Slot){ 0 }; if (E.job == s) E.job = -1; }
    for (int i = 0, s = 0; i < n; i++) {
        if (p[i].slot >= 0) continue;
        while (E.slot[s].entity) s++;
        E.slot[s] = (Slot){ .entity = p[i].entity, .wanted = true, .seen = p[i].pos };
        p[i].slot = s;
    }
}

// The next picture to take: one that is missing first, then one out of date, then the realtime ones in turn
static const Probe *next_probe(const Probe *p, int n) {
    const Probe *stale = NULL;
    for (int i = 0; i < n; i++) {
        Slot *s = &E.slot[p[i].slot];
        s->still = Vector3Distance(s->seen, p[i].pos) < 1e-4f ? s->still + 1 : 0;
        s->seen = p[i].pos;
        if (!s->done) return &p[i];
        bool moved = Vector3Distance(s->taken, p[i].pos) > 1e-3f && s->still > 10;       // not on every frame of a drag
        bool late = !MatCache_Busy() && s->textures != MatCache_Ready();                    // pictures came in after it was taken
        if (p[i].p->mode == PROBE_ONCE && (s->asked || moved || late) && !stale) stale = &p[i];
    }
    if (stale) return stale;
    for (int i = 0; i < n; i++) {
        const Probe *q = &p[(E.turn + 1 + i) % n];
        if (q->p->mode == PROBE_REALTIME) { E.turn = (int)(q - p); return q; }
    }
    return NULL;
}

// One frame's share of the pictures. True: the lights were gathered for a probe
static bool update_probes(const World *world, ModelCache *c, Terrain *terrain, const Probe *p, int n) {
    const Probe *now = NULL;
    const Probe *due = next_probe(p, n);                           // (also when one is under way: it watches the probes move)
    for (int i = 0; i < n && E.job >= 0; i++) if (p[i].slot == E.job) now = &p[i];
    if (due && !E.slot[due->slot].done) { if (now != due) now = NULL; }          // a missing one goes before a realtime one half way
    if (!now) {
        now = due;
        if (!now) { E.job = -1; return false; }
        E.job = now->slot;
        E.job_face = 0;
    }
    Slot *s = &E.slot[now->slot];
    bool whole = now->p->mode == PROBE_ONCE || !s->done;
    E.capturing = true;
    Lighting_Collect(world, now->pos);
    if (whole) {                                                   // (a realtime one uses the sun's shadows of the last frame)
        Shadows_Render(world, c, terrain, now->pos);
        LocalShadows_Render(world, c, terrain, now->pos);
    }
    Lighting_Upload();
    if (whole) {
        E.job_face = 0;
    }
    if (E.job_face == 0) { s->taken = now->pos; s->textures = MatCache_Ready(); }
    do take_side(now, E.job_face++, world, c, terrain); while (whole && E.job_face < 6);
    E.capturing = false;
    if (E.job_face >= 6) {
        blur_into(now->slot + 1);
        s->done = true;
        s->asked = false;
        E.job = -1;
        E.captures++;
    }
    return true;
}

// ---------- Baked light ----------

static int per_row(const LightGrid *g) { return E.cols * ENV_SLOT_W / g->n[0]; }
static int coarse_rows(const LightGrid *g) { int p = per_row(g); return (g->n[1] * 6 + p - 1) / p * g->n[2]; }
static int index_rows(const LightGrid *g) { const int wide = E.cols * ENV_SLOT_W; return g->tiles ? (g->cells[0] * g->cells[1] * g->cells[2] * 3 + wide - 1) / wide : 0; }
static int tile_rows(const LightGrid *g) { const int p = E.cols * ENV_SLOT_W / LIGHT_TILE; return (g->tiles + p - 1) / p * LIGHT_TILE; }
static int rows_of(const LightGrid *g) { return coarse_rows(g) + index_rows(g) + tile_rows(g); }

// Bytes into the atlas as they are, over its whole width
static void put_rows(const unsigned char *px, int y, int rows) {
    RenderImage img = Render_MakeImage(atlas_w(), rows, px);
    float k[SKY_K][4] = { { PASS_GRID, 1 } };
    pass_rect(E.atlas, atlas_w(), atlas_h(), 0, y, atlas_w(), rows, 1, 1, img, k);
    Render_FreeImage(img);
}

static void put_fine(const LightGrid *g, int y) {
    const int wide = atlas_w(), p = wide / LIGHT_TILE, a = index_rows(g), t = tile_rows(g);
    unsigned char *px = calloc((size_t)wide * (size_t)(a > t ? a : t), 4);
    if (!px) return;
    const size_t n = (size_t)g->cells[0] * (size_t)g->cells[1] * (size_t)g->cells[2] * 6;
    for (size_t i = 0; i < n; i++) { px[i * 2] = (unsigned char)(g->index[i] & 255); px[i * 2 + 1] = (unsigned char)(g->index[i] >> 8); }
    put_rows(px, y, a);
    memset(px, 0, (size_t)wide * (size_t)t * 4);
    for (int i = 0; i < g->tiles; i++)
        for (int r = 0; r < LIGHT_TILE; r++)
            memcpy(px + ((size_t)(i / p * LIGHT_TILE + r) * (size_t)wide + (size_t)(i % p * LIGHT_TILE)) * 4, g->tile + (i * LIGHT_TILE + r) * LIGHT_TILE * 4, LIGHT_TILE * 4);
    put_rows(px, y + a, t);
    free(px);
}

// The boxes' light into the atlas, when they or the atlas changed; then their numbers for the shaders
static void update_grids(void) {
    int y = E.rows * ENV_SLOT_H, kept = 0;
    for (int i = 0; i < E.grid_n; i++) {
        LightBox *b = &E.grid[i];
        const LightGrid *g = b->grid;
        int p = per_row(g), h = coarse_rows(g), w = p * g->n[0];
        if (E.grid_stamp[i] != b->stamp) {
            unsigned char *px = calloc((size_t)w * (size_t)h, 4);
            if (!px) continue;
            size_t line = (size_t)g->n[0] * 4;
            for (int t = 0; t < g->n[1] * 6; t++)
                for (int z = 0; z < g->n[2]; z++)
                    memcpy(px + ((size_t)(t / p * g->n[2] + z) * (size_t)w + (size_t)(t % p * g->n[0])) * 4, g->texel + (size_t)(t * g->n[2] + z) * line, line);
            RenderImage img = Render_MakeImage(w, h, px);
            free(px);
            float k[SKY_K][4] = { { PASS_GRID } };
            pass_rect(E.atlas, atlas_w(), atlas_h(), 0, y, w, h, 1, 1, img, k);
            Render_FreeImage(img);
            if (g->tiles) put_fine(g, y + h);
            for (int j = i + 1; j < LIGHT_VOLUMES; j++) E.grid_stamp[j] = 0;        // (they may lie elsewhere now)
            E.grid_stamp[i] = b->stamp;
        }
        int o = kept++ * 4;
        float *row[3] = { E.grid_x + o, E.grid_y + o, E.grid_z + o };
        for (int a = 0; a < 3; a++) memcpy(row[a], (float[4]){ b->axis[a].x, b->axis[a].y, b->axis[a].z, -Vector3DotProduct(b->axis[a], b->pos) }, 16);
        memcpy(E.grid_half + o, (float[4]){ fmaxf(b->half.x, 1e-4f), fmaxf(b->half.y, 1e-4f), fmaxf(b->half.z, 1e-4f), b->v->blend }, 16);
        memcpy(E.grid_size + o, (float[4]){ (float)g->n[0], (float)g->n[1], (float)g->n[2], (float)y }, 16);
        memcpy(E.grid_info + o, (float[4]){ (float)p, b->v->intensity, g->offset, 0 }, 16);
        memset(E.grid_fine + o * 2, 0, 32);
        if (g->tiles) memcpy(E.grid_fine + o * 2, (float[8]){ (float)g->cells[0], (float)g->cells[1], (float)g->cells[2], 1 / g->cell, (float)(y + h), (float)(y + h + index_rows(g)), (float)(E.cols * ENV_SLOT_W / LIGHT_TILE), 0 }, 32);
        y += rows_of(g);
    }
    E.strength[3] = (float)kept;
}

void Environment_Update(const World *world, ModelCache *c, const char *root, Terrain *terrain, Vector3 eye) {
    memset(E.strength, 0, sizeof E.strength);
    E.probe_n = 0;
    if (!world || !c || !ModelCache_Gpu(c) || E.capturing) return;
    const CSky *sky = Sky_Find(world);
    bool lit = sky && sky->light > 0;
    Vector3 to_sun = { 0, -1, 0 };
    const bool sun = Lighting_Sun(&to_sun, NULL, NULL);
    to_sun = sun ? Vector3Negate(to_sun) : (Vector3){ 0, 1, 0 };
    if (Clouds_Update(sky, to_sun, eye)) E.sky_done = false;
    cloud_wanted = Clouds_On(sky) && sun && sky->clouds > 0 && sky->cloud_shadows > 0;
    memset(E.cloud, 0, sizeof E.cloud);
    static Probe probes[GATHER];
    int n = gather(world, eye, probes);
    if (world != E.world) {                                        // another scene: nothing here is its
        E.world = world;
        memset(E.slot, 0, sizeof E.slot);
        E.job = -1;
        E.screen_taken = false;
    }
    assign(probes, n);
    E.grid_n = LightVolume_Gather(world, c, eye, E.grid);
    bool wide = n > 0 || E.screen_h > 0;                           // the screen needs the atlas as wide as with probes
    if (!lit && !n && !E.grid_n && !E.screen_h && !cloud_wanted) return;
    if (!shader_ready()) return;
    int cols = E.cols, grid_h = 0;
    E.cols = wide || cols > 1 ? COLS : 1;                         // (rows_of counts with it)
    for (int i = 0; i < E.grid_n; i++) grid_h += rows_of(E.grid[i].grid);
    E.cols = cols;
    PROFILE_ZONE(zone, "Sky and probes");
    Profiler_Begin(zone);
    RenderImage target = Render_Target();
    Matrix view = Render_View(), proj = Render_Projection();
    RenderState state = Render_GetState();
    if (images_ready(wide, grid_h)) {
        update_grids();
        if (cloud_wanted) {
            const int y = E.rows * ENV_SLOT_H + E.grid_h + E.screen_room;
            Clouds_DrawShadow(sky, to_sun, eye, E.atlas, atlas_w(), atlas_h(), 0, y, E.cloud, E.cloud + 4);
            E.cloud[6] = (float)y;
        }
        if (lit) {
            update_sky(sky, root, world);
            E.strength[0] = sky->light;
            E.strength[1] = sky->reflections;
        }
        if (n && update_probes(world, c, terrain, probes, n)) Lighting_Collect(world, eye);
        qsort(probes, (size_t)n, sizeof *probes, smallest);
        for (int i = 0; i < n; i++) {
            const Probe *p = &probes[i];
            if (!E.slot[p->slot].done) continue;
            int o = E.probe_n++ * 4;
            float *row[3] = { E.x + o, E.y + o, E.z + o };
            for (int a = 0; a < 3; a++) memcpy(row[a], (float[4]){ p->axis[a].x, p->axis[a].y, p->axis[a].z, -Vector3DotProduct(p->axis[a], p->pos) }, 16);
            Vector3 at = E.slot[p->slot].taken;
            memcpy(E.pos + o, (float[4]){ at.x, at.y, at.z, (float)(p->slot + 1) }, 16);
            memcpy(E.half + o, (float[4]){ p->half.x, p->half.y, p->half.z, p->p->blend }, 16);
            memcpy(E.info + o, (float[4]){ p->p->intensity, p->p->box_projection ? 1.0f : 0.0f, 0, 0 }, 16);
        }
        E.strength[2] = (float)E.probe_n;
    }
    Render_SetTarget(target);
    Render_SetView(view);
    Render_SetProjection(proj);
    Render_SetState(state);
    Profiler_End(zone);
}

void Environment_Locate(RenderShader s, EnvironmentLocs *l) {
    l->strength = Render_ShaderLocation(s, "ebEnv");
    l->cloud = Render_ShaderLocation(s, "ebCloud");
    l->atlas_size = Render_ShaderLocation(s, "ebEnvAtlas");
    l->pos = Render_ShaderLocation(s, "ebProbePos");
    l->row_x = Render_ShaderLocation(s, "ebProbeX");
    l->row_y = Render_ShaderLocation(s, "ebProbeY");
    l->row_z = Render_ShaderLocation(s, "ebProbeZ");
    l->half = Render_ShaderLocation(s, "ebProbeHalf");
    l->info = Render_ShaderLocation(s, "ebProbeInfo");
    l->map = Render_ShaderLocation(s, "envMap");
    l->grid_x = Render_ShaderLocation(s, "ebGridX");
    l->grid_y = Render_ShaderLocation(s, "ebGridY");
    l->grid_z = Render_ShaderLocation(s, "ebGridZ");
    l->grid_half = Render_ShaderLocation(s, "ebGridHalf");
    l->grid_size = Render_ShaderLocation(s, "ebGridSize");
    l->grid_fine = Render_ShaderLocation(s, "ebGridFine");
    l->grid_info = Render_ShaderLocation(s, "ebGridInfo");
    l->screen = Render_ShaderLocation(s, "ebScreen");
    l->screen_row = Render_ShaderLocation(s, "ebScreenRow");
}

void Environment_Apply(RenderShader s, const EnvironmentLocs *l) {
    float strength[4];
    memcpy(strength, E.strength, 16);
    if (E.capturing) strength[2] = 0;                              // a probe's picture has no other probes' light in it
    Render_SetUniform(s, l->strength, strength, 16);
    Render_SetUniform(s, l->cloud, E.cloud, 32);
    bool on = E.screen_taken && E.screen_h > 0 && !E.capturing;
    float screen[4] = { (float)(E.rows * ENV_SLOT_H + E.grid_h), (float)E.screen_w, (float)E.screen_h, on ? E.screen_reach : 0 };
    Render_SetUniform(s, l->screen, screen, 16);
    if (on) Render_SetUniform(s, l->screen_row, E.screen_row, 64);
    if (strength[0] <= 0 && strength[2] <= 0 && strength[3] <= 0 && !on && !E.lamp_rows && E.cloud[3] <= 0) return;
    float size[4] = { 1.0f / (float)atlas_w(), 1.0f / (float)atlas_h(), (float)E.cols, 0 };
    Render_SetUniform(s, l->atlas_size, size, 16);
    if (E.probe_n) {
        Render_SetUniform(s, l->pos, E.pos, (int)sizeof E.pos);
        Render_SetUniform(s, l->row_x, E.x, (int)sizeof E.x);
        Render_SetUniform(s, l->row_y, E.y, (int)sizeof E.y);
        Render_SetUniform(s, l->row_z, E.z, (int)sizeof E.z);
        Render_SetUniform(s, l->half, E.half, (int)sizeof E.half);
        Render_SetUniform(s, l->info, E.info, (int)sizeof E.info);
    }
    if (strength[3] > 0) {
        Render_SetUniform(s, l->grid_x, E.grid_x, (int)sizeof E.grid_x);
        Render_SetUniform(s, l->grid_y, E.grid_y, (int)sizeof E.grid_y);
        Render_SetUniform(s, l->grid_z, E.grid_z, (int)sizeof E.grid_z);
        Render_SetUniform(s, l->grid_half, E.grid_half, (int)sizeof E.grid_half);
        Render_SetUniform(s, l->grid_size, E.grid_size, (int)sizeof E.grid_size);
        Render_SetUniform(s, l->grid_fine, E.grid_fine, (int)sizeof E.grid_fine);
        Render_SetUniform(s, l->grid_info, E.grid_info, (int)sizeof E.grid_info);
    }
    if (l->map >= 0) Render_SetUniformImage(s, l->map, E.atlas);
}

void Environment_WantLamps(bool any) { if (any) E.lamp_room = LAMP_ROWS; }      // (kept: making the atlas new takes every probe again)

bool Environment_PutLamps(const float *table, int rows, int *first) {
    static RenderShader copy;
    static bool failed;
    static int loc;
    Environment_WantLamps(true);
    if (failed || rows > LAMP_ROWS || !shader_ready()) return false;
    if (!copy.id) {
        copy = Render_LoadShader(VS, LAMPS_FS);
        failed = !copy.id || !Render_TargetFormatOk(RENDER_FORMAT_RGBA16F);
        if (failed) { Log_Error("Lights: this graphics card cannot keep the list of lamps; point, spot and area lights are off"); return false; }
        loc = Render_ShaderLocation(copy, "dataLamps");
    }
    RenderImage target = Render_Target();
    Matrix view = Render_View(), proj = Render_Projection();
    RenderState state = Render_GetState();
    size_t size = (size_t)rows * LAMP_WIDTH * 16;
    bool ok = images_ready(E.cols > 1, E.grid_h);
    if (ok && !(E.lamp_now && E.lamp_rows == rows && memcmp(E.lamp_now, table, size) == 0)) {
        RenderImage img = Render_MakeDataImage(LAMP_WIDTH, rows, table);
        if (!E.lamp_now) E.lamp_now = malloc((size_t)LAMP_ROWS * LAMP_WIDTH * 16);
        if (E.lamp_now) memcpy(E.lamp_now, table, size);
        E.lamp_rows = rows;
        ok = img.id != 0;
        if (ok) {
            Render_SetUniformImage(copy, loc, img);
            rect(copy, E.atlas, atlas_w(), atlas_h(), 0, atlas_h() - E.lamp_room, LAMP_WIDTH, rows, LAMP_WIDTH, (float)rows, img);
        }
        Render_FreeImage(img);
    }
    Render_SetTarget(target);
    Render_SetView(view);
    Render_SetProjection(proj);
    Render_SetState(state);
    *first = atlas_h() - E.lamp_room;
    return ok;
}

void Environment_WantScreen(int width, int height, float reach) {
    int most = COLS * ENV_SLOT_W;
    if (width > most) { height = (int)((float)height * (float)most / (float)width); width = most; }
    if (reach <= 0 || width < 1 || height < 1) width = height = 0;
    if (width != E.screen_w || height != E.screen_h) E.screen_taken = false;
    E.screen_w = width;
    E.screen_h = height;
    E.screen_reach = reach;
}

bool Environment_ScreenPlace(RenderImage *atlas, int *aw, int *ah, int *y, int *w, int *h) {
    if (!E.atlas.id || !E.screen_h || E.screen_h > E.screen_room || E.cols < COLS) return false;
    *atlas = E.atlas;
    *aw = atlas_w(); *ah = atlas_h();
    *y = E.rows * ENV_SLOT_H + E.grid_h;
    *w = E.screen_w; *h = E.screen_h;
    return true;
}

void Environment_ScreenTaken(Matrix m) {
    memcpy(E.screen_row, (float[16]){ m.m0, m.m4, m.m8, m.m12, m.m1, m.m5, m.m9, m.m13, m.m2, m.m6, m.m10, m.m14, m.m3, m.m7, m.m11, m.m15 }, 64);
    E.screen_taken = true;
}

static void unload(void) {
    Render_FreeImage(E.atlas);
    Render_FreeImage(E.face);
    for (int i = 0; i < 3; i++) Render_FreeImage(E.work[i]);
    if (E.shader.id) Render_FreeShader(E.shader);
    free(E.lamp_now);
    int captures = E.captures;
    memset(&E, 0, sizeof E);
    E.job = -1;
    E.captures = captures;
}

void Environment_Unload(void) {
    unload();
    Environment_Swap();
    unload();
    Environment_Swap();
    LightVolume_Unload();
    MaterialPreview_Unload();
    Clouds_Unload();
}
