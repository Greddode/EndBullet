// Post-processing (postfx.h): the PostFx component, the scene's high-range image, and the
// passes: bright-pass and downsample, upsample (bloom), then one composite (exposure, bloom,
// tone mapping, vignette) into the real target. Every pass is a full-target quad through the
// batch with one shader, `mode` choosing the pass.
#include "engine/quality.h"
#include "postfx_internal.h"
#include "decals_internal.h"
#include "engine/hooks.h"
#include "engine/lighting.h"
#include "environment.h"
#include "engine/scene.h"
#include "engine/sky.h"
#include "engine/terrain.h"
#include "engine/log.h"
#include "engine/vfs.h"
#include "engine/voxel.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <raymath.h>
#include <string.h>

// ---------- The component ----------

static const char *tonemap_names[] = { "None", "Reinhard", "ACES", "Filmic" };
static const char *antialias_names[] = { "Auto", "None", "Edges", "Temporal" };

static const FieldInfo fields[] = {
    REFLECT_FIELD(CPostFx, enabled, FIELD_BOOL, .tooltip = "Off: as if this component were not here"),
    REFLECT_FIELD(CPostFx, exposure, FIELD_F32, .min = 0.05f, .max = 8, .step = 0.05f, .tooltip = "Brightness, before bloom and tone mapping"),
    REFLECT_FIELD(CPostFx, tonemap, FIELD_ENUM, .enum_names = tonemap_names, .enum_count = 4,
                  .tooltip = "How bright values are squeezed into the screen's range"),
    REFLECT_FIELD(CPostFx, antialiasing, FIELD_ENUM, .enum_names = antialias_names, .enum_count = 4,
                  .tooltip = "Smooth edges. Auto: Edges, none with a flat camera. Temporal puts several frames together: the smoothest, and calms flicker"),
    REFLECT_FIELD(CPostFx, bloom, FIELD_BOOL, .tooltip = "Bright things glow"),
    REFLECT_FIELD(CPostFx, bloom_threshold, FIELD_F32, .min = 0, .max = 4, .step = 0.05f, .visible_if = "bloom",
                  .tooltip = "How bright a pixel must be to glow"),
    REFLECT_FIELD(CPostFx, bloom_softness, FIELD_F32, .min = 0, .max = 1, .step = 0.05f, .visible_if = "bloom",
                  .tooltip = "How gently the glow fades in around the threshold"),
    REFLECT_FIELD(CPostFx, bloom_intensity, FIELD_F32, .min = 0, .max = 4, .step = 0.05f, .visible_if = "bloom"),
    REFLECT_FIELD(CPostFx, bloom_levels, FIELD_I32, .min = 1, .max = 6, .visible_if = "bloom",
                  .tooltip = "More levels, a wider glow"),
    REFLECT_FIELD(CPostFx, vignette, FIELD_BOOL, .tooltip = "Darker corners"),
    REFLECT_FIELD(CPostFx, vignette_intensity, FIELD_F32, .min = 0, .max = 1, .step = 0.02f, .visible_if = "vignette"),
    REFLECT_FIELD(CPostFx, vignette_smoothness, FIELD_F32, .min = 0, .max = 1, .step = 0.02f, .visible_if = "vignette",
                  .tooltip = "How far in the darkening reaches"),
    REFLECT_FIELD(CPostFx, fog, FIELD_BOOL, .tooltip = "Distance fog on terrain and models"),
    REFLECT_FIELD(CPostFx, fog_sky_color, FIELD_BOOL, .visible_if = "fog", .tooltip = "Use the Sky's colour"),
    REFLECT_FIELD(CPostFx, fog_color, FIELD_COLOR, .visible_if = "fog"),
    REFLECT_FIELD(CPostFx, fog_density, FIELD_F32, .min = 0, .max = 0.2f, .step = 0.0002f, .visible_if = "fog",
                  .tooltip = "Exponential: 0.001 is a light haze over a kilometre"),
    REFLECT_FIELD(CPostFx, fog_start, FIELD_F32, .min = 0, .max = 5000, .step = 1, .visible_if = "fog",
                  .tooltip = "Metres from the camera before the fog begins"),
    REFLECT_FIELD(CPostFx, occlusion, FIELD_BOOL, .tooltip = "Ambient occlusion: creases, corners and where things touch get darker"),
    REFLECT_FIELD(CPostFx, occlusion_radius, FIELD_F32, .min = 0.05f, .max = 10, .step = 0.05f, .visible_if = "occlusion",
                  .tooltip = "How far the darkening reaches, in metres"),
    REFLECT_FIELD(CPostFx, occlusion_intensity, FIELD_F32, .min = 0, .max = 4, .step = 0.05f, .visible_if = "occlusion"),
    REFLECT_FIELD(CPostFx, focus, FIELD_BOOL, .tooltip = "Depth of field: blurs what is nearer or farther than the focus"),
    REFLECT_FIELD(CPostFx, focus_on, FIELD_ENTITY, .visible_if = "focus", .tooltip = "Keeps this entity in focus (none: Focus distance)"),
    REFLECT_FIELD(CPostFx, focus_distance, FIELD_F32, .min = 0, .max = 5000, .step = 0.25f, .visible_if = "focus",
                  .tooltip = "Metres from the camera, when Focus on is empty"),
    REFLECT_FIELD(CPostFx, focus_range, FIELD_F32, .min = 0, .max = 1000, .step = 0.25f, .visible_if = "focus",
                  .tooltip = "Metres around the focus that stay sharp"),
    REFLECT_FIELD(CPostFx, focus_falloff, FIELD_F32, .min = 0.01f, .max = 1000, .step = 0.25f, .visible_if = "focus",
                  .tooltip = "Metres from the sharp part to the full blur"),
    REFLECT_FIELD(CPostFx, focus_blur, FIELD_F32, .min = 0, .max = 40, .step = 0.5f, .visible_if = "focus",
                  .tooltip = "The full blur, in pixels of a 1080-line picture"),
    REFLECT_FIELD(CPostFx, screen_reflections, FIELD_BOOL, .tooltip = "Smooth floors, water and metal reflect what is on the screen"),
    REFLECT_FIELD(CPostFx, reflection_reach, FIELD_F32, .min = 0.5f, .max = 500, .step = 0.5f, .visible_if = "screen_reflections",
                  .tooltip = "How far a reflected ray goes, in metres. Shorter is more exact"),
    REFLECT_FIELD(CPostFx, sun_rays, FIELD_BOOL, .tooltip = "Shafts of light from the Directional light, past what stands before it"),
    REFLECT_FIELD(CPostFx, sun_rays_intensity, FIELD_F32, .min = 0, .max = 4, .step = 0.05f, .visible_if = "sun_rays"),
    REFLECT_FIELD(CPostFx, sun_rays_length, FIELD_F32, .min = 0.05f, .max = 1, .step = 0.05f, .visible_if = "sun_rays"),
    REFLECT_FIELD(CPostFx, motion_blur, FIELD_BOOL, .tooltip = "Smears what moves, and everything when the camera turns"),
    REFLECT_FIELD(CPostFx, motion_blur_amount, FIELD_F32, .min = 0, .max = 1, .step = 0.05f, .visible_if = "motion_blur",
                  .tooltip = "How much of a frame's motion shows: 0.5 is like film"),
    REFLECT_FIELD(CPostFx, mist, FIELD_BOOL, .tooltip = "Volumetric fog: shafts of sunlight, cones of spot lights and glowing lamps in the air. MistVolumes need it on"),
    REFLECT_FIELD(CPostFx, mist_color, FIELD_COLOR, .visible_if = "mist"),
    REFLECT_FIELD(CPostFx, mist_density, FIELD_F32, .min = 0, .max = 2, .step = 0.002f, .visible_if = "mist",
                  .tooltip = "0.02 is a light mist, 0.2 leaves a few metres of sight. 0: only in MistVolumes"),
    REFLECT_FIELD(CPostFx, mist_light, FIELD_F32, .min = 0, .max = 10, .step = 0.05f, .visible_if = "mist", .tooltip = "How strongly the sun, the sky and lamps light it"),
    REFLECT_FIELD(CPostFx, mist_glow, FIELD_F32, .min = -0.9f, .max = 0.9f, .step = 0.02f, .visible_if = "mist",
                  .tooltip = "0 is lit the same from every side; higher is brighter when you look towards a light"),
    REFLECT_FIELD(CPostFx, mist_ground, FIELD_F32, .min = -10000, .max = 10000, .step = 0.1f, .visible_if = "mist", .tooltip = "The height it lies on"),
    REFLECT_FIELD(CPostFx, mist_height, FIELD_F32, .min = 0, .max = 1000, .step = 0.1f, .visible_if = "mist",
                  .tooltip = "Metres above that in which it thins out. 0: the same at every height"),
    REFLECT_FIELD(CPostFx, mist_distance, FIELD_F32, .min = 1, .max = 1000, .step = 1, .visible_if = "mist",
                  .tooltip = "How far from the camera it is drawn. Shorter is finer; use Fog for the distance"),
    REFLECT_FIELD(CPostFx, mist_patches, FIELD_F32, .min = 0, .max = 1, .step = 0.02f, .visible_if = "mist", .tooltip = "How uneven it is"),
    REFLECT_FIELD(CPostFx, mist_drift, FIELD_F32, .min = -20, .max = 20, .step = 0.05f, .visible_if = "mist", .tooltip = "Metres a second the patches move"),
    REFLECT_FIELD(CPostFx, auto_exposure, FIELD_BOOL, .tooltip = "Adapts like an eye: brighter in a dark cave, darker in the sun. Exposure still multiplies it"),
    REFLECT_FIELD(CPostFx, auto_exposure_level, FIELD_F32, .min = 0.02f, .max = 1, .step = 0.02f, .visible_if = "auto_exposure",
                  .tooltip = "The brightness the middle of the picture is brought to"),
    REFLECT_FIELD(CPostFx, auto_exposure_min, FIELD_F32, .min = 0.05f, .max = 1, .step = 0.05f, .visible_if = "auto_exposure", .tooltip = "The most it darkens: 0.5 is half as bright"),
    REFLECT_FIELD(CPostFx, auto_exposure_max, FIELD_F32, .min = 1, .max = 20, .step = 0.1f, .visible_if = "auto_exposure", .tooltip = "The most it brightens. Lower keeps the night dark"),
    REFLECT_FIELD(CPostFx, auto_exposure_speed, FIELD_F32, .min = 0.05f, .max = 20, .step = 0.05f, .visible_if = "auto_exposure",
                  .tooltip = "How fast it adapts. Getting used to light is quicker than getting used to the dark"),
    REFLECT_FIELD(CPostFx, lut, FIELD_ASSET, .tooltip = "Colour lookup table: a .cube file from a grading program, or a picture (256 x 16, 1024 x 32, 512 x 512)"),
    REFLECT_FIELD(CPostFx, lut_amount, FIELD_F32, .min = 0, .max = 1, .step = 0.02f, .drawer = "slider"),
    REFLECT_FIELD(CPostFx, flares, FIELD_BOOL, .tooltip = "Lens flares, from the sun and from Lights with a Flare"),
    REFLECT_FIELD(CPostFx, flares_intensity, FIELD_F32, .min = 0, .max = 4, .step = 0.05f, .visible_if = "flares"),
    REFLECT_FIELD(CPostFx, flares_ghosts, FIELD_F32, .min = 0, .max = 4, .step = 0.05f, .visible_if = "flares", .tooltip = "The discs and the ring across the picture"),
    REFLECT_FIELD(CPostFx, flares_streak, FIELD_F32, .min = 0, .max = 4, .step = 0.05f, .visible_if = "flares", .tooltip = "A line of light to both sides, as wide film lenses give"),
};

