#include "assets/asset_import.h"
#include "assets/texture_cook.h"
#include "core/path_util.h"
#include "eb_cgltf.h"
#include "eb_stb_image.h"
#include "ufbx.h"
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
static const char *const MODEL_EXTS[]   = { ".gltf", ".glb", ".obj", ".fbx", ".iqm", ".vox", ".m3d", ".emesh", NULL };
static const char *const TEXTURE_EXTS[] = { ".png", ".jpg", ".jpeg", ".tga", ".bmp", ".gif", ".psd",
                                            ".hdr", ".dds", ".pic", ".pnm", ".ppm", ".pgm", NULL };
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
    if (size >= 4 && memcmp(data, "DDS ", 4) == 0) {              // compressed already: its size is all there is to say
        if (!TextureCook_Size(data, size, &w, &h)) { snprintf(err, errsize, "a kind of .dds that is not read (BC1, 3, 4, 5, 7 and plain RGBA are)"); return false; }
        out->width = w; out->height = h; out->channels = 4;
        return true;
    }
    // A large picture without an alpha channel: its header says it all, and decoding hundreds of 4K ones takes minutes
    if (size > 1u << 20 && stbi_info_from_memory(data, (int)size, &w, &h, &c) && (c == 1 || c == 3)) {
        out->width = w; out->height = h; out->channels = c;
        out->hdr = stbi_is_hdr_from_memory(data, (int)size) != 0;
        return true;
    }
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

