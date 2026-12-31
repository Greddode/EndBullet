// Decals (decal.h): each is a box drawn after the solid things. Every pixel it covers reads how far away the scene is there
// (postfx_depth.c's distance image), works out the point, and if that lies in the box paints the material on it, lit like a model.
#include "engine/decal.h"
#include "engine/extra_pass.h"
#include "engine/scene.h"
#include "engine/frustum.h"
#include "engine/log.h"
#include "assets/material_cache.h"
#include "graphics/decals_internal.h"
#include "graphics/lighting_internal.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const FieldInfo fields[] = {
    REFLECT_FIELD(CDecal, material, FIELD_ASSET, .tooltip = "A .mat: its albedo map's alpha is the outline. Empty: the colour alone"),
    REFLECT_FIELD(CDecal, color, FIELD_COLOR, .tooltip = "Times the material's colour"),
    REFLECT_FIELD(CDecal, size, FIELD_VEC3, .min = 0.001f, .max = 10000, .step = 0.05f, .tooltip = "Metres: width, how deep it reaches along its down, height"),
    REFLECT_FIELD(CDecal, opacity, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider"),
    REFLECT_FIELD(CDecal, angle, FIELD_F32, .min = 0, .max = 180, .step = 1, .tooltip = "Surfaces that lean away by more than this many degrees stay clean"),
    REFLECT_FIELD(CDecal, draw_distance, FIELD_F32, .min = 0, .max = 100000, .step = 1, .tooltip = "Metres; it fades out before that (0: always drawn)"),
    REFLECT_FIELD(CDecal, order, FIELD_I32, .tooltip = "Higher is laid over lower"),
    REFLECT_FIELD(CDecal, seconds, FIELD_F32, .min = 0, .max = 100000, .step = 0.5f, .tooltip = "In the game it is removed after this long (0: it stays)"),
    REFLECT_FIELD(CDecal, fade, FIELD_F32, .min = 0, .max = 1000, .step = 0.1f, .visible_if = "seconds!=0", .tooltip = "Seconds it takes to fade out at the end"),
    REFLECT_FIELD(CDecal, age, FIELD_F32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const CDecal defaults = { .color = { 255, 255, 255, 255 }, .size = { 1, 0.5f, 1 }, .opacity = 1, .angle = 70, .draw_distance = 100, .fade = 1 };
const TypeInfo CDecalType = REFLECT_NAMED_TYPE(CDecal, "Decal", fields, &defaults, .tooltip = "A material laid over the solid things in its box: posters, cracks, blood, tracks");

static const char *const mode_names[] = { "Outline", "Hidden", "Over", "Always" };
static const FieldInfo pass_fields[] = {
    REFLECT_FIELD(CExtraPass, enabled, FIELD_BOOL),
    REFLECT_FIELD(CExtraPass, mode, FIELD_ENUM, .enum_names = mode_names, .enum_count = 4,
                  .tooltip = "Outline: a rim around it. Hidden: where something is in front of it. Over: on its surface. Always: over everything"),
    REFLECT_FIELD(CExtraPass, color, FIELD_COLOR, .tooltip = "Drawn flat in this colour (alpha: see-through); times the material's when there is one"),
    REFLECT_FIELD(CExtraPass, material, FIELD_ASSET, .tooltip = "A .mat to draw it with (empty: the colour alone)"),
    REFLECT_FIELD(CExtraPass, width, FIELD_F32, .min = 0, .max = 10, .step = 0.005f, .tooltip = "Metres it stands out from the model"),
};
static const CExtraPass pass_defaults = { .enabled = true, .mode = EXTRA_PASS_OUTLINE, .color = { 255, 200, 60, 255 }, .width = 0.03f };
const TypeInfo CExtraPassType = REFLECT_NAMED_TYPE(CExtraPass, "ExtraPass", pass_fields, &pass_defaults,
                                                   .tooltip = "Draws the entity's Model once more: an outline, a silhouette through walls, a shield");

// ---------- In the game ----------

Entity Decal_Place(World *world, const char *material, Vector3 at, Vector3 normal, float size, float turn, float seconds) {
    Entity e = Scene_Create(world, "Decal", ENTITY_NULL);
    if (e == ENTITY_NULL) return e;
    CDecal *d = World_AddRaw(world, e, World_RegisterComponent(world, &CDecalType));
    CTransform *t = World_GetRaw(world, e, World_FindComponent(world, "Transform"));
    if (!d || !t) return e;
    *d = defaults;
    snprintf(d->material, sizeof d->material, "%s", material ? material : "");
    float depth = Clamp(size * 0.5f, 0.1f, 1);                 // enough for uneven ground, not for the next wall
    d->size = (Vector3){ size, depth, size };
    d->seconds = seconds;
    d->fade = fminf(1, seconds * 0.5f);
    Vector3 up = { 0, 1, 0 };
    normal = Vector3Length(normal) > 1e-6f ? Vector3Normalize(normal) : up;
    Quaternion lean = normal.y < -0.9999f ? QuaternionFromAxisAngle((Vector3){ 1, 0, 0 }, PI) : QuaternionFromVector3ToVector3(up, normal);
    t->position = at;
    t->rotation = QuaternionNormalize(QuaternionMultiply(lean, QuaternionFromAxisAngle(up, turn * DEG2RAD)));
    Scene_UpdateTransforms(world);
    return e;
}

void Decals_Update(World *world, float dt) {
    ComponentId id = World_FindComponent(world, "Decal");
    if (id == COMPONENT_NONE) return;
    Entity gone[256];                                          // (more than this many at once go over the next frames)
    int n = 0;
    for (Query q = World_Query(world, &id, 1); Query_Next(&q);) {
        CDecal *d = q.data[0];
        if (d->seconds <= 0) continue;
        d->age += dt;
        if (d->age >= d->seconds && n < 256) gone[n++] = q.entity;
    }
    for (int i = 0; i < n; i++) Scene_DestroyTree(world, gone[i]);
}

// ---------- The shader ----------
// decalRow: the world to the box (each -0.5 to 0.5).  decalA: metallic, roughness, bump strength (0: no map), opacity
// decalB: has a roughness map, a metallic map, one packed map, a glow map.  decalC: glow, cosine of the angle
// decalD: tiling, one pixel in uv.  seeRight, seeUp: the camera's, times how much of them half a picture holds; seeAhead: its direction, 1 in w for perspective
// seeRight.w, seeUp.w: half a texel of a picture that is not repeated, whose far edge would show at this one otherwise
#define DECAL_MAIN \
    V3 " point_at(" V2 " s) {\n" \
    "    float d = DISTANCE(s); " V2 " n = s * 2.0 - 1.0; " V3 " side = seeRight.xyz * n.x + seeUp.xyz * n.y;\n" \
    "    return ebView.xyz + seeAhead.xyz * d + side * (seeAhead.w > 0.5 ? d : 1.0);\n" \
    "}\n" \
    V3 " in_box(" V3 " P) { " V4 " h = " V4 "(P, 1.0); return " V3 "(dot(decalRow[0], h), dot(decalRow[1], h), dot(decalRow[2], h)); }\n" \
    V4 " decal(" V4 " clip) {\n" \
    "    " V2 " s = (floor((clip.xy / clip.w * 0.5 + 0.5) / decalD.zw) + 0.5) * decalD.zw;\n" \
    "    " V3 " P = point_at(s), l = in_box(P), a = abs(l);\n" \
    "    DISCARD_BELOW(0.5, max(a.x, max(a.y, a.z)));\n" \
    /* the surface's direction and how its place changes over a pixel: from the neighbour that is on the same surface */ \
    "    " V2 " px = " V2 "(decalD.z, 0.0), py = " V2 "(0.0, decalD.w);\n" \
    "    " V3 " r = point_at(s + px) - P, r2 = P - point_at(s - px), u = point_at(s + py) - P, u2 = P - point_at(s - py);\n" \
    "    if (dot(r2, r2) < dot(r, r)) r = r2; if (dot(u2, u2) < dot(u, u)) u = u2;\n" \
    "    " V3 " N = cross(r, u); N = N / max(length(N), 1e-20); if (dot(N, ebView.xyz - P) < 0.0) N = -N;\n" \
    "    " V3 " up = normalize(decalRow[1].xyz); float lean = dot(N, up);\n" \
    "    DISCARD_BELOW(lean, decalC.w);\n" \
    "    float fade = clamp((lean - decalC.w) * 8.0, 0.0, 1.0);\n" \
    "    " V2 " rim = " V2 "(seeRight.w, seeUp.w), uv = clamp(l.xz + 0.5, rim, 1.0 - rim) * decalD.xy; gx = (in_box(P + r).xz - l.xz) * decalD.xy; gy = (in_box(P + u).xz - l.xz) * decalD.xy;\n" \
    "    " V4 " c = MAP(texture0, uv) * colDiffuse; c.a *= decalA.w * fade;\n" \
    "    DISCARD_BELOW(c.a, 0.002);\n" \
    "    " V3 " Ng = N;\n" \
    "    if (decalA.z > 0.0) {\n" \
    "        " V3 " b = MAP(texture2, uv).xyz * 2.0 - 1.0; b.z = sqrt(max(1.0 - dot(b.xy, b.xy), 0.0)); " V3 " T = normalize(decalRow[0].xyz), D = normalize(decalRow[2].xyz);\n" \
    "        T = normalize(T - N * dot(T, N) + up * 1e-5); D = normalize(D - N * dot(D, N) + up * 1e-5);\n" \
    "        N = normalize(T * (b.x * decalA.z) - D * (b.y * decalA.z) + N * max(b.z, 0.001));\n" \
    "    }\n" \
    "    float metal = decalA.x, rough = decalA.y; " V3 " glow = decalC.rgb;\n" \
    "    if (decalB.x > 0.5) { " V4 " t = MAP(texture1, uv); rough *= decalB.z > 0.5 ? t.g : t.r; }\n" \
    "    if (decalB.y > 0.5) { " V4 " t = MAP(metallicMap, uv); metal *= decalB.z > 0.5 ? t.b : t.r; }\n" \
    "    if (decalB.w > 0.5) glow *= MAP(emissionMap, uv).rgb;\n" \
    "    " V3 " o = eb_lit_full(c.rgb, metal, max(rough, 0.02), N, P, 1.0, " V3 "(0.0, 0.1, 0.0), Ng);\n" \
    "    return " V4 "(eb_fog(o + glow, P), c.a);\n" \
    "}\n"

#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; float4x4 seen; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; };\n"
    "struct vs_out { float4 clip : TEXCOORD0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; float4 p = float4(i.vertexPosition, 1.0); o.clip = mul(seen, p); o.pos = mul(mvp, p); return o; }\n";
static const char *HEAD =
    "cbuffer fs_params : register(b0) { float4 colDiffuse; float4 decalRow[3]; float4 decalA; float4 decalB; float4 decalC; float4 decalD; float4 seeRight; float4 seeUp; float4 seeAhead; };\n"
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "Texture2D texture1 : register(t1); SamplerState texture1_smp : register(s1);\n"
    "Texture2D texture2 : register(t2); SamplerState texture2_smp : register(s2);\n"
    "Texture2D metallicMap : register(t3); SamplerState metallicMap_smp : register(s3);\n"
    "Texture2D emissionMap : register(t4); SamplerState emissionMap_smp : register(s4);\n"
    "Texture2D dataDistance : register(t5); SamplerState dataDistance_smp : register(s5);\n"
    "static float2 gx, gy;\n"
    "#define MAP(map, at) map.SampleGrad(map##_smp, at, gx, gy)\n"
    "#define DISTANCE(s) dataDistance.SampleLevel(dataDistance_smp, s, 0).r\n"
    "#define DISCARD_BELOW(a, b) if ((a) < (b)) discard\n";
static const char *BODY = DECAL_MAIN
    "struct ps_in { float4 clip : TEXCOORD0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return decal(i.clip); }\n";
#else
static const char *VS =
    "#version 330\n"
    "in vec3 vertexPosition; uniform mat4 mvp; uniform mat4 seen; out vec4 clip;\n"
    "void main() { clip = seen * vec4(vertexPosition, 1.0); gl_Position = mvp * vec4(vertexPosition, 1.0); }\n";
static const char *HEAD =
    "#version 330\n"
    "in vec4 clip; out vec4 finalColor;\n"
    "uniform sampler2D texture0; uniform sampler2D texture1; uniform sampler2D texture2; uniform sampler2D metallicMap; uniform sampler2D emissionMap; uniform sampler2D dataDistance;\n"
    "uniform vec4 colDiffuse; uniform vec4 decalRow[3]; uniform vec4 decalA; uniform vec4 decalB; uniform vec4 decalC; uniform vec4 decalD; uniform vec4 seeRight; uniform vec4 seeUp; uniform vec4 seeAhead;\n"
    "vec2 gx, gy;\n"
    "#define MAP(map, at) textureGrad(map, at, gx, gy)\n"
    "#define DISTANCE(s) textureLod(dataDistance, s, 0.0).r\n"
    "#define DISCARD_BELOW(a, b) if ((a) < (b)) discard\n";
static const char *BODY = DECAL_MAIN "void main() { finalColor = decal(clip); }\n";
#endif

const char *decal_vs_source(void) { return VS; }
char *decal_fs_source(void) {
    size_t n = strlen(HEAD) + strlen(LIGHTING_FS) + strlen(BODY) + 1;
    char *fs = malloc(n);
    if (fs) snprintf(fs, n, "%s%s%s", HEAD, LIGHTING_FS, BODY);
    return fs;
}

// ---------- Drawing ----------

enum { T_ALBEDO, T_ROUGH, T_NORMAL, T_METALLIC, T_EMISSION, T_DISTANCE, TEXTURES };
static struct {
    RenderShader shader;
    bool failed;
    LightingLocs light;
    int seen, row, a, b, c, d, right, up, ahead, tex[TEXTURES];
    Model box;
    uint8_t blend;
} G;
static int drawn;
int Decals_Drawn(void) { return drawn; }

static bool ready(void) {
    if (G.shader.id || G.failed) return !G.failed;
    char *fs = decal_fs_source();
    if (fs) G.shader = Render_LoadShader(VS, fs);
    free(fs);
    if (!G.shader.id) { G.failed = true; Log_Error("Decals: the shader did not build, none are drawn"); return false; }
    Lighting_Locate(G.shader, &G.light);
    G.seen = Render_ShaderLocation(G.shader, "seen");
    G.row = Render_ShaderLocation(G.shader, "decalRow");
    G.a = Render_ShaderLocation(G.shader, "decalA"); G.b = Render_ShaderLocation(G.shader, "decalB");
    G.c = Render_ShaderLocation(G.shader, "decalC"); G.d = Render_ShaderLocation(G.shader, "decalD");
    G.right = Render_ShaderLocation(G.shader, "seeRight"); G.up = Render_ShaderLocation(G.shader, "seeUp"); G.ahead = Render_ShaderLocation(G.shader, "seeAhead");
    static const char *const names[TEXTURES] = { "texture0", "texture1", "texture2", "metallicMap", "emissionMap", "dataDistance" };
    for (int i = 0; i < TEXTURES; i++) G.tex[i] = Render_ShaderLocation(G.shader, names[i]) - RENDER_IMAGE_LOC;
    G.box = LoadModelFromMesh(GenMeshCube(1, 1, 1));
    G.blend = Render_Blend((RenderBlend){ true, RENDER_SRC_ALPHA, RENDER_ONE_MINUS_SRC_ALPHA, RENDER_ADD, RENDER_ZERO, RENDER_ONE, RENDER_ADD });
    return true;
}

typedef struct { const CDecal *d; Matrix box; float opacity; Entity e; } Seen;

static int by_order(const void *pa, const void *pb) {
    const Seen *a = pa, *b = pb;
    if (a->d->order != b->d->order) return a->d->order < b->d->order ? -1 : 1;
    return a->e < b->e ? -1 : a->e > b->e;
}

// The decals that show from here (free the list)
static Seen *collect(const World *w, const Frustum *view, Vector3 eye, int *count) {
    *count = 0;
    ComponentId ids[] = { World_FindComponent(w, "Decal"), World_FindComponent(w, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return NULL;
    Seen *list = NULL;
    int n = 0, cap = 0;
    for (Query q = World_Query((World *)w, ids, 2); Query_Next(&q);) {
        const CDecal *d = q.data[0];
        float opacity = Clamp(d->opacity, 0, 1) * (float)d->color.a / 255.0f;
        if (d->seconds > 0 && d->fade > 0) opacity *= Clamp((d->seconds - d->age) / d->fade, 0, 1);
        if (opacity <= 0.002f || d->size.x <= 0 || d->size.y <= 0 || d->size.z <= 0) continue;
        Matrix m = MatrixMultiply(MatrixScale(d->size.x, d->size.y, d->size.z), ((const CWorldTransform *)q.data[1])->matrix);
        if (fabsf(MatrixDeterminant(m)) < 1e-12f) continue;
        Vector3 at = { m.m12, m.m13, m.m14 };
        Vector3 half = { (fabsf(m.m0) + fabsf(m.m4) + fabsf(m.m8)) * 0.5f, (fabsf(m.m1) + fabsf(m.m5) + fabsf(m.m9)) * 0.5f, (fabsf(m.m2) + fabsf(m.m6) + fabsf(m.m10)) * 0.5f };
        if (d->draw_distance > 0) {
            float far = Vector3Distance(at, eye) / d->draw_distance;
            if (far >= 1) continue;
            opacity *= fminf((1 - far) * 5, 1);
        }
        if (!Frustum_SeesBox(view, (BoundingBox){ Vector3Subtract(at, half), Vector3Add(at, half) })) continue;
        if (n == cap) {
            int more = cap ? cap * 2 : 64;
            Seen *grown = realloc(list, sizeof *list * (size_t)more);
            if (!grown) break;
            list = grown; cap = more;
        }
        list[n++] = (Seen){ d, m, opacity, q.entity };
    }
    if (n) qsort(list, (size_t)n, sizeof *list, by_order);
    *count = n;
    return list;
}

bool Decals_Any(const World *w) {
    ComponentId id = w ? World_FindComponent(w, "Decal") : COMPONENT_NONE;
    if (id == COMPONENT_NONE) return false;
    Query q = World_Query((World *)w, &id, 1);
    return Query_Next(&q);
}

int Decals_Collect(const World *w, Vector3 eye, struct DecalList *out) {
    Frustum view = Frustum_Current();
    drawn = 0;
    out->list = collect(w, &view, eye, &out->n);
    return out->n;
}

void Decals_Free(struct DecalList *l) { free(l->list); l->list = NULL; l->n = 0; }

void Decals_Draw(const struct DecalList *l, const char *root, RenderImage distance, Vector3 eye) {
    if (!l->n || !distance.id || !ready()) return;
    Lighting_Apply(G.shader, &G.light, eye);
    Matrix view = Render_View(), projection = Render_Projection(), vp = MatrixMultiply(view, projection);
    RenderImageInfo size = Render_ImageInfo(distance);
    float sx = 1.0f / projection.m0, sy = 1.0f / projection.m5;
    float right[4] = { view.m0 * sx, view.m4 * sx, view.m8 * sx, 0 }, up[4] = { view.m1 * sy, view.m5 * sy, view.m9 * sy, 0 };
    float ahead[4] = { -view.m2, -view.m6, -view.m10, projection.m11 != 0 ? 1.0f : 0.0f };
    Render_SetUniform(G.shader, G.ahead, ahead, 16);
    RenderState saved = Render_GetState(), st = saved;
    st.depth_test = st.depth_write = false;                    // the far sides of the box: they show from inside it too
    st.blend = G.blend;
    const Mesh *mesh = &G.box.meshes[0];
    const Seen *list = l->list;
    for (int i = 0; i < l->n; i++) {
        const CDecal *d = list[i].d;
        const LoadedMaterial *lm = d->material[0] ? MatCache_Material(root, d->material) : NULL;
        SurfaceMaterial plain;
        if (!lm) Material_Defaults(&plain);
        const SurfaceMaterial *m = lm ? &lm->m : &plain;
        Matrix box = list[i].box, in = MatrixInvert(box);
        float color[4] = { (float)(m->albedo.r * d->color.r) / 65025.0f, (float)(m->albedo.g * d->color.g) / 65025.0f, (float)(m->albedo.b * d->color.b) / 65025.0f, Clamp(m->opacity, 0, 1) };
        float row[12] = { in.m0, in.m4, in.m8, in.m12, in.m1, in.m5, in.m9, in.m13, in.m2, in.m6, in.m10, in.m14 };
        float a[4] = { Clamp(m->metallic, 0, 1), Clamp(m->roughness, 0.02f, 1), lm && lm->normal.id ? Clamp(m->normal_strength, 0, 4) : 0, list[i].opacity };
        float b[4] = { lm && lm->rough.id ? 1.0f : 0, lm && lm->metallic.id ? 1.0f : 0, m->packed_map[0] ? 1.0f : 0, lm && lm->emission.id ? 1.0f : 0 };
        float glow = m->emission_strength / 255.0f;
        float c[4] = { (float)m->emission.r * glow, (float)m->emission.g * glow, (float)m->emission.b * glow, cosf(Clamp(d->angle, 0, 180) * DEG2RAD) - 0.0001f };
        float e[4] = { m->tiling.x, m->tiling.y, 1.0f / (float)size.width, 1.0f / (float)size.height };
        bool once = lm && lm->albedo.id && fabsf(m->tiling.x) <= 1 && fabsf(m->tiling.y) <= 1;
        right[3] = once ? 0.5f / (float)lm->albedo.width : 0;
        up[3] = once ? 0.5f / (float)lm->albedo.height : 0;
        Render_SetUniform(G.shader, G.right, right, 16);
        Render_SetUniform(G.shader, G.up, up, 16);
        Render_SetUniform(G.shader, G.seen, MatrixToFloatV(MatrixMultiply(box, vp)).v, 64);
        Render_SetUniform(G.shader, G.row, row, 48);
        Render_SetUniform(G.shader, G.a, a, 16);
        Render_SetUniform(G.shader, G.b, b, 16);
        Render_SetUniform(G.shader, G.c, c, 16);
        Render_SetUniform(G.shader, G.d, e, 16);
        RenderDraw draw = { .shader = G.shader, .model = box, .diffuse = color };
        for (int k = 0; k < RENDER_MESH_ATTRS; k++) draw.attrs[k].id = mesh->vboId[k];
        if (mesh->indices) draw.indices.id = mesh->vboId[6];
        draw.count = mesh->indices ? mesh->triangleCount * 3 : mesh->vertexCount;
        const unsigned map[TEXTURES] = { lm ? lm->albedo.id : 0, lm ? lm->rough.id : 0, lm ? lm->normal.id : 0, lm ? lm->metallic.id : 0, lm ? lm->emission.id : 0, distance.id };
        for (int k = 0; k < TEXTURES; k++) if (G.tex[k] >= 0 && G.tex[k] < RENDER_MAX_IMAGES) draw.images[G.tex[k]].id = map[k];
        st.cull = MatrixDeterminant(box) < 0 ? RENDER_CULL_BACK : RENDER_CULL_FRONT;        // (mirrored: its sides are the other way round)
        Render_SetState(st);
        Render_Draw(&draw);
        drawn++;
    }
    Render_SetState(saved);
}

void Decals_Unload(void) {
    if (G.shader.id) { Render_FreeShader(G.shader); UnloadModel(G.box); }
    memset(&G, 0, sizeof G);
}
