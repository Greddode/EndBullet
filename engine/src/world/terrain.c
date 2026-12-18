#include "world/terrain_internal.h"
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
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILE_VERSION  1

// ---------- Shared drawing state ----------

static RenderShader shader;
static bool     shader_ready;
static int      loc_tint, loc_tiling, loc_morph;
static LightingLocs locs;
static int      tex_index[TERRAIN_LAYERS];   // where layer i's texture binds (texture0..3)
static Vector3  sun_dir   = { -0.4f, -1.0f, -0.3f };
static Vector3  sun_col   = { 1.0f, 0.95f, 0.85f };
static Vector3  amb_col   = { 0.35f, 0.40f, 0.48f };
static Vector3  fog_col   = { 0.62f, 0.72f, 0.82f };
static float    fog_density = 0.0f;
static bool     wireframe;
static int      tiles_drawn;

// (Direct3D 11 builds take the HLSL version: see engine/rlcompat/README.md for its rules)
#if defined(RLC_HLSL)
static const char *VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; float morph; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float3 vertexNormal : NORMAL; float4 vertexColor : COLOR0; float2 vertexTexCoord2 : TEXCOORD1; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float3 normal : TEXCOORD1; float4 splat : TEXCOORD2; float3 world : TEXCOORD3; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) {\n"
    "    vs_out o;\n"
    "    float3 p = i.vertexPosition; p.y += i.vertexTexCoord2.x * morph;\n"
    "    o.uv = i.vertexTexCoord; o.normal = i.vertexNormal; o.splat = i.vertexColor; o.world = p;\n"
    "    o.pos = mul(mvp, float4(p, 1.0));\n"
    "    return o;\n"
    "}\n";

static const char *FS_HEAD =
    "cbuffer fs_params : register(b0) { float4 layerTint[4]; float4 layerTiling; };\n"
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "Texture2D texture1 : register(t1); SamplerState texture1_smp : register(s1);\n"
    "Texture2D texture2 : register(t2); SamplerState texture2_smp : register(s2);\n"
    "Texture2D texture3 : register(t3); SamplerState texture3_smp : register(s3);\n"
    "struct ps_in { float2 uv : TEXCOORD0; float3 normal : TEXCOORD1; float4 splat : TEXCOORD2; float3 world : TEXCOORD3; };\n";
static const char *FS_MAIN =
    "float4 main(ps_in i) : SV_Target0 {\n"
    "    float4 w = i.splat; float s = w.r + w.g + w.b + w.a;\n"
    "    w = s > 0.0 ? w / s : float4(1.0, 0.0, 0.0, 0.0);\n"
    "    float3 c = texture0.Sample(texture0_smp, i.uv * layerTiling.x).rgb * layerTint[0].rgb * w.r\n"
    "             + texture1.Sample(texture1_smp, i.uv * layerTiling.y).rgb * layerTint[1].rgb * w.g\n"
    "             + texture2.Sample(texture2_smp, i.uv * layerTiling.z).rgb * layerTint[2].rgb * w.b\n"
    "             + texture3.Sample(texture3_smp, i.uv * layerTiling.w).rgb * layerTint[3].rgb * w.a;\n"
    "    float3 lit = eb_lit(c, 0.0, 0.9, normalize(i.normal), i.world);\n"
    "    return float4(eb_fog(lit, i.world), 1.0);\n"
    "}\n";
#else
static const char *VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal; in vec4 vertexColor; in vec2 vertexTexCoord2;\n"
    "uniform mat4 mvp; uniform float morph;\n"
    "out vec2 uv; out vec3 normal; out vec4 splat; out vec3 world;\n"
    "void main() {\n"
    "    vec3 p = vertexPosition; p.y += vertexTexCoord2.x * morph;\n"      /* toward the next coarser level's surface */
    "    uv = vertexTexCoord; normal = vertexNormal; splat = vertexColor; world = p;\n"
    "    gl_Position = mvp * vec4(p, 1.0);\n"
    "}\n";

static const char *FS_HEAD =
    "#version 330\n"
    "in vec2 uv; in vec3 normal; in vec4 splat; in vec3 world;\n"
    "uniform sampler2D texture0;\n"
    "uniform sampler2D texture1;\n"
    "uniform sampler2D texture2;\n"
    "uniform sampler2D texture3;\n"
    "uniform vec4 layerTint[4];\n"
    "uniform vec4 layerTiling;\n"
    "out vec4 finalColor;\n";
static const char *FS_MAIN =
    "void main() {\n"
    "    vec4 w = splat; float s = w.r + w.g + w.b + w.a;\n"
    "    w = s > 0.0 ? w / s : vec4(1.0, 0.0, 0.0, 0.0);\n"
    "    vec3 c = texture(texture0, uv * layerTiling.x).rgb * layerTint[0].rgb * w.r\n"
    "           + texture(texture1, uv * layerTiling.y).rgb * layerTint[1].rgb * w.g\n"
    "           + texture(texture2, uv * layerTiling.z).rgb * layerTint[2].rgb * w.b\n"
    "           + texture(texture3, uv * layerTiling.w).rgb * layerTint[3].rgb * w.a;\n"
    "    vec3 lit = eb_lit(c, 0.0, 0.9, normalize(normal), world);\n"
    "    finalColor = vec4(eb_fog(lit, world), 1.0);\n"
    "}\n";
#endif

static void shader_init(void) {
    if (shader_ready) return;
    size_t n = strlen(FS_HEAD) + strlen(LIGHTING_FS) + strlen(FS_MAIN) + 1;
    char *fs = malloc(n);
    if (fs) snprintf(fs, n, "%s%s%s", FS_HEAD, LIGHTING_FS, FS_MAIN);
    shader = fs ? Render_LoadShader(VS, fs) : (RenderShader){ 0 };
    free(fs);
    Lighting_Locate(shader, &locs);
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        char name[16];
        snprintf(name, sizeof name, "texture%d", i);
        tex_index[i] = Render_ShaderLocation(shader, name) - RENDER_IMAGE_LOC;
    }
    loc_tint        = Render_ShaderLocation(shader, "layerTint");
    loc_tiling      = Render_ShaderLocation(shader, "layerTiling");
    loc_morph       = Render_ShaderLocation(shader, "morph");

    shader_ready = true;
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
};

static const char *const default_surface[TERRAIN_LAYERS] = { "grass", "dirt", "rock", "sand" };

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

Terrain *Terrain_Create(int cells, float spacing) {
    cells = clampi(cells, TERRAIN_MIN_CELLS, TERRAIN_MAX_CELLS);
    cells = (cells + TERRAIN_TILE - 1) / TERRAIN_TILE * TERRAIN_TILE;
    if (!(spacing > 0.05f)) spacing = 1.0f;

    Terrain *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    t->cells = cells;
    t->n = cells + 1;
    t->spacing = spacing;
    t->tiles = cells / TERRAIN_TILE;
    size_t count = (size_t)t->n * t->n;
    t->h     = calloc(count, sizeof *t->h);
    t->splat = malloc(count * sizeof *t->splat);
    t->hole  = calloc(count, 1);
    t->tile  = calloc((size_t)t->tiles * t->tiles, sizeof *t->tile);
    if (!t->h || !t->splat || !t->hole || !t->tile) { Terrain_Free(t); return NULL; }
    for (size_t i = 0; i < count; i++) t->splat[i] = (Color){ 255, 0, 0, 0 };
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        t->layer_tint[i] = default_tint[i];
        t->layer_tiling[i] = 0.25f;
        snprintf(t->layer_surface[i], sizeof t->layer_surface[i], "%s", default_surface[i]);
    }
    return t;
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

int terrain_unload_some(Terrain *t, int max_tiles) {
    int total = t->tiles * t->tiles, left = 0;
    for (int i = t->unload_at; i < total; i++) {
        if (!t->tile[i].have && !t->tile[i].mesh[0].vaoId) continue;
        if (max_tiles-- > 0) { tile_unload(&t->tile[i]); t->unload_at = i + 1; }
        else left++;
    }
    return left;
}

void terrain_unload_meshes(Terrain *t) {
    if (t->tile) for (int i = 0; i < t->tiles * t->tiles; i++) tile_unload(&t->tile[i]);
}