// A file a model names (a buffer, image or material file), relative to the project. 'uri'
// is relative to the folder of 'full'; is_uri: percent-encoded (glTF).
static void add_dep_named(AssetInfo *out, const char *full, const char *root, const char *uri, bool is_uri) {
    if (!uri || !uri[0] || strncmp(uri, "data:", 5) == 0 || strstr(uri, "://")) return;
    char decoded[PATH_UTIL_MAX], dir[PATH_UTIL_MAX], joined[PATH_UTIL_MAX * 2 + 2], norm[PATH_UTIL_MAX], nroot[PATH_UTIL_MAX];
    snprintf(decoded, sizeof decoded, "%s", uri);
    if (is_uri) cgltf_decode_uri(decoded);
    for (char *c = decoded; *c; c++) if (*c == '\\') *c = '/';
    Path_Parent(full, dir, sizeof dir);
    bool absolute = decoded[0] == '/' || (decoded[0] && decoded[1] == ':');
    snprintf(joined, sizeof joined, absolute ? "%.0s%s" : "%s/%s", dir, decoded);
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

static void add_dep(AssetInfo *out, const char *full, const char *root, const char *uri) {
    add_dep_named(out, full, root, uri, true);
}

// ---------- Models: OBJ (read here: counting needs no library) ----------

static char *next_line(char **at) {
    char *s = *at;
    if (!*s) return NULL;
    char *e = s + strcspn(s, "\r\n");
    *at = e + strspn(e, "\r\n");
    *e = '\0';
    while (*s == ' ' || *s == '\t') s++;
    return s;
}

static bool word(const char *line, const char *w) {
    size_t n = strlen(w);
    return strncmp(line, w, n) == 0 && (line[n] == ' ' || line[n] == '\t');
}

static const char *rest_of(const char *line) {            // after the first word, trimmed
    line += strcspn(line, " \t");
    return line + strspn(line, " \t");
}

// The texture files a .mtl names (the file name is the last word of a map_ line).
static void mtl_deps(AssetInfo *out, const char *mtl_full, const char *root) {
    FILE *f = fopen(mtl_full, "rb");
    if (!f) return;
    char line[PATH_UTIL_MAX + 64];
    while (fgets(line, sizeof line, f)) {
        char *s = line + strspn(line, " \t");
        s[strcspn(s, "\r\n")] = '\0';
        if (word(s, "newmtl")) { out->materials++; continue; }
        if (!(strncmp(s, "map_", 4) == 0 || word(s, "bump") || word(s, "norm") || word(s, "disp"))) continue;
        char *name = strrchr(s, ' ');
        char *tab = strrchr(s, '\t');
        if (tab > name) name = tab;
        if (name && name[1]) { int before = out->dep_count; add_dep_named(out, mtl_full, root, name + 1, false); out->images += out->dep_count - before; }
    }
    fclose(f);
}

static bool import_obj(const char *full, const char *root, const unsigned char *data, size_t size,
                       AssetInfo *out, char *err, size_t errsize) {
    char *text = malloc(size + 1);
    if (!text) { snprintf(err, errsize, "out of memory"); return false; }
    memcpy(text, data, size);
    text[size] = '\0';
    long long v = 0, vt = 0, vn = 0, faces = 0;
    int objects = 0, mtllibs_start = out->dep_count;
    bool bad = false;
    char *at = text, *line;
    while ((line = next_line(&at)) && !bad) {
        if (word(line, "v")) v++;
        else if (word(line, "vt")) vt++;
        else if (word(line, "vn")) vn++;
        else if (word(line, "o") || word(line, "g")) objects++;
        else if (word(line, "mtllib")) add_dep_named(out, full, root, rest_of(line), false);
        else if (word(line, "f")) {
            int corners = 0;
            for (const char *c = rest_of(line); *c; c += strspn(c, " \t")) {
                long idx = strtol(c, NULL, 10);                    // the position index
                if (idx == 0 || (idx > 0 && idx > v) || (idx < 0 && -idx > v)) { bad = true; break; }
                corners++;
                c += strcspn(c, " \t");
            }
            if (corners < 3) bad = true;
            out->triangles += corners - 2;
            faces++;
        }
    }
    free(text);
    if (bad) { snprintf(err, errsize, "a face names a vertex that does not exist (or has under 3 corners)"); return false; }
    if (v == 0 || faces == 0) { snprintf(err, errsize, "no vertices or faces"); return false; }
    out->vertices = v;
    out->meshes = out->primitives = objects > 0 ? objects : 1;
    out->nodes = objects;
    int mtllibs_end = out->dep_count;
    for (int i = mtllibs_start; i < mtllibs_end; i++) {           // textures named by the .mtl files
        char mtl[PATH_UTIL_MAX * 2 + 2];
        snprintf(mtl, sizeof mtl, "%s/%s", root, out->deps[i]);
        mtl_deps(out, mtl, root);
    }
    (void)vt; (void)vn;
    return true;
}

// ---------- Models: FBX (ufbx) ----------

static bool import_fbx(const char *full, const char *root, const unsigned char *data, size_t size,
                       AssetInfo *out, char *err, size_t errsize) {
    ufbx_load_opts opt;
    memset(&opt, 0, sizeof opt);
    opt.target_axes = ufbx_axes_right_handed_y_up;
    opt.target_unit_meters = 1.0f;
    ufbx_error e;
    ufbx_scene *s = ufbx_load_memory(data, size, &opt, &e);
    if (!s) {
        char msg[256];
        ufbx_format_error(msg, sizeof msg, &e);
        msg[strcspn(msg, "\n")] = '\0';
        snprintf(err, errsize, "%s", msg);
        return false;
    }
    out->meshes = (int)s->meshes.count;
    out->materials = (int)s->materials.count;
    out->images = (int)s->textures.count;
    out->animations = (int)s->anim_stacks.count;
    out->skins = (int)s->skin_deformers.count;
    out->nodes = (int)s->nodes.count;
    for (size_t m = 0; m < s->meshes.count; m++) {
        const ufbx_mesh *mesh = s->meshes.data[m];
        out->primitives += (int)mesh->material_parts.count;
        out->vertices += (long long)mesh->num_vertices;
        out->triangles += (long long)mesh->num_triangles;
    }
    for (size_t t = 0; t < s->textures.count; t++) {
        const ufbx_texture *tex = s->textures.data[t];
        if (tex->content.size > 0) continue;                       // embedded
        // Exporters often store a path from the artist's machine: the name next to the
        // file is tried too (as the loader does), and the first that exists is the dependency.
        const char *tries[] = { tex->relative_filename.data, tex->filename.data, NULL };
        char base[PATH_UTIL_MAX];
        snprintf(base, sizeof base, "%s", tex->filename.data);
        for (char *c = base; *c; c++) if (*c == '\\') *c = '/';
        tries[2] = strrchr(base, '/') ? strrchr(base, '/') + 1 : base;
        const char *pick = NULL;
        char dir[PATH_UTIL_MAX], cand[PATH_UTIL_MAX * 2 + 2];
        Path_Parent(full, dir, sizeof dir);
        for (int i = 0; i < 3 && !pick; i++) {
            if (!tries[i][0]) continue;
            bool absolute = tries[i][0] == '/' || tries[i][0] == '\\' || (tries[i][0] && tries[i][1] == ':');
            snprintf(cand, sizeof cand, absolute ? "%.0s%s" : "%s/%s", dir, tries[i]);
            for (char *c = cand; *c; c++) if (*c == '\\') *c = '/';
            if (FileExists(cand)) pick = tries[i];
        }
        add_dep_named(out, full, root, pick ? pick : tries[2], false);
    }
    ufbx_free_scene(s);
    return true;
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

static bool run(AssetType type, const char *full, const char *root,
                const unsigned char *data, size_t size, AssetInfo *out, char *err, size_t errsize) {
    switch (type) {
    case ASSET_TEXTURE: return import_texture(data, size, out, err, errsize);
    case ASSET_AUDIO:   return import_audio(full, data, size, out, err, errsize);
    case ASSET_MODEL:
        if (ext_in(full, GLTF_EXTS)) return import_gltf(full, root, data, size, out, err, errsize);
        if (ext_in(full, (const char *const[]){ ".obj", NULL })) return import_obj(full, root, data, size, out, err, errsize);
        if (ext_in(full, (const char *const[]){ ".fbx", NULL })) return import_fbx(full, root, data, size, out, err, errsize);
        return true;
    default:            return true;
    }
}

bool AssetImport_Run(AssetType type, const char *full, const char *root,
                     const unsigned char *data, size_t size, AssetInfo *out, char *err, size_t errsize) {
    err[0] = '\0';
    if (!run(type, full, root, data, size, out, err, errsize)) return false;
    // A model that reads fine but names files that are not there (a texture left behind
    // when it was copied, say) still imports; err says what is missing.
    size_t n = 0;
    for (int i = 0; i < out->dep_count; i++) {
        char p[PATH_UTIL_MAX * 2 + 2];
        snprintf(p, sizeof p, "%s/%s", root, out->deps[i]);
        if (FileExists(p)) continue;
        if (!n) n = (size_t)snprintf(err, errsize, "missing ");
        else if (n < errsize) n += (size_t)snprintf(err + n, errsize - n, ", ");
        if (n < errsize) n += (size_t)snprintf(err + n, errsize - n, "%s", out->deps[i]);
    }
    return true;
}
