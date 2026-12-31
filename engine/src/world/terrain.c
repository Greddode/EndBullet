#include "engine/profiler.h"
#include "engine/hooks.h"
#include "world/terrain_internal.h"
#include "graphics/ground_layers.h"
#include "graphics/lighting_internal.h"
#include "engine/frustum.h"
#include "graphics/shadows_internal.h"
#include "engine/bytes.h"
#include "engine/log.h"
#include "engine/vfs.h"
#include "engine/bjson.h"
#include "engine/noise.h"
#include "cJSON.h"
#include "eb_stb_image.h"
#include <raymath.h>
#include "engine/render.h"
#include <ctype.h>
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILE_VERSION  1

// ---------- Shared drawing state ----------

static RenderShader shader;
static bool     shader_ready;
static int      loc_tint, loc_tiling, loc_how, loc_morph;
static int      loc_ov_rect, loc_ov_on, loc_decal_a, loc_decal_b, loc_decal_c;
static int      tex_overlay[2], tex_decal;     // where the overlays' and the decal picture's textures bind
static LightingLocs locs;
#if defined(RLC_HLSL)
    #define SURFACE_EXT ".hlsl"
#else
    #define SURFACE_EXT ".glsl"
#endif
static char     surf_file[1024];                  // the ground's own shader (Terrain_SetSurfaceShader): its path,
static char    *surf_src;                         // its text (NULL: the standard look),
static long     surf_mtime;
static double   surf_checked;
static bool     surf_failed;
static float    surf_param[16];
static unsigned surf_map[4];
static int      loc_uparam[4], loc_utime, tex_umap[4];
static int      tex_ground[2];                     // where the layers' pictures bind (ground_layers.h)
static Vector3  sun_dir   = { -0.4f, -1.0f, -0.3f };
static Vector3  sun_col   = { 1.0f, 0.95f, 0.85f };
static Vector3  amb_col   = { 0.35f, 0.40f, 0.48f };
static Vector3  fog_col   = { 0.62f, 0.72f, 0.82f };
static float    fog_density = 0.0f;
static float    fog_start = 0.0f;       // metres from the eye before the fog begins
static bool     wireframe;
static int      tiles_drawn;

// (Direct3D 11 builds take the HLSL version: see engine/platform/README.md for its rules)
#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; float morph; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float3 vertexNormal : NORMAL; float4 vertexColor : COLOR0; float2 vertexTexCoord2 : TEXCOORD1; float4 vertexTangent : TANGENT; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float3 normal : TEXCOORD1; float4 splat : TEXCOORD2; float3 world : TEXCOORD3; float4 more : TEXCOORD4; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) {\n"
    "    vs_out o;\n"
    "    float3 p = i.vertexPosition; p.y += i.vertexTexCoord2.x * morph;\n"
    "    o.uv = i.vertexTexCoord; o.normal = i.vertexNormal; o.splat = i.vertexColor; o.more = i.vertexTangent; o.world = p;\n"
    "    o.pos = mul(mvp, float4(p, 1.0));\n"
    "    return o;\n"
    "}\n";

static const char *FS_HEAD =
    "cbuffer fs_params : register(b0) { float4 layerTint[8]; float4 layerTiling[2]; float4 layerHow; };\n"
    "Texture2DArray groundA : register(t0); SamplerState groundA_smp : register(s0);\n"
    "Texture2DArray groundB : register(t1); SamplerState groundB_smp : register(s1);\n"
    "Texture2D overlayMap0 : register(t4); SamplerState overlayMap0_smp : register(s4);\n"
    "Texture2D overlayMap1 : register(t5); SamplerState overlayMap1_smp : register(s5);\n"
    "Texture2D decalMap : register(t6); SamplerState decalMap_smp : register(s6);\n"
    "cbuffer eb_overlays : register(b2) { float4 overlayRect[2]; float4 overlayOn; float4 decalA[64]; float4 decalB[64]; float4 decalC[64]; };\n"
    "struct ps_in { float2 uv : TEXCOORD0; float3 normal : TEXCOORD1; float4 splat : TEXCOORD2; float3 world : TEXCOORD3; float4 more : TEXCOORD4; };\n";
static const char *FS_MAIN =
    "float4 main(ps_in i) : SV_Target0 {\n"
    "    float3 lit = eb_ground(i.splat, i.more, i.world, normalize(i.normal), i.uv);\n"
    "    float2 xz = i.world.xz;\n"
    "    if (overlayOn.x > 0.5) { float2 uv = (xz - overlayRect[0].xy) * overlayRect[0].zw;\n"
    "        if (uv.x >= 0.0 && uv.y >= 0.0 && uv.x <= 1.0 && uv.y <= 1.0) { float4 t = overlayMap0.SampleLevel(overlayMap0_smp, uv, 0); lit = lerp(lit, t.rgb, t.a); } }\n"
    "    if (overlayOn.y > 0.5) { float2 uv = (xz - overlayRect[1].xy) * overlayRect[1].zw;\n"
    "        if (uv.x >= 0.0 && uv.y >= 0.0 && uv.x <= 1.0 && uv.y <= 1.0) { float4 t = overlayMap1.SampleLevel(overlayMap1_smp, uv, 0); lit = lerp(lit, t.rgb, t.a); } }\n"
    "    int nd = (int)(overlayOn.z + 0.5);\n"
    "    [loop] for (int k = 0; k < nd; k++) {\n"
    "        float4 A = decalA[k], B = decalB[k], C = decalC[k];\n"
    "        float2 l = xz - A.xy;\n"
    "        float2 q = float2(B.x * l.x + B.y * l.y, -B.y * l.x + B.x * l.y) / A.zw;\n"
    "        float shape = B.z;\n"
    "        float dist = shape < 1.5 ? length(q) : max(abs(q.x), abs(q.y));\n"
    "        float aa = max(fwidth(dist), 0.002) * 1.2;\n"
    "        float edge = 1.0 - smoothstep(1.0 - aa, 1.0, dist);\n"
    "        float inner = 1.0 - B.w;\n"
    "        float ring = smoothstep(inner - aa, inner, dist) * edge;\n"
    "        float a = (shape < 0.5 || (shape > 1.5 && shape < 2.5)) ? edge : ((shape < 1.5 || shape < 3.5) ? ring : 0.0);\n"
    "        float3 col = C.rgb;\n"
    "        if (shape > 3.5) { float2 uv = q * 0.5 + 0.5; float4 t = decalMap.SampleLevel(decalMap_smp, uv, 0); a = (dist <= 1.0 ? 1.0 : 0.0) * t.a; col = t.rgb * C.rgb; }\n"
    "        lit = lerp(lit, col, a * C.a);\n"
    "    }\n"
    "    return float4(eb_fog(lit, i.world), 1.0);\n"
    "}\n";
#else
static const char *VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal; in vec4 vertexColor; in vec2 vertexTexCoord2; in vec4 vertexTangent;\n"
    "uniform mat4 mvp; uniform float morph;\n"
    "out vec2 uv; out vec3 normal; out vec4 splat; out vec4 more; out vec3 world;\n"
    "void main() {\n"
    "    vec3 p = vertexPosition; p.y += vertexTexCoord2.x * morph;\n"      /* toward the next coarser level's surface */
    "    uv = vertexTexCoord; normal = vertexNormal; splat = vertexColor; more = vertexTangent; world = p;\n"
    "    gl_Position = mvp * vec4(p, 1.0);\n"
    "}\n";

static const char *FS_HEAD =
    "#version 330\n"
    "in vec2 uv; in vec3 normal; in vec4 splat; in vec4 more; in vec3 world;\n"
    "uniform sampler2DArray groundA;\n"
    "uniform sampler2DArray groundB;\n"
    "uniform sampler2D overlayMap0;\n"
    "uniform sampler2D overlayMap1;\n"
    "uniform sampler2D decalMap;\n"
    "uniform vec4 overlayRect[2];\n"
    "uniform vec4 overlayOn;\n"
    "uniform vec4 decalA[64];\n"
    "uniform vec4 decalB[64];\n"
    "uniform vec4 decalC[64];\n"
    "uniform vec4 layerTint[8];\n"
    "uniform vec4 layerTiling[2];\n"
    "uniform vec4 layerHow;\n"
    "out vec4 finalColor;\n";
static const char *FS_MAIN =
    "void main() {\n"
    "    vec3 lit = eb_ground(splat, more, world, normalize(normal), uv);\n"
    "    vec2 xz = world.xz;\n"
    "    if (overlayOn.x > 0.5) { vec2 uv = (xz - overlayRect[0].xy) * overlayRect[0].zw;\n"
    "        if (uv.x >= 0.0 && uv.y >= 0.0 && uv.x <= 1.0 && uv.y <= 1.0) { vec4 t = textureLod(overlayMap0, uv, 0.0); lit = mix(lit, t.rgb, t.a); } }\n"
    "    if (overlayOn.y > 0.5) { vec2 uv = (xz - overlayRect[1].xy) * overlayRect[1].zw;\n"
    "        if (uv.x >= 0.0 && uv.y >= 0.0 && uv.x <= 1.0 && uv.y <= 1.0) { vec4 t = textureLod(overlayMap1, uv, 0.0); lit = mix(lit, t.rgb, t.a); } }\n"
    "    int nd = int(overlayOn.z + 0.5);\n"
    "    for (int k = 0; k < nd; k++) {\n"
    "        vec4 A = decalA[k], B = decalB[k], C = decalC[k];\n"
    "        vec2 l = xz - A.xy;\n"
    "        vec2 q = vec2(B.x * l.x + B.y * l.y, -B.y * l.x + B.x * l.y) / A.zw;\n"
    "        float shape = B.z;\n"
    "        float dist = shape < 1.5 ? length(q) : max(abs(q.x), abs(q.y));\n"
    "        float aa = max(fwidth(dist), 0.002) * 1.2;\n"
    "        float edge = 1.0 - smoothstep(1.0 - aa, 1.0, dist);\n"
    "        float inner = 1.0 - B.w;\n"
    "        float ring = smoothstep(inner - aa, inner, dist) * edge;\n"
    "        float a = (shape < 0.5 || (shape > 1.5 && shape < 2.5)) ? edge : ((shape < 1.5 || shape < 3.5) ? ring : 0.0);\n"
    "        vec3 col = C.rgb;\n"
    "        if (shape > 3.5) { vec2 uv = q * 0.5 + 0.5; vec4 t = textureLod(decalMap, uv, 0.0); a = (dist <= 1.0 ? 1.0 : 0.0) * t.a; col = t.rgb * C.rgb; }\n"
    "        lit = mix(lit, col, a * C.a);\n"
    "    }\n"
    "    finalColor = vec4(eb_fog(lit, world), 1.0);\n"
    "}\n";
#endif

#if defined(RLC_HLSL)
static const char *SURFACE_STOCK =
    "void terrain_surface(inout float3 albedo, inout float3 N, inout float rough, float3 P, float4 splat, float2 uv) {}\n";
static const char *SURFACE_DECLS =
    "cbuffer eb_user : register(b3) { float4 userParam0; float4 userParam1; float4 userParam2; float4 userParam3; float userTime; };\n"
    "Texture2D userMap0 : register(t11); SamplerState userMap0_smp : register(s11);\n"
    "Texture2D userMap1 : register(t12); SamplerState userMap1_smp : register(s12);\n"
    "Texture2D userMap2 : register(t13); SamplerState userMap2_smp : register(s13);\n"
    "Texture2D userMap3 : register(t14); SamplerState userMap3_smp : register(s9);\n";
#else
static const char *SURFACE_STOCK =
    "void terrain_surface(inout vec3 albedo, inout vec3 N, inout float rough, vec3 P, vec4 splat, vec2 uv) {}\n";
static const char *SURFACE_DECLS =
    "uniform vec4 userParam0; uniform vec4 userParam1; uniform vec4 userParam2; uniform vec4 userParam3;\n"
    "uniform sampler2D userMap0; uniform sampler2D userMap1; uniform sampler2D userMap2; uniform sampler2D userMap3;\n"
    "uniform float userTime;\n";
#endif

