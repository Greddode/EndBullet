// Materials from the names of a pack's pictures (material_kit.h)
#include "engine/material_kit.h"
#include "engine/assets.h"
#include "engine/jobs.h"
#include "engine/log.h"
#include "engine/material.h"
#include "engine/vfs.h"
#include "assets/asset_import.h"
#include "assets/fbx_model.h"
#include "assets/obj_model.h"
#include "assets/texture_cook.h"
#include "cJSON.h"
#include "eb_cgltf.h"
#include "eb_stb_image.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- Names ----------

static const struct { const char *word; KitMap map; int green; } words[] = {
    { "basecolor", KIT_ALBEDO, 0 }, { "basecolour", KIT_ALBEDO, 0 }, { "basecolormap", KIT_ALBEDO, 0 }, { "basecoloralpha", KIT_ALBEDO, 0 }, { "basecoloropacity", KIT_ALBEDO, 0 }, { "coloropacity", KIT_ALBEDO, 0 },
    { "basemap", KIT_ALBEDO, 0 }, { "albedo", KIT_ALBEDO, 0 }, { "albedotransparency", KIT_ALBEDO, 0 }, { "albedoalpha", KIT_ALBEDO, 0 }, { "albedomap", KIT_ALBEDO, 0 },
    { "diffuse", KIT_ALBEDO, 0 }, { "diffusemap", KIT_ALBEDO, 0 }, { "diff", KIT_ALBEDO, 0 }, { "dif", KIT_ALBEDO, 0 }, { "color", KIT_ALBEDO, 0 }, { "colour", KIT_ALBEDO, 0 },
    { "col", KIT_ALBEDO, 0 }, { "alb", KIT_ALBEDO, 0 }, { "bc", KIT_ALBEDO, 0 }, { "bco", KIT_ALBEDO, 0 }, { "bca", KIT_ALBEDO, 0 }, { "d", KIT_ALBEDO, 0 },
    { "normal", KIT_NORMAL, 0 }, { "normals", KIT_NORMAL, 0 }, { "normalmap", KIT_NORMAL, 0 }, { "nor", KIT_NORMAL, 0 }, { "nrm", KIT_NORMAL, 0 }, { "norm", KIT_NORMAL, 0 }, { "nm", KIT_NORMAL, 0 }, { "n", KIT_NORMAL, 0 },
    { "normalgl", KIT_NORMAL, 1 }, { "norgl", KIT_NORMAL, 1 }, { "normalopengl", KIT_NORMAL, 1 }, { "ngl", KIT_NORMAL, 1 },
    { "normaldx", KIT_NORMAL, -1 }, { "nordx", KIT_NORMAL, -1 }, { "normaldirectx", KIT_NORMAL, -1 }, { "ndx", KIT_NORMAL, -1 },
    { "roughness", KIT_ROUGHNESS, 0 }, { "rough", KIT_ROUGHNESS, 0 }, { "rgh", KIT_ROUGHNESS, 0 }, { "r", KIT_ROUGHNESS, 0 },
    { "glossiness", KIT_GLOSS, 0 }, { "gloss", KIT_GLOSS, 0 }, { "smoothness", KIT_GLOSS, 0 }, { "smooth", KIT_GLOSS, 0 },
    { "metallic", KIT_METALLIC, 0 }, { "metalness", KIT_METALLIC, 0 }, { "metal", KIT_METALLIC, 0 }, { "met", KIT_METALLIC, 0 }, { "mtl", KIT_METALLIC, 0 },
    { "ao", KIT_OCCLUSION, 0 }, { "ambientocclusion", KIT_OCCLUSION, 0 }, { "occlusion", KIT_OCCLUSION, 0 }, { "occ", KIT_OCCLUSION, 0 }, { "mixedao", KIT_OCCLUSION, 0 },
    { "orm", KIT_ORM, 0 }, { "arm", KIT_ORM, 0 }, { "aorm", KIT_ORM, 0 }, { "ordp", KIT_ORM, 0 }, { "ormh", KIT_ORM, 0 }, { "occlusionroughnessmetallic", KIT_ORM, 0 }, { "aoroughnessmetallic", KIT_ORM, 0 },
    { "rma", KIT_RMO, 0 }, { "rmao", KIT_RMO, 0 }, { "rmo", KIT_RMO, 0 }, { "mra", KIT_MRO, 0 }, { "mrao", KIT_MRO, 0 }, { "mro", KIT_MRO, 0 },
    { "maskmap", KIT_UNITY_MASK, 0 }, { "mads", KIT_UNITY_MASK, 0 },
    { "metallicsmoothness", KIT_UNITY_METALLIC, 0 }, { "metallicgloss", KIT_UNITY_METALLIC, 0 }, { "metalsmooth", KIT_UNITY_METALLIC, 0 },
    { "height", KIT_HEIGHT, 0 }, { "heightmap", KIT_HEIGHT, 0 }, { "displacement", KIT_HEIGHT, 0 }, { "disp", KIT_HEIGHT, 0 }, { "h", KIT_HEIGHT, 0 },
    { "emissive", KIT_EMISSION, 0 }, { "emissivecolor", KIT_EMISSION, 0 }, { "emission", KIT_EMISSION, 0 }, { "emit", KIT_EMISSION, 0 }, { "e", KIT_EMISSION, 0 },
    { "opacity", KIT_OPACITY, 0 }, { "opacitymask", KIT_OPACITY, 0 }, { "alpha", KIT_OPACITY, 0 }, { "transparency", KIT_OPACITY, 0 },
};

