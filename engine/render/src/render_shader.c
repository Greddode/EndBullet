// Shaders (render.h). sokol needs a shader's attributes, uniforms and textures described up
// front, while code written for GL names them and sets values by location at any time. So
// Render_LoadShader reads the source for its vertex inputs (vertexPosition...), its uniforms
// and its textures. A location is an index into that list; values are kept in a block of
// memory per shader and applied at each draw, as GL keeps them in the program.
//
// The source is GLSL 330 on OpenGL. On D3D11 it is HLSL (shader model 5), written to the rules
// in render.h. A uniform may sit in a cbuffer of each stage; setting it sets both.
#include "render_internal.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct { RShader *s; int count, cap; } S;

RShader *r_shader(uint32_t id) { return (id && (int)id <= S.count && S.s[id - 1].used) ? &S.s[id - 1] : NULL; }

static const char *ATTR_NAMES[RENDER_ATTR_COUNT] = { "vertexPosition", "vertexTexCoord", "vertexNormal",
                                             "vertexColor", "vertexTangent", "vertexTexCoord2", "vertexBoneIds", "vertexBoneWeights" };
const sg_vertex_format R_ATTR_FORMATS[RENDER_ATTR_COUNT] = { SG_VERTEXFORMAT_FLOAT3, SG_VERTEXFORMAT_FLOAT2, SG_VERTEXFORMAT_FLOAT3,
                                                       SG_VERTEXFORMAT_UBYTE4N, SG_VERTEXFORMAT_FLOAT4, SG_VERTEXFORMAT_FLOAT2, SG_VERTEXFORMAT_FLOAT4, SG_VERTEXFORMAT_FLOAT4 };

static int attr_of(const char *name) {
    for (int a = 0; a < RENDER_ATTR_COUNT; a++) if (strcmp(name, ATTR_NAMES[a]) == 0) return a;
    return -1;
}

// The source without comments and preprocessor lines
static char *strip(const char *src) {
    size_t n = strlen(src);
    char *text = malloc(n + 1);
    if (!text) return NULL;
    size_t o = 0;
    for (size_t i = 0; i < n; i++) {
        if (src[i] == '#' && (i == 0 || src[i - 1] == '\n')) { while (i < n && src[i] != '\n') i++; text[o++] = ';'; continue; }
        if (src[i] == '/' && src[i + 1] == '/') { while (i < n && src[i] != '\n') i++; text[o++] = '\n'; continue; }
        if (src[i] == '/' && src[i + 1] == '*') { i += 2; while (i + 1 < n && !(src[i] == '*' && src[i + 1] == '/')) i++; i++; text[o++] = ' '; continue; }
        text[o++] = src[i];
    }
    text[o] = '\0';
    return text;
}

// A new uniform; one already of that name (the other HLSL stage) becomes its twin
static RUniform *add_uniform(RShader *s, const char *name, sg_uniform_type type, int count, int elem) {
    if (s->nu == R_MAX_UNIFORMS) return NULL;
    int me = s->nu++;
    RUniform *u = &s->u[me];
    memset(u, 0, sizeof *u);
    snprintf(u->name, sizeof u->name, "%s", name);
    u->type = type;
    u->count = count;
    u->elem = u->stride = elem;
    u->size = elem * count;
    u->twin = -1;
    for (int i = 0; i < me; i++) {
        if (strcmp(s->u[i].name, name) != 0) continue;
        int k = i;
        while (s->u[k].twin >= 0) k = s->u[k].twin;
        s->u[k].twin = me;
        break;
    }
    return u;
}

static void add_image(RShader *s, const char *name, sg_shader_stage stage, int reg, bool cube, bool array) {
    for (int i = 0; i < s->ni; i++) if (strcmp(s->images[i], name) == 0) return;
    if (s->ni == RENDER_MAX_IMAGES) return;
    snprintf(s->images[s->ni], 64, "%s", name);
    s->image_stage[s->ni] = stage;
    s->image_cube[s->ni] = cube;
    s->image_array[s->ni] = array;
    s->image_data[s->ni] = strncmp(name, "data", 4) == 0;
    s->image_smp_reg[s->ni] = reg;
    s->image_reg[s->ni++] = reg;
}

