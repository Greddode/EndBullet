#include "graphics/cards.h"
#include "assets/texture_cook.h"
#include "engine/log.h"
#include "graphics/lighting_internal.h"
#include "graphics/wind.h"
#include <math.h>
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIDES  16
#define TILTS  3                                     // level, 30 and 60 degrees from above
#define VIEW_DEFAULT 160                                   // pixels of one view (Scatter's; Cards_OfSized picks others)
#define COPIES 256                                   // in one draw

struct Card {
    char  model[128], material[128];
    int   stamp;
    bool  failed;
    int   view;                                      // pixels of one view
    RenderImage color, normal;
    float half_w, half_h[TILTS], middle;             // metres at scale 1; middle: of its height
};
#define MAX_CARDS 4096                               // (a town has hundreds of models; each card is made only when first wanted)
static Card *cards[MAX_CARDS];                        // each a block of its own: a Card's address stays
static int   card_n;
static long  card_bytes;                              // pictures made so far (two per card, with their smaller sizes)
#define CARD_BYTES_MAX (256L << 20)                   // past this no new card is made: a town's hundreds of models must not fill the card's memory
static short slot_of[MAX_CARDS * 2];                  // hash of model + material -> card number + 1 (0: empty)

// ---------- Shaders ----------

#if defined(RLC_HLSL)
static const char *BAKE_VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; float4x4 bakeNode; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float3 vertexNormal : NORMAL; float4 vertexColor : COLOR0; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float3 normal : TEXCOORD1; float4 color : COLOR0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.uv = i.vertexTexCoord; o.color = i.vertexColor; o.normal = mul(bakeNode, float4(i.vertexNormal, 0.0)).xyz; o.pos = mul(mvp, float4(i.vertexPosition, 1.0)); return o; }\n";
static const char *BAKE_FS =
    "cbuffer fs_params : register(b0) { float4 colDiffuse; float4 bakeHow; float4 bakeTo; };\n"      // tiling, cut, 1: normals.  the way to the camera
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "struct ps_in { float2 uv : TEXCOORD0; float3 normal : TEXCOORD1; float4 color : COLOR0; float4 pos : SV_Position; };\n"
    "float4 main(ps_in i) : SV_Target0 { float4 c = texture0.Sample(texture0_smp, i.uv * bakeHow.xy) * colDiffuse * i.color; clip(c.a - bakeHow.z);\n"
    "    float3 n = normalize(i.normal + float3(0.0, 1e-5, 0.0)); if (dot(n, bakeTo.xyz) < 0.0) n = -n; return bakeHow.w > 0.5 ? float4(n * 0.5 + 0.5, 1.0 - 0.5 * i.pos.z) : float4(c.rgb, 1.0); }\n";
static const char *CARD_VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; float4 cardAt[256]; float4 cardHow[256]; float4 cardSize; float4 cardHigh; float4 cardEye; float4 instTint[2]; " WIND_UNIFORMS " };\n" WIND_VS
    "struct vs_in { float3 vertexPosition : POSITION; float4 vertexTangent : TANGENT; uint iid : SV_InstanceID; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float3 world : TEXCOORD1; float3 tint : TEXCOORD2; float2 turn : TEXCOORD3; float3 deep : TEXCOORD4; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; float4 at = cardAt[i.iid]; float yaw = cardHow[i.iid].x; float2 corner = i.vertexPosition.xy; float used = step(1e30, abs(i.vertexTangent.w));\n"
#else
static const char *BAKE_VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal; in vec4 vertexColor; uniform mat4 mvp; uniform mat4 bakeNode; out vec2 uv; out vec3 normal; out vec4 color;\n"
    "void main() { uv = vertexTexCoord; color = vertexColor; normal = (bakeNode * vec4(vertexNormal, 0.0)).xyz; gl_Position = mvp * vec4(vertexPosition, 1.0); }\n";
static const char *BAKE_FS =
    "#version 330\n"
    "in vec2 uv; in vec3 normal; in vec4 color; uniform sampler2D texture0; uniform vec4 colDiffuse; uniform vec4 bakeHow; uniform vec4 bakeTo; out vec4 finalColor;\n"
    "void main() { vec4 c = texture(texture0, uv * bakeHow.xy) * colDiffuse * color; if (c.a < bakeHow.z) discard;\n"
    "    vec3 n = normalize(normal + vec3(0.0, 1e-5, 0.0)); if (dot(n, bakeTo.xyz) < 0.0) n = -n; finalColor = bakeHow.w > 0.5 ? vec4(n * 0.5 + 0.5, 1.0 - 0.5 * gl_FragCoord.z) : vec4(c.rgb, 1.0); }\n";
