// Grass (grass.h). The ground around the camera is cut into cells of 8 metres. A cell's tufts follow from its place and the seed, so
// they are the same each time it comes near. A few cells are grown again each frame: painting or digging the ground shows at once.
#include "engine/log.h"
#include "graphics/grass.h"
#include "graphics/occlusion.h"
#include "engine/quality.h"
#include "engine/scene.h"
#include "graphics/lighting_internal.h"
#include "graphics/wind.h"
#include <math.h>
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const FieldInfo fields[] = {
    REFLECT_FIELD(CGrass, layer, FIELD_I32, .min = -1, .max = TERRAIN_LAYERS - 1, .tooltip = "The terrain layer it grows on (0 is the first), where that is painted; -1: everywhere"),
    REFLECT_FIELD(CGrass, density, FIELD_F32, .min = 0, .max = 30, .step = 0.5f, .tooltip = "Tufts (or copies of the model) to a square metre"),
    REFLECT_FIELD(CGrass, distance, FIELD_F32, .min = 5, .max = 250, .step = 5, .tooltip = "Metres it is drawn to; it thins out on the way"),
    REFLECT_FIELD(CGrass, height, FIELD_VEC2, .min = 0, .max = 10, .step = 0.05f, .tooltip = "The shortest and the tallest, in metres (of a model: its size)"),
    REFLECT_FIELD(CGrass, blade_width, FIELD_F32, .min = 0.002f, .max = 0.2f, .step = 0.002f, .tooltip = "Metres, at the foot of a blade"),
    REFLECT_FIELD(CGrass, color_a, FIELD_COLOR, .tooltip = "Each tuft has a colour between Color a and Color b, in patches"),
    REFLECT_FIELD(CGrass, color_b, FIELD_COLOR),
    REFLECT_FIELD(CGrass, wind, FIELD_F32, .min = 0, .max = 2, .step = 0.05f, .drawer = "slider", .tooltip = "How far it leans in the scene's Wind (a model: its material's Wind)"),
    REFLECT_FIELD(CGrass, max_slope, FIELD_F32, .min = 0, .max = 90, .step = 1, .tooltip = "Degrees: nothing grows on steeper ground"),
    REFLECT_FIELD(CGrass, area, FIELD_VEC2, .min = 0, .max = 10000, .step = 1, .tooltip = "Width and depth in metres around the entity; 0, 0: the whole terrain"),
    REFLECT_FIELD(CGrass, model, FIELD_ASSET, .tooltip = "A small model instead of blades: flowers, ferns, stones. In its own colours"),
    REFLECT_FIELD(CGrass, material, FIELD_ASSET, .visible_if = "model", .tooltip = "A .mat for all of the model; empty: its own"),
    REFLECT_FIELD(CGrass, seed, FIELD_I32, .tooltip = "Another number: other places"),
};
static const CGrass defaults = { .layer = -1, .density = 6, .distance = 60, .height = { 0.25f, 0.55f }, .blade_width = 0.02f, .color_a = { 92, 116, 44, 255 }, .color_b = { 140, 146, 66, 255 },
                                 .wind = 0.6f, .max_slope = 40, .seed = 1 };
const TypeInfo CGrassType = REFLECT_NAMED_TYPE(CGrass, "Grass", fields, &defaults, .tooltip = "Grass, or small plants, that grow where the ground is painted, around the camera");

#define BATCH     256
#define MAX_TUFTS 2048               // in a cell

// ---------- Shaders ----------
// A blade's corner: vertexPosition: where the blade stands (x, z) and how high the corner is (0..1 of the tuft).
// vertexNormal: across the blade (x, z; 0 at the tip) and how far up the blade it is (y).  vertexTexCoord: which way it leans

#if defined(RLC_HLSL)
static const char *GRASS_VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; float4 tuftAt[256]; float4 tuftHow[256]; float4 grassSize; float4 grassEye; float4 instTint[2]; " WIND_UNIFORMS " };\n" WIND_VS
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float3 vertexNormal : NORMAL; float4 vertexTangent : TANGENT; uint iid : SV_InstanceID; };\n"
    "struct vs_out { float3 world : TEXCOORD0; float3 normal : TEXCOORD1; float4 tint : TEXCOORD2; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; float3 vertexPosition = i.vertexPosition, vertexNormal = i.vertexNormal; float2 vertexTexCoord = i.vertexTexCoord;\n"
    "    float4 at = tuftAt[i.iid], how = tuftHow[i.iid]; float used = step(1e30, abs(i.vertexTangent.w));\n"
