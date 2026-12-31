#include "engine/voxel.h"
#include "engine/log.h"
#include "world/chunkmap_internal.h"
#include "world/mc_table.h"
#include "graphics/model_draw.h"
#include <raymath.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

#define IDX(x, y, z) ((x) + CHUNK_S * ((y) + CHUNK_S * (z)))

typedef struct { float x, y, z; } V3;

typedef struct {
    float         *v;      // xyz per vertex
    unsigned char *col;    // rgba per vertex
    float         *uv;     // per vertex: x = atlas tile (-1 = plain colour), y unused
    float         *n;      // xyz normal per vertex (picks the texture's projection)
    int            count;  // vertices written
    int            cap;    // vertices allowed
    V3             up;     // which way is up where this chunk is, and where the baked light comes from there
    V3             light;
    const unsigned char *sky;   // the chunk's sky light (CHUNK_S^3), NULL: everything is lit
} MeshBuf;

static MeshBuf MeshBuf_Alloc(int cap) {
    MeshBuf m = { 0 };
    m.v   = MemAlloc(cap * 3 * sizeof(float));
    m.col = MemAlloc(cap * 4);
    m.uv  = MemAlloc(cap * 2 * sizeof(float));
    m.n   = MemAlloc(cap * 3 * sizeof(float));
    m.cap = cap;
    return m;
}

// One vertex: the material's colour with the light baked in, the light alone ('k'), and the
// tile (-1: none). With textures on, the shader draws tile x k; with them off, the colour.
// Both are stored, so textures can be switched without rebuilding any mesh.
static void put_vertex(MeshBuf *m, V3 p, V3 n, Color c, float k, int tile) {
    int vi = m->count++;
    m->v[vi * 3 + 0] = p.x;  m->v[vi * 3 + 1] = p.y;  m->v[vi * 3 + 2] = p.z;
    m->n[vi * 3 + 0] = n.x;  m->n[vi * 3 + 1] = n.y;  m->n[vi * 3 + 2] = n.z;
    m->uv[vi * 2 + 0] = (float)tile;
    m->uv[vi * 2 + 1] = k;
    m->col[vi * 4 + 0] = c.r; m->col[vi * 4 + 1] = c.g; m->col[vi * 4 + 2] = c.b; m->col[vi * 4 + 3] = c.a;
}

// ---------- Material palette ----------

typedef struct { Color side, top; int side_tile, top_tile; } MaterialLook;

static MaterialLook palette[VOXEL_MAT_MAX + 1];   // the extra last entry: "not a material"
static VoxelShape   shapes[VOXEL_MAT_MAX];      // zero = VOXEL_SHAPE_SMOOTH
static bool         palette_ready = false;

// Meshing reads materials straight out of chunk data; a number too big for the tables
// (a damaged save, say) draws as "not a material" instead of reading past the array.
static const MaterialLook *Look(VoxelMaterial id) {
    return &palette[id < VOXEL_MAT_MAX ? id : VOXEL_MAT_MAX];
}

static void palette_init(void) {
    if (palette_ready) return;
    Color missing = { 255, 0, 255, 255 };          // magenta: "you forgot to register this"
    for (int i = 0; i <= VOXEL_MAT_MAX; i++) palette[i] = (MaterialLook){ missing, missing, -1, -1 };
    palette_ready = true;
}

void Voxel_SetMaterial(VoxelMaterial id, Color side, Color top) {
    palette_init();
    if (id >= VOXEL_MAT_MAX) return;
    palette[id].side = side;
    palette[id].top  = top;
}

void Voxel_SetTiles(VoxelMaterial id, int side_tile, int top_tile) {
    palette_init();
    if (id >= VOXEL_MAT_MAX) return;
    palette[id].side_tile = side_tile;
    palette[id].top_tile  = top_tile;
}

static bool liquids[VOXEL_MAT_MAX];
static Color light = { 255, 255, 255, 255 };

void Voxel_SetLiquid(VoxelMaterial id, bool liquid) { if (id < VOXEL_MAT_MAX) liquids[id] = liquid; }
bool Voxel_IsLiquid(VoxelMaterial id)               { return id < VOXEL_MAT_MAX && liquids[id]; }

void  Voxel_SetLight(Color c) { light = c; }
Color Voxel_Light(void)       { return light; }

void Voxel_SetShape(VoxelMaterial id, VoxelShape shape) { if (id < VOXEL_MAT_MAX) shapes[id] = shape; }
bool Voxel_IsCube(VoxelMaterial id)                     { return id < VOXEL_MAT_MAX && shapes[id] == VOXEL_SHAPE_CUBE; }

// ---------- The renderer: one shader and one atlas for every chunk ----------

static RenderShader shader;
static bool      shader_ready = false;
static Texture2D atlas;
static bool      atlas_ready = false;
static int       loc_cam, loc_fog_color, loc_fog_range, loc_fog_exp, loc_atlas, loc_use_tex;
static bool      textures_on = true;

static void SendUseTextures(void);

// Vertex: project the texture along whichever world axis the triangle faces most (its normal
// is the same at all three corners, so the whole triangle uses one axis). Marching cubes
// makes arbitrary triangles with no texture coordinates; this gives every one of them some.
#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; float4x4 matModel; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float3 vertexNormal : NORMAL; float4 vertexColor : COLOR0; };\n"
    "struct vs_out { float3 fragPos : TEXCOORD0; float2 fragUV : TEXCOORD1; float4 fragColor : COLOR0; float fragLight : TEXCOORD2;\n"
    "                nointerpolation int fragTile : TEXCOORD3; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) {\n"
    "    vs_out o;\n"
    "    o.fragPos = mul(matModel, float4(i.vertexPosition, 1.0)).xyz;\n"
    "    float3 p = o.fragPos + 0.5;\n"
    "    float3 n = abs(i.vertexNormal);\n"
    "    if (n.y >= n.x && n.y >= n.z) o.fragUV = p.xz;\n"
    "    else if (n.x >= n.z)         o.fragUV = float2(p.z, -p.y);\n"
    "    else                         o.fragUV = float2(p.x, -p.y);\n"
    "    o.fragColor = i.vertexColor;\n"
    "    o.fragLight = i.vertexTexCoord.y;\n"
    "    o.fragTile  = (int)floor(i.vertexTexCoord.x + 0.5);\n"
    "    o.pos = mul(mvp, float4(i.vertexPosition, 1.0));\n"
    "    return o;\n"
    "}\n";
