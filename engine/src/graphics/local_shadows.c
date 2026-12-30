// Shadows of point and spot lights (local_shadows.h)
#include "graphics/local_shadows.h"
#include "graphics/lighting_internal.h"
#include "graphics/shadows_internal.h"
#include "engine/log.h"
#include "engine/quality.h"
#include "engine/hooks.h"
#include <raymath.h>
#include <math.h>
#include <string.h>

#define ATLAS 2048
#define TILE  512          // ATLAS / 4: the shaders (lighting.c) know the 4 x 4 layout

#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; };\n"
    "struct vs_out { float depth : TEXCOORD0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.pos = mul(mvp, float4(i.vertexPosition, 1.0)); o.depth = o.pos.w * 0.01; return o; }\n";
static const char *FS =
    "struct ps_in { float depth : TEXCOORD0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return float4(i.depth, 0.0, 0.0, 1.0); }\n";
#else
static const char *VS =
    "#version 330\n"
    "in vec3 vertexPosition; uniform mat4 mvp; out float depth;\n"
    "void main() { gl_Position = mvp * vec4(vertexPosition, 1.0); depth = gl_Position.w * 0.01; }\n";
static const char *FS =
    "#version 330\n"
    "in float depth; out vec4 finalColor;\n"
    "void main() { finalColor = vec4(depth, 0.0, 0.0, 1.0); }\n";
#endif

static RenderShader depth_shader, inst_shader;
static bool         shader_failed;
static RenderImage  atlas;
static float16      vps[LOCAL_SHADOW_TILES];
static int          used, active_tiles;

static bool ready(void) {
    if (!depth_shader.id && !shader_failed) {
        depth_shader = Render_LoadShader(VS, FS);
        inst_shader = Scene_LoadDepthInstanced(true);         // (without it, scatter casts no shadow)
        shader_failed = !depth_shader.id;
        if (shader_failed) Log_Error("Shadows: the point-light depth shader did not build; no point-light shadows");
    }
    if (depth_shader.id && !atlas.id) {
        RenderFormat f = Render_TargetFormatOk(RENDER_FORMAT_R32F) ? RENDER_FORMAT_R32F : RENDER_FORMAT_RGBA8;
        atlas = Render_MakeTarget(ATLAS, ATLAS, f);
    }
    return depth_shader.id && atlas.id;
}

void LocalShadows_Off(void) {
    active_tiles = 0;
    for (int i = 0; i < Lighting_Count(); i++) Lighting_SetShadowTile(i, -1);
}

int LocalShadows_Used(void) { return used; }

// The cube's faces: +X -X +Y -Y +Z -Z
static const Vector3 FACE_DIR[6] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
static const Vector3 FACE_UP[6]  = { { 0, 1, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 0, 0, 1 }, { 0, 1, 0 }, { 0, 1, 0 } };

static void draw_tile(int tile, Matrix view, Matrix proj, const World *world, ModelCache *c, Terrain *terrain, Vector3 eye) {
    int col = tile % 4, row = tile / 4;
    float cx = -0.75f + 0.5f * (float)col, cy = -0.75f + 0.5f * (float)row;
    Matrix to_tile = MatrixMultiply(MatrixScale(0.25f, 0.25f, 1.0f), MatrixTranslate(cx, cy, 0));
    vps[tile] = MatrixToFloatV(MatrixMultiply(view, proj));
    Render_SetView(view);
    Render_SetProjection(MatrixMultiply(proj, to_tile));
    RenderState st = Render_GetState();
    st.scissor = true;
    st.sx = col * TILE;
    st.sy = (int)((1.0f - (cy + 0.25f)) * 0.5f * ATLAS + 0.5f);
    st.sw = st.sh = TILE;
    Render_SetState(st);
    if (terrain) Terrain_DrawWith(terrain, eye, depth_shader);
    if (world && c) Scene_DrawWith(world, c, depth_shader, inst_shader, eye);
    Matrix lv = MatrixInvert(view);
    Hooks_RunDraw(DRAW_SHADOW_PASS, view, Render_Projection(), (Vector3){ lv.m12, lv.m13, lv.m14 }, true, depth_shader.id);
}

