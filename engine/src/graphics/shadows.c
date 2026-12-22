// The sun's shadow map (shadows_internal.h)
#include "graphics/shadows_internal.h"
#include "graphics/local_shadows.h"
#include "engine/lighting.h"
#include "engine/shadows.h"
#include "engine/scene.h"
#include "engine/log.h"
#include <raymath.h>
#include <math.h>
#include <string.h>

#define REALTIME_SIZE 2048
#define BAKED_SIZE    4096

#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; };\n"
    "struct vs_out { float depth : TEXCOORD0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.pos = mul(mvp, float4(i.vertexPosition, 1.0)); o.depth = o.pos.z / o.pos.w * 0.5 + 0.5; return o; }\n";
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
static RenderImage  realtime_map, baked_map;
static Matrix       realtime_vp, baked_vp;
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
    if (!Lighting_Sun(&dir, &sun, NULL) || sun->shadows == SHADOWS_OFF || sun->shadow_strength <= 0 || !ready()) return;
    dir = Vector3Normalize(dir);
    bool baked = sun->shadow_mode == SHADOWS_BAKED;
    if (baked) {
        if (!baked_valid || bake_asked) {
            BoundingBox b = scene_box(world, c, terrain);
            Vector3 centre = Vector3Scale(Vector3Add(b.min, b.max), 0.5f);
            float r = Vector3Distance(b.min, b.max) * 0.5f;
            baked_vp = draw_map(target(&baked_map, BAKED_SIZE), BAKED_SIZE, dir, centre, r, r * 1.5f, world, c, terrain, eye, true);
            baked_valid = true;
            bake_asked = false;
            bakes++;
        }
        params[2] = 1.0f / BAKED_SIZE;
        params[3] = 0.04f;
    } else {
        float r = fmaxf(sun->shadow_distance, 10.0f) * 0.5f;
        realtime_vp = draw_map(target(&realtime_map, REALTIME_SIZE), REALTIME_SIZE, dir, eye, r, r * 4.0f, world, c, terrain, eye, false);
        params[2] = 1.0f / REALTIME_SIZE;
        params[3] = 0.02f + r * 0.0004f;
    }
    params[0] = sun->shadow_strength;
    params[1] = (float)sun->shadows;
    active = true;
    active_baked = baked;
}

void Shadows_Apply(RenderShader s, int loc_vp, int loc_params, int loc_map) {
    float off[4] = { 0 };
    Render_SetUniform(s, loc_params, active ? params : off, 16);
    if (!active) return;
    Matrix m = active_baked ? baked_vp : realtime_vp;
    float16 f = MatrixToFloatV(m);
    Render_SetUniform(s, loc_vp, f.v, 64);
    RenderImage map = active_baked ? baked_map : realtime_map;
    if (loc_map >= 0) Render_SetUniformImage(s, loc_map, map);
}

void Shadows_Unload(void) {
    LocalShadows_Unload();
    Render_FreeImage(realtime_map);
    Render_FreeImage(baked_map);
    realtime_map = baked_map = (RenderImage){ 0 };
    if (depth_shader.id) Render_FreeShader(depth_shader);
    if (inst_shader.id) Render_FreeShader(inst_shader);
    depth_shader = inst_shader = (RenderShader){ 0 };
    shader_failed = baked_valid = active = false;
}
