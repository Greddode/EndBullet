// The clouds of a Sky (clouds.h)
#include "graphics/clouds.h"
#include "graphics/environment.h"
#include "graphics/wind.h"
#include "engine/jobs.h"
#include "engine/log.h"
#include "engine/quality.h"
#include <math.h>
#include <raymath.h>
#include <stdlib.h>
#include <string.h>

#define NOISE  64                         // the noise is a cube of this many points a side, which repeats
#define TILE   256
#define QUICK  384                        // the first picture, made at once
#define EDGE   0.98f                      // where the horizon is in the picture (1: at its side)

// ---------- Shader ----------
// c[0]: to the sun, 0: the dome, 1: the shadows.  c[1]: height, thickness, 1 / size, cover.  c[2]: where the eye is among the clouds
// (x, z), thin high clouds, metres the shadows' picture shows.  c[3]: the sun's slope for the shadows
#define CLOUDS_FS \
    V4 " noise(" V3 " p) {\n"                          /* p.z: up through the cube */ \
    "    float z = p.z - floor(p.z), at = z * 64.0, low = floor(at); " V4 " a = NOISE_AT(p.xy, low);\n" \
    "    return a + (NOISE_AT(p.xy, low > 62.5 ? 0.0 : low + 1.0) - a) * (at - low);\n" \
    "}\n" \
    "float thick(" V2 " at, float up, float fine) {\n"         /* at: metres, up: 0 at the clouds' foot, 1 at their top */ \
    "    " V2 " q = at * c[1].z; float w = NOISE_AT(q * 0.031 + 0.37, 7.0).b * 0.6 + NOISE_AT(q * 0.083 + 0.11, 31.0).b * 0.4;\n" \
    "    float cover = clamp(c[1].w * 0.8 + (w - 0.5) * 0.7 * min(c[1].w * 3.0, 1.0) * (1.0 - 0.6 * c[1].w * c[1].w), 0.0, 1.0); if (cover <= 0.01) return 0.0;\n" \
    "    float body = min(up * 8.0, 1.0) * clamp((1.0 - up) / (0.35 + 0.4 * (1.0 - cover)), 0.0, 1.0);\n" \
    "    float d = noise(" V3 "(q * 0.17, up * 0.16 + 0.2)).r * body - (1.0 - cover); if (d <= 0.0) return 0.0; d /= 0.25 + 0.75 * cover;\n" \
    "    if (fine > 0.5) d -= noise(" V3 "(q * 0.93, up * 0.85)).g * 0.3 * (1.0 - min(d * 1.4, 1.0));\n" \
    "    return clamp(d * 3.2, 0.0, 1.0);\n" \
    "}\n" \
    /* how much cloud there is from here to the sun */ \
    "float over(" V2 " at, float up) {\n" \
    "    float sum = 0.0, step_ = c[1].y * 0.07; " V3 " L = c[0].xyz; L.y = max(L.y, 0.06);\n" \
    "    for (int i = 0; i < 5; i++) {\n" \
    "        float t = step_ * 0.5, u = up + L.y * t / c[1].y; if (u > 1.0) break;\n" \
    "        sum += thick(at + L.xz * t, u, 0.0) * step_ * (i == 0 ? 0.5 : 0.62); step_ *= 1.75;\n" \
    "    }\n" \
    "    return sum;\n" \
    "}\n" \
    /* along d from the ground to a height, on a round earth (a small one: the far clouds sink sooner) */ \
    "float reach(float y, float h) { return (sqrt(y * y + 2.0 * h / 1.2e6 + h * h / 1.44e12) - y) * 1.2e6; }\n" \
    V4 " frag(" V2 " uv) {\n" \
    "    if (c[0].w > 0.5) {\n" \
    "        " V2 " ground = (uv - 0.5) * c[2].w + c[2].xy; float sum = 0.0;\n" \
    "        for (int i = 0; i < 8; i++) { float up = (float(i) + 0.5) / 8.0; sum += thick(ground + c[3].xy * (c[1].x + up * c[1].y), up, 0.0); }\n" \
    "        float s = exp(-sum * c[1].y * 0.125 * 0.012); return " V4 "(s, s, s, 1.0);\n" \
    "    }\n" \
    "    " V2 " p = (uv * 2.0 - 1.0) / 0.98; float r2 = dot(p, p); " V3 " d = " V3 "(2.0 * p.x, 1.0 - r2, 2.0 * p.y) / (1.0 + r2); if (d.y < -0.03) return " V4 "(0.0, 0.0, 0.0, 0.0);\n" \
    "    d.y = max(d.y, 0.002); float t0 = reach(d.y, c[1].x), t1 = reach(d.y, c[1].x + c[1].y), way = min(t1 - t0, 9000.0), dt = way / 56.0;\n" \
    "    float speckle = sin(dot(uv, " V2 "(12.9898, 78.233)) * 431.0) * 43758.5453; speckle -= floor(speckle);\n" \
    "    float through = 1.0, sun = 0.0, sky = 0.0;\n" \
    "    if (t0 < 60000.0) for (int i = 0; i < 56; i++) {\n" \
    "        float t = t0 + (float(i) + 0.25 + 0.5 * speckle) * dt, up = clamp((d.y * t + t * t / 2.4e6 - c[1].x) / c[1].y, 0.0, 1.0); " V2 " at = d.xz * t + c[2].xy;\n" \
    "        float a = thick(at, up, 1.0); if (a <= 0.001) continue;\n" \
    "        float keep = exp(-a * dt * 0.02), deep = over(at, up) * 0.013;\n" \
    /* light that went straight, and light that wandered through the cloud; its thin edges are darker, away from the sun */ \
    "        float got = (exp(-deep) * 0.72 + exp(-deep * 0.12) * 0.5) * (0.55 + 0.45 * (1.0 - exp(-a * 7.0 - deep)));\n" \
    "        sun += through * (1.0 - keep) * got; sky += through * (1.0 - keep) * (0.62 + 0.38 * up); through *= keep; if (through < 0.01) break;\n" \
    "    }\n" \
    "    float a = 1.0 - through, far = exp(-t0 * t0 / 1.5e9); a *= far; sun *= far; sky *= far;\n" \
    "    if (c[2].z > 0.0) {\n"                        /* thin streaks of ice far above, behind them */ \
    "        float t = reach(d.y, 9000.0); " V2 " q = (d.xz * t + c[2].xy * 0.6) * 0.000011; q = " V2 "(q.x * 0.8 + q.y * 0.6, q.y * 0.8 - q.x * 0.6);\n" \
    "        float bend = NOISE_AT(q * 0.7, 12.0).b, s = NOISE_AT(" V2 "(q.x * 0.6 + bend * 0.35, q.y * 3.2 + bend * 0.5), 40.0).b * 0.6 + NOISE_AT(" V2 "(q.x * 2.1 + bend, q.y * 9.0), 22.0).b * 0.4;\n" \
    "        float thin = smoothstep(1.0 - c[2].z * 0.75, 1.35 - c[2].z * 0.6, s + 0.25) * 0.75 * exp(-t * t / 1.2e10) * (1.0 - a);\n" \
    "        sun += thin * 0.95; sky += thin * 0.8; a += thin;\n" \
    "    }\n" \
    "    return " V4 "(sqrt(clamp(sun * 0.25, 0.0, 1.0)), clamp(sky, 0.0, 1.0), 0.0, clamp(a, 0.0, 1.0));\n" \
    "}\n"