static const CPostFx defaults = {
    .enabled = true, .exposure = 1.0f, .tonemap = TONEMAP_ACES,
    .bloom = true, .bloom_threshold = 0.9f, .bloom_softness = 0.5f, .bloom_intensity = 0.4f, .bloom_levels = 5,
    .vignette = false, .vignette_intensity = 0.35f, .vignette_smoothness = 0.5f,
    .fog = false, .fog_sky_color = true, .fog_color = { 160, 180, 200, 255 }, .fog_density = 0.0012f, .fog_start = 0,
    .occlusion = false, .occlusion_radius = 0.6f, .occlusion_intensity = 1.0f,
    .focus = false, .focus_on = ENTITY_NULL, .focus_distance = 8, .focus_range = 4, .focus_falloff = 12, .focus_blur = 12,
    .screen_reflections = false, .reflection_reach = 30, .sun_rays = false, .sun_rays_intensity = 0.6f, .sun_rays_length = 0.7f,
    .motion_blur = false, .motion_blur_amount = 0.5f,
    .mist = false, .mist_color = { 235, 240, 245, 255 }, .mist_density = 0.03f, .mist_light = 1, .mist_glow = 0.5f, .mist_ground = 0, .mist_height = 10,
    .mist_distance = 80, .mist_patches = 0.3f, .mist_drift = 0.4f,
    .auto_exposure = false, .auto_exposure_level = 0.4f, .auto_exposure_min = 0.4f, .auto_exposure_max = 3, .auto_exposure_speed = 1.2f,
    .lut_amount = 1, .flares = false, .flares_intensity = 0.6f, .flares_ghosts = 1, .flares_streak = 0,
};

const TypeInfo CPostFxType = REFLECT_NAMED_TYPE(CPostFx, "PostFx", fields, &defaults,
                                                .tooltip = "Post-processing: exposure, tone mapping, bloom, vignette, ambient occlusion, depth of field, screen reflections, sun rays, motion blur, automatic exposure, a colour table, lens flares, mist and fog");

const CPostFx *PostFx_Find(const World *world) {
    if (!world) return NULL;
    ComponentId id = World_FindComponent(world, CPostFxType.name);
    if (id == COMPONENT_NONE) return NULL;
    // The main camera's own, else the first that is on. Not one of an area
    ComponentId area = World_FindComponent(world, CPostFxAreaType.name);
#define IN_AREA(e) (area != COMPONENT_NONE && World_Has(world, (e), area))
    Camera3D cam;
    Entity main = Scene_MainCamera(world, &cam);
    if (main != ENTITY_NULL && World_Has(world, main, id) && !IN_AREA(main)) {
        const CPostFx *p = World_GetRaw((World *)world, main, id);
        if (p && p->enabled) return p;
    }
    for (Query q = World_Query((World *)world, &id, 1); Query_Next(&q);) {
        const CPostFx *p = q.data[0];
        if (p->enabled && !IN_AREA(q.entity)) return p;
    }
#undef IN_AREA
    return NULL;
}

// ---------- The chain's component ----------

static const char *effect_names[] = { "Grade", "Blur", "Sharpen", "Pixelate", "Chromatic aberration", "Film grain", "Custom" };

static const FieldInfo effect_fields[] = {
    REFLECT_FIELD(CPostEffect, enabled, FIELD_BOOL, .tooltip = "Off: this pass is skipped"),
    REFLECT_FIELD(CPostEffect, kind, FIELD_ENUM, .enum_names = effect_names, .enum_count = POSTEFFECT_KINDS),
    REFLECT_FIELD(CPostEffect, order, FIELD_I32, .min = -100, .max = 100, .tooltip = "Lower runs first"),
    REFLECT_FIELD(CPostEffect, amount, FIELD_F32, .min = 0, .max = 1, .step = 0.02f, .tooltip = "How much of the effect replaces the picture"),
    REFLECT_FIELD(CPostEffect, radius, FIELD_F32, .min = 0, .max = 64, .step = 0.25f,
                  .tooltip = "Pixels: blur radius, pixel block, colour fringe or grain size"),
    REFLECT_FIELD(CPostEffect, saturation, FIELD_F32, .min = 0, .max = 3, .step = 0.02f, .visible_if = "kind==Grade"),
    REFLECT_FIELD(CPostEffect, contrast, FIELD_F32, .min = 0, .max = 3, .step = 0.02f, .visible_if = "kind==Grade"),
    REFLECT_FIELD(CPostEffect, brightness, FIELD_F32, .min = -1, .max = 1, .step = 0.02f, .visible_if = "kind==Grade"),
    REFLECT_FIELD(CPostEffect, tint, FIELD_COLOR, .visible_if = "kind==Grade"),
    REFLECT_FIELD(CPostEffect, shader, FIELD_ASSET, .visible_if = "kind==Custom",
                  .tooltip = "A shader file: float4 effect(float2 uv). Reloads when saved"),
    REFLECT_FIELD(CPostEffect, params, FIELD_VEC4, .visible_if = "kind==Custom", .tooltip = "p.x p.y p.z p.w in the shader"),
};

static const CPostEffect effect_defaults = {
    .enabled = true, .kind = POSTEFFECT_GRADE, .order = 0, .amount = 1.0f, .radius = 2.0f,
    .saturation = 1.0f, .contrast = 1.0f, .brightness = 0.0f, .tint = { 255, 255, 255, 255 },
    .params = { 0, 0, 0, 0 },
};

const TypeInfo CPostEffectType = REFLECT_NAMED_TYPE(CPostEffect, "PostEffect", effect_fields, &effect_defaults,
                                                    .tooltip = "One pass of the post-processing chain: grade, blur, sharpen, pixelate, chromatic aberration, grain or your own shader");

#define CHAIN_MAX 16

int PostFx_Chain(const World *world, Entity *out, int max) {
    if (!world || max <= 0) return 0;
    ComponentId id = World_FindComponent(world, CPostEffectType.name);
    if (id == COMPONENT_NONE) return 0;
    int n = 0;
    int order[CHAIN_MAX];
    if (max > CHAIN_MAX) max = CHAIN_MAX;
    for (Query q = World_Query((World *)world, &id, 1); Query_Next(&q);) {
        const CPostEffect *e = q.data[0];
        if (!e->enabled || PostFx_AreaWeight(world, q.entity) <= 0) continue;
        int at = n < max ? n : max;                 // (past max, the last ones in order win a place)
        while (at > 0 && (order[at - 1] > e->order || (order[at - 1] == e->order && out[at - 1] > q.entity))) at--;
        if (n >= max && at >= max) continue;
        int last = n < max ? n : max - 1;
        for (int i = last; i > at; i--) { out[i] = out[i - 1]; order[i] = order[i - 1]; }
        out[at] = q.entity;
        order[at] = e->order;
        if (n < max) n++;
    }
    return n;
}