// The layers at a place, blended and lit. groundA: colour and height; groundB: normal x and y, roughness, occlusion.
// layerTint.w: where its pictures are + 1, 0: none.  layerHow: blend, cliffs, variation
#if defined(RLC_HLSL)
#define GROUND_READ(MAP, UV, GX, GY) #MAP ".SampleGrad(" #MAP "_smp, float3(" UV ", l), " GX ", " GY ")"
#define GROUND_WORDS ""
#else
#define GROUND_READ(MAP, UV, GX, GY) "textureGrad(" #MAP ", vec3(" UV ", l), " GX ", " GY ")"
#define GROUND_WORDS "#define ddx dFdx\n#define ddy dFdy\n#define lerp mix\n"
#endif
static const char *GROUND =
    GROUND_WORDS
    // One layer seen along one axis. st: where on the picture
    "void eb_layer(float l, " V2 " st, " V2 " gx, " V2 " gy, float vary, out " V4 " a, out " V4 " b) {\n"
    "    a = " GROUND_READ(groundA, "st", "gx", "gy") "; b = " GROUND_READ(groundB, "st", "gx", "gy") ";\n"
    "    if (layerHow.z > 0.0) {\n"                       /* the same picture, turned and larger, in patches */
    "        " V2 " s2 = " V2 "(st.x * 0.31 + st.y * 0.17, st.y * 0.31 - st.x * 0.17) + 0.37, x2 = " V2 "(gx.x * 0.31 + gx.y * 0.17, gx.y * 0.31 - gx.x * 0.17), y2 = " V2 "(gy.x * 0.31 + gy.y * 0.17, gy.y * 0.31 - gy.x * 0.17);\n"
    "        " V4 " c = " GROUND_READ(groundA, "s2", "x2", "y2") "; a.rgb = lerp(a.rgb, c.rgb, layerHow.z * vary) * (1.0 + layerHow.z * 0.3 * (vary - 0.4));\n"
    "    }\n"
    "}\n"
    V3 " eb_ground(" V4 " first, " V4 " more, " V3 " P, " V3 " Ng, " V2 " uv) {\n"
    "    float w[8]; w[0] = first.x; w[1] = first.y; w[2] = first.z; w[3] = first.w; w[4] = more.x; w[5] = more.y; w[6] = more.z; w[7] = more.w;\n"
    "    " V3 " side = " V3 "(0.0, 1.0, 0.0);\n"
    "    if (layerHow.y > 0.0) { side = max(abs(Ng) - " V3 "(0.2, 0.2, 0.2), " V3 "(0.0, 0.0, 0.0)); side.y *= 1.6; side = side * side * side; side /= side.x + side.y + side.z; side = lerp(" V3 "(0.0, 1.0, 0.0), side, layerHow.y); }\n"
    "    " V3 " gx = ddx(P), gy = ddy(P), c = " V3 "(0.0, 0.0, 0.0), n = c; float rough = 0.0, open_ = 0.0, all = 0.0;\n"
    "    float vary = clamp(0.5 + 0.35 * sin(P.x * 0.13 + 1.9 * sin(P.z * 0.071)) + 0.35 * sin(P.z * 0.17 + 2.3 * sin(P.x * 0.053)), 0.0, 1.0);\n"
    "    for (int l = 0; l < 8; l++) {\n"
    "        if (w[l] < 0.002) continue;\n"
    "        float t = layerTiling[l / 4][l - l / 4 * 4], h = 0.5, r = 0.9, o = 1.0; " V3 " k = " V3 "(1.0, 1.0, 1.0), d = " V3 "(0.0, 0.0, 0.0);\n"
    "        if (layerTint[l].w > 0.5) {\n"
    "            " V4 " a, b, sa = " V4 "(0.0, 0.0, 0.0, 0.0), sb = sa;\n"
    "            if (side.y > 0.01) { eb_layer(layerTint[l].w - 1.0, uv * t, gx.xz * t, gy.xz * t, vary, a, b); sa += a * side.y; sb += b * side.y; d += " V3 "(b.x * 2.0 - 1.0, 0.0, 1.0 - b.y * 2.0) * side.y; }\n"
    "            if (side.x > 0.01) { eb_layer(layerTint[l].w - 1.0, " V2 "(P.z, -P.y) * t, " V2 "(gx.z, -gx.y) * t, " V2 "(gy.z, -gy.y) * t, vary, a, b); sa += a * side.x; sb += b * side.x; d += " V3 "(0.0, b.y * 2.0 - 1.0, b.x * 2.0 - 1.0) * side.x; }\n"
    "            if (side.z > 0.01) { eb_layer(layerTint[l].w - 1.0, " V2 "(P.x, -P.y) * t, " V2 "(gx.x, -gx.y) * t, " V2 "(gy.x, -gy.y) * t, vary, a, b); sa += a * side.z; sb += b * side.z; d += " V3 "(b.x * 2.0 - 1.0, b.y * 2.0 - 1.0, 0.0) * side.z; }\n"
    "            k = sa.rgb; h = sa.a; r = sb.z; o = sb.w;\n"
    "        }\n"
    "        float part = w[l] * exp2((h - 0.5) * layerHow.x); all += part;\n"
    "        c += k * layerTint[l].rgb * part; n += d * part; rough += r * part; open_ += o * part;\n"
    "    }\n"
    "    if (all <= 0.0) { c = layerTint[0].rgb; rough = 0.9; open_ = 1.0; all = 1.0; }\n"
    "    c /= all; rough /= all; open_ /= all; n /= all;\n"
    "    " V3 " N = normalize(Ng + n - Ng * dot(n, Ng));\n"
    "    terrain_surface(c, N, rough, P, first, uv);\n"
    "    return eb_lit_full(c, 0.0, rough, N, P, open_, " V3 "(0.0, 0.1, 0.0), Ng);\n"
    "}\n";

// The terrain's fragment shader with a surface function (the text of a surface file; NULL: the standard look)
char *terrain_fs_source(const char *surface_code) {
    const char *decls = surface_code ? SURFACE_DECLS : "";
    const char *surface = surface_code ? surface_code : SURFACE_STOCK;
    size_t n = strlen(FS_HEAD) + strlen(decls) + strlen(LIGHTING_FS) + strlen(surface) + strlen(GROUND) + strlen(FS_MAIN) + 2;
    char *fs = malloc(n);
    if (fs) snprintf(fs, n, "%s%s%s\n%s%s%s", FS_HEAD, decls, LIGHTING_FS, surface, GROUND, FS_MAIN);
    return fs;
}
const char *terrain_vs_source(void) { return VS; }

static void shader_init(void) {
    if (shader_ready) return;
    char *fs = terrain_fs_source(surf_src && !surf_failed ? surf_src : NULL);
    shader = fs ? Render_LoadShader(VS, fs) : (RenderShader){ 0 };
    free(fs);
    if (!shader.id && surf_src && !surf_failed) {                 // the file's code does not build: the standard look
        Log_Warning("Terrain surface shader %s did not build: using the standard look", surf_file);
        surf_failed = true;
        shader_ready = false;
        shader_init();
        return;
    }
    for (int i = 0; i < 4; i++) {
        char name[16];
        snprintf(name, sizeof name, "userParam%d", i); loc_uparam[i] = Render_ShaderLocation(shader, name);
        snprintf(name, sizeof name, "userMap%d", i);
        int l = Render_ShaderLocation(shader, name);
        tex_umap[i] = l >= RENDER_IMAGE_LOC ? l - RENDER_IMAGE_LOC : -1;
    }
    loc_utime = Render_ShaderLocation(shader, "userTime");
    Lighting_Locate(shader, &locs);
    tex_ground[0] = Render_ShaderLocation(shader, "groundA") - RENDER_IMAGE_LOC;
    tex_ground[1] = Render_ShaderLocation(shader, "groundB") - RENDER_IMAGE_LOC;
    loc_how         = Render_ShaderLocation(shader, "layerHow");
    loc_tint        = Render_ShaderLocation(shader, "layerTint");
    loc_tiling      = Render_ShaderLocation(shader, "layerTiling");
    loc_morph       = Render_ShaderLocation(shader, "morph");
    loc_ov_rect     = Render_ShaderLocation(shader, "overlayRect");
    loc_ov_on       = Render_ShaderLocation(shader, "overlayOn");
    loc_decal_a     = Render_ShaderLocation(shader, "decalA");
    loc_decal_b     = Render_ShaderLocation(shader, "decalB");
    loc_decal_c     = Render_ShaderLocation(shader, "decalC");
    tex_overlay[0]  = Render_ShaderLocation(shader, "overlayMap0") - RENDER_IMAGE_LOC;
    tex_overlay[1]  = Render_ShaderLocation(shader, "overlayMap1") - RENDER_IMAGE_LOC;
    tex_decal       = Render_ShaderLocation(shader, "decalMap") - RENDER_IMAGE_LOC;

    shader_ready = true;
}

void Terrain_SetSurfaceShader(const char *root, const char *file, const float params[16], const unsigned maps[4]) {
    if (params) memcpy(surf_param, params, sizeof surf_param);
    if (maps) memcpy(surf_map, maps, sizeof surf_map);
    char full[1024] = "";
    if (file && file[0]) {
        bool absolute = file[0] == '/' || file[0] == '\\' || (file[0] && file[1] == ':');
        snprintf(full, sizeof full, "%s%s%s" SURFACE_EXT, absolute || !root || !root[0] ? "" : root, absolute || !root || !root[0] ? "" : "/", file);
    }
    double now = GetTime();
    bool same = strcmp(full, surf_file) == 0;
    if (same && (!full[0] || now - surf_checked < 1.0)) return;
    surf_checked = now;
    long mt = full[0] ? VirtualFiles_ModTime(full) : 0;
    if (same && mt == surf_mtime) return;
    snprintf(surf_file, sizeof surf_file, "%s", full);
    surf_mtime = mt;
    surf_failed = false;
    if (surf_src) VirtualFiles_Free(surf_src);
    surf_src = full[0] ? VirtualFiles_ReadText(full) : NULL;       // 
    if (full[0] && !surf_src) { Log_Warning("Terrain surface shader: cannot read %s", full); surf_failed = true; }
    if (shader_ready) { Render_FreeShader(shader); shader_ready = false; }      // built again with the new code on the next draw
}

void Terrain_UnloadShared(void) {
    if (!shader_ready) return;
    Render_FreeShader(shader);
    shader_ready = false;
}

static Vector3 color3(Color c) { return (Vector3){ c.r / 255.0f, c.g / 255.0f, c.b / 255.0f }; }

void Terrain_SetLighting(Vector3 dir, Color sun, Color ambient) {
    sun_dir = dir; sun_col = color3(sun); amb_col = color3(ambient);
}

void Terrain_GetLighting(Vector3 *dir, Vector3 *sun, Vector3 *ambient) {
    if (dir) *dir = sun_dir;
    if (sun) *sun = sun_col;
    if (ambient) *ambient = amb_col;
}

void Terrain_GetFog(Vector3 *color, float *density) {
    if (color) *color = fog_col;
    if (density) *density = fog_density;
}

void Terrain_SetFogStart(float metres) { fog_start = metres < 0 ? 0 : metres; }
float Terrain_FogStart(void) { return fog_start; }

void Terrain_SetFog(Color color, float density) {
    fog_col = color3(color);
    fog_density = density < 0 ? 0 : density;
}

void Terrain_SetWireframe(bool on) { wireframe = on; }
int  Terrain_TilesDrawn(void) { return tiles_drawn; }

// ---------- Life ----------

static const Color default_tint[TERRAIN_LAYERS] = {
    { 96, 140, 70, 255 },     // grass
    { 120, 96, 70, 255 },     // dirt
    { 128, 128, 124, 255 },   // rock
    { 200, 186, 140, 255 },   // sand
    { 74, 82, 48, 255 },      // forest floor
    { 150, 142, 130, 255 },   // gravel
    { 84, 66, 50, 255 },      // mud
    { 232, 236, 240, 255 },   // snow
};

static const char *const default_surface[TERRAIN_LAYERS] = { "grass", "dirt", "rock", "sand", "forest", "gravel", "mud", "snow" };

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static atomic_uint last_version;             // (regions are read on other threads)
unsigned terrain_next_version(void) { return atomic_fetch_add(&last_version, 1) + 1; }
unsigned terrain_last_version(void) { return atomic_load(&last_version); }

Terrain *Terrain_Create(int cells, float spacing) {
    cells = clampi(cells, TERRAIN_MIN_CELLS, TERRAIN_MAX_CELLS);
    cells = (cells + TERRAIN_TILE - 1) / TERRAIN_TILE * TERRAIN_TILE;
    if (!(spacing > 0.05f)) spacing = 1.0f;

    Terrain *terrain = calloc(1, sizeof *terrain);
    if (!terrain) return NULL;
    terrain->version = terrain_next_version();
    terrain->cells = cells;
    terrain->n = cells + 1;
    terrain->spacing = spacing;
    terrain->tiles = cells / TERRAIN_TILE;
    size_t count = (size_t)terrain->n * terrain->n;
    terrain->h     = calloc(count, sizeof *terrain->h);
    terrain->splat = malloc(count * sizeof *terrain->splat);
    terrain->hole  = calloc(count, 1);
    terrain->tile  = calloc((size_t)terrain->tiles * terrain->tiles, sizeof *terrain->tile);
    if (!terrain->h || !terrain->splat || !terrain->hole || !terrain->tile) { Terrain_Free(terrain); return NULL; }
    for (size_t i = 0; i < count; i++) terrain->splat[i] = TERRAIN_FIRST_LAYER;
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        terrain->layer_tint[i] = default_tint[i];
        terrain->layer_tiling[i] = 0.25f;
        snprintf(terrain->layer_surface[i], sizeof terrain->layer_surface[i], "%s", default_surface[i]);
    }
    return terrain;
}

static void tile_free_lod(Tile *tl, int l) {
    if (tl->mesh[l].vaoId || tl->mesh[l].vertices) UnloadMesh(tl->mesh[l]);
    memset(&tl->mesh[l], 0, sizeof tl->mesh[l]);
    tl->have &= (uint8_t)~(1u << l);
}

static void tile_unload(Tile *tl) {
    for (int l = 0; l < LODS; l++) tile_free_lod(tl, l);
    tl->built = false;
    tl->lod = 0;
}

int terrain_unload_some(Terrain *terrain, int max_tiles) {
    int total = terrain->tiles * terrain->tiles, left = 0;
    for (int i = terrain->unload_at; i < total; i++) {
        if (!terrain->tile[i].have && !terrain->tile[i].mesh[0].vaoId) continue;
        if (max_tiles-- > 0) { tile_unload(&terrain->tile[i]); terrain->unload_at = i + 1; }
        else left++;
    }
    return left;
}

void terrain_unload_meshes(Terrain *terrain) {
    if (terrain->tile) for (int i = 0; i < terrain->tiles * terrain->tiles; i++) tile_unload(&terrain->tile[i]);
}

// A Terrain with no samples of its own, for a streamed world to wrap its regions in
Terrain *terrain_new_shell(int cells, float spacing) {
    Terrain *terrain = Terrain_Create(TERRAIN_MIN_CELLS, spacing);
    if (!terrain) return NULL;
    free(terrain->h); free(terrain->splat); free(terrain->hole); free(terrain->tile);
    terrain->h = NULL; terrain->splat = NULL; terrain->hole = NULL; terrain->tile = NULL;
    terrain->tiles = 0;
    terrain->cells = cells;
    terrain->n = cells + 1;
    return terrain;
}

void Terrain_Free(Terrain *terrain) {
    if (!terrain) return;
    terrain_overlay_free(terrain);
    if (terrain->sw) { ts_free(terrain); return; }
    if (terrain->tile) for (int i = 0; i < terrain->tiles * terrain->tiles; i++) tile_unload(&terrain->tile[i]);
    free(terrain->tile);
    free(terrain->h);
    free(terrain->splat);
    free(terrain->hole);
    free(terrain->slot);
    free(terrain->saved);
    free(terrain);
}

