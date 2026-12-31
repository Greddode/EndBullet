// Drawing water (water_draw.h)
#include "graphics/water_draw.h"
#include "engine/log.h"
#include "graphics/environment.h"
#include "graphics/lighting_internal.h"
#include "graphics/wind.h"
#include <math.h>
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- Shader ----------
// waterArea: its corners (x0, z0, x1, z1).  waterAt: height, 0: a grid over all of it, or metres the round grid reaches; seconds; have a picture of what is below
// waterWave[5]: direction times 2 pi / length (x, z), height, where it is in its cycle.  waterFlow: metres it flowed (x, z), height of the waves, ripples
// waterDeep: colour, 3 / clarity.  waterTint: colour, foam.  waterMore: caustics.  waterSee: the camera's x, y and w rows
#if defined(RLC_HLSL)
#define WATER_UNIFORMS "float4 waterArea; float4 waterAt; float4 waterWave[5]; float4 waterFlow; float4 waterEye;"
#else
#define WATER_UNIFORMS "uniform vec4 waterArea; uniform vec4 waterAt; uniform vec4 waterWave[5]; uniform vec4 waterFlow; uniform vec4 waterEye;"
#endif
// How high the water stands at p and how it leans there. coarse: metres; waves too short to be drawn so coarsely are left out (Water_WaveAt has the same waves)
#define WAVES_FS \
    V3 " eb_waves(" V2 " p, float coarse) {\n" \
    "    " V3 " sum = " V3 "(0.0, 0.0, 0.0); p -= waterFlow.xy;\n" \
    "    for (int i = 0; i < 5; i++) {\n" \
    "        " V2 " k = waterWave[i].xy; float a = waterWave[i].z * clamp(2.0 - length(k) * coarse * 0.7, 0.0, 1.0); if (a <= 0.0) continue;\n" \
    "        float at = dot(k, p) - waterWave[i].w, s = exp(sin(at) - 1.0); sum += " V3 "(s - 0.466, k * (s * cos(at))) * a;\n" \
    "    }\n" \
    "    return sum;\n" \
    "}\n"
#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; " WATER_UNIFORMS " };\n" WAVES_FS
    "struct vs_in { float3 vertexPosition : POSITION; };\n"
    "struct vs_out { float3 world : TEXCOORD0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; float3 v = i.vertexPosition;\n"
#define VS_END "    o.world = P; o.pos = mul(mvp, float4(P, 1.0)); return o; }\n"
#else
static const char *VS =
    "#version 330\n"
    "in vec3 vertexPosition; uniform mat4 mvp; " WATER_UNIFORMS "\nout vec3 world;\n#define lerp mix\n" WAVES_FS
    "void main() { vec3 v = vertexPosition;\n"
#define VS_END "    world = P; gl_Position = mvp * vec4(P, 1.0); }\n"
#endif
    "    " V2 " p = lerp(waterArea.xy, waterArea.zw, v.xy); float coarse = max(waterArea.z - waterArea.x, waterArea.w - waterArea.y) / 160.0;\n"
    "    if (waterAt.y > 0.0) { float r = waterAt.y * v.z; coarse = 0.1 + r * 0.035; p = clamp(waterEye.xz + v.xy * r, waterArea.xy, waterArea.zw); }\n"
    "    " V3 " P = " V3 "(p.x, waterAt.x + (waterFlow.z > 0.0 ? eb_waves(p, coarse).x : 0.0), p.y);\n" VS_END;