bool PostFx_NeedsPasses(const CPostFx *p) {
    return p && (p->tonemap != TONEMAP_NONE || p->bloom || p->vignette || p->occlusion || p->focus || p->screen_reflections || p->sun_rays || p->motion_blur || p->mist || p->antialiasing > ANTIALIAS_NONE || p->auto_exposure || (p->lut[0] && p->lut_amount > 0) || p->flares || fabsf(p->exposure - 1.0f) > 1e-4f);
}

void PostFx_ApplyFog(const World *world) {
    static PostLook look;
    const CPostFx *p = postfx_look(world, &look) ? &look.fx : NULL;
    if (!p || !p->fog) { Terrain_SetFogStart(0); Voxel_SetFogExp(BLACK, 0, 0); return; }
    Color c = p->fog_color;
    const CSky *sky = Sky_Find(world);
    if (p->fog_sky_color && sky) c = Sky_Horizon(sky);
    Terrain_SetFog(c, p->fog_density);
    Terrain_SetFogStart(p->fog_start);
    Voxel_SetFogExp(c, p->fog_density, p->fog_start);
}

// The tone curves, one channel
float PostFx_Tonemap(int32_t kind, float x) {
    if (x < 0) x = 0;
    switch (kind) {
    case TONEMAP_REINHARD: return x * (1.0f + x / 16.0f) / (1.0f + x);        // white point 4
    case TONEMAP_ACES: {
        float v = (x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f);
        return v < 0 ? 0 : v > 1 ? 1 : v;
    }
    case TONEMAP_FILMIC: {
#define HABLE(t) ((((t) * (0.15f * (t) + 0.05f) + 0.004f) / ((t) * (0.15f * (t) + 0.5f) + 0.06f)) - 0.02f / 0.3f)
        float v = HABLE(x * 2.0f) / HABLE(11.2f);
#undef HABLE
        return v < 0 ? 0 : v > 1 ? 1 : v;
    }
    default: return x;
    }
}

// ---------- Shaders ----------
// One fragment shader, written once in HLSL's words; the GLSL build maps them. mode (texel.z):
// 0 bright-pass + downsample, 1 downsample, 2 upsample (tent), 3 composite.

#define BODY \
    "float3 tap(float2 uv, float2 o) { return S0(uv + o * texel.xy).rgb; }\n" \
    /* a table laid out as n squares side by side (blue), red across and green down each */ \
    "#define TABLED(S) float3 c = saturate(c0) * (n - 1.0); float b = min(floor(c.b), n - 2.0); float2 q = float2((c.r + 0.5) / n, (c.g + 0.5) / n); return lerp(S(float2((b + q.x) / n, q.y)).rgb, S(float2((b + 1.0 + q.x) / n, q.y)).rgb, c.b - b);\n" \
    "float3 tabled1(float3 c0, float n) { TABLED(S3) }\n" \
    "float3 tabled2(float3 c0, float n) { TABLED(S4) }\n" \
    /* the average of 4 x 4 pixels of a smaller image (brightness as a power of 2, times its weight; the weight) */ \
    "float2 average(float2 uv) { return (S0(uv + texel.xy).xy + S0(uv - texel.xy).xy + S0(uv + float2(texel.x, -texel.y)).xy + S0(uv + float2(-texel.x, texel.y)).xy) * 0.25; }\n" \
    "float eye() { return pC.y > 0.0 ? pow(max(S2(float2(0.5, 0.5)).r, 0.001), pC.y) : 1.0; }\n" \
    "float3 hable(float3 x) { return ((x * (0.15 * x + 0.05) + 0.004) / (x * (0.15 * x + 0.5) + 0.06)) - 0.02 / 0.3; }\n" \
    "float3 tonemap(float3 c, float k) {\n" \
    "    if (k < 0.5) return c;\n" \
    "    if (k < 1.5) return c * (1.0 + c / 16.0) / (1.0 + c);\n" \
    "    if (k < 2.5) return saturate((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14));\n" \
    "    return saturate(hable(c * 2.0) / hable(float3(11.2, 11.2, 11.2)));\n" \
    "}\n" \
    "float bright(float2 uv) { return dot(S0(uv).rgb, float3(0.299, 0.587, 0.114)); }\n" \
    /* Where brightness jumps between two rows (or columns), looks along them for the jump's two ends: near an end, a pixel takes */ \
    /* some of its neighbour across, up to half, as if the slanted edge were really there */ \
    "float4 edges(float2 uv) {\n" \
    "    float2 px = float2(texel.x, 0.0), py = float2(0.0, texel.y);\n" \
    "    float m = bright(uv), n = bright(uv + py), s = bright(uv - py), e = bright(uv + px), w = bright(uv - px);\n" \
    "    float hi = max(m, max(max(n, s), max(e, w))), lo = min(m, min(min(n, s), min(e, w))), range = hi - lo;\n" \
    "    if (range < max(0.04, hi * 0.125)) return S0(uv);\n" \
    "    float ne = bright(uv + px + py), nw = bright(uv - px + py), se = bright(uv + px - py), sw = bright(uv - px - py);\n" \
    "    float across = abs(nw + sw - 2.0 * w) + abs(n + s - 2.0 * m) * 2.0 + abs(ne + se - 2.0 * e);\n" \
    "    float along = abs(nw + ne - 2.0 * n) + abs(w + e - 2.0 * m) * 2.0 + abs(sw + se - 2.0 * s);\n" \
    "    bool flat_ = across >= along;\n"                          /* the edge runs left to right */ \
    "    float a = flat_ ? n : e, b = flat_ ? s : w; float2 to = flat_ ? py : px, walk = flat_ ? px : py;\n" \
    "    if (abs(b - m) > abs(a - m)) { a = b; to = -to; }\n" \
    "    float mid = (a + m) * 0.5, quarter = abs(a - m) * 0.25; float2 line_ = uv + to * 0.5;\n" \
    "    float back = 0.0, on = 0.0, db = 0.0, df = 0.0, step_ = 1.0; bool gb = true, gf = true;\n" \
    "    for (float i = 0.0; i < 11.0; i += 1.0) {\n" \
    "        if (gb) { back += step_; db = bright(line_ - walk * back) - mid; gb = abs(db) < quarter; }\n" \
    "        if (gf) { on += step_; df = bright(line_ + walk * on) - mid; gf = abs(df) < quarter; }\n" \
    "        if (!gb && !gf) break;\n" \
    "        if (i > 3.5) step_ = i > 7.5 ? 4.0 : 2.0;\n" \
    "    }\n" \
    "    float near = min(back, on), end = back < on ? db : df, shift = 0.0;\n" \
    "    if ((end < 0.0) != (m - mid < 0.0)) shift = 0.5 - near / (back + on);\n" \
    /* specks and thin lines: towards what is around */ \
    "    float around = ((n + s + e + w) * 2.0 + ne + nw + se + sw) / 12.0, speck = smoothstep(0.0, 1.0, saturate(abs(around - m) / range));\n" \
    "    return S0(uv + to * max(shift, speck * speck * 0.6));\n" \
    "}\n" \
    "float4 frag(float2 uv) {\n" \
    "    float mode = texel.z;\n" \
    "    if (mode < 1.5) {\n" \
    "        float3 c = (tap(uv, float2(-1.0, -1.0)) + tap(uv, float2(1.0, -1.0)) + tap(uv, float2(-1.0, 1.0)) + tap(uv, float2(1.0, 1.0))) * 0.25;\n" \
    "        if (mode < 0.5) {\n" \
    "            c *= eye();\n" \
    "            c = min(c, float3(20.0, 20.0, 20.0));\n" \
    "            float br = max(c.r, max(c.g, c.b));\n" \
    "            float knee = pA.x * pA.y + 0.0001;\n" \
    "            float soft = clamp(br - pA.x + knee, 0.0, 2.0 * knee);\n" \
    "            soft = soft * soft / (4.0 * knee + 0.0001);\n" \
    "            c = c * (max(soft, br - pA.x) / max(br, 0.0001));\n" \
    "        }\n" \
    "        return float4(c, 1.0);\n" \
    "    }\n" \
    "    if (mode < 2.5) {\n" \
    "        float3 c = tap(uv, float2(0.0, 0.0)) * 4.0\n" \
    "                 + (tap(uv, float2(-1.0, 0.0)) + tap(uv, float2(1.0, 0.0)) + tap(uv, float2(0.0, -1.0)) + tap(uv, float2(0.0, 1.0))) * 2.0\n" \
    "                 + tap(uv, float2(-1.0, -1.0)) + tap(uv, float2(1.0, -1.0)) + tap(uv, float2(-1.0, 1.0)) + tap(uv, float2(1.0, 1.0));\n" \
    "        return float4(c / 16.0, 0.0);\n" \
    "    }\n" \
    "    if (mode > 6.5) {\n"                     /* pA: the level wanted, least, most, how fast */ \
    "        float2 a = average(uv); float want = clamp(pA.x / exp2(a.x / max(a.y, 1e-4)), pA.y, pA.z), old = S2(float2(0.5, 0.5)).r;\n" \
    "        float t = pB.x > 0.5 ? 1.0 : 1.0 - exp(-pA.w * (want < old ? 2.5 : 1.0));\n" \
    "        float e = t > 0.999 ? want : exp2(lerp(log2(max(old, 0.001)), log2(want), t)); return float4(e, e, e, 1.0);\n" \
    "    }\n" \
    "    if (mode > 5.5) return float4(average(uv), 0.0, 1.0);\n" \
    "    if (mode > 4.5) {\n"                     /* the middle of the picture counts most */ \
    "        float sum = 0.0; float2 o = uv - 0.5;\n" \
    "        for (float y = -1.5; y < 2.0; y += 1.0) for (float x = -1.5; x < 2.0; x += 1.0)\n" \
    "            sum += log2(clamp(dot(S0(uv + float2(x, y) / 256.0).rgb, float3(0.299, 0.587, 0.114)), 0.015, 8.0));\n" \
    "        float w = 1.0 - 0.8 * saturate(dot(o, o) * 3.0); return float4(sum / 16.0 * w, w, 0.0, 1.0);\n" \
    "    }\n" \
    "    if (mode > 3.5) return edges(uv);\n" \
    "    float3 c = S0(uv).rgb * (pA.w * eye()) + S1(uv).rgb * (pA.z * pB.w);\n" \
    "    if (pC.x > 0.5) c += S5(uv).rgb;\n" \
    "    c = pC.w > 0.0 ? lerp(tonemap(c, pB.x), tonemap(c, pC.z), pC.w) : tonemap(c, pB.x);\n" \
    "    if (pD.y + pD.w > 0.0) {\n" \
    "        float3 s = saturate(c); c = s;\n" \
    "        if (pD.y > 0.0) c += (tabled1(s, pD.x) - s) * pD.y;\n" \
    "        if (pD.w > 0.0) c += (tabled2(s, pD.z) - s) * pD.w;\n" \
    "    }\n" \
    "    float d = length((uv - float2(0.5, 0.5)) * 2.0) * 0.70710678;\n" \
    "    c = c * (1.0 - pB.y * smoothstep(1.0 - max(pB.z, 0.01), 1.0, d));\n" \
    "    return float4(saturate(c), 1.0);\n" \
    "}\n"

