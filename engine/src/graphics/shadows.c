// The sun's shadow map (shadows_internal.h)
#include "graphics/shadows_internal.h"
#include "graphics/local_shadows.h"
#include "engine/lighting.h"
#include "engine/shadows.h"
#include "engine/quality.h"
#include "engine/hooks.h"
#include "engine/scene.h"
#include "engine/log.h"
#include <raymath.h>
#include <math.h>
#include <string.h>

#define MAX_CASCADES  3
#define BAKED_SIZE    4096          // at most; twice a realtime map (quality.h says how big those are)

#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; };\n"
    "struct vs_out { float depth : TEXCOORD0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.pos = mul(mvp, float4(i.vertexPosition, 1.0)); o.depth = o.pos.z / o.pos.w; return o; }\n";
static const char *FS =
    "struct ps_in { float depth : TEXCOORD0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return float4(i.depth, 0.0, 0.0, 1.0); }\n";
#else
static const char *VS =
    "#version 330\n"
    "in vec3 vertexPosition; uniform mat4 mvp; out float depth;\n"
    "void main() { gl_Position = mvp * vec4(vertexPosition, 1.0); depth = gl_Position.z / gl_Position.w * 0.5 + 0.5; }\n";
static const char *FS =
    "#version 330\n"
    "in float depth; out vec4 finalColor;\n"
    "void main() { finalColor = vec4(depth, 0.0, 0.0, 1.0); }\n";
#endif

static RenderShader depth_shader, inst_shader;
static bool         shader_failed;
static RenderImage  realtime_map[MAX_CASCADES], baked_map;
static int          realtime_size[MAX_CASCADES], baked_size;
static Matrix       realtime_vp[MAX_CASCADES], baked_vp;
static int          cascades = 1;             // maps in use this frame
static float        splits[MAX_CASCADES];     // metres from the camera where each one ends
static float        offset_scale[MAX_CASCADES];
static bool         baked_valid, bake_asked;
static bool         active;           // this frame has a map
static bool         active_baked;
static float        params[4];        // strength, kind (0 off, 1 hard, 2 soft), texel, normal offset
static int          bakes;

void Shadows_Bake(void) { bake_asked = true; }
int  Shadows_BakeCount(void) { return bakes; }
void Shadows_Off(void) { active = false; }

static bool ready(void) {
    if (!depth_shader.id && !shader_failed) {
        depth_shader = Render_LoadShader(VS, FS);
        inst_shader = Scene_LoadDepthInstanced(false);        // (without it, scatter casts no shadow)
        shader_failed = !depth_shader.id;
        if (shader_failed) Log_Error("Shadows: the depth shader did not build; no shadows");
    }
    return depth_shader.id != 0;
}

static RenderImage target(RenderImage *img, int size) {
    if (!img->id) {
        RenderFormat f = Render_TargetFormatOk(RENDER_FORMAT_R32F) ? RENDER_FORMAT_R32F : RENDER_FORMAT_RGBA8;
        *img = Render_MakeTarget(size, size, f);
    }
    return *img;
}

// Draws the casters into map from the sun's side, over a box of half-width r around centre
static Matrix draw_map(RenderImage map, int size, Vector3 dir, Vector3 centre, float r, float depth,
                       const World *world, ModelCache *c, Terrain *terrain, Vector3 eye, bool whole) {
    Vector3 up = fabsf(dir.y) > 0.95f ? (Vector3){ 1, 0, 0 } : (Vector3){ 0, 1, 0 };
    Matrix view = MatrixLookAt(Vector3Subtract(centre, Vector3Scale(dir, depth)), centre, up);
    // Snap the centre to whole texels, so the shadows don't shimmer as the camera moves
    Vector3 lc = Vector3Transform(centre, view);
    float texel = 2.0f * r / (float)size;
    Matrix snap = MatrixTranslate(-(lc.x - floorf(lc.x / texel) * texel), -(lc.y - floorf(lc.y / texel) * texel), 0);
    view = MatrixMultiply(view, snap);
    Matrix proj = MatrixOrtho(-r, r, -r, r, 0.1, depth * 2.0);

    RenderImage old_target = Render_Target();
    Matrix old_view = Render_View(), old_proj = Render_Projection();
    RenderState old_state = Render_GetState(), st = old_state;
    Render_SetTarget(map);
    Render_Clear(WHITE);
    Render_SetView(view);
    Render_SetProjection(proj);
    st.depth_test = st.depth_write = true;
    st.cull = RENDER_CULL_NONE;
    Render_SetState(st);
    if (terrain) Terrain_DrawWith(terrain, eye, depth_shader);
    if (world && c) Scene_DrawWith(world, c, depth_shader, inst_shader, whole ? (Vector3){ NAN, NAN, NAN } : eye);
    Hooks_RunDraw(DRAW_SHADOW_PASS, view, proj, Vector3Subtract(centre, Vector3Scale(dir, depth)), true, depth_shader.id);
    Render_SetState(old_state);
    Render_SetTarget(old_target);
    Render_SetView(old_view);
    Render_SetProjection(old_proj);
    return MatrixMultiply(view, proj);
}

// The whole scene's extent: the terrain and every model
static BoundingBox scene_box(const World *world, ModelCache *c, Terrain *terrain) {
    BoundingBox b = { { 1e30f, 1e30f, 1e30f }, { -1e30f, -1e30f, -1e30f } };
    if (terrain) {
        float s = Terrain_Size(terrain);
        b.min = (Vector3){ 0, -200, 0 };
        b.max = (Vector3){ s, 800, s };
    }
    ComponentId mid = world ? World_FindComponent(world, "Model") : COMPONENT_NONE;
    if (mid != COMPONENT_NONE)
        for (Query q = World_Query((World *)world, &mid, 1); Query_Next(&q);) {
            BoundingBox e = Scene_EntityBounds(world, c, q.entity);
            b.min = Vector3Min(b.min, e.min);
            b.max = Vector3Max(b.max, e.max);
        }
    if (b.min.x > b.max.x) b = (BoundingBox){ { -50, -50, -50 }, { 50, 50, 50 } };
    return b;
}