static bool sep(char c) { return c == '_' || c == '-' || c == ' ' || c == '.'; }
static char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static bool upper(char c) { return c >= 'A' && c <= 'Z'; }

// Where 'word' begins when s[0..end) ends with it (separators inside it do not count: "Base_Color"), or -1
static int ends_in(const char *s, int end, const char *word) {
    int i = end, k = (int)strlen(word);
    const int len = k;
    while (k > 0) {
        while (k < len && i > 0 && sep(s[i - 1])) i--;
        if (i < 1 || low(s[i - 1]) != word[k - 1]) return -1;
        i--; k--;
    }
    if (i == 0) return -1;                                  // the whole name: nothing left to call the surface
    if (sep(s[i - 1])) return i;
    return len > 2 && upper(s[i]) && !upper(s[i - 1]) ? i : -1;      // "WallNormal"
}

static int trim(const char *s, int end) { while (end > 0 && sep(s[end - 1])) end--; return end; }

// Takes "_2K", "_2048", "_sRGB" off the end
static int without_size(const char *s, int end) {
    static const char *const sizes[] = { "512", "1024", "2048", "4096", "8192", "1k", "2k", "4k", "8k", "srgb", "png", "tga", "1001" };
    for (bool again = true; again;) {
        again = false;
        end = trim(s, end);
        for (size_t i = 0; i < sizeof sizes / sizeof *sizes && !again; i++) {
            int at = end - (int)strlen(sizes[i]);
            if (at < 1 || !sep(s[at - 1])) continue;
            again = true;
            for (int k = at; k < end; k++) again &= low(s[k]) == sizes[i][k - at];
            if (again) end = at;
        }
    }
    return end;
}

static int skip_prefix(const char *s, const char *const *list) {
    for (; *list; list++) {
        size_t n = strlen(*list), k = 0;
        while (k < n && low(s[k]) == (*list)[k]) k++;
        if (k == n && s[n]) return (int)n;
    }
    return 0;
}
static const char *const picture_prefixes[] = { "t_", "tx_", "tex_", "txt_", NULL };
static const char *const slot_prefixes[] = { "mi_", "mat_", "m_", "mic_", "mm_", "sm_", "sk_", "s_", NULL };