#else
static const char *VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal; in vec4 vertexColor;\n"
    "uniform mat4 mvp; uniform mat4 matModel;\n"
    "out vec3 fragPos; out vec2 fragUV; out vec4 fragColor; out float fragLight; flat out int fragTile;\n"
    "void main() {\n"
    "    fragPos = (matModel * vec4(vertexPosition, 1.0)).xyz;\n"
    "    vec3 p = fragPos + 0.5;                     // block faces sit at .5: line tiles up with blocks\n"
    "    vec3 n = abs(vertexNormal);\n"
    "    if (n.y >= n.x && n.y >= n.z) fragUV = p.xz;          // floors and ceilings\n"
    "    else if (n.x >= n.z)         fragUV = vec2(p.z, -p.y); // walls facing east or west\n"
    "    else                         fragUV = vec2(p.x, -p.y); // walls facing north or south\n"
    "    fragColor = vertexColor;\n"
    "    fragLight = vertexTexCoord.y;\n"
    "    fragTile  = int(floor(vertexTexCoord.x + 0.5));\n"
    "    gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
    "}\n";
#endif

// Fragment: one atlas lookup, then the light, then distance fog.
#if defined(RLC_HLSL)
static const char *FS =
    "cbuffer fs_params : register(b0) { float4 colDiffuse; float3 camPos; float3 fogColor; float2 fogRange; float4 fogExp; float4 atlasInfo; int useTextures; };\n"
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "struct ps_in { float3 fragPos : TEXCOORD0; float2 fragUV : TEXCOORD1; float4 fragColor : COLOR0; float fragLight : TEXCOORD2;\n"
    "               nointerpolation int fragTile : TEXCOORD3; };\n"
    "float4 main(ps_in i) : SV_Target0 {\n"
    "    float2 t  = i.fragUV * atlasInfo.x;\n"
    "    float2 dx = ddx(t), dy = ddy(t);\n"
    "    float lod = clamp(0.5 * log2(max(max(dot(dx, dx), dot(dy, dy)), 1e-8)), 0.0, atlasInfo.w);\n"
    "    float4 base = i.fragColor;\n"
    "    if (useTextures != 0 && i.fragTile >= 0) {\n"
    "        float  inset = 0.5 * exp2(ceil(lod));\n"
    "        float2 local = clamp(frac(i.fragUV) * atlasInfo.x, float2(inset, inset), float2(atlasInfo.x - inset, atlasInfo.x - inset));\n"
    "        int    cols  = (int)atlasInfo.y;\n"
    "        float2 cell  = float2(i.fragTile % cols, i.fragTile / cols);\n"
    "        float4 tex   = texture0.SampleLevel(texture0_smp, (cell * atlasInfo.x + local) / atlasInfo.z, lod);\n"
    "        base = float4(tex.rgb * i.fragLight, i.fragColor.a);\n"
    "    }\n"
    "    float4 c = base * colDiffuse;\n"
    "    float f = clamp((distance(i.fragPos, camPos) - fogRange.x) / max(fogRange.y - fogRange.x, 0.001), 0.0, 1.0);\n"
    "    f = max(f, fogExp.x > 0.0 ? 1.0 - exp(-fogExp.x * max(distance(i.fragPos, camPos) - fogExp.y, 0.0)) : 0.0);\n"
    "    return float4(lerp(c.rgb, fogColor, f), c.a);\n"
    "}\n";
#else
static const char *FS =
    "#version 330\n"
    "in vec3 fragPos; in vec2 fragUV; in vec4 fragColor; in float fragLight; flat in int fragTile;\n"
    "uniform sampler2D texture0; uniform vec4 colDiffuse;\n"
    "uniform vec3 camPos; uniform vec3 fogColor; uniform vec2 fogRange; uniform vec4 fogExp;\n"
    "uniform vec4 atlasInfo;   // tile size in pixels, tiles per row, atlas size in pixels, max mipmap level\n"
    "uniform int useTextures;\n"
    "out vec4 finalColor;\n"
    "void main() {\n"
    "    // Mipmap level from the UNWRAPPED coordinates: fract() jumps at every tile edge and\n"
    "    // would pick the smallest mipmap there, drawing a seam.\n"
    "    vec2  t   = fragUV * atlasInfo.x;\n"
    "    vec2  dx  = dFdx(t), dy = dFdy(t);\n"
    "    float lod = clamp(0.5 * log2(max(max(dot(dx, dx), dot(dy, dy)), 1e-8)), 0.0, atlasInfo.w);\n"
    "    vec4 base = fragColor;\n"
    "    if (useTextures != 0 && fragTile >= 0) {\n"
    "        float inset = 0.5 * exp2(ceil(lod));    // stay half a (mipmapped) pixel inside the tile\n"
    "        vec2  local = clamp(fract(fragUV) * atlasInfo.x, vec2(inset), vec2(atlasInfo.x - inset));\n"
    "        int   cols  = int(atlasInfo.y);\n"
    "        vec2  cell  = vec2(fragTile % cols, fragTile / cols);\n"
    "        vec4  tex   = textureLod(texture0, (cell * atlasInfo.x + local) / atlasInfo.z, lod);\n"
    "        base = vec4(tex.rgb * fragLight, fragColor.a);\n"
    "    }\n"
    "    vec4 c = base * colDiffuse;\n"
    "    float f = clamp((distance(fragPos, camPos) - fogRange.x) / max(fogRange.y - fogRange.x, 0.001), 0.0, 1.0);\n"
    "    f = max(f, fogExp.x > 0.0 ? 1.0 - exp(-fogExp.x * max(distance(fragPos, camPos) - fogExp.y, 0.0)) : 0.0);\n"
    "    finalColor = vec4(mix(c.rgb, fogColor, f), c.a);\n"
    "}\n";
