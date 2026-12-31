// The post-processing passes that read depth (postfx_internal.h): distance in metres from the
// depth buffer, ambient occlusion (half size, blurred, multiplied onto the solid things before
// anything see-through is drawn), depth of field (gathered at half size), sun rays, motion blur, and the picture kept for the next
// frame's reflections. One shader,
// `mode` choosing the pass, written once in HLSL's words like postfx.c's.
#include "postfx_internal.h"
#include "environment.h"
#include "engine/log.h"
#include "engine/terrain.h"
#include <raymath.h>
#include <math.h>
#include <string.h>

enum { M_DISTANCE, M_MASK, M_OCCLUSION, M_SMOOTH, M_DARKEN, M_COC, M_GATHER, M_FOCUS, M_KEEP, M_SUN, M_RAYS, M_ADD, M_VELOCITY, M_TILE, M_MOTION, M_LAY, M_RESOLVE };
#define TILE 16                  // motion blur: pixels a side of the squares whose fastest motion is looked up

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
    "    float d = D(snap(uv)), all = 0.0; float4 sum = float4(0.0, 0.0, 0.0, 0.0);\n" \
    "    for (float i = -2.0; i < 2.5; i += 1.0) {\n" \
    "        float2 q = uv + dA.zw * i;\n" \
    "        float w = (abs(i) > 1.5 ? 0.5 : 1.0) * saturate(1.0 - abs(D(snap(q)) - d) / (0.04 * abs(d) + 0.001)) + 1e-5;\n" \
    "        sum += S0(q) * w; all += w;\n" \
    "    }\n" \
    "    return sum / all;\n" \
    "}\n" \
    "float4 lay(float2 uv) {\n"                       /* the four half-size pixels around, those at this distance */ \
    "    float d = D(uv);\n" \
    "    float2 at = uv / halfp.xy - 0.5, base = floor(at), f = at - base;\n" \
    "    float all = 0.0; float4 sum = float4(0.0, 0.0, 0.0, 0.0);\n" \
    "    for (float i = 0.0; i < 4.0; i += 1.0) {\n" \
    "        float2 o = float2(frac(i * 0.5) * 2.0, floor(i * 0.5));\n" \
    "        float2 q = (base + o + 0.5) * halfp.xy;\n" \
    "        float w = (o.x > 0.5 ? f.x : 1.0 - f.x) * (o.y > 0.5 ? f.y : 1.0 - f.y) + 0.01;\n" \
    "        w = w * (saturate(1.0 - abs(D(snap(q)) - d) / (0.04 * abs(d) + 0.001)) + 1e-4);\n" \
    "        sum += S0(q) * w; all += w;\n" \
    "    }\n" \
    "    return sum / all;\n" \
    "}\n" \
    "float4 darken(float2 uv) {\n" \
    "    float d = D(uv);\n" \
    "    if (d < 0.0 || d > 5000.0) return float4(1.0, 1.0, 1.0, 1.0);\n" \
    "    float a = lerp(1.0, lay(uv).r, exp(-dB.x * max(d - dB.y, 0.0)));\n"      /* fog lies over it */ \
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
    /* the sun's light where the sky shows, near it; dA: the sun's place, 1 / the size of its glow, how strong; dB: width / height */ \
    "float4 sun(float2 uv) {\n" \
    "    float d = D(snap(uv)), r = length((uv - dA.xy) * float2(dB.x, 1.0)) * dA.z;\n" \
    "    float a = d < 5000.0 ? 0.0 : saturate(1.0 - r); a = a * a * dA.w;\n" \
    "    return float4(a, a, a, 1.0);\n" \
    "}\n" \
    "float4 rays(float2 uv) {\n"                     /* dA: the sun's place, how far towards it, the turn's size */ \
    "    float2 step_ = (dA.xy - uv) * dA.z / 12.0; float a = 0.0, all = 0.0;\n" \
    "    for (float i = 0.0; i < 12.0; i += 1.0) { float w = 1.0 - i * dA.w; a += S0(uv + step_ * i).r * w; all += w; }\n" \
    "    a = a / all;\n" \
    "    return float4(a, a, a, 1.0);\n" \
    "}\n" \
    /* how far a pixel moved since the frame before, in uv; mat: from this camera's space to the picture then; for the two after it, dA: amount, most */ \
    "float2 limited(float2 v) { float l = length(v); return v * (min(l, dA.y) / max(l, 1e-9)); }\n" \
    "float4 velocity(float2 uv) {\n" \
    "    float d = D(uv);\n" \
    "    if (d < 0.0) return float4(0.0, 0.0, 0.0, 1.0);\n" \
    "    float3 p = place(uv, d); float4 h = float4(p.xy, -p.z, 1.0);\n" \
    "    float w = dot(mat[3], h);\n" \
    "    if (w < 0.01) return float4(0.0, 0.0, 0.0, 1.0);\n" \
    "    float2 was = float2(dot(mat[0], h), dot(mat[1], h)) / w * 0.5 + 0.5;\n" \
    "    return float4(uv - was, 0.0, 1.0);\n" \
    "}\n" \
    "float4 tile(float2 uv) {\n"                     /* the fastest of a tile's pixels, every second one; dA.zw: a tile in uv */ \
    "    float2 corner = uv - dA.zw * 0.5, best = float2(0.0, 0.0); float most = 0.0;\n" \
    "    for (float y = 0.0; y < 8.0; y += 1.0) for (float x = 0.0; x < 8.0; x += 1.0) {\n" \
    "        float2 v = limited(S0(corner + float2(x * 2.0 + 0.5, y * 2.0 + 0.5) * texel.xy).rg * dA.x); float l = dot(v, v);\n" \
    "        if (l > most) { most = l; best = v; }\n" \
    "    }\n" \
    "    return float4(best, 0.0, 1.0);\n" \
    "}\n" \
    /* S0: the picture, S1: tiles, S2: velocity. A sample counts where it moved far enough to reach this pixel, or this pixel moved over it */ \
    "float4 motion(float2 uv) {\n" \
    "    float4 mid = S0(uv); float2 best = float2(0.0, 0.0); float most = 0.0;\n" \
    "    for (float y = -1.0; y < 1.5; y += 1.0) for (float x = -1.0; x < 1.5; x += 1.0) {\n" \
    "        float2 v = S1(uv + float2(x, y) * dA.zw).rg; float l = dot(v, v);\n" \
    "        if (l > most) { most = l; best = v; }\n" \
    "    }\n" \
    "    float2 size = 1.0 / texel.xy; float reach = length(best * size) * 0.5, d = D(uv);\n" \
    "    if (reach < 0.5 || d < 0.0) return mid;\n" \
    "    float own = max(length(limited(S2(uv).rg * dA.x) * size) * 0.5, 0.5);\n" \
    "    float2 cell = floor(uv * size); float turn = frac(52.9829189 * frac(dot(cell, float2(0.06711056, 0.00583715)))) - 0.5;\n" \
    "    float all = 1.0 / own; float3 sum = mid.rgb * all;\n" \
    "    for (float i = 0.0; i < 15.0; i += 1.0) {\n" \
    "        float t = (i + 0.5 + turn * 0.9) / 15.0 * 2.0 - 1.0; float2 q = snap(uv + best * 0.5 * t);\n" \
    "        if (q.x < 0.0 || q.y < 0.0 || q.x > 1.0 || q.y > 1.0) continue;\n" \
    "        float s = D(q), far = abs(t) * reach; if (s < 0.0) continue;\n" \
    "        float its = max(length(limited(S2(q).rg * dA.x) * size) * 0.5, 0.5), soft = 0.05 * min(s, d) + 0.001;\n" \
    "        float front = saturate(1.0 - (s - d) / soft), back = saturate(1.0 - (d - s) / soft);\n" \
    "        float w = front * saturate(1.0 - far / its) + back * saturate(1.0 - far / own)\n" \
    "                + (1.0 - smoothstep(0.95 * its, 1.05 * its, far)) * (1.0 - smoothstep(0.95 * own, 1.05 * own, far)) * 2.0;\n" \
    "        sum += S0(q).rgb * w; all += w;\n" \
    "    }\n" \
    "    return float4(sum / all, mid.a);\n" \
    "}\n" \
    /* Temporal anti-aliasing. S0: the picture, S1: what the frames before left, S2: velocity; dA: where in the pixel this frame was */ \
    /* drawn (pixels), 1 if there is anything before, how much of a still picture is new */ \
    "float3 squeezed(float3 c) { c = clamp(c, 0.0, 200.0); return c / (1.0 + max(c.r, max(c.g, c.b))); }\n" \
    "float3 opened(float3 c) { return c / max(1.0 - max(c.r, max(c.g, c.b)), 0.004); }\n" \
    "float3 apart(float3 c) { return float3(dot(c, float3(0.25, 0.5, 0.25)), c.r - c.b, c.g - (c.r + c.b) * 0.5); }\n"    /* brightness, two of colour */ \
    "float3 joined(float3 c) { float g = c.x + c.z * 0.5, t = c.x - c.z * 0.5; return float3(t + c.y * 0.5, g, t - c.y * 0.5); }\n" \
    "float3 before(float2 uv) {\n"                 /* sharper than linear: Catmull-Rom from five linear reads */ \
    "    float2 at = uv / texel.xy, mid = floor(at - 0.5) + 0.5, f = at - mid;\n" \
    "    float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);\n" \
    "    float2 w = w1 + w2, p0 = (mid - 1.0) * texel.xy, p3 = (mid + 2.0) * texel.xy, p = (mid + w2 / w) * texel.xy;\n" \
    "    float4 c = float4(squeezed(S1(p).rgb), 1.0) * (w.x * w.y) + float4(squeezed(S1(float2(p.x, p0.y)).rgb), 1.0) * (w.x * w0.y)\n" \
    "             + float4(squeezed(S1(float2(p0.x, p.y)).rgb), 1.0) * (w0.x * w.y) + float4(squeezed(S1(float2(p3.x, p.y)).rgb), 1.0) * (w3.x * w.y)\n" \
    "             + float4(squeezed(S1(float2(p.x, p3.y)).rgb), 1.0) * (w.x * w3.y);\n" \
    "    return max(c.rgb / c.a, float3(0.0, 0.0, 0.0));\n" \
    "}\n" \
    "float4 resolve(float2 uv) {\n" \
    "    float3 sum = float3(0.0, 0.0, 0.0), mean = sum, square = sum, lo = float3(9.0, 9.0, 9.0), hi = -lo; float all = 0.0, near = 1e9; float2 from = uv;\n" \
    "    for (float y = -1.0; y < 1.5; y += 1.0) for (float x = -1.0; x < 1.5; x += 1.0) {\n" \
    "        float2 q = saturate(uv + float2(x, y) * texel.xy), o = float2(x, y) - dA.xy; float d = D(q);\n" \
    "        if (d < near) { near = d; from = q; }\n"                                  /* an edge moves with what is in front */ \
    "        float3 c = apart(squeezed(S0(q).rgb)); float w = exp(-2.3 * dot(o, o));\n" \
    "        sum += c * w; all += w; mean += c; square += c * c; lo = min(lo, c); hi = max(hi, c);\n" \
    "    }\n" \
    "    float3 now = sum / all; float2 v = near < 0.0 ? float2(0.0, 0.0) : S2(from).rg, was = uv - v;\n" \
    "    if (dA.z < 0.5 || was.x < 0.0 || was.y < 0.0 || was.x > 1.0 || was.y > 1.0) return float4(opened(joined(now)), 1.0);\n" \
    /* what was there but is not around here now (a thing that went away) is brought to what is */ \
    "    mean = mean / 9.0; float3 wide = sqrt(max(square / 9.0 - mean * mean, 0.0)) * 1.25 + 0.002; lo = max(lo, mean - wide); hi = min(hi, mean + wide);\n" \
    "    float3 old = apart(before(was)), half_ = max((hi - lo) * 0.5, 1e-4), mid = (hi + lo) * 0.5, off = old - mid, u = abs(off / half_);\n" \
    "    old = mid + off / max(max(u.x, max(u.y, u.z)), 1.0);\n" \
    "    float speed = length(v / texel.xy);\n" \
    "    return float4(opened(max(joined(lerp(old, now, lerp(dA.w, max(dA.w, 0.2), saturate(speed / 24.0)))), 0.0)), 1.0);\n" \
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
    "    if (mode > 15.5) return resolve(uv);\n" \
    "    if (mode > 14.5) return lay(uv);\n" \
    "    if (mode > 13.5) return motion(uv);\n" \
    "    if (mode > 12.5) return tile(uv);\n" \
    "    if (mode > 11.5) return velocity(uv);\n" \
    "    if (mode > 10.5) return float4(dA.xyz * S0(uv).r, 0.0);\n" \
    "    if (mode > 9.5) return rays(uv);\n" \
    "    if (mode > 8.5) return sun(uv);\n" \
    "    if (mode > 7.5) return float4(min(S0(uv).rgb, float3(1000.0, 1000.0, 1000.0)), min(D(uv), 60000.0));\n" \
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
    "cbuffer fs_params : register(b0) { float4 texel; float4 halfp; float4 lens; float4 dA; float4 dB; float4 mat[4]; };\n"
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "Texture2D blurTex : register(t1); SamplerState blurTex_smp : register(s1);\n"
    "Texture2D dataDepth : register(t2); SamplerState dataDepth_smp : register(s2);\n"
    "Texture2D moveTex : register(t3); SamplerState moveTex_smp : register(s3);\n"
    "float4 S2(float2 uv) { return moveTex.SampleLevel(moveTex_smp, uv, 0); }\n"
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
    "uniform sampler2D texture0; uniform sampler2D blurTex; uniform sampler2D dataDepth; uniform sampler2D moveTex;\n"
    "uniform vec4 texel; uniform vec4 halfp; uniform vec4 lens; uniform vec4 dA; uniform vec4 dB; uniform vec4 mat[4];\n"
    "out vec4 finalColor;\n"
    "#define float2 vec2\n#define float3 vec3\n#define float4 vec4\n#define saturate(x) clamp(x, 0.0, 1.0)\n"
    "#define frac fract\n#define lerp mix\n"
    "vec4 S0(vec2 uv) { return textureLod(texture0, uv, 0.0); }\n"
    "vec4 S2(vec2 uv) { return textureLod(moveTex, uv, 0.0); }\n"
    "vec4 S1(vec2 uv) { return textureLod(blurTex, uv, 0.0); }\n"
    "float D(vec2 uv) { return textureLod(dataDepth, uv, 0.0).r; }\n"
    DEPTH_BODY
    "void main() { finalColor = frag(fragTexCoord) * fragColor; }\n";