KitMap MaterialKit_ReadName(const char *file, char *base, int size, int *green) {
    const char *slash = strrchr(file, '/');
    if (slash) file = slash + 1;
    const char *dot = strrchr(file, '.');
    char s[256];
    snprintf(s, sizeof s, "%.*s", dot ? (int)(dot - file) : (int)strlen(file), file);
    if (green) *green = 0;
    int end = without_size(s, (int)strlen(s)), tail = end, best = -1, at = end;
    for (int pass = 0; pass < 2 && best < 0; pass++) {
        size_t longest = 0;
        for (size_t i = 0; i < sizeof words / sizeof *words; i++) {
            size_t n = strlen(words[i].word);
            int from = n > longest ? ends_in(s, tail, words[i].word) : -1;
            if (from >= 0) { longest = n; best = (int)i; at = from; }
        }
        if (best >= 0) break;
        int k = tail;                                       // "Wall_Normal_01", "Wall_BC_A": the last part belongs to the name
        while (k > 0 && !sep(s[k - 1])) k--;
        bool number = k < tail;
        for (int c = k; c < tail; c++) number &= s[c] >= '0' && s[c] <= '9';
        if (k < 1 || !(number || tail - k == 1)) break;
        tail = without_size(s, k);
    }
    char name[256];
    if (best < 0) snprintf(name, sizeof name, "%.*s", end, s);
    else {
        int head = without_size(s, at);
        const char *rest = s + tail;
        snprintf(name, sizeof name, "%.*s%.*s", head, s, end - tail, rest);
    }
    snprintf(base, (size_t)size, "%s", name + skip_prefix(name, picture_prefixes));
    if (best < 0) return KIT_NONE;
    if (green) *green = words[best].green;
    return words[best].map;
}

// Letters and digits only, small: "Wall Brick-01" and "wall_brick_01" are the same
static void plain_key(const char *s, char *out, size_t size) {
    size_t n = 0;
    for (; *s && n + 1 < size; s++) if (!sep(*s)) out[n++] = low(*s);
    out[n] = '\0';
}

// ---------- The folder ----------

typedef struct {
    char   rel[512];                    // from the project folder
    int    folder;                      // length of the folder's part
    char   base[128], key[128];
    KitMap map;
    int    green;
    float  bend;                        // of a normal map: under 0 green is up, over 0 down (0: not looked at, or can't tell)
    int    holes;                       // of a colour: 1 when its alpha cuts holes
    bool   look;
} KitPicture;

typedef struct { char rel[512], base[128], key[128]; } KitMaterial;

typedef struct {
    const char  *root;
    KitPicture  *pic;
    int          pics, pic_cap;
    char       (*model)[512];
    int          models, model_cap;
    KitMaterial *mat;
    int          mats, mat_cap;
} Kit;

static bool grow(void **list, int count, int *cap, size_t size) {
    if (count < *cap) return true;
    int n = *cap ? *cap * 2 : 64;
    void *more = realloc(*list, (size_t)n * size);
    if (!more) return false;
    *list = more;
    *cap = n;
    return true;
}

static bool add_material(Kit *k, const char *rel) {
    if (!grow((void **)&k->mat, k->mats, &k->mat_cap, sizeof *k->mat)) return false;
    KitMaterial *m = &k->mat[k->mats++];
    snprintf(m->rel, sizeof m->rel, "%s", rel);
    char name[128];
    snprintf(name, sizeof name, "%s", GetFileNameWithoutExt(rel));
    snprintf(m->base, sizeof m->base, "%s", name + skip_prefix(name, slot_prefixes));
    plain_key(m->base, m->key, sizeof m->key);
    return true;
}

static bool scan(Kit *k, const char *folder) {
    FilePathList files = LoadDirectoryFilesEx(TextFormat("%s/%s", k->root, folder), NULL, true);
    size_t skip = strlen(k->root) + 1;
    bool ok = true;
    for (unsigned i = 0; i < files.count && ok; i++) {
        const char *rel = strlen(files.paths[i]) > skip ? files.paths[i] + skip : "";
        if (!rel[0] || strlen(rel) >= 512 || strstr(rel, "/.")) continue;
        char at[512];
        snprintf(at, sizeof at, "%s", rel);
        for (char *c = at; *c; c++) if (*c == '\\') *c = '/';
        AssetType type = AssetImport_TypeOf(at);
        if (IsFileExtension(at, MATERIAL_EXT)) ok = add_material(k, at);
        else if (type == ASSET_MODEL) {
            ok = grow((void **)&k->model, k->models, &k->model_cap, sizeof *k->model);
            if (ok) memcpy(k->model[k->models++], at, sizeof at);
        } else if (type == ASSET_TEXTURE && !IsFileExtension(at, ".hdr")) {
            ok = grow((void **)&k->pic, k->pics, &k->pic_cap, sizeof *k->pic);
            if (!ok) break;
            KitPicture *p = &k->pic[k->pics++];
            memset(p, 0, sizeof *p);
            memcpy(p->rel, at, sizeof at);
            const char *slash = strrchr(at, '/');
            p->folder = slash ? (int)(slash - at) : 0;
            p->map = MaterialKit_ReadName(at, p->base, sizeof p->base, &p->green);
            plain_key(p->base, p->key, sizeof p->key);
        }
    }
    UnloadDirectoryFiles(files);
    return ok;
}