#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float4 vertexColor : COLOR0; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float4 color : COLOR0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.uv = i.vertexTexCoord; o.color = i.vertexColor; o.pos = mul(mvp, float4(i.vertexPosition, 1.0)); return o; }\n";
static const char *FS =
    "cbuffer fs_params : register(b0) { float4 texel; float4 pA; float4 pB; float4 pC; float4 pD; };\n"
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "Texture2D bloomTex : register(t1); SamplerState bloomTex_smp : register(s1);\n"
    "float4 S0(float2 uv) { return texture0.SampleLevel(texture0_smp, uv, 0); }\n"
    "float4 S1(float2 uv) { return bloomTex.SampleLevel(bloomTex_smp, uv, 0); }\n"
    "Texture2D eyeTex : register(t2); SamplerState eyeTex_smp : register(s2);\n"
    "Texture2D lutTex : register(t3); SamplerState lutTex_smp : register(s3);\n"
    "Texture2D lut2Tex : register(t4); SamplerState lut2Tex_smp : register(s4);\n"
    "Texture2D flareTex : register(t5); SamplerState flareTex_smp : register(s5);\n"
    "float4 S2(float2 uv) { return eyeTex.SampleLevel(eyeTex_smp, uv, 0); }\n"
    "float4 S3(float2 uv) { return lutTex.SampleLevel(lutTex_smp, uv, 0); }\n"
    "float4 S4(float2 uv) { return lut2Tex.SampleLevel(lut2Tex_smp, uv, 0); }\n"
    "float4 S5(float2 uv) { return flareTex.SampleLevel(flareTex_smp, uv, 0); }\n"
    BODY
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
    "uniform sampler2D texture0; uniform sampler2D bloomTex; uniform sampler2D eyeTex; uniform sampler2D lutTex; uniform sampler2D lut2Tex; uniform sampler2D flareTex;\n"
    "uniform vec4 texel; uniform vec4 pA; uniform vec4 pB; uniform vec4 pC; uniform vec4 pD;\n#define lerp mix\n"
    "out vec4 finalColor;\n"
    "#define float2 vec2\n#define float3 vec3\n#define float4 vec4\n#define saturate(x) clamp(x, 0.0, 1.0)\n"
    "vec4 S0(vec2 uv) { return textureLod(texture0, uv, 0.0); }\n"
    "vec4 S1(vec2 uv) { return textureLod(bloomTex, uv, 0.0); }\n"
    "vec4 S2(vec2 uv) { return textureLod(eyeTex, uv, 0.0); }\n"
    "vec4 S3(vec2 uv) { return textureLod(lutTex, uv, 0.0); }\n"
    "vec4 S4(vec2 uv) { return textureLod(lut2Tex, uv, 0.0); }\n"
    "vec4 S5(vec2 uv) { return textureLod(flareTex, uv, 0.0); }\n"
    BODY
    "void main() { finalColor = frag(fragTexCoord) * fragColor; }\n";
#endif


// ---------- The chain: shaders ----------
// Every effect is one pass of one shader written in the same HLSL-words as above. The built-in
// kinds share one shader (texel.z = the kind); a Custom effect is the file's own `effect`
// function between this header and tail, so it runs unchanged on OpenGL and Direct3D.
//   texel.xy = one pixel in uv, texel.w = seconds; amount = pA.x; params = pC; S0(uv) = the picture

#define CH_HELPERS \
    "float luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }\n" \
    "float hash(float2 p) { return frac(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453); }\n" \
    "float4 S0c(float2 uv) { return S0(saturate(uv)); }\n"

#define CH_BUILTIN \
    "float4 effect(float2 uv) {\n" \
    "    float4 src = S0(uv);\n" \
    "    float3 c = src.rgb, o = c;\n" \
    "    float k = texel.z, r = pA.y;\n" \
    "    float2 px = texel.xy;\n" \
    "    if (k < 0.5) {\n" \
    "        float l = luma(c);\n" \
    "        o = lerp(float3(l, l, l), c, pA.z);\n" \
    "        o = (o - 0.5) * pA.w + 0.5;\n" \
    "        o = o * pB.yzw + pB.x;\n" \
    "    } else if (k < 1.5) {\n" \
    "        float3 sum = c; float wsum = 1.0;\n" \
    "        for (float i = 0.0; i < 24.0; i += 1.0) {\n" \
    "            float a = i * 2.39996323, d = sqrt((i + 0.5) / 24.0) * r;\n" \
    "            float wt = 1.0 - 0.5 * (d / max(r, 0.001));\n" \
    "            sum += S0c(uv + float2(cos(a), sin(a)) * d * px).rgb * wt; wsum += wt;\n" \
    "        }\n" \
    "        o = sum / wsum;\n" \
    "    } else if (k < 2.5) {\n" \
    "        float3 avg = (S0c(uv + float2(r, 0.0) * px).rgb + S0c(uv - float2(r, 0.0) * px).rgb\n" \
    "                    + S0c(uv + float2(0.0, r) * px).rgb + S0c(uv - float2(0.0, r) * px).rgb) * 0.25;\n" \
    "        o = c + (c - avg) * 2.0;\n" \
    "    } else if (k < 3.5) {\n" \
    "        float2 cell = px * max(r, 1.0);\n" \
    "        o = S0c((floor(uv / cell) + 0.5) * cell).rgb;\n" \
    "    } else if (k < 4.5) {\n" \
    "        float2 off = (uv - float2(0.5, 0.5)) * 2.0 * r * px;\n" \
    "        o = float3(S0c(uv + off).r, c.g, S0c(uv - off).b);\n" \
    "    } else {\n" \
    "        float2 cell = px * max(r, 1.0);\n" \
    "        float n = hash(floor(uv / cell) + float2(frac(texel.w), frac(texel.w * 1.7)));\n" \
    "        o = c + (n - 0.5) * 0.5;\n" \
    "    }\n" \
    "    return float4(lerp(c, o, pA.x), src.a);\n" \
    "}\n"

#if defined(RLC_HLSL)
static const char *CH_HEAD =
    "cbuffer fs_params : register(b0) { float4 texel; float4 pA; float4 pB; float4 pC; };\n"
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "float4 S0(float2 uv) { return texture0.SampleLevel(texture0_smp, uv, 0); }\n"
    "#define amount pA.x\n#define params pC\n"
    CH_HELPERS;
static const char *CH_DEPTH =
    "Texture2D dataDepth : register(t1); SamplerState dataDepth_smp : register(s1);\n"
    "float scene_depth(float2 uv) { return max(dataDepth.SampleLevel(dataDepth_smp, saturate(uv), 0).r, 0.0); }\n";