// Gives each image a sampler slot; the shadow maps (shadowMap, shadowMap1, localShadowMap) share the first one's
static bool share_samplers(RShader *s) {
    int shadows = -1;
    s->nsmp = 0;
    for (int i = 0; i < s->ni; i++) {
        bool shadow = strstr(s->images[i], "hadowMap") != NULL && s->image_stage[i] == SG_SHADERSTAGE_FRAGMENT;
        if (shadow && shadows >= 0) { s->image_smp[i] = s->image_smp[shadows]; continue; }
        if (shadow) shadows = i;
        if (s->nsmp == SG_MAX_SAMPLER_BINDSLOTS) {
            R_LOG(RENDER_LOG_WARNING, "SHADER: more than %d textures (the shadow maps count as one)", SG_MAX_SAMPLER_BINDSLOTS);
            return false;
        }
        s->image_smp[i] = s->nsmp++;
    }
    return true;
}

// --- GLSL ---
#if !defined(RLC_HLSL)                                     // D3D11 builds read HLSL instead

static bool glsl_type(const char *t, sg_uniform_type *type, int *size) {
    static const struct { const char *name; sg_uniform_type type; int size; } T[] = {
        { "float", SG_UNIFORMTYPE_FLOAT, 4 }, { "vec2", SG_UNIFORMTYPE_FLOAT2, 8 }, { "vec3", SG_UNIFORMTYPE_FLOAT3, 12 },
        { "vec4", SG_UNIFORMTYPE_FLOAT4, 16 }, { "int", SG_UNIFORMTYPE_INT, 4 }, { "bool", SG_UNIFORMTYPE_INT, 4 },
        { "ivec2", SG_UNIFORMTYPE_INT2, 8 }, { "ivec3", SG_UNIFORMTYPE_INT3, 12 }, { "ivec4", SG_UNIFORMTYPE_INT4, 16 },
        { "mat4", SG_UNIFORMTYPE_MAT4, 64 },
    };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++)
        if (strcmp(t, T[i].name) == 0) { *type = T[i].type; *size = T[i].size; return true; }
    return false;
}

// One stage's declarations: `in` attributes (vertex stage) and uniforms
static void parse_glsl(RShader *s, char *text, bool vertex) {
    for (char *st = strtok(text, ";{}"); st; st = strtok(NULL, ";{}")) {
        char *w[16];
        int nw = 0;
        for (char *p = st; *p && nw < 16;) {                  // words, splitting at spaces and commas
            while (*p && (isspace((unsigned char)*p) || *p == ',')) *p++ = '\0';
            if (!*p) break;
            w[nw++] = p;
            while (*p && !isspace((unsigned char)*p) && *p != ',') p++;
        }
        if (nw < 3) continue;
        int k = 0;
        if (strncmp(w[0], "layout", 6) == 0) { while (k < nw && !strchr(w[k], ')')) k++; k++; }
        if (k >= nw) continue;
        bool uniform = strcmp(w[k], "uniform") == 0, in = vertex && strcmp(w[k], "in") == 0;
        if (!uniform && !in) continue;
        k++;
        while (k < nw && (strcmp(w[k], "lowp") == 0 || strcmp(w[k], "mediump") == 0 || strcmp(w[k], "highp") == 0 || strcmp(w[k], "flat") == 0)) k++;
        if (k + 1 >= nw) continue;
        const char *type = w[k++];
        for (; k < nw; k++) {
            char name[64];
            int count = 1;
            snprintf(name, sizeof name, "%s", w[k]);
            char *br = strchr(name, '[');
            if (br) { count = atoi(br + 1); *br = '\0'; if (count < 1) count = 1; }
            if (in) {
                int a = attr_of(name);
                if (a >= 0 && s->na < RENDER_ATTR_COUNT) s->attr[s->na++] = a;
                continue;
            }
            bool known = false;
            for (int i = 0; i < s->nu; i++) if (strcmp(s->u[i].name, name) == 0) known = true;
            if (known) continue;
            if (strcmp(type, "sampler2D") == 0 || strcmp(type, "samplerCube") == 0 || strcmp(type, "sampler2DArray") == 0) {
                add_image(s, name, vertex ? SG_SHADERSTAGE_VERTEX : SG_SHADERSTAGE_FRAGMENT, 0, type[7] == 'C', type[7] == '2' && type[9] == 'A');
                continue;
            }
            sg_uniform_type ut;
            int size;
            if (!glsl_type(type, &ut, &size)) { R_LOG(RENDER_LOG_WARNING, "SHADER: uniform %s %s is not supported", type, name); continue; }
            add_uniform(s, name, ut, count, size);
        }
    }
}

