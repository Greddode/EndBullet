// Shader graphs to shader text (graph.h, Graph_CompileShader). The nodes are written in HLSL's words
// (graph_nodes.c); a few names make them GLSL. Each node becomes local variables, one per output,
// n<id>_<pin>, written before the nodes that read them, starting from what the Surface node needs.
//
// The same nodes can move the vertices (Surface's "offset"): what feeds that input is written into the
// vertex section, where there are no textures and no camera.
#include "engine/graph.h"
#include "scripting/graph_internal.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char *s; size_t n, cap; } Text;

static void put(Text *t, const char *s, size_t n) {
    if (t->n + n + 1 > t->cap) {
        size_t cap = (t->n + n + 1) * 2;
        char *p = realloc(t->s, cap);
        if (!p) return;
        t->s = p;
        t->cap = cap;
    }
    memcpy(t->s + t->n, s, n);
    t->n += n;
    t->s[t->n] = 0;
}
static void puts_(Text *t, const char *s) { put(t, s, strlen(s)); }
static void putf(Text *t, const char *f, ...) {
    char buf[512];
    va_list a;
    va_start(a, f);
    vsnprintf(buf, sizeof buf, f, a);
    va_end(a);
    puts_(t, buf);
}

enum { FRESH, OPEN, DONE };
typedef struct {
    int  state;
    char kind[GRAPH_MAX_PINS];       // what each pin turned out to be (outputs)
} NodeState;

typedef struct {
    const Graph *g;
    NodeState   *at;                 // by index in g->nodes
    Text         body;
    bool         vertex;
    char        *err;
    size_t       err_size;
    bool         failed;
} Compiler;

static void fail(Compiler *c, const char *f, ...) {
    if (c->failed) return;
    c->failed = true;
    if (!c->err || !c->err_size) return;
    va_list a;
    va_start(a, f);
    vsnprintf(c->err, c->err_size, f, a);
    va_end(a);
}

static int width(char kind) { return kind == '3' ? 3 : kind == '2' ? 2 : 1; }
static const char *type_of(char kind) { return kind == '3' ? "float3" : kind == '2' ? "float2" : "float"; }

typedef struct { char text[96]; char kind; } Value;

// Numbers separated by commas or spaces, or #rrggbb; returns how many (0: not that)
static int read_numbers(const char *s, float out[4]) {
    while (isspace((unsigned char)*s)) s++;
    if (*s == '#') {
        unsigned v;
        if (strlen(s) < 7 || sscanf(s + 1, "%6x", &v) != 1) return 0;
        out[0] = (float)(v >> 16 & 255) / 255.0f; out[1] = (float)(v >> 8 & 255) / 255.0f; out[2] = (float)(v & 255) / 255.0f;
        return 3;
    }
    int n = 0;
    while (*s && n < 4) {
        char *end;
        float v = strtof(s, &end);
        if (end == s || !(v > -1e30f && v < 1e30f)) return 0;
        out[n++] = v;
        s = end;
        while (isspace((unsigned char)*s) || *s == ',') s++;
    }
    return *s ? 0 : n;
}

static void number(char *out, size_t size, float v) {       // always with a point: both languages want a float
    snprintf(out, size, "%.6g", v);
    if (!strpbrk(out, ".e")) strncat(out, ".0", size - strlen(out) - 1);
}

static Value literal(const float *v, int n) {
    char s[3][24];
    for (int i = 0; i < 3; i++) number(s[i], sizeof s[i], i < n ? v[i] : 0);
    Value r = { "", n >= 3 ? '3' : n == 2 ? '2' : 'n' };
    if (n >= 3) snprintf(r.text, sizeof r.text, "float3(%s, %s, %s)", s[0], s[1], s[2]);
    else if (n == 2) snprintf(r.text, sizeof r.text, "float2(%s, %s)", s[0], s[1]);
    else snprintf(r.text, sizeof r.text, v[0] < 0 ? "(%s)" : "%s", s[0]);
    return r;
}

static Value convert(Value v, char kind) {
    Value r = { "", kind };
    int a = width(v.kind), b = width(kind);
    const char *t = v.text;
    if (a == b) return v;
    if (a == 1) snprintf(r.text, sizeof r.text, b == 2 ? "float2(%.28s, %.28s)" : "float3(%.28s, %.28s, %.28s)", t, t, t);
    else if (b == 1) snprintf(r.text, sizeof r.text, "%.88s.x", t);
    else if (b == 2) snprintf(r.text, sizeof r.text, "%.88s.xy", t);
    else snprintf(r.text, sizeof r.text, "float3(%.80s, 0.0)", t);
    return r;
}

