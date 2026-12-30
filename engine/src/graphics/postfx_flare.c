// Lens flares (PostFx.flares): the sun and lamps with a Flare. For each: how much of it shows past what stands before it (one pixel
// of a small image), then quads that read that pixel, added up in an image of half the size that the composite lays on the picture.
#include "postfx_internal.h"
#include "engine/lighting.h"
#include "engine/log.h"
#include "engine/scene.h"
#include <raymath.h>
#include <math.h>

#define MOST 8

// what: kind, the source's pixel (u), seconds, points of the star.  spot (kind 0): its place, the size looked at in uv.  tint: colour;
// w, kind 0: how far it is (0: the sky)
#define FLARE_BODY \
    "float4 frag(float2 uv) {\n" \
    "    if (what.x < 0.5) {\n" \
    "        float seen = 0.0;\n" \
    "        for (float i = 0.0; i < 24.0; i += 1.0) {\n" \
    "            float a = i * 2.39996323; float2 q = spot.xy + float2(cos(a), sin(a)) * sqrt((i + 0.5) / 24.0) * spot.zw;\n" \
    "            if (q.x < 0.0 || q.y < 0.0 || q.x > 1.0 || q.y > 1.0) continue;\n" \
    "            float d = D(q); if (tint.w > 0.0 ? d > tint.w : d > 5000.0) seen += 1.0;\n" \
    "        }\n" \
    "        seen = seen / 24.0; return float4(seen, seen, seen, 1.0);\n" \
    "    }\n" \
    "    float seen = S1(float2(what.y, 0.5)).r; if (seen <= 0.0) discard;\n" \
    "    float2 p = uv * 2.0 - 1.0; float r = length(p); float3 c = tint.rgb * seen;\n" \
    "    if (what.x < 1.5) {\n"                      /* the glow, and a star */ \
    "        float edge = saturate(1.0 - r), a = atan2(p.y, p.x + 1e-6), ray = pow(abs(cos(a * what.w * 0.5 + 0.35)), 90.0) + 0.5 * pow(abs(cos(a * what.w * 0.5 + 1.1)), 260.0);\n" \
    "        return float4(c * (edge * edge * edge * 0.35 + 0.012 / (r * r + 0.012) * edge + ray * edge * edge * edge * 0.5), 0.0);\n" \
    "    }\n" \
    "    if (what.x < 2.5) {\n"                      /* a ghost: a dim disc, brighter at its rim, whose colours part a little */ \
    "        float3 q = float3(r * 1.06, r, r * 0.94);\n" \
    "        return float4(c * (1.0 - smoothstep(0.86, 0.94, q)) * (0.35 + 0.65 * q * q * q), 0.0);\n" \
    "    }\n" \
    "    if (what.x < 3.5) {\n"                      /* a ring in the colours of the rainbow */ \
    "        float3 q = (float3(r, r, r) - float3(0.90, 0.84, 0.78)) * 16.0; return float4(c * exp(-q * q), 0.0);\n" \
    "    }\n" \
    "    float x = saturate(1.0 - abs(p.x)), y = saturate(1.0 - abs(p.y));\n"         /* a streak across */ \
    "    return float4(c * x * x * x * pow(y, 6.0), 0.0);\n" \
    "}\n"

#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.uv = i.vertexTexCoord; o.pos = mul(mvp, float4(i.vertexPosition, 1.0)); return o; }\n";
static const char *FS =
    "cbuffer fs_params : register(b0) { float4 what; float4 spot; float4 tint; };\n"
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "Texture2D dataDepth : register(t1); SamplerState dataDepth_smp : register(s1);\n"
    "float4 S1(float2 uv) { return texture0.SampleLevel(texture0_smp, uv, 0); }\n"
    "float D(float2 uv) { return dataDepth.SampleLevel(dataDepth_smp, uv, 0).r; }\n"
    FLARE_BODY
    "struct ps_in { float2 uv : TEXCOORD0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return frag(i.uv); }\n";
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
    "uniform sampler2D texture0; uniform sampler2D dataDepth;\n"
    "uniform vec4 what; uniform vec4 spot; uniform vec4 tint;\n"
    "#define float2 vec2\n#define float3 vec3\n#define float4 vec4\n#define saturate(x) clamp(x, 0.0, 1.0)\n#define atan2 atan\n"
    "vec4 S1(vec2 uv) { return textureLod(texture0, uv, 0.0); }\n"
    "float D(vec2 uv) { return textureLod(dataDepth, uv, 0.0).r; }\n"
    FLARE_BODY
    "void main() { finalColor = frag(fragTexCoord); }\n";
#endif

static struct {
    RenderShader shader;
    bool failed;
    int what, spot, tint, depth;
    uint8_t off, add;
    RenderImage seen, light;
    int w, h;
} F;