#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.uv = i.vertexTexCoord; o.pos = mul(mvp, float4(i.vertexPosition, 1.0)); return o; }\n";
static const char *FS =
    "cbuffer fs_params : register(b0) { float4 c[4]; };\n"
    "Texture2DArray cloudNoise : register(t0); SamplerState cloudNoise_smp : register(s0);\n"
    "#define NOISE_AT(at, layer) cloudNoise.SampleLevel(cloudNoise_smp, float3(at, layer), 0)\n"
    CLOUDS_FS
    "struct ps_in { float2 uv : TEXCOORD0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return frag(i.uv); }\n";
#else
static const char *VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; uniform mat4 mvp; out vec2 fragTexCoord;\n"
    "void main() { fragTexCoord = vertexTexCoord; gl_Position = mvp * vec4(vertexPosition, 1.0); }\n";
static const char *FS =
    "#version 330\n"
    "in vec2 fragTexCoord; out vec4 finalColor; uniform sampler2DArray cloudNoise; uniform vec4 c[4];\n"
    "#define NOISE_AT(at, layer) textureLod(cloudNoise, vec3(at, layer), 0.0)\n"
    CLOUDS_FS
    "void main() { finalColor = frag(fragTexCoord); }\n";
#endif
const char *clouds_vs_source(void) { return VS; }
const char *clouds_fs_source(void) { return FS; }