static int index_of(const Graph *g, int id) {
    for (int i = 0; i < g->node_count; i++) if (g->nodes[i].id == id) return i;
    return -1;
}

static void write_node(Compiler *c, int index);

// What flows into an input: a linked node's output (written first), the value typed on it, or its fallback
static Value input(Compiler *c, const GraphNode *n, const GraphPin *pin) {
    int li = Graph_LinkInto(c->g, n->id, pin->name);
    if (li >= 0) {
        const GraphLink *l = &c->g->links[li];
        int from = index_of(c->g, l->from);
        if (from >= 0) {
            write_node(c, from);
            GraphNodeDef d;
            if (!c->failed && Graph_FindDef(GRAPH_SHADER, c->g->nodes[from].type, &d))
                for (int i = 0; i < d.pin_count; i++)
                    if (d.pins[i].output && strcmp(d.pins[i].name, l->from_pin) == 0) {
                        Value v = { "", c->at[from].kind[i] };
                        snprintf(v.text, sizeof v.text, "n%d_%s", l->from, l->from_pin);
                        return v;
                    }
        }
        fail(c, "node %d: '%s' is linked to an output that is not there", n->id, pin->name);
        return (Value){ "0.0", 'n' };
    }
    const char *typed = Graph_Prop(n, pin->name);
    if (!typed[0]) typed = pin->fallback;
    static const struct { const char *name, *text; char kind; } names[] = {
        { "uv", "sg_uv", '2' }, { "world", "sg_P", '3' }, { "normal", "sg_N", '3' }, { "time", "userTime", 'n' }, { "nil", "0.0", 'n' },
    };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (strcmp(typed, names[i].name) == 0) { Value v = { "", names[i].kind }; snprintf(v.text, sizeof v.text, "%s", names[i].text); return v; }
    float v[4] = { 0 };
    int count = read_numbers(typed, v);
    if (!count) { fail(c, "node %d: '%s' is not a value for %s (a number, or 0.2, 0.5, 1)", n->id, typed, pin->name); return (Value){ "0.0", 'n' }; }
    return literal(v, count);
}

// A template's text with its names filled in; stops at stop (0: the end). Returns where it stopped.
static const char *fill(Compiler *c, Text *out, const char *t, char stop, const GraphNode *n, const GraphNodeDef *d, const Value *in) {
    while (*t && *t != stop) {
        if (*t == '%' && t[1] == '#') { putf(out, "%d", n->id); t += 2; continue; }
        if (*t == '%' || *t == '$') {
            char name[24];
            size_t k = 0;
            const char *p = t + 1;
            while ((isalnum((unsigned char)*p) || *p == '_') && k < sizeof name - 1) name[k++] = *p++;
            name[k] = 0;
            if (*t == '%') {
                for (int i = 0; i < d->pin_count; i++) if (!d->pins[i].output && strcmp(d->pins[i].name, name) == 0) puts_(out, in[i].text);
            } else {
                const char *v = Graph_Prop(n, name);
                bool ok = strlen(v) == 1 && *v >= '1' && *v <= '4';            // a slot
                if (strcmp(name, "map") == 0) ok = ok || strcmp(v, "albedo") == 0 || strcmp(v, "roughness") == 0;
                if (!ok) fail(c, strcmp(name, "map") == 0 ? "node %d: map is 1 to 4, albedo or roughness, not '%s'" : "node %d: slot is 1 to 4, not '%s'", n->id, v);
                puts_(out, v);
            }
            t = p;
            continue;
        }
        put(out, t++, 1);
    }
    return t;
}