static const char *CH_TAIL =
    "struct ps_in { float2 uv : TEXCOORD0; float4 color : COLOR0; };\n"
    "float4 main(ps_in i) : SV_Target0 {\n"
    "    float4 o = effect(i.uv) * i.color;\n"
    "    if (pA.x + pB.x + pC.x + texel.x < -1e30) o = float4(0.0, 0.0, 0.0, 0.0);   // keeps every uniform alive\n"
    "    return o;\n"
    "}\n";
#else
static const char *CH_HEAD =
    "#version 330\n"
    "in vec2 fragTexCoord; in vec4 fragColor;\n"
    "uniform sampler2D texture0;\n"
    "uniform vec4 texel; uniform vec4 pA; uniform vec4 pB; uniform vec4 pC;\n"
    "out vec4 finalColor;\n"
    "#define float2 vec2\n#define float3 vec3\n#define float4 vec4\n#define saturate(x) clamp(x, 0.0, 1.0)\n"
    "#define frac fract\n#define lerp mix\n"
    "vec4 S0(vec2 uv) { return textureLod(texture0, uv, 0.0); }\n"
    "#define amount pA.x\n#define params pC\n"
    CH_HELPERS;
static const char *CH_DEPTH =
    "uniform sampler2D dataDepth;\n"
    "float scene_depth(vec2 uv) { return max(textureLod(dataDepth, saturate(uv), 0.0).r, 0.0); }\n";
static const char *CH_TAIL =
    "void main() {\n"
    "    finalColor = effect(fragTexCoord) * fragColor;\n"
    "    if (pA.x + pB.x + pC.x + texel.x < -1e30) finalColor = vec4(0.0);   // keeps every uniform alive\n"
    "}\n";
#endif

static const char *chain_vs(void) { return VS; }

const char *PostEffect_ShaderHelp(void) {
    return "A Custom effect is a text file (.postfx) that defines\n"
           "    float4 effect(float2 uv)\n"
           "and returns the new colour for the pixel at uv (0..1). Available:\n"
           "    S0(uv)       the picture so far (S0c clamps uv to the edges)\n"
           "    texel.xy     the size of one pixel in uv;  texel.w  seconds\n"
           "    scene_depth(uv)  metres from the camera (1000000: the sky; 0: first-person arms)\n"
           "    amount       the component's Amount;  params  its four numbers (float4)\n"
           "    luma(c), hash(uv), float2/float3/float4, lerp, frac, saturate\n"
           "Write it once: it is used as-is on OpenGL and Direct3D. Example:\n"
           "    float4 effect(float2 uv) { float4 c = S0(uv); float l = luma(c.rgb);\n"
           "        return float4(lerp(c.rgb, float3(l, l, l), amount), c.a); }\n";
}

typedef struct { RenderShader sh; int texel, pa, pb, pc, depth; } ChainShader;     // depth: -1 if it does not read it
typedef struct {
    char path[768];
    ChainShader cs;
    long mtime;
    double checked;
    bool failed;
    bool used;
} CustomShader;

#define CUSTOM_MAX 8
static ChainShader builtin_cs;
static bool builtin_failed;
static CustomShader custom[CUSTOM_MAX];
static char root_dir[512];

void PostFx_SetRoot(const char *root) {
    snprintf(root_dir, sizeof root_dir, "%s", root ? root : "");
}

static bool build(ChainShader *cs, const char *effect_src) {
    const char *depth = strstr(effect_src, "scene_depth") ? CH_DEPTH : "";
    size_t n = strlen(CH_HEAD) + strlen(depth) + strlen(effect_src) + strlen(CH_TAIL) + 8;
    char *fs = malloc(n);
    if (!fs) return false;
    snprintf(fs, n, "%s%s%s\n%s", CH_HEAD, depth, effect_src, CH_TAIL);
    cs->sh = Render_LoadShader(chain_vs(), fs);
    free(fs);
    if (!cs->sh.id) return false;
    cs->texel = Render_ShaderLocation(cs->sh, "texel");
    cs->pa = Render_ShaderLocation(cs->sh, "pA");
    cs->pb = Render_ShaderLocation(cs->sh, "pB");
    cs->pc = Render_ShaderLocation(cs->sh, "pC");
    cs->depth = depth[0] ? Render_ShaderLocation(cs->sh, "dataDepth") : -1;
    return true;
}

static ChainShader *builtin_shader(void) {
    if (!builtin_cs.sh.id && !builtin_failed) {
        if (!build(&builtin_cs, CH_BUILTIN)) { builtin_failed = true; Log_Error("PostFx: the effect shader did not build"); }
    }
    return builtin_cs.sh.id ? &builtin_cs : NULL;
}

// The Custom shader for a path, (re)built when the file is new or has changed
static ChainShader *custom_shader(const char *rel) {
    if (!rel[0]) return NULL;
    char full[768];
    snprintf(full, sizeof full, "%s%s%s", root_dir, root_dir[0] ? "/" : "", rel);
    CustomShader *slot = NULL, *free_slot = NULL;
    for (int i = 0; i < CUSTOM_MAX; i++) {
        if (custom[i].used && strcmp(custom[i].path, full) == 0) slot = &custom[i];
        else if (!custom[i].used && !free_slot) free_slot = &custom[i];
    }
    if (!slot) {
        if (!free_slot) {                                   // all taken: recycle the first
            free_slot = &custom[0];
            if (free_slot->cs.sh.id) Render_FreeShader(free_slot->cs.sh);
        }
        slot = free_slot;
        memset(slot, 0, sizeof *slot);
        snprintf(slot->path, sizeof slot->path, "%s", full);
        slot->used = true;
        slot->mtime = -1;
    }
    double now = GetTime();
    if (slot->mtime >= 0 && now - slot->checked < 0.5) return slot->cs.sh.id ? &slot->cs : NULL;
    slot->checked = now;
    long mt = VirtualFiles_ModTime(full);
    if (mt == slot->mtime) return slot->cs.sh.id ? &slot->cs : NULL;
    slot->mtime = mt;
    ChainShader fresh = { 0 };
    char *text = VirtualFiles_ReadText(full);
    bool ok = text && build(&fresh, text);
    if (!text) Log_Warning("PostEffect: cannot read the shader %s", rel);
    else if (!ok) Log_Error("PostEffect: the shader %s did not build (a Custom shader defines float4 effect(float2 uv))", rel);
    VirtualFiles_Free(text);
    if (ok) {                                               // (a broken edit keeps the last good one)
        if (slot->cs.sh.id) Render_FreeShader(slot->cs.sh);
        slot->cs = fresh;
    }
    return slot->cs.sh.id ? &slot->cs : NULL;
}

// ---------- State ----------

#define MAX_LEVELS 6

static struct {
    RenderShader shader;
    bool failed;
    int loc_texel, loc_pa, loc_pb, loc_pc, loc_pd, loc_bloom, loc_eye, loc_lut, loc_lut2, loc_flare;
    RenderImage meter[3], eye[2];       // automatic exposure: 64, 16 and 4 pixels a side, then what it came to, in turn
    int eye_at;
    const World *eye_world;             // NULL: it starts anew
    double eye_time;
    Matrix eye_view;
    RenderImage lut[2], flare;          // of this frame
    int lut_size[2];
    PostLook look;
    RenderImage scene;                  // the high-range image the 3D scene is drawn into
    int w, h;
    bool scene_hdr;
    RenderImage level[MAX_LEVELS];      // bloom: half size, quarter...
    int level_w[MAX_LEVELS], level_h[MAX_LEVELS];
    uint8_t blend_off, blend_add;
    // the frame in progress
    bool active;
    CPostFx fx;
    const World *world;
    RenderImage dest;
    RenderImage ping[2];               // the chain's two images (display range)
    int pw, ph;
    Entity chain[CHAIN_MAX];
    int chain_n;
    Matrix view, projection;
    RenderState state;
    // depth (postfx_depth.c): the camera the solid things were drawn with, and what was worked out
    bool have_camera, want_distance, have_distance;
    Matrix cam_view;
    Matrix last_view, last_projection;  // the frame before
    const World *last_world;            // NULL: there is none
    ModelCache *models;
    DepthFrame depth;
    RenderImage distance;
    bool temporal;                      // this frame is drawn a part of a pixel off, for DepthFx_Resolve
    Vector2 shift;                      // by how much (-1..1 is the whole picture)
    int frame;
    int behind_wanted;                  // frames the picture of the solid things is still kept for (PostFx_Behind)
    bool have_behind;
    RenderImage behind;
} P;

