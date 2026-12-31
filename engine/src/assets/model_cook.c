#include "assets/model_cook.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "engine/savefile.h"
#include "engine/quality.h"
#include <raymath.h>
#include "engine/render.h"
#include "assets/blocks.h"
#include "assets/material_cache.h"
#include "assets/texture_cook.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAGIC   0x314D4245u        // "EBM1"
#define VERSION 4u
#define TEX_MAGIC 0x31544245u     // "EBT1"

enum {                             // which arrays a mesh has
    HAS_NORMALS = 1 << 0, HAS_UV = 1 << 1, HAS_UV2 = 1 << 2, HAS_TANGENTS = 1 << 3,
    HAS_COLORS = 1 << 4, HAS_INDICES = 1 << 5, HAS_BONES = 1 << 6,
};

// ---------- Names and stamps ----------

static uint64_t fnv(uint64_t h, const void *data, size_t n) {
    const unsigned char *p = data;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}
#define FNV_START 14695981039346656037ull

void ModelCook_CachePath(const char *root, const char *rel, char *out, size_t size) {
    uint64_t h = fnv(FNV_START, rel, strlen(rel));
    snprintf(out, size, "%s/%s/cooked/%016llx%s", root, ASSET_CACHE_DIR, (unsigned long long)h, MODEL_COOK_EXT);
}

static uint64_t stamp_file(uint64_t h, const char *root, const char *rel) {
    char full[1024];
    snprintf(full, sizeof full, "%s/%s", root, rel);
    long long size = VirtualFiles_FileSize(full);
    long mtime = VirtualFiles_ModTime(full);
    h = fnv(h, rel, strlen(rel));
    h = fnv(h, &size, sizeof size);
    return fnv(h, &mtime, sizeof mtime);
}

uint64_t ModelCook_Stamp(const char *root, const char *rel, const AssetDatabase *database) {
    unsigned version = VERSION;
    uint64_t h = fnv(FNV_START, &version, sizeof version);
    h = stamp_file(h, root, rel);
    const AssetInfo *a = database ? AssetDatabase_FindPath(database, rel) : NULL;
    for (int i = 0; a && i < a->dep_count; i++) h = stamp_file(h, root, a->deps[i]);
    return h ? h : 1;                                   // 0 means "any" to ModelCook_Read
}

// ---------- Writing ----------

typedef struct { FILE *f; bool ok; } Out;

static void put(Out *o, const void *data, size_t n) {
    if (o->ok && n && fwrite(data, 1, n, o->f) != n) o->ok = false;
}
static void put_i32(Out *o, int32_t v) { put(o, &v, sizeof v); }

static void put_mesh(Out *o, const Mesh *m) {
    int32_t flags = (m->normals ? HAS_NORMALS : 0) | (m->texcoords ? HAS_UV : 0) | (m->texcoords2 ? HAS_UV2 : 0) |
                    (m->tangents ? HAS_TANGENTS : 0) | (m->colors ? HAS_COLORS : 0) | (m->indices ? HAS_INDICES : 0) |
                    (m->boneIndices && m->boneWeights ? HAS_BONES : 0);
    size_t v = (size_t)m->vertexCount;
    put_i32(o, m->vertexCount);
    put_i32(o, m->triangleCount);
    put_i32(o, flags);
    put_i32(o, m->boneCount);
    put(o, m->vertices, v * 3 * sizeof(float));
    if (flags & HAS_NORMALS)  put(o, m->normals, v * 3 * sizeof(float));
    if (flags & HAS_UV)       put(o, m->texcoords, v * 2 * sizeof(float));
    if (flags & HAS_UV2)      put(o, m->texcoords2, v * 2 * sizeof(float));
    if (flags & HAS_TANGENTS) put(o, m->tangents, v * 4 * sizeof(float));
    if (flags & HAS_COLORS)   put(o, m->colors, v * 4);
    if (flags & HAS_INDICES)  put(o, m->indices, (size_t)m->triangleCount * 3 * sizeof(unsigned short));
    if (flags & HAS_BONES)  { put(o, m->boneIndices, v * 4); put(o, m->boneWeights, v * 4 * sizeof(float)); }
}

// A texture's file in the folder 'dir': <hash of its pixels>.ebt, written once and shared
// by every model that uses the same image
static void texture_file(const char *dir, uint64_t hash, char *out, size_t size) {
    snprintf(out, size, "%s/%016llx%s", dir, (unsigned long long)hash, MODEL_COOK_TEX_EXT);
}