Terrain *Terrain_Clone(const Terrain *terrain) {
    if (terrain->sw) return ts_clone(terrain);
    Terrain *c = Terrain_Create(terrain->cells, terrain->spacing);
    if (!c) return NULL;
    size_t count = (size_t)terrain->n * terrain->n;
    memcpy(c->h, terrain->h, count * sizeof *terrain->h);
    memcpy(c->splat, terrain->splat, count * sizeof *terrain->splat);
    memcpy(c->hole, terrain->hole, count);
    c->hole_cells = terrain->hole_cells;
    terrain_copy_layers(c, terrain);
    c->min_h = terrain->min_h;
    c->max_h = terrain->max_h;
    return c;
}

int     Terrain_Cells(const Terrain *terrain)   { return terrain->cells; }
float   Terrain_Spacing(const Terrain *terrain) { return terrain->spacing; }
float   Terrain_Size(const Terrain *terrain)    { return terrain->cells * terrain->spacing; }

Vector3 Terrain_Center(const Terrain *terrain) {
    float c = Terrain_Size(terrain) * 0.5f;
    return (Vector3){ c, Terrain_HeightAt(terrain, c, c), c };
}

// ---------- Samples ----------

static inline float H(const Terrain *terrain, int ix, int iz) {
    if (terrain->owner && (ix < 0 || iz < 0 || ix > terrain->cells || iz > terrain->cells)) return ts_neighbour_h(terrain, ix, iz);   // a region: the next one's samples
    ix = clampi(ix, 0, terrain->cells); iz = clampi(iz, 0, terrain->cells);
    return terrain->h[iz * terrain->n + ix];
}

float terrain_h(const Terrain *terrain, int ix, int iz) { return H(terrain, ix, iz); }

static void block_read(const Terrain *terrain, UndoBlock *b, float *h, TerrainWeights *s, uint8_t *k) {
    for (int z = 0; z < b->d; z++) {
        size_t src = (size_t)(b->z0 + z) * terrain->n + b->x0;
        memcpy(h + z * UNDO_BLOCK, terrain->h + src, b->w * sizeof *h);
        memcpy(s + z * UNDO_BLOCK, terrain->splat + src, b->w * sizeof *s);
        memcpy(k + z * UNDO_BLOCK, terrain->hole + src, b->w);
    }
}

// Called before a sample changes: while editing, its block's first change saves the block
static void touch(Terrain *terrain, int ix, int iz) {
    if (!terrain->editing) return;
    int bi = (iz / UNDO_BLOCK) * terrain->blocks + ix / UNDO_BLOCK;
    if (terrain->slot[bi] >= 0) return;
    if (terrain->saved_count == terrain->saved_cap) {
        int cap = terrain->saved_cap ? terrain->saved_cap * 2 : 16;
        UndoBlock *nb = realloc(terrain->saved, (size_t)cap * sizeof *nb);
        if (!nb) return;                                    // this block can't be undone
        terrain->saved = nb; terrain->saved_cap = cap;
    }
    UndoBlock *b = &terrain->saved[terrain->saved_count];
    b->x0 = ix / UNDO_BLOCK * UNDO_BLOCK; b->z0 = iz / UNDO_BLOCK * UNDO_BLOCK;
    b->w = terrain->n - b->x0 < UNDO_BLOCK ? terrain->n - b->x0 : UNDO_BLOCK;
    b->d = terrain->n - b->z0 < UNDO_BLOCK ? terrain->n - b->z0 : UNDO_BLOCK;
    block_read(terrain, b, b->before_h, b->before_s, b->before_k);
    terrain->slot[bi] = terrain->saved_count++;
}

// Tiles whose meshes use samples in [x0..x1] x [z0..z1] (normals reach one sample further)
void terrain_mark_rect(Terrain *terrain, int x0, int z0, int x1, int z1) {
    terrain->version = terrain_next_version();
    if (x1 < 0 || z1 < 0 || x0 > terrain->cells || z0 > terrain->cells) return;
    int a = clampi((x0 - 1) / TERRAIN_TILE, 0, terrain->tiles - 1), b = clampi((x1 + 1) / TERRAIN_TILE, 0, terrain->tiles - 1);
    int c = clampi((z0 - 1) / TERRAIN_TILE, 0, terrain->tiles - 1), d = clampi((z1 + 1) / TERRAIN_TILE, 0, terrain->tiles - 1);
    for (int tz = c; tz <= d; tz++)
        for (int tx = a; tx <= b; tx++) terrain->tile[tz * terrain->tiles + tx].built = false;
}

static void dirty_rect(Terrain *terrain, int x0, int z0, int x1, int z1) {
    terrain->dirty = true;
    terrain_mark_rect(terrain, x0, z0, x1, z1);
}

float Terrain_GetSample(const Terrain *terrain, int ix, int iz) {
    if (terrain->sw) return ts_sample(terrain, ix, iz);
    if (ix < 0 || iz < 0 || ix > terrain->cells || iz > terrain->cells) return 0.0f;
    return terrain->h[iz * terrain->n + ix];
}

static void set_h(Terrain *terrain, int ix, int iz, float h) {
    if (!isfinite(h)) return;
    touch(terrain, ix, iz);
    terrain->h[iz * terrain->n + ix] = h;
    if (h < terrain->min_h) terrain->min_h = h;
    if (h > terrain->max_h) terrain->max_h = h;
}

void Terrain_SetSample(Terrain *terrain, int ix, int iz, float h) {
    if (terrain->sw) { ts_set_sample(terrain, ix, iz, h); return; }
    if (ix < 0 || iz < 0 || ix > terrain->cells || iz > terrain->cells) return;
    set_h(terrain, ix, iz, h);
    dirty_rect(terrain, ix, iz, ix, iz);
}

TerrainWeights Terrain_GetWeights(const Terrain *terrain, int ix, int iz) {
    if (terrain->sw) return ts_splat(terrain, ix, iz);
    if (ix < 0 || iz < 0 || ix > terrain->cells || iz > terrain->cells) return TERRAIN_FIRST_LAYER;
    return terrain->splat[iz * terrain->n + ix];
}
int Terrain_GetWeight(const Terrain *terrain, int ix, int iz, int layer) {
    if (layer < 0 || layer >= TERRAIN_LAYERS) return 0;
    const TerrainWeights t = Terrain_GetWeights(terrain, ix, iz);
    return t.w[layer];
}
Color Terrain_GetSplat(const Terrain *terrain, int ix, int iz) {
    TerrainWeights t = Terrain_GetWeights(terrain, ix, iz);
    return (Color){ t.w[0], t.w[1], t.w[2], t.w[3] };
}

// Scale the weights so they add up to exactly 255
static TerrainWeights normalize_splat(const float w[TERRAIN_LAYERS]) {
    float s = 0;
    for (int i = 0; i < TERRAIN_LAYERS; i++) s += w[i];
    if (!(s > 0.0f)) return TERRAIN_FIRST_LAYER;
    int v[TERRAIN_LAYERS], total = 0, big = 0;
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        v[i] = (int)(w[i] / s * 255.0f + 0.5f);
        total += v[i];
        if (w[i] > w[big]) big = i;
    }
    v[big] = clampi(v[big] + (255 - total), 0, 255);     // rounding leftovers go to the strongest
    TerrainWeights out;
    for (int i = 0; i < TERRAIN_LAYERS; i++) out.w[i] = (uint8_t)v[i];
    return out;
}

void Terrain_SetWeights(Terrain *terrain, int ix, int iz, TerrainWeights c) {
    if (terrain->sw) { ts_set_splat(terrain, ix, iz, c); return; }
    if (ix < 0 || iz < 0 || ix > terrain->cells || iz > terrain->cells) return;
    float w[TERRAIN_LAYERS];
    for (int i = 0; i < TERRAIN_LAYERS; i++) w[i] = c.w[i];
    touch(terrain, ix, iz);
    terrain->splat[iz * terrain->n + ix] = normalize_splat(w);
    dirty_rect(terrain, ix, iz, ix, iz);
}
void Terrain_SetSplat(Terrain *terrain, int ix, int iz, Color c) { Terrain_SetWeights(terrain, ix, iz, (TerrainWeights){ { c.r, c.g, c.b, c.a } }); }

// More of one layer: it gets 'target' of a sample, and the others share what is left as they did
static TerrainWeights lay(TerrainWeights was, int layer, float target) {
    float w[TERRAIN_LAYERS], rest = 1.0f - was.w[layer] / 255.0f;
    for (int i = 0; i < TERRAIN_LAYERS; i++) w[i] = i == layer ? target : (rest > 0.0f ? was.w[i] / 255.0f / rest * (1.0f - target) : 0.0f);
    return normalize_splat(w);
}

bool terrain_uses_more(const TerrainWeights *w, size_t count) {
    for (size_t i = 0; i < count; i++) for (int l = 4; l < TERRAIN_LAYERS; l++) if (w[i].w[l]) return true;
    return false;
}

// Stretches a w x h picture (heights 0..1, row by row) over the whole terrain, interpolating
// A region of a world takes its part: its sample (0, 0) is sample (ox, oz) of 'total' cells.
void terrain_import_part(Terrain *terrain, const float *p, int w, int h, float min_h, float max_h, int ox, int oz, int total) {
    for (int iz = 0; iz <= terrain->cells; iz++) {
        for (int ix = 0; ix <= terrain->cells; ix++) {
            float u = (float)(ox + ix) / total * (w - 1), v = (float)(oz + iz) / total * (h - 1);
            int x0 = (int)u, z0 = (int)v;
            int x1 = x0 + 1 < w ? x0 + 1 : x0, z1 = z0 + 1 < h ? z0 + 1 : z0;
            float fx = u - x0, fz = v - z0;
            float a = p[z0 * w + x0], b = p[z0 * w + x1];
            float c = p[z1 * w + x0], d = p[z1 * w + x1];
            float k = (a * (1 - fx) + b * fx) * (1 - fz) + (c * (1 - fx) + d * fx) * fz;
            set_h(terrain, ix, iz, min_h + k * (max_h - min_h));
        }
    }
    dirty_rect(terrain, 0, 0, terrain->cells, terrain->cells);
}

static void import_grid(Terrain *terrain, const float *p, int w, int h, float min_h, float max_h) {
    if (terrain->sw) ts_import(terrain, p, w, h, min_h, max_h);
    else terrain_import_part(terrain, p, w, h, min_h, max_h, 0, 0, terrain->cells);
}

void Terrain_ImportHeights(Terrain *terrain, Image img, float min_h, float max_h) {
    if (!img.data || img.width < 2 || img.height < 2) return;
    Image g = ImageCopy(img);
    ImageFormat(&g, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE);
    float *p = malloc((size_t)g.width * g.height * sizeof *p);
    if (p) {
        const unsigned char *px = g.data;
        for (int i = 0; i < g.width * g.height; i++) p[i] = px[i] / 255.0f;
        import_grid(terrain, p, g.width, g.height, min_h, max_h);
        free(p);
    }
    UnloadImage(g);
}

static bool ext_is(const char *ext, const char *want) {      // case-insensitive, ASCII
    for (; *ext && *want; ext++, want++) if (tolower((unsigned char)*ext) != *want) return false;
    return !*ext && !*want;
}

bool Terrain_ImportHeightFile(Terrain *terrain, const char *path, float min_h, float max_h) {
    size_t size = 0;
    unsigned char *data = path ? VirtualFiles_ReadFile(path, &size) : NULL;
    if (!data) { Log_Error("Terrain: cannot open the heightmap %s", path ? path : "(null)"); return false; }
    int w = 0, h = 0;
    float *p = NULL;
    const char *dot = strrchr(path, '.');
    bool raw = dot && (ext_is(dot, ".r16") || ext_is(dot, ".raw"));
    if (raw) {                                           // square, 16-bit little-endian: what terrain tools export
        int side = (int)(sqrt((double)(size / 2)) + 0.5);
        if (side < 2 || (size_t)side * side * 2 != size) {
            Log_Error("Terrain: %s is not a square 16-bit raw heightmap (%zu bytes)", path, size);
            VirtualFiles_Free(data);
            return false;
        }
        w = h = side;
        p = malloc((size_t)w * h * sizeof *p);
        for (int i = 0; p && i < w * h; i++) p[i] = (data[i * 2] | data[i * 2 + 1] << 8) / 65535.0f;
    } else {                                              // a picture: 16-bit PNGs keep all their steps
        stbi_us *px = stbi_load_16_from_memory(data, (int)size, &w, &h, &(int){ 0 }, 1);
        if (!px || w < 2 || h < 2) {
            Log_Error("Terrain: %s is not a picture it can read", path);
            if (px) stbi_image_free(px);
            VirtualFiles_Free(data);
            return false;
        }
        p = malloc((size_t)w * h * sizeof *p);
        for (int i = 0; p && i < w * h; i++) p[i] = px[i] / 65535.0f;
        stbi_image_free(px);
    }
    VirtualFiles_Free(data);
    if (!p) return false;
    import_grid(terrain, p, w, h, min_h, max_h);
    free(p);
    return true;
}

// ---------- Asking about the ground ----------

bool Terrain_Contains(const Terrain *terrain, float x, float z) {
    float s = Terrain_Size(terrain);
    return x >= 0 && z >= 0 && x <= s && z <= s;
}

float Terrain_HeightAt(const Terrain *terrain, float x, float z) {
    if (terrain->sw) return ts_height_at(terrain, x, z);
    float gx = Clamp(x / terrain->spacing, 0.0f, (float)terrain->cells);
    float gz = Clamp(z / terrain->spacing, 0.0f, (float)terrain->cells);
    int ix = (int)gx, iz = (int)gz;
    if (ix >= terrain->cells) ix = terrain->cells - 1;
    if (iz >= terrain->cells) iz = terrain->cells - 1;
    float fx = gx - ix, fz = gz - iz;
    float a = H(terrain, ix, iz), b = H(terrain, ix + 1, iz), c = H(terrain, ix, iz + 1), d = H(terrain, ix + 1, iz + 1);
    // The same two triangles the mesh is made of, so feet sit exactly on what is drawn
    if (fx + fz <= 1.0f) return a + (b - a) * fx + (c - a) * fz;
    return d + (c - d) * (1.0f - fx) + (b - d) * (1.0f - fz);
}

