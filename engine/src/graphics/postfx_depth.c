// The post-processing passes that read depth (postfx_internal.h): distance in metres from the
// depth buffer, ambient occlusion (half size, blurred, multiplied onto the solid things before
// anything see-through is drawn), and depth of field (gathered at half size). One shader,
// `mode` choosing the pass, written once in HLSL's words like postfx.c's.
#include "postfx_internal.h"
#include "engine/log.h"
#include "engine/terrain.h"
#include <raymath.h>
#include <math.h>

enum { M_DISTANCE, M_MASK, M_OCCLUSION, M_SMOOTH, M_DARKEN, M_COC, M_GATHER, M_FOCUS };

//   texel: one pixel of the full-size image in uv, mode, seconds;  halfp: one half-size pixel in uv, the half size
//   lens: 1/m0, 1/m5, 1 for a perspective camera, pixels a metre covers at 1 m;  dA, dB: the pass's settings
#define DEPTH_BODY \
    "float2 snap(float2 uv) { return (floor(uv / texel.xy) + 0.5) * texel.xy; }\n" \
    "float3 place(float2 uv, float d) { return float3((uv * 2.0 - 1.0) * lens.xy * (lens.z > 0.5 ? d : 1.0), d); }\n" \
    "float3 point_at(float2 uv) { uv = snap(uv); return place(uv, D(uv)); }\n" \
    "float occlusion(float2 uv) {\n" \
    "    uv = snap(uv);\n" \
    "    float d = D(uv);\n" \
    "    if (d < 0.0 || d > 5000.0) return 1.0;\n" \
    "    float3 P = place(uv, d);\n" \
    "    float2 px = float2(texel.x, 0.0), py = float2(0.0, texel.y);\n" \
    "    float3 r = point_at(uv + px) - P, l = P - point_at(uv - px), u = point_at(uv + py) - P, b = P - point_at(uv - py);\n" \
    "    float3 N = cross(abs(r.z) < abs(l.z) ? r : l, abs(u.z) < abs(b.z) ? u : b);\n" \
    "    N = N / max(length(N), 1e-12);\n" \
    "    if (dot(N, lens.z > 0.5 ? P : float3(0.0, 0.0, 1.0)) > 0.0) N = -N;\n"      /* towards the eye */ \
    "    float radius = dA.x, reach = min(radius * lens.w / (lens.z > 0.5 ? d : 1.0), halfp.w * 0.25);\n" \
    "    if (reach < 1.0) return 1.0;\n" \
    "    float2 cell = floor(frac(uv * halfp.zw * 0.25) * 4.0);\n" \
    "    float turn = frac((cell.x + cell.y * 4.0) * 0.61803399);\n" \
    "    float sum = 0.0, r2 = radius * radius, slack = 0.01 * radius + 0.0015 * d;\n" \
    "    for (float i = 0.0; i < 14.0; i += 1.0) {\n" \
    "        float s = (i + 0.3 + 0.7 * turn) / 14.0, a = 6.2831853 * (turn + s * 5.0);\n" \
    "        float2 q = uv + float2(cos(a), sin(a)) * s * reach * halfp.xy;\n" \
    "        if (q.x < 0.0 || q.y < 0.0 || q.x > 1.0 || q.y > 1.0) continue;\n" \
    "        float3 v = point_at(q);\n" \
    "        if (v.z < 0.0) continue;\n" \
    "        v = v - P;\n" \
    "        float vv = dot(v, v), f = max(1.0 - vv / r2, 0.0);\n" \
    "        sum += f * f * max(dot(v, N) - slack, 0.0) / sqrt(vv + 1e-6);\n" \
    "    }\n" \
    "    return saturate(1.0 - sum * dA.y * 6.0 / 14.0);\n" \
    "}\n" \
    "float4 smoothed(float2 uv) {\n" \
    "    float d = D(snap(uv)), sum = 0.0, all = 0.0;\n" \
    "    for (float i = -2.0; i < 2.5; i += 1.0) {\n" \
    "        float2 q = uv + dA.zw * i;\n" \
    "        float w = (abs(i) > 1.5 ? 0.5 : 1.0) * saturate(1.0 - abs(D(snap(q)) - d) / (0.04 * abs(d) + 0.001)) + 1e-5;\n" \
    "        sum += S0(q).r * w; all += w;\n" \
    "    }\n" \
    "    float a = sum / all;\n" \
    "    return float4(a, a, a, 1.0);\n" \
    "}\n" \
    "float4 darken(float2 uv) {\n"                    /* the four half-size pixels around, those at this distance */ \
    "    float d = D(uv);\n" \
    "    if (d < 0.0 || d > 5000.0) return float4(1.0, 1.0, 1.0, 1.0);\n" \
    "    float2 at = uv / halfp.xy - 0.5, base = floor(at), f = at - base;\n" \
    "    float sum = 0.0, all = 0.0;\n" \
    "    for (float i = 0.0; i < 4.0; i += 1.0) {\n" \
    "        float2 o = float2(frac(i * 0.5) * 2.0, floor(i * 0.5));\n" \
    "        float2 q = (base + o + 0.5) * halfp.xy;\n" \
    "        float w = (o.x > 0.5 ? f.x : 1.0 - f.x) * (o.y > 0.5 ? f.y : 1.0 - f.y) + 0.01;\n" \
    "        w = w * (saturate(1.0 - abs(D(snap(q)) - d) / (0.04 * d + 0.001)) + 1e-4);\n" \
    "        sum += S0(q).r * w; all += w;\n" \
    "    }\n" \
    "    float a = lerp(1.0, sum / all, exp(-dB.x * max(d - dB.y, 0.0)));\n"      /* fog lies over it */ \
    "    return float4(a, a, a, 1.0);\n" \
    "}\n" \
    /* dA: focus, half the sharp range, falloff, the widest blur in half-size pixels. Minus: nearer than the focus */ \
    "float coc(float d) {\n" \
    "    if (d < 0.0) return 0.0;\n" \
    "    float o = d - dA.x;\n" \
    "    return sign(o) * saturate((abs(o) - dA.y) / dA.z) * dA.w;\n" \
    "}\n" \
    "float4 gather(float2 uv) {\n" \
    "    float4 mid = S0(uv);\n" \
    "    float3 sum = mid.rgb; float all = 1.0, near = 0.0;\n" \
    "    for (float i = 0.0; i < 56.0; i += 1.0) {\n" \
    "        float r = sqrt((i + 0.5) / 56.0) * dA.w, a = i * 2.39996323;\n" \
    "        float4 s = S0(saturate(uv + float2(cos(a), sin(a)) * r * halfp.xy));\n" \
    "        float size = abs(s.a);\n" \
    "        if (s.a > mid.a) size = min(size, abs(mid.a) * 2.0);\n"      /* what lies behind does not spread over what is in front */ \
    "        float m = smoothstep(r - 1.0, r + 1.0, size);\n" \
    "        sum += lerp(sum / all, s.rgb, m); all += 1.0;\n" \
    "        if (s.a < 0.0) near += m;\n" \
    "    }\n" \
    "    return float4(sum / all, saturate(near / 56.0 * 2.5));\n" \
    "}\n" \
    "float4 frag(float2 uv) {\n" \
    "    float mode = texel.z;\n" \
    "    if (mode < 1.5) {\n" \
    "        float d = D(uv);\n" \
    "        if (mode > 0.5) { if (d >= 1.0) discard; return float4(-1.0, 0.0, 0.0, 1.0); }\n" \
    "        if (d >= 1.0) return float4(1e6, 0.0, 0.0, 1.0);\n" \
    "        float n = d * 2.0 - 1.0;\n"                                   /* dA: m10 m14 m11 m15 */ \
    "        return float4((dA.y - n * dA.w) / (dA.x - n * dA.z), 0.0, 0.0, 1.0);\n" \
    "    }\n" \
    "    if (mode < 2.5) { float a = occlusion(uv); return float4(a, a, a, 1.0); }\n" \
    "    if (mode < 3.5) return smoothed(uv);\n" \
    "    if (mode < 4.5) return darken(uv);\n" \
    "    if (mode < 5.5) return float4(min(S0(uv).rgb, float3(12.0, 12.0, 12.0)), coc(D(snap(uv))));\n" \
    "    if (mode < 6.5) return gather(uv);\n" \
    "    float4 blurred = S1(uv), sharp = S0(uv);\n" \
    "    float d = D(uv), t = d < 0.0 ? 0.0 : max(smoothstep(0.3, 1.8, abs(coc(d))), blurred.a);\n" \
    "    return float4(lerp(sharp.rgb, blurred.rgb, t), sharp.a);\n" \
    "}\n"

