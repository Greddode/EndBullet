// Direct3D 11 builds only: the HLSL of the lit model shader, the terrain shader (standard and with a surface function)
// and the //@instance variants of a material shader is compiled with Microsoft's own compiler (d3dcompiler_47.dll),
// which needs no GPU. Other builds have no HLSL: the test has nothing to do there.
#include "test.h"
#if defined(RLC_HLSL) && defined(_WIN32)
#include <windows.h>
#include "engine/graph.h"
extern const char *const LIGHTING_FS;      // (lighting_internal.h's raylib does not go with windows.h)
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

const char *scene_model_vs_source(void);
char *scene_model_fs_source(void);
char *terrain_fs_source(const char *surface_code);
const char *terrain_vs_source(void);
const char *MaterialShader_InstanceText(bool many);

typedef struct ID3DBlob ID3DBlob;
typedef struct { HRESULT (WINAPI *QueryInterface)(void *, const GUID *, void **); ULONG (WINAPI *AddRef)(void *); ULONG (WINAPI *Release)(void *);
                 void *(WINAPI *GetBufferPointer)(void *); SIZE_T (WINAPI *GetBufferSize)(void *); } BlobVtbl;
struct ID3DBlob { const BlobVtbl *v; };
typedef HRESULT (WINAPI *CompileFn)(LPCVOID, SIZE_T, LPCSTR, const void *, void *, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **);
static CompileFn compile_fn;

static bool compiles(const char *text, const char *target, const char *what) {
    ID3DBlob *code = NULL, *err = NULL;
    HRESULT hr = compile_fn(text, strlen(text), what, NULL, NULL, "main", target, 0, 0, &code, &err);
    if (FAILED(hr)) printf("    %s (%s) does not compile:\n%s\n", what, target, err ? (const char *)err->v->GetBufferPointer(err) : "?");
    if (code) code->v->Release(code);
    if (err) err->v->Release(err);
    return SUCCEEDED(hr);
}

TEST(model_shader) {
    char *fs = scene_model_fs_source();
    CHECK(compiles(scene_model_vs_source(), "vs_5_0", "model vertex"));
    CHECK(compiles(fs, "ps_5_0", "model fragment"));
    free(fs);
}

const char *environment_vs_source(void);
const char *environment_fs_source(void);
TEST(environment_shader) {
    CHECK(compiles(environment_vs_source(), "vs_5_0", "sky and probes vertex"));
    CHECK(compiles(environment_fs_source(), "ps_5_0", "sky and probes fragment"));
}

const char *clouds_vs_source(void), *clouds_fs_source(void);
TEST(cloud_shaders) {
    CHECK(compiles(clouds_vs_source(), "vs_5_0", "clouds vertex"));
    CHECK(compiles(clouds_fs_source(), "ps_5_0", "clouds fragment"));
}

const char *water_vs_source(void);
char *water_fs_source(void);
TEST(water_shader) {
    CHECK(compiles(water_vs_source(), "vs_5_0", "water vertex"));
    char *fs = water_fs_source();
    CHECK(compiles(fs, "ps_5_0", "water fragment"));
    free(fs);
}

const char *decal_vs_source(void);
char *decal_fs_source(void);
TEST(decal_shader) {
    CHECK(compiles(decal_vs_source(), "vs_5_0", "decal vertex"));
    char *fs = decal_fs_source();
    CHECK(compiles(fs, "ps_5_0", "decal fragment"));
    free(fs);
}

const char *mist_vs_source(void);
char *mist_fs_source(void);
TEST(mist_shader) {
    CHECK(compiles(mist_vs_source(), "vs_5_0", "mist vertex"));
    char *fs = mist_fs_source();
    CHECK(compiles(fs, "ps_5_0", "mist fragment"));
    free(fs);
}

const char *scene_copies_vs_source(void), *scene_cut_depth_vs_source(bool local), *scene_cut_depth_fs_source(void);
const char *cards_vs_source(void), *cards_bake_vs_source(void), *cards_bake_fs_source(void), *grass_vs_source(void);
char *cards_fs_source(void), *grass_fs_source(void);
TEST(foliage_shaders) {
    CHECK(compiles(scene_copies_vs_source(), "vs_5_0", "copies vertex"));
    CHECK(compiles(scene_cut_depth_vs_source(false), "vs_5_0", "cut-out depth vertex, sun"));
    CHECK(compiles(scene_cut_depth_vs_source(true), "vs_5_0", "cut-out depth vertex, lamps"));
    CHECK(compiles(scene_cut_depth_fs_source(), "ps_5_0", "cut-out depth fragment"));
    CHECK(compiles(cards_bake_vs_source(), "vs_5_0", "far-away pictures vertex, making them"));
    CHECK(compiles(cards_bake_fs_source(), "ps_5_0", "far-away pictures fragment, making them"));
    CHECK(compiles(cards_vs_source(), "vs_5_0", "far-away pictures vertex"));
    char *fs = cards_fs_source();
    CHECK(compiles(fs, "ps_5_0", "far-away pictures fragment"));
    free(fs);
    CHECK(compiles(grass_vs_source(), "vs_5_0", "grass vertex"));
    fs = grass_fs_source();
    CHECK(compiles(fs, "ps_5_0", "grass fragment"));
    free(fs);
}