static void write_node(Compiler *c, int index) {
    if (c->failed) return;
    const GraphNode *n = &c->g->nodes[index];
    NodeState *st = &c->at[index];
    if (st->state == DONE) return;
    if (st->state == OPEN) { fail(c, "node %d: its result goes round into itself", n->id); return; }
    st->state = OPEN;
    GraphNodeDef d;
    const char *t = GraphNode_ShaderTemplate(n->type);
    if (!t || !Graph_FindDef(GRAPH_SHADER, n->type, &d)) { fail(c, "node %d: unknown node type '%s'", n->id, n->type); return; }
    if (c->vertex && (strstr(t, "SG_TEX") || strstr(t, "sg_eye") || strstr(t, "sg_behind"))) {
        fail(c, "node %d: %s cannot be used to move the surface (offset)", n->id, d.title);
        return;
    }
    Value in[GRAPH_MAX_PINS] = { 0 };
    char any = 'n';                                       // the widest of the inputs that take anything
    for (int i = 0; i < d.pin_count; i++) {
        if (d.pins[i].output) continue;
        in[i] = input(c, n, &d.pins[i]);
        if (c->failed) return;
        if (d.pins[i].kind != 'a') in[i] = convert(in[i], d.pins[i].kind);
        else if (width(in[i].kind) > width(any)) any = in[i].kind;
    }
    Text *out = &c->body;
    if (strcmp(t, "#code") == 0) {
        const char *code = Graph_Prop(n, "code");
        if (!code[0] || strpbrk(code, ";{}#\\\"'")) { fail(c, "node %d: the expression has to be one formula, like a * sin(b) + c", n->id); return; }
        putf(out, "    float3 n%d_r; {", n->id);
        for (int i = 0; i < d.pin_count; i++) if (!d.pins[i].output) putf(out, " %s %s = %s;", type_of(in[i].kind), d.pins[i].name, in[i].text);
        putf(out, " n%d_r = float3(1.0, 1.0, 1.0) * (%s); }\n    float n%d_x = n%d_r.x;\n", n->id, code, n->id, n->id);
        for (int i = 0; i < d.pin_count; i++) if (d.pins[i].output) st->kind[i] = d.pins[i].kind;
    } else if (strcmp(t, "#value") == 0) {
        float v[4] = { 0 };
        const char *typed = Graph_Prop(n, "value");
        int count = read_numbers(typed, v);
        if (!count) { fail(c, "node %d: '%s' is not a value (a number, 0.2, 0.5, 1 or #ff8800)", n->id, typed); return; }
        for (int i = 0; i < d.pin_count; i++) {
            st->kind[i] = d.pins[i].kind;
            Value r = convert(literal(v, count), d.pins[i].kind);
            putf(out, "    %s n%d_%s = %s;\n", type_of(d.pins[i].kind), n->id, d.pins[i].name, r.text);
        }
    } else {
        for (int i = 0; i < d.pin_count; i++) if (!d.pins[i].output && d.pins[i].kind == 'a') in[i] = convert(in[i], any);
        if (strchr(t, '~')) {
            puts_(out, "    ");
            t = fill(c, out, t, '~', n, &d, in) + 1;
            puts_(out, "\n");
        }
        for (int i = 0; i < d.pin_count; i++) {
            if (!d.pins[i].output) continue;
            st->kind[i] = d.pins[i].kind == 'a' ? any : d.pins[i].kind;
            putf(out, "    %s n%d_%s = ", type_of(st->kind[i]), n->id, d.pins[i].name);
            t = fill(c, out, t, '|', n, &d, in);
            if (*t) t++;
            puts_(out, ";\n");
        }
    }
    st->state = DONE;
}

// ---------- What is around the nodes ----------

static const char WORDS[] =          // HLSL's words in GLSL
    "#define float2 vec2\n#define float3 vec3\n#define float4 vec4\n#define float4x4 mat4\n#define lerp mix\n#define frac fract\n#define saturate(x) clamp(x, 0.0, 1.0)\n"
    "#define ddx dFdx\n#define ddy dFdy\n#define mul(m, v) ((m) * (v))\n#define sg_angle(y, x) atan(y, (x) == 0.0 ? 0.000001 : (x))\n";