// The same picture made ready for a map (texture_cook.h): made on another thread the first time the raw one is loaded, and
// used instead of it from then on
static void ready_file(const char *dir, uint64_t hash, int use, char *out, size_t size) {
    snprintf(out, size, "%s/%016llx.%02x.dds", dir, (unsigned long long)hash, (unsigned)use);
}

static uint64_t put_texture(const char *dir, Texture2D t) {
    if (!t.id || t.id == Render_WhiteImage().id) return 0;
    Image img = LoadImageFromTexture(t);
    if (!img.data) return 0;
    ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    size_t n = (size_t)img.width * (size_t)img.height * 4;
    int32_t size[2] = { img.width, img.height };
    uint64_t h = fnv(fnv(FNV_START, size, sizeof size), img.data, n);
    if (!h) h = 1;
    char path[1100], tmp[1110];
    texture_file(dir, h, path, sizeof path);
    if (!VirtualFiles_Exists(path)) {
        snprintf(tmp, sizeof tmp, "%s.tmp", path);
        Out o = { fopen(tmp, "wb"), true };
        uint32_t magic = TEX_MAGIC;
        if (o.f) {
            put(&o, &magic, sizeof magic);
            put(&o, size, sizeof size);
            put(&o, img.data, n);
            o.ok = fclose(o.f) == 0 && o.ok;
        }
        if (o.f && o.ok) remove(path);                  // Windows' rename does not replace
        if (!o.f || !o.ok || rename(tmp, path) != 0) { remove(tmp); h = 0; }
    }
    UnloadImage(img);
    return h;
}

// What the lit shader takes from a model's own materials
static const int cooked_use[] = { TEX_COLOR, TEX_DATA, TEX_NORMAL, TEX_DATA, TEX_DATA, TEX_COLOR };
static const int cooked_maps[] = { MATERIAL_MAP_DIFFUSE, MATERIAL_MAP_METALNESS, MATERIAL_MAP_NORMAL, MATERIAL_MAP_ROUGHNESS, MATERIAL_MAP_OCCLUSION, MATERIAL_MAP_EMISSION };

static void put_material(Out *o, const char *dir, const Material *mat) {
    for (size_t i = 0; i < sizeof cooked_maps / sizeof *cooked_maps; i++) {
        const MaterialMap *m = &mat->maps[cooked_maps[i]];
        put(o, &m->color, sizeof m->color);
        put(o, &m->value, sizeof m->value);
        uint64_t tex = put_texture(dir, m->texture);
        put(o, &tex, sizeof tex);
    }
}

bool ModelCook_Write(const char *path, uint64_t stamp, const Model *m, const ModelAnimation *clips, int clip_count) {
    char dir[1024], tmp[1040];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) { *slash = '\0'; SaveFile_MakeFolder(dir); }
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    Out o = { fopen(tmp, "wb"), true };
    if (!o.f) return false;
    int bones = (int)m->skeleton.boneCount;
    if (!clips) clip_count = 0;
    uint32_t head[2] = { MAGIC, VERSION };
    put(&o, head, sizeof head);
    put(&o, &stamp, sizeof stamp);
    put_i32(&o, m->meshCount);
    put_i32(&o, m->materialCount);
    put_i32(&o, bones);
    put_i32(&o, clip_count);
    put(&o, &m->transform, sizeof m->transform);
    for (int i = 0; i < m->materialCount; i++) put_material(&o, slash ? dir : ".", &m->materials[i]);
    put(&o, m->meshMaterial, sizeof(int) * (size_t)m->meshCount);
    for (int i = 0; i < m->meshCount; i++) put_mesh(&o, &m->meshes[i]);
    if (bones) {
        put(&o, m->skeleton.bones, sizeof(BoneInfo) * (size_t)bones);
        put(&o, m->skeleton.bindPose, sizeof(Transform) * (size_t)bones);
    }
    for (int i = 0; i < clip_count; i++) {
        const ModelAnimation *a = &clips[i];
        put(&o, a->name, sizeof a->name);
        put_i32(&o, (int32_t)a->boneCount);
        put_i32(&o, a->keyframeCount);
        for (int f = 0; f < a->keyframeCount; f++) put(&o, a->keyframePoses[f], sizeof(Transform) * a->boneCount);
    }
    o.ok = fclose(o.f) == 0 && o.ok;
    if (o.ok) remove(path);                             // Windows' rename does not replace
    if (!o.ok || rename(tmp, path) != 0) { remove(tmp); return false; }
    return true;
}