static const char *CARD_VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec4 vertexTangent; uniform mat4 mvp; uniform vec4 cardAt[256]; uniform vec4 cardHow[256]; uniform vec4 cardSize; uniform vec4 cardHigh; uniform vec4 cardEye; uniform vec4 instTint[2]; " WIND_UNIFORMS "\n" WIND_VS
    "out vec2 uv; out vec3 world; out vec3 tint; out vec2 turn; out vec3 deep;\n"
    "#define atan2 atan\n#define lerp mix\n"
    "void main() { vec4 at = cardAt[gl_InstanceID]; float yaw = cardHow[gl_InstanceID].x; vec2 corner = vertexPosition.xy; float used = step(1e30, abs(vertexTangent.w));\n"
#endif
// cardSize: half its width, the middle of its height.  cardHigh: half its height in each tilt's view
    "    " V3 " mid = at.xyz + " V3 "(0.0, cardSize.y * at.w, 0.0), to = cardEye.xyz - mid; float around = atan2(to.x, to.z), up = to.y / max(length(to), 0.001);\n"
    "    float row = up < 0.2588 ? 0.0 : up < 0.7071 ? 1.0 : 2.0, tilt = row * 0.5235988, high = row < 0.5 ? cardHigh.x : row < 1.5 ? cardHigh.y : cardHigh.z;\n"
    "    float side = floor((around - yaw) / 6.2831853 * 16.0 + 0.5), off = around - side / 16.0 * 6.2831853; side -= 16.0 * floor(side / 16.0);\n"
    "    " V3 " right = " V3 "(cos(around), 0.0, -sin(around)), rise = " V3 "(-sin(around) * sin(tilt), cos(tilt), -cos(around) * sin(tilt));\n"
    "    " V3 " p = mid + (right * corner.x * cardSize.x + rise * corner.y * high) * at.w + " V3 "(used, 0.0, 0.0);\n";
#if defined(RLC_HLSL)
static const char *CARD_VS_END =
    "    o.deep = float3(sin(around) * cos(tilt), sin(tilt), cos(around) * cos(tilt)) * (cardSize.x + high) * at.w; o.world = p; o.uv = float2((side + corner.x * 0.5 + 0.5) / 16.0, (row + 0.5 - corner.y * 0.5) / 3.0); o.turn = float2(cos(off), sin(off)); o.tint = lerp(instTint[0], instTint[1], eb_vary(at.xyz)).rgb;\n"
    "    o.pos = mul(mvp, float4(p, 1.0)); return o; }\n";
static const char *CARD_HEAD =
    "cbuffer fs_params : register(b0) { float4 cardLight; };\n"
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "Texture2D texture1 : register(t1); SamplerState texture1_smp : register(s1);\n"
    "struct ps_in { float2 uv : TEXCOORD0; float3 world : TEXCOORD1; float3 tint : TEXCOORD2; float2 turn : TEXCOORD3; float3 deep : TEXCOORD4; };\n"
    "#define rsqrt_ rsqrt\n";
static const char *CARD_MAIN =
    "float4 main(ps_in i) : SV_Target0 { float2 uv = i.uv, turn = i.turn; float3 world = i.world, tint = i.tint; float4 c = texture0.Sample(texture0_smp, uv); clip(c.a - 0.5); float4 s = texture1.Sample(texture1_smp, uv); float3 n = s.xyz * 2.0 - 1.0; world += i.deep * (s.w * 4.0 - 2.96);\n"
    "    n = normalize(float3(n.x * turn.x + n.z * turn.y, n.y, n.z * turn.x - n.x * turn.y)); return float4(eb_fog(eb_lit_full(c.rgb * tint, 0.0, cardLight.x, n, world, 1.0, float3(0.0, 0.05, cardLight.y), n), world), 1.0); }\n";
