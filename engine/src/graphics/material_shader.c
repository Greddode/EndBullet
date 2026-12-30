// Materials with a shader of their own (material_shader.h)
#include "graphics/material_shader.h"
#include "engine/graph.h"
#include "engine/material.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include <raylib.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(RLC_HLSL)
    #define SHADER_EXT ".hlsl"
    #define IS_HLSL true
#else
    #define SHADER_EXT ".glsl"
    #define IS_HLSL false
#endif

#define MAX_SHADERS 32

// What //@instance becomes in a vertex section. HLSL: the shader's vs_in has `float4 vertexTangent : TANGENT; uint iid : SV_InstanceID;`
// and calls eb_instance(i.iid, i.vertexTangent)
#if defined(RLC_HLSL)
    #define INSTANCE_ONE \
        "cbuffer eb_single : register(b4) { float4x4 matModel; float4x4 matView; float4x4 matProjection; };\n" \
        "float4x4 eb_instance(uint iid, float4 tangent) { return matModel; }\n" \
        "float4x4 eb_viewproj() { return mul(matProjection, matView); }\n"
    #define INSTANCE_MANY \
        "cbuffer eb_many : register(b4) { float4x4 instModel[128]; float4x4 matView; float4x4 matProjection; };\n" \
        "float4x4 eb_instance(uint iid, float4 tangent) { float4x4 m = instModel[iid]; m[3][3] += step(1e30, abs(tangent.w)); return m; }\n" \
        "float4x4 eb_viewproj() { return mul(matProjection, matView); }\n"
#else
    #define INSTANCE_ONE \
        "uniform mat4 matModel; uniform mat4 matView; uniform mat4 matProjection;\n" \
        "mat4 eb_instance() { return matModel; }\nmat4 eb_viewproj() { return matProjection * matView; }\n"
    #define INSTANCE_MANY \
        "uniform mat4 instModel[128]; uniform mat4 matView; uniform mat4 matProjection; in vec4 vertexTangent;\n" \
        "mat4 eb_instance() { mat4 m = instModel[gl_InstanceID]; m[3][3] += step(1e30, abs(vertexTangent.w)); return m; }\n" \
        "mat4 eb_viewproj() { return matProjection * matView; }\n"
#endif

typedef struct {
    char full[1024];
    long mtime;
    double checked;
    bool failed;
    MaterialShader s, inst;       // inst.sh.id == 0: no instanced variant
} Entry;

static Entry entries[MAX_SHADERS];
static int   n_entries;

static char *replace_first(const char *text, const char *marker, const char *with) {
    const char *at = strstr(text, marker);
    size_t tl = strlen(text), ml = strlen(marker), wl = strlen(with);
    char *out = malloc(tl - (at ? ml : 0) + (at ? wl : 0) + 1);
    if (!out) return NULL;
    if (!at) { memcpy(out, text, tl + 1); return out; }
    size_t head = (size_t)(at - text);
    memcpy(out, text, head);
    memcpy(out + head, with, wl);
    memcpy(out + head + wl, at + ml, tl - head - ml + 1);
    return out;
}

// The text after the line starting with marker, up to the next "//@" line (or the end)
static char *section(const char *text, const char *marker) {
    const char *at = strstr(text, marker);
    while (at && at != text && at[-1] != '\n') at = strstr(at + 1, marker);
    if (!at) return NULL;
    at = strchr(at, '\n');
    at = at ? at + 1 : text + strlen(text);
    const char *end = at;
    for (;;) {
        const char *next = strstr(end, "//@");
        if (!next) { end = at + strlen(at); break; }
        if (next == at || next[-1] == '\n') {
            const char *m = next + 3;
            if (!strncmp(m, "vertex", 6) || !strncmp(m, "fragment", 8)) { end = next; break; }
        }
        end = next + 3;
    }
    size_t n = (size_t)(end - at);
    char *out = malloc(n + 1);
    if (!out) return NULL;
    memcpy(out, at, n);
    out[n] = 0;
    return out;
}

static void locate(MaterialShader *s) {
    RenderShader sh = s->sh;
    s->models = Render_ShaderLocation(sh, "instModel");
    char name[24];
    for (int i = 0; i < 4; i++) {
        snprintf(name, sizeof name, "userParam%d", i);
        s->param[i] = Render_ShaderLocation(sh, name);
        snprintf(name, sizeof name, "userMap%d", i);
        int loc = Render_ShaderLocation(sh, name);
        s->tex_map[i] = loc >= RENDER_IMAGE_LOC ? loc - RENDER_IMAGE_LOC : -1;
    }
    s->time = Render_ShaderLocation(sh, "userTime");
    int a = Render_ShaderLocation(sh, "texture0"), r = Render_ShaderLocation(sh, "texture1");
    int behind = Render_ShaderLocation(sh, "sceneMap");
    s->tex_scene = behind >= RENDER_IMAGE_LOC ? behind - RENDER_IMAGE_LOC : -1;
    s->tex_albedo = a >= RENDER_IMAGE_LOC ? a - RENDER_IMAGE_LOC : -1;
    s->tex_rough = r >= RENDER_IMAGE_LOC ? r - RENDER_IMAGE_LOC : -1;
    Lighting_Locate(sh, &s->locs);
}

static void drop(Entry *e) {
    if (e->s.sh.id) Render_FreeShader(e->s.sh);
    if (e->inst.sh.id) Render_FreeShader(e->inst.sh);
    memset(&e->s, 0, sizeof e->s);
    memset(&e->inst, 0, sizeof e->inst);
}