static bool ready(void) {
    if (!P.shader.id && !P.failed) {
        P.shader = Render_LoadShader(VS, FS);
        if (!P.shader.id) {
            P.failed = true;
            Log_Error("PostFx: the shader did not build; no post-processing");
        } else {
            P.loc_texel = Render_ShaderLocation(P.shader, "texel");
            P.loc_pa = Render_ShaderLocation(P.shader, "pA");
            P.loc_pb = Render_ShaderLocation(P.shader, "pB");
            P.loc_bloom = Render_ShaderLocation(P.shader, "bloomTex");
            P.loc_pc = Render_ShaderLocation(P.shader, "pC");
            P.loc_pd = Render_ShaderLocation(P.shader, "pD");
            P.loc_eye = Render_ShaderLocation(P.shader, "eyeTex");
            P.loc_lut = Render_ShaderLocation(P.shader, "lutTex");
            P.loc_lut2 = Render_ShaderLocation(P.shader, "lut2Tex");
            P.loc_flare = Render_ShaderLocation(P.shader, "flareTex");
            P.blend_off = Render_Blend((RenderBlend){ 0 });
            P.blend_add = Render_Blend((RenderBlend){ true, RENDER_ONE, RENDER_ONE, RENDER_ADD, RENDER_ONE, RENDER_ONE, RENDER_ADD });
        }
    }
    return P.shader.id != 0;
}

static void free_images(void) {
    Render_FreeImage(P.scene);
    P.scene = (RenderImage){ 0 };
    for (int i = 0; i < MAX_LEVELS; i++) {
        Render_FreeImage(P.level[i]);
        P.level[i] = (RenderImage){ 0 };
    }
    for (int i = 0; i < 2; i++) { Render_FreeImage(P.ping[i]); P.ping[i] = (RenderImage){ 0 }; }
    for (int i = 0; i < 3; i++) { Render_FreeImage(P.meter[i]); P.meter[i] = (RenderImage){ 0 }; }
    P.w = P.h = P.pw = P.ph = 0;
    DepthFx_FreeImages();
    postfx_flares_free_images();
}

static RenderImage make_target(int w, int h, RenderFormat f) {
    RenderImage t = Render_MakeTarget(w, h, f);
    if (t.id) {
        RenderSampling s = Render_GetSampling(t);
        s.min = s.mag = s.mip = RENDER_FILTER_LINEAR;
        Render_SetSampling(t, s);
    }
    return t;
}

// The scene image and bloom chain for a w x h target
static bool images(int w, int h) {
    if (P.scene.id && P.w == w && P.h == h) return true;
    free_images();
    bool hdr = Render_TargetFormatOk(RENDER_FORMAT_RGBA16F);
    RenderFormat f = hdr ? RENDER_FORMAT_RGBA16F : RENDER_FORMAT_RGBA8;
    P.scene = make_target(w, h, f);
    P.scene_hdr = hdr;
    if (!P.scene.id) return false;
    for (int i = 0; i < MAX_LEVELS; i++) {
        int lw = w >> (i + 1), lh = h >> (i + 1);
        if (lw < 2 || lh < 2) break;
        P.level[i] = make_target(lw, lh, f);
        P.level_w[i] = lw;
        P.level_h[i] = lh;
    }
    P.w = w;
    P.h = h;
    return true;
}

// ---------- Passes ----------

// A full-target quad of src through shader sh, with the state a pass needs
void postfx_quad(RenderShader sh, RenderImage src, uint8_t blend) { postfx_quad_in(sh, src, blend, (Rectangle){ 0 }); }

void postfx_quad_in(RenderShader sh, RenderImage src, uint8_t blend, Rectangle part) {
    int w, h;
    Render_TargetSize(&w, &h);
    RenderState st = Render_GetState();
    st.depth_test = st.depth_write = st.scissor = false;
    st.cull = RENDER_CULL_NONE;
    st.blend = blend;
    Render_SetState(st);
    Render_SetShift((RenderImage){ 0 }, 0, 0);          // (a pass fills its target to the edge)
    Render_SetBatchShader(sh);
    // Rows lie as they do in memory (a target is upside down in the image): v runs up
    if (part.width <= 0) part = (Rectangle){ 0, 0, (float)w, (float)h };
    float x0 = part.x, x1 = part.x + part.width, y1 = (float)h - part.y, y0 = y1 - part.height;
    RenderVertex v[6] = {
        { x0, y0, 0, 0, 1, 255, 255, 255, 255 }, { x0, y1, 0, 0, 0, 255, 255, 255, 255 }, { x1, y1, 0, 1, 0, 255, 255, 255, 255 },
        { x0, y0, 0, 0, 1, 255, 255, 255, 255 }, { x1, y1, 0, 1, 0, 255, 255, 255, 255 }, { x1, y0, 0, 1, 1, 255, 255, 255, 255 },
    };
    Render_Vertices(RENDER_TRIANGLES, src, v, 6);
    Render_Flush();
    Render_SetBatchShader((RenderShader){ 0 });
    if (P.active && P.temporal) Render_SetShift(P.scene, P.shift.x, P.shift.y);
}

// Fills the current target with src (and bloom: composite only), through mode
static bool as_is;                                     // pass 3 only copies
static void pass(RenderImage src, int src_w, int src_h, int mode, RenderImage bloom, uint8_t blend) {
    float texel[4] = { 1.0f / (float)src_w, 1.0f / (float)src_h, (float)mode, 0 };
    float pa[4] = { P.fx.bloom_threshold, P.fx.bloom_softness, P.fx.bloom_intensity, P.fx.exposure };
    float pb[4] = { (float)P.fx.tonemap, P.fx.vignette ? P.fx.vignette_intensity : 0.0f, P.fx.vignette_smoothness, P.fx.bloom ? 1.0f : 0.0f };
    Render_SetUniform(P.shader, P.loc_texel, texel, 16);
    float strong = mode < 5 && P.eye_world ? P.look.auto_strength : 0;
    float pc[4] = { P.flare.id ? 1.0f : 0.0f, strong, (float)P.look.tonemap2, P.look.tonemap_t };
    float pd[4] = { (float)P.lut_size[0], P.lut[0].id ? P.fx.lut_amount : 0, (float)P.lut_size[1], P.lut[1].id ? P.look.lut2_amount : 0 };
    if (mode == 7) {
        pa[0] = P.fx.auto_exposure_level; pa[1] = P.fx.auto_exposure_min; pa[2] = P.fx.auto_exposure_max;
        pa[3] = P.fx.auto_exposure_speed * fminf(GetFrameTime(), 0.25f);
        pb[0] = P.eye_world == P.world ? 0.0f : 1.0f;
    }
    if (as_is) { pa[3] = 1; pb[0] = pb[1] = pb[3] = 0; memset(pc, 0, sizeof pc); memset(pd, 0, sizeof pd); }
    Render_SetUniform(P.shader, P.loc_pa, pa, 16);
    Render_SetUniform(P.shader, P.loc_pb, pb, 16);
    Render_SetUniform(P.shader, P.loc_pc, pc, 16);
    Render_SetUniform(P.shader, P.loc_pd, pd, 16);
    const struct { int loc; RenderImage image; } maps[] = { { P.loc_bloom, bloom }, { P.loc_eye, P.eye[P.eye_at] }, { P.loc_lut, P.lut[0] }, { P.loc_lut2, P.lut[1] }, { P.loc_flare, P.flare } };
    for (int i = 0; i < 5; i++) if (maps[i].loc >= 0) Render_SetUniformImage(P.shader, maps[i].loc, maps[i].image.id ? maps[i].image : Render_WhiteImage());
    postfx_quad(P.shader, src, blend);
}

// How the picture's edges are smoothed: the setting, what the quality level allows, and what the camera is
static int smoothing(bool flat) {
    int most = Quality_Now()->antialiasing, a = P.fx.antialiasing;
    if (a == ANTIALIAS_AUTO) a = flat ? ANTIALIAS_NONE : ANTIALIAS_EDGES;
    if (a == ANTIALIAS_TEMPORAL && (most < 2 || flat)) a = ANTIALIAS_EDGES;
    return most < 1 ? ANTIALIAS_NONE : a;
}

static const CPostFx neutral = { .enabled = true, .exposure = 1.0f, .tonemap = TONEMAP_NONE };

static bool ping_images(int w, int h) {
    if (P.ping[0].id && P.ping[1].id && P.pw == w && P.ph == h) return true;
    for (int i = 0; i < 2; i++) { Render_FreeImage(P.ping[i]); P.ping[i] = make_target(w, h, RENDER_FORMAT_RGBA8); }
    P.pw = w; P.ph = h;
    return P.ping[0].id && P.ping[1].id;
}

static bool no_lens;
void PostFx_AllowLens(bool allow) { no_lens = !allow; }
size_t PostFx_ScratchBytes(void) { return DepthFx_ScratchBytes(); }

// The table of a colour lookup, or none
static RenderImage table(const char *path, float amount, int *size) {
    return path[0] && amount > 0 ? postfx_lut(root_dir, path, size) : (RenderImage){ 0 };
}

// Whether the picture goes on from the last frame's, and was not cut to another view
static bool follows(Matrix now, Matrix before) {
    Matrix a = MatrixInvert(now), b = MatrixInvert(before);
    float turn = a.m8 * b.m8 + a.m9 * b.m9 + a.m10 * b.m10;
    return turn > 0.8f && Vector3Distance((Vector3){ a.m12, a.m13, a.m14 }, (Vector3){ b.m12, b.m13, b.m14 }) < 10;
}