// ---------- Noise ----------

static unsigned hash3(int x, int y, int z, int n, unsigned seed) {      // of a point of a grid that repeats after n
    x = (x % n + n) % n; y = (y % n + n) % n; z = (z % n + n) % n;
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)z * 2147483647u + seed * 1274126177u;
    h = (h ^ h >> 13) * 1274126177u;
    return h ^ h >> 16;
}
static float slope3(unsigned h, float x, float y, float z) {
    switch (h % 12) {
    case 0: return x + y;  case 1: return -x + y;  case 2: return x - y;  case 3: return -x - y;
    case 4: return x + z;  case 5: return -x + z;  case 6: return x - z;  case 7: return -x - z;
    case 8: return y + z;  case 9: return -y + z;  case 10: return y - z; default: return -y - z;
    }
}
static float ease(float t) { return t * t * t * (t * (t * 6 - 15) + 10); }

static float waves3(float x, float y, float z, int n, unsigned seed) {        // Perlin's, -1..1
    x *= (float)n; y *= (float)n; z *= (float)n;
    const int ix = (int)floorf(x), iy = (int)floorf(y), iz = (int)floorf(z);
    x -= (float)ix; y -= (float)iy; z -= (float)iz;
    float v[8];
    for (int k = 0; k < 8; k++) v[k] = slope3(hash3(ix + (k & 1), iy + (k >> 1 & 1), iz + (k >> 2), n, seed), x - (float)(k & 1), y - (float)(k >> 1 & 1), z - (float)(k >> 2));
    const float u = ease(x), w = ease(y);
    const float low = Lerp(Lerp(v[0], v[1], u), Lerp(v[2], v[3], u), w), high = Lerp(Lerp(v[4], v[5], u), Lerp(v[6], v[7], u), w);
    return Lerp(low, high, ease(z));
}
static float cells3(float x, float y, float z, int n, unsigned seed) {        // round lumps: 1 in their middle
    x *= (float)n; y *= (float)n; z *= (float)n;
    const int ix = (int)floorf(x), iy = (int)floorf(y), iz = (int)floorf(z);
    float best = 1;
    for (int k = 0; k < 27; k++) {
        const int cx = ix + k % 3 - 1, cy = iy + k / 3 % 3 - 1, cz = iz + k / 9 - 1;
        const unsigned h = hash3(cx, cy, cz, n, seed);
        const float dx = (float)cx + (float)(h & 1023) / 1023.0f - x, dy = (float)cy + (float)(h >> 10 & 1023) / 1023.0f - y, dz = (float)cz + (float)(h >> 20 & 1023) / 1023.0f - z;
        best = fminf(best, dx * dx + dy * dy + dz * dz);
    }
    return 1 - sqrtf(best);
}

static void noise_layers(void *data, int begin, int end, int thread) {
    unsigned char *px = data;
    (void)thread;
    for (int k = begin; k < end; k++) for (int j = 0; j < NOISE; j++) for (int i = 0; i < NOISE; i++) {
        const float x = (float)i / NOISE, y = (float)j / NOISE, z = (float)k / NOISE;
        const float wave = 0.5f + 0.62f * (waves3(x, y, z, 4, 1) + 0.5f * waves3(x, y, z, 8, 2) + 0.25f * waves3(x, y, z, 16, 3));
        const float lumps = 0.625f * cells3(x, y, z, 5, 4) + 0.25f * cells3(x, y, z, 10, 5) + 0.125f * cells3(x, y, z, 20, 6);
        const float fine = 0.625f * cells3(x, y, z, 8, 7) + 0.375f * cells3(x, y, z, 16, 8);
        unsigned char *p = px + ((size_t)k * NOISE * NOISE + (size_t)j * NOISE + (size_t)i) * 4;
        const float v[4] = { (Clamp(wave, 0, 1) * 0.55f + lumps * 0.75f - 0.36f) / 0.48f, (fine - 0.2f) / 0.6f, (wave - 0.13f) / 0.74f, 1 };       // about evenly spread
        for (int c = 0; c < 4; c++) p[c] = (unsigned char)(Clamp(v[c], 0, 1) * 255.0f + 0.5f);
    }
}

// ---------- State ----------