// ---------- Reading ----------

typedef struct { const unsigned char *p, *end; bool ok; } In;

static bool get(In *in, void *out, size_t n) {
    if (!in->ok || (size_t)(in->end - in->p) < n) { in->ok = false; if (out && n) memset(out, 0, n); return false; }
    if (out && n) memcpy(out, in->p, n);
    in->p += n;
    return true;
}
static int32_t get_i32(In *in) { int32_t v = 0; get(in, &v, sizeof v); return v; }
static bool sane(int32_t v, int32_t max) { return v >= 0 && v <= max; }

// A MemAlloc'd copy of the next n bytes (NULL when n is 0 or the file is short)
static void *get_array(In *in, size_t n) {
    if (!n || !in->ok || (size_t)(in->end - in->p) < n) { if (n) in->ok = false; return NULL; }
    void *d = MemAlloc((unsigned)n);
    if (d) memcpy(d, in->p, n);
    in->p += n;
    return d;
}

static void get_mesh(In *in, Mesh *m) {
    memset(m, 0, sizeof *m);
    m->vertexCount = get_i32(in);
    m->triangleCount = get_i32(in);
    int32_t flags = get_i32(in);
    m->boneCount = get_i32(in);
    if (!sane(m->vertexCount, 1 << 26) || !sane(m->triangleCount, 1 << 26)) { in->ok = false; return; }
    size_t v = (size_t)m->vertexCount;
    m->vertices = get_array(in, v * 3 * sizeof(float));
    if (flags & HAS_NORMALS)  m->normals = get_array(in, v * 3 * sizeof(float));
    if (flags & HAS_UV)       m->texcoords = get_array(in, v * 2 * sizeof(float));
    if (flags & HAS_UV2)      m->texcoords2 = get_array(in, v * 2 * sizeof(float));
    if (flags & HAS_TANGENTS) m->tangents = get_array(in, v * 4 * sizeof(float));
    if (flags & HAS_COLORS)   m->colors = get_array(in, v * 4);
    if (flags & HAS_INDICES)  m->indices = get_array(in, (size_t)m->triangleCount * 3 * sizeof(unsigned short));
    if (flags & HAS_BONES) {
        m->boneIndices = get_array(in, v * 4);
        m->boneWeights = get_array(in, v * 4 * sizeof(float));
        if (m->vertices && (m->animVertices = MemAlloc((unsigned)(v * 3 * sizeof(float)))))   // posed on the CPU
            memcpy(m->animVertices, m->vertices, v * 3 * sizeof(float));
        if (m->normals && (m->animNormals = MemAlloc((unsigned)(v * 3 * sizeof(float)))))
            memcpy(m->animNormals, m->normals, v * 3 * sizeof(float));
    }
}