// A Terrain with no samples of its own, for a streamed world to wrap its regions in
Terrain *terrain_new_shell(int cells, float spacing) {
    Terrain *t = Terrain_Create(TERRAIN_MIN_CELLS, spacing);
    if (!t) return NULL;
    free(t->h); free(t->splat); free(t->hole); free(t->tile);
    t->h = NULL; t->splat = NULL; t->hole = NULL; t->tile = NULL;
    t->tiles = 0;
    t->cells = cells;
    t->n = cells + 1;
    return t;
}

void Terrain_Free(Terrain *t) {
    if (!t) return;
    if (t->sw) { ts_free(t); return; }
    if (t->tile) for (int i = 0; i < t->tiles * t->tiles; i++) tile_unload(&t->tile[i]);
    free(t->tile);
    free(t->h);
    free(t->splat);
    free(t->hole);
    free(t->slot);
    free(t->saved);
    free(t);
}

Terrain *Terrain_Clone(const Terrain *t) {
    if (t->sw) return ts_clone(t);
    Terrain *c = Terrain_Create(t->cells, t->spacing);
    if (!c) return NULL;
    size_t count = (size_t)t->n * t->n;
    memcpy(c->h, t->h, count * sizeof *t->h);
    memcpy(c->splat, t->splat, count * sizeof *t->splat);
    memcpy(c->hole, t->hole, count);
    c->hole_cells = t->hole_cells;
    memcpy(c->layer_tex, t->layer_tex, sizeof c->layer_tex);
    memcpy(c->layer_path, t->layer_path, sizeof c->layer_path);
    memcpy(c->layer_tint, t->layer_tint, sizeof c->layer_tint);
    memcpy(c->layer_tiling, t->layer_tiling, sizeof c->layer_tiling);
    memcpy(c->layer_surface, t->layer_surface, sizeof c->layer_surface);
    c->min_h = t->min_h;
    c->max_h = t->max_h;
    return c;
}

int     Terrain_Cells(const Terrain *t)   { return t->cells; }
float   Terrain_Spacing(const Terrain *t) { return t->spacing; }
float   Terrain_Size(const Terrain *t)    { return t->cells * t->spacing; }

Vector3 Terrain_Center(const Terrain *t) {
    float c = Terrain_Size(t) * 0.5f;
    return (Vector3){ c, Terrain_HeightAt(t, c, c), c };
}

// ---------- Samples ----------

static inline float H(const Terrain *t, int ix, int iz) {
    if (t->owner && (ix < 0 || iz < 0 || ix > t->cells || iz > t->cells)) return ts_neighbour_h(t, ix, iz);   // a region: the next one's samples
    ix = clampi(ix, 0, t->cells); iz = clampi(iz, 0, t->cells);
    return t->h[iz * t->n + ix];
}

float terrain_h(const Terrain *t, int ix, int iz) { return H(t, ix, iz); }

static void block_read(const Terrain *t, UndoBlock *b, float *h, Color *s, uint8_t *k) {
    for (int z = 0; z < b->d; z++) {
        size_t src = (size_t)(b->z0 + z) * t->n + b->x0;
        memcpy(h + z * UNDO_BLOCK, t->h + src, b->w * sizeof *h);
        memcpy(s + z * UNDO_BLOCK, t->splat + src, b->w * sizeof *s);
        memcpy(k + z * UNDO_BLOCK, t->hole + src, b->w);
    }
}

// Called before a sample changes: while editing, its block's first change saves the block
static void touch(Terrain *t, int ix, int iz) {
    if (!t->editing) return;
    int bi = (iz / UNDO_BLOCK) * t->blocks + ix / UNDO_BLOCK;
    if (t->slot[bi] >= 0) return;
    if (t->saved_count == t->saved_cap) {
        int cap = t->saved_cap ? t->saved_cap * 2 : 16;
        UndoBlock *nb = realloc(t->saved, (size_t)cap * sizeof *nb);
        if (!nb) return;                                    // this block can't be undone
        t->saved = nb; t->saved_cap = cap;
    }
    UndoBlock *b = &t->saved[t->saved_count];
    b->x0 = ix / UNDO_BLOCK * UNDO_BLOCK; b->z0 = iz / UNDO_BLOCK * UNDO_BLOCK;
    b->w = t->n - b->x0 < UNDO_BLOCK ? t->n - b->x0 : UNDO_BLOCK;
    b->d = t->n - b->z0 < UNDO_BLOCK ? t->n - b->z0 : UNDO_BLOCK;
    block_read(t, b, b->before_h, b->before_s, b->before_k);
    t->slot[bi] = t->saved_count++;
}

// Tiles whose meshes use samples in [x0..x1] x [z0..z1] (normals reach one sample further)
void terrain_mark_rect(Terrain *t, int x0, int z0, int x1, int z1) {
    if (x1 < 0 || z1 < 0 || x0 > t->cells || z0 > t->cells) return;
    int a = clampi((x0 - 1) / TERRAIN_TILE, 0, t->tiles - 1), b = clampi((x1 + 1) / TERRAIN_TILE, 0, t->tiles - 1);
    int c = clampi((z0 - 1) / TERRAIN_TILE, 0, t->tiles - 1), d = clampi((z1 + 1) / TERRAIN_TILE, 0, t->tiles - 1);
    for (int tz = c; tz <= d; tz++)
        for (int tx = a; tx <= b; tx++) t->tile[tz * t->tiles + tx].built = false;
}

static void dirty_rect(Terrain *t, int x0, int z0, int x1, int z1) {
    t->dirty = true;
    terrain_mark_rect(t, x0, z0, x1, z1);
}

float Terrain_GetSample(const Terrain *t, int ix, int iz) {
    if (t->sw) return ts_sample(t, ix, iz);
    if (ix < 0 || iz < 0 || ix > t->cells || iz > t->cells) return 0.0f;
    return t->h[iz * t->n + ix];
}

static void set_h(Terrain *t, int ix, int iz, float h) {
    if (!isfinite(h)) return;
    touch(t, ix, iz);
    t->h[iz * t->n + ix] = h;
    if (h < t->min_h) t->min_h = h;
    if (h > t->max_h) t->max_h = h;
}

void Terrain_SetSample(Terrain *t, int ix, int iz, float h) {
    if (t->sw) { ts_set_sample(t, ix, iz, h); return; }
    if (ix < 0 || iz < 0 || ix > t->cells || iz > t->cells) return;
    set_h(t, ix, iz, h);
    dirty_rect(t, ix, iz, ix, iz);
}

Color Terrain_GetSplat(const Terrain *t, int ix, int iz) {
    if (t->sw) return ts_splat(t, ix, iz);
    if (ix < 0 || iz < 0 || ix > t->cells || iz > t->cells) return (Color){ 255, 0, 0, 0 };
    return t->splat[iz * t->n + ix];
}

// Scale four weights so they add up to exactly 255
static Color normalize_splat(float w[4]) {
    float s = w[0] + w[1] + w[2] + w[3];
    if (s <= 0.0f) return (Color){ 255, 0, 0, 0 };
    int v[4], total = 0, big = 0;
    for (int i = 0; i < 4; i++) {
        v[i] = (int)(w[i] / s * 255.0f + 0.5f);
        total += v[i];
        if (w[i] > w[big]) big = i;
    }
    v[big] = clampi(v[big] + (255 - total), 0, 255);     // rounding leftovers go to the strongest
    return (Color){ (unsigned char)v[0], (unsigned char)v[1], (unsigned char)v[2], (unsigned char)v[3] };
}

void Terrain_SetSplat(Terrain *t, int ix, int iz, Color c) {
    if (t->sw) { ts_set_splat(t, ix, iz, c); return; }
    if (ix < 0 || iz < 0 || ix > t->cells || iz > t->cells) return;
    float w[4] = { c.r, c.g, c.b, c.a };
    touch(t, ix, iz);
    t->splat[iz * t->n + ix] = normalize_splat(w);
    dirty_rect(t, ix, iz, ix, iz);
}