static bool ready(int w, int h) {
    if (F.failed) return false;
    if (!F.shader.id) {
        F.shader = Render_LoadShader(VS, FS);
        if (!F.shader.id) { F.failed = true; Log_Error("PostFx: no lens flares: the shader did not build"); return false; }
        F.what = Render_ShaderLocation(F.shader, "what");
        F.spot = Render_ShaderLocation(F.shader, "spot");
        F.tint = Render_ShaderLocation(F.shader, "tint");
        F.depth = Render_ShaderLocation(F.shader, "dataDepth");
        F.off = Render_Blend((RenderBlend){ 0 });
        F.add = Render_Blend((RenderBlend){ true, RENDER_ONE, RENDER_ONE, RENDER_ADD, RENDER_ONE, RENDER_ONE, RENDER_ADD });
    }
    if (F.w != w || F.h != h) { Render_FreeImage(F.light); F.light = (RenderImage){ 0 }; F.w = w; F.h = h; }
    if (!F.seen.id) F.seen = Render_MakeTarget(MOST, 1, RENDER_FORMAT_RGBA8);
    if (!F.light.id) {
        F.light = Render_MakeTarget(w, h, RENDER_FORMAT_RGBA16F);
        RenderSampling s = Render_GetSampling(F.light);
        s.min = s.mag = RENDER_FILTER_LINEAR;
        if (F.light.id) Render_SetSampling(F.light, s);
    }
    return F.seen.id && F.light.id;
}

typedef struct { Vector2 at; float distance, size; Vector3 color; float near; } Source;     // size: of the glow, in picture heights

static int sources(const DepthFrame *f, const CPostFx *fx, Matrix view, const World *world, Source *out) {
    int n = 0;
    Vector3 dir = { 0 };
    const CLight *sun = NULL;
    float far_[MOST] = { 0 };
    if (Lighting_Sun(&dir, &sun, NULL) && sun->intensity > 0) {
        Vector3 to = Vector3Negate(Vector3Normalize(dir));
        Vector3 v = { view.m0 * to.x + view.m4 * to.y + view.m8 * to.z, view.m1 * to.x + view.m5 * to.y + view.m9 * to.z, view.m2 * to.x + view.m6 * to.y + view.m10 * to.z };
        if (v.z < -0.05f) {
            far_[n] = 0;
            out[n++] = (Source){ .at = { f->projection.m0 * v.x / -v.z * 0.5f + 0.5f, f->projection.m5 * v.y / -v.z * 0.5f + 0.5f }, .distance = 0, .size = 0.55f, .near = 0.012f,
                                 .color = Vector3Scale((Vector3){ sun->color.r, sun->color.g, sun->color.b }, fminf(sun->intensity, 3) / 255.0f) };
        }
    }
    ComponentId ids[] = { World_FindComponent(world, CLightType.name), World_FindComponent(world, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return n;
    int first = n;
    for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q);) {
        const CLight *l = q.data[0];
        if (l->type == LIGHT_DIRECTIONAL || l->flare <= 0 || l->intensity <= 0) continue;
        const Matrix *m = &((const CWorldTransform *)q.data[1])->matrix;
        Vector3 p = { m->m12, m->m13, m->m14 }, v = Vector3Transform(p, view);
        float d = -v.z;
        if (d < 0.1f || d > l->range * 20) continue;
        Vector2 at = { f->projection.m0 * v.x / d * 0.5f + 0.5f, f->projection.m5 * v.y / d * 0.5f + 0.5f };
        if (at.x < 0 || at.y < 0 || at.x > 1 || at.y > 1) continue;
        float strong = l->flare * (1 - d / (l->range * 20));
        if (l->type != LIGHT_POINT) {                                    // seen from before it only
            Vector3 ahead = Vector3Normalize((Vector3){ -m->m8, -m->m9, -m->m10 }), here = Vector3Normalize(v);
            Vector3 a = { view.m0 * ahead.x + view.m4 * ahead.y + view.m8 * ahead.z, view.m1 * ahead.x + view.m5 * ahead.y + view.m9 * ahead.z, view.m2 * ahead.x + view.m6 * ahead.y + view.m10 * ahead.z };
            strong *= Clamp(-Vector3DotProduct(a, here) * 1.5f, 0, 1);
        }
        if (strong <= 0) continue;
        int k = n < MOST ? n : MOST - 1;                                  // the nearest ones, when there are too many
        if (n == MOST) { if (d >= far_[k]) continue; }
        else n++;
        while (k > first && far_[k - 1] > d) { out[k] = out[k - 1]; far_[k] = far_[k - 1]; k--; }
        far_[k] = d;
        out[k] = (Source){ .at = at, .distance = d, .size = Clamp(2.2f / d, 0.05f, 0.4f) * sqrtf(fminf(l->flare, 4)), .near = Clamp(0.06f / d, 0.0015f, 0.02f),
                           .color = Vector3Scale((Vector3){ l->color.r, l->color.g, l->color.b }, strong / 255.0f) };
    }
    (void)fx;
    return n;
}