static Vector3 sample_normal(const Terrain *terrain, int ix, int iz) {
    float dx = H(terrain, ix - 1, iz) - H(terrain, ix + 1, iz);
    float dz = H(terrain, ix, iz - 1) - H(terrain, ix, iz + 1);
    return Vector3Normalize((Vector3){ dx, 2.0f * terrain->spacing, dz });
}

Vector3 Terrain_NormalAt(const Terrain *terrain, float x, float z) {
    float e = terrain->spacing;
    float dx = Terrain_HeightAt(terrain, x - e, z) - Terrain_HeightAt(terrain, x + e, z);
    float dz = Terrain_HeightAt(terrain, x, z - e) - Terrain_HeightAt(terrain, x, z + e);
    return Vector3Normalize((Vector3){ dx, 2.0f * e, dz });
}

// ---------- Holes ----------

bool Terrain_GetHole(const Terrain *terrain, int ix, int iz) {
    if (terrain->sw) return ts_get_hole(terrain, ix, iz);
    return terrain->hole_cells && ix >= 0 && iz >= 0 && ix < terrain->cells && iz < terrain->cells && terrain->hole[iz * terrain->n + ix];
}

bool Terrain_IsHole(const Terrain *terrain, float x, float z) {
    if (terrain->sw) return ts_is_hole(terrain, x, z);
    if (!terrain->hole_cells || x < 0 || z < 0) return false;
    return Terrain_GetHole(terrain, (int)(x / terrain->spacing), (int)(z / terrain->spacing));
}

int Terrain_HoleCount(const Terrain *terrain) { return terrain->sw ? ts_hole_count(terrain) : terrain->hole_cells; }

void Terrain_SetHole(Terrain *terrain, int ix, int iz, bool hole) {
    if (terrain->sw) { ts_set_hole(terrain, ix, iz, hole); return; }
    if (ix < 0 || iz < 0 || ix >= terrain->cells || iz >= terrain->cells) return;
    uint8_t *k = &terrain->hole[iz * terrain->n + ix];
    if ((*k != 0) == hole) return;
    touch(terrain, ix, iz);
    *k = hole ? 1 : 0;
    terrain->hole_cells += hole ? 1 : -1;
    dirty_rect(terrain, ix, iz, ix + 1, iz + 1);
}

// ---------- Surface under a point ----------

void Terrain_SplatAt(const Terrain *terrain, float x, float z, float w[TERRAIN_LAYERS]) {
    if (terrain->sw) { ts_splat_at(terrain, x, z, w); return; }
    float gx = Clamp(x / terrain->spacing, 0.0f, (float)terrain->cells), gz = Clamp(z / terrain->spacing, 0.0f, (float)terrain->cells);
    int ix = (int)gx, iz = (int)gz;
    if (ix >= terrain->cells) ix = terrain->cells - 1;
    if (iz >= terrain->cells) iz = terrain->cells - 1;
    float fx = gx - ix, fz = gz - iz;
    const TerrainWeights *c[4] = { &terrain->splat[iz * terrain->n + ix], &terrain->splat[iz * terrain->n + ix + 1],
                                   &terrain->splat[(iz + 1) * terrain->n + ix], &terrain->splat[(iz + 1) * terrain->n + ix + 1] };
    const float k[4] = { (1 - fx) * (1 - fz), fx * (1 - fz), (1 - fx) * fz, fx * fz };
    for (int l = 0; l < TERRAIN_LAYERS; l++) {
        w[l] = 0;
        for (int i = 0; i < 4; i++) w[l] += k[i] * c[i]->w[l] / 255.0f;
    }
}

int Terrain_LayerAt(const Terrain *terrain, float x, float z) {
    if (!Terrain_Contains(terrain, x, z) || Terrain_IsHole(terrain, x, z)) return -1;
    float w[TERRAIN_LAYERS];
    Terrain_SplatAt(terrain, x, z, w);
    int best = 0;
    for (int l = 1; l < TERRAIN_LAYERS; l++) if (w[l] > w[best]) best = l;     // a tie goes to the lower layer
    return best;
}

const char *Terrain_SurfaceAt(const Terrain *terrain, float x, float z) {
    int l = Terrain_LayerAt(terrain, x, z);
    return l < 0 ? "" : terrain->layer_surface[l];
}

const char *Terrain_LayerSurface(const Terrain *terrain, int layer) { return terrain->layer_surface[clampi(layer, 0, TERRAIN_LAYERS - 1)]; }
void Terrain_SetLayerSurface(Terrain *terrain, int layer, const char *name) {
    if (layer >= 0 && layer < TERRAIN_LAYERS) snprintf(terrain->layer_surface[layer], sizeof terrain->layer_surface[layer], "%s", name ? name : "");
}

// Above the ground, or over a hole where there is none
static bool over_ground(const Terrain *terrain, Vector3 p) {
    return p.y - Terrain_HeightAt(terrain, p.x, p.z) > 0.0f || Terrain_IsHole(terrain, p.x, p.z);
}

bool Terrain_Raycast(const Terrain *terrain, Ray ray, float max_dist, Vector3 *hit) {
    float s = Terrain_Size(terrain);
    BoundingBox box = { { 0, terrain->min_h - 1.0f, 0 }, { s, terrain->max_h + 1.0f, s } };
    RayCollision rc = GetRayCollisionBox(ray, box);
    float t0 = 0.0f;
    Vector3 o = ray.position;
    bool inside = o.x >= 0 && o.x <= s && o.z >= 0 && o.z <= s && o.y >= box.min.y && o.y <= box.max.y;
    if (!inside) {
        if (!rc.hit) return false;
        t0 = rc.distance;
    }
    Vector3 dir = Vector3Normalize(ray.direction);
    float step = terrain->spacing * 0.5f, prev = t0;
    for (float d = t0; d <= max_dist; d += step) {
        Vector3 p = Vector3Add(o, Vector3Scale(dir, d));
        if (d > t0 && !Terrain_Contains(terrain, p.x, p.z)) break;      // left the grid
        if (over_ground(terrain, p)) { prev = d; continue; }
        if (d == t0) { if (hit) *hit = p; return true; }         // started underground
        float lo = prev, hi = d;                                 // narrow it down between the last two steps
        for (int i = 0; i < 12; i++) {
            float m = (lo + hi) * 0.5f;
            Vector3 q = Vector3Add(o, Vector3Scale(dir, m));
            if (over_ground(terrain, q)) lo = m; else hi = m;
        }
        if (hit) *hit = Vector3Add(o, Vector3Scale(dir, hi));
        return true;
    }
    return false;
}

// ---------- Brushes ----------

float Terrain_BrushWeight(const TerrainBrush *b, float dist) {
    if (b->radius <= 0.0f || dist >= b->radius) return 0.0f;
    float inner = b->radius * (1.0f - Clamp(b->falloff, 0.0f, 1.0f));
    if (dist <= inner) return 1.0f;
    float k = 1.0f - (dist - inner) / (b->radius - inner);
    return k * k * (3.0f - 2.0f * k);              // smoothstep: no ridge at the edge
}

// Holes work on cells: every cell whose centre is inside the brush (a hard edge, no falloff)
static void hole_brush(Terrain *terrain, const TerrainBrush *b) {
    float s = terrain->spacing;
    int x0 = clampi((int)floorf((b->center.x - b->radius) / s), 0, terrain->cells - 1);
    int x1 = clampi((int)floorf((b->center.x + b->radius) / s), 0, terrain->cells - 1);
    int z0 = clampi((int)floorf((b->center.y - b->radius) / s), 0, terrain->cells - 1);
    int z1 = clampi((int)floorf((b->center.y + b->radius) / s), 0, terrain->cells - 1);
    for (int iz = z0; iz <= z1; iz++)
        for (int ix = x0; ix <= x1; ix++) {
            float cx = (ix + 0.5f) * s - b->center.x, cz = (iz + 0.5f) * s - b->center.y;
            if (cx * cx + cz * cz <= b->radius * b->radius) Terrain_SetHole(terrain, ix, iz, b->op == TERRAIN_BRUSH_HOLE);
        }
}

void Terrain_ApplyBrush(Terrain *terrain, const TerrainBrush *b, float dt) {
    if (terrain->sw) { ts_brush(terrain, b, dt); return; }
    if (b->radius <= 0.0f || b->op >= TERRAIN_BRUSH_COUNT) return;
    if (b->op == TERRAIN_BRUSH_HOLE || b->op == TERRAIN_BRUSH_FILL) { hole_brush(terrain, b); return; }
    int x0 = clampi((int)floorf((b->center.x - b->radius) / terrain->spacing), 0, terrain->cells);
    int x1 = clampi((int)ceilf((b->center.x + b->radius) / terrain->spacing), 0, terrain->cells);
    int z0 = clampi((int)floorf((b->center.y - b->radius) / terrain->spacing), 0, terrain->cells);
    int z1 = clampi((int)ceilf((b->center.y + b->radius) / terrain->spacing), 0, terrain->cells);
    if (b->center.x + b->radius < 0 || b->center.y + b->radius < 0) return;
    if (b->center.x - b->radius > Terrain_Size(terrain) || b->center.y - b->radius > Terrain_Size(terrain)) return;

    int w = x1 - x0 + 1, d = z1 - z0 + 1;
    float *copy = NULL;
    if (b->op == TERRAIN_BRUSH_SMOOTH) {            // smoothing reads the heights before this frame
        copy = malloc((size_t)(w + 2) * (d + 2) * sizeof *copy);
        if (!copy) return;
        for (int z = -1; z <= d; z++)
            for (int x = -1; x <= w; x++) copy[(z + 1) * (w + 2) + (x + 1)] = H(terrain, x0 + x, z0 + z);
    }

    for (int iz = z0; iz <= z1; iz++) {
        for (int ix = x0; ix <= x1; ix++) {
            float wx = ix * terrain->spacing - b->center.x, wz = iz * terrain->spacing - b->center.y;
            float k = Terrain_BrushWeight(b, sqrtf(wx * wx + wz * wz));
            if (k <= 0.0f) continue;
            float h = terrain->h[iz * terrain->n + ix], amt = b->strength * dt * k;
            switch (b->op) {
            case TERRAIN_BRUSH_RAISE:   set_h(terrain, ix, iz, h + amt); break;
            case TERRAIN_BRUSH_LOWER:   set_h(terrain, ix, iz, h - amt); break;
            case TERRAIN_BRUSH_SMOOTH: {
                int cx = ix - x0 + 1, cz = iz - z0 + 1;
                float sum = 0;
                for (int oz = -1; oz <= 1; oz++)
                    for (int ox = -1; ox <= 1; ox++) sum += copy[(cz + oz) * (w + 2) + (cx + ox)];
                set_h(terrain, ix, iz, h + (sum / 9.0f - h) * Clamp(amt, 0.0f, 1.0f));
                break;
            }
            case TERRAIN_BRUSH_FLATTEN:
                set_h(terrain, ix, iz, h + (b->target_height - h) * Clamp(amt, 0.0f, 1.0f));
                break;
            case TERRAIN_BRUSH_NOISE: {
                float n = Noise_Fractal3((ix * terrain->spacing + terrain->origin_x) * 0.08f, 0.5f, (iz * terrain->spacing + terrain->origin_z) * 0.08f, 3);
                set_h(terrain, ix, iz, h + n * amt);
                break;
            }
            case TERRAIN_BRUSH_LEVEL:
                set_h(terrain, ix, iz, h + (b->target_height - h) * k);   // k: 1 inside, easing out to the edge
                break;
            case TERRAIN_BRUSH_PAINT: {
                int L = clampi(b->layer, 0, TERRAIN_LAYERS - 1);
                TerrainWeights *c = &terrain->splat[iz * terrain->n + ix];
                touch(terrain, ix, iz);
                *c = lay(*c, L, Clamp(c->w[L] / 255.0f + Clamp(amt * 0.5f, 0.0f, 1.0f), 0.0f, 1.0f));
                break;
            }
            default: break;
            }
        }
    }
    free(copy);
    dirty_rect(terrain, x0, z0, x1, z1);
}

// ---------- From scripts ----------

static void dab(Terrain *terrain, TerrainBrush b) {
    if (terrain && isfinite(b.center.x) && isfinite(b.center.y) && isfinite(b.radius)) Terrain_ApplyBrush(terrain, &b, 1.0f);
}
void Terrain_Raise(Terrain *terrain, float x, float z, float radius, float metres) {
    dab(terrain, (TerrainBrush){ .op = TERRAIN_BRUSH_RAISE, .center = { x, z }, .radius = radius, .strength = metres, .falloff = 1 });
}
void Terrain_Flatten(Terrain *terrain, float x, float z, float radius, float height) {
    dab(terrain, (TerrainBrush){ .op = TERRAIN_BRUSH_LEVEL, .center = { x, z }, .radius = radius, .target_height = height, .falloff = 0.33f });
}
void Terrain_Paint(Terrain *terrain, float x, float z, float radius, int layer, float amount) {
    dab(terrain, (TerrainBrush){ .op = TERRAIN_BRUSH_PAINT, .center = { x, z }, .radius = radius, .layer = layer, .strength = amount * 2, .falloff = 0.5f });
}
void Terrain_CutHole(Terrain *terrain, float x, float z, float radius, bool open) {
    dab(terrain, (TerrainBrush){ .op = open ? TERRAIN_BRUSH_HOLE : TERRAIN_BRUSH_FILL, .center = { x, z }, .radius = radius });
}

// ---------- Roads ----------