#define WATER_FS \
    V3 " eb_place(" V3 " p) { " V4 " h = " V4 "(p, 1.0); float w = dot(waterSee[2], h); return " V3 "(" V2 "(dot(waterSee[0], h), dot(waterSee[1], h)) / max(w, 1e-4) * 0.5 + 0.5, w); }\n" \
    "float eb_speck(" V2 " p) { float n = sin(dot(p, " V2 "(127.1, 311.7))) * 43758.5453; return n - floor(n); }\n" \
    "float eb_cloudy(" V2 " p) { " V2 " i = floor(p), f = p - i; f = f * f * (3.0 - 2.0 * f);\n" \
    "    return lerp(lerp(eb_speck(i), eb_speck(i + " V2 "(1.0, 0.0)), f.x), lerp(eb_speck(i + " V2 "(0.0, 1.0)), eb_speck(i + " V2 "(1.0, 1.0)), f.x), f.y); }\n" \
    /* light gathered into moving lines */ \
    "float eb_lines(" V2 " p, float t) {\n" \
    "    " V2 " q = p; float c = 0.0;\n" \
    "    for (int n = 0; n < 4; n++) { float u = t * (1.0 - 3.5 / float(n + 1)); q = p + " V2 "(cos(u - q.x) + sin(u + q.y), sin(u - q.y) + cos(u + q.x)); c += 1.0 / length(" V2 "(p.x / (sin(q.x + u) / 0.005), p.y / (cos(q.y + u) / 0.005))); }\n" \
    "    c = 1.17 - pow(max(c / 4.0, 0.0), 1.4); c = pow(abs(c), 8.0); return min(c, 4.0);\n" \
    "}\n" \
    V4 " eb_water(" V3 " P) {\n" \
    "    " V3 " V = ebView.xyz - P; float away = max(length(V), 1e-3); V /= away; float wide = away * waterEye.w / max(abs(V.y), 0.15), t = waterAt.z;\n"         /* metres a pixel shows of it */ \
    "    " V3 " w = eb_waves(P.xz, wide); " V2 " lean = w.yz;\n" \
    /* ripples: waves in every direction, each pushed along by those before it */ \
    "    " V2 " p = P.xz - waterFlow.xy, tilt = " V2 "(0.0, 0.0); float a = 1.0, k = 2.1, turn = 0.6, lost = 0.0, all = 0.0;\n" \
    "    for (int i = 0; i < 12; i++) {\n" \
    "        " V2 " d = " V2 "(sin(turn), cos(turn)); float at = dot(d, p) * k + t * sqrt(9.8 * k) * 0.8, s = exp(sin(at) - 1.0), g = s * cos(at), seen = clamp(2.0 - k * wide * 0.8, 0.0, 1.0);\n" \
    "        tilt += d * (g * a * seen); p += d * (g * a * 0.22 / k); all += a; lost += a * (1.0 - seen); a *= 0.86; k *= 1.21; turn += 2.4;\n" \
    "    }\n" \
    "    float gusty = 0.55 + 0.75 * eb_cloudy(P.xz * 0.045 - " V2 "(t * 0.11, t * 0.07)); lean += tilt * (waterFlow.w * 0.09 * gusty); lost = lost / all * waterFlow.w * gusty;\n" \
    "    " V3 " N = normalize(" V3 "(-lean.x, 1.0, -lean.y)), Ng = " V3 "(0.0, 1.0, 0.0); float rough = clamp(0.03 + 0.16 * lost, 0.03, 0.35); bool under = V.y < 0.0;\n" \
    "    if (under) { N = -N; Ng = -Ng; } if (dot(N, V) < 0.02) N = normalize(N + V * (0.02 - dot(N, V)));\n" \
    "    float F = 0.02 + 0.98 * pow(1.0 - clamp(dot(N, V), 0.0, 1.0), 5.0), thick = 1e4; " V3 " black = " V3 "(0.0, 0.0, 0.0), seen_ = black, coat = " V3 "(0.0, 0.1, 0.0);\n" \
    "    " V3 " here = eb_place(P); float slant = away / max(here.z, 1e-3);\n" \
    "    if (under) {\n"                             /* from below: the world above in a round window, the depths around it */ \
    "        " V3 " R = refract(-V, N, 1.33); float shut = dot(R, R) < 1e-4 ? 1.0 : F; if (waterAt.w > 0.5 && shut < 1.0) seen_ = BEHIND(eb_place(P + R * 3.0).xy).rgb;\n" \
    "        " V3 " deep = eb_lit_full(waterDeep.rgb, 0.0, 1.0, -Ng, P, 1.0, coat, -Ng);\n" \
    "        return " V4 "(eb_fog(lerp(waterAt.w > 0.5 ? seen_ : deep, deep, shut), P), waterAt.w > 0.5 ? 1.0 : 0.8);\n" \
    "    }\n" \
    "    if (waterAt.w > 0.5) {\n" \
    "        float d = BEHIND(here.xy).a; thick = max(d - here.z, 0.0) * slant;\n" \
    "        " V3 " there = eb_place(P + refract(-V, N, 0.75) * min(thick, 2.5) + V * 0.0 + " V3 "(N.x, 0.0, N.z) * min(thick, 1.0) * 0.4); " V4 " c = BEHIND(there.xy);\n" \
    "        if (c.a < here.z + 0.02) c = BEHIND(here.xy); else thick = (c.a - here.z) * slant;\n"          /* what stands out of the water is not seen through it */ \
    "        seen_ = c.rgb;\n" \
    "    }\n" \
    "    float drop = thick * max(V.y, 0.04); " V3 " eats = waterDeep.w * lerp(" V3 "(1.9, 1.9, 1.9), " V3 "(0.45, 0.45, 0.45), waterTint.rgb / max(max(waterTint.r, max(waterTint.g, waterTint.b)), 0.01));\n" \
    "    " V3 " through = exp(-eats * thick);\n" \
    /* where the ground is close, and on the crests: foam, in two layers that slide over each other */ \
    "    float foam = 0.0;\n" \
    "    if (waterTint.w > 0.0) {\n" \
    "        " V2 " q = P.xz - waterFlow.xy; float n = eb_cloudy(q * 2.3 + " V2 "(t * 0.35, 0.0)) * 0.5 + eb_cloudy(q * 5.1 - " V2 "(0.0, t * 0.5)) * 0.3 + eb_cloudy(q * 13.0 + t * 0.3) * 0.2;\n" \
    "        float shore = waterAt.w > 0.5 ? 1.0 - clamp(drop / (0.25 + 0.3 * waterFlow.z + 0.12 * sin(t * 0.9 + q.x * 0.35 + 2.0 * eb_cloudy(q * 0.3))), 0.0, 1.0) : 0.0;\n" \
    "        float crest = waterFlow.z > 0.0 ? clamp((w.x / waterFlow.z - 0.42) * 3.0, 0.0, 1.0) * clamp(waterFlow.z * 1.2, 0.0, 1.0) : 0.0;\n" \
    "        foam = clamp((max(shore, crest) * 1.15 + n - 1.0) * 3.5, 0.0, 1.0) * waterTint.w * clamp(1.6 - wide * 0.8, 0.35, 1.0);\n" \
    "    }\n" \
    "    if (waterMore.x > 0.0 && waterAt.w > 0.5 && drop > 0.02 && drop < 12.0) {\n" \
    "        " V3 " Q = P - V * thick, L = -normalize(ebSunDir.xyz); if (L.y > 0.05) {\n" \
    "            " V2 " q = Q.xz + L.xz / max(L.y, 0.3) * drop; float c = eb_lines(q * 1.9, t * 0.5) * 0.6 + eb_lines(" V2 "(q.y, -q.x) * 1.3 + 9.0, t * 0.42) * 0.4;\n" \
    "            seen_ *= 1.0 + waterMore.x * (c - 0.25) * min(drop * 3.0, 1.0) * exp(-drop * 0.35) * clamp(1.5 - wide * 6.0, 0.0, 1.0) * min(dot(ebSunColor.rgb, " V3 "(0.33, 0.33, 0.33)), 1.0) * eb_cloud_shade(Q) * eb_shadow_soft(Q, " V3 "(0.0, 1.0, 0.0), 0);\n" \
    "    } }\n" \
    /* the water's own colour is what comes back from its depth; a crest against the sun lets light through */ \
    "    " V3 " toSun = -normalize(ebSunDir.xyz); float glow = waterFlow.z > 0.0 ? clamp(w.x / waterFlow.z + 0.35, 0.0, 1.0) * pow(clamp(dot(-V, toSun), 0.0, 1.0), 4.0) : 0.0;\n" \
    "    " V3 " own = waterDeep.rgb * (1.0 - through) + waterTint.rgb * glow * 0.3; through *= 1.0 - foam;\n" \
    "    " V3 " c = eb_lit_full(lerp(own, " V3 "(0.86, 0.89, 0.9), foam), 0.0, lerp(rough, 0.9, foam), N, P, 1.0, coat, Ng);\n" \
    "    if (waterAt.w < 0.5) return " V4 "(eb_fog(c, P), 0.85);\n" \
    "    float edge = clamp(thick * 14.0, 0.0, 1.0); " V3 " o = eb_fog(c, P) - eb_fog(black, P) * through + seen_ * through * (1.0 - F);\n" \
    "    return " V4 "(lerp(seen_, o, edge), 1.0);\n" \
    "}\n"