static void quad(int kind, int i, Vector2 at, float w, float h, Vector3 c, float strength) {
    Render_SetUniform(F.shader, F.what, (float[4]){ (float)kind, ((float)i + 0.5f) / MOST, 0, 7 }, 16);
    Render_SetUniform(F.shader, F.tint, (float[4]){ c.x * strength, c.y * strength, c.z * strength, 0 }, 16);
    postfx_quad_in(F.shader, F.seen, F.add, (Rectangle){ (at.x - w) * (float)F.w, (at.y - h) * (float)F.h, 2 * w * (float)F.w, 2 * h * (float)F.h });
}

RenderImage postfx_flares(const DepthFrame *f, const CPostFx *fx, RenderImage distance, Matrix view, const World *world) {
    RenderImage none = { 0 };
    if (f->projection.m11 == 0 || fx->flares_intensity <= 0) return none;
    Source s[MOST];
    int n = sources(f, fx, view, world, s);
    if (!n || !ready(f->w / 2, f->h / 2)) return none;
    float wide = (float)f->h / (float)f->w;                              // a picture height, in widths
    Render_SetUniformImage(F.shader, F.depth, distance);
    Render_SetTarget(F.seen);
    Render_Clear(BLACK);
    for (int i = 0; i < n; i++) {
        Render_SetUniform(F.shader, F.what, (float[4]){ 0 }, 16);
        Render_SetUniform(F.shader, F.spot, (float[4]){ s[i].at.x, s[i].at.y, s[i].near * wide, s[i].near }, 16);
        Render_SetUniform(F.shader, F.tint, (float[4]){ 0, 0, 0, s[i].distance > 0 ? fmaxf(s[i].distance - 0.35f, 0.01f) : 0 }, 16);     // (past the lamp's own model)
        postfx_quad_in(F.shader, Render_WhiteImage(), F.off, (Rectangle){ (float)i, 0, 1, 1 });
    }
    Render_SetTarget(F.light);
    Render_Clear(BLANK);
    static const struct { float along, size, r, g, b; } ghosts[] = {
        { 0.45f, 0.030f, 0.9f, 0.6f, 0.3f }, { 0.75f, 0.055f, 0.3f, 0.7f, 0.5f }, { 1.25f, 0.025f, 0.5f, 0.5f, 1.0f },
        { 1.5f, 0.085f, 0.35f, 0.5f, 0.7f }, { 1.85f, 0.045f, 0.9f, 0.5f, 0.6f }, { 2.3f, 0.14f, 0.3f, 0.45f, 0.4f } };
    for (int i = 0; i < n; i++) {
        float strong = fx->flares_intensity;
        quad(1, i, s[i].at, s[i].size * wide, s[i].size, s[i].color, strong);
        if (fx->flares_streak > 0) quad(4, i, s[i].at, s[i].size * 1.6f, s[i].size * 0.03f, (Vector3){ s[i].color.x * 0.6f, s[i].color.y * 0.8f, s[i].color.z * 1.2f }, strong * fx->flares_streak);
        if (fx->flares_ghosts <= 0) continue;
        float scale = s[i].distance > 0 ? Clamp(s[i].size * 2, 0.3f, 1) : 1, dim = strong * fx->flares_ghosts * 0.12f * scale;
        Vector2 mid = { 0.5f - s[i].at.x, 0.5f - s[i].at.y };
        for (size_t k = 0; k < sizeof ghosts / sizeof *ghosts; k++)
            quad(2, i, (Vector2){ s[i].at.x + mid.x * ghosts[k].along, s[i].at.y + mid.y * ghosts[k].along }, ghosts[k].size * scale * wide, ghosts[k].size * scale,
                 (Vector3){ s[i].color.x * ghosts[k].r, s[i].color.y * ghosts[k].g, s[i].color.z * ghosts[k].b }, dim);
        quad(3, i, (Vector2){ s[i].at.x + mid.x * 2, s[i].at.y + mid.y * 2 }, 0.42f * scale * wide, 0.42f * scale, s[i].color, dim * 0.35f);
    }
    Render_Flush();
    return F.light;
}

void postfx_flares_free_images(void) {
    Render_FreeImage(F.light);
    Render_FreeImage(F.seen);
    F.light = F.seen = (RenderImage){ 0 };
    F.w = F.h = 0;
}
void postfx_flares_unload(void) {
    postfx_flares_free_images();
    if (F.shader.id) Render_FreeShader(F.shader);
    F.shader = (RenderShader){ 0 };
    F.failed = false;
}