#endif

bool Voxel_InitRenderer(void) {
    if (shader_ready) return true;
    shader = Render_LoadShader(VS, FS);
    if (!Render_ShaderValid(shader)) { Log_Error("Voxel shader failed to compile"); return false; }
    loc_cam       = Render_ShaderLocation(shader, "camPos");
    loc_fog_color = Render_ShaderLocation(shader, "fogColor");
    loc_fog_range = Render_ShaderLocation(shader, "fogRange");
    loc_fog_exp   = Render_ShaderLocation(shader, "fogExp");
    loc_atlas     = Render_ShaderLocation(shader, "atlasInfo");
    loc_use_tex   = Render_ShaderLocation(shader, "useTextures");
    shader_ready  = true;
    Voxel_SetFog((Color){ 135, 190, 235, 255 }, 1e6f, 2e6f);   // no fog until the game sets some
    return true;
}

void Voxel_ShutdownRenderer(void) {
    if (shader_ready) Render_FreeShader(shader);
    shader_ready = false;
    atlas_ready  = false;
}

void Voxel_SetAtlas(Texture2D tex, int tile_px, int cols) {
    atlas = tex;
    atlas_ready = shader_ready && tex.id != 0;
    if (!shader_ready) return;
    float info[4] = { (float)tile_px, (float)cols, (float)tex.width, log2f((float)tile_px) };
    Render_SetUniform(shader, loc_atlas, info, 16);
    SendUseTextures();
}

// Textures on or off, at once, without remeshing: off draws the plain material colours,
// which costs less on very weak graphics chips.
static void SendUseTextures(void) {
    int v = (textures_on && atlas_ready) ? 1 : 0;
    if (shader_ready) Render_SetUniform(shader, loc_use_tex, &v, 4);
}

void Voxel_SetTexturesEnabled(bool on) { textures_on = on; SendUseTextures(); }
bool Voxel_TexturesEnabled(void)       { return textures_on; }

void Voxel_SetFog(Color c, float start, float end) {
    if (!shader_ready) return;
    float col[3]   = { c.r / 255.0f, c.g / 255.0f, c.b / 255.0f };
    float range[2] = { start, end };
    Render_SetUniform(shader, loc_fog_color, col, 12);
    Render_SetUniform(shader, loc_fog_range, range, 8);
}

void Voxel_SetFogExp(Color c, float density, float start) {
    if (!shader_ready) return;
    float col[3] = { c.r / 255.0f, c.g / 255.0f, c.b / 255.0f };
    float e[4] = { density > 0 ? density : 0.0f, start > 0 ? start : 0.0f, 0, 0 };
    if (density > 0) Render_SetUniform(shader, loc_fog_color, col, 12);
    Render_SetUniform(shader, loc_fog_exp, e, 16);
}

void Voxel_SetCamera(Vector3 eye) {
    if (!shader_ready) return;
    float p[3] = { eye.x, eye.y, eye.z };
    Render_SetUniform(shader, loc_cam, p, 12);
}

// Shrink to what was written, hand the arrays to a raylib Mesh, upload, and wrap in a Model
// that draws with the atlas (Chunk_Draw gives it the voxel shader).
static Model MeshBuf_ToModel(MeshBuf *m) {
    Mesh mesh = { 0 };
    mesh.vertexCount   = m->count;
    mesh.triangleCount = m->count / 3;
    mesh.vertices  = MemRealloc(m->v,   m->count * 3 * sizeof(float));
    mesh.colors    = MemRealloc(m->col, m->count * 4);
    mesh.texcoords = MemRealloc(m->uv,  m->count * 2 * sizeof(float));
    mesh.normals   = MemRealloc(m->n,   m->count * 3 * sizeof(float));
    m->v = NULL; m->col = NULL; m->uv = NULL; m->n = NULL;
    UploadMesh(&mesh, false);
    Model model = LoadModelFromMesh(mesh);   // the model now owns the mesh memory
    if (atlas_ready)  model.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = atlas;
    return model;
}

static void MeshBuf_Free(MeshBuf *m) {
    MemFree(m->v); MemFree(m->col); MemFree(m->uv); MemFree(m->n);
    m->v = NULL; m->col = NULL; m->uv = NULL; m->n = NULL;
}

// ---------- Meshing ----------

// Cube corners. Bit k of a cell's case index is set when corner k is solid.
// This order must match the one mc_table.h was generated with.
static const int CORNER[8][3] = {
    {0,0,0},{1,0,0},{1,1,0},{0,1,0},{0,0,1},{1,0,1},{1,1,1},{0,1,1}
};

// ---------- Up, for the chunk being meshed ----------
static VoxelUpFn up_fn;                              // NULL: up is +y

void Voxel_SetUpFn(VoxelUpFn fn) { up_fn = fn; }
Vector3 Voxel_UpAt(Vector3 p) { return up_fn ? up_fn(p) : (Vector3){ 0, 1, 0 }; }

