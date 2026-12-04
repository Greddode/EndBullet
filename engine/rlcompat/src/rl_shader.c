// Shaders (raylib's shader API) on sokol_gfx. raylib programs name their attributes and
// uniforms and are given values by location at any time; sokol needs them described up
// front. So LoadShaderFromMemory reads the source for its vertex inputs (raylib's names:
// vertexPosition...), its uniforms and its textures. A location is an index into that list;
// values are kept in a block of memory per shader and applied at each draw, as GL keeps them
// in the program.
//
// The source is GLSL 330 on OpenGL. On D3D11 it is HLSL (shader model 5), written to these
// rules (see README.md): uniforms live in `cbuffer`s with a register(bN); a vertex input is
// a struct member named as raylib names it, with its semantic (`float3 vertexPosition :
// POSITION;`); each `Texture2D name : register(tN)` is sampled with a SamplerState at sN; and
// matrices are column-major, so `mul(mvp, v)` is GLSL's `mvp * v`. A uniform may sit in a
// cbuffer of each stage; setting it sets both.
#include "rl_shader.h"
#include "rlgl.h"
#include "raymath.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static struct { Shd *s; int count, cap; unsigned def; int *def_locs; } S;

Shd *rlc_shader(unsigned id) { return (id && (int)id <= S.count && S.s[id - 1].used) ? &S.s[id - 1] : NULL; }
Shd *rlc_shader_default(int **locs) { *locs = S.def_locs; return rlc_shader(S.def); }

static const char *ATTR_NAMES[MAX_ATTRS] = { "vertexPosition", "vertexTexCoord", "vertexNormal",
                                             "vertexColor", "vertexTangent", "vertexTexCoord2" };
const sg_vertex_format RLC_ATTR_FORMATS[MAX_ATTRS] = { SG_VERTEXFORMAT_FLOAT3, SG_VERTEXFORMAT_FLOAT2, SG_VERTEXFORMAT_FLOAT3,
                                                       SG_VERTEXFORMAT_UBYTE4N, SG_VERTEXFORMAT_FLOAT4, SG_VERTEXFORMAT_FLOAT2 };

static int attr_of(const char *name) {
    for (int a = 0; a < MAX_ATTRS; a++) if (strcmp(name, ATTR_NAMES[a]) == 0) return a;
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
static Uniform *add_uniform(Shd *s, const char *name, sg_uniform_type type, int count, int elem) {
    if (s->nu == MAX_UNIFORMS) return NULL;
    int me = s->nu++;
    Uniform *u = &s->u[me];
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

static void add_sampler(Shd *s, const char *name, sg_shader_stage stage, int reg, bool cube) {
    for (int i = 0; i < s->ns; i++) if (strcmp(s->samplers[i], name) == 0) return;
    if (s->ns == MAX_SAMPLERS) return;
    snprintf(s->samplers[s->ns], 64, "%s", name);
    s->sampler_stage[s->ns] = stage;
    s->sampler_cube[s->ns] = cube;
    s->sampler_map[s->ns] = -1;
    s->sampler_reg[s->ns++] = reg;
}

// --- GLSL ---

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
static void parse_glsl(Shd *s, char *text, bool vertex) {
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
                if (a >= 0 && s->na < MAX_ATTRS) s->semantic[s->na++] = a;
                continue;
            }
            bool known = false;
            for (int i = 0; i < s->nu; i++) if (strcmp(s->u[i].name, name) == 0) known = true;
            if (known) continue;
            if (strcmp(type, "sampler2D") == 0 || strcmp(type, "samplerCube") == 0) { add_sampler(s, name, SG_SHADERSTAGE_FRAGMENT, 0, type[7] == 'C'); continue; }
            sg_uniform_type ut;
            int size;
            if (!glsl_type(type, &ut, &size)) { TRACELOG(LOG_WARNING, "SHADER: uniform %s %s is not supported", type, name); continue; }
            add_uniform(s, name, ut, count, size);
        }
    }
}