// Stretches a w x h picture (heights 0..1, row by row) over the whole terrain, interpolating
// A region of a world takes its part: its sample (0, 0) is sample (ox, oz) of 'total' cells.
void terrain_import_part(Terrain *t, const float *p, int w, int h, float min_h, float max_h, int ox, int oz, int total) {
    for (int iz = 0; iz <= t->cells; iz++) {
        for (int ix = 0; ix <= t->cells; ix++) {
            float u = (float)(ox + ix) / total * (w - 1), v = (float)(oz + iz) / total * (h - 1);
            int x0 = (int)u, z0 = (int)v;
            int x1 = x0 + 1 < w ? x0 + 1 : x0, z1 = z0 + 1 < h ? z0 + 1 : z0;
            float fx = u - x0, fz = v - z0;
            float a = p[z0 * w + x0], b = p[z0 * w + x1];
            float c = p[z1 * w + x0], d = p[z1 * w + x1];
            float k = (a * (1 - fx) + b * fx) * (1 - fz) + (c * (1 - fx) + d * fx) * fz;
            set_h(t, ix, iz, min_h + k * (max_h - min_h));
        }
    }
    dirty_rect(t, 0, 0, t->cells, t->cells);
}

static void import_grid(Terrain *t, const float *p, int w, int h, float min_h, float max_h) {
    if (t->sw) ts_import(t, p, w, h, min_h, max_h);
    else terrain_import_part(t, p, w, h, min_h, max_h, 0, 0, t->cells);
}

void Terrain_ImportHeights(Terrain *t, Image img, float min_h, float max_h) {
    if (!img.data || img.width < 2 || img.height < 2) return;
    Image g = ImageCopy(img);
    ImageFormat(&g, PIXELFORMAT_UNCOMPRESSED_GRAYSCALE);
    float *p = malloc((size_t)g.width * g.height * sizeof *p);
    if (p) {
        const unsigned char *px = g.data;
        for (int i = 0; i < g.width * g.height; i++) p[i] = px[i] / 255.0f;
        import_grid(t, p, g.width, g.height, min_h, max_h);
        free(p);
    }
    UnloadImage(g);
}

static bool ext_is(const char *ext, const char *want) {      // case-insensitive, ASCII
    for (; *ext && *want; ext++, want++) if (tolower((unsigned char)*ext) != *want) return false;
    return !*ext && !*want;
}

bool Terrain_ImportHeightFile(Terrain *t, const char *path, float min_h, float max_h) {
    size_t size = 0;
    unsigned char *data = path ? Vfs_ReadFile(path, &size) : NULL;
    if (!data) { Log_Error("Terrain: cannot open the heightmap %s", path ? path : "(null)"); return false; }
    int w = 0, h = 0;
    float *p = NULL;
    const char *dot = strrchr(path, '.');
    bool raw = dot && (ext_is(dot, ".r16") || ext_is(dot, ".raw"));
    if (raw) {                                           // square, 16-bit little-endian: what terrain tools export
        int side = (int)(sqrt((double)(size / 2)) + 0.5);
        if (side < 2 || (size_t)side * side * 2 != size) {
            Log_Error("Terrain: %s is not a square 16-bit raw heightmap (%zu bytes)", path, size);
            Vfs_Free(data);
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
            Vfs_Free(data);
            return false;
        }
        p = malloc((size_t)w * h * sizeof *p);
        for (int i = 0; p && i < w * h; i++) p[i] = px[i] / 65535.0f;
        stbi_image_free(px);
    }
    Vfs_Free(data);
    if (!p) return false;
    import_grid(t, p, w, h, min_h, max_h);
    free(p);
    return true;
}

// ---------- Asking about the ground ----------

bool Terrain_Contains(const Terrain *t, float x, float z) {
    float s = Terrain_Size(t);
    return x >= 0 && z >= 0 && x <= s && z <= s;
}

float Terrain_HeightAt(const Terrain *t, float x, float z) {
    if (t->sw) return ts_height_at(t, x, z);
    float gx = Clamp(x / t->spacing, 0.0f, (float)t->cells);
    float gz = Clamp(z / t->spacing, 0.0f, (float)t->cells);
    int ix = (int)gx, iz = (int)gz;
    if (ix >= t->cells) ix = t->cells - 1;
    if (iz >= t->cells) iz = t->cells - 1;
    float fx = gx - ix, fz = gz - iz;
    float a = H(t, ix, iz), b = H(t, ix + 1, iz), c = H(t, ix, iz + 1), d = H(t, ix + 1, iz + 1);
    // The same two triangles the mesh is made of, so feet sit exactly on what is drawn
    if (fx + fz <= 1.0f) return a + (b - a) * fx + (c - a) * fz;
    return d + (c - d) * (1.0f - fx) + (b - d) * (1.0f - fz);
}

static Vector3 sample_normal(const Terrain *t, int ix, int iz) {
    float dx = H(t, ix - 1, iz) - H(t, ix + 1, iz);
    float dz = H(t, ix, iz - 1) - H(t, ix, iz + 1);
    return Vector3Normalize((Vector3){ dx, 2.0f * t->spacing, dz });
}

Vector3 Terrain_NormalAt(const Terrain *t, float x, float z) {
    float e = t->spacing;
    float dx = Terrain_HeightAt(t, x - e, z) - Terrain_HeightAt(t, x + e, z);
    float dz = Terrain_HeightAt(t, x, z - e) - Terrain_HeightAt(t, x, z + e);
    return Vector3Normalize((Vector3){ dx, 2.0f * e, dz });
}

// ---------- Holes ----------

bool Terrain_GetHole(const Terrain *t, int ix, int iz) {
    if (t->sw) return ts_get_hole(t, ix, iz);
    return t->hole_cells && ix >= 0 && iz >= 0 && ix < t->cells && iz < t->cells && t->hole[iz * t->n + ix];
}

bool Terrain_IsHole(const Terrain *t, float x, float z) {
    if (t->sw) return ts_is_hole(t, x, z);
    if (!t->hole_cells || x < 0 || z < 0) return false;
    return Terrain_GetHole(t, (int)(x / t->spacing), (int)(z / t->spacing));
}

int Terrain_HoleCount(const Terrain *t) { return t->sw ? ts_hole_count(t) : t->hole_cells; }

void Terrain_SetHole(Terrain *t, int ix, int iz, bool hole) {
    if (t->sw) { ts_set_hole(t, ix, iz, hole); return; }
    if (ix < 0 || iz < 0 || ix >= t->cells || iz >= t->cells) return;
    uint8_t *k = &t->hole[iz * t->n + ix];
    if ((*k != 0) == hole) return;
    touch(t, ix, iz);
    *k = hole ? 1 : 0;
    t->hole_cells += hole ? 1 : -1;
    dirty_rect(t, ix, iz, ix + 1, iz + 1);
}

// ---------- Surface under a point ----------

void Terrain_SplatAt(const Terrain *t, float x, float z, float w[TERRAIN_LAYERS]) {
    if (t->sw) { ts_splat_at(t, x, z, w); return; }
    float gx = Clamp(x / t->spacing, 0.0f, (float)t->cells), gz = Clamp(z / t->spacing, 0.0f, (float)t->cells);
    int ix = (int)gx, iz = (int)gz;
    if (ix >= t->cells) ix = t->cells - 1;
    if (iz >= t->cells) iz = t->cells - 1;
    float fx = gx - ix, fz = gz - iz;
    const Color c[4] = { t->splat[iz * t->n + ix], t->splat[iz * t->n + ix + 1],
                         t->splat[(iz + 1) * t->n + ix], t->splat[(iz + 1) * t->n + ix + 1] };
    const float k[4] = { (1 - fx) * (1 - fz), fx * (1 - fz), (1 - fx) * fz, fx * fz };
    for (int l = 0; l < TERRAIN_LAYERS; l++) w[l] = 0;
    for (int i = 0; i < 4; i++) {
        w[0] += k[i] * c[i].r / 255.0f; w[1] += k[i] * c[i].g / 255.0f;
        w[2] += k[i] * c[i].b / 255.0f; w[3] += k[i] * c[i].a / 255.0f;
    }
}