void Shadows_Render(const World *world, ModelCache *c, Terrain *terrain, Vector3 eye) {
    Vector3 dir;
    const CLight *sun;
    active = false;
    const GraphicsQuality *q = Quality_Now();
    if (q->shadow_cascades < 1 || !Lighting_Sun(&dir, &sun, NULL) || sun->shadows == SHADOWS_OFF || sun->shadow_strength <= 0 || !ready()) return;
    dir = Vector3Normalize(dir);
    bool baked = sun->shadow_mode == SHADOWS_BAKED;
    if (baked) {
        int size = q->shadow_size * 2 < BAKED_SIZE ? q->shadow_size * 2 : BAKED_SIZE;
        if (baked_size != size) { Render_FreeImage(baked_map); baked_map = (RenderImage){ 0 }; baked_size = size; baked_valid = false; }
        if (!baked_valid || bake_asked) {
            BoundingBox b = scene_box(world, c, terrain);
            Vector3 centre = Vector3Scale(Vector3Add(b.min, b.max), 0.5f);
            float r = Vector3Distance(b.min, b.max) * 0.5f;
            baked_vp = draw_map(target(&baked_map, size), size, dir, centre, r, r * 1.5f, world, c, terrain, eye, true);
            baked_valid = true;
            bake_asked = false;
            bakes++;
        }
        params[2] = 1.0f / (float)size;
        params[3] = 0.04f;
        cascades = 1;
        offset_scale[0] = 1;
    } else {
        float r = fmaxf(sun->shadow_distance * q->shadow_distance, 10.0f) * 0.5f;
        cascades = sun->shadow_cascades < 1 ? 1 : sun->shadow_cascades > MAX_CASCADES ? MAX_CASCADES : sun->shadow_cascades;
        if (cascades > q->shadow_cascades) cascades = q->shadow_cascades;
        // Each map covers more ground than the one before: 1 map = all of r; 2 = r * 0.3, r; 3 = r * 0.12, r * 0.38, r
        static const float share[MAX_CASCADES][MAX_CASCADES] = { { 1, 0, 0 }, { 0.3f, 1, 0 }, { 0.12f, 0.38f, 1 } };
        int size = q->shadow_size;
        for (int i = 0; i < cascades; i++) {
            float ri = r * share[cascades - 1][i];
            if (realtime_size[i] != size) { Render_FreeImage(realtime_map[i]); realtime_map[i] = (RenderImage){ 0 }; realtime_size[i] = size; }
            realtime_vp[i] = draw_map(target(&realtime_map[i], size), size, dir, eye, ri, ri * 4.0f, world, c, terrain, eye, false);
            splits[i] = ri * 0.95f;                  // inside the box, not at its edge
            offset_scale[i] = ri / (r * share[cascades - 1][0]);
        }
        for (int i = cascades; i < MAX_CASCADES; i++) { Render_FreeImage(realtime_map[i]); realtime_map[i] = (RenderImage){ 0 }; realtime_size[i] = 0; }
        params[2] = 1.0f / (float)size;
        params[3] = 0.02f + r * share[cascades - 1][0] * 0.0004f * fmaxf(1, 2048.0f / (float)size);
    }
    params[0] = sun->shadow_strength;
    params[1] = (float)sun->shadows;
    active = true;
    active_baked = baked;
}

void Shadows_Apply(RenderShader s, const LightingLocs *l) {
    float off[4] = { 0 };
    Render_SetUniform(s, l->shadow, active ? params : off, 16);
    if (!active) return;
    float vp[MAX_CASCADES * 16] = { 0 };
    int n = active_baked ? 1 : cascades;
    for (int i = 0; i < n; i++) memcpy(vp + i * 16, MatrixToFloatV(active_baked ? baked_vp : realtime_vp[i]).v, 64);
    Render_SetUniform(s, l->shadow_vp, vp, (int)sizeof vp);
    float cas[4] = { (float)n, splits[0], splits[1], splits[2] }, scale[4] = { 0, offset_scale[1], offset_scale[2], 0 };
    if (active_baked) cas[1] = cas[2] = cas[3] = 1e30f;
    Render_SetUniform(s, l->cascade, cas, 16);
    Render_SetUniform(s, l->cascade_b, scale, 16);
    RenderImage m0 = active_baked ? baked_map : realtime_map[0];
    if (l->shadow_map >= 0) Render_SetUniformImage(s, l->shadow_map, m0);
    if (l->shadow_map1 >= 0) Render_SetUniformImage(s, l->shadow_map1, n > 1 ? realtime_map[1] : m0);     // (unused maps stand in)
    if (l->shadow_map2 >= 0) Render_SetUniformImage(s, l->shadow_map2, n > 2 ? realtime_map[2] : m0);
}

void Shadows_Unload(void) {
    LocalShadows_Unload();
    Environment_Unload();
    for (int i = 0; i < MAX_CASCADES; i++) { Render_FreeImage(realtime_map[i]); realtime_map[i] = (RenderImage){ 0 }; realtime_size[i] = 0; }
    Render_FreeImage(baked_map);
    baked_map = (RenderImage){ 0 };
    if (depth_shader.id) Render_FreeShader(depth_shader);
    if (inst_shader.id) Render_FreeShader(inst_shader);
    depth_shader = inst_shader = (RenderShader){ 0 };
    shader_failed = baked_valid = active = false;
}