// Closest point of the polyline to (x, z): its distance, and the road's height there
static float road_nearest(const Vector3 *p, int n, float x, float z, float *y) {
    float best = 1e30f;
    for (int i = 0; i + 1 < n; i++) {
        float ax = p[i].x, az = p[i].z, bx = p[i + 1].x, bz = p[i + 1].z;
        float dx = bx - ax, dz = bz - az, len2 = dx * dx + dz * dz;
        float u = len2 > 1e-9f ? Clamp(((x - ax) * dx + (z - az) * dz) / len2, 0.0f, 1.0f) : 0.0f;
        float px = ax + dx * u - x, pz = az + dz * u - z, d2 = px * px + pz * pz;
        if (d2 < best) { best = d2; *y = p[i].y + (p[i + 1].y - p[i].y) * u; }
    }
    return sqrtf(best);
}

void Terrain_ApplyRoad(Terrain *terrain, const Vector3 *pts, int n, const TerrainRoad *road) {
    if (!pts || n < 2 || !road || road->width <= 0.0f) return;
    if (terrain->sw) { ts_road(terrain, pts, n, road); return; }
    float half = road->width * 0.5f, shoulder = fmaxf(road->shoulder, 0.0f), reach = half + fmaxf(shoulder, terrain->spacing);
    float lo_x = pts[0].x, hi_x = pts[0].x, lo_z = pts[0].z, hi_z = pts[0].z;
    for (int i = 1; i < n; i++) {
        lo_x = fminf(lo_x, pts[i].x); hi_x = fmaxf(hi_x, pts[i].x);
        lo_z = fminf(lo_z, pts[i].z); hi_z = fmaxf(hi_z, pts[i].z);
    }
    int x0 = clampi((int)floorf((lo_x - reach) / terrain->spacing), 0, terrain->cells), x1 = clampi((int)ceilf((hi_x + reach) / terrain->spacing), 0, terrain->cells);
    int z0 = clampi((int)floorf((lo_z - reach) / terrain->spacing), 0, terrain->cells), z1 = clampi((int)ceilf((hi_z + reach) / terrain->spacing), 0, terrain->cells);
    int L = clampi(road->layer, 0, TERRAIN_LAYERS - 1);
    for (int iz = z0; iz <= z1; iz++)
        for (int ix = x0; ix <= x1; ix++) {
            float y = pts[0].y, d = road_nearest(pts, n, ix * terrain->spacing, iz * terrain->spacing, &y);
            if (d > reach) continue;
            if (road->level) {
                float k = d <= half ? 1.0f : (shoulder > 0.0f && d < half + shoulder) ? 1.0f - (d - half) / shoulder : 0.0f;
                k = k * k * (3.0f - 2.0f * k);
                if (k > 0.0f) set_h(terrain, ix, iz, terrain->h[iz * terrain->n + ix] + (y - terrain->h[iz * terrain->n + ix]) * k);
            }
            if (road->layer >= 0) {
                float kp = d <= half ? 1.0f : d < half + terrain->spacing ? 1.0f - (d - half) / terrain->spacing : 0.0f;
                if (kp <= 0.0f) continue;
                TerrainWeights *c = &terrain->splat[iz * terrain->n + ix];
                touch(terrain, ix, iz);
                *c = lay(*c, L, fmaxf(c->w[L] / 255.0f, kp));
            }
        }
    dirty_rect(terrain, x0, z0, x1, z1);
}

// ---------- Undo ----------

void Terrain_BeginEdit(Terrain *terrain) {
    if (terrain->sw) { ts_begin_edit(terrain); return; }
    terrain->editing = false;
    terrain->blocks = (terrain->n + UNDO_BLOCK - 1) / UNDO_BLOCK;
    if (!terrain->slot) terrain->slot = malloc((size_t)terrain->blocks * terrain->blocks * sizeof *terrain->slot);
    if (!terrain->slot) return;
    memset(terrain->slot, 0xff, (size_t)terrain->blocks * terrain->blocks * sizeof *terrain->slot);   // all -1
    terrain->saved_count = 0;
    terrain->editing = true;
}

static bool block_same(const UndoBlock *b) {
    for (int z = 0; z < b->d; z++) {
        int i = z * UNDO_BLOCK;
        if (memcmp(b->before_h + i, b->after_h + i, b->w * sizeof(float)) ||
            memcmp(b->before_s + i, b->after_s + i, b->w * sizeof(TerrainWeights)) ||
            memcmp(b->before_k + i, b->after_k + i, b->w)) return false;
    }
    return true;
}

TerrainUndo *Terrain_EndEdit(Terrain *terrain) {
    if (terrain->sw) return ts_end_edit(terrain);
    if (!terrain->editing) return NULL;
    terrain->editing = false;
    int kept = 0;                                   // blocks that really changed move to the front
    for (int i = 0; i < terrain->saved_count; i++) {
        UndoBlock *b = &terrain->saved[i];
        block_read(terrain, b, b->after_h, b->after_s, b->after_k);
        if (block_same(b)) continue;
        if (kept != i) terrain->saved[kept] = *b;
        kept++;
    }
    terrain->saved_count = 0;
    TerrainUndo *u = NULL;
    if (kept) {
        u = malloc(sizeof *u);
        UndoBlock *blk = malloc((size_t)kept * sizeof *blk);
        if (!u || !blk) { free(u); free(blk); return NULL; }
        memcpy(blk, terrain->saved, (size_t)kept * sizeof *blk);
        memset(u, 0, sizeof *u);
        u->block = blk; u->count = kept;
    }
    if (terrain->saved_cap > 256) { free(terrain->saved); terrain->saved = NULL; terrain->saved_cap = 0; }   // a big edit's buffer
    return u;
}

static void put_back(Terrain *terrain, const TerrainUndo *u, bool after) {
    for (int i = 0; i < u->count; i++) {
        const UndoBlock *b = &u->block[i];
        if (b->x0 + b->w > terrain->n || b->z0 + b->d > terrain->n) continue;     // from another terrain
        const float *h = after ? b->after_h : b->before_h;
        const TerrainWeights *s = after ? b->after_s : b->before_s;
        const uint8_t *k = after ? b->after_k : b->before_k;
        for (int z = 0; z < b->d; z++) {
            size_t dst = (size_t)(b->z0 + z) * terrain->n + b->x0;
            for (int x = 0; x < b->w; x++) terrain->hole_cells += (k[z * UNDO_BLOCK + x] != 0) - (terrain->hole[dst + x] != 0);
            memcpy(terrain->hole + dst, k + z * UNDO_BLOCK, b->w);
            for (int x = 0; x < b->w; x++) {
                float v = h[z * UNDO_BLOCK + x];
                if (v < terrain->min_h) terrain->min_h = v;
                if (v > terrain->max_h) terrain->max_h = v;
            }
            memcpy(terrain->h + dst, h + z * UNDO_BLOCK, b->w * sizeof(float));
            memcpy(terrain->splat + dst, s + z * UNDO_BLOCK, b->w * sizeof(TerrainWeights));
        }
        dirty_rect(terrain, b->x0, b->z0, b->x0 + b->w - 1, b->z0 + b->d - 1);
    }
}

void Terrain_Undo(Terrain *terrain, const TerrainUndo *u) {
    if (!u) return;
    if (terrain->sw) ts_undo(terrain, u, false); else put_back(terrain, u, false);
}
void Terrain_Redo(Terrain *terrain, const TerrainUndo *u) {
    if (!u) return;
    if (terrain->sw) ts_undo(terrain, u, true); else put_back(terrain, u, true);
}

int Terrain_UndoBytes(const TerrainUndo *u) {
    if (!u) return 0;
    int bytes = (int)(sizeof *u + (size_t)u->count * sizeof(UndoBlock));
    for (int i = 0; i < u->parts; i++) bytes += Terrain_UndoBytes(u->part[i]);
    return bytes;
}

int Terrain_UndoBlocks(const TerrainUndo *u) {
    if (!u) return 0;
    int n = u->count;
    for (int i = 0; i < u->parts; i++) n += Terrain_UndoBlocks(u->part[i]);
    return n;
}

void Terrain_FreeUndo(TerrainUndo *u) {
    if (!u) return;
    for (int i = 0; i < u->parts; i++) Terrain_FreeUndo(u->part[i]);
    free(u->part);
    free(u->part_region);
    free(u->block);
    free(u);
}

// ---------- Look ----------

void Terrain_SetLayer(Terrain *terrain, int layer, Texture2D tex, Color tint, float tiling) {
    if (layer < 0 || layer >= TERRAIN_LAYERS) return;
    terrain->layer_tex[layer] = tex;
    terrain->layer_tint[layer] = tint;
    terrain->layer_tiling[layer] = tiling > 0.0f ? tiling : 0.25f;
}

Color Terrain_LayerTint(const Terrain *terrain, int layer)   { return terrain->layer_tint[clampi(layer, 0, TERRAIN_LAYERS - 1)]; }
float Terrain_LayerTiling(const Terrain *terrain, int layer) { return terrain->layer_tiling[clampi(layer, 0, TERRAIN_LAYERS - 1)]; }
void Terrain_SetLayerTiling(Terrain *terrain, int layer, float tiling) {
    if (layer >= 0 && layer < TERRAIN_LAYERS) terrain->layer_tiling[layer] = tiling > 0.0f ? tiling : 0.25f;
}
const char *Terrain_LayerTexture(const Terrain *terrain, int layer) { return terrain->layer_path[clampi(layer, 0, TERRAIN_LAYERS - 1)]; }
void Terrain_SetLayerTexture(Terrain *terrain, int layer, const char *path) {
    if (layer < 0 || layer >= TERRAIN_LAYERS) return;
    snprintf(terrain->layer_path[layer], sizeof terrain->layer_path[layer], "%s", path ? path : "");
    if (!terrain->layer_path[layer][0]) terrain->layer_tex[layer] = (Texture2D){ 0 };
}
void  Terrain_SetLayerTint(Terrain *terrain, int layer, Color tint) {
    if (layer < 0 || layer >= TERRAIN_LAYERS || memcmp(&terrain->layer_tint[layer], &tint, sizeof tint) == 0) return;
    terrain->layer_tint[layer] = tint;
    terrain->tints_changed = true;
}
TerrainGround Terrain_Ground(const Terrain *terrain) { return terrain->ground; }
void Terrain_SetGround(Terrain *terrain, TerrainGround g) { terrain->ground = (TerrainGround){ Clamp(g.blend, 0, 1), Clamp(g.cliffs, 0, 1), Clamp(g.variation, 0, 1) }; }
bool Terrain_TintsChanged(const Terrain *terrain) { return terrain && terrain->tints_changed; }

// ---------- Meshes ----------

static int imin(int a, int b) { return a < b ? a : b; }

static bool quad_has_hole(const Terrain *terrain, int ix, int iz, int step) {
    if (!terrain->hole_cells) return false;
    for (int z = 0; z < step; z++)
        for (int x = 0; x < step; x++)
            if (Terrain_GetHole(terrain, ix + x, iz + z)) return true;
    return false;
}

// Geomorphing: how far a vertex of a level with this step moves (in height) to lie on the surface of the
// next coarser level, step * 2, which is triangulated the same way as build_mesh does (a, b, c / c, b, d
// over each cell). (ix, iz): the vertex's sample; (bx, bz): the tile's first sample. 0 for the coarsest level.
float terrain_morph_dy(const Terrain *terrain, int bx, int bz, int ix, int iz, int step) {
    int s2 = step * 2;
    if (step >= (1 << (LODS - 1))) return 0.0f;
    int x = ix - bx, z = iz - bz;
    if (x < 0 || z < 0 || x > TERRAIN_TILE || z > TERRAIN_TILE) return 0.0f;      // (a skirt vertex is on the grid's edge too)
    if (x % s2 == 0 && z % s2 == 0) return 0.0f;                                  // on the coarse grid already
    int x0 = x - x % s2, z0 = z - z % s2;
    float u = (float)(x - x0) / (float)s2, vv = (float)(z - z0) / (float)s2;
    // A vertex on the tile's far edge has x0 or z0 == TILE, so the + s2 corners lie outside the tile (past the row,
    // or past the array on the last tile row). Their weight is 0 there; clamp so the read stays inside the grid.
    #define H_(dx_, dz_) terrain->h[imin(bz + z0 + (dz_), terrain->n - 1) * terrain->n + imin(bx + x0 + (dx_), terrain->n - 1)]
    float a = H_(0, 0), b = H_(0, s2), c = H_(s2, 0), d = H_(s2, s2);
    #undef H_
    float coarse = u + vv <= 1.0f ? a + u * (c - a) + vv * (b - a)
                                  : d + (1.0f - u) * (b - d) + (1.0f - vv) * (c - d);
    return coarse - terrain->h[iz * terrain->n + ix];
}

// A vertex's layer weights: the first four are its colour, the others take the place of its tangent
void terrain_put_weights(Mesh *m, int v, TerrainWeights c) {
    memcpy(m->colors + v * 4, c.w, 4);
    for (int i = 0; i < 4; i++) m->tangents[v * 4 + i] = c.w[4 + i] / 255.0f;
}