// Called at the start of every remesh. The light is "0.8 from above, 0.4 from the side that
// +x points to along the ground, 0.3 from the third side". With up = +y that is exactly
// (0.4, 0.8, 0.3), the fixed light for flat worlds.
static void mesh_up_for(const Chunk *c, V3 *up_out, V3 *light_out) {
    V3 up = { 0.0f, 1.0f, 0.0f };
    if (up_fn) {
        float h = CHUNK_N * 0.5f;
        Vector3 u = up_fn((Vector3){ c->cx * CHUNK_N + h, c->cy * CHUNK_N + h, c->cz * CHUNK_N + h });
        up = (V3){ u.x, u.y, u.z };
    }
    // e1: the +x axis with its "up" part removed, so it lies along the ground
    V3 e1 = { 1.0f - up.x * up.x, -up.x * up.y, -up.x * up.z };
    float len = sqrtf(e1.x * e1.x + e1.y * e1.y + e1.z * e1.z);
    if (len < 1e-3f) {                               // up is +x or -x itself: start from +z instead
        e1 = (V3){ -up.z * up.x, -up.z * up.y, 1.0f - up.z * up.z };
        len = sqrtf(e1.x * e1.x + e1.y * e1.y + e1.z * e1.z);
    }
    e1.x /= len; e1.y /= len; e1.z /= len;
    V3 e2 = { e1.y * up.z - e1.z * up.y, e1.z * up.x - e1.x * up.z, e1.x * up.y - e1.y * up.x };   // e1 x up
    *up_out = up;
    *light_out = (V3){ 0.4f * e1.x + 0.8f * up.x + 0.3f * e2.x,
                       0.4f * e1.y + 0.8f * up.y + 0.3f * e2.y,
                       0.4f * e1.z + 0.8f * up.z + 0.3f * e2.z };
}

// The table already winds every triangle to face from solid toward air, so no flipping here
// How much sky light reaches a point: the brightest of the sample points around it (a surface point
// lies between rock, which is dark, and the air it faces). 1 with no light data.
static float cave_factor(const MeshBuf *m, V3 p) {
    if (!m->sky) return 1.0f;
    int x0 = (int)floorf(p.x), y0 = (int)floorf(p.y), z0 = (int)floorf(p.z), best = 0;
    for (int k = 0; k < 8; k++) {
        int x = x0 + (k & 1), y = y0 + ((k >> 1) & 1), z = z0 + ((k >> 2) & 1);
        if (x < 0 || y < 0 || z < 0 || x >= CHUNK_S || y >= CHUNK_S || z >= CHUNK_S) continue;
        int l = m->sky[IDX(x, y, z)];
        if (l > best) best = l;
    }
    return 0.08f + 0.92f * (float)best / 15.0f;
}

static void emit_tri(MeshBuf *m, V3 a, V3 b, V3 c,
                     VoxelMaterial ma, VoxelMaterial mb, VoxelMaterial mc) {
    if (m->count + 3 > m->cap) return;

    V3 ab = { b.x - a.x, b.y - a.y, b.z - a.z };
    V3 ac = { c.x - a.x, c.y - a.y, c.z - a.z };
    V3 n  = { ab.y*ac.z - ab.z*ac.y, ab.z*ac.x - ab.x*ac.z, ab.x*ac.y - ab.y*ac.x };
    float len = sqrtf(n.x*n.x + n.y*n.y + n.z*n.z);
    if (len < 1e-8f) return;                       // degenerate sliver
    n.x /= len; n.y /= len; n.z /= len;

    // Bake simple lighting into the vertex colour
    float shade = n.x*m->light.x + n.y*m->light.y + n.z*m->light.z;
    if (shade < 0.0f) shade = 0.0f;
    float k = 0.35f + 0.65f * shade;
    bool  top = n.x*m->up.x + n.y*m->up.y + n.z*m->up.z > 0.7f;   // flat-ish, facing up

    // One texture per triangle: the shader can't blend tiles, so a triangle spanning two
    // materials takes the tile two of its corners agree on (else the first). The plain
    // colours still blend smoothly between the corners, for when textures are off.
    VoxelMaterial pick = (mb == mc) ? mb : ma;
        int tile = top ? Look(pick)->top_tile : Look(pick)->side_tile;

    V3            tri[3] = { a, b, c };
    VoxelMaterial mat[3] = { ma, mb, mc };
    for (int i = 0; i < 3; i++) {
                Color base = top ? Look(mat[i])->top : Look(mat[i])->side;
        float kv = k * cave_factor(m, tri[i]);                    // darker where the sky does not reach
        Color lit = { (unsigned char)(base.r * kv), (unsigned char)(base.g * kv), (unsigned char)(base.b * kv), 255 };
        put_vertex(m, tri[i], n, lit, kv, tile);
    }
}

// Point on edge p0-p1 where density crosses zero
static V3 edge_point(V3 p0, V3 p1, float d0, float d1) {
    float t = d0 / (d0 - d1);
    return (V3){ p0.x + (p1.x - p0.x) * t,
                 p0.y + (p1.y - p0.y) * t,
                 p0.z + (p1.z - p0.z) * t };
}

