// Volumetric fog (mist.h): for each pixel of a half-size image, the light that the air scatters towards the eye along the way to
// what shows there (colour), and how much of that still comes through (alpha). postfx_depth.c blurs it and lays it on the scene.
#include "engine/mist.h"
#include "engine/log.h"
#include "engine/scene.h"
#include "graphics/lighting_internal.h"
#include "graphics/postfx_internal.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const FieldInfo fields[] = {
    REFLECT_FIELD(CMistVolume, size, FIELD_VEC3, .min = 0.01f, .max = 10000, .step = 0.1f, .tooltip = "The box, metres"),
    REFLECT_FIELD(CMistVolume, density, FIELD_F32, .min = -2, .max = 2, .step = 0.005f, .tooltip = "Added to the mist's: 0.1 hides what is 20 metres off. Below 0 takes mist away"),
    REFLECT_FIELD(CMistVolume, color, FIELD_COLOR),
    REFLECT_FIELD(CMistVolume, blend, FIELD_F32, .min = 0, .max = 1000, .step = 0.05f, .tooltip = "Metres over which it begins, inside the box's sides"),
};
static const CMistVolume defaults = { .size = { 8, 3, 8 }, .density = 0.3f, .color = { 255, 255, 255, 255 }, .blend = 0.8f };
const TypeInfo CMistVolumeType = REFLECT_NAMED_TYPE(CMistVolume, "MistVolume", fields, &defaults,
                                                    .tooltip = "A box of volumetric fog, or without it. Needs a PostFx with Mist on");