// Blocks of 16 uniforms, packed; GL sets uniforms on the whole program, so the stage is moot
static void layout_glsl(RShader *s) {
    int total = 0;
    for (int i = 0; i < s->nu; i++) {
        int blk = i / SG_MAX_UNIFORMBLOCK_MEMBERS;
        if (blk >= SG_MAX_UNIFORMBLOCK_BINDSLOTS) { s->nu = i; break; }
        if (i % SG_MAX_UNIFORMBLOCK_MEMBERS == 0) { s->block_off[blk] = total; s->block_stage[blk] = SG_SHADERSTAGE_FRAGMENT; s->nblocks = blk + 1; }
        s->u[i].block = blk;
        s->u[i].offset = total;
        total += s->u[i].size;
        s->block_size[blk] = total - s->block_off[blk];
    }
}
#endif

// --- HLSL ---
#if defined(RLC_HLSL)

static int round16(int n) { return (n + 15) & ~15; }

typedef struct { char *buf; char **t; int n; } Toks;

static Toks tokenize(const char *text) {
    Toks k = { 0 };
    size_t n = strlen(text);
    k.buf = malloc(2 * n + 2);
    k.t = malloc((n + 1) * sizeof *k.t);
    if (!k.buf || !k.t) { free(k.buf); free(k.t); return (Toks){ 0 }; }
    size_t o = 0;
    for (size_t i = 0; i < n;) {
        if (isspace((unsigned char)text[i])) { i++; continue; }
        k.t[k.n++] = k.buf + o;
        if (isalnum((unsigned char)text[i]) || text[i] == '_')
            while (i < n && (isalnum((unsigned char)text[i]) || text[i] == '_' || text[i] == '.')) k.buf[o++] = text[i++];
        else k.buf[o++] = text[i++];
        k.buf[o++] = '\0';
    }
    return k;
}

static bool tok_is(const Toks *k, int i, const char *s) { return i >= 0 && i < k->n && strcmp(k->t[i], s) == 0; }

// `: register(xN)` at token i: N, or -1
static int read_register(const Toks *k, int i, char kind) {
    if (!tok_is(k, i, ":") || !tok_is(k, i + 1, "register") || !tok_is(k, i + 2, "(") || i + 3 >= k->n) return -1;
    const char *r = k->t[i + 3];
    return (tolower((unsigned char)r[0]) == kind && isdigit((unsigned char)r[1])) ? atoi(r + 1) : -1;
}

static bool hlsl_type(const char *t, int *size, bool *matrix) {
    static const struct { const char *name; int size; } T[] = {
        { "float", 4 }, { "float2", 8 }, { "float3", 12 }, { "float4", 16 }, { "int", 4 }, { "int2", 8 }, { "int3", 12 },
        { "int4", 16 }, { "uint", 4 }, { "uint2", 8 }, { "uint3", 12 }, { "uint4", 16 }, { "bool", 4 },
        { "float4x4", 64 }, { "matrix", 64 },
    };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++)
        if (strcmp(t, T[i].name) == 0) { *size = T[i].size; *matrix = T[i].size == 64; return true; }
    return false;
}