typedef struct { RenderImage image; Vector2 from; int size; } Dome;       // from: where the eye was among the clouds when it was begun
static struct {
    RenderShader shader;
    bool tried;
    int loc, noise_loc;
    RenderImage noise;
    Dome dome[3];                 // before, now, and the one being made
    float how[6];                 // the settings they were made with
    Vector3 sun;
    int tile, flips;
    double drift_x, drift_z, clock;     // how far the wind took them
    Vector2 at;
    bool ready;
} C;

bool Clouds_On(const CSky *s) { return s && s->mode != SKY_PICTURE && (s->clouds > 0 || s->high_clouds > 0); }

static bool start(void) {
    if (C.tried) return C.shader.id && C.noise.id;
    C.tried = true;
    C.shader = Render_LoadShader(VS, FS);
    unsigned char *px = malloc((size_t)NOISE * NOISE * NOISE * 4);
    if (px) {
        Jobs_ParallelFor(NOISE, 1, noise_layers, px);
        C.noise = Render_MakeArray(NOISE, NOISE, NOISE, 1, RENDER_FORMAT_RGBA8, px, (size_t)NOISE * NOISE * NOISE * 4);
        free(px);
    }
    if (!C.shader.id || !C.noise.id) { Log_Error("Sky: this graphics card cannot draw the clouds"); return false; }
    C.loc = Render_ShaderLocation(C.shader, "c");
    C.noise_loc = Render_ShaderLocation(C.shader, "cloudNoise");
    return true;
}

static void uniforms(const CSky *s, Vector3 to_sun, float c[4][4]) {
    memcpy(c[0], (float[4]){ to_sun.x, to_sun.y, to_sun.z, 0 }, 16);
    memcpy(c[1], (float[4]){ fmaxf(s->cloud_height, 100), fmaxf(s->cloud_depth, 50), 0.001f / fmaxf(s->cloud_size, 0.05f), Clamp(s->clouds, 0, 1) }, 16);
    memcpy(c[2], (float[4]){ C.at.x, C.at.y, Clamp(s->high_clouds, 0, 1), CLOUD_SHADOW_REACH }, 16);
}

// The square from x, y of a w x h target; u, v: the part of the whole picture that is
static void draw(RenderImage target, int w, int h, int x, int y, int wide, float u0, float v0, float u1, float v1, float c[4][4]) {
    Render_SetTarget(target);
    Render_SetView(MatrixIdentity());
    Render_SetProjection(MatrixIdentity());
    RenderState st = Render_GetState();
    st.depth_test = st.depth_write = st.scissor = st.wire = false;
    st.cull = RENDER_CULL_NONE;
    st.blend = Render_Blend((RenderBlend){ 0 });
    Render_SetState(st);
    Render_SetUniform(C.shader, C.loc, c, 64);
    Render_SetUniformImage(C.shader, C.noise_loc, C.noise);
    Render_SetBatchShader(C.shader);
    const float x0 = 2.0f * (float)x / (float)w - 1, x1 = 2.0f * (float)(x + wide) / (float)w - 1, y0 = 2.0f * (float)y / (float)h - 1, y1 = 2.0f * (float)(y + wide) / (float)h - 1;
    RenderVertex v[6] = {
        { x0, y0, 0, u0, v0, 255, 255, 255, 255 }, { x1, y0, 0, u1, v0, 255, 255, 255, 255 }, { x1, y1, 0, u1, v1, 255, 255, 255, 255 },
        { x0, y0, 0, u0, v0, 255, 255, 255, 255 }, { x1, y1, 0, u1, v1, 255, 255, 255, 255 }, { x0, y1, 0, u0, v1, 255, 255, 255, 255 },
    };
    Render_Vertices(RENDER_TRIANGLES, C.noise, v, 6);
    Render_Flush();
    Render_SetBatchShader((RenderShader){ 0 });
}

static bool sized(Dome *d, int size) {
    if (d->image.id && d->size == size) return true;
    Render_FreeImage(d->image);
    d->image = Render_MakeTarget(size, size, RENDER_FORMAT_RGBA8);
    d->size = size;
    if (!d->image.id) return false;
    RenderSampling s = Render_GetSampling(d->image);
    s.min = s.mag = RENDER_FILTER_LINEAR;
    Render_SetSampling(d->image, s);
    return true;
}

