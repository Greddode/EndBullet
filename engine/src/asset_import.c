#include "asset_import.h"
#include "path_util.h"
#include "eb_cgltf.h"
#include "eb_stb_image.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool ext_in(const char *path, const char *const *exts) {
    const char *dot = strrchr(path, '.');
    const char *slash = strrchr(path, '/');
    if (!dot || (slash && dot < slash)) return false;
    for (; *exts; exts++) {
        const char *a = dot, *b = *exts;
        while (*a && *b && (*a | 0x20) == (*b | 0x20)) { a++; b++; }
        if (!*a && !*b) return true;
    }
    return false;
}

static const char *const GLTF_EXTS[]    = { ".gltf", ".glb", NULL };
static const char *const MODEL_EXTS[]   = { ".gltf", ".glb", ".obj", ".iqm", ".vox", ".m3d", NULL };
static const char *const TEXTURE_EXTS[] = { ".png", ".jpg", ".jpeg", ".tga", ".bmp", ".gif", ".psd",
                                            ".hdr", ".pic", ".pnm", ".ppm", ".pgm", NULL };
static const char *const AUDIO_EXTS[]   = { ".wav", ".ogg", ".mp3", ".flac", ".qoa", NULL };

AssetType AssetImport_TypeOf(const char *path) {
    if (ext_in(path, MODEL_EXTS)) return ASSET_MODEL;
    if (ext_in(path, TEXTURE_EXTS)) return ASSET_TEXTURE;
    if (ext_in(path, AUDIO_EXTS)) return ASSET_AUDIO;
    return ASSET_DATA;
}

// ---------- Textures (stb_image) ----------

static bool import_texture(const unsigned char *data, size_t size, AssetInfo *out, char *err, size_t errsize) {
    if (size > 0x7fffffff) { snprintf(err, errsize, "file too large"); return false; }
    int w, h, c;
    unsigned char *px = stbi_load_from_memory(data, (int)size, &w, &h, &c, 0);
    if (!px) { snprintf(err, errsize, "not a readable image (%s)", stbi_failure_reason()); return false; }
    out->width = w;
    out->height = h;
    out->channels = c;
    out->hdr = stbi_is_hdr_from_memory(data, (int)size) != 0;
    if (c == 2 || c == 4)
        for (size_t i = (size_t)c - 1, n = (size_t)w * (size_t)h * (size_t)c; i < n; i += (size_t)c)
            if (px[i] != 255) { out->has_alpha = true; break; }
    stbi_image_free(px);
    return true;
}

// ---------- Audio (raylib's decoders) ----------

static bool import_audio(const char *full, const unsigned char *data, size_t size, AssetInfo *out, char *err, size_t errsize) {
    if (size > 0x7fffffff) { snprintf(err, errsize, "file too large"); return false; }
    const char *ext = strrchr(full, '.');
    char lower[8] = { 0 };
    for (size_t i = 0; ext && ext[i] && i < sizeof lower - 1; i++) lower[i] = (char)(ext[i] | 0x20);
    Wave w = LoadWaveFromMemory(lower, data, (int)size);
    if (!IsWaveValid(w)) { snprintf(err, errsize, "not a readable %s sound", lower); return false; }
    out->sample_rate = (int)w.sampleRate;
    out->sample_size = (int)w.sampleSize;
    out->channels = (int)w.channels;
    out->frames = (long long)w.frameCount;
    out->seconds = w.sampleRate ? (float)w.frameCount / (float)w.sampleRate : 0.0f;
    UnloadWave(w);
    return true;
}

// ---------- Models (cgltf) ----------

static const char *gltf_error(cgltf_result r) {
    switch (r) {
    case cgltf_result_data_too_short:   return "data too short";
    case cgltf_result_unknown_format:   return "not glTF";
    case cgltf_result_invalid_json:     return "invalid JSON";
    case cgltf_result_invalid_gltf:     return "invalid glTF";
    case cgltf_result_file_not_found:   return "a file it names is missing";
    case cgltf_result_io_error:         return "cannot read a file it names";
    case cgltf_result_out_of_memory:    return "out of memory";
    case cgltf_result_legacy_gltf:      return "glTF 1.0 is not supported";
    default:                            return "cannot read";
    }
}