#else
static const char *CARD_VS_END =
    "    deep = vec3(sin(around) * cos(tilt), sin(tilt), cos(around) * cos(tilt)) * (cardSize.x + high) * at.w; world = p; uv = vec2((side + corner.x * 0.5 + 0.5) / 16.0, (row + 0.5 - corner.y * 0.5) / 3.0); turn = vec2(cos(off), sin(off)); tint = lerp(instTint[0], instTint[1], eb_vary(at.xyz)).rgb;\n"
    "    gl_Position = mvp * vec4(p, 1.0); }\n";
static const char *CARD_HEAD =
    "#version 330\n"
    "in vec2 uv; in vec3 world; in vec3 tint; in vec2 turn; in vec3 deep; uniform sampler2D texture0; uniform sampler2D texture1; uniform vec4 cardLight; out vec4 finalColor;\n";
static const char *CARD_MAIN =
    "void main() { vec4 c = texture(texture0, uv); if (c.a < 0.5) discard; vec4 s = texture(texture1, uv); vec3 n = s.xyz * 2.0 - 1.0; vec3 at = world + deep * (s.w * 4.0 - 2.96);\n"
    "    n = normalize(vec3(n.x * turn.x + n.z * turn.y, n.y, n.z * turn.x - n.x * turn.y)); finalColor = vec4(eb_fog(eb_lit_full(c.rgb * tint, 0.0, cardLight.x, n, at, 1.0, vec3(0.0, 0.05, cardLight.y), n), at), 1.0); }\n";
#endif

const char *cards_bake_vs_source(void) { return BAKE_VS; }
const char *cards_bake_fs_source(void) { return BAKE_FS; }
const char *cards_vs_source(void) {
    static char text[8192];
    snprintf(text, sizeof text, "%s%s", CARD_VS, CARD_VS_END);
    return text;
}
char *cards_fs_source(void) {
    size_t n = strlen(CARD_HEAD) + strlen(LIGHTING_FS) + strlen(CARD_MAIN) + 1;
    char *fs = malloc(n);
    if (fs) snprintf(fs, n, "%s%s%s", CARD_HEAD, LIGHTING_FS, CARD_MAIN);
    return fs;
}

static RenderShader bake_shader, card_shader;
static bool         tried;
static LightingLocs card_lit;
static struct { int node, how, to; } bake_loc;
static struct { int at, how, size, high, eye, tint, light; } loc;
static RenderBuffer corners;

static bool ready(void) {
    if (!tried) {
        tried = true;
        char *fs = cards_fs_source();
        bake_shader = Render_LoadShader(BAKE_VS, BAKE_FS);
        if (fs) card_shader = Render_LoadShader(cards_vs_source(), fs);
        free(fs);
        bake_loc.node = Render_ShaderLocation(bake_shader, "bakeNode");
        bake_loc.how = Render_ShaderLocation(bake_shader, "bakeHow");
        bake_loc.to = Render_ShaderLocation(bake_shader, "bakeTo");
        Lighting_Locate(card_shader, &card_lit);
        loc.at = Render_ShaderLocation(card_shader, "cardAt");
        loc.how = Render_ShaderLocation(card_shader, "cardHow");
        loc.size = Render_ShaderLocation(card_shader, "cardSize");
        loc.high = Render_ShaderLocation(card_shader, "cardHigh");
        loc.eye = Render_ShaderLocation(card_shader, "cardEye");
        loc.tint = Render_ShaderLocation(card_shader, "instTint");
        loc.light = Render_ShaderLocation(card_shader, "cardLight");
        static const float quad[18] = { -1, -1, 0, 1, -1, 0, 1, 1, 0, -1, -1, 0, 1, 1, 0, -1, 1, 0 };
        corners = Render_MakeBuffer(quad, sizeof quad, false);
    }
    return bake_shader.id && card_shader.id && corners.id;
}

// ---------- Making the pictures ----------