void LocalShadows_Render(const World *world, ModelCache *c, Terrain *terrain, Vector3 eye) {
    LocalShadows_Off();
    used = 0;
    int want[LIGHT_MAX], n_want = 0;
    for (int i = 0; i < Lighting_Count(); i++) {
        LocalLight l;
        if (Lighting_Local(i, &l) && l.wanted) want[n_want++] = i;
    }
    for (int i = 1; i < n_want; i++) {                             // the nearest first
        LocalLight a, b;
        int k = want[i], j = i;
        Lighting_Local(k, &a);
        for (; j > 0 && Lighting_Local(want[j - 1], &b) && b.dist > a.dist; j--) want[j] = want[j - 1];
        want[j] = k;
    }
    int tiles = Quality_Now()->lamp_shadows < LOCAL_SHADOW_TILES ? Quality_Now()->lamp_shadows : LOCAL_SHADOW_TILES;
    if (n_want == 0 || tiles < 1 || !ready()) return;

    int next = 0;
    int granted[LIGHT_MAX], first[LIGHT_MAX], n_granted = 0;
    for (int k = 0; k < n_want; k++) {
        LocalLight l;
        Lighting_Local(want[k], &l);
        int need = l.point ? 6 : 1;
        if (next + need > tiles) continue;           // a spot may still fit after a point did not
        granted[n_granted] = want[k];
        first[n_granted++] = next;
        next += need;
    }
    if (n_granted == 0) return;

    RenderImage old_target = Render_Target();
    Matrix old_view = Render_View(), old_proj = Render_Projection();
    RenderState old_state = Render_GetState(), st = old_state;
    Render_SetTarget(atlas);
    Render_Clear(WHITE);                                           // 1.0: 100 m, nothing in the way
    st.depth_test = st.depth_write = true;
    st.cull = RENDER_CULL_NONE;
    Render_SetState(st);
    for (int g = 0; g < n_granted; g++) {
        LocalLight l;
        Lighting_Local(granted[g], &l);
        float range = fminf(fmaxf(l.range, 0.5f), 100.0f);
        if (l.point) {
            Matrix proj = MatrixPerspective(90.0 * DEG2RAD, 1.0, 0.1, range);
            for (int f = 0; f < 6; f++) {
                Matrix view = MatrixLookAt(l.pos, Vector3Add(l.pos, FACE_DIR[f]), FACE_UP[f]);
                draw_tile(first[g] + f, view, proj, world, c, terrain, eye);
            }
        } else {
            Vector3 dir = Vector3Normalize(l.dir);
            Vector3 up = fabsf(dir.y) > 0.95f ? (Vector3){ 1, 0, 0 } : (Vector3){ 0, 1, 0 };
            Matrix view = MatrixLookAt(l.pos, Vector3Add(l.pos, dir), up);
            Matrix proj = MatrixPerspective(fminf(l.spot_angle + 4.0f, 170.0f) * DEG2RAD, 1.0, 0.1, range);
            draw_tile(first[g], view, proj, world, c, terrain, eye);
        }
        Lighting_SetShadowTile(granted[g], first[g]);
    }
    Render_SetState(old_state);
    Render_SetTarget(old_target);
    Render_SetView(old_view);
    Render_SetProjection(old_proj);
    active_tiles = next;
    used = next;
}

void LocalShadows_Apply(RenderShader s, int loc_vp, int loc_map) {
    if (active_tiles == 0) return;
    Render_SetUniform(s, loc_vp, vps, (int)sizeof vps);
    if (loc_map >= 0) Render_SetUniformImage(s, loc_map, atlas);
}

void LocalShadows_Unload(void) {
    Render_FreeImage(atlas);
    atlas = (RenderImage){ 0 };
    if (depth_shader.id) Render_FreeShader(depth_shader);
    if (inst_shader.id) Render_FreeShader(inst_shader);
    depth_shader = inst_shader = (RenderShader){ 0 };
    shader_failed = false;
    active_tiles = used = 0;
}