// Where a coarse chunk meets a finer one the two meshes do not fit and the gap shows the sky. A
// skirt hides it: along every edge that lies on the chunk's boundary, a strip folded down into
// the ground (against the triangle's normal) by one cell. Drawn from both sides.
static void emit_skirt(MeshBuf *m, const V3 v[3], const VoxelMaterial vm[3], int step) {
    V3 ab = { v[1].x - v[0].x, v[1].y - v[0].y, v[1].z - v[0].z };
    V3 ac = { v[2].x - v[0].x, v[2].y - v[0].y, v[2].z - v[0].z };
    V3 n  = { ab.y*ac.z - ab.z*ac.y, ab.z*ac.x - ab.x*ac.z, ab.x*ac.y - ab.y*ac.x };
    float len = sqrtf(n.x*n.x + n.y*n.y + n.z*n.z);
    if (len < 1e-8f) return;
    float depth = (float)step / len;                   // one cell along the unit normal
    const float eps = 1e-3f, edge = (float)CHUNK_N;
    for (int e = 0; e < 3; e++) {
        V3 p = v[e], q = v[(e + 1) % 3];
        VoxelMaterial mp = vm[e], mq = vm[(e + 1) % 3];
        const float *pf = &p.x, *qf = &q.x;
        bool on_boundary = false;
        for (int a = 0; a < 3; a++)
            if ((fabsf(pf[a]) < eps && fabsf(qf[a]) < eps) || (fabsf(pf[a] - edge) < eps && fabsf(qf[a] - edge) < eps)) on_boundary = true;
        if (!on_boundary) continue;
        V3 p2 = { p.x - n.x * depth, p.y - n.y * depth, p.z - n.z * depth };
        V3 q2 = { q.x - n.x * depth, q.y - n.y * depth, q.z - n.z * depth };
        emit_tri(m, p, q, q2, mp, mq, mq);  emit_tri(m, p, q2, p2, mp, mq, mp);
        emit_tri(m, p, q2, q, mp, mq, mq);  emit_tri(m, p, p2, q2, mp, mp, mq);
    }
}

// Far chunks mesh from every step-th sample, and the stored density is clamped, so interpolating between
// two samples a few metres apart puts the surface in the wrong place. Instead the vertex goes where the
// density really changes sign, found by walking the edge one fine sample at a time.
static V3 coarse_edge_point(const Chunk *c, const int ga[3], const int gb[3], int step) {
    int dir[3] = { (gb[0] > ga[0]) - (gb[0] < ga[0]), (gb[1] > ga[1]) - (gb[1] < ga[1]), (gb[2] > ga[2]) - (gb[2] < ga[2]) };
    int i0 = IDX(ga[0], ga[1], ga[2]);
    float prev = c->density[i0];
    if (prev > 0.0f && Voxel_IsCube(c->material[i0])) prev = VOXEL_CUBE_FIELD;
    for (int i = 1; i <= step; i++) {
        int g[3] = { ga[0] + dir[0] * i, ga[1] + dir[1] * i, ga[2] + dir[2] * i };
        int ix = IDX(g[0], g[1], g[2]);
        float f = c->density[ix];
        if (f > 0.0f && Voxel_IsCube(c->material[ix])) f = VOXEL_CUBE_FIELD;
        if ((f > 0.0f) != (prev > 0.0f)) {
            float t = (float)(i - 1) + prev / (prev - f);
            return (V3){ (float)ga[0] + dir[0] * t, (float)ga[1] + dir[1] * t, (float)ga[2] + dir[2] * t };
        }
        prev = f;
    }
    return (V3){ (ga[0] + gb[0]) * 0.5f, (ga[1] + gb[1]) * 0.5f, (ga[2] + gb[2]) * 0.5f };
}

// ---------- Cube blocks ----------

// One face of a cube: n is the outward normal, and u x v = n, so walking the corners
// (-u,-v) -> (+u,-v) -> (+u,+v) -> (-u,+v) winds counter-clockwise seen from outside.
typedef struct { int n[3], u[3], v[3]; } CubeFace;
static const CubeFace FACES[6] = {
    { { 1, 0, 0}, {0, 1, 0}, {0, 0, 1} },
    { {-1, 0, 0}, {0, 0, 1}, {0, 1, 0} },
    { { 0, 1, 0}, {0, 0, 1}, {1, 0, 0} },
    { { 0,-1, 0}, {1, 0, 0}, {0, 0, 1} },
    { { 0, 0, 1}, {1, 0, 0}, {0, 1, 0} },
    { { 0, 0,-1}, {0, 1, 0}, {1, 0, 0} },
};

// A solid cube voxel at a sample position. Outside this chunk's samples we cannot know,
// so we say no: the face is drawn, and at worst it is hidden inside a neighbouring block.
static bool is_cube_solid(const Chunk *c, int x, int y, int z) {
    if (x < 0 || y < 0 || z < 0 || x > CHUNK_N || y > CHUNK_N || z > CHUNK_N) return false;
    int i = IDX(x, y, z);
    return c->density[i] > 0.0f && Voxel_IsCube(c->material[i]);
}

// Draws the exposed faces of every cube voxel this chunk owns. A voxel is owned by the
// chunk where its local index is 0..CHUNK_N-1 (index CHUNK_N is the neighbour's copy).
// Faces against other cubes are skipped. Faces against terrain are kept: the terrain
// surface can sit a little below the cube's edge, and skipping would leave a crack.
static void emit_cubes(const Chunk *c, MeshBuf *m) {
    static const int SU[4] = { -1,  1, 1, -1 };
    static const int SV[4] = { -1, -1, 1,  1 };
    for (int z = 0; z < CHUNK_N; z++)
    for (int y = 0; y < CHUNK_N; y++)
    for (int x = 0; x < CHUNK_N; x++) {
        if (!is_cube_solid(c, x, y, z)) continue;
        VoxelMaterial mat = c->material[IDX(x, y, z)];
        for (int f = 0; f < 6; f++) {
            const CubeFace *F = &FACES[f];
            if (is_cube_solid(c, x + F->n[0], y + F->n[1], z + F->n[2])) continue;
            V3 q[4];
            for (int k = 0; k < 4; k++) {
                q[k].x = x + 0.5f * (F->n[0] + SU[k] * F->u[0] + SV[k] * F->v[0]);
                q[k].y = y + 0.5f * (F->n[1] + SU[k] * F->u[1] + SV[k] * F->v[1]);
                q[k].z = z + 0.5f * (F->n[2] + SU[k] * F->u[2] + SV[k] * F->v[2]);
            }
            emit_tri(m, q[0], q[1], q[2], mat, mat, mat);
            emit_tri(m, q[0], q[2], q[3], mat, mat, mat);
        }
    }
}