// mistA: density, how strongly it is lit, forwards or even (-1..1), how far (metres).  mistB: the ground's height, metres to thin out
// (0: never), patches 0..1, how far they drifted.  mistC: its colour, boxes in use.  mistD: 1 / full size, half size in pixels.
// mistRow: three a box, from the world to the box; mistHalf: half its size, blend; mistTint: colour, density
// seeRight, seeUp: the camera's, times how much of them half a picture holds; seeAhead: its direction, 1 in w for perspective
#define MIST_MAIN \
    "float hash(" V3 " p) { p = p - floor(p / 256.0) * 256.0; p = FRAC(p * 0.1031); p += dot(p, p.yzx + 33.33); return FRAC((p.x + p.y) * p.z); }\n" \
    "float lumps(" V3 " p) {\n" \
    "    " V3 " i = floor(p), f = p - i; f = f * f * (3.0 - 2.0 * f); " V4 " a = " V4 "(0.0, 0.0, 0.0, 0.0), b = a;\n" \
    "    a.x = hash(i); a.y = hash(i + " V3 "(1.0, 0.0, 0.0)); a.z = hash(i + " V3 "(0.0, 1.0, 0.0)); a.w = hash(i + " V3 "(1.0, 1.0, 0.0));\n" \
    "    i.z += 1.0; b.x = hash(i); b.y = hash(i + " V3 "(1.0, 0.0, 0.0)); b.z = hash(i + " V3 "(0.0, 1.0, 0.0)); b.w = hash(i + " V3 "(1.0, 1.0, 0.0));\n" \
    "    a += (b - a) * f.z; a.xy += (a.zw - a.xy) * f.y; return a.x + (a.y - a.x) * f.x;\n" \
    "}\n" \
    /* how dense the air is at P, and its colour */ \
    "float thick(" V3 " P, out " V3 " tint) {\n" \
    "    float h = max(P.y - mistB.x, 0.0), all = mistA.x * (mistB.y > 0.0 ? exp(-h / mistB.y) : 1.0); tint = mistC.rgb * all;\n" \
    "    " V4 " p = " V4 "(P, 1.0); int boxes = int(mistC.w + 0.5); float less = 0.0;\n" \
    "    for (int i = 0; i < 8; i++) {\n" \
    "        if (i >= boxes) break;\n" \
    "        " V3 " in_ = mistHalf[i].xyz - abs(" V3 "(dot(mistRow[i * 3], p), dot(mistRow[i * 3 + 1], p), dot(mistRow[i * 3 + 2], p)));\n" \
    "        float edge = min(in_.x, min(in_.y, in_.z)); if (edge <= 0.0) continue;\n" \
    "        float w = mistTint[i].w * clamp(edge / max(mistHalf[i].w, 0.001), 0.0, 1.0);\n" \
    "        if (w > 0.0) { all += w; tint += mistTint[i].rgb * w; } else less -= w;\n" \
    "    }\n" \
    "    if (all <= less) { tint = " V3 "(0.0, 0.0, 0.0); return 0.0; }\n" \
    "    tint /= max(all, 1e-6); all -= less;\n" \
    "    if (mistB.z > 0.0) {\n" \
    "        " V3 " q = P * 0.22 + " V3 "(mistB.w * 0.22, 0.0, mistB.w * 0.07); float n = lumps(q) * 0.65 + lumps(q * 2.7 + 11.0) * 0.35;\n" \
    "        all *= 1.0 + (clamp((n - 0.36) * 4.0, 0.0, 2.2) - 1.0) * mistB.z;\n" \
    "    }\n" \
    "    return max(all, 0.0);\n" \
    "}\n" \
    /* how much light goes on in a direction that far off its own (Henyey-Greenstein; 1 whatever the angle when even) */ \
    "float onwards(float c) { float g = mistA.z; return min((1.0 - g * g) / pow(max(1.0 + g * g - 2.0 * g * c, 1e-3), 1.5), 12.0); }\n" \
    /* the lamps' light on the air at P, seen along dir (eb_lamps, lighting.c, without a surface) */ \
    V3 " lamps(" V3 " P, " V3 " dir) {\n" \
    "    " V3 " c = " V3 "(0.0, 0.0, 0.0); if (ebCount.x < 0.5) return c;\n" \
    "    " V4 " cell = eb_lamp(eb_lamp_cell(P)), four = " V4 "(0.0, 0.0, 0.0, 0.0); int list = int(cell.y + 0.5) * 768 + int(cell.x + 0.5), many = int(cell.z + 0.5);\n" \
    "    for (int n = 0; n < many; n++) {\n" \
    "        int k = n % 4; if (k == 0) four = eb_lamp(list + n / 4);\n" \
    "        int i = 8192 + int((k == 0 ? four.x : k == 1 ? four.y : k == 2 ? four.z : four.w) + 0.5) * 6;\n" \
    "        " V4 " a = eb_lamp(i), b = eb_lamp(i + 1); " V3 " toP = (P - ebLampBase.xyz) - a.xyz - b.xyz; float d = length(toP), type = b.w; if (d >= a.w) continue;\n" \
    "        " V3 " L = -toP / max(d, 1e-4); float x = d / a.w, w = clamp(1.0 - x * x * x * x, 0.0, 1.0), f = w * w / (d * d + 1.0) * onwards(dot(dir, L));\n" \
    "        if (type > 1.5) {\n" \
    "            " V4 " at = eb_lamp(i + 3); float side = dot(-L, at.xyz);\n" \
    "            if (type > 2.5) f *= clamp(side * 2.0, 0.0, 1.0); else f *= smoothstep(at.w, max(eb_lamp(i + 4).w, at.w + 1e-3), side);\n" \
    "        }\n" \
    "        if (f <= 0.0) continue;\n" \
    "        " V4 " colour = eb_lamp(i + 2); if (type < 2.5 && colour.w > -0.5) f *= eb_local_shadow_soft(colour.w, eb_lamp(i + 5).w, type, toP, P, " V3 "(0.0, 0.0, 0.0), 0);\n" \
    "        c += colour.rgb * f;\n" \
    "    }\n" \
    "    return c;\n" \
    "}\n" \
    V4 " mist(" V2 " uv) {\n" \
    "    " V2 " s = (floor(uv / mistD.xy) + 0.5) * mistD.xy, n = s * 2.0 - 1.0; float d = DISTANCE(s);\n" \
    "    if (d < 0.0) return " V4 "(0.0, 0.0, 0.0, 1.0);\n"          /* first-person arms */ \
    "    " V3 " side = seeRight.xyz * n.x + seeUp.xyz * n.y, from = ebView.xyz, dir = seeAhead.xyz;\n" \
    "    if (seeAhead.w > 0.5) dir += side; else from += side;\n" \
    "    float slant = length(dir), way = min(d, 1e5) * slant, start = 0.0, grow = 0.75; dir /= slant;\n" \
    "    if (mistA.x > 0.0) way = min(way, mistA.w); else {\n"      /* only boxes: from where the first begins to where the last ends */ \
    "        float t0 = 1e9, t1 = 0.0; " V4 " o = " V4 "(from, 1.0);\n" \
    "        for (int i = 0; i < 8; i++) {\n" \
    "            if (i >= int(mistC.w + 0.5)) break;\n" \
    "            if (mistTint[i].w <= 0.0) continue;\n" \
    "            " V3 " l = " V3 "(dot(mistRow[i * 3], o), dot(mistRow[i * 3 + 1], o), dot(mistRow[i * 3 + 2], o)), r = " V3 "(dot(mistRow[i * 3].xyz, dir), dot(mistRow[i * 3 + 1].xyz, dir), dot(mistRow[i * 3 + 2].xyz, dir));\n" \
    "            r = " V3 "(abs(r.x) < 1e-5 ? 1e-5 : r.x, abs(r.y) < 1e-5 ? 1e-5 : r.y, abs(r.z) < 1e-5 ? 1e-5 : r.z); " V3 " p = (-mistHalf[i].xyz - l) / r, q = (mistHalf[i].xyz - l) / r, a = min(p, q), b = max(p, q);\n" \
    "            float in_ = max(max(a.x, max(a.y, a.z)), 0.0), out_ = min(b.x, min(b.y, b.z)); if (out_ > in_) { t0 = min(t0, in_); t1 = max(t1, out_); }\n" \
    "        }\n" \
    "        t1 = min(t1, way); if (t1 <= t0) return " V4 "(0.0, 0.0, 0.0, 1.0); start = t0; way = t1 - t0; if (t0 > 0.0) grow = 0.0;\n" \
    "    }\n" \
    "    " V2 " cell = floor(uv * mistD.zw); cell -= floor(cell / 4.0) * 4.0; float turn = FRAC((cell.x + cell.y * 4.0) * 0.61803399);\n" \
    "    " V3 " toSun = -normalize(ebSunDir.xyz), sun = ebSunColor.rgb * onwards(dot(dir, toSun)), high = " V3 "(0.0, 1.0, 0.0), open_ = ebAmbient.rgb;\n" \
    "    if (ebEnv.x > 0.0) open_ = (eb_env_read(0.0, high, 6) + eb_env_read(0.0, -high, 6)) * (0.5 * ebEnv.x);\n" \
    "    " V3 " sum = " V3 "(0.0, 0.0, 0.0); float through = 1.0;\n" \
    "    for (int i = 0; i < 32; i++) {\n"          /* steps that grow: more of them near the eye */ \
    "        float u = (float(i) + turn) / 32.0, t = start + way * u * (1.0 - grow + grow * u), dt = way * (1.0 - grow + 2.0 * grow * u) / 32.0; " V3 " P = from + dir * t, tint;\n" \
    "        float a = thick(P, tint); if (a < 1e-5) continue;\n" \
    "        " V3 " around = open_; if (ebEnv.w > 0.5) { " V3 " baked; float w = eb_grid(high, P, baked, high); around = around * (1.0 - w) + baked; }\n" \
    "        " V3 " light = around + lamps(P, dir); if (dot(sun, sun) > 1e-7) light += sun * eb_cloud_shade(P) * eb_shadow_soft(P, " V3 "(0.0, 0.0, 0.0), 0);\n" \
    "        float keep = exp(-a * dt); sum += light * tint * (mistA.y * through * (1.0 - keep)); through *= keep;\n" \
    "        if (through < 0.005) break;\n" \
    "    }\n" \
    "    return " V4 "(sum, through);\n" \
    "}\n"