#else
static const char *GRASS_VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal; in vec4 vertexTangent; uniform mat4 mvp; uniform vec4 tuftAt[256]; uniform vec4 tuftHow[256]; uniform vec4 grassSize; uniform vec4 grassEye; uniform vec4 instTint[2]; " WIND_UNIFORMS "\n" WIND_VS
    "out vec3 world; out vec3 normal; out vec4 tint;\n#define lerp mix\n"
    "void main() { vec4 at = tuftAt[gl_InstanceID], how = tuftHow[gl_InstanceID]; float used = step(1e30, abs(vertexTangent.w));\n"
#endif
// tuft: its place and height; the slope there, its turn's cosine and sine.  grassSize: a blade's width, the distance it is drawn to
    "    " V3 " root = at.xyz; float H = at.w, t = vertexNormal.y, far = clamp(distance(root, grassEye.xyz) / grassSize.y, 0.0, 1.0);\n"
    "    " V2 " foot = " V2 "(vertexPosition.x * how.z + vertexPosition.z * how.w, vertexPosition.z * how.z - vertexPosition.x * how.w);\n"
    "    " V2 " side = " V2 "(vertexNormal.x * how.z + vertexNormal.z * how.w, vertexNormal.z * how.z - vertexNormal.x * how.w);\n"
    "    " V2 " lean = " V2 "(vertexTexCoord.x * how.z + vertexTexCoord.y * how.w, vertexTexCoord.y * how.z - vertexTexCoord.x * how.w);\n"
    "    " V3 " ground = normalize(" V3 "(how.x, 1.0, how.y));\n"
    "    " V2 " flat_ = foot + lean * t * t * H; " V2 " wide = side * grassSize.x * (1.0 + 2.5 * far);\n"
    "    " V3 " p = root + " V3 "(flat_.x + wide.x, vertexPosition.y * H - foot.x * how.x - foot.y * how.y - 0.02, flat_.y + wide.y);\n"
    "    p = eb_wind(p, root, H) + " V3 "(used, 0.0, 0.0);\n"
    "    " V3 " n = normalize(ground + " V3 "(lean.x, 0.0, lean.y) * 0.9 + " V3 "(side.x, 0.0, side.y) * 0.35);\n"
    "    " V3 " colour = lerp(instTint[0], instTint[1], eb_vary(root)).rgb * (0.55 + 0.6 * t);\n";
#if defined(RLC_HLSL)
static const char *GRASS_VS_END =
    "    o.world = p; o.normal = n; o.tint = float4(colour, 0.35 + 0.65 * t); o.pos = mul(mvp, float4(p, 1.0)); return o; }\n";
static const char *GRASS_HEAD =
    "struct ps_in { float3 world : TEXCOORD0; float3 normal : TEXCOORD1; float4 tint : TEXCOORD2; };\n";
static const char *GRASS_MAIN =
    "float4 main(ps_in i) : SV_Target0 { float3 n = normalize(i.normal); return float4(eb_fog(eb_lit_full(i.tint.rgb, 0.0, 0.75, n, i.world, i.tint.a, float3(0.0, 0.05, 0.6 * i.tint.a), n), i.world), 1.0); }\n";
#else
static const char *GRASS_VS_END =
    "    world = p; normal = n; tint = vec4(colour, 0.35 + 0.65 * t); gl_Position = mvp * vec4(p, 1.0); }\n";
static const char *GRASS_HEAD =
    "#version 330\nin vec3 world; in vec3 normal; in vec4 tint; out vec4 finalColor;\n";
static const char *GRASS_MAIN =
    "void main() { vec3 n = normalize(normal); finalColor = vec4(eb_fog(eb_lit_full(tint.rgb, 0.0, 0.75, n, world, tint.a, vec3(0.0, 0.05, 0.6 * tint.a), n), world), 1.0); }\n";
#endif