static int by_surface(const void *a, const void *b) {
    const KitPicture *x = a, *y = b;
    int c = strncmp(x->rel, y->rel, (size_t)(x->folder < y->folder ? x->folder : y->folder));
    if (c) return c;
    if (x->folder != y->folder) return x->folder - y->folder;
    c = strcmp(x->key, y->key);
    return c ? c : strcmp(x->rel, y->rel);
}
static bool same_surface(const KitPicture *a, const KitPicture *b) {
    return a->folder == b->folder && strncmp(a->rel, b->rel, (size_t)a->folder) == 0 && strcmp(a->key, b->key) == 0;
}

// ---------- What the pictures themselves say ----------

static unsigned char *decode(const char *root, const char *rel, int *w, int *h) {
    char full[1536];
    snprintf(full, sizeof full, "%s/%s", root, rel);
    int n = 0, c;
    unsigned char *file = LoadFileData(full, &n), *px = NULL;
    if (file) px = stbi_load_from_memory(file, n, w, h, &c, 4);
    UnloadFileData(file);
    return px;
}

// The slopes of a real surface fit together: how much x's slope changes along y is how much y's changes along x. With green the
// wrong way round, the two have opposite signs. -1 (green up) to 1 (down); near 0: no telling
static float green_bend(const unsigned char *px, int w, int h) {
    double sum = 0, a2 = 0, b2 = 0;
    int step = w > 1024 ? w / 1024 : 1;
    for (int y = 2; y < h - 2; y += step)
        for (int x = 2; x < w - 2; x += step) {
            const unsigned char *p = px + ((size_t)y * (size_t)w + (size_t)x) * 4, *up = p - (size_t)w * 8, *down = p + (size_t)w * 8;
            double a = (double)down[0] - up[0], b = (double)p[9] - p[-7];
            sum += a * b; a2 += a * a; b2 += b * b;
        }
    return a2 > 0 && b2 > 0 ? (float)(sum / sqrt(a2 * b2)) : 0;
}

// Does a channel cut holes: mostly nothing or everything, and a fair part of both (not a roughness someone keeps in alpha)
static bool cuts_holes(const unsigned char *px, int w, int h, int channel) {
    size_t n = (size_t)w * (size_t)h, none = 0, all = 0;
    for (size_t i = 0; i < n; i++) { int v = px[i * 4 + (size_t)channel]; none += v < 32; all += v > 223; }
    return none > n / 50 && all > n / 50 && none + all > n * 3 / 4;
}

static void look_at(void *data, int begin, int end, int thread) {
    Kit *k = data;
    (void)thread;
    for (int i = begin; i < end; i++) {
        KitPicture *p = &k->pic[i];
        if (!p->look) continue;
        int w = 0, h = 0;
        unsigned char *px = decode(k->root, p->rel, &w, &h);
        if (px && p->map == KIT_NORMAL) p->bend = green_bend(px, w, h);
        else if (px) p->holes = cuts_holes(px, w, h, 3);
        stbi_image_free(px);
    }
}

static bool has_alpha_channel(const char *root, const char *rel) {
    FILE *f = fopen(TextFormat("%s/%s", root, rel), "rb");
    int w, h, c = 0;
    if (f) { if (!stbi_info_from_file(f, &w, &h, &c)) c = 0; fclose(f); }
    return c == 4 || c == 2;
}

// Whether the folder this normal map is in has green down: its own name, then what the pictures there say together
static bool green_down(const Kit *k, const KitPicture *n, bool unreal) {
    if (n->green) return n->green < 0;
    float own = n->bend, all = 0;
    if (fabsf(own) > 0.3f) return own > 0;
    for (int i = 0; i < k->pics; i++) {
        const KitPicture *p = &k->pic[i];
        if (p->map == KIT_NORMAL && p->folder == n->folder && strncmp(p->rel, n->rel, (size_t)n->folder) == 0) all += p->bend;
    }
    return fabsf(all) > 0.05f ? all > 0 : unreal;
}

// ---------- Materials ----------