// `cbuffer name : register(bN) { members };` from token i (at "cbuffer"), laid out by HLSL's
// packing rules: nothing crosses a 16-byte boundary; arrays and matrices start on one, and
// each array element takes a whole 16 bytes at least. Returns the token after it, or -1.
static int parse_cbuffer(RShader *s, const Toks *k, int i, sg_shader_stage stage) {
    int reg = read_register(k, i + 2, 'b');
    int j = i + 2;
    while (j < k->n && !tok_is(k, j, "{")) j++;
    if (reg < 0) { R_LOG(RENDER_LOG_WARNING, "SHADER: cbuffer %s needs a register(bN)", i + 1 < k->n ? k->t[i + 1] : "?"); return -1; }
    if (s->nblocks == SG_MAX_UNIFORMBLOCK_BINDSLOTS) { R_LOG(RENDER_LOG_WARNING, "SHADER: more than %d cbuffers", SG_MAX_UNIFORMBLOCK_BINDSLOTS); return -1; }
    int blk = s->nblocks++, base = blk ? s->block_off[blk - 1] + s->block_size[blk - 1] : 0, off = 0;
    s->block_off[blk] = base;
    s->block_stage[blk] = stage;
    s->block_reg[blk] = reg;
    for (j++; j < k->n && !tok_is(k, j, "}"); j++) {           // one declaration per pass
        while (tok_is(k, j, "column_major") || tok_is(k, j, "precise") || tok_is(k, j, "uniform")) j++;
        if (tok_is(k, j, "row_major")) { R_LOG(RENDER_LOG_WARNING, "SHADER: row_major matrices are not supported"); return -1; }
        int size;
        bool matrix;
        if (j >= k->n || !hlsl_type(k->t[j], &size, &matrix)) {
            R_LOG(RENDER_LOG_WARNING, "SHADER: cbuffer member type %s is not supported", j < k->n ? k->t[j] : "?");
            return -1;
        }
        for (j++; j < k->n && !tok_is(k, j, ";"); j++) {
            if (tok_is(k, j, ",")) continue;
            const char *name = k->t[j];
            int count = 1;
            if (tok_is(k, j + 1, "[") && j + 2 < k->n) { count = atoi(k->t[j + 2]); if (count < 1) count = 1; j += 3; }
            if (tok_is(k, j + 1, ":")) { R_LOG(RENDER_LOG_WARNING, "SHADER: packoffset is not supported"); return -1; }
            if (count > 1 || matrix || off % 16 + size > 16) off = round16(off);
            RUniform *u = add_uniform(s, name, SG_UNIFORMTYPE_FLOAT4, count, size);
            if (!u) return -1;
            u->stride = count > 1 ? round16(size) : size;
            u->size = u->stride * (count - 1) + size;
            u->offset = base + off;
            u->block = blk;
            off += u->size;
        }
    }
    s->block_size[blk] = round16(off > 0 ? off : 16);
    return j;
}

static bool parse_hlsl(RShader *s, const char *text, sg_shader_stage stage) {
    Toks k = tokenize(text);
    bool ok = k.t != NULL;
    for (int i = 0; ok && i < k.n; i++) {
        if (tok_is(&k, i, "cbuffer")) {
            int end = parse_cbuffer(s, &k, i, stage);
            if (end < 0) ok = false;
            else i = end;
        } else if (tok_is(&k, i, "Texture2D") || tok_is(&k, i, "TextureCube") || tok_is(&k, i, "Texture2DArray")) {
            bool cube = tok_is(&k, i, "TextureCube"), array = tok_is(&k, i, "Texture2DArray");
            int j = i + 1;
            if (tok_is(&k, j, "<")) { while (j < k.n && !tok_is(&k, j, ">")) j++; j++; }
            if (j >= k.n) break;
            if (tok_is(&k, j + 1, ",") || tok_is(&k, j + 1, ")")) continue;      // a function's parameter
            int reg = read_register(&k, j + 1, 't');
            if (reg < 0) { R_LOG(RENDER_LOG_WARNING, "SHADER: Texture %s needs a register(tN)", k.t[j]); ok = false; break; }
            add_image(s, k.t[j], stage, reg, cube, array);
        } else if (stage == SG_SHADERSTAGE_VERTEX && tok_is(&k, i + 1, ":") && i + 2 < k.n && attr_of(k.t[i]) >= 0 && s->na < RENDER_ATTR_COUNT) {
            const char *sem = k.t[i + 2];
            size_t len = strlen(sem), d = len;
            while (d > 0 && isdigit((unsigned char)sem[d - 1])) d--;
            int a = s->na++;
            s->attr[a] = attr_of(k.t[i]);
            snprintf(s->sem_name[a], sizeof s->sem_name[a], "%.*s", (int)d, sem);
            s->sem_index[a] = d < len ? atoi(sem + d) : 0;
        }
    }
    for (int i = 0; ok && i + 1 < k.n; i++) {                   // `SamplerState NAME_smp : register(sN)`
        if (!tok_is(&k, i, "SamplerState")) continue;
        int reg = read_register(&k, i + 2, 's');
        for (int j = 0; j < s->ni && reg >= 0; j++) {
            size_t len = strlen(s->images[j]);
            if (strncmp(k.t[i + 1], s->images[j], len) == 0 && strcmp(k.t[i + 1] + len, "_smp") == 0) s->image_smp_reg[j] = reg;
        }
    }
    free(k.buf);
    free(k.t);
    return ok;
}

#endif

// --- Loading ---