const char *grass_vs_source(void) {
    static char text[8192];
    snprintf(text, sizeof text, "%s%s", GRASS_VS, GRASS_VS_END);
    return text;
}
char *grass_fs_source(void) {
    size_t n = strlen(GRASS_HEAD) + strlen(LIGHTING_FS) + strlen(GRASS_MAIN) + 1;
    char *fs = malloc(n);
    if (fs) snprintf(fs, n, "%s%s%s", GRASS_HEAD, LIGHTING_FS, GRASS_MAIN);
    return fs;
}

static RenderShader shader;
static LightingLocs lit;
static WindLocs     wind_locs;
static struct { int at, how, size, eye, tint; } loc;
typedef struct { RenderBuffer pos, uv, normal; int count; } Clump;
static Clump clumps[2];              // near and far away
static bool  tried;

static float rnd(unsigned *s) { *s = *s * 1664525u + 1013904223u; return (float)(*s >> 8) / 16777216.0f; }

static void make_clump(Clump *c, int blades, int parts, float wide) {
    enum { MOST = 16 * (2 * 3 + 1) * 3 };
    float pos[MOST * 3], uv[MOST * 2], nrm[MOST * 3];
    unsigned s = 77;
    int n = 0;
    for (int b = 0; b < blades; b++) {
        float a = ((float)b + rnd(&s) * 0.8f) / (float)blades * 2 * PI, r = 0.05f + 0.2f * sqrtf(rnd(&s)), turn = a + (rnd(&s) - 0.5f) * 2.4f;
        float high = 0.55f + 0.45f * rnd(&s), bend = 0.15f + 0.4f * rnd(&s);
        float x = cosf(a) * r, z = sinf(a) * r, lx = cosf(turn) * bend, lz = sinf(turn) * bend, sx = -sinf(turn), sz = cosf(turn);
        for (int p = 0; p < parts; p++)
            for (int k = 0; k < (p == parts - 1 ? 3 : 6); k++) {
                static const int up[6] = { 0, 0, 1, 1, 0, 1 };
                static const float across[6] = { -0.5f, 0.5f, -0.5f, -0.5f, 0.5f, 0.5f };
                float t = (float)(p + up[k]) / (float)parts, w = (p == parts - 1 && k == 2) ? 0 : across[k] * wide * (1 - 0.75f * t * t);
                pos[n * 3] = x; pos[n * 3 + 1] = high * t * (1 - 0.18f * bend * t); pos[n * 3 + 2] = z;
                uv[n * 2] = lx; uv[n * 2 + 1] = lz;
                nrm[n * 3] = sx * w; nrm[n * 3 + 1] = t; nrm[n * 3 + 2] = sz * w;
                n++;
            }
    }
    c->pos = Render_MakeBuffer(pos, n * 12, false);
    c->uv = Render_MakeBuffer(uv, n * 8, false);
    c->normal = Render_MakeBuffer(nrm, n * 12, false);
    c->count = n;
}

static bool ready(void) {
    if (!tried) {
        tried = true;
        char *fs = grass_fs_source();
        if (fs) shader = Render_LoadShader(grass_vs_source(), fs);
        free(fs);
        Lighting_Locate(shader, &lit);
        Wind_Locate(shader, &wind_locs);
        loc.at = Render_ShaderLocation(shader, "tuftAt");
        loc.how = Render_ShaderLocation(shader, "tuftHow");
        loc.size = Render_ShaderLocation(shader, "grassSize");
        loc.eye = Render_ShaderLocation(shader, "grassEye");
        loc.tint = Render_ShaderLocation(shader, "instTint");
        make_clump(&clumps[0], 16, 3, 1);
        make_clump(&clumps[1], 10, 1, 1.5f);
    }
    return shader.id != 0;
}

// ---------- Where it grows ----------

// How much of the layer there is at a place, 0..1
static float painted(const Terrain *t, int layer, float x, float z) {
    float s = Terrain_Spacing(t), fx = x / s, fz = z / s;
    int ix = (int)floorf(fx), iz = (int)floorf(fz);
    fx -= (float)ix;
    fz -= (float)iz;
    float sum = 0;
    for (int k = 0; k < 4; k++) {
        sum += (float)Terrain_GetWeight(t, ix + (k & 1), iz + (k >> 1), layer) / 255.0f * ((k & 1) ? fx : 1 - fx) * ((k >> 1) ? fz : 1 - fz);
    }
    return sum;
}