// A file a model names (a buffer or image URI), relative to the project.
static void add_dep(AssetInfo *out, const char *full, const char *root, const char *uri) {
    if (!uri || !uri[0] || strncmp(uri, "data:", 5) == 0 || strstr(uri, "://")) return;
    char decoded[PATH_UTIL_MAX], dir[PATH_UTIL_MAX], joined[PATH_UTIL_MAX * 2 + 2], norm[PATH_UTIL_MAX], nroot[PATH_UTIL_MAX];
    snprintf(decoded, sizeof decoded, "%s", uri);
    cgltf_decode_uri(decoded);
    Path_Parent(full, dir, sizeof dir);
    snprintf(joined, sizeof joined, "%s/%s", dir, decoded);
    if (!Path_Normalize(joined, norm, sizeof norm) || !Path_Normalize(root, nroot, sizeof nroot)) return;
    const char *rel = Path_Under(norm, nroot);
    if (!rel) return;                                   // outside the project: not tracked
    for (int i = 0; i < out->dep_count; i++)
        if (Path_Compare(out->deps[i], rel) == 0) return;
    const char **d = realloc(out->deps, sizeof *d * (size_t)(out->dep_count + 1));
    char *s = malloc(strlen(rel) + 1);
    if (!d || !s) { if (d) out->deps = d; free(s); return; }
    strcpy(s, rel);
    out->deps = d;
    out->deps[out->dep_count++] = s;
}

static bool import_gltf(const char *full, const char *root, const unsigned char *data, size_t size,
                        AssetInfo *out, char *err, size_t errsize) {
    cgltf_options opt;
    memset(&opt, 0, sizeof opt);
    cgltf_data *d = NULL;
    // Dependencies first, so a model with a missing buffer still says what it needs.
    cgltf_result r = cgltf_parse(&opt, data, size, &d);
    if (r != cgltf_result_success) { snprintf(err, errsize, "%s", gltf_error(r)); return false; }
    for (cgltf_size i = 0; i < d->buffers_count; i++) add_dep(out, full, root, d->buffers[i].uri);
    for (cgltf_size i = 0; i < d->images_count; i++) add_dep(out, full, root, d->images[i].uri);
    r = cgltf_load_buffers(&opt, d, full);
    if (r == cgltf_result_success) r = cgltf_validate(d);
    if (r != cgltf_result_success) {
        snprintf(err, errsize, "%s", gltf_error(r));
        cgltf_free(d);
        return false;
    }
    out->meshes = (int)d->meshes_count;
    out->materials = (int)d->materials_count;
    out->images = (int)d->images_count;
    out->animations = (int)d->animations_count;
    out->skins = (int)d->skins_count;
    out->nodes = (int)d->nodes_count;
    for (cgltf_size m = 0; m < d->meshes_count; m++) {
        const cgltf_mesh *mesh = &d->meshes[m];
        out->primitives += (int)mesh->primitives_count;
        for (cgltf_size p = 0; p < mesh->primitives_count; p++) {
            const cgltf_primitive *prim = &mesh->primitives[p];
            cgltf_size verts = 0;
            for (cgltf_size a = 0; a < prim->attributes_count; a++)
                if (prim->attributes[a].type == cgltf_attribute_type_position) verts = prim->attributes[a].data->count;
            out->vertices += (long long)verts;
            if (prim->type == cgltf_primitive_type_triangles)
                out->triangles += (long long)((prim->indices ? prim->indices->count : verts) / 3);
        }
    }
    cgltf_free(d);
    return true;
}

bool AssetImport_Run(AssetType type, const char *full, const char *root,
                     const unsigned char *data, size_t size, AssetInfo *out, char *err, size_t errsize) {
    err[0] = '\0';
    switch (type) {
    case ASSET_TEXTURE: return import_texture(data, size, out, err, errsize);
    case ASSET_AUDIO:   return import_audio(full, data, size, out, err, errsize);
    case ASSET_MODEL:   return ext_in(full, GLTF_EXTS) ? import_gltf(full, root, data, size, out, err, errsize) : true;
    default:            return true;
    }
}