TEST(terrain_shader) {
    CHECK(compiles(terrain_vs_source(), "vs_5_0", "terrain vertex"));
    char *fs = terrain_fs_source(NULL);
    CHECK(compiles(fs, "ps_5_0", "terrain fragment, standard"));
    free(fs);
    fs = terrain_fs_source(
        "void terrain_surface(inout float3 albedo, inout float3 N, inout float rough, float3 P, float4 splat, float2 uv) {\n"
        "    float up = smoothstep(userParam0.x, 1.0, N.y);\n"
        "    albedo = lerp(albedo, userMap0.SampleLevel(userMap0_smp, uv, 0).rgb, up * (0.5 + 0.5 * sin(userTime)));\n"
        "    rough = lerp(rough, 0.4, up);\n}\n");
    CHECK(compiles(fs, "ps_5_0", "terrain fragment, with a surface function"));
    free(fs);
}

TEST(instanced_material_shader) {
    static const char *const body =
        "struct vs_in { float3 vertexPosition : POSITION; float4 vertexTangent : TANGENT; uint iid : SV_InstanceID; };\n"
        "struct vs_out { float3 world : TEXCOORD0; float4 pos : SV_Position; };\n"
        "vs_out main(vs_in i) { vs_out o; float4x4 m = eb_instance(i.iid, i.vertexTangent);\n"
        "    float4 w = mul(m, float4(i.vertexPosition, 1.0)); o.world = w.xyz; o.pos = mul(eb_viewproj(), w); return o; }\n";
    for (int many = 0; many < 2; many++) {
        char text[2048];
        snprintf(text, sizeof text, "%s%s", MaterialShader_InstanceText(many != 0), body);
        CHECK(compiles(text, "vs_5_0", many ? "material vertex, many copies" : "material vertex, one copy"));
    }
}

// Every shader node, a dozen to a shader (each compile takes a second or so)
TEST(shader_graphs) {
    int count = Graph_DefCount(GRAPH_SHADER);
    for (int first = 0; first < count; first += 12) {
        Graph *g = Graph_New(GRAPH_SHADER);
        int out = Graph_AddNode(g, "out.surface", 0, 0), sum = Graph_AddNode(g, "math.add", 0, 0);
        Graph_Connect(g, sum, "r", out, "albedo");
        for (int i = first; i < first + 12 && i < count; i++) {
            GraphNodeDef d;
            Graph_DefAt(GRAPH_SHADER, i, &d);
            if (strcmp(d.type, "out.surface") == 0) continue;
            int n = Graph_AddNode(g, d.type, 0, 0);
            for (int p = 0; p < d.pin_count; p++) {
                if (!d.pins[p].output) continue;
                int next = Graph_AddNode(g, "math.add", 0, 0);              // all outputs added up, so none is left out
                CHECK(Graph_Connect(g, n, d.pins[p].name, sum, "a") && Graph_Connect(g, next, "r", sum, "b"));
                sum = next;
            }
        }
        char err[200], *text = Graph_CompileShader(g, true, err, sizeof err);
        CHECK(text != NULL);
        if (text) {
            char *fs = strstr(text, "//@fragment"), *mark = strstr(text, "//@lighting");
            const char *lit = LIGHTING_FS;
            size_t size = strlen(text) + strlen(lit) + 1024;
            char *whole = malloc(size), *vert = malloc(size), what[40];
            snprintf(what, sizeof what, "shader nodes from %d", first);
            *mark = 0;
            snprintf(whole, size, "%s%s%s", fs, lit, mark + strlen("//@lighting"));
            *fs = 0;
            char *inst = strstr(text, "//@instance");
            *inst = 0;
            snprintf(vert, size, "%s%s", MaterialShader_InstanceText(true), inst + strlen("//@instance"));
            CHECK(compiles(whole, "ps_5_0", what));
            if (first == 0) CHECK(compiles(vert, "vs_5_0", what));
            free(whole); free(vert); free(text);
        }
        Graph_Free(g);
    }
}

int main(void) {
    HMODULE dll = LoadLibraryA("d3dcompiler_47.dll");
    if (!dll) { printf("d3dcompiler_47.dll not found: skipped\n"); return 0; }
    compile_fn = (CompileFn)(void *)GetProcAddress(dll, "D3DCompile");
    CHECK(compile_fn != NULL);
    if (compile_fn) { RUN(model_shader); RUN(environment_shader); RUN(cloud_shaders); RUN(water_shader); RUN(decal_shader); RUN(mist_shader); RUN(foliage_shaders); RUN(terrain_shader); RUN(instanced_material_shader); RUN(shader_graphs); }
    return TEST_RESULT();
}
#else
int main(void) { printf("not a Direct3D 11 build: nothing to compile\n"); test_checks++; (void)test_current; return TEST_RESULT(); }
#endif