int Grass_Grow(const CGrass *g, const Terrain *t, Vector3 middle, int cx, int cz, GrassTuft *out, int max) {
    unsigned s = (unsigned)cx * 73856093u ^ (unsigned)cz * 19349663u ^ (unsigned)g->seed * 83492791u;
    s ^= s >> 13;
    rnd(&s);
    float ox = rnd(&s), oz = rnd(&s), steep = cosf(Clamp(g->max_slope, 0, 90) * DEG2RAD);
    float asked = g->density * GRASS_CELL * GRASS_CELL;
    int want = asked < (float)max ? (int)asked : max, n = 0;
    static bool said;                                      // said once: this much grass in one cell is cut to the limit
    if (asked > (float)max && !said) { said = true; Log_Warning("Grass: more than %d tufts wanted in one cell; the rest are left out (lower the density)", max); }
    bool whole = g->area.x <= 0 && g->area.y <= 0;
    for (int k = 0; k < want; k++) {
        // An even spread without rows, of which any first part is even too: far away only the first ones are drawn
        float u = ox + (float)(k + 1) * 0.7548777f, v = oz + (float)(k + 1) * 0.5698403f, own = rnd(&s), edge = rnd(&s);
        u += (rnd(&s) - 0.5f) * 0.03f;
        v += (rnd(&s) - 0.5f) * 0.03f;
        float x = ((float)cx + u - floorf(u)) * GRASS_CELL, z = ((float)cz + v - floorf(v)) * GRASS_CELL;
        if (!whole && (fabsf(x - middle.x) > g->area.x * 0.5f || fabsf(z - middle.z) > g->area.y * 0.5f)) continue;
        GrassTuft tuft = { x, middle.y, z, own, 0, 0 };
        if (t) {
            if (!Terrain_Contains(t, x, z) || Terrain_IsHole(t, x, z)) continue;
            if (g->layer >= 0 && g->layer < TERRAIN_LAYERS) {
                float w = painted(t, g->layer, x, z);
                if (w < 0.25f + 0.5f * edge) continue;
                tuft.size *= w;                                      // shorter where it ends
            }
            Vector3 up = Terrain_NormalAt(t, x, z);
            if (up.y < steep) continue;
            tuft.y = Terrain_HeightAt(t, x, z);
            tuft.slope_x = up.x / fmaxf(up.y, 0.1f);
            tuft.slope_z = up.z / fmaxf(up.y, 0.1f);
        }
        out[n++] = tuft;
    }
    return n;
}

typedef struct { int x, z, n; bool grown; float low, high; GrassTuft *tufts; } Cell;
typedef struct {
    World *world; Entity e;
    const Terrain *ground;
    CGrass how;
    Vector3 middle, eye;
    int side, next;                  // cells to a side of the table; a cell's slot is its place modulo that
    unsigned used;
    Cell *cells;
} Field;
#define MAX_FIELDS 24
static Field    field_list[MAX_FIELDS];
static unsigned frame;
static int      drawn_last;

static void field_free(Field *f) {
    for (int i = 0; f->cells && i < f->side * f->side; i++) free(f->cells[i].tufts);
    free(f->cells);
    memset(f, 0, sizeof *f);
}
void Grass_Clear(void) { for (int i = 0; i < MAX_FIELDS; i++) field_free(&field_list[i]); }
int  Grass_Tufts(void) { return drawn_last; }

// What is grown for this component around this eye. Two views of one scene each have their own
static Field *field_of(World *w, Entity e, const CGrass *g, const Terrain *t, Vector3 middle, Vector3 eye) {
    Field *best = NULL, *oldest = &field_list[0];
    float reach = Clamp(g->distance, 5, 250);
    for (int i = 0; i < MAX_FIELDS; i++) {
        Field *f = &field_list[i];
        if (f->cells && f->world == w && f->e == e && fabsf(f->eye.x - eye.x) + fabsf(f->eye.z - eye.z) < reach) { best = f; break; }
        if (f->used < oldest->used) oldest = f;
    }
    int side = (int)ceilf(reach / GRASS_CELL) * 2 + 2;
    if (best && (best->side != side || best->ground != t || memcmp(&best->how, g, sizeof *g) != 0 || !Vector3Equals(best->middle, middle))) { field_free(best); oldest = best; best = NULL; }
    if (!best) {
        best = oldest;
        field_free(best);
        best->cells = calloc((size_t)(side * side), sizeof *best->cells);
        if (!best->cells) return NULL;
        best->world = w; best->e = e; best->ground = t; best->how = *g; best->middle = middle; best->side = side;
    }
    best->eye = eye;
    best->used = ++frame;
    return best;
}