// Clear pixels take the colour of what is next to them, so that no dark rim shows when the picture is scaled down
static void spread(unsigned char *px, unsigned char clear, int VIEW) {
    const int ATLAS_W = SIDES * VIEW, ATLAS_H = TILTS * VIEW;
    unsigned char *was = malloc((size_t)ATLAS_W * ATLAS_H * 4);
    if (!was) return;
    for (int cell = 0; cell < SIDES * TILTS; cell++) {
        int x0 = cell % SIDES * VIEW, y0 = cell / SIDES * VIEW;
        long sum[3] = { 0 }, n = 0;
        for (int y = 0; y < VIEW; y++)
            for (int x = 0; x < VIEW; x++) {
                const unsigned char *p = px + ((size_t)(y0 + y) * ATLAS_W + (size_t)(x0 + x)) * 4;
                if (p[3] > 127) { n++; for (int c = 0; c < 3; c++) sum[c] += p[c]; }
            }
        for (int y = 0; n && y < VIEW; y++)
            for (int x = 0; x < VIEW; x++) {
                unsigned char *p = px + ((size_t)(y0 + y) * ATLAS_W + (size_t)(x0 + x)) * 4;
                if (p[3] <= 127) { p[3] = 0; for (int c = 0; c < 3; c++) p[c] = (unsigned char)(sum[c] / n); }
            }
    }
    // Alpha 1 marks what was filled: it counts as clear, and spreads further in the next round
    for (int round = 0; round < 4; round++) {
        memcpy(was, px, (size_t)ATLAS_W * ATLAS_H * 4);
        for (int y = 1; y < ATLAS_H - 1; y++)
            for (int x = 1; x < ATLAS_W - 1; x++) {
                unsigned char *p = px + ((size_t)y * ATLAS_W + (size_t)x) * 4;
                if (p[3]) continue;
                int sum[3] = { 0 }, n = 0;
                static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
                for (int k = 0; k < 4; k++) {
                    const unsigned char *q = was + ((size_t)(y + dy[k]) * ATLAS_W + (size_t)(x + dx[k])) * 4;
                    if (q[3]) { n++; for (int c = 0; c < 3; c++) sum[c] += q[c]; }
                }
                if (n) { p[3] = 1; for (int c = 0; c < 3; c++) p[c] = (unsigned char)(sum[c] / n); }
            }
    }
    for (size_t i = 0; i < (size_t)ATLAS_W * ATLAS_H; i++) if (px[i * 4 + 3] < 128) px[i * 4 + 3] = clear;
    free(was);
}

static Matrix fit(int side, int tilt, const Card *c) {
    // The view's place in the whole picture: x and y are in -1..1 of the target, y up
    float w = 1.0f / (c->half_w * SIDES), h = 1.0f / (c->half_h[tilt] * TILTS), deep = c->half_w + c->half_h[tilt];
    float x = ((float)side * 2 + 1) / SIDES - 1, y = 1 - ((float)tilt * 2 + 1) / TILTS;
    Matrix m = MatrixIdentity();
    m.m0 = w; m.m5 = h; m.m12 = x; m.m13 = y;
    m.m10 = -1.0f / deep; m.m14 = 0;
    return m;
}