#endif

// A model that moved: where each point is now and was then. What the scene has nearer hides it.
#if defined(RLC_HLSL)
static const char *MOVED_VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; float4x4 nowMvp; float4x4 beforeMvp; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; };\n"
    "struct vs_out { float4 now : TEXCOORD0; float4 before : TEXCOORD1; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; float4 p = float4(i.vertexPosition, 1.0); o.now = mul(nowMvp, p); o.before = mul(beforeMvp, p); o.pos = mul(mvp, p); return o; }\n";
static const char *MOVED_FS =
    "cbuffer fs_params : register(b0) { float4 moveInfo; };\n"
    "Texture2D dataDepth : register(t0); SamplerState dataDepth_smp : register(s0);\n"
    "struct ps_in { float4 now : TEXCOORD0; float4 before : TEXCOORD1; };\n"
    "float4 main(ps_in i) : SV_Target0 {\n"
    "    float2 a = i.now.xy / i.now.w * 0.5 + 0.5, b = i.before.xy / max(i.before.w, 0.01) * 0.5 + 0.5;\n"
    "    float d = dataDepth.SampleLevel(dataDepth_smp, a, 0).r;\n"
    "    if (d < i.now.w * moveInfo.z - 0.02) discard;\n"
    "    float2 v = (a - b) * moveInfo.x; float l = length(v);\n"
    "    return float4(v * (min(l, moveInfo.y) / max(l, 1e-9)), 0.0, 1.0);\n"
    "}\n";