int Terrain_LayerAt(const Terrain *t, float x, float z) {
    if (!Terrain_Contains(t, x, z) || Terrain_IsHole(t, x, z)) return -1;
    float w[TERRAIN_LAYERS];
    Terrain_SplatAt(t, x, z, w);
    int best = 0;
    for (int l = 1; l < TERRAIN_LAYERS; l++) if (w[l] > w[best]) best = l;     // a tie goes to the lower layer
    return best;
}

const char *Terrain_SurfaceAt(const Terrain *t, float x, float z) {
    int l = Terrain_LayerAt(t, x, z);
    return l < 0 ? "" : t->layer_surface[l];
}

const char *Terrain_LayerSurface(const Terrain *t, int layer) { return t->layer_surface[clampi(layer, 0, TERRAIN_LAYERS - 1)]; }
void Terrain_SetLayerSurface(Terrain *t, int layer, const char *name) {
    if (layer >= 0 && layer < TERRAIN_LAYERS) snprintf(t->layer_surface[layer], sizeof t->layer_surface[layer], "%s", name ? name : "");
}

// Above the ground, or over a hole where there is none
static bool over_ground(const Terrain *t, Vector3 p) {
    return p.y - Terrain_HeightAt(t, p.x, p.z) > 0.0f || Terrain_IsHole(t, p.x, p.z);
}