// ---------- Liquids ----------
//
// The surface is marching cubes over a second field: liquid and solid samples count as "full",
// air as "empty". It is smooth, and it follows the ground's own cut, so it works whichever way
// is up, on a flat world or on a planet. Only cells with a liquid corner give triangles; the
// rest is the ground meeting air, which the ground mesh already draws.

#define GROUND_TOP     (VOXEL_SOLID / (VOXEL_SOLID - VOXEL_AIR))   // 0.375: where flat ground meets air
#define LIQUID_SURFACE 0.3f   // how far above a liquid sample its surface sits: must stay under GROUND_TOP, so ground beside water hides the edge
#define LIQUID_UNDER_GROUND 0.15f   // the same, along an edge from ground to air: well under the ground's 0.375
#define LIQUID_LEVEL   (1.0f - LIQUID_SURFACE)   // a liquid sample's field is its fill minus this: brim full gives LIQUID_SURFACE
#define LIQUID_FULL    LIQUID_SURFACE
#define LIQUID_EMPTY   (-LIQUID_LEVEL)

// The surface triangles of this chunk's liquid. Writes into m, or only counts them if m->v is
// NULL. Returns the triangle count (stops writing when m is full).
static int emit_liquid(const Chunk *c, MeshBuf *m, int step) {
    int tris = 0;
    for (int z = 0; z < CHUNK_N; z += step)
    for (int y = 0; y < CHUNK_N; y += step)
    for (int x = 0; x < CHUNK_N; x += step) {
        float d8[8]; V3 p8[8]; bool wet8[8];
        int cube = 0, liquid_corner = -1;
        for (int k = 0; k < 8; k++) {
            int gx = x + CORNER[k][0] * step, gy = y + CORNER[k][1] * step, gz = z + CORNER[k][2] * step;
            int i = IDX(gx, gy, gz);
            bool wet = c->density[i] <= 0.0f && Voxel_IsLiquid(c->material[i]);
            wet8[k] = wet;
            if (wet && liquid_corner < 0) liquid_corner = k;
            // The field the surface is cut from: ground is "full", air "empty", and liquid by its fill level, which
            // a liquid sample keeps in its density (-1 = brim full, the default; 0 = nothing). A sample filled below
            // LIQUID_LEVEL counts as empty, so the surface slopes between samples with different fills.
            if (wet)                       d8[k] = fminf(-c->density[i], 1.0f) - LIQUID_LEVEL;
            else if (c->density[i] > 0.0f) d8[k] = LIQUID_FULL;
            else                           d8[k] = LIQUID_EMPTY;
            p8[k] = (V3){ (float)gx, (float)gy, (float)gz };
            if (d8[k] > 0.0f) cube |= 1 << k;
        }
        if (liquid_corner < 0 || cube == 0 || cube == 255) continue;
        const MaterialLook *look = Look(c->material[IDX(x + CORNER[liquid_corner][0] * step, y + CORNER[liquid_corner][1] * step, z + CORNER[liquid_corner][2] * step)]);
        const signed char *tri = MC_TRI[cube];
        for (int t = 0; tri[t] != -1; t += 3) {
            tris++;
            if (!m->v) continue;
            if (m->count + 3 > m->cap) return tris;
            V3 v[3];
            for (int j = 0; j < 3; j++) {
                int a = MC_EDGE[(int)tri[t + j]][0], b = MC_EDGE[(int)tri[t + j]][1];
                // Between liquid and air the surface sits LIQUID_SURFACE above the liquid. Between ground and air it
                // sits lower, under the ground's own surface, so the water slopes down and hides where it meets the ground.
                int f = d8[a] > 0.0f ? a : b, e = f == a ? b : a;
                float reach = (wet8[f] ? d8[f] / (d8[f] - d8[e]) : LIQUID_UNDER_GROUND) / (float)step;   // a metre-scale offset along a longer edge
                v[j] = (V3){ p8[f].x + (p8[e].x - p8[f].x) * reach, p8[f].y + (p8[e].y - p8[f].y) * reach,
                             p8[f].z + (p8[e].z - p8[f].z) * reach };
            }
            V3 e1 = { v[1].x - v[0].x, v[1].y - v[0].y, v[1].z - v[0].z };
            V3 e2 = { v[2].x - v[0].x, v[2].y - v[0].y, v[2].z - v[0].z };
            V3 n = { e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x };
            float len = sqrtf(n.x * n.x + n.y * n.y + n.z * n.z);
            if (len < 1e-8f) continue;                        // a sliver
            n.x /= len; n.y /= len; n.z /= len;
            bool top = n.x * m->up.x + n.y * m->up.y + n.z * m->up.z > 0.7f;
            for (int j = 0; j < 3; j++) {
                float f = cave_factor(m, v[j]);
                Color base = top ? look->top : look->side;
                Color lit = { (unsigned char)(base.r * f), (unsigned char)(base.g * f), (unsigned char)(base.b * f), base.a };
                put_vertex(m, v[j], n, lit, (top ? 1.0f : 0.8f) * f, -1);
            }
        }
    }
    return tris;
}

// The liquid surface as CPU data, or an empty buffer when there is none
static MeshBuf build_liquid(const Chunk *c, V3 up, V3 sun, int step) {
    MeshBuf count = { 0 };
    int tris = emit_liquid(c, &count, step);                   // first pass: how much room?
    if (tris == 0) return (MeshBuf){ 0 };
    MeshBuf m = MeshBuf_Alloc(tris * 3);
    m.up = up; m.light = sun;
    emit_liquid(c, &m, step);
    if (m.count == 0) { MeshBuf_Free(&m); return (MeshBuf){ 0 }; }
    return m;
}