#else
static const char *MOVED_VS =
    "#version 330\n"
    "in vec3 vertexPosition;\n"
    "uniform mat4 mvp; uniform mat4 nowMvp; uniform mat4 beforeMvp;\n"
    "out vec4 now; out vec4 before;\n"
    "void main() { vec4 p = vec4(vertexPosition, 1.0); now = nowMvp * p; before = beforeMvp * p; gl_Position = mvp * p; }\n";
static const char *MOVED_FS =
    "#version 330\n"
    "in vec4 now; in vec4 before; out vec4 finalColor;\n"
    "uniform sampler2D dataDepth; uniform vec4 moveInfo;\n"
    "void main() {\n"
    "    vec2 a = now.xy / now.w * 0.5 + 0.5, b = before.xy / max(before.w, 0.01) * 0.5 + 0.5;\n"
    "    float d = textureLod(dataDepth, a, 0.0).r;\n"
    "    if (d < now.w * moveInfo.z - 0.02) discard;\n"
    "    vec2 v = (a - b) * moveInfo.x; float l = length(v);\n"
    "    finalColor = vec4(v * (min(l, moveInfo.y) / max(l, 1e-9)), 0.0, 1.0);\n"
    "}\n";
#endif

static struct {
    RenderShader shader, moved;
    bool failed;
    int texel, halfp, lens, a, b, mat, blur, depth, move, moved_info, moved_depth;
    uint8_t off, multiply, add, veil;
    RenderImage velocity, tiles, behind;
    RenderImage kept[2];                                  // Temporal: the picture so far, in turn
    int kept_at;
    int kept_n;                                           // frames in it
    int w, h, hw, hh;
    RenderImage distance, shade[2], soft[2], out[2];      // full: distance, out; half: shade (occlusion), soft (focus)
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
        X.mat = Render_ShaderLocation(X.shader, "mat");
        X.move = Render_ShaderLocation(X.shader, "moveTex");
        X.add = Render_Blend((RenderBlend){ true, RENDER_ONE, RENDER_ONE, RENDER_ADD, RENDER_ZERO, RENDER_ONE, RENDER_ADD });
        X.veil = Render_Blend((RenderBlend){ true, RENDER_ONE, RENDER_SRC_ALPHA, RENDER_ADD, RENDER_ZERO, RENDER_ONE, RENDER_ADD });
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

// Scratch images: handed out for a frame, taken back when it ends. One that nothing asks for in 90
// frames is freed, so turning an effect off gives its memory back, and effects that need an image of
// the same size and format use the same one in turn (the half-size ones, say, when the scene is 8-bit).
#define POOL_MAX 16
#define POOL_IDLE 90
static struct { RenderImage image; int w, h; RenderFormat format; int idle; bool out; } pool[POOL_MAX];

static RenderImage pool_take(int w, int h, RenderFormat format) {
    int spare = -1;
    for (int i = 0; i < POOL_MAX; i++) {
        if (!pool[i].image.id) { if (spare < 0) spare = i; continue; }
        if (!pool[i].out && pool[i].w == w && pool[i].h == h && pool[i].format == format) { pool[i].out = true; pool[i].idle = 0; return pool[i].image; }
    }
    if (spare < 0) return (RenderImage){ 0 };
    RenderImage t = Render_MakeTarget(w, h, format);
    if (!t.id) return t;
    RenderSampling s = Render_GetSampling(t);
    s.min = s.mag = RENDER_FILTER_LINEAR;                      // (bloom reads it at half size)
    Render_SetSampling(t, s);
    pool[spare].image = t; pool[spare].w = w; pool[spare].h = h; pool[spare].format = format; pool[spare].idle = 0; pool[spare].out = true;
    return t;
}

static void pool_free(int i) { Render_FreeImage(pool[i].image); pool[i].image = (RenderImage){ 0 }; pool[i].w = pool[i].h = pool[i].idle = 0; pool[i].out = false; }

size_t DepthFx_ScratchBytes(void) {
    size_t n = 0;
    for (int i = 0; i < POOL_MAX; i++) {
        if (!pool[i].image.id) continue;
        size_t px = pool[i].format == RENDER_FORMAT_RGBA16F ? 8 : pool[i].format == RENDER_FORMAT_RGBA32F ? 16 : 4;
        n += (size_t)pool[i].w * (size_t)pool[i].h * px;
    }
    return n;
}

void DepthFx_EndFrame(void) {
    X.shade[0] = X.shade[1] = X.soft[0] = X.soft[1] = X.out[0] = X.out[1] = (RenderImage){ 0 };
    for (int i = 0; i < POOL_MAX; i++) {
        if (!pool[i].image.id) continue;
        if (pool[i].out) { pool[i].out = false; pool[i].idle = 0; }
        else if (++pool[i].idle > POOL_IDLE) pool_free(i);
    }
}

static bool half_images(RenderImage pair[2], RenderFormat format) {
    for (int i = 0; i < 2; i++) {
        if (pair[i].id) continue;
        pair[i] = pool_take(X.hw, X.hh, format);
        if (!pair[i].id) return false;
    }
    return true;
}

// What only some passes set: where in the target (width 0: all of it), the velocity image, the matrix
static Rectangle region;
static RenderImage velocity_in;
static float mat[4][4];

static RenderImage smooth_target(int w, int h, RenderFormat format) {
    RenderImage t = Render_MakeTarget(w, h, format);
    if (!t.id) return t;
    RenderSampling s = Render_GetSampling(t);
    s.min = s.mag = RENDER_FILTER_LINEAR;                      // (bloom reads it at half size)
    Render_SetSampling(t, s);
    return t;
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
    Render_SetUniformImage(X.shader, X.move, velocity_in.id ? velocity_in : Render_WhiteImage());
    Render_SetUniform(X.shader, X.mat, mat, 64);
    postfx_quad_in(X.shader, src.id ? src : Render_WhiteImage(), blend, region);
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

RenderImage DepthFx_Behind(const DepthFrame *f) {
    if (!DepthFx_Distance(f).id) return none;
    if (!X.behind.id) X.behind = smooth_target(X.w, X.h, RENDER_FORMAT_RGBA16F);
    if (!X.behind.id) return none;
    run(f, M_KEEP, X.behind, f->scene, X.distance, none, (Vector4){ 0 }, (Vector4){ 0 }, X.off);
    return X.behind;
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

RenderImage DepthFx_Focus(const DepthFrame *f, const CPostFx *fx, RenderImage image, float focus) {
    if (!ready(f) || !half_images(X.soft, f->format)) return none;
    if (!X.out[0].id) X.out[0] = pool_take(X.w, X.h, f->format);
    if (!X.out[0].id) return none;
    // The setting is in pixels of a 1080-line picture, so that it looks the same at any size
    Vector4 a = { focus, fmaxf(fx->focus_range, 0) * 0.5f, fmaxf(fx->focus_falloff, 0.01f), Clamp(fx->focus_blur, 0, 40) * (float)X.hh / 1080.0f };
    run(f, M_COC, X.soft[0], image, X.distance, none, a, (Vector4){ 0 }, X.off);
    run(f, M_GATHER, X.soft[1], X.soft[0], X.distance, none, a, (Vector4){ 0 }, X.off);
    run(f, M_FOCUS, X.out[0], image, X.distance, X.soft[1], a, (Vector4){ 0 }, X.off);
    return X.out[0];
}

void DepthFx_Keep(const DepthFrame *f, Matrix view_projection) {
    RenderImage atlas;
    int aw, ah, y, w, h;
    if (!ready(f) || !Environment_ScreenPlace(&atlas, &aw, &ah, &y, &w, &h)) return;
    region = (Rectangle){ 0, (float)y, (float)w, (float)h };
    run(f, M_KEEP, atlas, f->scene, X.distance, none, (Vector4){ 0 }, (Vector4){ 0 }, X.off);
    region = (Rectangle){ 0 };
    Environment_ScreenTaken(view_projection);
}

void DepthFx_SunRays(const DepthFrame *f, const CPostFx *fx, RenderImage image, Matrix view, Vector3 to_sun, Vector3 color) {
    if (!ready(f) || !half_images(X.soft, f->format)) return;
    // Its place on the screen; gone once it is behind the camera, fading as it leaves the picture
    Vector3 v = { view.m0 * to_sun.x + view.m4 * to_sun.y + view.m8 * to_sun.z, view.m1 * to_sun.x + view.m5 * to_sun.y + view.m9 * to_sun.z,
                  view.m2 * to_sun.x + view.m6 * to_sun.y + view.m10 * to_sun.z };
    if (v.z > -0.05f) return;
    Vector2 at = { f->projection.m0 * v.x / -v.z * 0.5f + 0.5f, f->projection.m5 * v.y / -v.z * 0.5f + 0.5f };
    float out = fmaxf(fmaxf(-at.x, at.x - 1), fmaxf(-at.y, at.y - 1));
    float seen = Clamp(1 - out * 2.5f, 0, 1) * Clamp((-v.z - 0.05f) * 5, 0, 1) * fx->sun_rays_intensity;
    if (seen <= 0) return;
    float length_ = Clamp(fx->sun_rays_length, 0.05f, 1);
    run(f, M_SUN, X.soft[0], none, X.distance, none, (Vector4){ at.x, at.y, 1.6f, 1 }, (Vector4){ (float)X.w / (float)X.h, 0, 0, 0 }, X.off);
    run(f, M_RAYS, X.soft[1], X.soft[0], X.distance, none, (Vector4){ at.x, at.y, length_, 0.05f }, (Vector4){ 0 }, X.off);
    run(f, M_RAYS, X.soft[0], X.soft[1], X.distance, none, (Vector4){ at.x, at.y, length_ / 12, 0 }, (Vector4){ 0 }, X.off);
    run(f, M_ADD, image, X.soft[0], X.distance, none, (Vector4){ color.x * seen, color.y * seen, color.z * seen, 0 }, (Vector4){ 0 }, X.add);
}

void DepthFx_Mist(const DepthFrame *f, const CPostFx *fx, Matrix view, const World *world) {
    if (!ready(f) || !half_images(X.soft, f->format)) return;
    if (!mist_draw(f, fx, X.soft[0], X.hw, X.hh, X.distance, view, world)) return;
    run(f, M_SMOOTH, X.soft[1], X.soft[0], X.distance, none, (Vector4){ 0, 0, 1.0f / (float)X.hw, 0 }, (Vector4){ 0 }, X.off);
    run(f, M_SMOOTH, X.soft[0], X.soft[1], X.distance, none, (Vector4){ 0, 0, 0, 1.0f / (float)X.hh }, (Vector4){ 0 }, X.off);
    run(f, M_LAY, f->scene, X.soft[0], X.distance, none, (Vector4){ 0 }, (Vector4){ 0 }, X.veil);
}

bool DepthFx_Velocity(const DepthFrame *f, Matrix view, Matrix before, const World *world, ModelCache *models) {
    if (!ready(f)) return false;
    if (!X.velocity.id) X.velocity = Render_MakeTarget(X.w, X.h, RENDER_FORMAT_RGBA16F);
    if (!X.velocity.id) return false;
    if (!X.moved.id) {
        X.moved = Render_LoadShader(MOVED_VS, MOVED_FS);
        X.moved_info = Render_ShaderLocation(X.moved, "moveInfo");
        X.moved_depth = Render_ShaderLocation(X.moved, "dataDepth");
    }
    Matrix m = MatrixMultiply(MatrixInvert(view), before);
    memcpy(mat, (float[16]){ m.m0, m.m4, m.m8, m.m12, m.m1, m.m5, m.m9, m.m13, m.m2, m.m6, m.m10, m.m14, m.m3, m.m7, m.m11, m.m15 }, sizeof mat);
    run(f, M_VELOCITY, X.velocity, none, X.distance, none, (Vector4){ 0 }, (Vector4){ 0 }, X.off);
    if (X.moved.id) {
        Render_ClearDepth();
        Render_SetView(view);
        Render_SetProjection(f->projection);
        RenderState st = Render_GetState(), solid = st;
        solid.depth_test = solid.depth_write = true;
        solid.cull = RENDER_CULL_NONE;
        solid.blend = X.off;
        Render_SetState(solid);
        Render_SetUniform(X.moved, X.moved_info, (float[4]){ 1, 100, f->projection.m11 != 0 ? 0.98f : 0, 0 }, 16);
        Render_SetUniformImage(X.moved, X.moved_depth, X.distance);
        scene_draw_moved(world, models, X.moved, MatrixMultiply(view, f->projection), before, false);
        Render_SetState(st);
    }
    return true;
}

RenderImage DepthFx_Resolve(const DepthFrame *f, RenderImage image, Vector2 shift, bool moved) {
    if (!ready(f)) return none;
    for (int i = 0; i < 2; i++) {
        if (!X.kept[i].id) { X.kept[i] = smooth_target(X.w, X.h, f->format); X.kept_n = 0; }
        if (!X.kept[i].id) return none;
    }
    RenderImage last = X.kept[X.kept_at];
    X.kept_at ^= 1;
    if (!moved) X.kept_n = 0;
    velocity_in = X.velocity;
    run(f, M_RESOLVE, X.kept[X.kept_at], image, X.distance, last,
        (Vector4){ shift.x * (float)X.w * 0.5f, shift.y * (float)X.h * 0.5f, X.kept_n ? 1.0f : 0.0f, fmaxf(0.07f, 1.0f / (float)(X.kept_n + 1)) }, (Vector4){ 0 }, X.off);
    velocity_in = none;
    if (X.kept_n < 100) X.kept_n++;
    return X.kept[X.kept_at];
}

RenderImage DepthFx_Motion(const DepthFrame *f, const CPostFx *fx, RenderImage image) {
    if (!ready(f)) return none;
    if (!X.tiles.id) X.tiles = Render_MakeTarget((X.w + TILE - 1) / TILE, (X.h + TILE - 1) / TILE, RENDER_FORMAT_RGBA16F);
    if (!X.out[1].id) X.out[1] = pool_take(X.w, X.h, f->format);
    if (!X.tiles.id || !X.out[1].id) return none;
    // In uv: how much of the motion, and the most (a tile and a half each way, which is as far as the tiles look)
    Vector4 a = { Clamp(fx->motion_blur_amount, 0, 1), 2.0f * TILE / (float)X.h, (float)TILE / (float)X.w, (float)TILE / (float)X.h };
    run(f, M_TILE, X.tiles, X.velocity, X.distance, none, a, (Vector4){ 0 }, X.off);
    velocity_in = X.velocity;
    run(f, M_MOTION, X.out[1], image, X.distance, X.tiles, a, (Vector4){ 0 }, X.off);
    velocity_in = none;
    return X.out[1];
}

void DepthFx_FreeImages(void) {
    for (int i = 0; i < POOL_MAX; i++) if (pool[i].image.id) pool_free(i);
    X.shade[0] = X.shade[1] = X.soft[0] = X.soft[1] = X.out[0] = X.out[1] = (RenderImage){ 0 };
    RenderImage *all[] = { &X.distance, &X.velocity, &X.tiles, &X.behind, &X.kept[0], &X.kept[1] };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) { Render_FreeImage(*all[i]); *all[i] = none; }
    X.w = X.h = 0;
    X.kept_n = 0;
}

void DepthFx_Unload(void) {
    DepthFx_FreeImages();
    if (X.shader.id) Render_FreeShader(X.shader);
    if (X.moved.id) Render_FreeShader(X.moved);
    X.shader = X.moved = (RenderShader){ 0 };
    X.failed = false;
}