#if defined(RLC_HLSL)
static const char *HEAD =
    "cbuffer fs_params : register(b0) { " WATER_UNIFORMS " float4 waterDeep; float4 waterTint; float4 waterMore; float4 waterSee[3]; };\n"
    "Texture2D waterBehind : register(t0); SamplerState waterBehind_smp : register(s0);\n"
    "#define BEHIND(at) waterBehind.SampleLevel(waterBehind_smp, at, 0)\n";
static const char *TAIL = WAVES_FS WATER_FS
    "struct ps_in { float3 world : TEXCOORD0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return eb_water(i.world); }\n";
#else
static const char *HEAD =
    "#version 330\n"
    "in vec3 world; out vec4 finalColor; " WATER_UNIFORMS "\n"
    "uniform vec4 waterDeep; uniform vec4 waterTint; uniform vec4 waterMore; uniform vec4 waterSee[3]; uniform sampler2D waterBehind;\n"
    "#define lerp mix\n#define BEHIND(at) textureLod(waterBehind, at, 0.0)\n";
static const char *TAIL = WAVES_FS WATER_FS
    "void main() { finalColor = eb_water(world); }\n";
#endif

const char *water_vs_source(void) { return VS; }
char *water_fs_source(void) {
    const size_t n = strlen(HEAD) + strlen(LIGHTING_FS) + strlen(TAIL) + 1;
    char *fs = malloc(n);
    if (fs) snprintf(fs, n, "%s%s%s", HEAD, LIGHTING_FS, TAIL);
    return fs;
}