static void set_path(const Kit *k, char *to, const char *rel) {
    (void)k;
    const char *ref = Assets_Current() ? AssetDatabase_RefFor(Assets_Current(), rel) : rel;
    if (strlen(ref) < MATERIAL_PATH_MAX) snprintf(to, MATERIAL_PATH_MAX, "%s", ref);
    else Log_Warning("Materials: the path of %s is too long", rel);
}

static bool like_a_leaf(const char *key) {
    static const char *const leafy[] = { "leaf", "leaves", "foliage", "grass", "fern", "ivy", "bush", "branch", "plant", "flower", "weed", "clover", "needle" };
    for (size_t i = 0; i < sizeof leafy / sizeof *leafy; i++) if (strstr(key, leafy[i])) return true;
    return false;
}

// The opacity picture into the colour's alpha, as a picture of its own. holes: it cuts, rather than fades
static bool merge_opacity(const Kit *k, const char *color, const char *opacity, const char *out, bool *holes) {
    int w = 0, h = 0, ow = 0, oh = 0;
    unsigned char *c = decode(k->root, color, &w, &h), *o = c ? decode(k->root, opacity, &ow, &oh) : NULL;
    bool ok = c && o;
    if (ok) {
        *holes = cuts_holes(o, ow, oh, 0);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                c[((size_t)y * (size_t)w + (size_t)x) * 4 + 3] = o[((size_t)((long long)y * oh / h) * (size_t)ow + (size_t)((long long)x * ow / w)) * 4];
        Image img = { c, w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
        ok = ExportImage(img, TextFormat("%s/%s", k->root, out));
    }
    stbi_image_free(c);
    stbi_image_free(o);
    return ok;
}

static bool make_material(Kit *k, KitPicture *const of[KIT_MAPS], const char *rel) {
    SurfaceMaterial m;
    Material_Defaults(&m);
    const KitPicture *color = of[KIT_ALBEDO], *normal = of[KIT_NORMAL], *opacity = of[KIT_OPACITY];
    const KitPicture *any = color ? color : normal;
    bool holes = color && color->holes, fades = false;
    if (color) set_path(k, m.albedo_map, color->rel);
    if (color && opacity && !holes) {
        char out[640];
        snprintf(out, sizeof out, "%.*s%s%s_ColorOpacity.png", color->folder, color->rel, color->folder ? "/" : "", color->base);
        if (strlen(out) < 512 && merge_opacity(k, color->rel, opacity->rel, out, &holes)) { snprintf(m.albedo_map, sizeof m.albedo_map, "%.*s", MATERIAL_PATH_MAX - 1, out); fades = !holes; }
    }
    static const struct { KitMap map; PackedLayout layout; } packed[] = {
        { KIT_ORM, PACKED_ORM }, { KIT_UNITY_MASK, PACKED_UNITY_MASK }, { KIT_RMO, PACKED_RMO }, { KIT_MRO, PACKED_MRO } };
    for (size_t i = 0; i < sizeof packed / sizeof *packed && !m.packed_map[0]; i++)
        if (of[packed[i].map]) { set_path(k, m.packed_map, of[packed[i].map]->rel); m.packed_layout = packed[i].layout; }
    if (!m.packed_map[0] && of[KIT_UNITY_METALLIC] && !of[KIT_ROUGHNESS] && !of[KIT_GLOSS]) {
        set_path(k, m.packed_map, of[KIT_UNITY_METALLIC]->rel);
        m.packed_layout = PACKED_UNITY_METALLIC;
    }
    if (m.packed_map[0]) m.metallic = m.roughness = 1;
    else {
        const KitPicture *rough = of[KIT_ROUGHNESS] ? of[KIT_ROUGHNESS] : of[KIT_GLOSS], *metal = of[KIT_METALLIC] ? of[KIT_METALLIC] : of[KIT_UNITY_METALLIC];
        if (rough) { set_path(k, m.roughness_map, rough->rel); m.roughness_inverted = rough->map == KIT_GLOSS; m.roughness = 1; }
        if (metal) { set_path(k, m.metallic_map, metal->rel); m.metallic = 1; }
        if (of[KIT_OCCLUSION]) set_path(k, m.occlusion_map, of[KIT_OCCLUSION]->rel);
    }
    if (normal) {
        set_path(k, m.normal_map, normal->rel);
        m.normal_directx = green_down(k, normal, of[KIT_ORM] != NULL);
    }
    if (of[KIT_HEIGHT]) { set_path(k, m.height_map, of[KIT_HEIGHT]->rel); m.height_depth = 0; }     // there, for when it is wanted
    if (of[KIT_EMISSION]) { set_path(k, m.emission_map, of[KIT_EMISSION]->rel); m.emission = WHITE; m.emission_strength = 1; }
    if (holes) {
        m.blend = MATERIAL_CUTOUT;
        m.double_sided = true;
        if (like_a_leaf(any->key)) m.translucency = 0.5f;
    } else if (fades) m.blend = MATERIAL_TRANSPARENT;
    return Material_Save(&m, TextFormat("%s/%s", k->root, rel));
}

static void make_materials(Kit *k, MaterialKitReport *r) {
    for (int i = 0, end; i < k->pics; i = end) {
        KitPicture *of[KIT_MAPS] = { 0 }, *bare = NULL;
        for (end = i; end < k->pics && same_surface(&k->pic[i], &k->pic[end]); end++) {
            KitPicture *p = &k->pic[end];
            if (p->map == KIT_NONE) bare = p;
            else if (!of[p->map] || p->green > of[p->map]->green) of[p->map] = p;       // of a GL and a DX normal map, the GL one
        }
        int maps = 0;
        for (int m = 0; m < KIT_MAPS; m++) maps += of[m] != NULL;
        if (bare && maps && !of[KIT_ALBEDO]) { of[KIT_ALBEDO] = bare; bare->map = KIT_ALBEDO; bare = NULL; }      // "Wall.png" next to "Wall_N.png"
        if (bare) r->unknown++;
        if (!of[KIT_ALBEDO] && !of[KIT_NORMAL]) continue;
        const KitPicture *p = of[KIT_ALBEDO] ? of[KIT_ALBEDO] : of[KIT_NORMAL];
        char rel[512];
        if (snprintf(rel, sizeof rel, "%.*s%s%s%s", p->folder, p->rel, p->folder ? "/" : "", p->base, MATERIAL_EXT) >= (int)sizeof rel) continue;
        if (FileExists(TextFormat("%s/%s", k->root, rel))) { r->kept++; continue; }
        if (!make_material(k, of, rel)) continue;
        r->made++;
        if (!add_material(k, rel)) return;
    }
}

// ---------- Models ----------

int MaterialKit_SlotNames(const char *path, char (*out)[64], int max) {
    if (IsFileExtension(path, ".obj")) return ObjModel_MaterialNames(path, out, max);
    if (IsFileExtension(path, ".fbx")) return FbxModel_MaterialNames(path, out, max);
    if (!IsFileExtension(path, ".gltf;.glb")) return 0;
    size_t size = 0;
    unsigned char *data = VirtualFiles_ReadFile(path, &size);
    cgltf_options opt;
    memset(&opt, 0, sizeof opt);
    cgltf_data *d = NULL;
    int n = 0;
    if (data && cgltf_parse(&opt, data, size, &d) == cgltf_result_success) {
        n = (int)d->materials_count + 1;
        if (max > 0) out[0][0] = '\0';
        for (int i = 1; i < n && i < max; i++) snprintf(out[i], 64, "%s", d->materials[i - 1].name ? d->materials[i - 1].name : "");
        cgltf_free(d);
    }
    VirtualFiles_Free(data);
    return n;
}

// The material for a slot: the same name, or the only one whose name begins the slot's (or the other way round). near: a path; its
// materials win over ones further away
static const KitMaterial *material_for(const Kit *k, const char *slot, const char *near) {
    char key[128];
    plain_key(slot + skip_prefix(slot, slot_prefixes), key, sizeof key);
    size_t n = strlen(key);
    if (n < 2) return NULL;
    const KitMaterial *best = NULL;
    int best_score = 0;
    bool tie = false;
    for (int i = 0; i < k->mats; i++) {
        const KitMaterial *m = &k->mat[i];
        size_t mn = strlen(m->key), same = 0;
        while (same < n && same < mn && key[same] == m->key[same]) same++;
        if (mn < 3 || (same != n && same != mn)) continue;
        int score = same == n && same == mn ? 100000 : (int)same * 200;
        if (same < 4 && score < 100000) continue;
        int shared = 0;
        while (near[shared] && near[shared] == m->rel[shared] && shared < 199) shared++;
        score += shared;
        if (score == best_score) tie = true;
        if (score > best_score) { best = m; best_score = score; tie = false; }
    }
    return tie && best_score < 100000 ? NULL : best;
}

static void fill_slots(Kit *k, const char *rel, MaterialKitReport *r) {
    enum { MAX = 64 };
    char names[MAX][64], meta[1200], file[128];
    int n = MaterialKit_SlotNames(TextFormat("%s/%s", k->root, rel), names, MAX);
    if (n > MAX) n = MAX;
    if (n < 1) return;
    snprintf(meta, sizeof meta, "%s/%s.meta", k->root, rel);
    snprintf(file, sizeof file, "%s", GetFileNameWithoutExt(rel));
    cJSON *doc = FileExists(meta) ? VirtualFiles_LoadJSON(meta) : cJSON_CreateObject();
    if (!doc) return;
    cJSON *settings = cJSON_GetObjectItemCaseSensitive(doc, "settings");
    if (!cJSON_IsObject(settings)) { cJSON_DeleteItemFromObject(doc, "settings"); settings = cJSON_AddObjectToObject(doc, "settings"); }
    const cJSON *old = cJSON_GetObjectItemCaseSensitive(settings, "slots");
    cJSON *list = cJSON_CreateArray();
    int filled = 0;
    for (int i = 0; i < n; i++) {
        const cJSON *was = cJSON_GetArrayItem(old, i);
        const char *mat = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(was, "material"));
        const char *tex = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(was, "texture"));
        if (!mat) mat = "";
        if (!tex) tex = "";
        if (!mat[0] && !tex[0] && (i > 0 || n == 1)) {
            const KitMaterial *m = material_for(k, names[i], rel);
            if (!m && n <= 2) m = material_for(k, file, rel);            // one material: the model's own name may say which
            if (m) mat = Assets_Current() ? AssetDatabase_RefFor(Assets_Current(), m->rel) : m->rel;
            if (m && strlen(mat) < 128) filled++; else { mat = ""; r->empty_slots++; }
        }
        cJSON *it = cJSON_CreateObject();
        cJSON_AddStringToObject(it, "material", mat);
        cJSON_AddStringToObject(it, "texture", tex);
        cJSON_AddItemToArray(list, it);
    }
    cJSON_DeleteItemFromObject(settings, "slots");
    cJSON_AddItemToObject(settings, "slots", list);
    char *text = filled ? cJSON_Print(doc) : NULL;
    cJSON_Delete(doc);
    if (text && SaveFileText(meta, text)) { r->models++; r->slots += filled; }
    else if (text) Log_Error("Cannot write %s", meta);
    free(text);
}