bool Terrain_Raycast(const Terrain *t, Ray ray, float max_dist, Vector3 *hit) {
    float s = Terrain_Size(t);
    BoundingBox box = { { 0, t->min_h - 1.0f, 0 }, { s, t->max_h + 1.0f, s } };
    RayCollision rc = GetRayCollisionBox(ray, box);
    float t0 = 0.0f;
    Vector3 o = ray.position;
    bool inside = o.x >= 0 && o.x <= s && o.z >= 0 && o.z <= s && o.y >= box.min.y && o.y <= box.max.y;
    if (!inside) {
        if (!rc.hit) return false;
        t0 = rc.distance;
    }
    Vector3 dir = Vector3Normalize(ray.direction);
    float step = t->spacing * 0.5f, prev = t0;
    for (float d = t0; d <= max_dist; d += step) {
        Vector3 p = Vector3Add(o, Vector3Scale(dir, d));
        if (d > t0 && !Terrain_Contains(t, p.x, p.z)) break;      // left the grid
        if (over_ground(t, p)) { prev = d; continue; }
        if (d == t0) { if (hit) *hit = p; return true; }         // started underground
        float lo = prev, hi = d;                                 // narrow it down between the last two steps
        for (int i = 0; i < 12; i++) {
            float m = (lo + hi) * 0.5f;
            Vector3 q = Vector3Add(o, Vector3Scale(dir, m));
            if (over_ground(t, q)) lo = m; else hi = m;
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
static void hole_brush(Terrain *t, const TerrainBrush *b) {
    float s = t->spacing;
    int x0 = clampi((int)floorf((b->center.x - b->radius) / s), 0, t->cells - 1);
    int x1 = clampi((int)floorf((b->center.x + b->radius) / s), 0, t->cells - 1);
    int z0 = clampi((int)floorf((b->center.y - b->radius) / s), 0, t->cells - 1);
    int z1 = clampi((int)floorf((b->center.y + b->radius) / s), 0, t->cells - 1);
    for (int iz = z0; iz <= z1; iz++)
        for (int ix = x0; ix <= x1; ix++) {
            float cx = (ix + 0.5f) * s - b->center.x, cz = (iz + 0.5f) * s - b->center.y;
            if (cx * cx + cz * cz <= b->radius * b->radius) Terrain_SetHole(t, ix, iz, b->op == TERRAIN_BRUSH_HOLE);
        }
}

void Terrain_ApplyBrush(Terrain *t, const TerrainBrush *b, float dt) {
    if (t->sw) { ts_brush(t, b, dt); return; }
    if (b->radius <= 0.0f || b->op >= TERRAIN_BRUSH_COUNT) return;
    if (b->op == TERRAIN_BRUSH_HOLE || b->op == TERRAIN_BRUSH_FILL) { hole_brush(t, b); return; }
    int x0 = clampi((int)floorf((b->center.x - b->radius) / t->spacing), 0, t->cells);
    int x1 = clampi((int)ceilf((b->center.x + b->radius) / t->spacing), 0, t->cells);
    int z0 = clampi((int)floorf((b->center.y - b->radius) / t->spacing), 0, t->cells);
    int z1 = clampi((int)ceilf((b->center.y + b->radius) / t->spacing), 0, t->cells);
    if (b->center.x + b->radius < 0 || b->center.y + b->radius < 0) return;
    if (b->center.x - b->radius > Terrain_Size(t) || b->center.y - b->radius > Terrain_Size(t)) return;

    int w = x1 - x0 + 1, d = z1 - z0 + 1;
    float *copy = NULL;
    if (b->op == TERRAIN_BRUSH_SMOOTH) {            // smoothing reads the heights before this frame
        copy = malloc((size_t)(w + 2) * (d + 2) * sizeof *copy);
        if (!copy) return;
        for (int z = -1; z <= d; z++)
            for (int x = -1; x <= w; x++) copy[(z + 1) * (w + 2) + (x + 1)] = H(t, x0 + x, z0 + z);
    }

    for (int iz = z0; iz <= z1; iz++) {
        for (int ix = x0; ix <= x1; ix++) {
            float wx = ix * t->spacing - b->center.x, wz = iz * t->spacing - b->center.y;
            float k = Terrain_BrushWeight(b, sqrtf(wx * wx + wz * wz));
            if (k <= 0.0f) continue;
            float h = t->h[iz * t->n + ix], amt = b->strength * dt * k;
            switch (b->op) {
            case TERRAIN_BRUSH_RAISE:   set_h(t, ix, iz, h + amt); break;
            case TERRAIN_BRUSH_LOWER:   set_h(t, ix, iz, h - amt); break;
            case TERRAIN_BRUSH_SMOOTH: {
                int cx = ix - x0 + 1, cz = iz - z0 + 1;
                float sum = 0;
                for (int oz = -1; oz <= 1; oz++)
                    for (int ox = -1; ox <= 1; ox++) sum += copy[(cz + oz) * (w + 2) + (cx + ox)];
                set_h(t, ix, iz, h + (sum / 9.0f - h) * Clamp(amt, 0.0f, 1.0f));
                break;
            }
            case TERRAIN_BRUSH_FLATTEN:
                set_h(t, ix, iz, h + (b->target_height - h) * Clamp(amt, 0.0f, 1.0f));
                break;
            case TERRAIN_BRUSH_NOISE: {
                float n = Noise_Fbm3((ix * t->spacing + t->origin_x) * 0.08f, 0.5f, (iz * t->spacing + t->origin_z) * 0.08f, 3);
                set_h(t, ix, iz, h + n * amt);
                break;
            }
            case TERRAIN_BRUSH_LEVEL:
                set_h(t, ix, iz, h + (b->target_height - h) * k);   // k: 1 inside, easing out to the edge
                break;
            case TERRAIN_BRUSH_PAINT: {
                int L = clampi(b->layer, 0, TERRAIN_LAYERS - 1);
                Color c = t->splat[iz * t->n + ix];
                float wt[4] = { c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f };
                float add = Clamp(amt * 0.5f, 0.0f, 1.0f);
                float target = Clamp(wt[L] + add, 0.0f, 1.0f), rest = 1.0f - wt[L];
                for (int i = 0; i < 4; i++)
                    wt[i] = (i == L) ? target : (rest > 0.0f ? wt[i] / rest * (1.0f - target) : 0.0f);
                touch(t, ix, iz);
                t->splat[iz * t->n + ix] = normalize_splat(wt);
                break;
            }
            default: break;
            }
        }
    }
    free(copy);
    dirty_rect(t, x0, z0, x1, z1);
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

void Terrain_ApplyRoad(Terrain *t, const Vector3 *pts, int n, const TerrainRoad *road) {
    if (!pts || n < 2 || !road || road->width <= 0.0f) return;
    if (t->sw) { ts_road(t, pts, n, road); return; }
    float half = road->width * 0.5f, shoulder = fmaxf(road->shoulder, 0.0f), reach = half + fmaxf(shoulder, t->spacing);
    float lo_x = pts[0].x, hi_x = pts[0].x, lo_z = pts[0].z, hi_z = pts[0].z;
    for (int i = 1; i < n; i++) {
        lo_x = fminf(lo_x, pts[i].x); hi_x = fmaxf(hi_x, pts[i].x);
        lo_z = fminf(lo_z, pts[i].z); hi_z = fmaxf(hi_z, pts[i].z);
    }
    int x0 = clampi((int)floorf((lo_x - reach) / t->spacing), 0, t->cells), x1 = clampi((int)ceilf((hi_x + reach) / t->spacing), 0, t->cells);
    int z0 = clampi((int)floorf((lo_z - reach) / t->spacing), 0, t->cells), z1 = clampi((int)ceilf((hi_z + reach) / t->spacing), 0, t->cells);
    int L = clampi(road->layer, 0, TERRAIN_LAYERS - 1);
    for (int iz = z0; iz <= z1; iz++)
        for (int ix = x0; ix <= x1; ix++) {
            float y = pts[0].y, d = road_nearest(pts, n, ix * t->spacing, iz * t->spacing, &y);
            if (d > reach) continue;
            if (road->level) {
                float k = d <= half ? 1.0f : (shoulder > 0.0f && d < half + shoulder) ? 1.0f - (d - half) / shoulder : 0.0f;
                k = k * k * (3.0f - 2.0f * k);
                if (k > 0.0f) set_h(t, ix, iz, t->h[iz * t->n + ix] + (y - t->h[iz * t->n + ix]) * k);
            }
            if (road->layer >= 0) {
                float kp = d <= half ? 1.0f : d < half + t->spacing ? 1.0f - (d - half) / t->spacing : 0.0f;
                if (kp <= 0.0f) continue;
                Color c = t->splat[iz * t->n + ix];
                float wt[4] = { c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f };
                float target = fmaxf(wt[L], kp), rest = 1.0f - wt[L];
                for (int i = 0; i < 4; i++) wt[i] = i == L ? target : (rest > 0.0f ? wt[i] / rest * (1.0f - target) : 0.0f);
                touch(t, ix, iz);
                t->splat[iz * t->n + ix] = normalize_splat(wt);
            }
        }
    dirty_rect(t, x0, z0, x1, z1);
}

// ---------- Undo ----------

void Terrain_BeginEdit(Terrain *t) {
    if (t->sw) { ts_begin_edit(t); return; }
    t->editing = false;
    t->blocks = (t->n + UNDO_BLOCK - 1) / UNDO_BLOCK;
    if (!t->slot) t->slot = malloc((size_t)t->blocks * t->blocks * sizeof *t->slot);
    if (!t->slot) return;
    memset(t->slot, 0xff, (size_t)t->blocks * t->blocks * sizeof *t->slot);   // all -1
    t->saved_count = 0;
    t->editing = true;
}

static bool block_same(const UndoBlock *b) {
    for (int z = 0; z < b->d; z++) {
        int i = z * UNDO_BLOCK;
        if (memcmp(b->before_h + i, b->after_h + i, b->w * sizeof(float)) ||
            memcmp(b->before_s + i, b->after_s + i, b->w * sizeof(Color)) ||
            memcmp(b->before_k + i, b->after_k + i, b->w)) return false;
    }
    return true;
}

TerrainUndo *Terrain_EndEdit(Terrain *t) {
    if (t->sw) return ts_end_edit(t);
    if (!t->editing) return NULL;
    t->editing = false;
    int kept = 0;                                   // blocks that really changed move to the front
    for (int i = 0; i < t->saved_count; i++) {
        UndoBlock *b = &t->saved[i];
        block_read(t, b, b->after_h, b->after_s, b->after_k);
        if (block_same(b)) continue;
        if (kept != i) t->saved[kept] = *b;
        kept++;
    }
    t->saved_count = 0;
    TerrainUndo *u = NULL;
    if (kept) {
        u = malloc(sizeof *u);
        UndoBlock *blk = malloc((size_t)kept * sizeof *blk);
        if (!u || !blk) { free(u); free(blk); return NULL; }
        memcpy(blk, t->saved, (size_t)kept * sizeof *blk);
        memset(u, 0, sizeof *u);
        u->block = blk; u->count = kept;
    }
    if (t->saved_cap > 256) { free(t->saved); t->saved = NULL; t->saved_cap = 0; }   // a big edit's buffer
    return u;
}

static void put_back(Terrain *t, const TerrainUndo *u, bool after) {
    for (int i = 0; i < u->count; i++) {
        const UndoBlock *b = &u->block[i];
        if (b->x0 + b->w > t->n || b->z0 + b->d > t->n) continue;     // from another terrain
        const float *h = after ? b->after_h : b->before_h;
        const Color *s = after ? b->after_s : b->before_s;
        const uint8_t *k = after ? b->after_k : b->before_k;
        for (int z = 0; z < b->d; z++) {
            size_t dst = (size_t)(b->z0 + z) * t->n + b->x0;
            for (int x = 0; x < b->w; x++) t->hole_cells += (k[z * UNDO_BLOCK + x] != 0) - (t->hole[dst + x] != 0);
            memcpy(t->hole + dst, k + z * UNDO_BLOCK, b->w);
            for (int x = 0; x < b->w; x++) {
                float v = h[z * UNDO_BLOCK + x];
                if (v < t->min_h) t->min_h = v;
                if (v > t->max_h) t->max_h = v;
            }
            memcpy(t->h + dst, h + z * UNDO_BLOCK, b->w * sizeof(float));
            memcpy(t->splat + dst, s + z * UNDO_BLOCK, b->w * sizeof(Color));
        }
        dirty_rect(t, b->x0, b->z0, b->x0 + b->w - 1, b->z0 + b->d - 1);
    }
}

void Terrain_Undo(Terrain *t, const TerrainUndo *u) {
    if (!u) return;
    if (t->sw) ts_undo(t, u, false); else put_back(t, u, false);
}
void Terrain_Redo(Terrain *t, const TerrainUndo *u) {
    if (!u) return;
    if (t->sw) ts_undo(t, u, true); else put_back(t, u, true);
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

void Terrain_SetLayer(Terrain *t, int layer, Texture2D tex, Color tint, float tiling) {
    if (layer < 0 || layer >= TERRAIN_LAYERS) return;
    t->layer_tex[layer] = tex;
    t->layer_tint[layer] = tint;
    t->layer_tiling[layer] = tiling > 0.0f ? tiling : 0.25f;
}

Color Terrain_LayerTint(const Terrain *t, int layer)   { return t->layer_tint[clampi(layer, 0, TERRAIN_LAYERS - 1)]; }
float Terrain_LayerTiling(const Terrain *t, int layer) { return t->layer_tiling[clampi(layer, 0, TERRAIN_LAYERS - 1)]; }
void Terrain_SetLayerTiling(Terrain *t, int layer, float tiling) {
    if (layer >= 0 && layer < TERRAIN_LAYERS) t->layer_tiling[layer] = tiling > 0.0f ? tiling : 0.25f;
}
const char *Terrain_LayerTexture(const Terrain *t, int layer) { return t->layer_path[clampi(layer, 0, TERRAIN_LAYERS - 1)]; }
void Terrain_SetLayerTexture(Terrain *t, int layer, const char *path) {
    if (layer < 0 || layer >= TERRAIN_LAYERS) return;
    snprintf(t->layer_path[layer], sizeof t->layer_path[layer], "%s", path ? path : "");
    if (!t->layer_path[layer][0]) t->layer_tex[layer] = (Texture2D){ 0 };
}
void  Terrain_SetLayerTint(Terrain *t, int layer, Color tint) {
    if (layer >= 0 && layer < TERRAIN_LAYERS) t->layer_tint[layer] = tint;
}

// ---------- Meshes ----------

static int imin(int a, int b) { return a < b ? a : b; }

static bool quad_has_hole(const Terrain *t, int ix, int iz, int step) {
    if (!t->hole_cells) return false;
    for (int z = 0; z < step; z++)
        for (int x = 0; x < step; x++)
            if (Terrain_GetHole(t, ix + x, iz + z)) return true;
    return false;
}

// Geomorphing: how far a vertex of a level with this step moves (in height) to lie on the surface of the
// next coarser level, step * 2, which is triangulated the same way as build_mesh does (a, b, c / c, b, d
// over each cell). (ix, iz): the vertex's sample; (bx, bz): the tile's first sample. 0 for the coarsest level.
float terrain_morph_dy(const Terrain *t, int bx, int bz, int ix, int iz, int step) {
    int s2 = step * 2;
    if (step >= (1 << (LODS - 1))) return 0.0f;
    int x = ix - bx, z = iz - bz;
    if (x < 0 || z < 0 || x > TERRAIN_TILE || z > TERRAIN_TILE) return 0.0f;      // (a skirt vertex is on the grid's edge too)
    if (x % s2 == 0 && z % s2 == 0) return 0.0f;                                  // on the coarse grid already
    int x0 = x - x % s2, z0 = z - z % s2;
    float u = (float)(x - x0) / (float)s2, vv = (float)(z - z0) / (float)s2;
    #define H_(dx_, dz_) t->h[(bz + z0 + (dz_)) * t->n + bx + x0 + (dx_)]
    float a = H_(0, 0), b = H_(0, s2), c = H_(s2, 0), d = H_(s2, s2);
    #undef H_
    float coarse = u + vv <= 1.0f ? a + u * (c - a) + vv * (b - a)
                                  : d + (1.0f - u) * (b - d) + (1.0f - vv) * (c - d);
    return coarse - t->h[iz * t->n + ix];
}

// One tile at one level of detail: a grid every 'step' samples, plus a skirt around it
static Mesh build_mesh(const Terrain *t, int tx, int tz, int step) {
    int q = TERRAIN_TILE / step, side = q + 1;
    int grid = side * side, skirt = 4 * side;
    Mesh m = { 0 };
    m.vertexCount   = grid + skirt;
    m.triangleCount = q * q * 2 + 4 * q * 2;
    m.vertices  = MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.normals   = MemAlloc(m.vertexCount * 3 * sizeof(float));
    m.texcoords = MemAlloc(m.vertexCount * 2 * sizeof(float));
    m.colors    = MemAlloc(m.vertexCount * 4);
    m.texcoords2 = MemAlloc(m.vertexCount * 2 * sizeof(float));     // x: height change to the coarser level's surface (geomorphing)
    m.indices   = MemAlloc(m.triangleCount * 3 * sizeof(unsigned short));

    int bx = tx * TERRAIN_TILE, bz = tz * TERRAIN_TILE;
    // How far the skirt hangs: it covers the cracks where a neighbour tile has another level
    // of detail. Nothing covers it from outside the terrain, so it shrinks to nothing toward
    // the terrain's outer edges (else the terrain shows walls hanging under its border). A
    // region of a world has neighbours: its skirt stays (the far mesh and the next region meet there).
    float drop = t->spacing * step * 2.0f + 1.0f;
    #define SKIRT(ix_, iz_) (t->owner ? drop : fminf(drop, 0.25f * t->spacing * (float)imin(imin((ix_), t->n - 1 - (ix_)), imin((iz_), t->n - 1 - (iz_)))))
    int v = 0;
    #define PUT(ix_, iz_, dy_) do { \
        int ix = (ix_), iz = (iz_); \
        float wx = ix * t->spacing + t->origin_x, wz = iz * t->spacing + t->origin_z; \
        Vector3 nn = sample_normal(t, ix, iz); \
        Color sc = t->splat[iz * t->n + ix]; \
        m.vertices[v * 3 + 0] = wx; m.vertices[v * 3 + 1] = t->h[iz * t->n + ix] - (dy_); m.vertices[v * 3 + 2] = wz; \
        m.normals[v * 3 + 0] = nn.x; m.normals[v * 3 + 1] = nn.y; m.normals[v * 3 + 2] = nn.z; \
        m.texcoords[v * 2 + 0] = wx; m.texcoords[v * 2 + 1] = wz; \
        m.texcoords2[v * 2 + 0] = terrain_morph_dy(t, bx, bz, ix, iz, step); m.texcoords2[v * 2 + 1] = 0.0f; \
        m.colors[v * 4 + 0] = sc.r; m.colors[v * 4 + 1] = sc.g; m.colors[v * 4 + 2] = sc.b; m.colors[v * 4 + 3] = sc.a; \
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
    #define QUAD_HOLE(qx_, qz_) quad_has_hole(t, bx + (qx_) * step, bz + (qz_) * step, step)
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
        MemFree(m.vertices); MemFree(m.normals); MemFree(m.texcoords); MemFree(m.colors); MemFree(m.texcoords2); MemFree(m.indices);
        m.vertices = NULL; m.normals = NULL; m.texcoords = NULL; m.colors = NULL; m.texcoords2 = NULL; m.indices = NULL;
    }
    return m;
}

// The heights changed: forget the meshes and measure the tile again
static void tile_refresh(Terrain *t, int tx, int tz) {
    Tile *tl = &t->tile[tz * t->tiles + tx];
    tile_unload(tl);
    float lo = 1e30f, hi = -1e30f;
    for (int z = 0; z <= TERRAIN_TILE; z++)
        for (int x = 0; x <= TERRAIN_TILE; x++) {
            float h = t->h[(tz * TERRAIN_TILE + z) * t->n + tx * TERRAIN_TILE + x];
            if (h < lo) lo = h;
            if (h > hi) hi = h;
        }
    tl->min_y = lo; tl->max_y = hi;
    tl->built = true;
}

// ---------- Drawing ----------

static void draw_tiles(Terrain *t, Vector3 eye, RenderShader with);

void Terrain_Draw(Terrain *t, Vector3 eye) {
    shader_init();
    draw_tiles(t, eye, shader);
}

void Terrain_DrawWith(Terrain *t, Vector3 eye, RenderShader s) { draw_tiles(t, eye, s); }

void terrain_ensure_shader(void) { shader_init(); }
RenderShader terrain_shader(void) { return shader; }
void terrain_reset_drawn(void) { tiles_drawn = 0; }

void terrain_pass_begin(TerrainPass *p, const Terrain *t, Vector3 eye, RenderShader with) {
    p->own = with.id == shader.id;
    float tint[TERRAIN_LAYERS * 4], tiling[TERRAIN_LAYERS];
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        tint[i * 4 + 0] = t->layer_tint[i].r / 255.0f; tint[i * 4 + 1] = t->layer_tint[i].g / 255.0f;
        tint[i * 4 + 2] = t->layer_tint[i].b / 255.0f; tint[i * 4 + 3] = 1.0f;
        tiling[i] = t->layer_tiling[i];
    }
    if (p->own) {
        Render_SetUniform(shader, loc_tint, tint, (int)sizeof tint);
        Render_SetUniform(shader, loc_tiling, tiling, (int)sizeof tiling);
        Lighting_Apply(shader, &locs, eye);
    }
    memset(&p->d, 0, sizeof p->d);
    p->d.shader = with;
    p->d.model = MatrixIdentity();
    for (int i = 0; i < TERRAIN_LAYERS && p->own; i++)
        if (tex_index[i] >= 0 && tex_index[i] < RENDER_MAX_IMAGES) p->d.images[tex_index[i]].id = t->layer_tex[i].id;   // 0: white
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
    for (int a = 0; a < RENDER_ATTR_COUNT; a++) p->d.attrs[a].id = m->vboId[a];   // raylib's locations are RenderAttr's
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

int terrain_pass_region(TerrainPass *p, Terrain *t, Vector3 eye, int *budget) {
    float tile_m = TERRAIN_TILE * t->spacing;
    int missing = 0;
    float size = t->cells * t->spacing, drop = t->spacing * 16.0f + 1.0f;          // the longest skirt
    if (!terrain_pass_sees(p, (Vector3){ t->origin_x, t->min_h - drop, t->origin_z }, (Vector3){ t->origin_x + size, t->max_h, t->origin_z + size })) return 0;
    for (int tz = 0; tz < t->tiles; tz++) {
        for (int tx = 0; tx < t->tiles; tx++) {
            Tile *tl = &t->tile[tz * t->tiles + tx];
            bool forced = false;
            if (!tl->built) {
                forced = tl->have != 0;                 // it was showing: edited, so draw it again at once
                tile_refresh(t, tx, tz);
            }
            Vector3 c = { t->origin_x + (tx + 0.5f) * tile_m, (tl->min_y + tl->max_y) * 0.5f, t->origin_z + (tz + 0.5f) * tile_m };
            if (!forced && !terrain_pass_sees(p, (Vector3){ c.x - tile_m * 0.5f, tl->min_y - drop, c.z - tile_m * 0.5f }, (Vector3){ c.x + tile_m * 0.5f, tl->max_y, c.z + tile_m * 0.5f })) continue;
            float dist = Vector3Distance(eye, c) / tile_m;
            int lod = pick_lod(dist, tl->lod);
            tl->lod = (int8_t)(lod + 1);
            int use = lod;
            if (!(tl->have & (1u << lod))) {
                if (forced || *budget < 0 || *budget > 0) {
                    tl->mesh[lod] = build_mesh(t, tx, tz, 1 << lod);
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
            if (use == lod && t->evict_lods)                // the big meshes go; the coarse ones are small, and likely next
                for (int l = 0; l < 2; l++) if (l != lod && (tl->have & (1u << l))) tile_free_lod(tl, l);
            const Mesh *m = &tl->mesh[use];
            if (!m->vboId) continue;
            terrain_pass_mesh(p, m, morph_amount(use, dist));
            tiles_drawn++;
        }
    }
    return missing;
}

static void draw_tiles(Terrain *t, Vector3 eye, RenderShader with) {
    if (t->sw) { ts_draw(t, eye, with); return; }
    TerrainPass p;
    terrain_pass_begin(&p, t, eye, with);
    tiles_drawn = 0;
    int budget = -1;
    terrain_pass_region(&p, t, eye, &budget);
    terrain_pass_end(&p);
}

// ---------- Saving ----------

bool Terrain_Write(const Terrain *t, SaveFile *sf) {
    if (t->sw) return false;                      // a world is files, not a section
    size_t count = (size_t)t->n * t->n;
    ByteWriter *w = SaveFile_BeginSection(sf, "TRRN", (int)(16 + count * 4));
    if (!w) return false;
    Bytes_PutU32(w, FILE_VERSION);
    Bytes_PutI32(w, t->cells);
    Bytes_PutF32(w, t->spacing);
    for (size_t i = 0; i < count; i++) Bytes_PutF32(w, t->h[i]);
    if (!SaveFile_EndSection(sf)) return false;

    w = SaveFile_BeginSection(sf, "TSPL", (int)(8 + count * 4));
    if (!w) return false;
    Bytes_PutU32(w, FILE_VERSION);
    Bytes_PutBytes(w, t->splat, (int)(count * 4));
    if (!SaveFile_EndSection(sf)) return false;

    w = SaveFile_BeginSection(sf, "TLAY", 8 + TERRAIN_LAYERS * 8);
    if (!w) return false;
    Bytes_PutU32(w, FILE_VERSION);
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        Bytes_PutBytes(w, &t->layer_tint[i], 4);
        Bytes_PutF32(w, t->layer_tiling[i]);
    }
    if (!SaveFile_EndSection(sf)) return false;
    if (!t->hole_cells) return true;
    w = SaveFile_BeginSection(sf, "THOL", (int)(8 + count));
    if (!w) return false;
    Bytes_PutU32(w, FILE_VERSION);
    Bytes_PutBytes(w, t->hole, (int)count);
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
    Terrain *t = Terrain_Create(cells, spacing);
    if (!t) return NULL;
    size_t count = (size_t)t->n * t->n;
    t->min_h = 1e30f; t->max_h = -1e30f;
    for (size_t i = 0; i < count; i++) {
        float h = Bytes_F32(&r);
        if (!isfinite(h)) h = 0.0f;
        t->h[i] = h;
        if (h < t->min_h) t->min_h = h;
        if (h > t->max_h) t->max_h = h;
    }
    if (!Bytes_Done(&r)) { Log_Error("Terrain: height section is the wrong size"); Terrain_Free(t); return NULL; }

    if (SaveFile_Find(sf, "TSPL", &r) && Bytes_U32(&r) == FILE_VERSION) {
        Bytes_Get(&r, t->splat, (int)(count * 4));
        if (!r.ok) for (size_t i = 0; i < count; i++) t->splat[i] = (Color){ 255, 0, 0, 0 };
    }
    if (SaveFile_Find(sf, "THOL", &r) && Bytes_U32(&r) == FILE_VERSION) {
        Bytes_Get(&r, t->hole, (int)count);
        if (r.ok) {
            for (int z = 0; z < t->n; z++)
                for (int x = 0; x < t->n; x++) {
                    uint8_t *k = &t->hole[z * t->n + x];
                    *k = (*k && x < t->cells && z < t->cells) ? 1 : 0;
                    t->hole_cells += *k;
                }
        } else memset(t->hole, 0, count);
    }
    if (SaveFile_Find(sf, "TLAY", &r) && Bytes_U32(&r) == FILE_VERSION) {
        for (int i = 0; i < TERRAIN_LAYERS; i++) {
            Color c; float k;
            Bytes_Get(&r, &c, 4);
            k = Bytes_F32(&r);
            if (!r.ok) break;
            t->layer_tint[i] = c;
            t->layer_tiling[i] = (isfinite(k) && k > 0.0f) ? k : 0.25f;
        }
    }
    return t;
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
    long long size = Vfs_FileSize(path);
    if (size < 0) { Log_Error("Terrain: missing data file %s", path); return false; }
    if ((unsigned long long)size != expect) {
        Log_Error("Terrain: %s is %lld bytes, expected %zu", path, size, expect);
        return false;
    }
    size_t n = 0;
    unsigned char *data = Vfs_ReadFile(path, &n);
    bool ok = data && n == expect;
    if (ok) memcpy(out, data, expect);
    else Log_Error("Terrain: cannot read %s", path);
    Vfs_Free(data);
    return ok;
}

static cJSON *color_json(Color c) {
    const int v[4] = { c.r, c.g, c.b, c.a };
    return cJSON_CreateIntArray(v, 4);
}

// The "layers" array of a terrain's JSON
cJSON *terrain_layers_json(const Terrain *t) {
    cJSON *layers = cJSON_CreateArray();
    for (int i = 0; layers && i < TERRAIN_LAYERS; i++) {
        cJSON *l = cJSON_CreateObject();
        if (!l) break;
        cJSON_AddItemToObject(l, "tint", color_json(t->layer_tint[i]));
        cJSON_AddNumberToObject(l, "tiling", t->layer_tiling[i]);
        if (t->layer_path[i][0]) cJSON_AddStringToObject(l, "texture", t->layer_path[i]);
        if (strcmp(t->layer_surface[i], default_surface[i]) != 0) cJSON_AddStringToObject(l, "surface", t->layer_surface[i]);
        cJSON_AddItemToArray(layers, l);
    }
    return layers;
}

void terrain_copy_layers(Terrain *dst, const Terrain *src) {
    memcpy(dst->layer_tex, src->layer_tex, sizeof dst->layer_tex);
    memcpy(dst->layer_path, src->layer_path, sizeof dst->layer_path);
    memcpy(dst->layer_tint, src->layer_tint, sizeof dst->layer_tint);
    memcpy(dst->layer_tiling, src->layer_tiling, sizeof dst->layer_tiling);
    memcpy(dst->layer_surface, src->layer_surface, sizeof dst->layer_surface);
}

void terrain_path_dir(const char *path, char *out, size_t cap) { path_dir(path, out, cap); }
void terrain_path_stem(const char *path, char *out, size_t cap) { path_stem(path, out, cap); }
bool terrain_write_file(const char *path, const void *data, size_t len) { return write_file_replace(path, data, len); }

static bool terrain_save_json(const Terrain *t, const char *path) {
    char dir[PATH_MAX_LEN], stem[256], hname[300], sname[300], hpath[PATH_MAX_LEN + 300], spath[PATH_MAX_LEN + 300];
    if (strlen(path) >= PATH_MAX_LEN) { Log_Error("Terrain: path too long: %s", path); return false; }
    path_dir(path, dir, sizeof dir);
    path_stem(path, stem, sizeof stem);
    snprintf(hname, sizeof hname, "%s.heights.raw", stem);
    snprintf(sname, sizeof sname, "%s.splat.raw", stem);
    snprintf(hpath, sizeof hpath, "%s%s", dir, hname);
    snprintf(spath, sizeof spath, "%s%s", dir, sname);

    // Sidecars first: the JSON only points at them once they are complete.
    size_t count = (size_t)t->n * t->n;
    uint8_t *buf = malloc(count * 4);
    if (!buf) return false;
    for (size_t i = 0; i < count; i++) {
        uint32_t u; memcpy(&u, &t->h[i], 4);
        buf[i * 4 + 0] = (uint8_t)(u);
        buf[i * 4 + 1] = (uint8_t)(u >> 8);
        buf[i * 4 + 2] = (uint8_t)(u >> 16);
        buf[i * 4 + 3] = (uint8_t)(u >> 24);
    }
    bool ok = write_file_replace(hpath, buf, count * 4);
    free(buf);
    if (!ok) return false;
    if (!write_file_replace(spath, t->splat, count * sizeof *t->splat)) return false;

    cJSON *doc = cJSON_CreateObject();
    if (!doc) return false;
    cJSON_AddNumberToObject(doc, "format", TERRAIN_FORMAT);
    cJSON_AddNumberToObject(doc, "cells", t->cells);
    cJSON_AddNumberToObject(doc, "spacing", t->spacing);
    cJSON_AddItemToObject(doc, "layers", terrain_layers_json(t));
    cJSON_AddStringToObject(doc, "heights", hname);
    cJSON_AddStringToObject(doc, "heights_type", "f32le");
    cJSON_AddStringToObject(doc, "splat", sname);
    cJSON_AddStringToObject(doc, "splat_type", "rgba8");
    if (t->hole_cells) {
        char kname[300], kpath[PATH_MAX_LEN + 300];
        snprintf(kname, sizeof kname, "%s.holes.raw", stem);
        snprintf(kpath, sizeof kpath, "%s%s", dir, kname);
        if (!write_file_replace(kpath, t->hole, count)) { cJSON_Delete(doc); return false; }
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

static bool json_layers(Terrain *t, const cJSON *layers, const char *path) {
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
        t->layer_tint[i] = (Color){ c[0], c[1], c[2], c[3] };
        t->layer_tiling[i] = (float)tiling->valuedouble;
        const cJSON *tex = cJSON_GetObjectItemCaseSensitive(l, "texture");   // optional
        if (tex && (!cJSON_IsString(tex) || strlen(tex->valuestring) >= TERRAIN_PATH_MAX)) {
            Log_Error("Terrain: %s: layer %d \"texture\" must be a path shorter than %d", path, i, TERRAIN_PATH_MAX);
            return false;
        }
        if (tex) snprintf(t->layer_path[i], sizeof t->layer_path[i], "%s", tex->valuestring);
        const cJSON *surf = cJSON_GetObjectItemCaseSensitive(l, "surface");   // optional
        if (surf && (!cJSON_IsString(surf) || strlen(surf->valuestring) >= TERRAIN_SURFACE_MAX)) {
            Log_Error("Terrain: %s: layer %d \"surface\" must be a name shorter than %d", path, i, TERRAIN_SURFACE_MAX);
            return false;
        }
        if (surf) snprintf(t->layer_surface[i], sizeof t->layer_surface[i], "%s", surf->valuestring);
        i++;
    }
    return true;
}

bool terrain_json_layers(Terrain *t, const cJSON *layers, const char *path) { return json_layers(t, layers, path); }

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
    Terrain *t = NULL;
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

    t = Terrain_Create(cells, (float)sp->valuedouble);
    if (!t) { Log_Error("Terrain: out of memory loading %s", path); goto fail; }
    if (!json_layers(t, cJSON_GetObjectItemCaseSensitive(doc, "layers"), path)) goto fail;

    char dir[PATH_MAX_LEN], side[PATH_MAX_LEN + 300];
    path_dir(path, dir, sizeof dir);
    size_t count = (size_t)t->n * t->n;

    snprintf(side, sizeof side, "%s%s", dir, hname);
    buf = malloc(count * 4);
    if (!buf || !read_file_exact(side, buf, count * 4)) goto fail;
    t->min_h = 1e30f; t->max_h = -1e30f;
    for (size_t i = 0; i < count; i++) {
        uint32_t u = (uint32_t)buf[i * 4] | (uint32_t)buf[i * 4 + 1] << 8 |
                     (uint32_t)buf[i * 4 + 2] << 16 | (uint32_t)buf[i * 4 + 3] << 24;
        float h; memcpy(&h, &u, 4);
        if (!isfinite(h)) {
            Log_Error("Terrain: %s holds a bad height at sample %zu", side, i);
            goto fail;
        }
        t->h[i] = h;
        if (h < t->min_h) t->min_h = h;
        if (h > t->max_h) t->max_h = h;
    }

    snprintf(side, sizeof side, "%s%s", dir, sname);
    if (!read_file_exact(side, t->splat, count * sizeof *t->splat)) goto fail;

    if (cJSON_GetObjectItemCaseSensitive(doc, "holes")) {           // optional: only terrains with holes
        const char *kname = json_sidecar(doc, "holes", "holes_type", "u8", path);
        if (!kname) goto fail;
        snprintf(side, sizeof side, "%s%s", dir, kname);
        if (!read_file_exact(side, t->hole, count)) goto fail;
        for (int z = 0; z < t->cells; z++)
            for (int x = 0; x < t->cells; x++) {
                uint8_t *k = &t->hole[z * t->n + x];
                *k = *k ? 1 : 0;
                t->hole_cells += *k;
            }
        for (int i = 0; i < t->n; i++) t->hole[i * t->n + t->cells] = t->hole[t->cells * t->n + i] = 0;   // the far edge has no cells
    }

    free(buf);
    cJSON_Delete(doc);
    return t;
fail:
    free(buf);
    Terrain_Free(t);
    cJSON_Delete(doc);
    return NULL;
}

bool Terrain_Save(const Terrain *t, const char *path) {
    bool ok = t && path && (t->sw ? ts_save(t, path) : terrain_save_json(t, path));
    if (ok && !t->sw) ((Terrain *)t)->dirty = false;
    if (!ok) Log_Error("Terrain: could not save %s", path ? path : "(null)");
    return ok;
}

// The old binary format: a SaveFile with the TRRN/TSPL/TLAY sections.
static Terrain *terrain_load_binary(const char *path) {
    SaveFile *sf = SaveFile_Load(path);
    if (!sf) { Log_Error("Terrain: %s is neither a terrain JSON file nor a save file", path); return NULL; }
    Terrain *t = Terrain_Read(sf);
    SaveFile_Free(sf);
    return t;
}

Terrain *Terrain_Load(const char *path) {
    if (!path) return NULL;
    size_t size = 0;
    unsigned char *data = Vfs_ReadFile(path, &size);
    if (!data) { Log_Error("Terrain: cannot open %s", path); return NULL; }
    // The binary JSON form (an exported game), JSON text when the first non-space character
    // (after an optional UTF-8 mark) is '{', else the old SaveFile form.
    size_t i = 0;
    if (size >= 3 && memcmp(data, "\xEF\xBB\xBF", 3) == 0) i = 3;
    while (i < size && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r' || data[i] == '\n')) i++;
    bool binary = BJson_Is(data, size), text = i < size && data[i] == '{';
    if (!binary && !text) { Vfs_Free(data); return terrain_load_binary(path); }
    if (text && size > JSON_MAX_BYTES) {
        Log_Error("Terrain: %s is too big for a terrain description", path);
        Vfs_Free(data);
        return NULL;
    }
    cJSON *doc = BJson_Parse(data, size);
    Vfs_Free(data);
    if (!doc) { Log_Error("Terrain: %s is not valid JSON", path); return NULL; }
    return terrain_load_json(doc, path);
}