static const char LIBRARY[] =
    "float sg_hash(float3 p) { p = frac(p * float3(0.1031, 0.1030, 0.0973)); p += dot(p, p.yzx + 33.33); return frac((p.x + p.y) * p.z); }\n"
    "float sg_noise(float3 p) {\n"
    "    float3 i = floor(p), f = p - i; f = f * f * (3.0 - 2.0 * f);\n"
    "    float a = lerp(lerp(sg_hash(i), sg_hash(i + float3(1.0, 0.0, 0.0)), f.x), lerp(sg_hash(i + float3(0.0, 1.0, 0.0)), sg_hash(i + float3(1.0, 1.0, 0.0)), f.x), f.y);\n"
    "    float b = lerp(lerp(sg_hash(i + float3(0.0, 0.0, 1.0)), sg_hash(i + float3(1.0, 0.0, 1.0)), f.x), lerp(sg_hash(i + float3(0.0, 1.0, 1.0)), sg_hash(i + float3(1.0, 1.0, 1.0)), f.x), f.y);\n"
    "    return lerp(a, b, f.z);\n"
    "}\n"
    "float sg_fbm(float3 p, float detail) {\n"
    "    float sum = 0.0, all = 0.0, w = 1.0;\n"
    "    for (int i = 0; i < 8; i++) { if (float(i) >= max(detail, 1.0)) break; sum += sg_noise(p) * w; all += w; w *= 0.5; p = p * 2.03 + 17.1; }\n"
    "    return sum / all;\n"
    "}\n"
    // The distance to the nearest point, how much nearer it is than the next (0 on the borders), and a number of its cell's own
    "float3 sg_cells(float3 p) {\n"
    "    float3 c = floor(p); float best = 9.0, next = 9.0, id = 0.0;\n"
    "    for (int z = -1; z <= 1; z++) for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {\n"
    "        float3 q = c + float3(float(x), float(y), float(z)); float h = sg_hash(q);\n"
    "        float d = length(q + float3(h, sg_hash(q + 31.7), sg_hash(q + 73.1)) - p);\n"
    "        if (d < best) { next = best; best = d; id = h; } else if (d < next) next = d;\n"
    "    }\n"
    "    return float3(best, next - best, id);\n"
    "}\n";

static const char UNIFORMS_GL[] =
    "uniform vec4 userParam0; uniform vec4 userParam1; uniform vec4 userParam2; uniform vec4 userParam3; uniform float userTime;\n";
static const char UNIFORMS_HL[] = "float4 userParam0; float4 userParam1; float4 userParam2; float4 userParam3; float userTime;";
static const char SLOTS[] =
    "#define SG_PARAM_1 userParam0\n#define SG_PARAM_2 userParam1\n#define SG_PARAM_3 userParam2\n#define SG_PARAM_4 userParam3\n";

static const char VERTEX_GL[] =
    "#version 330\n//@instance\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal; in vec4 vertexColor;\n"
    "out vec2 uv; out vec3 normal; out vec4 color; out vec3 world; out vec3 origin; out vec3 local;\n";
static const char VERTEX_GL_MAIN[] =
    "void main() {\n"
    "    vec4 clip; sg_vertex(eb_instance(), eb_viewproj(), vertexPosition, vertexTexCoord, vertexNormal, vertexColor, uv, normal, color, world, origin, local, clip);\n"
    "    gl_Position = clip;\n"
    "}\n";
static const char VERTEX_HL[] =
    "//@instance\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float3 vertexNormal : NORMAL; float4 vertexColor : COLOR0; float4 vertexTangent : TANGENT; uint iid : SV_InstanceID; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float3 normal : TEXCOORD1; float4 color : COLOR0; float3 world : TEXCOORD2; float3 origin : TEXCOORD3; float3 local : TEXCOORD4; float deep : TEXCOORD5; float4 pos : SV_Position; };\n"
    "#define sg_angle(y, x) atan2(y, (x) == 0.0 ? 0.000001 : (x))\n";
static const char VERTEX_HL_MAIN[] =
    "vs_out main(vs_in i) {\n"
    "    vs_out o; sg_vertex(eb_instance(i.iid, i.vertexTangent), eb_viewproj(), i.vertexPosition, i.vertexTexCoord, i.vertexNormal, i.vertexColor, o.uv, o.normal, o.color, o.world, o.origin, o.local, o.pos);\n"
    "    o.deep = o.pos.w;\n"
    "    return o;\n"
    "}\n";