// The two sections of a shader file as shaders; what was there stays if the text does not build
static bool build_text(Entry *e, const char *text) {
    RenderShader one_sh = { 0 }, many_sh = { 0 };
    char *vs = section(text, "//@vertex"), *fs = section(text, "//@fragment");
    if (!vs || !fs) Log_Warning("Material shader: %s needs a //@vertex and a //@fragment section", e->full);
    else {
        char *full_fs = replace_first(fs, "//@lighting", LIGHTING_FS);       // the engine's lights, if asked for
        // //@instance: the vertex section asks for eb_instance() (the copy's matrix) and eb_viewproj. One text, two builds:
        // one for a single draw, one for many copies (instModel[gl_InstanceID]; the unused-looking tangent keeps the
        // draw instanced, see render_draw.c)
        if (full_fs && strstr(vs, "//@instance")) {
            char *one = replace_first(vs, "//@instance", INSTANCE_ONE);
            char *many = replace_first(vs, "//@instance", INSTANCE_MANY);
            if (one && many) {
                one_sh = Render_LoadShader(one, full_fs);
                if (one_sh.id) many_sh = Render_LoadShader(many, full_fs);
                if (one_sh.id && !many_sh.id) Log_Warning("Material shader: %s did not build for many copies", e->full);
            }
            free(one); free(many);
        } else if (full_fs) one_sh = Render_LoadShader(vs, full_fs);
        free(full_fs);
        if (!one_sh.id) Log_Warning("Material shader: %s did not build", e->full);
    }
    free(vs); free(fs);
    if (!one_sh.id) return false;
    drop(e);
    e->s.sh = one_sh;
    e->inst.sh = many_sh;
    locate(&e->s);
    if (many_sh.id) locate(&e->inst);
    e->failed = false;
    return true;
}

static void build(Entry *e) {
    drop(e);
    e->failed = true;
    e->mtime = VirtualFiles_ModTime(e->full);
    char *text = VirtualFiles_ReadText(e->full);
    if (!text) { Log_Warning("Material shader: cannot read %s", e->full); return; }
    if (Graph_KindOfPath(e->full) == GRAPH_SHADER) {              // a shader graph: its text is made here
        char err[200] = "";
        Graph *g = Graph_FromJson(text, GRAPH_SHADER, err, sizeof err);
        char *made = g ? Graph_CompileShader(g, IS_HLSL, err, sizeof err) : NULL;
        if (made) build_text(e, made);
        else Log_Warning("Material shader: %s: %s", e->full, err);
        free(made);
        Graph_Free(g);
    } else build_text(e, text);
    VirtualFiles_Free(text);
}

static void full_path(const char *root, const char *base, char *full, size_t size) {
    bool absolute = base[0] == '/' || base[0] == '\\' || (base[0] && base[1] == ':');
    // a path with an extension is taken as it is
    const char *dot = strrchr(base, '.'), *slash = strrchr(base, '/');
    bool has_ext = dot && (!slash || dot > slash) && (strlen(dot) <= 6 || strcmp(dot, SHADERGRAPH_EXT) == 0);
    bool bare = absolute || !root || !root[0];
    snprintf(full, size, "%s%s%s%s", bare ? "" : root, bare ? "" : "/", base, has_ext ? "" : SHADER_EXT);
}

bool Material_ShowShader(const char *root, const char *path, const char *text) {
    if (!path || !path[0]) return false;
    MaterialShader_Get(root, path);                               // makes its entry
    char full[1024];
    full_path(root, path, full, sizeof full);
    for (int i = 0; i < n_entries; i++) {
        if (strcmp(entries[i].full, full) != 0) continue;
        if (text) return build_text(&entries[i], text);
        build(&entries[i]);
        return !entries[i].failed;
    }
    return false;
}

const MaterialShader *MaterialShader_Get(const char *root, const char *base) {
    if (!base || !base[0]) return NULL;
    char full[1024];
    full_path(root, base, full, sizeof full);
    double now = GetTime();
    for (int i = 0; i < n_entries; i++) {
        if (strcmp(entries[i].full, full) != 0) continue;
        Entry *e = &entries[i];
        if (now - e->checked > 1.0) {                       // a changed file is built again (checked once a second)
            e->checked = now;
            if (VirtualFiles_ModTime(e->full) != e->mtime) build(e);
        }
        return e->failed ? NULL : &e->s;
    }
    if (n_entries >= MAX_SHADERS) return NULL;
    Entry *e = &entries[n_entries++];
    memset(e, 0, sizeof *e);
    snprintf(e->full, sizeof e->full, "%s", full);
    e->checked = now;
    build(e);
    return e->failed ? NULL : &e->s;
}

const MaterialShader *MaterialShader_GetInstanced(const char *root, const char *base) {
    const MaterialShader *s = MaterialShader_Get(root, base);
    if (!s) return NULL;
    const Entry *e = (const Entry *)((const char *)s - offsetof(Entry, s));
    return e->inst.sh.id ? &e->inst : NULL;
}

const char *MaterialShader_InstanceText(bool many) { return many ? INSTANCE_MANY : INSTANCE_ONE; }

void MaterialShader_Clear(void) {
    for (int i = 0; i < n_entries; i++) {
        if (entries[i].s.sh.id) Render_FreeShader(entries[i].s.sh);
        if (entries[i].inst.sh.id) Render_FreeShader(entries[i].inst.sh);
    }
    n_entries = 0;
}