static uint32_t new_slot(void) {
    for (int i = 0; i < S.count; i++) if (!S.s[i].used) { memset(&S.s[i], 0, sizeof S.s[i]); S.s[i].used = true; return (uint32_t)i + 1; }
    if (S.count == S.cap) {
        int cap = S.cap ? S.cap * 2 : 16;
        RShader *s = realloc(S.s, (size_t)cap * sizeof *s);
        if (!s) return 0;
        S.s = s;
        S.cap = cap;
    }
    memset(&S.s[S.count], 0, sizeof S.s[S.count]);
    S.s[S.count].used = true;
    return (uint32_t)++S.count;
}

static void free_shader(RShader *s) {
    for (int i = 0; i < s->npipes; i++) sg_destroy_pipeline(s->pipes[i].pip);
    if (s->shd.id) sg_destroy_shader(s->shd);
    free(s->blob);
    memset(s, 0, sizeof *s);
}

static bool read_source(RShader *s, const char *vs, const char *fs) {
    char *v = strip(vs), *f = strip(fs);
    bool ok = v && f;
#if defined(RLC_HLSL)
    ok = ok && parse_hlsl(s, v, SG_SHADERSTAGE_VERTEX) && parse_hlsl(s, f, SG_SHADERSTAGE_FRAGMENT);
#else
    if (ok) { parse_glsl(s, v, true); parse_glsl(s, f, false); layout_glsl(s); }
#endif
    free(v);
    free(f);
    return ok && share_samplers(s);
}

static sg_shader_desc describe(const RShader *s, const char *vs, const char *fs) {
    sg_shader_desc d = { .vertex_func = { .source = vs, .d3d11_target = "vs_5_0" },
                         .fragment_func = { .source = fs, .d3d11_target = "ps_5_0" }, .label = "eb_render shader" };
    for (int i = 0; i < s->na; i++)
        d.attrs[i] = (sg_shader_vertex_attr){ .glsl_name = ATTR_NAMES[s->attr[i]], .hlsl_sem_name = s->sem_name[i],
                                              .hlsl_sem_index = (uint8_t)s->sem_index[i] };
    for (int b = 0; b < s->nblocks; b++) {
        sg_shader_uniform_block *ub = &d.uniform_blocks[b];
        ub->stage = s->block_stage[b];
        ub->layout = SG_UNIFORMLAYOUT_NATIVE;
        ub->size = (uint32_t)s->block_size[b];
        ub->hlsl_register_b_n = (uint8_t)s->block_reg[b];
    }
#if !defined(RLC_HLSL)
    for (int i = 0; i < s->nu; i++)
        d.uniform_blocks[s->u[i].block].glsl_uniforms[i % SG_MAX_UNIFORMBLOCK_MEMBERS] =
            (sg_glsl_shader_uniform){ .type = s->u[i].type, .array_count = (uint16_t)s->u[i].count, .glsl_name = s->u[i].name };
#endif
    for (int i = 0; i < s->ni; i++) {
        d.views[i].texture = (sg_shader_texture_view){ .stage = s->image_stage[i], .image_type = s->image_cube[i] ? SG_IMAGETYPE_CUBE : s->image_array[i] ? SG_IMAGETYPE_ARRAY : SG_IMAGETYPE_2D,
                                                       .sample_type = s->image_data[i] ? SG_IMAGESAMPLETYPE_UNFILTERABLE_FLOAT : SG_IMAGESAMPLETYPE_FLOAT,
                                                       .hlsl_register_t_n = (uint8_t)s->image_reg[i] };
        int smp = s->image_smp[i];
        bool first = true;                          // (the image that brought the sampler describes it)
        for (int j = 0; j < i; j++) first = first && s->image_smp[j] != smp;
        if (first) d.samplers[smp] = (sg_shader_sampler){ .stage = s->image_stage[i], .sampler_type = s->image_data[i] ? SG_SAMPLERTYPE_NONFILTERING : SG_SAMPLERTYPE_FILTERING,
                                             .hlsl_register_s_n = (uint8_t)s->image_smp_reg[i] };
        d.texture_sampler_pairs[i] = (sg_shader_texture_sampler_pair){ .stage = s->image_stage[i], .view_slot = (uint8_t)i,
                                                                       .sampler_slot = (uint8_t)smp, .glsl_name = s->images[i] };
    }
    return d;
}

int Render_ShaderLocation(RenderShader shader, const char *name) {
    RShader *s = r_shader(shader.id);
    if (!s || !name) return -1;
    for (int i = 0; i < s->nu; i++) if (strcmp(s->u[i].name, name) == 0) return i;
    for (int i = 0; i < s->ni; i++) if (strcmp(s->images[i], name) == 0) return RENDER_IMAGE_LOC + i;
    return -1;
}