#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float4 vertexColor : COLOR0; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float4 color : COLOR0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.uv = i.vertexTexCoord; o.color = i.vertexColor; o.pos = mul(mvp, float4(i.vertexPosition, 1.0)); return o; }\n";
static const char *FS =
    "cbuffer fs_params : register(b0) { float4 texel; float4 halfp; float4 lens; float4 dA; float4 dB; };\n"
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "Texture2D blurTex : register(t1); SamplerState blurTex_smp : register(s1);\n"
    "Texture2D dataDepth : register(t2); SamplerState dataDepth_smp : register(s2);\n"
    "float4 S0(float2 uv) { return texture0.SampleLevel(texture0_smp, uv, 0); }\n"
    "float4 S1(float2 uv) { return blurTex.SampleLevel(blurTex_smp, uv, 0); }\n"
    "float D(float2 uv) { return dataDepth.SampleLevel(dataDepth_smp, uv, 0).r; }\n"
    DEPTH_BODY
    "struct ps_in { float2 uv : TEXCOORD0; float4 color : COLOR0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return frag(i.uv) * i.color; }\n";
#else
static const char *VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec4 vertexColor;\n"
    "uniform mat4 mvp;\n"
    "out vec2 fragTexCoord; out vec4 fragColor;\n"
    "void main() { fragTexCoord = vertexTexCoord; fragColor = vertexColor; gl_Position = mvp * vec4(vertexPosition, 1.0); }\n";