static const char VERTEX_HEAD[] =
    "void sg_vertex(float4x4 m, float4x4 vp, float3 p, float2 sg_uv, float3 n, float4 sg_color,\n"
    "               out float2 o_uv, out float3 o_normal, out float4 o_color, out float3 o_world, out float3 o_origin, out float3 o_local, out float4 o_clip) {\n"
    "    float3 sg_local = p, sg_P = mul(m, float4(p, 1.0)).xyz, sg_origin = mul(m, float4(0.0, 0.0, 0.0, 1.0)).xyz;\n"
    "    float3 a = mul(m, float4(1.0, 0.0, 0.0, 0.0)).xyz, b = mul(m, float4(0.0, 1.0, 0.0, 0.0)).xyz, c = mul(m, float4(0.0, 0.0, 1.0, 0.0)).xyz;\n"
    "    float3 sg_N = (cross(b, c) * n.x + cross(c, a) * n.y + cross(a, b) * n.z) * (dot(a, cross(b, c)) < 0.0 ? -1.0 : 1.0);\n"   // right for uneven scaling and mirroring too
    "    sg_N = sg_N / max(length(sg_N), 1e-20);\n";

static const char FRAGMENT_GL[] =
    "#version 330\n"
    "in vec2 uv; in vec3 normal; in vec4 color; in vec3 world; in vec3 origin; in vec3 local;\n"
    "uniform vec4 colDiffuse; uniform sampler2D texture0; uniform sampler2D texture1;\n"
    "uniform sampler2D userMap0; uniform sampler2D userMap1; uniform sampler2D userMap2; uniform sampler2D userMap3;\n"
    "out vec4 finalColor;\n";
static const char TEXTURES_GL[] =
    "#define SG_TEX_albedo(at) texture(texture0, at)\n#define SG_TEX_roughness(at) texture(texture1, at)\n"
    "#define SG_TEX_1(at) texture(userMap0, at)\n#define SG_TEX_2(at) texture(userMap1, at)\n#define SG_TEX_3(at) texture(userMap2, at)\n#define SG_TEX_4(at) texture(userMap3, at)\n";
static const char FRAGMENT_HL[] =
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "Texture2D texture1 : register(t1); SamplerState texture1_smp : register(s1);\n"
    "Texture2D userMap0 : register(t2); SamplerState userMap0_smp : register(s2);\n"
    "Texture2D userMap1 : register(t3); SamplerState userMap1_smp : register(s3);\n"
    "Texture2D userMap2 : register(t4); SamplerState userMap2_smp : register(s4);\n"
    "Texture2D userMap3 : register(t5); SamplerState userMap3_smp : register(s5);\n"
    "struct ps_in { float2 uv : TEXCOORD0; float3 normal : TEXCOORD1; float4 color : COLOR0; float3 world : TEXCOORD2; float3 origin : TEXCOORD3; float3 local : TEXCOORD4; float deep : TEXCOORD5; float4 pos : SV_Position; };\n"
    "#define sg_angle(y, x) atan2(y, (x) == 0.0 ? 0.000001 : (x))\n";
static const char TEXTURES_HL[] =
    "#define SG_TEX_albedo(at) texture0.Sample(texture0_smp, at)\n#define SG_TEX_roughness(at) texture1.Sample(texture1_smp, at)\n"
    "#define SG_TEX_1(at) userMap0.Sample(userMap0_smp, at)\n#define SG_TEX_2(at) userMap1.Sample(userMap1_smp, at)\n"
    "#define SG_TEX_3(at) userMap2.Sample(userMap2_smp, at)\n#define SG_TEX_4(at) userMap3.Sample(userMap3_smp, at)\n";

// What is behind a see-through thing (only for graphs that ask): sg_at is this pixel in the picture, sg_deep how far the surface is
static const char BEHIND_GL[] =
    "uniform sampler2D sceneMap; vec2 sg_at; float sg_deep;\n"
    "vec4 sg_behind(vec2 at) { vec4 c = textureLod(sceneMap, at, 0.0); if (c.a < sg_deep) c = textureLod(sceneMap, sg_at, 0.0); return c; }\n"
    "#define SG_HERE sg_at = gl_FragCoord.xy / vec2(textureSize(sceneMap, 0)); sg_deep = 1.0 / gl_FragCoord.w;\n";
static const char BEHIND_HL[] =
    "Texture2D sceneMap : register(t6); SamplerState sceneMap_smp : register(s6); static float2 sg_at; static float sg_deep;\n"
    "float4 sg_behind(float2 at) { float4 c = sceneMap.SampleLevel(sceneMap_smp, at, 0); if (c.a < sg_deep) c = sceneMap.SampleLevel(sceneMap_smp, sg_at, 0); return c; }\n"
    "float2 sg_scene_size() { float w, h; sceneMap.GetDimensions(w, h); return float2(w, h); }\n"
    "#define SG_HERE sg_at = i.pos.xy / sg_scene_size(); sg_deep = i.deep;\n";