// ---------- Drawing ----------

enum { U_AREA, U_AT, U_WAVE, U_FLOW, U_EYE, U_DEEP, U_TINT, U_MORE, U_SEE, U_COUNT };
static RenderShader shader;
static bool         tried;
static LightingLocs lit;
static int          loc[U_COUNT], loc_behind;
typedef struct { RenderBuffer pos, index; int count; } Grid;
static Grid square, round_;                       // over a small sheet; around the eye, for a large one

#define SIDE 160
#define RINGS 150
#define SPOKES 192
static Grid make_grid(bool ring) {
    Grid g = { 0 };
    const int nx = ring ? SPOKES : SIDE, ny = ring ? RINGS : SIDE;
    float *p = malloc((size_t)(nx + 1) * (size_t)(ny + 1) * 12);
    uint16_t *ix = malloc((size_t)nx * (size_t)ny * 12);
    if (p && ix) {
        float *v = p;
        uint16_t *i = ix;
        for (int y = 0; y <= ny; y++) for (int x = 0; x <= nx; x++, v += 3) {
            const float a = (float)(x % nx) / (float)nx * 2 * PI, r = (expf(6.0f * (float)y / (float)ny) - 1) / (expf(6.0f) - 1);
            v[0] = ring ? sinf(a) : (float)x / (float)nx;
            v[1] = ring ? cosf(a) : (float)y / (float)ny;
            v[2] = ring ? r : 0;
        }
        for (int y = 0; y < ny; y++) for (int x = 0; x < nx; x++, i += 6) {
            const int a = y * (nx + 1) + x, b = a + nx + 1;
            const int q[6] = { a, b, a + 1, a + 1, b, b + 1 };
            for (int j = 0; j < 6; j++) i[j] = (uint16_t)q[j];          // (both grids have under 65536 corners)
        }
        g.count = nx * ny * 6;
        g.pos = Render_MakeBuffer(p, (nx + 1) * (ny + 1) * 12, false);
        g.index = Render_MakeBuffer(ix, g.count * 2, true);
    }
    free(p);
    free(ix);
    return g;
}