static void grow_cell(Field *f, Cell *c, int x, int z) {
    static GrassTuft room[MAX_TUFTS];
    c->x = x; c->z = z; c->n = 0;
    c->grown = false;
    if (f->ground && !Terrain_IsLoadedAt(f->ground, ((float)x + 0.5f) * GRASS_CELL, ((float)z + 0.5f) * GRASS_CELL)) return;      // later
    int n = Grass_Grow(&f->how, f->ground, f->middle, x, z, room, MAX_TUFTS);
    GrassTuft *kept = n ? realloc(c->tufts, sizeof *kept * (size_t)n) : NULL;
    if (n && !kept) return;
    if (kept) {
        memcpy(kept, room, sizeof *kept * (size_t)n);
        c->tufts = kept;
        c->low = c->high = kept[0].y;
        for (int i = 1; i < n; i++) { c->low = fminf(c->low, kept[i].y); c->high = fmaxf(c->high, kept[i].y); }
    }
    c->n = n;
    c->grown = true;
}

// ---------- Drawing ----------

typedef struct { float at[BATCH][4], how[BATCH][4]; int n; } Batch;

static int flush(Batch *b, const Clump *clump) {
    if (!b->n) return 0;
    RenderDraw d = { .shader = shader, .model = MatrixIdentity(), .count = clump->count, .instances = b->n };
    d.attrs[RENDER_ATTR_POSITION] = clump->pos;
    d.attrs[RENDER_ATTR_TEXCOORD] = clump->uv;
    d.attrs[RENDER_ATTR_NORMAL] = clump->normal;
    Render_SetUniform(shader, loc.at, b->at, b->n * 16);
    Render_SetUniform(shader, loc.how, b->how, b->n * 16);
    Render_Draw(&d);
    b->n = 0;
    return 1;
}