static const char *FS =
    "#version 330\n"
    "in vec2 fragTexCoord; in vec4 fragColor;\n"
    "uniform sampler2D texture0; uniform sampler2D blurTex; uniform sampler2D dataDepth;\n"
    "uniform vec4 texel; uniform vec4 halfp; uniform vec4 lens; uniform vec4 dA; uniform vec4 dB;\n"
    "out vec4 finalColor;\n"
    "#define float2 vec2\n#define float3 vec3\n#define float4 vec4\n#define saturate(x) clamp(x, 0.0, 1.0)\n"
    "#define frac fract\n#define lerp mix\n"
    "vec4 S0(vec2 uv) { return textureLod(texture0, uv, 0.0); }\n"
    "vec4 S1(vec2 uv) { return textureLod(blurTex, uv, 0.0); }\n"
    "float D(vec2 uv) { return textureLod(dataDepth, uv, 0.0).r; }\n"
    DEPTH_BODY
    "void main() { finalColor = frag(fragTexCoord) * fragColor; }\n";
#endif

static struct {
    RenderShader shader;
    bool failed;
    int texel, halfp, lens, a, b, blur, depth;
    uint8_t off, multiply;
    int w, h, hw, hh;
    RenderImage distance, shade[2], soft[2], out;      // full: distance, out; half: shade (occlusion), soft (focus)
} X;

static bool ready(const DepthFrame *f) {
    if (X.failed) return false;
    if (!X.shader.id) {
        X.shader = Render_TargetFormatOk(RENDER_FORMAT_R32F) ? Render_LoadShader(VS, FS) : (RenderShader){ 0 };
        if (!X.shader.id) {
            X.failed = true;
            Log_Error("PostFx: no ambient occlusion or depth of field: the shader did not build, or there are no 32-bit images");
            return false;
        }
        X.texel = Render_ShaderLocation(X.shader, "texel");
        X.halfp = Render_ShaderLocation(X.shader, "halfp");
        X.lens = Render_ShaderLocation(X.shader, "lens");
        X.a = Render_ShaderLocation(X.shader, "dA");
        X.b = Render_ShaderLocation(X.shader, "dB");
        X.blur = Render_ShaderLocation(X.shader, "blurTex");
        X.depth = Render_ShaderLocation(X.shader, "dataDepth");
        X.off = Render_Blend((RenderBlend){ 0 });
        X.multiply = Render_Blend((RenderBlend){ true, RENDER_DST_COLOR, RENDER_ZERO, RENDER_ADD, RENDER_ZERO, RENDER_ONE, RENDER_ADD });
    }
    if (X.w != f->w || X.h != f->h) {
        DepthFx_FreeImages();
        X.w = f->w; X.h = f->h;
        X.hw = f->w / 2; X.hh = f->h / 2;
    }
    if (!X.distance.id) X.distance = Render_MakeTarget(X.w, X.h, RENDER_FORMAT_R32F);
    return X.distance.id != 0;
}

static bool half_images(RenderImage pair[2], RenderFormat format) {
    for (int i = 0; i < 2; i++) {
        if (pair[i].id) continue;
        pair[i] = Render_MakeTarget(X.hw, X.hh, format);
        if (!pair[i].id) return false;
        RenderSampling s = Render_GetSampling(pair[i]);
        s.min = s.mag = RENDER_FILTER_LINEAR;
        Render_SetSampling(pair[i], s);
    }
    return true;
}