// Blocks of 16 uniforms, packed; GL sets uniforms on the whole program, so the stage is moot
static void layout_glsl(Shd *s) {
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
static int parse_cbuffer(Shd *s, const Toks *k, int i, sg_shader_stage stage) {
    int reg = read_register(k, i + 2, 'b');
    int j = i + 2;
    while (j < k->n && !tok_is(k, j, "{")) j++;
    if (reg < 0) { TRACELOG(LOG_WARNING, "SHADER: cbuffer %s needs a register(bN)", i + 1 < k->n ? k->t[i + 1] : "?"); return -1; }
    if (s->nblocks == SG_MAX_UNIFORMBLOCK_BINDSLOTS) { TRACELOG(LOG_WARNING, "SHADER: more than %d cbuffers", SG_MAX_UNIFORMBLOCK_BINDSLOTS); return -1; }
    int blk = s->nblocks++, base = blk ? s->block_off[blk - 1] + s->block_size[blk - 1] : 0, off = 0;
    s->block_off[blk] = base;
    s->block_stage[blk] = stage;
    s->block_reg[blk] = reg;
    for (j++; j < k->n && !tok_is(k, j, "}"); j++) {           // one declaration per pass
        while (tok_is(k, j, "column_major") || tok_is(k, j, "precise") || tok_is(k, j, "uniform")) j++;
        if (tok_is(k, j, "row_major")) { TRACELOG(LOG_WARNING, "SHADER: row_major matrices are not supported"); return -1; }
        int size;
        bool matrix;
        if (j >= k->n || !hlsl_type(k->t[j], &size, &matrix)) {
            TRACELOG(LOG_WARNING, "SHADER: cbuffer member type %s is not supported", j < k->n ? k->t[j] : "?");
            return -1;
        }
        for (j++; j < k->n && !tok_is(k, j, ";"); j++) {
            if (tok_is(k, j, ",")) continue;
            const char *name = k->t[j];
            int count = 1;
            if (tok_is(k, j + 1, "[") && j + 2 < k->n) { count = atoi(k->t[j + 2]); if (count < 1) count = 1; j += 3; }
            if (tok_is(k, j + 1, ":")) { TRACELOG(LOG_WARNING, "SHADER: packoffset is not supported"); return -1; }
            if (count > 1 || matrix || off % 16 + size > 16) off = round16(off);
            Uniform *u = add_uniform(s, name, SG_UNIFORMTYPE_FLOAT4, count, size);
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

static bool parse_hlsl(Shd *s, const char *text, sg_shader_stage stage) {
    Toks k = tokenize(text);
    bool ok = k.t != NULL;
    for (int i = 0; ok && i < k.n; i++) {
        if (tok_is(&k, i, "cbuffer")) {
            int end = parse_cbuffer(s, &k, i, stage);
            if (end < 0) ok = false;
            else i = end;
        } else if (tok_is(&k, i, "Texture2D") || tok_is(&k, i, "TextureCube")) {
            bool cube = tok_is(&k, i, "TextureCube");
            int j = i + 1;
            if (tok_is(&k, j, "<")) { while (j < k.n && !tok_is(&k, j, ">")) j++; j++; }
            if (j >= k.n) break;
            int reg = read_register(&k, j + 1, 't');
            if (reg < 0) { TRACELOG(LOG_WARNING, "SHADER: Texture %s needs a register(tN)", k.t[j]); ok = false; break; }
            add_sampler(s, k.t[j], stage, reg, cube);
        } else if (stage == SG_SHADERSTAGE_VERTEX && tok_is(&k, i + 1, ":") && i + 2 < k.n && attr_of(k.t[i]) >= 0 && s->na < MAX_ATTRS) {
            const char *sem = k.t[i + 2];
            size_t len = strlen(sem), d = len;
            while (d > 0 && isdigit((unsigned char)sem[d - 1])) d--;
            int a = s->na++;
            s->semantic[a] = attr_of(k.t[i]);
            snprintf(s->sem_name[a], sizeof s->sem_name[a], "%.*s", (int)d, sem);
            s->sem_index[a] = d < len ? atoi(sem + d) : 0;
        }
    }
    free(k.buf);
    free(k.t);
    return ok;
}

#endif

// --- Loading ---

static unsigned new_shader_slot(void) {
    for (int i = 0; i < S.count; i++) if (!S.s[i].used) { memset(&S.s[i], 0, sizeof S.s[i]); S.s[i].used = true; return (unsigned)i + 1; }
    if (S.count == S.cap) {
        int cap = S.cap ? S.cap * 2 : 16;
        Shd *s = realloc(S.s, (size_t)cap * sizeof *s);
        if (!s) return 0;
        S.s = s;
        S.cap = cap;
    }
    memset(&S.s[S.count], 0, sizeof S.s[S.count]);
    S.s[S.count].used = true;
    return (unsigned)++S.count;
}

static void free_shader(Shd *s) {
    for (int i = 0; i < s->npipes; i++) sg_destroy_pipeline(s->pipes[i].pip);
    if (s->shd.id) sg_destroy_shader(s->shd);
    free(s->blob);
    memset(s, 0, sizeof *s);
}

static bool read_source(Shd *s, const char *vs, const char *fs) {
    char *v = strip(vs), *f = strip(fs);
    bool ok = v && f;
#if defined(RLC_HLSL)
    ok = ok && parse_hlsl(s, v, SG_SHADERSTAGE_VERTEX) && parse_hlsl(s, f, SG_SHADERSTAGE_FRAGMENT);
#else
    if (ok) { parse_glsl(s, v, true); parse_glsl(s, f, false); layout_glsl(s); }
#endif
    free(v);
    free(f);
    return ok;
}

static sg_shader_desc describe(const Shd *s, const char *vs, const char *fs) {
    sg_shader_desc d = { .vertex_func = { .source = vs, .d3d11_target = "vs_5_0" },
                         .fragment_func = { .source = fs, .d3d11_target = "ps_5_0" }, .label = "rlcompat shader" };
    for (int i = 0; i < s->na; i++)
        d.attrs[i] = (sg_shader_vertex_attr){ .glsl_name = ATTR_NAMES[s->semantic[i]], .hlsl_sem_name = s->sem_name[i],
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
    for (int i = 0; i < s->ns; i++) {
        d.views[i].texture = (sg_shader_texture_view){ .stage = s->sampler_stage[i], .image_type = s->sampler_cube[i] ? SG_IMAGETYPE_CUBE : SG_IMAGETYPE_2D,
                                                       .sample_type = SG_IMAGESAMPLETYPE_FLOAT,
                                                       .hlsl_register_t_n = (uint8_t)s->sampler_reg[i] };
        d.samplers[i] = (sg_shader_sampler){ .stage = s->sampler_stage[i], .sampler_type = SG_SAMPLERTYPE_FILTERING,
                                             .hlsl_register_s_n = (uint8_t)s->sampler_reg[i] };
        d.texture_sampler_pairs[i] = (sg_shader_texture_sampler_pair){ .stage = s->sampler_stage[i], .view_slot = (uint8_t)i,
                                                                       .sampler_slot = (uint8_t)i, .glsl_name = s->samplers[i] };
    }
    return d;
}

int GetShaderLocation(Shader shader, const char *uniformName) {
    Shd *s = rlc_shader(shader.id);
    if (!s || !uniformName) return -1;
    for (int i = 0; i < s->nu; i++) if (strcmp(s->u[i].name, uniformName) == 0) return i;
    for (int i = 0; i < s->ns; i++) if (strcmp(s->samplers[i], uniformName) == 0) return SAMPLER_LOC + i;
    return -1;
}

int GetShaderLocationAttrib(Shader shader, const char *attribName) {
    Shd *s = rlc_shader(shader.id);
    if (!s || !attribName) return -1;
    for (int i = 0; i < s->na; i++) if (strcmp(ATTR_NAMES[s->semantic[i]], attribName) == 0) return s->semantic[i];
    return -1;
}

static const char *DEFAULT_VS, *DEFAULT_FS;

// A missing stage is raylib's default one, as in raylib
Shader LoadShaderFromMemory(const char *vsCode, const char *fsCode) {
    Shader out = { 0 };
    if (!vsCode) vsCode = DEFAULT_VS;
    if (!fsCode) fsCode = DEFAULT_FS;
    unsigned id = new_shader_slot();
    if (!id) return out;
    Shd *s = rlc_shader(id);
    bool ok = read_source(s, vsCode, fsCode);
    int total = s->nblocks ? s->block_off[s->nblocks - 1] + s->block_size[s->nblocks - 1] : 0;
    s->blob = calloc(1, (size_t)(total > 0 ? total : 1));
    if (ok) {
        sg_shader_desc d = describe(s, vsCode, fsCode);
        s->shd = sg_make_shader(&d);
    }
    if (!ok || !s->blob || sg_query_shader_state(s->shd) != SG_RESOURCESTATE_VALID) {
        TRACELOG(LOG_WARNING, "SHADER: [ID %u] Failed to load shader", id);
        free_shader(s);
        return out;
    }
    out.id = id;
    out.locs = RL_MALLOC(RL_MAX_SHADER_LOCATIONS * sizeof(int));
    for (int i = 0; i < RL_MAX_SHADER_LOCATIONS; i++) out.locs[i] = -1;
    out.locs[SHADER_LOC_VERTEX_POSITION] = GetShaderLocationAttrib(out, "vertexPosition");
    out.locs[SHADER_LOC_VERTEX_TEXCOORD01] = GetShaderLocationAttrib(out, "vertexTexCoord");
    out.locs[SHADER_LOC_VERTEX_TEXCOORD02] = GetShaderLocationAttrib(out, "vertexTexCoord2");
    out.locs[SHADER_LOC_VERTEX_NORMAL] = GetShaderLocationAttrib(out, "vertexNormal");
    out.locs[SHADER_LOC_VERTEX_TANGENT] = GetShaderLocationAttrib(out, "vertexTangent");
    out.locs[SHADER_LOC_VERTEX_COLOR] = GetShaderLocationAttrib(out, "vertexColor");
    out.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(out, "mvp");
    out.locs[SHADER_LOC_MATRIX_VIEW] = GetShaderLocation(out, "matView");
    out.locs[SHADER_LOC_MATRIX_PROJECTION] = GetShaderLocation(out, "matProjection");
    out.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(out, "matModel");
    out.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(out, "matNormal");
    out.locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(out, "colDiffuse");
    out.locs[SHADER_LOC_MAP_DIFFUSE] = GetShaderLocation(out, "texture0");
    out.locs[SHADER_LOC_MAP_SPECULAR] = GetShaderLocation(out, "texture1");
    out.locs[SHADER_LOC_MAP_NORMAL] = GetShaderLocation(out, "texture2");
    TRACELOG(LOG_INFO, "SHADER: [ID %u] Shader loaded successfully (%d uniforms, %d textures)", id, s->nu, s->ns);
    return out;
}

bool IsShaderValid(Shader shader) { return rlc_shader(shader.id) != NULL && shader.locs != NULL; }

void UnloadShader(Shader shader) {
    Shd *s = rlc_shader(shader.id);
    if (!s || shader.id == S.def) return;
    free_shader(s);
    RL_FREE(shader.locs);
}

// --- Values ---

unsigned rlc_shader_texture(const Shd *s, int k, unsigned want) {
    RlcTexture *t = rlc_texture(want);
    if (t && t->cube == s->sampler_cube[k] && rlc_texture_ready(want)) return want;
    unsigned white = s->sampler_cube[k] ? rlc_white_cube() : rlc_white_texture();
    rlc_texture_ready(white);
    return white;
}

void rlc_shader_put(Shd *s, int loc, const void *value, int bytes) {
    if (!s || !value || loc < 0 || loc >= s->nu) return;
    for (int i = loc; i >= 0; i = s->u[i].twin) {
        Uniform *u = &s->u[i];
        const unsigned char *src = value;
        for (int e = 0; e < u->count && bytes > e * u->elem; e++) {
            int n = bytes - e * u->elem;
            memcpy(s->blob + u->offset + e * u->stride, src + e * u->elem, (size_t)(n < u->elem ? n : u->elem));
        }
    }
}

static int type_size(int type) {
    switch (type) {
    case SHADER_UNIFORM_FLOAT: case SHADER_UNIFORM_INT: case SHADER_UNIFORM_UINT: case SHADER_UNIFORM_SAMPLER2D: return 4;
    case SHADER_UNIFORM_VEC2: case SHADER_UNIFORM_IVEC2: case SHADER_UNIFORM_UIVEC2: return 8;
    case SHADER_UNIFORM_VEC3: case SHADER_UNIFORM_IVEC3: case SHADER_UNIFORM_UIVEC3: return 12;
    case SHADER_UNIFORM_VEC4: case SHADER_UNIFORM_IVEC4: case SHADER_UNIFORM_UIVEC4: return 16;
    default: return 0;
    }
}

void SetShaderValue(Shader shader, int locIndex, const void *value, int uniformType) {
    SetShaderValueV(shader, locIndex, value, uniformType, 1);
}

void SetShaderValueV(Shader shader, int locIndex, const void *value, int uniformType, int count) {
    Shd *s = rlc_shader(shader.id);
    if (uniformType == SHADER_UNIFORM_SAMPLER2D) {                // as raylib: the sampler reads that material map
        if (s && value && locIndex >= SAMPLER_LOC && locIndex < SAMPLER_LOC + s->ns) s->sampler_map[locIndex - SAMPLER_LOC] = *(const int *)value;
        return;
    }
    rlc_shader_put(rlc_shader(shader.id), locIndex, value, type_size(uniformType) * (count > 0 ? count : 1));
}

void SetShaderValueMatrix(Shader shader, int locIndex, Matrix mat) {
    rlc_shader_put(rlc_shader(shader.id), locIndex, MatrixToFloatV(mat).v, 64);
}

void SetShaderValueTexture(Shader shader, int locIndex, Texture2D texture) {
    Shd *s = rlc_shader(shader.id);
    if (s && locIndex >= SAMPLER_LOC && locIndex < SAMPLER_LOC + s->ns) s->sampler_tex[locIndex - SAMPLER_LOC] = texture.id;
}

unsigned int rlGetShaderIdDefault(void) { return S.def; }
int *rlGetShaderLocsDefault(void) { return S.def_locs; }

// --- raylib's default shader ---

#if defined(RLC_HLSL)
static const char *DEFAULT_VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float4 vertexColor : COLOR0; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float4 color : COLOR0; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) { vs_out o; o.uv = i.vertexTexCoord; o.color = i.vertexColor;\n"
    "    o.pos = mul(mvp, float4(i.vertexPosition, 1.0)); return o; }\n";
static const char *DEFAULT_FS =
    "cbuffer fs_params : register(b0) { float4 colDiffuse; };\n"
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "struct ps_in { float2 uv : TEXCOORD0; float4 color : COLOR0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return texture0.Sample(texture0_smp, i.uv) * colDiffuse * i.color; }\n";
#else
static const char *DEFAULT_VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec4 vertexColor;\n"
    "out vec2 fragTexCoord; out vec4 fragColor;\n"
    "uniform mat4 mvp;\n"
    "void main() { fragTexCoord = vertexTexCoord; fragColor = vertexColor; gl_Position = mvp * vec4(vertexPosition, 1.0); }\n";
static const char *DEFAULT_FS =
    "#version 330\n"
    "in vec2 fragTexCoord; in vec4 fragColor;\n"
    "out vec4 finalColor;\n"
    "uniform sampler2D texture0; uniform vec4 colDiffuse;\n"
    "void main() { finalColor = texture(texture0, fragTexCoord) * colDiffuse * fragColor; }\n";
#endif

Shader LoadShader(const char *vsFileName, const char *fsFileName) {
    char *vs = vsFileName ? LoadFileText(vsFileName) : NULL;
    char *fs = fsFileName ? LoadFileText(fsFileName) : NULL;
    Shader shader = { 0 };
    if ((vsFileName && !vs) || (fsFileName && !fs)) TRACELOG(LOG_WARNING, "SHADER: Failed to load shader files");
    else shader = LoadShaderFromMemory(vs, fs);
    UnloadFileText(vs);
    UnloadFileText(fs);
    return shader;
}

void rlc_shader_init(void) {
    Shader def = LoadShaderFromMemory(DEFAULT_VS, DEFAULT_FS);
    S.def = def.id;
    S.def_locs = def.locs;
}

void rlc_shader_shutdown(void) {
    for (int i = 0; i < S.count; i++) free(S.s[i].blob);
    free(S.s);
    RL_FREE(S.def_locs);
    memset(&S, 0, sizeof S);                    // sg_shutdown frees the GPU objects
}