bool Render_ShaderHasAttr(RenderShader shader, RenderAttr a) {
    RShader *s = r_shader(shader.id);
    for (int i = 0; s && i < s->na; i++) if (s->attr[i] == (int)a) return true;
    return false;
}

static const char *ROLE_NAMES[RENDER_ROLE_COUNT] = { "mvp", "matView", "matProjection", "matModel", "matNormal", "colDiffuse", NULL, "texture0" };

RenderShader Render_LoadShader(const char *vs, const char *fs) {
    if (!vs || !fs) return (RenderShader){ 0 };
    uint32_t id = new_slot();
    if (!id) return (RenderShader){ 0 };
    RShader *s = r_shader(id);
    bool ok = read_source(s, vs, fs);
    int total = s->nblocks ? s->block_off[s->nblocks - 1] + s->block_size[s->nblocks - 1] : 0;
    s->blob = calloc(1, (size_t)(total > 0 ? total : 1));
    if (ok) {
        sg_shader_desc d = describe(s, vs, fs);
        s->shd = sg_make_shader(&d);
    }
    if (!ok || !s->blob || sg_query_shader_state(s->shd) != SG_RESOURCESTATE_VALID) {
        R_LOG(RENDER_LOG_WARNING, "SHADER: [ID %u] Failed to load shader", id);
        free_shader(s);
        return (RenderShader){ 0 };
    }
    RenderShader out = { id };
    for (int r = 0; r < RENDER_ROLE_COUNT; r++) s->role[r] = ROLE_NAMES[r] ? Render_ShaderLocation(out, ROLE_NAMES[r]) : -1;
    R_LOG(RENDER_LOG_INFO, "SHADER: [ID %u] Shader loaded successfully (%d uniforms, %d textures)", id, s->nu, s->ni);
    return out;
}

void Render_FreeShader(RenderShader shader) {
    RShader *s = r_shader(shader.id);
    if (!s) return;
    r_batch_flush();                            // the batch may be drawing with it
    free_shader(s);
}

bool Render_ShaderValid(RenderShader shader) { return r_shader(shader.id) != NULL; }

void r_shaders_shutdown(void) {
    for (int i = 0; i < S.count; i++) free(S.s[i].blob);
    free(S.s);
    memset(&S, 0, sizeof S);                    // sg_shutdown frees the GPU objects
}

// --- Values ---

uint32_t r_shader_image(const RShader *s, int k, uint32_t want) {
    RImage *t = r_image(want);
    if (t && t->cube == s->image_cube[k] && t->array == s->image_array[k] && r_image_ready(want)) return want;
    uint32_t white = s->image_cube[k] ? r_white_cube() : s->image_array[k] ? r_white_array() : r_white();
    r_image_ready(white);
    return white;
}

void r_shader_put(RShader *s, int loc, const void *value, int bytes) {
    if (!s || !value || loc < 0 || loc >= s->nu) return;
    for (int i = loc; i >= 0; i = s->u[i].twin) {
        RUniform *u = &s->u[i];
        const unsigned char *src = value;
        for (int e = 0; e < u->count && bytes > e * u->elem; e++) {
            int n = bytes - e * u->elem;
            memcpy(s->blob + u->offset + e * u->stride, src + e * u->elem, (size_t)(n < u->elem ? n : u->elem));
        }
    }
}

void Render_SetUniform(RenderShader shader, int loc, const void *value, int bytes) { r_shader_put(r_shader(shader.id), loc, value, bytes); }

void Render_SetUniformImage(RenderShader shader, int loc, RenderImage image) {
    RShader *s = r_shader(shader.id);
    if (s && loc >= RENDER_IMAGE_LOC && loc < RENDER_IMAGE_LOC + s->ni) s->image_val[loc - RENDER_IMAGE_LOC] = image.id;
}

void Render_SetRole(RenderShader shader, RenderRole role, int loc) {
    RShader *s = r_shader(shader.id);
    if (s && role >= 0 && role < RENDER_ROLE_COUNT) s->role[role] = loc;
}

int Render_Role(RenderShader shader, RenderRole role) {
    RShader *s = r_shader(shader.id);
    return s && role >= 0 && role < RENDER_ROLE_COUNT ? s->role[role] : -1;
}