#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.uv = i.vertexTexCoord; o.pos = mul(mvp, float4(i.vertexPosition, 1.0)); return o; }\n";
static const char *HEAD =
    "cbuffer fs_params : register(b0) { float4 mistA; float4 mistB; float4 mistC; float4 mistD; float4 mistRow[24]; float4 mistHalf[8]; float4 mistTint[8]; float4 seeRight; float4 seeUp; float4 seeAhead; };\n"
    "Texture2D dataDistance : register(t0); SamplerState dataDistance_smp : register(s0);\n"
    "#define DISTANCE(s) dataDistance.SampleLevel(dataDistance_smp, s, 0).r\n"
    "#define FRAC frac\n";
static const char *BODY = MIST_MAIN
    "struct ps_in { float2 uv : TEXCOORD0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return mist(i.uv); }\n";
#else
static const char *VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; uniform mat4 mvp; out vec2 fragTexCoord;\n"
    "void main() { fragTexCoord = vertexTexCoord; gl_Position = mvp * vec4(vertexPosition, 1.0); }\n";
static const char *HEAD =
    "#version 330\n"
    "in vec2 fragTexCoord; out vec4 finalColor; uniform sampler2D dataDistance;\n"
    "uniform vec4 mistA; uniform vec4 mistB; uniform vec4 mistC; uniform vec4 mistD; uniform vec4 mistRow[24]; uniform vec4 mistHalf[8]; uniform vec4 mistTint[8]; uniform vec4 seeRight; uniform vec4 seeUp; uniform vec4 seeAhead;\n"
    "#define DISTANCE(s) textureLod(dataDistance, s, 0.0).r\n"
    "#define FRAC fract\n";