static void run(const DepthFrame *f, int mode, RenderImage target, RenderImage src, RenderImage depth, RenderImage blur, Vector4 a, Vector4 b, uint8_t blend) {
    bool persp = f->projection.m11 != 0;
    float texel[4] = { 1.0f / (float)X.w, 1.0f / (float)X.h, (float)mode, 0 };
    float halfp[4] = { 1.0f / (float)X.hw, 1.0f / (float)X.hh, (float)X.hw, (float)X.hh };
    float lens[4] = { 1.0f / f->projection.m0, 1.0f / f->projection.m5, persp ? 1.0f : 0.0f, fabsf(f->projection.m5) * (float)X.hh * 0.5f };
    Render_SetTarget(target);
    Render_SetUniform(X.shader, X.texel, texel, 16);
    Render_SetUniform(X.shader, X.halfp, halfp, 16);
    Render_SetUniform(X.shader, X.lens, lens, 16);
    Render_SetUniform(X.shader, X.a, &a, 16);
    Render_SetUniform(X.shader, X.b, &b, 16);
    Render_SetUniformImage(X.shader, X.blur, blur.id ? blur : Render_WhiteImage());
    Render_SetUniformImage(X.shader, X.depth, depth);
    postfx_quad(X.shader, src.id ? src : Render_WhiteImage(), blend);
}

static const RenderImage none = { 0 };

RenderImage DepthFx_Distance(const DepthFrame *f) {
    if (!ready(f)) return none;
    RenderImage depth = Render_TargetDepth(f->scene);
    if (!depth.id) return none;
    const Matrix *m = &f->projection;
    run(f, M_DISTANCE, X.distance, none, depth, none, (Vector4){ m->m10, m->m14, m->m11, m->m15 }, (Vector4){ 0 }, X.off);
    return X.distance;
}

void DepthFx_MaskViewModels(const DepthFrame *f) {
    if (!ready(f)) return;
    run(f, M_MASK, X.distance, none, Render_TargetDepth(f->scene), none, (Vector4){ 0 }, (Vector4){ 0 }, X.off);
}

void DepthFx_Occlusion(const DepthFrame *f, const CPostFx *fx) {
    if (!DepthFx_Distance(f).id || !half_images(X.shade, RENDER_FORMAT_RGBA8)) return;
    float radius = fmaxf(fx->occlusion_radius, 0.01f), density;
    Vector3 color;
    Terrain_GetFog(&color, &density);
    run(f, M_OCCLUSION, X.shade[0], none, X.distance, none, (Vector4){ radius, fx->occlusion_intensity, 0, 0 }, (Vector4){ 0 }, X.off);
    run(f, M_SMOOTH, X.shade[1], X.shade[0], X.distance, none, (Vector4){ 0, 0, 1.0f / (float)X.hw, 0 }, (Vector4){ 0 }, X.off);
    run(f, M_SMOOTH, X.shade[0], X.shade[1], X.distance, none, (Vector4){ 0, 0, 0, 1.0f / (float)X.hh }, (Vector4){ 0 }, X.off);
    run(f, M_DARKEN, f->scene, X.shade[0], X.distance, none, (Vector4){ 0 }, (Vector4){ density, Terrain_FogStart(), 0, 0 }, X.multiply);
}

RenderImage DepthFx_Focus(const DepthFrame *f, const CPostFx *fx, float focus) {
    if (!ready(f) || !half_images(X.soft, f->format)) return none;
    if (!X.out.id) {
        X.out = Render_MakeTarget(X.w, X.h, f->format);
        if (!X.out.id) return none;
        RenderSampling s = Render_GetSampling(X.out);
        s.min = s.mag = RENDER_FILTER_LINEAR;                  // (bloom reads it at half size)
        Render_SetSampling(X.out, s);
    }
    // The setting is in pixels of a 1080-line picture, so that it looks the same at any size
    Vector4 a = { focus, fmaxf(fx->focus_range, 0) * 0.5f, fmaxf(fx->focus_falloff, 0.01f), Clamp(fx->focus_blur, 0, 40) * (float)X.hh / 1080.0f };
    run(f, M_COC, X.soft[0], f->scene, X.distance, none, a, (Vector4){ 0 }, X.off);
    run(f, M_GATHER, X.soft[1], X.soft[0], X.distance, none, a, (Vector4){ 0 }, X.off);
    run(f, M_FOCUS, X.out, f->scene, X.distance, X.soft[1], a, (Vector4){ 0 }, X.off);
    return X.out;
}

void DepthFx_FreeImages(void) {
    RenderImage *all[] = { &X.distance, &X.shade[0], &X.shade[1], &X.soft[0], &X.soft[1], &X.out };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) { Render_FreeImage(*all[i]); *all[i] = none; }
    X.w = X.h = 0;
}

void DepthFx_Unload(void) {
    DepthFx_FreeImages();
    if (X.shader.id) Render_FreeShader(X.shader);
    X.shader = (RenderShader){ 0 };
    X.failed = false;
}