static Texture2D load_texture(const char *dir, uint64_t hash, int use) {
    Texture2D tex = { 0 };
    char path[1100], ready[1100];
    Picture p;
    ready_file(dir, hash, use, ready, sizeof ready);
    if (TextureCook_Read(ready, 0, Quality_Now()->texture_size, &p)) {
        unsigned id = Render_MakePicture(p.width, p.height, p.levels, p.format, p.data, p.size).id;
        if (id) {
            tex = (Texture2D){ id, p.width, p.height, p.levels, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
            MatCache_Sampling((RenderImage){ id });
        }
        free(p.data);
        if (id) return tex;
    }
    texture_file(dir, hash, path, sizeof path);
    size_t size = 0;
    unsigned char *data = VirtualFiles_ReadFile(path, &size);
    if (!data) return tex;
    uint32_t magic = 0;
    int32_t wh[2] = { 0, 0 };
    if (size >= 12) { memcpy(&magic, data, 4); memcpy(wh, data + 4, 8); }
    if (magic == TEX_MAGIC && sane(wh[0], 16384) && sane(wh[1], 16384) && wh[0] && wh[1] &&
        size - 12 >= (size_t)wh[0] * (size_t)wh[1] * 4) {
        size_t n = (size_t)wh[0] * (size_t)wh[1] * 4;
        unsigned char *px = malloc(n);
        if (px) memcpy(px, data + 12, n);
        TextureCook_Init();
        if (px && TextureCook_FromPixels(px, wh[0], wh[1], use, (TextureSettings){ 0, true }, NULL, &p)) {
            tex = (Texture2D){ Render_MakePicture(p.width, p.height, p.levels, p.format, p.data, p.size).id, p.width, p.height, p.levels, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
            free(p.data);
            if (tex.id) MatCache_Sampling((RenderImage){ tex.id });
            if (tex.id && (wh[0] > 256 || wh[1] > 256) && !VirtualFiles_IsPacked(path) && (px = malloc(n))) {
                memcpy(px, data + 12, n);
                MatCache_Compress(px, wh[0], wh[1], use, ready, (RenderImage){ tex.id });
            }
        }
    }
    VirtualFiles_Free(data);
    return tex;
}

// 'loaded' remembers this model's textures, so materials sharing one load it once
#define COOKED_TEXTURES 256
typedef struct { uint64_t hash[COOKED_TEXTURES]; int use[COOKED_TEXTURES]; Texture2D tex[COOKED_TEXTURES]; int count; } TexCache;

static void get_material(In *in, const char *dir, TexCache *tc, Material *mat) {
    *mat = LoadMaterialDefault();
    for (size_t k = 0; k < sizeof cooked_maps / sizeof *cooked_maps; k++) {
        MaterialMap *m = &mat->maps[cooked_maps[k]];
        uint64_t hash = 0;
        get(in, &m->color, sizeof m->color);
        get(in, &m->value, sizeof m->value);
        get(in, &hash, sizeof hash);
        if (!hash || !in->ok) continue;
        Texture2D tex = { 0 };
        int i = 0;
        while (i < tc->count && (tc->hash[i] != hash || tc->use[i] != cooked_use[k])) i++;
        if (i < tc->count) tex = tc->tex[i];
        else {
            tex = load_texture(dir, hash, cooked_use[k]);
            if (tc->count < COOKED_TEXTURES) { tc->use[tc->count] = cooked_use[k]; tc->hash[tc->count] = hash; tc->tex[tc->count++] = tex; }
        }
        if (tex.id) m->texture = tex;
        else in->ok = false;                             // its texture is gone: cook again
    }
}

static bool read_header(In *in, uint64_t *stamp) {
    uint32_t head[2] = { 0, 0 };
    get(in, head, sizeof head);
    get(in, stamp, sizeof *stamp);
    return in->ok && head[0] == MAGIC && head[1] == VERSION;
}

uint64_t ModelCook_FileStamp(const char *path) {
    size_t size = 0;
    unsigned char *data = VirtualFiles_ReadFile(path, &size);
    if (!data) return 0;
    In in = { data, data + size, true };
    uint64_t stamp = 0;
    bool ok = read_header(&in, &stamp);
    VirtualFiles_Free(data);
    return ok ? stamp : 0;
}

bool ModelCook_Read(const char *path, uint64_t stamp, Model *out, ModelAnimation **clips_out, int *clip_count) {
    *clips_out = NULL;
    *clip_count = 0;
    if (!VirtualFiles_Exists(path)) return false;
    size_t size = 0;
    unsigned char *data = VirtualFiles_ReadFile(path, &size);
    if (!data) return false;
    In in = { data, data + size, true };
    uint64_t have = 0;
    if (!read_header(&in, &have) || (stamp && have != stamp)) { VirtualFiles_Free(data); return false; }
    Model m = { 0 };
    m.meshCount = get_i32(&in);
    m.materialCount = get_i32(&in);
    int32_t bones = get_i32(&in), clips = get_i32(&in);
    get(&in, &m.transform, sizeof m.transform);
    if (!sane(m.meshCount, 1 << 16) || !sane(m.materialCount, 1 << 16) || !sane(bones, 256) || !sane(clips, 1 << 12) ||
        !m.meshCount || !in.ok) {
        VirtualFiles_Free(data);
        return false;
    }
    m.materials = MemAlloc(sizeof(Material) * (unsigned)(m.materialCount ? m.materialCount : 1));
    m.meshes = MemAlloc(sizeof(Mesh) * (unsigned)m.meshCount);
    m.meshMaterial = MemAlloc(sizeof(int) * (unsigned)m.meshCount);
    if (m.materialCount == 0) { m.materialCount = 1; m.materials[0] = LoadMaterialDefault(); }
    else {
        char dir[1024];
        snprintf(dir, sizeof dir, "%s", path);
        char *slash = strrchr(dir, '/');
        if (slash) *slash = '\0'; else snprintf(dir, sizeof dir, ".");
        static TexCache tc;
        tc.count = 0;
        for (int i = 0; i < m.materialCount && in.ok; i++) get_material(&in, dir, &tc, &m.materials[i]);
    }
    get(&in, m.meshMaterial, sizeof(int) * (size_t)m.meshCount);
    for (int i = 0; i < m.meshCount && in.ok; i++) get_mesh(&in, &m.meshes[i]);
    for (int i = 0; i < m.meshCount; i++)
        if (m.meshMaterial[i] < 0 || m.meshMaterial[i] >= m.materialCount) m.meshMaterial[i] = 0;
    if (bones && in.ok) {
        m.skeleton.boneCount = (unsigned)bones;
        m.skeleton.bones = get_array(&in, sizeof(BoneInfo) * (size_t)bones);
        m.skeleton.bindPose = get_array(&in, sizeof(Transform) * (size_t)bones);
        m.currentPose = MemAlloc(sizeof(Transform) * (unsigned)bones);
        m.boneMatrices = MemAlloc(sizeof(Matrix) * (unsigned)bones);
        if (m.skeleton.bindPose && m.currentPose) memcpy(m.currentPose, m.skeleton.bindPose, sizeof(Transform) * (size_t)bones);
        for (int i = 0; m.boneMatrices && i < bones; i++) m.boneMatrices[i] = MatrixIdentity();
    }
    ModelAnimation *anims = clips && in.ok ? MemAlloc(sizeof(ModelAnimation) * (unsigned)clips) : NULL;
    int n = 0;
    for (; anims && n < clips && in.ok; n++) {
        ModelAnimation *a = &anims[n];
        get(&in, a->name, sizeof a->name);
        a->name[sizeof a->name - 1] = '\0';
        int32_t bc = get_i32(&in), frames = get_i32(&in);
        if (bc != bones || !sane(frames, 60 * 60 * 10)) { in.ok = false; break; }
        a->boneCount = (unsigned)bc;
        a->keyframeCount = frames;
        a->keyframePoses = MemAlloc(sizeof(ModelAnimPose) * (unsigned)(frames ? frames : 1));
        for (int f = 0; f < frames; f++) a->keyframePoses[f] = get_array(&in, sizeof(Transform) * (size_t)bc);
    }
    VirtualFiles_Free(data);
    if (!in.ok) {                                       // damaged: drop everything
        if (anims) UnloadModelAnimations(anims, n + (n < clips ? 1 : 0));
        for (int i = 0; i < m.meshCount; i++) if (!m.meshes[i].vertices) m.meshes[i].vertexCount = 0;
        UnloadModel(m);
        return false;
    }
    for (int i = 0; i < m.meshCount; i++) UploadMesh(&m.meshes[i], m.meshes[i].boneWeights != NULL);
    *out = m;
    *clips_out = anims;
    *clip_count = anims ? clips : 0;
    return true;
}

int ModelCook_Textures(const char *path, char (*out)[1100], int max) {
    size_t size = 0;
    unsigned char *data = VirtualFiles_ReadFile(path, &size);
    if (!data) return 0;
    In in = { data, data + size, true };
    uint64_t stamp = 0;
    int n = 0;
    if (read_header(&in, &stamp)) {
        char dir[1024];
        snprintf(dir, sizeof dir, "%s", path);
        char *slash = strrchr(dir, '/');
        if (slash) *slash = '\0'; else snprintf(dir, sizeof dir, ".");
        get_i32(&in);
        int32_t materials = get_i32(&in);
        get(&in, NULL, 2 * sizeof(int32_t) + sizeof(Matrix));
        int maps = (int)(sizeof cooked_maps / sizeof *cooked_maps);
        for (int i = 0; i < materials * maps && in.ok; i++) {       // as put_material has them
            uint64_t hash = 0;
            get(&in, NULL, sizeof(Color) + sizeof(float));
            get(&in, &hash, sizeof hash);
            if (!hash || !in.ok) continue;
            char file[1100];
            ready_file(dir, hash, cooked_use[i % maps], file, sizeof file);
            if (!TextureCook_Fresh(file, 1)) texture_file(dir, hash, file, sizeof file);
            bool seen = false;
            for (int k = 0; k < n && !seen; k++) seen = strcmp(out[k], file) == 0;
            if (!seen && n < max) snprintf(out[n++], sizeof out[0], "%s", file);
        }
    }
    VirtualFiles_Free(data);
    return n;
}