static const char *BODY = MIST_MAIN "void main() { finalColor = mist(fragTexCoord); }\n";
#endif

const char *mist_vs_source(void) { return VS; }
char *mist_fs_source(void) {
    size_t n = strlen(HEAD) + strlen(LIGHTING_FS) + strlen(BODY) + 1;
    char *fs = malloc(n);
    if (fs) snprintf(fs, n, "%s%s%s", HEAD, LIGHTING_FS, BODY);
    return fs;
}

static struct {
    RenderShader shader;
    bool failed;
    LightingLocs light;
    int a, b, c, d, row, half, tint, right, up, ahead, distance;
    uint8_t off;
} G;

static bool ready(void) {
    if (G.shader.id || G.failed) return !G.failed;
    char *fs = mist_fs_source();
    if (fs) G.shader = Render_LoadShader(VS, fs);
    free(fs);
    if (!G.shader.id) { G.failed = true; Log_Error("PostFx: no mist, the shader did not build"); return false; }
    Lighting_Locate(G.shader, &G.light);
    int *loc[] = { &G.a, &G.b, &G.c, &G.d, &G.row, &G.half, &G.tint, &G.right, &G.up, &G.ahead, &G.distance };
    static const char *const names[] = { "mistA", "mistB", "mistC", "mistD", "mistRow", "mistHalf", "mistTint", "seeRight", "seeUp", "seeAhead", "dataDistance" };
    for (int i = 0; i < 11; i++) *loc[i] = Render_ShaderLocation(G.shader, names[i]);
    G.off = Render_Blend((RenderBlend){ 0 });
    return true;
}

typedef struct { float row[MIST_VOLUMES][12], half[MIST_VOLUMES][4], tint[MIST_VOLUMES][4]; int n; } Boxes;