// Automatic exposure: the picture's brightness, down to one number that follows it. Leaves another target set
static void look_at_brightness(RenderImage scene) {
    static const int side[3] = { 64, 16, 4 };
    if (!P.scene_hdr) { P.eye_world = NULL; return; }
    for (int i = 0; i < 3; i++) if (!P.meter[i].id && !(P.meter[i] = make_target(side[i], side[i], RENDER_FORMAT_RGBA16F)).id) return;
    for (int i = 0; i < 2; i++) if (!P.eye[i].id) { P.eye[i] = Render_MakeTarget(1, 1, RENDER_FORMAT_RGBA16F); P.eye_world = NULL; if (!P.eye[i].id) return; }
    if (GetTime() - P.eye_time > 1 || (P.have_camera && !follows(P.cam_view, P.eye_view))) P.eye_world = NULL;      // switched off for a while, or a cut to another view
    P.eye_view = P.cam_view;
    P.eye_time = GetTime();
    Render_SetTarget(P.meter[0]);
    pass(scene, P.w, P.h, 5, (RenderImage){ 0 }, P.blend_off);
    for (int i = 1; i < 3; i++) {
        Render_SetTarget(P.meter[i]);
        pass(P.meter[i - 1], side[i - 1], side[i - 1], 6, (RenderImage){ 0 }, P.blend_off);
    }
    Render_SetTarget(P.eye[P.eye_at ^ 1]);
    pass(P.meter[2], 4, 4, 7, (RenderImage){ 0 }, P.blend_off);
    P.eye_at ^= 1;
    P.eye_world = P.world;
}

bool PostFx_Begin(const World *world) {
    P.active = false;
    const CPostFx *p = postfx_look(world, &P.look) ? &P.look.fx : NULL;
    const GraphicsQuality *q = Quality_Now();
    CPostFx plain;
    if (p) {                                           // without what the quality level leaves out
        plain = *p;
        plain.focus = p->focus && !no_lens && q->focus;
        plain.motion_blur = p->motion_blur && !no_lens && q->motion_blur;
        plain.bloom = p->bloom && q->bloom;
        plain.occlusion = p->occlusion && q->occlusion;
        plain.screen_reflections = p->screen_reflections && q->screen_reflections;
        plain.sun_rays = p->sun_rays && q->sun_rays;
        plain.mist = p->mist && q->mist;
        plain.flares = p->flares && q->flares;
        p = &plain;
    }
    if (!p || !p->screen_reflections) Environment_WantScreen(0, 0, 0);
    if (!p || (!p->motion_blur && p->antialiasing != ANTIALIAS_TEMPORAL)) P.last_world = NULL;
    P.chain_n = PostFx_Chain(world, P.chain, CHAIN_MAX);
    bool passes = PostFx_NeedsPasses(p) || (p && (P.look.tonemap_t > 0 || P.look.lut2_amount > 0));
    bool smaller = q->render_scale < 0.999f;
    bool behind = P.behind_wanted > 0;                 // glass, or someone's shader, reads the picture of the solid things
    if (behind) P.behind_wanted--;
    if (!passes && !P.chain_n && !smaller && !behind && !Decals_Any(world)) return false;
    if (!ready()) return false;
    P.dest = Render_Target();
    int tw, th;
    Render_TargetSize(&tw, &th);
    int sw = smaller ? (int)((float)tw * q->render_scale + 0.5f) : tw, sh = smaller ? (int)((float)th * q->render_scale + 0.5f) : th;
    if (sw < 4 || sh < 4 || !images(sw, sh)) return false;
    if (P.chain_n && !ping_images(tw, th)) P.chain_n = 0;
    P.fx = p ? *p : neutral;
    if (!passes) { P.fx.exposure = 1.0f; P.fx.tonemap = TONEMAP_NONE; P.fx.bloom = false; P.fx.vignette = false; }
    if (P.fx.bloom_levels < 1) P.fx.bloom_levels = 1;
    if (P.fx.bloom_levels > MAX_LEVELS) P.fx.bloom_levels = MAX_LEVELS;
    P.view = Render_View();
    P.projection = Render_Projection();
    P.state = Render_GetState();
    P.world = world;
    P.have_camera = P.have_distance = P.have_behind = false;
    P.depth = (DepthFrame){ .scene = P.scene, .w = P.w, .h = P.h, .format = P.scene_hdr ? RENDER_FORMAT_RGBA16F : RENDER_FORMAT_RGBA8 };
    // (whether the camera is flat shows only once it is set, so the shift is harmless there: under half a pixel, and smoothed as Edges)
    P.temporal = smoothing(false) == ANTIALIAS_TEMPORAL;
    P.lut[0] = table(P.fx.lut, P.fx.lut_amount, &P.lut_size[0]);
    P.lut[1] = table(P.look.lut2, P.look.lut2_amount, &P.lut_size[1]);
    P.flare = (RenderImage){ 0 };
    if (!P.fx.auto_exposure) { P.look.auto_strength = 0; P.eye_world = NULL; }
    P.want_distance = P.temporal || P.fx.flares || P.fx.focus || P.fx.screen_reflections || P.fx.sun_rays || P.fx.motion_blur || P.fx.mist;
    if (P.fx.screen_reflections) Environment_WantScreen(sw, sh, P.fx.reflection_reach);
    ComponentId eid = P.chain_n ? World_FindComponent(world, CPostEffectType.name) : COMPONENT_NONE;
    for (int i = 0; i < P.chain_n && !P.want_distance; i++) {
        const CPostEffect *e = World_GetRaw((World *)world, P.chain[i], eid);
        ChainShader *cs = e && e->kind == POSTEFFECT_CUSTOM ? custom_shader(e->shader) : NULL;
        P.want_distance = cs && cs->depth >= 0;
    }
    Render_SetTarget(P.scene);
    Render_Clear(BLACK);
    if (P.temporal) {                                  // eight places spread over a pixel (Halton 2, 3)
        static const float place[8][2] = { { 0.5f, 0.3333f }, { 0.25f, 0.6667f }, { 0.75f, 0.1111f }, { 0.125f, 0.4444f },
                                           { 0.625f, 0.7778f }, { 0.375f, 0.2222f }, { 0.875f, 0.5556f }, { 0.0625f, 0.8889f } };
        P.frame = (P.frame + 1) & 7;
        P.shift = (Vector2){ (place[P.frame][0] - 0.5f) * 2 / (float)P.w, (place[P.frame][1] - 0.5f) * 2 / (float)P.h };
        Render_SetShift(P.scene, P.shift.x, P.shift.y);
    }
    P.active = true;
    return true;
}

void PostFx_Solids(const World *world, ModelCache *models) {
    // (a reflection probe's picture or a thumbnail is not the frame's scene)
    if (!P.active || P.have_camera || world != P.world || Render_Target().id != P.scene.id) return;
    P.cam_view = Render_View();
    P.depth.projection = Render_Projection();
    P.have_camera = true;
    P.models = models;
    if (!P.fx.occlusion || P.fx.occlusion_intensity <= 0) return;
    RenderState st = Render_GetState();
    DepthFx_Occlusion(&P.depth, &P.fx);
    Render_SetTarget(P.scene);                         // goes on where it was, depth and all
    Render_SetView(P.cam_view);
    Render_SetProjection(P.depth.projection);
    Render_SetState(st);
}

// What reads the scene's depth in the middle of drawing it: the target, the camera and the state are as they were afterwards
#define ASIDE(work) do { \
        RenderState st_ = Render_GetState(); \
        Matrix view_ = Render_View(), projection_ = Render_Projection(); \
        P.depth.projection = projection_; \
        work; \
        Render_SetTarget(P.scene); \
        Render_SetView(view_); \
        Render_SetProjection(projection_); \
        Render_SetState(st_); \
    } while (0)

RenderImage postfx_distance_now(const World *world) {
    RenderImage d = { 0 };
    if (!P.active || world != P.world || Render_Target().id != P.scene.id) return d;
    ASIDE(d = DepthFx_Distance(&P.depth));
    return d;
}

RenderImage PostFx_Behind(void) {
    P.behind_wanted = 120;                             // frames: it is there from the next one, and does not come and go with every look away
    if (!P.active || !P.have_camera || Render_Target().id != P.scene.id) return (RenderImage){ 0 };
    if (!P.have_behind) {
        P.have_behind = true;
        ASIDE(P.behind = DepthFx_Behind(&P.depth));
    }
    return P.behind;
}

void PostFx_ViewModels(void) {
    if (!P.active || !P.have_camera || !P.want_distance || P.have_distance || Render_Target().id != P.scene.id) return;
    RenderState st = Render_GetState();
    Matrix view = Render_View(), projection = Render_Projection();
    P.distance = DepthFx_Distance(&P.depth);
    P.have_distance = P.distance.id != 0;
    Render_SetTarget(P.scene);
    Render_SetView(view);
    Render_SetProjection(projection);
    Render_SetState(st);
}

