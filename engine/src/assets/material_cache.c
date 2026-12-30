// Materials and textures for drawing (material_cache.h)
#include "assets/material_cache.h"
#include "engine/assets.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char full[1024]; long mtime; Texture2D tex; bool tried; } TexEntry;
typedef struct { char full[1024]; char root[1024]; long mtime; LoadedMaterial lm; bool ok; } MatEntry;

static TexEntry *texs;
static int       tex_n, tex_cap;
static MatEntry *mats;
static int       mat_n, mat_cap;

static bool full_of(const char *root, const char *path, char *out, size_t size) {
    if (!path || !path[0]) return false;
    const char *rel = Asset_IsRef(path) ? Assets_Resolve(root, path) : path;
    if (!rel) return false;
    bool absolute = rel[0] == '/' || rel[0] == '\\' || (rel[0] && rel[1] == ':');
    if (absolute || !root || !root[0]) snprintf(out, size, "%s", rel);
    else snprintf(out, size, "%s/%s", root, rel);
    return true;
}

static void load_tex(TexEntry *e) {
    if (e->tex.id) UnloadTexture(e->tex);
    e->tex = (Texture2D){ 0 };
    e->mtime = VirtualFiles_ModTime(e->full);
    e->tried = true;
    if (!VirtualFiles_Exists(e->full)) return;
    e->tex = LoadTexture(e->full);
    if (!e->tex.id) { Log_Warning("Material: cannot load texture %s", e->full); return; }
    GenTextureMipmaps(&e->tex);
    SetTextureFilter(e->tex, TEXTURE_FILTER_TRILINEAR);
    SetTextureWrap(e->tex, TEXTURE_WRAP_REPEAT);
}

Texture2D MatCache_Texture(const char *root, const char *path) {
    char full[1024];
    if (!full_of(root, path, full, sizeof full)) return (Texture2D){ 0 };
    for (int i = 0; i < tex_n; i++) if (strcmp(texs[i].full, full) == 0) return texs[i].tex;
    if (tex_n == tex_cap) {
        int cap = tex_cap ? tex_cap * 2 : 32;
        TexEntry *grown = realloc(texs, sizeof *texs * (size_t)cap);
        if (!grown) return (Texture2D){ 0 };
        texs = grown; tex_cap = cap;
    }
    TexEntry *e = &texs[tex_n++];
    memset(e, 0, sizeof *e);
    snprintf(e->full, sizeof e->full, "%s", full);
    load_tex(e);
    return e->tex;
}

static void find_maps(MatEntry *e) {
    const SurfaceMaterial *m = &e->lm.m;
    const char *path[] = { m->albedo_map, m->packed_map[0] ? m->packed_map : m->roughness_map, m->normal_map, m->packed_map[0] ? m->packed_map : m->metallic_map,
                           m->packed_map[0] ? m->packed_map : m->occlusion_map, m->emission_map, m->height_map, m->detail_map, m->detail_normal_map,
                           m->map0, m->map1, m->map2, m->map3 };
    Texture2D *to[] = { &e->lm.albedo, &e->lm.rough, &e->lm.normal, &e->lm.metallic, &e->lm.occlusion, &e->lm.emission, &e->lm.height, &e->lm.detail, &e->lm.detail_normal,
                        &e->lm.map[0], &e->lm.map[1], &e->lm.map[2], &e->lm.map[3] };
    for (size_t i = 0; i < sizeof to / sizeof *to; i++) *to[i] = MatCache_Texture(e->root, path[i]);
}

static void load_mat(MatEntry *e) {
    e->mtime = VirtualFiles_ModTime(e->full);
    e->ok = VirtualFiles_Exists(e->full) && Material_Load(&e->lm.m, e->full);
    if (!e->ok) Material_Defaults(&e->lm.m);
    find_maps(e);
}

static MatEntry *mat_entry(const char *root, const char *path, bool *fresh) {
    char full[1024];
    *fresh = false;
    if (!full_of(root, path, full, sizeof full)) return NULL;
    for (int i = 0; i < mat_n; i++) if (strcmp(mats[i].full, full) == 0) return &mats[i];
    if (mat_n == mat_cap) {
        int cap = mat_cap ? mat_cap * 2 : 16;
        MatEntry *grown = realloc(mats, sizeof *mats * (size_t)cap);
        if (!grown) return NULL;
        mats = grown; mat_cap = cap;
    }
    MatEntry *e = &mats[mat_n++];
    memset(e, 0, sizeof *e);
    snprintf(e->full, sizeof e->full, "%s", full);
    snprintf(e->root, sizeof e->root, "%s", root ? root : "");
    load_mat(e);
    *fresh = true;
    return e;
}

const LoadedMaterial *MatCache_Material(const char *root, const char *path) {
    bool fresh;
    MatEntry *e = mat_entry(root, path, &fresh);
    if (e && !e->ok && fresh) Log_Warning("Material: cannot read %s", e->full);
    return e && e->ok ? &e->lm : NULL;
}

void Material_Show(const char *root, const char *path, const SurfaceMaterial *m) {
    bool fresh;
    MatEntry *e = mat_entry(root, path, &fresh);
    if (!e) return;
    e->lm.m = *m;
    e->ok = true;
    find_maps(e);
}

void MatCache_ReloadChanged(void) {
    for (int i = 0; i < tex_n; i++)
        if (VirtualFiles_ModTime(texs[i].full) != texs[i].mtime) load_tex(&texs[i]);
    for (int i = 0; i < mat_n; i++)
        if (VirtualFiles_ModTime(mats[i].full) != mats[i].mtime) load_mat(&mats[i]);
    for (int i = 0; i < mat_n; i++) find_maps(&mats[i]);        // a texture reloaded: its new id
}

void MatCache_Clear(void) {
    for (int i = 0; i < tex_n; i++) if (texs[i].tex.id) UnloadTexture(texs[i].tex);
    free(texs); free(mats);
    texs = NULL; mats = NULL;
    tex_n = tex_cap = mat_n = mat_cap = 0;
}