// One tile at one level of detail: a grid every 'step' samples, plus a skirt around it
static Mesh build_mesh(const Terrain *terrain, int tx, int tz, int step) {
    int q = TERRAIN_TILE / step, side = q + 1;
    int grid = side * side, skirt = 4 * side;
    Mesh m = { 0 };
    m.vertexCount   = grid + skirt;
    m.triangleCount = q * q * 2 + 4 * q * 2;
    m.vertices  = MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.normals   = MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.texcoords = MemAlloc(m.vertexCount * 2 * sizeof(float));
    m.colors    = MemAlloc(m.vertexCount * 4);
    m.tangents  = MemAlloc(m.vertexCount * 4 * sizeof(float));      // the weights of layers 4 to 7
    m.texcoords2 = MemAlloc(m.vertexCount * 2 * sizeof(float));     // x: height change to the coarser level's surface (geomorphing)
    m.indices   = MemAlloc(m.triangleCount * 3 * sizeof(unsigned short));

    int bx = tx * TERRAIN_TILE, bz = tz * TERRAIN_TILE;
    // How far the skirt hangs: it covers the cracks where a neighbour tile has another level
    // of detail. Nothing covers it from outside the terrain, so it shrinks to nothing toward
    // the terrain's outer edges (else the terrain shows walls hanging under its border). A
    // region of a world has neighbours: its skirt stays (the far mesh and the next region meet there).
    float drop = terrain->spacing * step * 2.0f + 1.0f;
    #define SKIRT(ix_, iz_) (terrain->owner ? drop : fminf(drop, 0.25f * terrain->spacing * (float)imin(imin((ix_), terrain->n - 1 - (ix_)), imin((iz_), terrain->n - 1 - (iz_)))))
    int v = 0;
    #define PUT(ix_, iz_, dy_) do { \
        int ix = (ix_), iz = (iz_); \
        float wx = ix * terrain->spacing + terrain->origin_x, wz = iz * terrain->spacing + terrain->origin_z; \
        Vector3 nn = sample_normal(terrain, ix, iz); \
        m.vertices[v * 3 + 0] = wx; m.vertices[v * 3 + 1] = terrain->h[iz * terrain->n + ix] - (dy_); m.vertices[v * 3 + 2] = wz; \
        m.normals[v * 3 + 0] = nn.x; m.normals[v * 3 + 1] = nn.y; m.normals[v * 3 + 2] = nn.z; \
        m.texcoords[v * 2 + 0] = wx; m.texcoords[v * 2 + 1] = wz; \
        m.texcoords2[v * 2 + 0] = terrain_morph_dy(terrain, bx, bz, ix, iz, step); m.texcoords2[v * 2 + 1] = 0.0f; \
        terrain_put_weights(&m, v, terrain->splat[iz * terrain->n + ix]); \
        v++; } while (0)

    for (int z = 0; z < side; z++)
        for (int x = 0; x < side; x++) PUT(bx + x * step, bz + z * step, 0.0f);
    // Skirt: the four edges again, lowered. Edge e runs along: 0 top (z=0), 1 bottom, 2 left (x=0), 3 right
    for (int e = 0; e < 4; e++)
        for (int i = 0; i < side; i++) {
            int x = e < 2 ? i : (e == 2 ? 0 : q), z = e < 2 ? (e == 0 ? 0 : q) : i;
            PUT(bx + x * step, bz + z * step, SKIRT(bx + x * step, bz + z * step));
        }
    #undef PUT
    #undef SKIRT

    int k = 0;
    // A quad covers step x step cells: it is left out when any of them is a hole
    #define QUAD_HOLE(qx_, qz_) quad_has_hole(terrain, bx + (qx_) * step, bz + (qz_) * step, step)
    for (int z = 0; z < q; z++)
        for (int x = 0; x < q; x++) {
            if (QUAD_HOLE(x, z)) continue;
            unsigned short a = (unsigned short)(z * side + x), b = (unsigned short)(a + side);
            unsigned short c = (unsigned short)(a + 1), d = (unsigned short)(b + 1);
            m.indices[k++] = a; m.indices[k++] = b; m.indices[k++] = c;
            m.indices[k++] = c; m.indices[k++] = b; m.indices[k++] = d;
        }
    for (int e = 0; e < 4; e++)
        for (int i = 0; i < q; i++) {
            int x = e < 2 ? i : (e == 2 ? 0 : q), z = e < 2 ? (e == 0 ? 0 : q) : i;
            int x2 = e < 2 ? i + 1 : x, z2 = e < 2 ? z : i + 1;
            int qx = e < 2 ? i : (e == 2 ? 0 : q - 1), qz = e < 2 ? (e == 0 ? 0 : q - 1) : i;
            if (QUAD_HOLE(qx, qz)) continue;                  // no skirt under a hole at the tile's edge
            unsigned short top0 = (unsigned short)(z * side + x), top1 = (unsigned short)(z2 * side + x2);
            unsigned short low0 = (unsigned short)(grid + e * side + i), low1 = (unsigned short)(low0 + 1);
            m.indices[k++] = top0; m.indices[k++] = low0; m.indices[k++] = top1;
            m.indices[k++] = top1; m.indices[k++] = low0; m.indices[k++] = low1;
        }
    #undef QUAD_HOLE
    m.triangleCount = k / 3;
    UploadMesh(&m, false);
    if (m.vaoId) {                       // the graphics card has it now: do not keep a second copy
        MemFree(m.vertices); MemFree(m.normals); MemFree(m.texcoords); MemFree(m.colors); MemFree(m.tangents); MemFree(m.texcoords2); MemFree(m.indices);
        m.vertices = NULL; m.normals = NULL; m.texcoords = NULL; m.colors = NULL; m.tangents = NULL; m.texcoords2 = NULL; m.indices = NULL;
    }
    return m;
}

// The heights changed: forget the meshes and measure the tile again
static void tile_refresh(Terrain *terrain, int tx, int tz) {
    Tile *tl = &terrain->tile[tz * terrain->tiles + tx];
    tile_unload(tl);
    float lo = 1e30f, hi = -1e30f;
    for (int z = 0; z <= TERRAIN_TILE; z++)
        for (int x = 0; x <= TERRAIN_TILE; x++) {
            float h = terrain->h[(tz * TERRAIN_TILE + z) * terrain->n + tx * TERRAIN_TILE + x];
            if (h < lo) lo = h;
            if (h > hi) hi = h;
        }
    tl->min_y = lo; tl->max_y = hi;
    tl->built = true;
}

// ---------- Drawing ----------

static void draw_tiles(Terrain *terrain, Vector3 eye, RenderShader with);

void Terrain_Draw(Terrain *terrain, Vector3 eye) {
    shader_init();
    PROFILE_ZONE(z, "Terrain");
    Profiler_Begin(z);
    draw_tiles(terrain, eye, shader);
    Profiler_End(z);
    Hooks_RunDrawNow(DRAW_AFTER_TERRAIN);
}

void Terrain_DrawWith(Terrain *terrain, Vector3 eye, RenderShader s) { draw_tiles(terrain, eye, s); }

void terrain_ensure_shader(void) { shader_init(); }
RenderShader terrain_shader(void) { return shader; }
void terrain_reset_drawn(void) { tiles_drawn = 0; }

void terrain_pass_begin(TerrainPass *p, const Terrain *terrain, Vector3 eye, RenderShader with) {
    TerrainOverlayDraw overlay_images = { 0 };
    p->own = with.id == shader.id;
    GroundImages ground = p->own ? GroundLayers_Of(terrain) : (GroundImages){ 0 };
    float tint[TERRAIN_LAYERS * 4], tiling[TERRAIN_LAYERS];
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        tint[i * 4 + 0] = terrain->layer_tint[i].r / 255.0f; tint[i * 4 + 1] = terrain->layer_tint[i].g / 255.0f;
        tint[i * 4 + 2] = terrain->layer_tint[i].b / 255.0f; tint[i * 4 + 3] = (float)ground.slice[i];
        tiling[i] = terrain->layer_tiling[i];
    }
    if (p->own) {
        Render_SetUniform(shader, loc_tint, tint, (int)sizeof tint);
        Render_SetUniform(shader, loc_tiling, tiling, (int)sizeof tiling);
        const float how[4] = { terrain->ground.blend * 14.0f, terrain->ground.cliffs, terrain->ground.variation };
        Render_SetUniform(shader, loc_how, how, 16);
        Lighting_Apply(shader, &locs, eye);
        for (int k = 0; k < 4; k++) if (loc_uparam[k] >= 0) Render_SetUniform(shader, loc_uparam[k], surf_param + k * 4, 16);
        if (loc_utime >= 0) { float tm = (float)GetTime(); Render_SetUniform(shader, loc_utime, &tm, 4); }
        TerrainOverlayDraw ov;
        bool have = terrain_overlay_prepare((Terrain *)terrain, &ov);
        if (!have) memset(&ov, 0, sizeof ov);
        static float none[TERRAIN_MAX_DECALS * 4];       // zeros
        if (loc_ov_rect >= 0) Render_SetUniform(shader, loc_ov_rect, ov.rect, (int)sizeof ov.rect);
        if (loc_ov_on >= 0) Render_SetUniform(shader, loc_ov_on, ov.on, (int)sizeof ov.on);
        if (loc_decal_a >= 0) Render_SetUniform(shader, loc_decal_a, ov.decal_a ? ov.decal_a : none, (int)sizeof none);
        if (loc_decal_b >= 0) Render_SetUniform(shader, loc_decal_b, ov.decal_b ? ov.decal_b : none, (int)sizeof none);
        if (loc_decal_c >= 0) Render_SetUniform(shader, loc_decal_c, ov.decal_c ? ov.decal_c : none, (int)sizeof none);
        overlay_images = ov;
    }
    memset(&p->d, 0, sizeof p->d);
    p->d.shader = with;
    p->d.model = MatrixIdentity();
    for (int i = 0; i < 2 && p->own; i++)
        if (tex_ground[i] >= 0 && tex_ground[i] < RENDER_MAX_IMAGES) p->d.images[tex_ground[i]] = ground.image[i];
    for (int i = 0; i < 2 && p->own; i++)
        if (tex_overlay[i] >= 0 && tex_overlay[i] < RENDER_MAX_IMAGES) p->d.images[tex_overlay[i]] = overlay_images.image[i];
    for (int i = 0; i < 4 && p->own; i++)
        if (tex_umap[i] >= 0 && tex_umap[i] < RENDER_MAX_IMAGES) p->d.images[tex_umap[i]].id = surf_map[i];
    if (p->own && tex_decal >= 0 && tex_decal < RENDER_MAX_IMAGES) p->d.images[tex_decal] = overlay_images.decal_image;
    // The four side planes of the view. A point behind the camera fails the left and right ones together.
    Matrix m = MatrixMultiply(Render_View(), Render_Projection());
    const float r0[4] = { m.m0, m.m4, m.m8, m.m12 }, r1[4] = { m.m1, m.m5, m.m9, m.m13 }, r3[4] = { m.m3, m.m7, m.m11, m.m15 };
    for (int k = 0; k < 4; k++) {
        const float *row = k < 2 ? r0 : r1;
        float sign = (k & 1) ? -1.0f : 1.0f;
        for (int i = 0; i < 4; i++) p->plane[k][i] = r3[i] + sign * row[i];
    }
    p->cull = p->own;
    p->saved = Render_GetState();
    RenderState st = p->saved;
    st.cull = RENDER_CULL_NONE;        // skirts are seen from both sides
    st.wire = wireframe && p->own;
    Render_SetState(st);
}

void terrain_pass_end(TerrainPass *p) { Render_SetState(p->saved); }

bool terrain_pass_sees(const TerrainPass *p, Vector3 mn, Vector3 mx) {
    if (!p->cull) return true;
    for (int k = 0; k < 4; k++) {
        const float *q = p->plane[k];
        // the corner farthest along the plane's normal: if even that is behind it, the box is out
        float x = q[0] >= 0 ? mx.x : mn.x, y = q[1] >= 0 ? mx.y : mn.y, z = q[2] >= 0 ? mx.z : mn.z;
        if (q[0] * x + q[1] * y + q[2] * z + q[3] < 0) return false;
    }
    return true;
}

void terrain_pass_mesh(TerrainPass *p, const Mesh *m, float morph) {
    if (!m->vboId) return;
    if (p->own && loc_morph >= 0) Render_SetUniform(shader, loc_morph, &morph, 4);
    for (int a = 0; a < RENDER_MESH_ATTRS; a++) p->d.attrs[a].id = m->vboId[a];   // raylib's locations are RenderAttr's
    p->d.indices.id = m->vboId[6];                                                // RL_DEFAULT_SHADER_ATTRIB_LOCATION_INDICES
    p->d.count = m->triangleCount * 3;
    Render_Draw(&p->d);
}

// The level of detail for a tile 'dist' tiles away. 'prev' is what it used last (0 = none): a tile
// keeps it until it is well past the border, so a camera hovering at one does not flicker.
static int pick_lod(float dist, int prev) {
    static const float edge[LODS - 1] = { 3.0f, 6.0f, 12.0f };
    int lod = 0;
    if (prev > 0) {
        lod = prev - 1;
        while (lod < LODS - 1 && dist > edge[lod] * 1.12f) lod++;
        while (lod > 0 && dist < edge[lod - 1] * 0.88f) lod--;
    } else {
        while (lod < LODS - 1 && dist >= edge[lod]) lod++;
    }
    return lod;
}

// How far a tile's mesh of level 'lod' has moved toward the next coarser level at 'dist' tiles: none until
// a little before its border, all of it by the border where the level is dropped (counting the lower
// side of pick_lod's margin), so the switch to the coarser mesh changes nothing you can see.
static float morph_amount(int lod, float dist) {
    static const float edge[LODS - 1] = { 3.0f, 6.0f, 12.0f };
    if (lod >= LODS - 1) return 0.0f;
    float lo = edge[lod] * 0.60f, hi = edge[lod] * 0.88f;
    float k = Clamp((dist - lo) / (hi - lo), 0.0f, 1.0f);
    return k * k * (3.0f - 2.0f * k);
}