void Chunk_Init(Chunk *c, int cx, int cy, int cz) {
    memset(c, 0, sizeof(*c));
    c->cx = cx; c->cy = cy; c->cz = cz;
}

void Chunk_Fill(Chunk *c, DensityFn fn, void *user) {
    float ox = (float)(c->cx * CHUNK_N);
    float oy = (float)(c->cy * CHUNK_N);
    float oz = (float)(c->cz * CHUNK_N);
    for (int z = 0; z < CHUNK_S; z++)
        for (int y = 0; y < CHUNK_S; y++)
            for (int x = 0; x < CHUNK_S; x++) {
                int i = IDX(x, y, z);
                c->material[i] = 0;                // default if the game doesn't set one
                float d = fn(ox + x, oy + y, oz + z, user, &c->material[i]);
                c->density[i] = Voxel_ClampDensity(d);
            }
}

void Chunk_FillWith(Chunk *c, ChunkFillFn fill, void *user) {
    memset(c->material, 0, sizeof c->material);       // default if the game doesn't set one
    fill(c->cx * CHUNK_N, c->cy * CHUNK_N, c->cz * CHUNK_N, c->density, c->material, user);
    for (int i = 0; i < CHUNK_S * CHUNK_S * CHUNK_S; i++)
        c->density[i] = Voxel_ClampDensity(c->density[i]);
}

// True if this chunk can have no visible surface: every sample air, or every sample smooth
// solid. Checking costs a few microseconds; building a mesh for nothing costs far more.
static bool NothingToDraw(const Chunk *c) {
    int n = CHUNK_S * CHUNK_S * CHUNK_S, solid = 0;
    for (int i = 0; i < n; i++) {
        if (c->density[i] <= 0.0f) {
            if (Voxel_IsLiquid(c->material[i])) return false;   // water to draw
            continue;
        }
        if (Voxel_IsCube(c->material[i])) return false;   // cubes are drawn on their own
        solid++;
    }
    return solid == 0 || solid == n;
}

// What a remesh makes before it goes to the graphics card: plain arrays, so it can be built on
// any thread (see Chunk_BuildMesh)
struct ChunkMesh { MeshBuf solid, liquid; };

void Voxel_PrepareMeshing(void) { palette_init(); }

void ChunkMesh_Free(ChunkMesh *mesh) {
    if (!mesh) return;
    MeshBuf_Free(&mesh->solid);
    MeshBuf_Free(&mesh->liquid);
    free(mesh);
}

ChunkMesh *Chunk_BuildMesh(const Chunk *c) {
    if (!palette_ready) palette_init();                // on the main thread, before workers start: Voxel_PrepareMeshing
    V3 up, sun;
    mesh_up_for(c, &up, &sun);                       // which way is up here: grass tops and the baked light
    if (NothingToDraw(c)) return NULL;                 // all sky or all rock: no mesh at all
    ChunkMesh *out = calloc(1, sizeof *out);
    if (!out) return NULL;
    int lod = c->lod < 0 ? 0 : c->lod > 3 ? 3 : c->lod;
    int step = 1 << lod;                               // far chunks are meshed from every step-th sample
    out->liquid = build_liquid(c, up, sun, step);

    // Worst case: 6 faces of 2 triangles per cube voxel (more than marching's 5 per cell).
    // We shrink afterward.
    MeshBuf m = MeshBuf_Alloc(CHUNK_N * CHUNK_N * CHUNK_N * 6 * 6);
    m.up = up; m.light = sun;
    m.sky = c->sky_valid ? c->sky : NULL;

    for (int z = 0; z < CHUNK_N; z += step)
    for (int y = 0; y < CHUNK_N; y += step)
    for (int x = 0; x < CHUNK_N; x += step) {
        // 1. Read the cell's 8 corners and build its case index (one bit per solid corner)
        float d8[8]; V3 p8[8]; VoxelMaterial m8[8]; int g8[8][3];
        int cube = 0;
        for (int k = 0; k < 8; k++) {
            int gx = x + CORNER[k][0] * step, gy = y + CORNER[k][1] * step, gz = z + CORNER[k][2] * step;
            int i  = IDX(gx, gy, gz);
            d8[k] = c->density[i];
            m8[k] = c->material[i];
                        if (d8[k] > 0.0f && Voxel_IsCube(m8[k])) d8[k] = VOXEL_CUBE_FIELD;    // air to the mesher: cubes are drawn separately
            p8[k] = (V3){ (float)gx, (float)gy, (float)gz };
            g8[k][0] = gx; g8[k][1] = gy; g8[k][2] = gz;
            if (d8[k] > 0.0f) cube |= 1 << k;
        }
        if (cube == 0 || cube == 255) continue;    // all air or all solid: no surface

        // 2. The table lists this case's triangles as edge numbers, ended by -1.
        //    Each vertex sits where density crosses zero on that edge, and takes the
        //    material of the edge's SOLID corner: that is what you are looking at.
        const signed char *tri = MC_TRI[cube];
        for (int t = 0; tri[t] != -1; t += 3) {
            V3 v[3]; VoxelMaterial vm[3];
            for (int j = 0; j < 3; j++) {
                int a = MC_EDGE[(int)tri[t + j]][0], b = MC_EDGE[(int)tri[t + j]][1];
                v[j]  = step > 1 ? coarse_edge_point(c, g8[a], g8[b], step) : edge_point(p8[a], p8[b], d8[a], d8[b]);
                vm[j] = d8[a] > 0.0f ? m8[a] : m8[b];
            }
            emit_tri(&m, v[0], v[1], v[2], vm[0], vm[1], vm[2]);
            if (step > 1) emit_skirt(&m, v, vm, step);
        }
    }

    if (step == 1) emit_cubes(c, &m);                  // far away, cube blocks are left out
    if (m.count == 0) MeshBuf_Free(&m);
    out->solid = m;
    if (!out->solid.v && !out->liquid.v) { free(out); return NULL; }
    return out;
}