static const char SURFACE_HEAD[] =
    "float4 sg_surface(float2 sg_uv, float3 sg_N, float4 sg_color, float3 sg_P, float3 sg_origin, float3 sg_local) {\n"
    "    float3 sg_eye = ebView.xyz, dp1 = ddx(sg_P), dp2 = ddy(sg_P), face = cross(dp1, dp2);\n"
    "    face = dot(face, sg_eye - sg_P) < 0.0 ? -face : face;\n"
    "    sg_N = normalize(sg_N); if (dot(sg_N, face) < 0.0) sg_N = -sg_N;\n";           // the back of a two-sided thing
static const char SURFACE_TAIL[] =
    "    float4 c = float4(albedo, opacity) * colDiffuse;\n"
    "    if (c.a < cutoff) discard;\n"
    "    float3 N = sg_N, p2 = cross(dp2, N), p1 = cross(N, dp1); float det = dot(dp1, p2);\n"
    "    float2 du1 = ddx(sg_uv), du2 = ddy(sg_uv);\n"
    "    if (abs(normal_.x) + abs(normal_.y) > 0.00001) {\n"                             // a normal map: which way u and v run, from how they change over the screen
    "        float3 T = p2 * du1.x + p1 * du2.x, B = p2 * du1.y + p1 * du2.y; float m = max(dot(T, T), dot(B, B));\n"
    "        if (m > 1e-20) { float k = (det < 0.0 ? -1.0 : 1.0) / sqrt(m); N = normalize(T * (k * normal_.x) - B * (k * normal_.y) + N * max(normal_.z, 0.001)); }\n"
    "    }\n"
    "    float3 slope = p2 * ddx(bump) + p1 * ddy(bump);\n"                              // a height, in metres
    "    if (dot(slope, slope) > 0.0) N = normalize(N * abs(det) - slope * (det < 0.0 ? -1.0 : 1.0));\n";