int terrain_pass_region(TerrainPass *p, Terrain *terrain, Vector3 eye, int *budget) {
    float tile_m = TERRAIN_TILE * terrain->spacing;
    int missing = 0;
    float size = terrain->cells * terrain->spacing, drop = terrain->spacing * 16.0f + 1.0f;          // the longest skirt
    if (!terrain_pass_sees(p, (Vector3){ terrain->origin_x, terrain->min_h - drop, terrain->origin_z }, (Vector3){ terrain->origin_x + size, terrain->max_h, terrain->origin_z + size })) return 0;
    for (int tz = 0; tz < terrain->tiles; tz++) {
        for (int tx = 0; tx < terrain->tiles; tx++) {
            Tile *tl = &terrain->tile[tz * terrain->tiles + tx];
            bool forced = false;
            if (!tl->built) {
                forced = tl->have != 0;                 // it was showing: edited, so draw it again at once
                tile_refresh(terrain, tx, tz);
            }
            Vector3 c = { terrain->origin_x + (tx + 0.5f) * tile_m, (tl->min_y + tl->max_y) * 0.5f, terrain->origin_z + (tz + 0.5f) * tile_m };
            if (!forced && !terrain_pass_sees(p, (Vector3){ c.x - tile_m * 0.5f, tl->min_y - drop, c.z - tile_m * 0.5f }, (Vector3){ c.x + tile_m * 0.5f, tl->max_y, c.z + tile_m * 0.5f })) continue;
            float dist = Vector3Distance(eye, c) / tile_m;
            int lod = pick_lod(dist, tl->lod);
            tl->lod = (int8_t)(lod + 1);
            int use = lod;
            if (!(tl->have & (1u << lod))) {
                if (forced || *budget < 0 || *budget > 0) {
                    tl->mesh[lod] = build_mesh(terrain, tx, tz, 1 << lod);
                    tl->have |= (uint8_t)(1u << lod);
                    if (!forced && *budget > 0) (*budget)--;
                } else {                                // out of time this frame: another level will do
                    use = -1;
                    for (int d = 1; d < LODS && use < 0; d++) {
                        if (lod - d >= 0 && (tl->have & (1u << (lod - d)))) use = lod - d;
                        else if (lod + d < LODS && (tl->have & (1u << (lod + d)))) use = lod + d;
                    }
                    if (use < 0) { missing++; continue; }
                }
            }
            if (use == lod && terrain->evict_lods)                // the big meshes go; the coarse ones are small, and likely next
                for (int l = 0; l < 2; l++) if (l != lod && (tl->have & (1u << l))) tile_free_lod(tl, l);
            const Mesh *m = &tl->mesh[use];
            if (!m->vboId) continue;
            terrain_pass_mesh(p, m, morph_amount(use, dist));
            tiles_drawn++;
        }
    }
    return missing;
}

static void draw_tiles(Terrain *terrain, Vector3 eye, RenderShader with) {
    if (terrain->sw) { ts_draw(terrain, eye, with); return; }
    TerrainPass p;
    terrain_pass_begin(&p, terrain, eye, with);
    tiles_drawn = 0;
    int budget = -1;
    terrain_pass_region(&p, terrain, eye, &budget);
    terrain_pass_end(&p);
}

// ---------- Saving ----------

bool Terrain_Write(const Terrain *terrain, SaveFile *sf) {
    if (terrain->sw) return false;                      // a world is files, not a section
    size_t count = (size_t)terrain->n * terrain->n;
    ByteWriter *w = SaveFile_BeginSection(sf, "TRRN", (int)(16 + count * 4));
    if (!w) return false;
    Bytes_PutU32(w, FILE_VERSION);
    Bytes_PutI32(w, terrain->cells);
    Bytes_PutF32(w, terrain->spacing);
    for (size_t i = 0; i < count; i++) Bytes_PutF32(w, terrain->h[i]);
    if (!SaveFile_EndSection(sf)) return false;

    for (int half = 0; half < (terrain_uses_more(terrain->splat, count) ? 2 : 1); half++) {      // layers 0..3, and 4..7 if any is painted
        w = SaveFile_BeginSection(sf, half ? "TSP2" : "TSPL", (int)(8 + count * 4));
        if (!w) return false;
        Bytes_PutU32(w, FILE_VERSION);
        for (size_t i = 0; i < count; i++) Bytes_PutBytes(w, terrain->splat[i].w + half * 4, 4);
        if (!SaveFile_EndSection(sf)) return false;
    }

    w = SaveFile_BeginSection(sf, "TLAY", 8 + TERRAIN_LAYERS * 8);
    if (!w) return false;
    Bytes_PutU32(w, FILE_VERSION);
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        Bytes_PutBytes(w, &terrain->layer_tint[i], 4);
        Bytes_PutF32(w, terrain->layer_tiling[i]);
    }
    if (!SaveFile_EndSection(sf)) return false;
    if (!terrain->hole_cells) return true;
    w = SaveFile_BeginSection(sf, "THOL", (int)(8 + count));
    if (!w) return false;
    Bytes_PutU32(w, FILE_VERSION);
    Bytes_PutBytes(w, terrain->hole, (int)count);
    return SaveFile_EndSection(sf);
}

Terrain *Terrain_Read(const SaveFile *sf) {
    ByteReader r;
    if (!SaveFile_Find(sf, "TRRN", &r)) return NULL;
    uint32_t version = Bytes_U32(&r);
    int cells = Bytes_I32(&r);
    float spacing = Bytes_F32(&r);
    if (!r.ok || version != FILE_VERSION || cells < TERRAIN_MIN_CELLS || cells > TERRAIN_MAX_CELLS ||
        cells % TERRAIN_TILE != 0 || !(spacing > 0.05f) || !isfinite(spacing)) {
        Log_Error("Terrain: unreadable height section");
        return NULL;
    }
    Terrain *terrain = Terrain_Create(cells, spacing);
    if (!terrain) return NULL;
    size_t count = (size_t)terrain->n * terrain->n;
    terrain->min_h = 1e30f; terrain->max_h = -1e30f;
    for (size_t i = 0; i < count; i++) {
        float h = Bytes_F32(&r);
        if (!isfinite(h)) h = 0.0f;
        terrain->h[i] = h;
        if (h < terrain->min_h) terrain->min_h = h;
        if (h > terrain->max_h) terrain->max_h = h;
    }
    if (!Bytes_Done(&r)) { Log_Error("Terrain: height section is the wrong size"); Terrain_Free(terrain); return NULL; }

    for (int half = 0; half < 2; half++) {
        if (!SaveFile_Find(sf, half ? "TSP2" : "TSPL", &r) || Bytes_U32(&r) != FILE_VERSION) continue;
        for (size_t i = 0; i < count && r.ok; i++) Bytes_Get(&r, terrain->splat[i].w + half * 4, 4);
        if (!r.ok) for (size_t i = 0; i < count; i++) terrain->splat[i] = TERRAIN_FIRST_LAYER;
    }
    if (SaveFile_Find(sf, "THOL", &r) && Bytes_U32(&r) == FILE_VERSION) {
        Bytes_Get(&r, terrain->hole, (int)count);
        if (r.ok) {
            for (int z = 0; z < terrain->n; z++)
                for (int x = 0; x < terrain->n; x++) {
                    uint8_t *k = &terrain->hole[z * terrain->n + x];
                    *k = (*k && x < terrain->cells && z < terrain->cells) ? 1 : 0;
                    terrain->hole_cells += *k;
                }
        } else memset(terrain->hole, 0, count);
    }
    if (SaveFile_Find(sf, "TLAY", &r) && Bytes_U32(&r) == FILE_VERSION) {
        for (int i = 0; i < TERRAIN_LAYERS; i++) {
            Color c; float k;
            Bytes_Get(&r, &c, 4);
            k = Bytes_F32(&r);
            if (!r.ok) break;
            terrain->layer_tint[i] = c;
            terrain->layer_tiling[i] = (isfinite(k) && k > 0.0f) ? k : 0.25f;
        }
    }
    return terrain;
}

// ---------- Terrain files: JSON plus raw sidecars ----------
//
// Terrain_Save writes "<name>.terrain" as JSON (see terrain.h) and the two big arrays
// next to it as raw files. Terrain_Load also still reads the old binary section files.

#define JSON_MAX_BYTES  (1 << 20)            // the description is tiny; refuse anything huge
#define PATH_MAX_LEN    1024

// The folder part of 'path' (with its trailing slash), or "" when there is none.
static void path_dir(const char *path, char *out, size_t cap) {
    const char *slash = NULL;
    for (const char *p = path; *p; p++) if (*p == '/' || *p == '\\') slash = p;
    size_t len = slash ? (size_t)(slash - path) + 1 : 0;
    if (len >= cap) len = 0;
    memcpy(out, path, len);
    out[len] = '\0';
}

// The file name of 'path' without its last extension: "a/main.terrain" -> "main".
static void path_stem(const char *path, char *out, size_t cap) {
    const char *name = path;
    for (const char *p = path; *p; p++) if (*p == '/' || *p == '\\') name = p + 1;
    const char *dot = strrchr(name, '.');
    size_t len = (dot && dot != name) ? (size_t)(dot - name) : strlen(name);
    if (len >= cap) len = cap - 1;
    memcpy(out, name, len);
    out[len] = '\0';
}

// A sidecar name must be a plain file name in the JSON file's folder.
static bool sidecar_name_ok(const char *name) {
    if (!name || !name[0] || strcmp(name, ".") == 0 || strcmp(name, "..") == 0) return false;
    if (strlen(name) > 255) return false;
    for (const char *p = name; *p; p++) if (*p == '/' || *p == '\\' || *p == ':') return false;
    return true;
}

// Write 'len' bytes to "<path>.tmp", then put it in place of 'path'.
static bool write_file_replace(const char *path, const void *data, size_t len) {
    char tmp[PATH_MAX_LEN + 8];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return false;
    FILE *f = fopen(tmp, "wb");
    if (!f) { Log_Error("Terrain: cannot write %s", tmp); return false; }
    bool ok = fwrite(data, 1, len, f) == len;
    ok = (fclose(f) == 0) && ok;
    if (!ok) { Log_Error("Terrain: writing %s failed (disk full?)", tmp); remove(tmp); return false; }
    if (rename(tmp, path) != 0) {
        remove(path);                         // Windows: rename() will not replace a file
        if (rename(tmp, path) != 0) {
            Log_Error("Terrain: could not rename %s", tmp);
            remove(tmp);
            return false;
        }
    }
    return true;
}

// Read a whole file of exactly 'expect' bytes into 'out' (from a mounted pack or disk).
// False (with a message) otherwise.
static bool read_file_exact(const char *path, void *out, size_t expect) {
    long long size = VirtualFiles_FileSize(path);
    if (size < 0) { Log_Error("Terrain: missing data file %s", path); return false; }
    if ((unsigned long long)size != expect) {
        Log_Error("Terrain: %s is %lld bytes, expected %zu", path, size, expect);
        return false;
    }
    size_t n = 0;
    unsigned char *data = VirtualFiles_ReadFile(path, &n);
    bool ok = data && n == expect;
    if (ok) memcpy(out, data, expect);
    else Log_Error("Terrain: cannot read %s", path);
    VirtualFiles_Free(data);
    return ok;
}

static cJSON *color_json(Color c) {
    const int v[4] = { c.r, c.g, c.b, c.a };
    return cJSON_CreateIntArray(v, 4);
}

// The "layers" array of a terrain's JSON
cJSON *terrain_layers_json(const Terrain *terrain) {
    cJSON *layers = cJSON_CreateArray();
    for (int i = 0; layers && i < TERRAIN_LAYERS; i++) {
        cJSON *l = cJSON_CreateObject();
        if (!l) break;
        cJSON_AddItemToObject(l, "tint", color_json(terrain->layer_tint[i]));
        cJSON_AddNumberToObject(l, "tiling", terrain->layer_tiling[i]);
        if (terrain->layer_path[i][0]) cJSON_AddStringToObject(l, "texture", terrain->layer_path[i]);
        if (strcmp(terrain->layer_surface[i], default_surface[i]) != 0) cJSON_AddStringToObject(l, "surface", terrain->layer_surface[i]);
        cJSON_AddItemToArray(layers, l);
    }
    return layers;
}

void terrain_ground_json(const Terrain *terrain, cJSON *doc) {
    const TerrainGround *g = &terrain->ground;
    cJSON *o = g->blend > 0 || g->cliffs > 0 || g->variation > 0 ? cJSON_AddObjectToObject(doc, "ground") : NULL;
    if (!o) return;
    cJSON_AddNumberToObject(o, "blend", roundf(g->blend * 1000) / 1000.0);
    cJSON_AddNumberToObject(o, "cliffs", roundf(g->cliffs * 1000) / 1000.0);
    cJSON_AddNumberToObject(o, "variation", roundf(g->variation * 1000) / 1000.0);
}
void terrain_json_ground(Terrain *terrain, const cJSON *doc) {
    const cJSON *o = cJSON_GetObjectItemCaseSensitive(doc, "ground");
    static const char *const names[3] = { "blend", "cliffs", "variation" };
    float v[3] = { 0 };
    for (int i = 0; i < 3; i++) {
        const cJSON *n = cJSON_GetObjectItemCaseSensitive(o, names[i]);
        if (cJSON_IsNumber(n)) v[i] = (float)n->valuedouble;
    }
    Terrain_SetGround(terrain, (TerrainGround){ v[0], v[1], v[2] });
}

void terrain_copy_layers(Terrain *dst, const Terrain *src) {
    memcpy(dst->layer_tex, src->layer_tex, sizeof dst->layer_tex);
    memcpy(dst->layer_path, src->layer_path, sizeof dst->layer_path);
    memcpy(dst->layer_tint, src->layer_tint, sizeof dst->layer_tint);
    memcpy(dst->layer_tiling, src->layer_tiling, sizeof dst->layer_tiling);
    memcpy(dst->layer_surface, src->layer_surface, sizeof dst->layer_surface);
    dst->ground = src->ground;
    dst->ground_pictures = src->ground_pictures;
}

void terrain_path_dir(const char *path, char *out, size_t cap) { path_dir(path, out, cap); }
void terrain_path_stem(const char *path, char *out, size_t cap) { path_stem(path, out, cap); }
bool terrain_write_file(const char *path, const void *data, size_t len) { return write_file_replace(path, data, len); }

// Four layers' weights, from 'first' on, as a raw file, and back
static bool write_splat(const char *path, const TerrainWeights *w, size_t count, int first) {
    uint8_t *buf = malloc(count * 4);
    if (!buf) return false;
    for (size_t i = 0; i < count; i++) memcpy(buf + i * 4, w[i].w + first, 4);
    bool ok = write_file_replace(path, buf, count * 4);
    free(buf);
    return ok;
}
static bool read_splat(const char *path, TerrainWeights *w, size_t count, int first) {
    uint8_t *buf = malloc(count * 4);
    bool ok = buf && read_file_exact(path, buf, count * 4);
    for (size_t i = 0; ok && i < count; i++) memcpy(w[i].w + first, buf + i * 4, 4);
    free(buf);
    return ok;
}