// How far the focus is: the entity's place along the camera's view, else the number
static float focus_distance(void) {
    if (P.fx.focus_on == ENTITY_NULL || !World_IsAlive(P.world, P.fx.focus_on)) return P.fx.focus_distance;
    float z = -Vector3Transform(Scene_WorldPosition(P.world, P.fx.focus_on), P.cam_view).z;
    return z > 0 ? z : P.fx.focus_distance;
}

static void sun_rays(RenderImage onto, Vector3 dir, const CLight *sun) {
    Vector3 color = Vector3Scale((Vector3){ sun->color.r, sun->color.g, sun->color.b }, fminf(sun->intensity, 4) / 255.0f);
    DepthFx_SunRays(&P.depth, &P.fx, onto, P.cam_view, Vector3Negate(Vector3Normalize(dir)), color);
}

static bool goes_on(void) { return P.last_world == P.world && follows(P.cam_view, P.last_view); }

// The passes that read the distance; returns the image that is now the scene
static RenderImage depth_passes(RenderImage scene) {
    const CPostFx *fx = &P.fx;
    Matrix vp = MatrixMultiply(P.cam_view, P.depth.projection);
    bool perspective = P.depth.projection.m11 != 0;
    if (fx->screen_reflections && perspective) DepthFx_Keep(&P.depth, vp);
    if (fx->mist) DepthFx_Mist(&P.depth, fx, P.cam_view, P.world);
    Vector3 dir = { 0 };
    const CLight *sun = NULL;
    bool rays = fx->sun_rays && perspective && Lighting_Sun(&dir, &sun, NULL);
    if (rays && P.temporal) { sun_rays(scene, dir, sun); rays = false; }     // (before, as they are added onto the picture that is kept)
    bool blur = fx->motion_blur && fx->motion_blur_amount > 0, moved = false;
    if (blur || (P.temporal && perspective)) {
        bool on = goes_on();
        Matrix before = MatrixMultiply(P.last_view, P.last_projection);
        if (on) moved = DepthFx_Velocity(&P.depth, P.cam_view, before, P.world, P.models);
        else scene_draw_moved(P.world, P.models, (RenderShader){ 0 }, vp, vp, true);
        P.last_view = P.cam_view;
        P.last_projection = P.depth.projection;
        P.last_world = P.world;
    }
    if (P.temporal && perspective) {
        RenderImage smooth = DepthFx_Resolve(&P.depth, scene, P.shift, moved);
        if (smooth.id) scene = smooth;
    }
    if (fx->focus && fx->focus_blur > 0) {
        RenderImage focused = DepthFx_Focus(&P.depth, fx, scene, focus_distance());
        if (focused.id) scene = focused;
    }
    if (rays) sun_rays(scene, dir, sun);
    if (blur && moved) {
        RenderImage smeared = DepthFx_Motion(&P.depth, fx, scene);
        if (smeared.id) scene = smeared;
    }
    return scene;
}

// src into the current target unchanged
static void copy_pass(RenderImage src) {
    as_is = true;
    pass(src, P.w, P.h, 3, (RenderImage){ 0 }, P.blend_off);
    as_is = false;
}

// One effect: src into the current target
static void effect_pass(RenderImage src, const CPostEffect *e, float weight) {
    ChainShader *cs = e->kind == POSTEFFECT_CUSTOM ? custom_shader(e->shader) : builtin_shader();
    if (!cs) {                                         // no shader: the picture passes through
        copy_pass(src);
        return;
    }
    float texel[4] = { 1.0f / (float)P.pw, 1.0f / (float)P.ph, (float)e->kind, (float)fmod(GetTime(), 1000.0) };
    float amount = Clamp(e->amount, 0, 1) * weight;
    float pa[4] = { amount, e->radius, e->saturation, e->contrast };
    float pb[4] = { e->brightness, e->tint.r / 255.0f, e->tint.g / 255.0f, e->tint.b / 255.0f };
    float pc[4] = { e->params[0], e->params[1], e->params[2], e->params[3] };
    Render_SetUniform(cs->sh, cs->texel, texel, 16);
    Render_SetUniform(cs->sh, cs->pa, pa, 16);
    Render_SetUniform(cs->sh, cs->pb, pb, 16);
    Render_SetUniform(cs->sh, cs->pc, pc, 16);
    if (cs->depth >= 0) Render_SetUniformImage(cs->sh, cs->depth, P.have_distance ? P.distance : Render_WhiteImage());
    postfx_quad(cs->sh, src, P.blend_off);
}

void PostFx_End(void) {
    Hooks_RunDrawNow(DRAW_BEFORE_POST);                 // (also with no post-processing: the same place in the frame)
    if (!P.active) { DepthFx_EndFrame(); Hooks_RunDrawNow(DRAW_AFTER_POST); return; }
    P.active = false;
    Render_Flush();
    Render_SetShift((RenderImage){ 0 }, 0, 0);
    RenderImage scene = P.scene;
    if (P.want_distance && P.have_camera) {
        if (P.have_distance) DepthFx_MaskViewModels(&P.depth);        // the depth was cleared for them
        else {
            P.distance = DepthFx_Distance(&P.depth);
            P.have_distance = P.distance.id != 0;
        }
        if (P.have_distance) scene = depth_passes(scene);
        if (P.have_distance && P.fx.flares) P.flare = postfx_flares(&P.depth, &P.fx, P.distance, P.cam_view, P.world);
    }
    if (P.fx.auto_exposure) look_at_brightness(scene);
    int levels = 0;
    while (levels < P.fx.bloom_levels && P.level[levels].id) levels++;
    RenderImage bloom = { 0 };
    if (P.fx.bloom && levels > 0) {
        for (int i = 0; i < levels; i++) {                      // down: bright-pass first
            Render_SetTarget(P.level[i]);
            if (i == 0) pass(scene, P.w, P.h, 0, (RenderImage){ 0 }, P.blend_off);
            else pass(P.level[i - 1], P.level_w[i - 1], P.level_h[i - 1], 1, (RenderImage){ 0 }, P.blend_off);
        }
        for (int i = levels - 1; i > 0; i--) {                  // up: each level adds to the one above
            Render_SetTarget(P.level[i - 1]);
            pass(P.level[i], P.level_w[i], P.level_h[i], 2, (RenderImage){ 0 }, P.blend_add);
        }
        bloom = P.level[0];
    }
    // The composite goes to the real target, or into the chain's first image
    ComponentId eid = World_FindComponent(P.world, CPostEffectType.name);
    int n = eid == COMPONENT_NONE ? 0 : P.chain_n;
    int tw, th, at = 0;
    Render_SetTarget(P.dest);
    Render_TargetSize(&tw, &th);
    bool flat = P.have_camera ? P.depth.projection.m11 == 0 : true;
    int smooth = smoothing(flat);
    bool edges = (smooth == ANTIALIAS_EDGES || (smooth == ANTIALIAS_TEMPORAL && !P.have_distance)) && ping_images(tw, th);
    Render_SetTarget(n || edges ? P.ping[0] : P.dest);
    Render_ClearDepth();
    pass(scene, P.w, P.h, 3, bloom, P.blend_off);
    if (edges) {
        Render_SetTarget(n ? P.ping[1] : P.dest);
        Render_ClearDepth();
        pass(P.ping[0], tw, th, 4, (RenderImage){ 0 }, P.blend_off);
        at = 1;
    }
    for (int i = 0; i < n; i++, at ^= 1) {
        const CPostEffect *e = World_GetRaw((World *)P.world, P.chain[i], eid);
        bool last = i == n - 1;
        Render_SetTarget(last ? P.dest : P.ping[at ^ 1]);
        if (last) Render_ClearDepth();
        if (e) effect_pass(P.ping[at], e, PostFx_AreaWeight(P.world, P.chain[i]));
        else copy_pass(P.ping[at]);
    }
    Render_SetView(P.view);
    Render_SetProjection(P.projection);
    Render_SetState(P.state);
    if (P.have_camera) {                               // hooks draw with the scene's camera
        Render_SetView(P.cam_view);
        Render_SetProjection(P.depth.projection);
    }
    DepthFx_EndFrame();
    Hooks_RunDrawNow(DRAW_AFTER_POST);
    Render_SetView(P.view);
    Render_SetProjection(P.projection);
}

void PostFx_Unload(void) {
    Decals_Unload();
    P.active = false;
    P.last_world = NULL;
    free_images();
    DepthFx_Unload();
    mist_unload();
    postfx_lut_unload();
    postfx_flares_unload();
    for (int i = 0; i < 2; i++) { Render_FreeImage(P.eye[i]); P.eye[i] = (RenderImage){ 0 }; }
    P.eye_world = NULL;
    if (P.shader.id) Render_FreeShader(P.shader);
    P.shader = (RenderShader){ 0 };
    P.failed = false;
    if (builtin_cs.sh.id) Render_FreeShader(builtin_cs.sh);
    builtin_cs = (ChainShader){ 0 };
    builtin_failed = false;
    for (int i = 0; i < CUSTOM_MAX; i++) {
        if (custom[i].cs.sh.id) Render_FreeShader(custom[i].cs.sh);
        custom[i] = (CustomShader){ 0 };
    }
}