static bool ready(void) {
    if (tried) return shader.id != 0;
    tried = true;
    char *fs = water_fs_source();
    if (fs) shader = Render_LoadShader(VS, fs);
    free(fs);
    if (!shader.id) { Log_Error("Water: its shader did not build; it is drawn plainly"); return false; }
    static const char *const names[U_COUNT] = { "waterArea", "waterAt", "waterWave", "waterFlow", "waterEye", "waterDeep", "waterTint", "waterMore", "waterSee" };
    for (int i = 0; i < U_COUNT; i++) loc[i] = Render_ShaderLocation(shader, names[i]);
    loc_behind = Render_ShaderLocation(shader, "waterBehind") - RENDER_IMAGE_LOC;
    Lighting_Locate(shader, &lit);
    square = make_grid(false);
    round_ = make_grid(true);
    return true;
}

bool WaterDraw_Sheet(const CWater *w, Vector3 at, Vector3 eye, RenderImage behind) {
    if (!ready()) return false;
    const float hx = w->size.x * 0.5f, hz = w->size.y * 0.5f, dx = fabsf(eye.x - at.x) + hx, dz = fabsf(eye.z - at.z) + hz;
    const bool small = fmaxf(w->size.x, w->size.y) <= 40;
    const double t = GetTime();
    const float area[4] = { at.x - hx, at.z - hz, at.x + hx, at.z + hz };
    const float where[4] = { at.y, small ? 0 : sqrtf(dx * dx + dz * dz) * 1.05f, (float)fmod(t, 3600), behind.id ? 1.0f : 0.0f };
    const float flow[4] = { (float)fmod((double)w->flow.x * t, 1e5), (float)fmod((double)w->flow.y * t, 1e5), fmaxf(w->waves, 0), fmaxf(w->ripples, 0) };
    const Matrix proj = Render_Projection(), m = MatrixMultiply(Render_View(), proj);
    int tw, th;
    Render_TargetSize(&tw, &th);
    const float from[4] = { eye.x, eye.y, eye.z, proj.m5 != 0 && th > 0 ? 2.0f / (proj.m5 * (float)th) : 0.002f };
    float wave[20];
    Water_Waves(w, t, wave);
    const Color d = w->deep_color, c = w->color;
    const float deep[4] = { d.r / 255.0f, d.g / 255.0f, d.b / 255.0f, 3.0f / fmaxf(w->clarity, 0.05f) }, tint[4] = { c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, Clamp(w->foam, 0, 1) }, more[4] = { fmaxf(w->caustics, 0) };
    const float see[12] = { m.m0, m.m4, m.m8, m.m12, m.m1, m.m5, m.m9, m.m13, m.m3, m.m7, m.m11, m.m15 };
    Lighting_Apply(shader, &lit, eye);
    Render_SetUniform(shader, loc[U_AREA], area, 16);
    Render_SetUniform(shader, loc[U_AT], where, 16);
    Render_SetUniform(shader, loc[U_WAVE], wave, 80);
    Render_SetUniform(shader, loc[U_FLOW], flow, 16);
    Render_SetUniform(shader, loc[U_EYE], from, 16);
    Render_SetUniform(shader, loc[U_DEEP], deep, 16);
    Render_SetUniform(shader, loc[U_TINT], tint, 16);
    Render_SetUniform(shader, loc[U_MORE], more, 16);
    Render_SetUniform(shader, loc[U_SEE], see, 48);
    const Grid *g = small ? &square : &round_;
    RenderDraw draw = { .shader = shader, .model = MatrixIdentity(), .indices = g->index, .count = g->count };
    draw.attrs[RENDER_ATTR_POSITION] = g->pos;
    if (behind.id && loc_behind >= 0 && loc_behind < RENDER_MAX_IMAGES) draw.images[loc_behind] = behind;
    RenderState saved = Render_GetState(), st = saved;
    st.cull = RENDER_CULL_NONE;
    Render_SetState(st);
    Render_Draw(&draw);
    Render_SetState(saved);
    return true;
}

void WaterDraw_Unload(void) {
    if (shader.id) Render_FreeShader(shader);
    Render_FreeBuffer(square.pos); Render_FreeBuffer(square.index);
    Render_FreeBuffer(round_.pos); Render_FreeBuffer(round_.index);
    shader = (RenderShader){ 0 };
    square = round_ = (Grid){ 0 };
    tried = false;
}