static bool bake(Card *c, const CardPart *parts, int count, Matrix node) {
    const int VIEW = c->view, ATLAS_W = SIDES * VIEW, ATLAS_H = TILTS * VIEW;
    RenderImage target = Render_MakeTarget(ATLAS_W, ATLAS_H, RENDER_FORMAT_RGBA8), was = Render_Target();
    if (!target.id) return false;
    Matrix view = Render_View(), proj = Render_Projection();
    RenderState saved = Render_GetState(), st = saved;
    st.depth_test = st.depth_write = true;
    st.scissor = st.wire = false;
    bool ok = true;
    for (int kind = 0; kind < 2 && ok; kind++) {
        Render_SetTarget(target);
        Render_Clear((Color){ 0, 0, 0, 0 });
        for (int cell = 0; cell < SIDES * TILTS; cell++) {
            float around = (float)(cell % SIDES) / SIDES * 2 * PI, tilt = (float)(cell / SIDES) * 30 * DEG2RAD;
            Vector3 to = { sinf(around) * cosf(tilt), sinf(tilt), cosf(around) * cosf(tilt) }, right = { cosf(around), 0, -sinf(around) }, up = Vector3CrossProduct(to, right);
            Matrix v = { right.x, right.y, right.z, 0, up.x, up.y, up.z, 0, to.x, to.y, to.z, 0, 0, 0, 0, 1 };
            Render_SetView(MatrixMultiply(MatrixTranslate(0, -c->middle, 0), v));
            Render_SetProjection(fit(cell % SIDES, cell / SIDES, c));
            for (int i = 0; i < count; i++) {
                const CardPart *part = &parts[i];
                if (!part->mesh->vboId || !part->mesh->vaoId || part->cut < 0) continue;
                RenderDraw d = { .shader = bake_shader, .model = node, .diffuse = part->color };
                for (int a = 0; a < RENDER_MESH_ATTRS; a++) d.attrs[a].id = part->mesh->vboId[a];
                if (part->mesh->indices) d.indices.id = part->mesh->vboId[6];
                d.count = d.indices.id ? part->mesh->triangleCount * 3 : part->mesh->vertexCount;
                d.images[0].id = part->albedo;
                float how[4] = { part->tiling[0], part->tiling[1], part->cut, (float)kind }, way[4] = { to.x, to.y, to.z, 0 };
                Render_SetUniform(bake_shader, bake_loc.node, MatrixToFloatV(node).v, 64);
                Render_SetUniform(bake_shader, bake_loc.how, how, 16);
                Render_SetUniform(bake_shader, bake_loc.to, way, 16);
                st.cull = part->two_sided ? RENDER_CULL_NONE : RENDER_CULL_BACK;
                Render_SetState(st);
                Render_Draw(&d);
            }
        }
        unsigned char *px = Render_ReadImage(target);
        ok = px != NULL;
        if (!ok) break;
        for (int y = 0; y < ATLAS_H / 2; y++) {        // (a target's rows come bottom first)
            unsigned char row[SIDES * 160 * 4], *a = px + (size_t)y * ATLAS_W * 4, *b = px + (size_t)(ATLAS_H - 1 - y) * ATLAS_W * 4;
            memcpy(row, a, (size_t)ATLAS_W * 4); memcpy(a, b, (size_t)ATLAS_W * 4); memcpy(b, row, (size_t)ATLAS_W * 4);
        }
        spread(px, kind ? 191 : 0, VIEW);            // a normal's alpha is how near it is, 128 to 255
        Picture p = { 0 };
        TextureCook_Init();
        ok = TextureCook_FromPixels(px, ATLAS_W, ATLAS_H, kind ? TEX_DATA : TEX_COLOR, (TextureSettings){ 0, true }, NULL, &p);
        RenderImage *img = kind ? &c->normal : &c->color;
        Render_FreeImage(*img);
        *img = ok ? Render_MakePicture(p.width, p.height, p.levels > 5 ? 5 : p.levels, p.format, p.data, p.size) : (RenderImage){ 0 };      // smaller ones would mix the views
        free(p.data);
        ok = ok && img->id;
        if (ok) {
            RenderSampling s = Render_GetSampling(*img);
            s.wrap_u = s.wrap_v = RENDER_WRAP_CLAMP;
            s.anisotropy = 1;
            Render_SetSampling(*img, s);
        }
    }
    Render_SetTarget(was);
    Render_SetView(view);
    Render_SetProjection(proj);
    Render_SetState(saved);
    Render_FreeImage(target);
    return ok;
}