bool Clouds_Update(const CSky *s, Vector3 to_sun, Vector3 eye) {
    if (!Clouds_On(s) || !start()) { C.ready = false; return false; }
    const double now = GetTime();
    double step = now - C.clock;
    C.clock = now;
    if (step < 0 || step > 1) step = 0;
    const Vector2 wind = Wind_Direction();
    C.drift_x += (double)(wind.x * s->cloud_speed) * step;
    C.drift_z += (double)(wind.y * s->cloud_speed) * step;
    C.at = (Vector2){ (float)((double)eye.x - C.drift_x), (float)((double)eye.z - C.drift_z) };
    const int texture = Quality_Now()->texture_size, size = texture > 0 && texture <= 1024 ? 1024 : 1536;
    const float how[6] = { s->clouds, s->high_clouds, s->cloud_height, s->cloud_depth, s->cloud_size, (float)size };
    const bool again = !C.ready || memcmp(how, C.how, sizeof how) != 0 || Vector3DotProduct(to_sun, C.sun) < 0.996f || Vector2Distance(C.at, C.dome[1].from) > 1500;
    RenderImage target = Render_Target();
    const Matrix view = Render_View(), projection = Render_Projection();
    const RenderState state = Render_GetState();
    float c[4][4] = { 0 };
    bool news = false;
    uniforms(s, to_sun, c);
    if (again) {                                     // from nothing: a small picture at once
        memcpy(C.how, how, sizeof how);
        C.sun = to_sun;
        C.tile = 0;
        C.flips = 0;
        for (int i = 0; i < 2; i++) {
            if (!sized(&C.dome[i], QUICK)) { C.ready = false; return false; }
            C.dome[i].from = C.at;
        }
        draw(C.dome[1].image, QUICK, QUICK, 0, 0, QUICK, 0, 0, 1, 1, c);
        draw(C.dome[0].image, QUICK, QUICK, 0, 0, QUICK, 0, 0, 1, 1, c);
        C.ready = news = true;
    } else if (sized(&C.dome[2], size)) {
        const int n = size / TILE;
        if (C.tile == 0) { C.dome[2].from = C.at; C.sun = to_sun; }
        c[2][0] = C.dome[2].from.x; c[2][1] = C.dome[2].from.y;
        memcpy(c[0], &C.sun, 12);
        const int x = C.tile % n, y = C.tile / n;
        draw(C.dome[2].image, size, size, x * TILE, y * TILE, TILE, (float)x / (float)n, (float)y / (float)n, (float)(x + 1) / (float)n, (float)(y + 1) / (float)n, c);
        if (++C.tile == n * n) {
            const Dome old = C.dome[0];
            C.dome[0] = C.dome[1]; C.dome[1] = C.dome[2]; C.dome[2] = old;
            C.tile = 0;
            news = C.flips++ % 4 == 0;
        }
    }
    Render_SetTarget(target);
    Render_SetView(view);
    Render_SetProjection(projection);
    Render_SetState(state);
    return news;
}

bool Clouds_Look(const CSky *s, CloudLook *out) {
    if (!C.ready || !Clouds_On(s)) return false;
    const int n = C.dome[2].size / TILE;
    out->blend = n > 0 ? (float)C.tile / (float)(n * n) : 1;
    for (int i = 0; i < 2; i++) { out->map[i] = C.dome[i].image; out->moved[i] = Vector2Subtract(C.at, C.dome[i].from); }
    out->height = fmaxf(s->clouds > 0 ? s->cloud_height : 9000, 100);
    return true;
}

void Clouds_DrawShadow(const CSky *s, Vector3 to_sun, Vector3 eye, RenderImage target, int w, int h, int x, int y, float place[4], float slope[2]) {
    place[3] = 0;
    if (!C.ready || s->clouds <= 0 || s->cloud_shadows <= 0 || to_sun.y <= 0.02f) return;
    float c[4][4] = { 0 };
    uniforms(s, to_sun, c);
    c[0][3] = 1;
    const float up = fmaxf(to_sun.y, 0.15f);
    slope[0] = c[3][0] = to_sun.x / up;
    slope[1] = c[3][1] = to_sun.z / up;
    draw(target, w, h, x, y, CLOUD_SHADOW, 0, 0, 1, 1, c);
    memcpy(place, (float[4]){ eye.x, eye.z, 1 / CLOUD_SHADOW_REACH, Clamp(s->cloud_shadows, 0, 1) }, 16);
}

void Clouds_Unload(void) {
    if (C.shader.id) Render_FreeShader(C.shader);
    Render_FreeImage(C.noise);
    for (int i = 0; i < 3; i++) Render_FreeImage(C.dome[i].image);
    memset(&C, 0, sizeof C);
}