// The nearest boxes to the eye
static void gather(const World *world, Vector3 eye, float reach, Boxes *out) {
    out->n = 0;
    ComponentId ids[] = { World_FindComponent(world, CMistVolumeType.name), World_FindComponent(world, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return;
    float dist[MIST_VOLUMES];
    for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q);) {
        const CMistVolume *v = q.data[0];
        if (v->density == 0) continue;
        Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
        Vector3 at = { m.m12, m.m13, m.m14 }, axis[3] = { { m.m0, m.m1, m.m2 }, { m.m4, m.m5, m.m6 }, { m.m8, m.m9, m.m10 } };
        float size[3] = { v->size.x, v->size.y, v->size.z }, row[12], half[4], far = 0;
        for (int i = 0; i < 3; i++) {
            half[i] = fabsf(size[i]) * Vector3Length(axis[i]) * 0.5f;
            axis[i] = Vector3Normalize(axis[i]);
            memcpy(row + i * 4, (float[4]){ axis[i].x, axis[i].y, axis[i].z, -Vector3DotProduct(axis[i], at) }, 16);
            float d = fmaxf(fabsf(Vector3DotProduct(Vector3Subtract(eye, at), axis[i])) - half[i], 0);
            far += d * d;
        }
        half[3] = v->blend;
        if (far > reach * reach) continue;
        int k = out->n;
        while (k > 0 && dist[k - 1] > far) k--;
        if (k == MIST_VOLUMES) continue;
        for (int i = out->n < MIST_VOLUMES ? out->n : MIST_VOLUMES - 1; i > k; i--) {
            dist[i] = dist[i - 1];
            memcpy(out->row[i], out->row[i - 1], sizeof row);
            memcpy(out->half[i], out->half[i - 1], sizeof half);
            memcpy(out->tint[i], out->tint[i - 1], 16);
        }
        dist[k] = far;
        memcpy(out->row[k], row, sizeof row);
        memcpy(out->half[k], half, sizeof half);
        memcpy(out->tint[k], (float[4]){ v->color.r / 255.0f, v->color.g / 255.0f, v->color.b / 255.0f, v->density }, 16);
        if (out->n < MIST_VOLUMES) out->n++;
    }
}

bool mist_draw(const DepthFrame *f, const CPostFx *fx, RenderImage target, int w, int h, RenderImage distance, Matrix view, const World *world) {
    Matrix back = MatrixInvert(view);
    Vector3 eye = { back.m12, back.m13, back.m14 };
    float reach = fmaxf(fx->mist_distance, 1);
    static Boxes boxes;
    gather(world, eye, fx->mist_density > 0 ? reach : 1e9f, &boxes);     // (boxes alone are drawn however far they are)
    if ((fx->mist_density <= 0 && !boxes.n) || !ready()) return false;
    const Matrix *p = &f->projection;
    float sx = 1.0f / p->m0, sy = 1.0f / p->m5;
    Render_SetTarget(target);
    Lighting_Apply(G.shader, &G.light, eye);
    Render_SetUniform(G.shader, G.a, (float[4]){ fmaxf(fx->mist_density, 0), fmaxf(fx->mist_light, 0), Clamp(fx->mist_glow, -0.9f, 0.9f), reach }, 16);
    Render_SetUniform(G.shader, G.b, (float[4]){ fx->mist_ground, fmaxf(fx->mist_height, 0), Clamp(fx->mist_patches, 0, 1), (float)fmod(GetTime() * fx->mist_drift, 4096.0) }, 16);
    Render_SetUniform(G.shader, G.c, (float[4]){ fx->mist_color.r / 255.0f, fx->mist_color.g / 255.0f, fx->mist_color.b / 255.0f, (float)boxes.n }, 16);
    Render_SetUniform(G.shader, G.d, (float[4]){ 1.0f / (float)f->w, 1.0f / (float)f->h, (float)w, (float)h }, 16);
    if (boxes.n) {
        Render_SetUniform(G.shader, G.row, boxes.row, (int)sizeof boxes.row);
        Render_SetUniform(G.shader, G.half, boxes.half, (int)sizeof boxes.half);
        Render_SetUniform(G.shader, G.tint, boxes.tint, (int)sizeof boxes.tint);
    }
    Render_SetUniform(G.shader, G.right, (float[4]){ view.m0 * sx, view.m4 * sx, view.m8 * sx, 0 }, 16);
    Render_SetUniform(G.shader, G.up, (float[4]){ view.m1 * sy, view.m5 * sy, view.m9 * sy, 0 }, 16);
    Render_SetUniform(G.shader, G.ahead, (float[4]){ -view.m2, -view.m6, -view.m10, p->m11 != 0 ? 1.0f : 0.0f }, 16);
    Render_SetUniformImage(G.shader, G.distance, distance);
    postfx_quad(G.shader, distance, G.off);
    return true;
}

void mist_unload(void) {
    if (G.shader.id) Render_FreeShader(G.shader);
    G.shader = (RenderShader){ 0 };
    G.failed = false;
}