static bool terrain_save_json(const Terrain *terrain, const char *path) {
    char dir[PATH_MAX_LEN], stem[256], hname[300], sname[300], hpath[PATH_MAX_LEN + 300], spath[PATH_MAX_LEN + 300];
    if (strlen(path) >= PATH_MAX_LEN) { Log_Error("Terrain: path too long: %s", path); return false; }
    path_dir(path, dir, sizeof dir);
    path_stem(path, stem, sizeof stem);
    snprintf(hname, sizeof hname, "%s.heights.raw", stem);
    snprintf(sname, sizeof sname, "%s.splat.raw", stem);
    snprintf(hpath, sizeof hpath, "%s%s", dir, hname);
    snprintf(spath, sizeof spath, "%s%s", dir, sname);

    // Sidecars first: the JSON only points at them once they are complete.
    size_t count = (size_t)terrain->n * terrain->n;
    uint8_t *buf = malloc(count * 4);
    if (!buf) return false;
    for (size_t i = 0; i < count; i++) {
        uint32_t u; memcpy(&u, &terrain->h[i], 4);
        buf[i * 4 + 0] = (uint8_t)(u);
        buf[i * 4 + 1] = (uint8_t)(u >> 8);
        buf[i * 4 + 2] = (uint8_t)(u >> 16);
        buf[i * 4 + 3] = (uint8_t)(u >> 24);
    }
    bool ok = write_file_replace(hpath, buf, count * 4);
    free(buf);
    if (!ok) return false;
    if (!write_splat(spath, terrain->splat, count, 0)) return false;
    bool more = terrain_uses_more(terrain->splat, count);
    char mname[300], mpath[PATH_MAX_LEN + 300];
    snprintf(mname, sizeof mname, "%s.splat2.raw", stem);
    snprintf(mpath, sizeof mpath, "%s%s", dir, mname);
    if (more && !write_splat(mpath, terrain->splat, count, 4)) return false;

    cJSON *doc = cJSON_CreateObject();
    if (!doc) return false;
    cJSON_AddNumberToObject(doc, "format", TERRAIN_FORMAT);
    cJSON_AddNumberToObject(doc, "cells", terrain->cells);
    cJSON_AddNumberToObject(doc, "spacing", terrain->spacing);
    cJSON_AddItemToObject(doc, "layers", terrain_layers_json(terrain));
    terrain_ground_json(terrain, doc);
    cJSON_AddStringToObject(doc, "heights", hname);
    cJSON_AddStringToObject(doc, "heights_type", "f32le");
    cJSON_AddStringToObject(doc, "splat", sname);
    cJSON_AddStringToObject(doc, "splat_type", "rgba8");
    if (more) cJSON_AddStringToObject(doc, "splat2", mname);           // layers 4 to 7
    if (terrain->hole_cells) {
        char kname[300], kpath[PATH_MAX_LEN + 300];
        snprintf(kname, sizeof kname, "%s.holes.raw", stem);
        snprintf(kpath, sizeof kpath, "%s%s", dir, kname);
        if (!write_file_replace(kpath, terrain->hole, count)) { cJSON_Delete(doc); return false; }
        cJSON_AddStringToObject(doc, "holes", kname);
    }
    char *text = cJSON_Print(doc);
    cJSON_Delete(doc);
    if (!text) return false;
    ok = write_file_replace(path, text, strlen(text));
    cJSON_free(text);
    return ok;
}

// Reads a JSON number that must be a whole number in [lo, hi].
static bool json_int(const cJSON *doc, const char *key, int lo, int hi, int *out) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(doc, key);
    if (!cJSON_IsNumber(v) || !isfinite(v->valuedouble) || v->valuedouble != floor(v->valuedouble) ||
        v->valuedouble < lo || v->valuedouble > hi) return false;
    *out = (int)v->valuedouble;
    return true;
}

static bool json_layers(Terrain *terrain, const cJSON *layers, const char *path) {
    if (!layers) return true;                       // optional: defaults stay
    if (!cJSON_IsArray(layers) || cJSON_GetArraySize(layers) > TERRAIN_LAYERS) {
        Log_Error("Terrain: %s: \"layers\" must be an array of at most %d layers", path, TERRAIN_LAYERS);
        return false;
    }
    int i = 0;
    const cJSON *l;
    cJSON_ArrayForEach(l, layers) {
        const cJSON *tint = cJSON_GetObjectItemCaseSensitive(l, "tint");
        const cJSON *tiling = cJSON_GetObjectItemCaseSensitive(l, "tiling");
        if (!cJSON_IsObject(l) || !cJSON_IsArray(tint) || cJSON_GetArraySize(tint) != 4 ||
            !cJSON_IsNumber(tiling) || !isfinite(tiling->valuedouble) || !(tiling->valuedouble > 0.0) ||
            tiling->valuedouble > 1e6) {
            Log_Error("Terrain: %s: layer %d needs \"tint\":[r,g,b,a] and a positive \"tiling\"", path, i);
            return false;
        }
        unsigned char c[4];
        for (int k = 0; k < 4; k++) {
            const cJSON *v = cJSON_GetArrayItem(tint, k);
            if (!cJSON_IsNumber(v) || !(v->valuedouble >= 0.0 && v->valuedouble <= 255.0) ||
                v->valuedouble != floor(v->valuedouble)) {
                Log_Error("Terrain: %s: layer %d tint values must be whole numbers 0..255", path, i);
                return false;
            }
            c[k] = (unsigned char)v->valuedouble;
        }
        terrain->layer_tint[i] = (Color){ c[0], c[1], c[2], c[3] };
        terrain->layer_tiling[i] = (float)tiling->valuedouble;
        const cJSON *tex = cJSON_GetObjectItemCaseSensitive(l, "texture");   // optional
        if (tex && (!cJSON_IsString(tex) || strlen(tex->valuestring) >= TERRAIN_PATH_MAX)) {
            Log_Error("Terrain: %s: layer %d \"texture\" must be a path shorter than %d", path, i, TERRAIN_PATH_MAX);
            return false;
        }
        if (tex) snprintf(terrain->layer_path[i], sizeof terrain->layer_path[i], "%s", tex->valuestring);
        const cJSON *surf = cJSON_GetObjectItemCaseSensitive(l, "surface");   // optional
        if (surf && (!cJSON_IsString(surf) || strlen(surf->valuestring) >= TERRAIN_SURFACE_MAX)) {
            Log_Error("Terrain: %s: layer %d \"surface\" must be a name shorter than %d", path, i, TERRAIN_SURFACE_MAX);
            return false;
        }
        if (surf) snprintf(terrain->layer_surface[i], sizeof terrain->layer_surface[i], "%s", surf->valuestring);
        i++;
    }
    return true;
}

bool terrain_json_layers(Terrain *terrain, const cJSON *layers, const char *path) { return json_layers(terrain, layers, path); }

static const char *json_sidecar(const cJSON *doc, const char *key, const char *type_key,
                                const char *type, const char *path) {
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(doc, key);
    if (!cJSON_IsString(name) || !sidecar_name_ok(name->valuestring)) {
        Log_Error("Terrain: %s: \"%s\" must be a file name next to it", path, key);
        return NULL;
    }
    const cJSON *ty = cJSON_GetObjectItemCaseSensitive(doc, type_key);
    if (ty && !(cJSON_IsString(ty) && strcmp(ty->valuestring, type) == 0)) {
        Log_Error("Terrain: %s: \"%s\" must be \"%s\"", path, type_key, type);
        return NULL;
    }
    return name->valuestring;
}

// Takes ownership of doc.
static Terrain *terrain_load_json(cJSON *doc, const char *path) {
    if (!cJSON_IsObject(doc)) {
        Log_Error("Terrain: %s is not valid JSON", path);
        cJSON_Delete(doc);
        return NULL;
    }
    Terrain *terrain = NULL;
    uint8_t *buf = NULL;
    int format, cells;
    const cJSON *sp = cJSON_GetObjectItemCaseSensitive(doc, "spacing");
    if (!json_int(doc, "format", 0, 1 << 30, &format)) {
        Log_Error("Terrain: %s: \"format\" must be a whole number", path); goto fail;
    }
    if (format == TERRAIN_WORLD_FORMAT) return ts_load_index(doc, path);      // a streamed world's index
    if (format != TERRAIN_FORMAT) {
        Log_Error("Terrain: %s: format %d is not supported (this engine reads %d)", path, format, TERRAIN_FORMAT);
        goto fail;
    }
    if (!json_int(doc, "cells", TERRAIN_MIN_CELLS, TERRAIN_MAX_CELLS, &cells) || cells % TERRAIN_TILE != 0) {
        Log_Error("Terrain: %s: \"cells\" must be a multiple of %d from %d to %d",
                  path, TERRAIN_TILE, TERRAIN_MIN_CELLS, TERRAIN_MAX_CELLS);
        goto fail;
    }
    if (!cJSON_IsNumber(sp) || !isfinite(sp->valuedouble) || !(sp->valuedouble > 0.05) || sp->valuedouble > 1e4) {
        Log_Error("Terrain: %s: \"spacing\" must be a number above 0.05", path);
        goto fail;
    }
    const char *hname = json_sidecar(doc, "heights", "heights_type", "f32le", path);
    const char *sname = json_sidecar(doc, "splat", "splat_type", "rgba8", path);
    if (!hname || !sname) goto fail;

    terrain = Terrain_Create(cells, (float)sp->valuedouble);
    if (!terrain) { Log_Error("Terrain: out of memory loading %s", path); goto fail; }
    if (!json_layers(terrain, cJSON_GetObjectItemCaseSensitive(doc, "layers"), path)) goto fail;
    terrain_json_ground(terrain, doc);

    char dir[PATH_MAX_LEN], side[PATH_MAX_LEN + 300];
    path_dir(path, dir, sizeof dir);
    size_t count = (size_t)terrain->n * terrain->n;

    snprintf(side, sizeof side, "%s%s", dir, hname);
    buf = malloc(count * 4);
    if (!buf || !read_file_exact(side, buf, count * 4)) goto fail;
    terrain->min_h = 1e30f; terrain->max_h = -1e30f;
    for (size_t i = 0; i < count; i++) {
        uint32_t u = (uint32_t)buf[i * 4] | (uint32_t)buf[i * 4 + 1] << 8 |
                     (uint32_t)buf[i * 4 + 2] << 16 | (uint32_t)buf[i * 4 + 3] << 24;
        float h; memcpy(&h, &u, 4);
        if (!isfinite(h)) {
            Log_Error("Terrain: %s holds a bad height at sample %zu", side, i);
            goto fail;
        }
        terrain->h[i] = h;
        if (h < terrain->min_h) terrain->min_h = h;
        if (h > terrain->max_h) terrain->max_h = h;
    }

    snprintf(side, sizeof side, "%s%s", dir, sname);
    if (!read_splat(side, terrain->splat, count, 0)) goto fail;
    if (cJSON_GetObjectItemCaseSensitive(doc, "splat2")) {          // optional: only terrains with more than four layers painted
        const char *mname = json_sidecar(doc, "splat2", "splat2_type", "rgba8", path);
        if (!mname) goto fail;
        snprintf(side, sizeof side, "%s%s", dir, mname);
        if (!read_splat(side, terrain->splat, count, 4)) goto fail;
    }

    if (cJSON_GetObjectItemCaseSensitive(doc, "holes")) {           // optional: only terrains with holes
        const char *kname = json_sidecar(doc, "holes", "holes_type", "u8", path);
        if (!kname) goto fail;
        snprintf(side, sizeof side, "%s%s", dir, kname);
        if (!read_file_exact(side, terrain->hole, count)) goto fail;
        for (int z = 0; z < terrain->cells; z++)
            for (int x = 0; x < terrain->cells; x++) {
                uint8_t *k = &terrain->hole[z * terrain->n + x];
                *k = *k ? 1 : 0;
                terrain->hole_cells += *k;
            }
        for (int i = 0; i < terrain->n; i++) terrain->hole[i * terrain->n + terrain->cells] = terrain->hole[terrain->cells * terrain->n + i] = 0;   // the far edge has no cells
    }

    free(buf);
    cJSON_Delete(doc);
    return terrain;
fail:
    free(buf);
    Terrain_Free(terrain);
    cJSON_Delete(doc);
    return NULL;
}

bool Terrain_Save(const Terrain *terrain, const char *path) {
    bool ok = terrain && path && (terrain->sw ? ts_save(terrain, path) : terrain_save_json(terrain, path));
    if (ok && !terrain->sw) ((Terrain *)terrain)->dirty = false;
    if (!ok) Log_Error("Terrain: could not save %s", path ? path : "(null)");
    return ok;
}

// The old binary format: a SaveFile with the TRRN/TSPL/TLAY sections.
static Terrain *terrain_load_binary(const char *path) {
    SaveFile *sf = SaveFile_Load(path);
    if (!sf) { Log_Error("Terrain: %s is neither a terrain JSON file nor a save file", path); return NULL; }
    Terrain *terrain = Terrain_Read(sf);
    SaveFile_Free(sf);
    return terrain;
}

Terrain *Terrain_Load(const char *path) {
    if (!path) return NULL;
    size_t size = 0;
    unsigned char *data = VirtualFiles_ReadFile(path, &size);
    if (!data) { Log_Error("Terrain: cannot open %s", path); return NULL; }
    // The binary JSON form (an exported game), JSON text when the first non-space character
    // (after an optional UTF-8 mark) is '{', else the old SaveFile form.
    size_t i = 0;
    if (size >= 3 && memcmp(data, "\xEF\xBB\xBF", 3) == 0) i = 3;
    while (i < size && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r' || data[i] == '\n')) i++;
    bool binary = BinaryJson_Is(data, size), text = i < size && data[i] == '{';
    if (!binary && !text) { VirtualFiles_Free(data); return terrain_load_binary(path); }
    if (text && size > JSON_MAX_BYTES) {
        Log_Error("Terrain: %s is too big for a terrain description", path);
        VirtualFiles_Free(data);
        return NULL;
    }
    cJSON *doc = BinaryJson_Parse(data, size);
    VirtualFiles_Free(data);
    if (!doc) { Log_Error("Terrain: %s is not valid JSON", path); return NULL; }
    return terrain_load_json(doc, path);
}