static unsigned slot_hash(const char *model, const char *material) {
    unsigned h = 2166136261u;
    for (const char *p = model; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
    h = (h ^ 0xffu) * 16777619u;
    for (const char *p = material; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
    return h;
}
static Card *find(const char *model, const char *material) {
    for (unsigned i = slot_hash(model, material) % (MAX_CARDS * 2);; i = (i + 1) % (MAX_CARDS * 2)) {
        if (!slot_of[i]) return NULL;
        Card *c = cards[slot_of[i] - 1];
        if (strcmp(c->model, model) == 0 && strcmp(c->material, material) == 0) return c;
    }
}
bool Cards_Current(const char *model, const char *material, int stamp) { const Card *c = find(model, material); return c && !c->failed && c->stamp == stamp; }
bool Cards_Has(const char *model, const char *material) { const Card *c = find(model, material); return c && !c->failed; }

Card *Cards_Of(const char *model, const char *material, int stamp, const CardPart *parts, int count, Matrix node, BoundingBox b) {
    return Cards_OfSized(model, material, stamp, parts, count, node, b, VIEW_DEFAULT);
}

Card *Cards_OfSized(const char *model, const char *material, int stamp, const CardPart *parts, int count, Matrix node, BoundingBox b, int view) {
    if (!ready()) return NULL;
    view = view < 16 ? 16 : view > 160 ? 160 : view;
    Card *c = find(model, material);
    if (c && c->stamp == stamp) return c->failed ? NULL : c;
    if (!c) {
        if (card_n == MAX_CARDS || (view != VIEW_DEFAULT && card_bytes > CARD_BYTES_MAX)) return NULL;
        c = calloc(1, sizeof *c);
        if (!c) return NULL;
        cards[card_n++] = c;
        unsigned i = slot_hash(model, material) % (MAX_CARDS * 2);
        while (slot_of[i]) i = (i + 1) % (MAX_CARDS * 2);
        slot_of[i] = (short)card_n;
        snprintf(c->model, sizeof c->model, "%s", model);
        snprintf(c->material, sizeof c->material, "%s", material);
    }
    c->stamp = stamp;
    if (!c->view) card_bytes += (long)SIDES * TILTS * view * view * 4 * 2 * 4 / 3;
    c->view = view;
    float x = fmaxf(fabsf(b.min.x), fabsf(b.max.x)), z = fmaxf(fabsf(b.min.z), fabsf(b.max.z)), high = (b.max.y - b.min.y) * 0.5f;
    c->half_w = fmaxf(sqrtf(x * x + z * z), 0.01f) * 1.04f;      // it stands off its middle or not: turned round, it stays inside
    c->middle = (b.max.y + b.min.y) * 0.5f;
    for (int t = 0; t < TILTS; t++) c->half_h[t] = fmaxf(high * cosf((float)t * 30 * DEG2RAD) + c->half_w * sinf((float)t * 30 * DEG2RAD), 0.01f) * 1.04f;
    c->failed = !bake(c, parts, count, node);
    if (c->failed) { Log_Warning("Scatter: could not make the far-away pictures of %s", model); return NULL; }
    return c;
}

void Cards_Clear(void) {
    for (int i = 0; i < card_n; i++) { Render_FreeImage(cards[i]->color); Render_FreeImage(cards[i]->normal); free(cards[i]); cards[i] = NULL; }
    card_n = 0;
    card_bytes = 0;
    memset(slot_of, 0, sizeof slot_of);
}

// ---------- Drawing ----------

static struct { float (*at)[4], (*how)[4]; int n, cap; } queue;

void Cards_Add(const Card *card, Vector3 at, float yaw, float size) {
    (void)card;
    if (queue.n == queue.cap) {
        int cap = queue.cap ? queue.cap * 2 : 1024;
        float (*a)[4] = realloc(queue.at, sizeof *a * (size_t)cap);
        if (a) queue.at = a;
        float (*h)[4] = realloc(queue.how, sizeof *h * (size_t)cap);
        if (h) queue.how = h;
        if (!a || !h) return;
        queue.cap = cap;
    }
    float *a = queue.at[queue.n], *h = queue.how[queue.n++];
    a[0] = at.x; a[1] = at.y; a[2] = at.z; a[3] = size;
    h[0] = yaw; h[1] = h[2] = h[3] = 0;
}

int Cards_Draw(const Card *c, Vector3 eye, const float tints[8], float leafy) {
    int calls = 0;
    if (queue.n) {
        Lighting_Apply(card_shader, &card_lit, eye);
        float size[4] = { c->half_w, c->middle }, high[4] = { c->half_h[0], c->half_h[1], c->half_h[2] }, from[4] = { eye.x, eye.y, eye.z }, light[4] = { 0.85f, leafy };
        RenderState saved = Render_GetState(), st = saved;
        st.cull = RENDER_CULL_NONE;
        Render_SetState(st);
        for (int i = 0; i < queue.n; i += COPIES) {
            int n = queue.n - i < COPIES ? queue.n - i : COPIES;
            RenderDraw d = { .shader = card_shader, .model = MatrixIdentity(), .count = 6, .instances = n };
            d.attrs[RENDER_ATTR_POSITION] = corners;
            d.images[0] = c->color;
            d.images[1] = c->normal;
            Render_SetUniform(card_shader, loc.at, queue.at[i], n * 16);
            Render_SetUniform(card_shader, loc.how, queue.how[i], n * 16);
            Render_SetUniform(card_shader, loc.size, size, 16);
            Render_SetUniform(card_shader, loc.high, high, 16);
            Render_SetUniform(card_shader, loc.eye, from, 16);
            Render_SetUniform(card_shader, loc.tint, tints, 32);
            Render_SetUniform(card_shader, loc.light, light, 16);
            Render_Draw(&d);
            calls++;
        }
        Render_SetState(saved);
    }
    queue.n = 0;
    return calls;
}