int Grass_Draw(const World *w, ModelCache *c, const Terrain *ground, const Frustum *view, Vector3 eye) {
    ComponentId id = World_FindComponent(w, CGrassType.name);
    drawn_last = 0;
    if (id == COMPONENT_NONE || eye.x != eye.x) return 0;
    int calls = 0;
    const float share = Quality_Now()->grass;
    for (Query q = World_Query((World *)w, &id, 1); Query_Next(&q);) {
        const CGrass *g = q.data[0];
        if (g->density <= 0 || share <= 0) continue;
        if (!g->model[0] && !ready()) return calls;
        Vector3 middle = { 0 };
        if (!ground || g->area.x > 0 || g->area.y > 0) middle = Scene_WorldPosition(w, q.entity);
        if (!ground && g->area.x <= 0 && g->area.y <= 0) continue;                // no ground, and no area either
        Field *f = field_of((World *)w, q.entity, g, ground, middle, eye);
        if (!f) continue;
        for (int k = 0; k < 6; k++) {                                             // the ground may have changed
            f->next = (f->next + 1) % (f->side * f->side);
            Cell *cell = &f->cells[f->next];
            if (cell->grown) grow_cell(f, cell, cell->x, cell->z);
        }
        float reach = Clamp(g->distance, 5, 250), tall = fmaxf(g->height.x, g->height.y), shy = fminf(g->height.x, g->height.y);
        BoundingBox mb = g->model[0] ? ModelCache_Bounds(c, g->model) : (BoundingBox){ { -0.6f, 0, -0.6f }, { 0.6f, 1, 0.6f } };
        float round = g->model[0] ? fmaxf(Vector3Length(mb.min), Vector3Length(mb.max)) * tall : 0.6f + tall;
        static Batch batches[2];
        Matrix places[BATCH];
        int place_n = 0;
        RenderState saved = Render_GetState();
        if (!g->model[0]) {
            Lighting_Apply(shader, &lit, eye);
            float size[4] = { g->blade_width, reach }, from[4] = { eye.x, eye.y, eye.z }, lean[4] = { g->wind, g->wind * 0.15f, 1, 0 };
            const float tints[8] = { g->color_a.r / 255.0f, g->color_a.g / 255.0f, g->color_a.b / 255.0f, 1, g->color_b.r / 255.0f, g->color_b.g / 255.0f, g->color_b.b / 255.0f, 1 };
            Render_SetUniform(shader, loc.size, size, 16);
            Render_SetUniform(shader, loc.eye, from, 16);
            Render_SetUniform(shader, loc.tint, tints, 32);
            Wind_Apply(shader, &wind_locs, lean);
            RenderState st = saved;
            st.cull = RENDER_CULL_NONE;
            Render_SetState(st);
        }
        int x0 = (int)floorf((eye.x - reach) / GRASS_CELL), x1 = (int)floorf((eye.x + reach) / GRASS_CELL), z0 = (int)floorf((eye.z - reach) / GRASS_CELL), z1 = (int)floorf((eye.z + reach) / GRASS_CELL);
        for (int z = z0; z <= z1; z++)
            for (int x = x0; x <= x1; x++) {
                float bx = (float)x * GRASS_CELL, bz = (float)z * GRASS_CELL;
                float dx = fmaxf(fmaxf(bx - eye.x, eye.x - bx - GRASS_CELL), 0), dz = fmaxf(fmaxf(bz - eye.z, eye.z - bz - GRASS_CELL), 0);
                if (dx * dx + dz * dz > reach * reach) continue;
                Cell *cell = &f->cells[((z % f->side + f->side) % f->side) * f->side + (x % f->side + f->side) % f->side];
                if (!cell->grown || cell->x != x || cell->z != z) grow_cell(f, cell, x, z);
                if (!cell->n) continue;
                BoundingBox box = { { bx - round, cell->low - round, bz - round }, { bx + GRASS_CELL + round, cell->high + round, bz + GRASS_CELL + round } };
                if ((view && !Frustum_SeesBox(view, box)) || Occlusion_Hides(box)) continue;
                for (int i = 0; i < cell->n; i++) {
                    const GrassTuft *t = &cell->tufts[i];
                    float ex = t->x - eye.x, ey = t->y - eye.y, ez = t->z - eye.z, far = sqrtf(ex * ex + ey * ey + ez * ez) / reach;
                    // Fewer and fewer: all of them up to a quarter of the way, a third of them at the end. One that goes shrinks first
                    float keep = share * (far < 0.25f ? 1 : 1 - (far - 0.25f) / 0.75f * 0.67f), grown = Clamp((keep - (float)i / (float)cell->n) * 12 / share, 0, 1) * Clamp((1 - far) * 8, 0, 1);
                    if (far >= 1 || grown < 0.02f) continue;
                    float size = (shy + (tall - shy) * t->size) * grown, turn = (float)((unsigned)i * 2654435761u >> 8) / 16777216.0f * 2 * PI;
                    drawn_last++;
                    if (g->model[0]) {
                        places[place_n++] = MatrixMultiply(MatrixMultiply(MatrixScale(size, size, size), MatrixRotateY(turn)), MatrixTranslate(t->x, t->y, t->z));
                        if (place_n == BATCH) { Scene_DrawCopies(c, g->model, g->material, places, place_n); place_n = 0; }
                        continue;
                    }
                    int l = far > 0.35f;
                    Batch *b = &batches[l];
                    float *at = b->at[b->n], *how = b->how[b->n];
                    at[0] = t->x; at[1] = t->y; at[2] = t->z; at[3] = size;
                    how[0] = t->slope_x; how[1] = t->slope_z; how[2] = cosf(turn); how[3] = sinf(turn);
                    if (++b->n == BATCH) calls += flush(b, &clumps[l]);
                }
            }
        for (int l = 0; l < 2; l++) calls += flush(&batches[l], &clumps[l]);
        if (place_n) Scene_DrawCopies(c, g->model, g->material, places, place_n);
        Render_SetState(saved);
    }
    return calls;
}