// ---------- All of it ----------

bool MaterialKit_Make(const char *root, const char *folder, MaterialKitReport *report) {
    MaterialKitReport r = { 0 };
    Kit k = { .root = root };
    bool ok = DirectoryExists(TextFormat("%s/%s", root, folder)) && scan(&k, folder);
    if (ok) {
        if (k.pics) qsort(k.pic, (size_t)k.pics, sizeof *k.pic, by_surface);
        r.pictures = k.pics;
        for (int i = 0; i < k.pics; i++) {
            KitPicture *p = &k.pic[i];
            p->look = (p->map == KIT_NORMAL && !p->green) || (p->map != KIT_NORMAL && (p->map == KIT_ALBEDO || p->map == KIT_NONE) && has_alpha_channel(root, p->rel));
        }
        if (k.pics) Jobs_ParallelFor(k.pics, 1, look_at, &k);
        make_materials(&k, &r);
        // New materials get their GUID, so the models' slots can name them by it
        if (Assets_Current() && r.made) AssetDatabase_Poll(Assets_Current());
        for (int i = 0; i < k.models; i++) fill_slots(&k, k.model[i], &r);
        if (Assets_Current() && r.models) AssetDatabase_Poll(Assets_Current());
        Log_Info("Materials from pictures in %s: %d made, %d there already; %d slots of %d models filled, %d left empty", folder, r.made, r.kept, r.slots, r.models, r.empty_slots);
    }
    free(k.pic);
    free(k.model);
    free(k.mat);
    if (report) *report = r;
    return ok;
}