char *Graph_CompileShader(const Graph *g, bool hlsl, char *err, size_t err_size) {
    if (err && err_size) err[0] = 0;
    Compiler c = { .g = g, .err = err, .err_size = err_size };
    int out = -1;
    for (int i = 0; i < g->node_count && out < 0; i++) if (strcmp(g->nodes[i].type, "out.surface") == 0) out = i;
    if (out < 0) { fail(&c, "the graph has no Surface node"); return NULL; }
    const GraphNode *n = &g->nodes[out];
    GraphNodeDef d;
    if (!Graph_FindDef(GRAPH_SHADER, n->type, &d)) return NULL;
    bool lit = strcmp(Graph_Prop(n, "lit"), "no") != 0;
    Text vs = { 0 }, fs = { 0 };

    puts_(&vs, "//@vertex\n");
    if (hlsl) { puts_(&vs, VERTEX_HL); putf(&vs, "cbuffer sg_vs : register(b0) { %s };\n", UNIFORMS_HL); }
    else { puts_(&vs, VERTEX_GL); puts_(&vs, UNIFORMS_GL); puts_(&vs, WORDS); }
    puts_(&vs, SLOTS);
    puts_(&vs, LIBRARY);
    puts_(&vs, VERTEX_HEAD);
    c.vertex = true;
    c.at = calloc((size_t)g->node_count, sizeof *c.at);
    Value offset = { "float3(0.0, 0.0, 0.0)", '3' };
    if (c.at) { c.at[out].state = OPEN; offset = convert(input(&c, n, Graph_DefPin(&d, "offset")), '3'); }
    if (c.body.s) puts_(&vs, c.body.s);
    putf(&vs, "    sg_P = sg_P + %s;\n    o_uv = sg_uv; o_normal = sg_N; o_color = sg_color; o_world = sg_P; o_origin = sg_origin; o_local = sg_local;\n"
              "    o_clip = mul(vp, float4(sg_P, 1.0));\n}\n", offset.text);
    puts_(&vs, hlsl ? VERTEX_HL_MAIN : VERTEX_GL_MAIN);
    free(c.at);

    puts_(&fs, "//@fragment\n");
    if (hlsl) { putf(&fs, "cbuffer sg_fs : register(b0) { float4 colDiffuse; %s };\n", UNIFORMS_HL); puts_(&fs, FRAGMENT_HL); }
    else { puts_(&fs, FRAGMENT_GL); puts_(&fs, UNIFORMS_GL); }
    puts_(&fs, "//@lighting\n");
    if (!hlsl) puts_(&fs, WORDS);
    puts_(&fs, hlsl ? TEXTURES_HL : TEXTURES_GL);
    puts_(&fs, SLOTS);
    puts_(&fs, LIBRARY);
    bool behind = false;
    for (int i = 0; i < g->node_count; i++) if (strcmp(g->nodes[i].type, "scene.behind") == 0) behind = true;
    if (behind) puts_(&fs, hlsl ? BEHIND_HL : BEHIND_GL);
    puts_(&fs, SURFACE_HEAD);
    c.vertex = false;
    c.body.n = 0;
    if (c.body.s) c.body.s[0] = 0;
    c.at = calloc((size_t)g->node_count, sizeof *c.at);
    if (c.at) {
        c.at[out].state = OPEN;
        Text ends = { 0 };
        for (int i = 0; i < d.pin_count && !c.failed; i++) {
            if (d.pins[i].output || strcmp(d.pins[i].name, "offset") == 0) continue;
            Value v = convert(input(&c, n, &d.pins[i]), d.pins[i].kind);
            putf(&ends, "    %s %s%s = %s;\n", type_of(d.pins[i].kind), d.pins[i].name, strcmp(d.pins[i].name, "normal") == 0 ? "_" : "", v.text);
        }
        if (c.body.s) puts_(&fs, c.body.s);
        if (ends.s) puts_(&fs, ends.s);
        free(ends.s);
    }
    free(c.at);
    puts_(&fs, SURFACE_TAIL);
    puts_(&fs, lit ? "    eb_set_skin(saturate(subsurface), subsurface_color, subsurface_radius, sg_N, sg_P);\n    float3 o = eb_lit_full(c.rgb, saturate(metallic), clamp(roughness, 0.02, 1.0), N, sg_P, saturate(occlusion), float3(coat, coat_roughness, translucency), sg_N);\n"
                   : "    float3 o = c.rgb;\n");
    puts_(&fs, "    return float4(eb_fog(o + emission, sg_P), cutoff > 0.0 ? 1.0 : c.a);\n}\n");
    putf(&fs, hlsl ? "float4 main(ps_in i) : SV_Target0 { %s return sg_surface(i.uv, i.normal, i.color, i.world, i.origin, i.local); }\n"
                   : "void main() { %s finalColor = sg_surface(uv, normal, color, world, origin, local); }\n", behind ? "SG_HERE" : "");
    free(c.body.s);
    if (vs.s && fs.s) puts_(&vs, fs.s);
    free(fs.s);
    if (c.failed) { free(vs.s); return NULL; }
    return vs.s;
}

void Graph_ShaderSlots(const Graph *g, GraphShaderSlots *out) {
    memset(out, 0, sizeof *out);
    for (int i = 0; i < g->node_count; i++) {
        const GraphNode *n = &g->nodes[i];
        bool values = strcmp(n->type, "mat.values") == 0;
        const char *slot = Graph_Prop(n, values ? "slot" : "map");
        if (strncmp(n->type, "mat.", 4) != 0 || slot[0] < '1' || slot[0] > '4' || slot[1]) continue;
        int k = slot[0] - '1';
        if (values) {
            if (out->param[k].used) continue;                        // the first node of a slot speaks for it
            out->param[k].used = true;
            snprintf(out->param[k].name, sizeof out->param[k].name, "%.31s", Graph_Prop(n, "name"));
            float v[4] = { 0 };
            int count = read_numbers(Graph_Prop(n, "value"), v);
            if (count == 1) v[1] = v[2] = v[3] = v[0];
            else if (count == 3) v[3] = 1;
            memcpy(out->param[k].value, v, sizeof v);
        } else {
            if (out->map[k].used && (out->map[k].file[0] || !Graph_Prop(n, "file")[0])) continue;
            out->map[k].used = true;
            snprintf(out->map[k].name, sizeof out->map[k].name, "%.31s", Graph_Prop(n, "name"));
            snprintf(out->map[k].file, sizeof out->map[k].file, "%s", Graph_Prop(n, "file"));
        }
    }
}