static unsigned last_ground;
unsigned Chunk_LastGround(void) { return last_ground; }

// Copies the solid mesh's triangles (world space) into the chunk, for physics
static void keep_collision(Chunk *c, const ChunkMesh *mesh) {
    c->ground = ++last_ground;
    free(c->col);
    c->col = NULL;
    c->col_tris = 0;
    if (!mesh || !mesh->solid.v || mesh->solid.count < 3) return;
    int tris = mesh->solid.count / 3;
    float *t = malloc((size_t)tris * 9 * sizeof(float));
    if (!t) return;
    float ox = (float)(c->cx * CHUNK_N), oy = (float)(c->cy * CHUNK_N), oz = (float)(c->cz * CHUNK_N);
    for (int i = 0; i < tris * 3; i++) {
        t[i * 3 + 0] = mesh->solid.v[i * 3 + 0] + ox;
        t[i * 3 + 1] = mesh->solid.v[i * 3 + 1] + oy;
        t[i * 3 + 2] = mesh->solid.v[i * 3 + 2] + oz;
    }
    c->col = t;
    c->col_tris = tris;
}

void Chunk_ApplyCollision(Chunk *c, ChunkMesh *mesh) {
    keep_collision(c, mesh);
    ChunkMesh_Free(mesh);
}

void Chunk_RemeshCollision(Chunk *c) {
    palette_init();
    c->dirty = false;
    Chunk_ApplyCollision(c, Chunk_BuildMesh(c));
}

void Chunk_ApplyMesh(Chunk *c, ChunkMesh *mesh) {
    keep_collision(c, mesh);
    if (c->has_model)  { UnloadModel(c->model);  c->has_model = false; }
    if (c->has_liquid) { UnloadModel(c->liquid); c->has_liquid = false; }
    if (!mesh) return;
    if (mesh->solid.v)  { c->model  = MeshBuf_ToModel(&mesh->solid);  c->has_model = true; }
    if (mesh->liquid.v) { c->liquid = MeshBuf_ToModel(&mesh->liquid); c->has_liquid = true; }
    free(mesh);
}

void Chunk_Remesh(Chunk *c) {
    palette_init();
    c->dirty = false;
    Chunk_ApplyMesh(c, Chunk_BuildMesh(c));
}

void Chunk_DrawIn(const Chunk *c, Matrix parent) {
    if (!c->has_model) return;
    Vector3 origin = { (float)(c->cx * CHUNK_N), (float)(c->cy * CHUNK_N), (float)(c->cz * CHUNK_N) };
    ModelDraw(&c->model, MatrixMultiply(MatrixTranslate(origin.x, origin.y, origin.z), parent), light, shader_ready ? shader : (RenderShader){ 0 });
}

void Chunk_DrawLiquidIn(const Chunk *c, Matrix parent) {
    if (!c->has_liquid) return;
    Vector3 origin = { (float)(c->cx * CHUNK_N), (float)(c->cy * CHUNK_N), (float)(c->cz * CHUNK_N) };
    ModelDraw(&c->liquid, MatrixMultiply(MatrixTranslate(origin.x, origin.y, origin.z), parent), light, shader_ready ? shader : (RenderShader){ 0 });
}

void Chunk_Draw(const Chunk *c) { Chunk_DrawIn(c, MatrixIdentity()); }
void Chunk_DrawLiquid(const Chunk *c) { Chunk_DrawLiquidIn(c, MatrixIdentity()); }

void Chunk_Free(Chunk *c) {
    free(c->col); c->col = NULL; c->col_tris = 0;
    if (c->has_model)  { UnloadModel(c->model);  c->has_model = false; }
    if (c->has_liquid) { UnloadModel(c->liquid); c->has_liquid = false; }
}

// Convert a world voxel coordinate to this chunk's local index. False if outside.
static bool local_index(const Chunk *c, int wx, int wy, int wz, int *out) {
    int lx = wx - c->cx * CHUNK_N;
    int ly = wy - c->cy * CHUNK_N;
    int lz = wz - c->cz * CHUNK_N;
    if (lx < 0 || lx > CHUNK_N || ly < 0 || ly > CHUNK_N || lz < 0 || lz > CHUNK_N)
        return false;
    *out = IDX(lx, ly, lz);
    return true;
}

bool Chunk_SetVoxel(Chunk *c, int wx, int wy, int wz, float density, VoxelMaterial mat) {
    int i;
    if (!local_index(c, wx, wy, wz, &i)) return false;
    density = Voxel_ClampDensity(density);
    if (c->density[i] == density && c->material[i] == mat) return false;   // nothing to do
    c->density[i]  = density;
    c->material[i] = mat;
    c->edited = true;
    c->dirty  = true;
    c->light_dirty = true;
    return true;
}

bool Chunk_GetVoxel(const Chunk *c, int wx, int wy, int wz, float *density, VoxelMaterial *mat) {
    int i;
    if (!local_index(c, wx, wy, wz, &i)) return false;
    if (density) *density = c->density[i];
    if (mat)     *mat     = c->material[i];
    return true;
}

bool Chunk_Sample(const Chunk *c, float wx, float wy, float wz, float *out) {
    int ix = (int)floorf(wx - (float)(c->cx * CHUNK_N) + 0.5f);
    int iy = (int)floorf(wy - (float)(c->cy * CHUNK_N) + 0.5f);
    int iz = (int)floorf(wz - (float)(c->cz * CHUNK_N) + 0.5f);
    if (ix < 0 || ix > CHUNK_N || iy < 0 || iy > CHUNK_N || iz < 0 || iz > CHUNK_N)
        return false;
    *out = c->density[IDX(ix, iy, iz)];
    return true;
}
