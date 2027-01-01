#include "engine/sprite2d.h"
#include "engine/profiler.h"
#include "engine/jobs.h"
#include "engine/scene_render.h"
#include "engine/quality.h"
#include "engine/hooks.h"
#include "graphics/material_shader.h"
#include "engine/sky.h"
#include "postfx_internal.h"
#include "engine/assets.h"
#include "engine/terrain.h"
#include "engine/voxelworld.h"
#include "engine/scene.h"
#include "engine/anim_pose.h"
#include "engine/render.h"
#include "engine/water.h"
#include "engine/extra_pass.h"
#include "graphics/decals_internal.h"
#include "engine/log.h"
#include "engine/vfs.h"
#include "engine/editmesh.h"
#include "assets/fbx_model.h"
#include "assets/model_cook.h"
#include "assets/mesh_weld.h"
#include "assets/mesh_simplify.h"
#include <stdatomic.h>
#include "cJSON.h"
#include <raymath.h>
#include "graphics/model_draw.h"
#include "engine/frustum.h"
#include "engine/scatter.h"
#include "graphics/grass.h"
#include "graphics/ground_layers.h"
#include "graphics/occlusion.h"
#include "graphics/water_draw.h"
#include "graphics/wind.h"
#include "graphics/cards.h"
#include "assets/material_cache.h"
#include "graphics/light_volume.h"
#include "graphics/lighting_internal.h"
#include "graphics/shadows_internal.h"
#include "graphics/local_shadows.h"
#include "engine/lighting.h"
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- Boxes ----------

static const BoundingBox UNIT_CUBE = { { -0.5f, -0.5f, -0.5f }, { 0.5f, 0.5f, 0.5f } };
static const BoundingBox EMPTY_BOX = { { FLT_MAX, FLT_MAX, FLT_MAX }, { -FLT_MAX, -FLT_MAX, -FLT_MAX } };

static bool box_empty(BoundingBox b) { return b.min.x > b.max.x; }

static void box_add(BoundingBox *b, Vector3 p) {
    b->min = Vector3Min(b->min, p);
    b->max = Vector3Max(b->max, p);
}

// The AABB of a box put through m: the centre moves with m, and each half size is the sum of how
// far the box's three half sizes reach along that axis (the same box as from its 8 corners)
static BoundingBox box_transform(BoundingBox b, Matrix m) {
    if (b.min.x > b.max.x) return b;
    Vector3 c = Vector3Scale(Vector3Add(b.min, b.max), 0.5f), h = Vector3Scale(Vector3Subtract(b.max, b.min), 0.5f);
    Vector3 at = Vector3Transform(c, m);
    Vector3 r = { fabsf(m.m0) * h.x + fabsf(m.m4) * h.y + fabsf(m.m8) * h.z,
                  fabsf(m.m1) * h.x + fabsf(m.m5) * h.y + fabsf(m.m9) * h.z,
                  fabsf(m.m2) * h.x + fabsf(m.m6) * h.y + fabsf(m.m10) * h.z };
    return (BoundingBox){ Vector3Subtract(at, r), Vector3Add(at, r) };
}

// ---------- Bounds from a file, without GL ----------

static bool json_vec3(const cJSON *a, Vector3 *out) {
    if (cJSON_GetArraySize(a) < 3) return false;
    float v[3];
    for (int i = 0; i < 3; i++) {
        const cJSON *x = cJSON_GetArrayItem(a, i);
        if (!cJSON_IsNumber(x)) return false;
        v[i] = (float)x->valuedouble;
    }
    *out = (Vector3){ v[0], v[1], v[2] };
    return true;
}

// A glTF node's own matrix: "matrix" (column-major, as raylib's), else T * R * S
static Matrix gltf_local(const cJSON *node) {
    const cJSON *mat = cJSON_GetObjectItemCaseSensitive(node, "matrix");
    if (cJSON_GetArraySize(mat) == 16) {
        float a[16];
        for (int i = 0; i < 16; i++) a[i] = (float)cJSON_GetNumberValue(cJSON_GetArrayItem(mat, i));
        return (Matrix){ a[0], a[4], a[8], a[12], a[1], a[5], a[9], a[13],
                         a[2], a[6], a[10], a[14], a[3], a[7], a[11], a[15] };
    }
    Vector3 t = { 0, 0, 0 }, s = { 1, 1, 1 };
    Quaternion r = { 0, 0, 0, 1 };
    json_vec3(cJSON_GetObjectItemCaseSensitive(node, "translation"), &t);
    json_vec3(cJSON_GetObjectItemCaseSensitive(node, "scale"), &s);
    const cJSON *rot = cJSON_GetObjectItemCaseSensitive(node, "rotation");
    if (cJSON_GetArraySize(rot) == 4) {
        r = (Quaternion){ (float)cJSON_GetNumberValue(cJSON_GetArrayItem(rot, 0)),
                          (float)cJSON_GetNumberValue(cJSON_GetArrayItem(rot, 1)),
                          (float)cJSON_GetNumberValue(cJSON_GetArrayItem(rot, 2)),
                          (float)cJSON_GetNumberValue(cJSON_GetArrayItem(rot, 3)) };
    }
    return MatrixMultiply(MatrixMultiply(MatrixScale(s.x, s.y, s.z), QuaternionToMatrix(QuaternionNormalize(r))),
                          MatrixTranslate(t.x, t.y, t.z));
}

// A glTF mesh's bounds: its primitives' POSITION accessors' min/max (required by glTF)
static BoundingBox gltf_mesh_box(const cJSON *gltf, int mesh) {
    BoundingBox box = EMPTY_BOX;
    const cJSON *accessors = cJSON_GetObjectItemCaseSensitive(gltf, "accessors");
    const cJSON *m = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(gltf, "meshes"), mesh);
    const cJSON *prim;
    cJSON_ArrayForEach(prim, cJSON_GetObjectItemCaseSensitive(m, "primitives")) {
        const cJSON *attrs = cJSON_GetObjectItemCaseSensitive(prim, "attributes");
        const cJSON *pos = cJSON_GetObjectItemCaseSensitive(attrs, "POSITION");
        if (!cJSON_IsNumber(pos)) continue;
        const cJSON *acc = cJSON_GetArrayItem(accessors, pos->valueint);
        Vector3 lo, hi;
        if (json_vec3(cJSON_GetObjectItemCaseSensitive(acc, "min"), &lo) &&
            json_vec3(cJSON_GetObjectItemCaseSensitive(acc, "max"), &hi)) {
            box_add(&box, lo);
            box_add(&box, hi);
        }
    }
    return box;
}

// Like raylib's glTF loader: every node with a mesh, placed by its world matrix (meshes
// no node uses are taken as they are when no node has a mesh)
static BoundingBox gltf_bounds(const char *json, size_t len) {
    BoundingBox box = EMPTY_BOX;
    cJSON *gltf = cJSON_ParseWithLength(json, len);
    if (!gltf) return box;
    const cJSON *nodes = cJSON_GetObjectItemCaseSensitive(gltf, "nodes");
    int n = cJSON_GetArraySize(nodes);
    int *parent = n > 0 ? malloc(sizeof(int) * (size_t)n) : NULL;
    bool any_node = false;
    if (parent) {
        for (int i = 0; i < n; i++) parent[i] = -1;
        for (int i = 0; i < n; i++) {
            const cJSON *ch;
            cJSON_ArrayForEach(ch, cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(nodes, i), "children"))
                if (cJSON_IsNumber(ch) && ch->valueint >= 0 && ch->valueint < n) parent[ch->valueint] = i;
        }
        for (int i = 0; i < n; i++) {
            const cJSON *node = cJSON_GetArrayItem(nodes, i);
            const cJSON *mesh = cJSON_GetObjectItemCaseSensitive(node, "mesh");
            if (!cJSON_IsNumber(mesh)) continue;
            any_node = true;
            BoundingBox mb = gltf_mesh_box(gltf, mesh->valueint);
            if (box_empty(mb)) continue;
            Matrix world = gltf_local(node);
            for (int p = parent[i], depth = 0; p >= 0 && depth < n; p = parent[p], depth++)
                world = MatrixMultiply(world, gltf_local(cJSON_GetArrayItem(nodes, p)));
            BoundingBox wb = box_transform(mb, world);
            box_add(&box, wb.min);
            box_add(&box, wb.max);
        }
        free(parent);
    }
    if (!any_node) {
        int meshes = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(gltf, "meshes"));
        for (int i = 0; i < meshes; i++) {
            BoundingBox mb = gltf_mesh_box(gltf, i);
            if (!box_empty(mb)) { box_add(&box, mb.min); box_add(&box, mb.max); }
        }
    }
    cJSON_Delete(gltf);
    return box;
}

static uint32_t read_u32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static BoundingBox obj_bounds(const char *text) {
    BoundingBox box = EMPTY_BOX;
    for (const char *line = text; line && *line; line = strchr(line, '\n'), line = line ? line + 1 : NULL) {
        Vector3 v;
        if (line[0] == 'v' && (line[1] == ' ' || line[1] == '\t') &&
            sscanf(line + 2, "%f %f %f", &v.x, &v.y, &v.z) == 3)
            box_add(&box, v);
    }
    return box;
}

// ---------- Model loaders (scene_render.h) ----------

#define MAX_LOADERS 16
static ModelLoader loaders[MAX_LOADERS] = {
    { EDITMESH_EXT, EditMesh_LoadModel, EditMesh_FileBounds },     // editable meshes (editmesh.h)
};
static int loader_count = 1;

bool ModelCache_AddLoader(const ModelLoader *l) {
    if (!l || !l->ext || !l->load || loader_count >= MAX_LOADERS) return false;
    for (int i = 0; i < loader_count; i++)
        if (strcmp(loaders[i].ext, l->ext) == 0) { loaders[i] = *l; return true; }
    loaders[loader_count++] = *l;
    return true;
}

static const ModelLoader *find_loader(const char *path) {
    for (int i = loader_count - 1; i >= 0; i--) if (IsFileExtension(path, loaders[i].ext)) return &loaders[i];
    return NULL;
}

// Empty if the file cannot be read or its format is not one we can read without GL
static BoundingBox file_bounds(const char *full) {
    size_t len = 0;
    BoundingBox box = EMPTY_BOX;
    const ModelLoader *loader = find_loader(full);
    if (loader) { if (!loader->bounds || !loader->bounds(full, &box)) box = EMPTY_BOX; return box; }
    if (!IsFileExtension(full, ".gltf;.glb;.obj;.fbx")) return box;
    char *data = (char *)VirtualFiles_ReadFile(full, &len);      // a mounted pack, or disk
    if (!data) return box;
    const unsigned char *u = (const unsigned char *)data;
    if (IsFileExtension(full, ".fbx")) { if (!FbxModel_Bounds(u, len, &box)) box = EMPTY_BOX; }
    else if (IsFileExtension(full, ".obj")) box = obj_bounds(data);
    else if (len >= 20 && memcmp(data, "glTF", 4) == 0) {           // .glb: header, then the JSON chunk
        uint32_t chunk = read_u32(u + 12);
        if (read_u32(u + 16) == 0x4E4F534Au && chunk <= len - 20) box = gltf_bounds(data + 20, chunk);
    } else box = gltf_bounds(data, len);
    VirtualFiles_Free(data);
    return box;
}

// ---------- The cache ----------

#define MAX_LIVE_CACHES 8
static ModelCache *live_caches[MAX_LIVE_CACHES];
static bool bone_matrix(const World *world, Entity me, const char *bone, Matrix *out, void *user);

typedef struct CacheEntry CacheEntry;
struct CacheEntry {
    char       *path;          // our own copy
    Model       model;         // valid when loaded
    bool        loaded;        // model is this path's own (else Get gives the placeholder)
    bool        warned;        // already logged as missing/bad
    BoundingBox bounds;        // local
    long        mtime;         // of the file when last loaded, 0 if it did not exist
    bool        cooked;        // loaded from a cooked file (model_cook.h)
    bool        generated;     // a path starting "gen:": made in memory (ModelCache_SetGenerated), never read from a file
    unsigned    loads;         // how many times it has been (re)loaded or generated
    Vector3    *tris;          // ModelCache_Triangles, made when first asked for
    Vector3    *tris_old;      // a generated model's last triangles, kept until the new ones exist (physics tells a changed mesh by its address)
    int         tri_count;
    ModelAnimation *clips;     // loaded when an Animator first asks
    int         clip_count;
    bool        posed;         // the GPU holds an animated pose, not the rest pose
    RenderImage bone_tex;      // every frame of every clip as bone matrices, for skinning on the GPU (made when first wanted)
    int        *clip_row;      // per clip: its first row in bone_tex
    bool        bake_tried;
    int         anim_count;    // animated copies seen this frame (Scene_SetGpuSkinning)
    // Import settings (its .meta "settings": { "slots": [ { "material", "texture" } ] })
    long        meta_mtime;
    Vector3    *middle;        // each mesh's middle (mesh_middle), when it was loaded for the middle_loads'th time
    unsigned    middle_loads;
    struct { int first, n; } *cover;   // each mesh's largest triangles in cover_at, for hiding what is behind them (cover_of)
    Vector3    *cover_at;
    unsigned    cover_loads;
    int         slot_n;
    char        (*slot_mat)[128];
    char        (*slot_tex)[128];
    // Simplified copies (see "Simplified copies" below)
    int8_t      simplify;      // .meta "simplify": -1 as the project says, 0 never, 1 always
    CacheEntry *lod[2];        // the copies, entries of their own ("auto:N:<path>"), once made
    uint8_t     lod_state[2];  // LOD_*
    unsigned    lod_gen;       // counts resets, so a copy still being made for an older model is thrown away
    bool        is_lod;
};

static void skin_free(CacheEntry *e);

typedef struct LodJob LodJob;

struct ModelCache {
    LodJob      *jobs;         // simplified copies being made
    JobCounter   job_counter;
    int          job_n;
    int          lods_made;
    char        *root;
    bool         gpu;
    bool         cook;         // keep cooked models in <root>/.ebcache (model_cook.h)
    CacheEntry **slots;        // open addressing, linear probing; entries never move
    int          cap, count;   // cap is a power of two
    Model        placeholder;
    bool         has_placeholder;
    Model        sheet;                 // a unit square lying flat: every Water is this, scaled
    bool         has_sheet;
};

static uint32_t hash_str(const char *s) {
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    return h;
}

static int find_slot(CacheEntry *const *slots, int cap, const char *path) {
    int i = (int)(hash_str(path) & (uint32_t)(cap - 1));
    while (slots[i] && strcmp(slots[i]->path, path) != 0) i = (i + 1) & (cap - 1);
    return i;
}

static void grow(ModelCache *c) {
    int cap = c->cap ? c->cap * 2 : 64;
    CacheEntry **slots = calloc((size_t)cap, sizeof *slots);
    if (!slots) return;
    for (int i = 0; i < c->cap; i++)
        if (c->slots[i]) slots[find_slot(slots, cap, c->slots[i]->path)] = c->slots[i];
    free(c->slots);
    c->slots = slots;
    c->cap = cap;
}

void ModelCache_FullPath(const ModelCache *c, const char *path, char *out, size_t size) {
    const char *resolved = Asset_IsRef(path) ? Assets_Resolve(c->root, path) : path;
    if (resolved) path = resolved;                      // an unknown asset: reported missing
    bool absolute = path[0] == '/' || path[0] == '\\' || (path[0] && path[1] == ':');
    if (absolute || !c->root[0]) snprintf(out, size, "%s", path);
    else snprintf(out, size, "%s/%s", c->root, path);
}

static BoundingBox model_bounds(Model m) {
    BoundingBox box = EMPTY_BOX;
    for (int i = 0; i < m.meshCount; i++) {
        if (!m.meshes[i].vertices || m.meshes[i].vertexCount <= 0) continue;
        BoundingBox mb = box_transform(GetMeshBoundingBox(m.meshes[i]), m.transform);
        box_add(&box, mb.min);
        box_add(&box, mb.max);
    }
    return box;
}

// A clip made for other bones would break the pose: drop them all
static void check_clips(CacheEntry *e) {
    for (int i = 0; i < e->clip_count; i++)
        if (!IsModelAnimationValid(e->model, e->clips[i])) {
            Log_Error("ModelCache: '%s': its clips do not fit its skeleton", e->path);
            UnloadModelAnimations(e->clips, e->clip_count);
            e->clips = NULL;
            e->clip_count = 0;
            return;
        }
}

// The model (and its clips, into e) from its cooked file when that is current, else from
// its source file, which is then cooked for next time (model_cook.h)
static Model load_model(ModelCache *c, CacheEntry *e, const char *full) {
    char cook[1100] = "";
    uint64_t stamp = 0;
    const char *rel = Asset_IsRef(e->path) ? Assets_Resolve(c->root, e->path) : e->path;
    bool absolute = rel && (rel[0] == '/' || rel[0] == '\\' || (rel[0] && rel[1] == ':'));
    Model m = { 0 };
    e->cooked = false;
    const ModelLoader *loader = find_loader(full);
    if (loader) {                                       // a format of its own: not cooked
        if (!loader->load(full, &m)) m = (Model){ 0 };
        return m;
    }
    if (VirtualFiles_IsPacked(full)) {                           // an exported game: cooked next to it
        snprintf(cook, sizeof cook, "%s%s", full, MODEL_COOK_EXT);
        e->cooked = ModelCook_Read(cook, 0, &m, &e->clips, &e->clip_count);
        cook[0] = '\0';
    } else if (c->cook && rel && rel[0] && !absolute) {
        ModelCook_CachePath(c->root, rel, cook, sizeof cook);
        stamp = ModelCook_Stamp(c->root, rel, Assets_Current());
        e->cooked = ModelCook_Read(cook, stamp, &m, &e->clips, &e->clip_count);
    }
    if (e->cooked) return m;
    m = VirtualFiles_LoadModel(full);
    MeshWeld_Model(&m);
    e->clips = VirtualFiles_LoadModelAnimations(full, &e->clip_count);
    if (!e->clips) e->clip_count = 0;
    if (cook[0] && IsModelValid(m) && m.meshCount > 0 && !ModelCook_Write(cook, stamp, &m, e->clips, e->clip_count)) {
        Log_Error("ModelCache: cannot write %s", cook);
        return m;
    }
    bool big = false;
    for (int i = 0; cook[0] && i < m.materialCount; i++)
        for (int k = 0; m.materials[i].maps && k <= MATERIAL_MAP_EMISSION; k++) big |= m.materials[i].maps[k].texture.width > 256 || m.materials[i].maps[k].texture.height > 256;
    Model again = { 0 };
    ModelAnimation *clips = NULL;
    int clip_count = 0;
    if (big && ModelCook_Read(cook, stamp, &again, &clips, &clip_count)) {      // its large pictures get compressed from there
        for (int i = 0; i < m.materialCount; i++)
            for (int k = 0; m.materials[i].maps && k <= MATERIAL_MAP_EMISSION; k++) UnloadTexture(m.materials[i].maps[k].texture);
        UnloadModel(m);
        if (e->clips) UnloadModelAnimations(e->clips, e->clip_count);
        e->clips = clips;
        e->clip_count = clip_count;
        return again;
    }
    return m;
}

// The slot materials and textures from the model's meta file (import settings)
static void lod_reset(CacheEntry *e);

static void read_slots(ModelCache *c, CacheEntry *e) {
    char full[1024], meta[1100];
    ModelCache_FullPath(c, e->path, full, sizeof full);
    snprintf(meta, sizeof meta, "%s.meta", full);
    free(e->slot_mat); free(e->slot_tex);
    e->slot_mat = NULL; e->slot_tex = NULL; e->slot_n = 0;
    e->simplify = -1;
    lod_reset(e);
    e->meta_mtime = VirtualFiles_ModTime(meta);
    if (!e->meta_mtime) return;
    cJSON *doc = VirtualFiles_LoadJSON(meta);
    const char *how = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(doc, "settings"), "simplify"));
    if (how) e->simplify = strcmp(how, "on") == 0 ? 1 : strcmp(how, "off") == 0 ? 0 : -1;
    const cJSON *slots = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(doc, "settings"), "slots");
    int n = cJSON_IsArray(slots) ? cJSON_GetArraySize(slots) : 0;
    if (n > 0 && (e->slot_mat = calloc((size_t)n, sizeof *e->slot_mat)) && (e->slot_tex = calloc((size_t)n, sizeof *e->slot_tex))) {
        e->slot_n = n;
        for (int i = 0; i < n; i++) {
            const cJSON *it = cJSON_GetArrayItem(slots, i);
            const char *m = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(it, "material"));
            const char *t = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(it, "texture"));
            snprintf(e->slot_mat[i], sizeof e->slot_mat[i], "%s", m ? m : "");
            snprintf(e->slot_tex[i], sizeof e->slot_tex[i], "%s", t ? t : "");
        }
    }
    cJSON_Delete(doc);
}

// (Re)loads an entry from its file
static void load_entry(ModelCache *c, CacheEntry *e) {
    if (e->generated) return;                              // nothing to read: it is set from code
    char full[1024];
    ModelCache_FullPath(c, e->path, full, sizeof full);
    if (e->loaded) { UnloadModel(e->model); e->loaded = false; }
    free(e->tris);
    e->tris = NULL;
    e->tri_count = 0;
    if (e->clips) { skin_free(e); UnloadModelAnimations(e->clips, e->clip_count); }
    e->clips = NULL;
    e->clip_count = 0;
    e->posed = false;
    bool live = EditMesh_Live(full) != NULL;               // a mesh being made in memory (editor, scripts)
    bool exists = live || VirtualFiles_Exists(full);
    e->mtime = exists && !live ? VirtualFiles_ModTime(full) : 0;
    e->bounds = EMPTY_BOX;
    read_slots(c, e);
    if (exists && c->gpu) {
        Model m = load_model(c, e, full);
        if (IsModelValid(m) && m.meshCount > 0) {
            for (int i = 0; i < m.meshCount; i++) {        // skinned meshes are posed on the CPU
                Mesh *mesh = &m.meshes[i];
                size_t bytes = sizeof(float) * 3 * (size_t)mesh->vertexCount;
                if (!mesh->boneWeights || !mesh->vertices) continue;
                if (!mesh->animVertices && (mesh->animVertices = MemAlloc((unsigned)bytes))) memcpy(mesh->animVertices, mesh->vertices, bytes);
                if (mesh->normals && !mesh->animNormals && (mesh->animNormals = MemAlloc((unsigned)bytes))) memcpy(mesh->animNormals, mesh->normals, bytes);
            }
            e->model = m;
            e->loaded = true;
            e->bounds = model_bounds(m);
            check_clips(e);
        } else {
            if (m.meshCount > 0 || m.materialCount > 0) UnloadModel(m);
            if (e->clips) { skin_free(e); UnloadModelAnimations(e->clips, e->clip_count); }
            e->clips = NULL;
            e->clip_count = 0;
        }
    } else if (exists) {
        e->bounds = file_bounds(full);
    }
    bool bad = !exists || (c->gpu && !e->loaded);
    if (bad && !e->warned) {
        const char *why = exists ? "cannot load it" : Assets_Problem(c->root, e->path);
        Log_Error("Missing model: %s: %s; drawing a magenta checker cube in its place", e->path, why ? why : "no such file");
        e->warned = true;
    }
    if (!bad) e->warned = false;
    if (box_empty(e->bounds)) e->bounds = UNIT_CUBE;       // missing, bad, or unknown without GL
    e->loads++;
}


// ---------- Skinning on the GPU ----------
// A model's clips are baked into one texture the first time a crowd wants it: a row per frame, three texels per bone (the rows of the
// bone's 3 x 4 matrix, as raylib's skinning applies them). A copy then needs only which rows to read, so many animated copies are one
// instanced draw, each with its own clip, time and crossfade, and no vertex ever goes back to the GPU.
#define SKIN_MAX_SIDE 16384
static void skin_free(CacheEntry *e) {
    if (e->bone_tex.id) Render_FreeImage(e->bone_tex);
    e->bone_tex = (RenderImage){ 0 };
    free(e->clip_row);
    e->clip_row = NULL;
    e->bake_tried = false;
}

static Matrix transform_matrix(Transform t) {
    return MatrixMultiply(MatrixMultiply(MatrixScale(t.scale.x, t.scale.y, t.scale.z), QuaternionToMatrix(t.rotation)),
                          MatrixTranslate(t.translation.x, t.translation.y, t.translation.z));
}

static bool skin_ready(CacheEntry *e) {
    if (e->bone_tex.id) return true;
    if (e->bake_tried || !e->loaded) return false;
    e->bake_tried = true;
    const Model *m = &e->model;
    int bones = m->skeleton.boneCount, rows = 0;
    if (bones <= 0 || bones * 3 > SKIN_MAX_SIDE || !m->skeleton.bindPose || e->clip_count <= 0) return false;
    bool any = false;
    for (int i = 0; i < m->meshCount; i++) {
        const Mesh *mesh = &m->meshes[i];
        if (!mesh->boneWeights || !mesh->boneIndices) continue;
        if (!mesh->vboId || !mesh->vboId[7] || !mesh->vboId[8]) {            // the bones and weights as floats, for the shader
            int n = mesh->vertexCount;
            float *ids = malloc(sizeof(float) * 4 * (size_t)n);
            if (!ids || !mesh->vboId) { free(ids); return false; }
            for (int k = 0; k < n * 4; k++) ids[k] = mesh->boneIndices[k];
            ((Mesh *)mesh)->vboId[7] = Render_MakeBuffer(ids, n * 16, false).id;
            ((Mesh *)mesh)->vboId[8] = Render_MakeBuffer(mesh->boneWeights, n * 16, false).id;
            free(ids);
        }
        any = true;
    }
    if (!any) return false;
    for (int c = 0; c < e->clip_count; c++) {
        if (e->clips[c].keyframeCount <= 0 || !e->clips[c].keyframePoses || (int)e->clips[c].boneCount != bones) return false;
        rows += e->clips[c].keyframeCount;
    }
    if (rows <= 0 || rows > SKIN_MAX_SIDE) return false;
    int width = bones * 3;
    float *px = malloc(sizeof(float) * 4 * (size_t)width * (size_t)rows);
    int *first = malloc(sizeof(int) * (size_t)e->clip_count);
    if (!px || !first) { free(px); free(first); return false; }
    Matrix *inv = malloc(sizeof(Matrix) * (size_t)bones);
    if (!inv) { free(px); free(first); return false; }
    for (int b = 0; b < bones; b++) inv[b] = MatrixInvert(transform_matrix(m->skeleton.bindPose[b]));
    int row = 0;
    for (int c = 0; c < e->clip_count; c++) {
        first[c] = row;
        for (int f = 0; f < e->clips[c].keyframeCount; f++, row++)
            for (int b = 0; b < bones; b++) {
                Matrix k = MatrixMultiply(inv[b], transform_matrix(e->clips[c].keyframePoses[f][b]));
                float *o = px + ((size_t)row * (size_t)width + (size_t)b * 3) * 4;
                o[0] = k.m0; o[1] = k.m4; o[2] = k.m8;  o[3] = k.m12;
                o[4] = k.m1; o[5] = k.m5; o[6] = k.m9;  o[7] = k.m13;
                o[8] = k.m2; o[9] = k.m6; o[10] = k.m10; o[11] = k.m14;
            }
    }
    free(inv);
    e->bone_tex = Render_MakeDataImage(width, rows, px);
    free(px);
    if (!e->bone_tex.id) { free(first); return false; }
    e->clip_row = first;
    return true;
}

static CacheEntry *entry_of(ModelCache *c, const char *path) {
    if (!c || !path || !path[0]) return NULL;
    if (c->cap) {
        CacheEntry *e = c->slots[find_slot(c->slots, c->cap, path)];
        if (e) return e;
    }
    if ((c->count + 1) * 4 > c->cap * 3) grow(c);       // at most 3/4 full
    if ((c->count + 1) * 4 > c->cap * 3) return NULL;   // out of memory
    CacheEntry *e = calloc(1, sizeof *e);
    if (!e || !(e->path = malloc(strlen(path) + 1))) { free(e); return NULL; }
    strcpy(e->path, path);
    if (strncmp(path, "gen:", 4) == 0 || strncmp(path, "auto:", 5) == 0) { e->generated = true; e->warned = true; e->bounds = EMPTY_BOX; }
    else load_entry(c, e);
    c->slots[find_slot(c->slots, c->cap, path)] = e;
    c->count++;
    return e;
}

// Generated models (scene_render.h): meshes and the array of materials belong to the cache; a
// material's textures may be borrowed from another model, so they are not unloaded here
static void unload_generated(Model *m) {
    for (int i = 0; i < m->meshCount; i++) UnloadMesh(m->meshes[i]);
    for (int i = 0; i < m->materialCount; i++) MemFree(m->materials[i].maps);
    MemFree(m->meshes);
    MemFree(m->materials);
    MemFree(m->meshMaterial);
    *m = (Model){ 0 };
}

bool ModelCache_SetGenerated(ModelCache *c, const char *path, const Model *model) {
    if (!c || !c->gpu || !path || strncmp(path, "gen:", 4) != 0) return false;
    CacheEntry *e = entry_of(c, path);
    if (!e || !e->generated) return false;
    if (e->loaded) { unload_generated(&e->model); e->loaded = false; }
    free(e->tris_old);
    e->tris_old = e->tris;
    e->tris = NULL;
    e->tri_count = 0;
    e->bounds = EMPTY_BOX;
    e->loads++;
    if (!model || model->meshCount <= 0) return true;
    e->model = *model;
    e->loaded = true;
    e->bounds = model_bounds(e->model);
    return true;
}

// ---------- Simplified copies ----------
// A big model is drawn from a simpler copy of itself when it is far away (made once, on a job thread, the first time it is seen
// that far): a quarter of its triangles from a distance of about 8 times its size, a sixteenth from about 24 times. The copy is
// made by MeshSimplify (mesh_simplify.h), keeps the model's materials and slots (they are the model's own, shared) and is a cache
// entry of its own, "auto:<level>:<path>", so everything that draws an entry draws it. Not for animated models (their meshes are
// posed), and not for a model with a ModelLod (its own list wins). Switched off for all models by Scene_SetAutoLod, or for one by
// "simplify": "off" in its .meta settings ("on" makes one worth it at any size).
enum { LOD_UNTRIED, LOD_BUILDING, LOD_READY, LOD_NONE };
#define MAX_MATERIAL_MAPS 12               // as raylib allocates a material's maps

static bool auto_lod_project = true;              // Scene_SetAutoLod
static int  auto_lod_min_triangles = 3000;

void Scene_SetAutoLod(bool on, int min_triangles) { auto_lod_project = on; auto_lod_min_triangles = min_triangles > 0 ? min_triangles : 3000; }
bool Scene_AutoLod(void) { return auto_lod_project; }

struct LodJob {
    LodJob    *next;
    CacheEntry *base;
    int        level;
    unsigned   gen;
    Mesh      *src, *out;
    int        n;
    float      ratio;
    atomic_int done;
};

static void cpu_free(Mesh *m) {                  // (UnloadMesh also talks to the GPU, which a job thread must not)
    MemFree(m->vertices); MemFree(m->texcoords); MemFree(m->texcoords2); MemFree(m->normals); MemFree(m->tangents);
    MemFree(m->colors); MemFree(m->indices);
    *m = (Mesh){ 0 };
}

static void lod_job_run(void *data) {
    LodJob *j = data;
    for (int i = 0; i < j->n; i++) {
        Mesh simple;
        if (MeshSimplify(&j->src[i], j->ratio, &simple)) { j->out[i] = simple; cpu_free(&j->src[i]); }
        else { j->out[i] = j->src[i]; j->src[i] = (Mesh){ 0 }; }
    }
    atomic_store_explicit(&j->done, 1, memory_order_release);
}

static void lod_job_free(LodJob *j) {
    for (int i = 0; i < j->n; i++) { cpu_free(&j->src[i]); cpu_free(&j->out[i]); }
    free(j->src); free(j->out); free(j);
}

// Forgets the copies (the model was loaded again, or its settings changed): they are made again when wanted
static void lod_reset(CacheEntry *e) {
    for (int l = 0; l < 2; l++) {
        CacheEntry *x = e->lod[l];
        if (x && x->loaded) { unload_generated(&x->model); x->loaded = false; x->loads++; }
        e->lod_state[l] = LOD_UNTRIED;
    }
    e->lod_gen++;
}

static int model_triangles(const Model *m) {
    int n = 0;
    for (int i = 0; i < m->meshCount; i++) n += m->meshes[i].vertices ? MeshSimplify_Triangles(&m->meshes[i]) : 0;
    return n;
}

// Starts making the copy for 'level' (0 or 1) of a loaded model. Main thread.
static void lod_request(ModelCache *c, CacheEntry *base, int level) {
    if (!base || level < 0 || level > 1 || base->lod_state[level] != LOD_UNTRIED) return;
    bool want = base->simplify >= 0 ? base->simplify == 1 : auto_lod_project;
    const Model *m = &base->model;
    int tris = base->loaded ? model_triangles(m) : 0;
    bool skinned = false;
    for (int i = 0; i < m->meshCount && base->loaded; i++) skinned |= m->meshes[i].boneWeights != NULL;
    if (!want || !base->loaded || base->generated || skinned || base->clip_count > 0 ||
        tris < (base->simplify == 1 ? 200 : auto_lod_min_triangles)) { base->lod_state[level] = LOD_NONE; return; }
    if (c->job_n >= 3) return;                                    // three at a time; this one is asked for again next frame
    LodJob *j = calloc(1, sizeof *j);
    if (j) { j->src = calloc((size_t)m->meshCount, sizeof *j->src); j->out = calloc((size_t)m->meshCount, sizeof *j->out); }
    if (!j || !j->src || !j->out) { if (j) { free(j->src); free(j->out); free(j); } return; }
    j->base = base; j->level = level; j->gen = base->lod_gen; j->n = m->meshCount;
    j->ratio = level == 0 ? 0.25f : 0.0625f;
    for (int i = 0; i < m->meshCount; i++) j->src[i] = m->meshes[i].vertices ? MeshSimplify_Copy(&m->meshes[i]) : (Mesh){ 0 };
    j->next = c->jobs;
    c->jobs = j;
    c->job_n++;
    base->lod_state[level] = LOD_BUILDING;
    Jobs_Run(lod_job_run, j, &c->job_counter);
}

// A finished job becomes an entry (or nothing, when it did not come to enough)
static void lod_adopt(ModelCache *c, LodJob *j) {
    CacheEntry *base = j->base;
    if (j->gen != base->lod_gen || !base->loaded) return;         // for a model that has changed since
    int before = model_triangles(&base->model), after = 0;
    for (int i = 0; i < j->n; i++) after += j->out[i].vertices ? MeshSimplify_Triangles(&j->out[i]) : 0;
    if (after <= 0 || after > before * 3 / 4) { base->lod_state[j->level] = LOD_NONE; return; }
    const Model *bm = &base->model;
    Model m = { 0 };
    m.transform = bm->transform;
    m.meshCount = j->n;
    m.meshes = MemAlloc((unsigned)j->n * sizeof(Mesh));
    m.meshMaterial = MemAlloc((unsigned)j->n * sizeof(int));
    m.materialCount = bm->materialCount;
    m.materials = MemAlloc((unsigned)(bm->materialCount > 0 ? bm->materialCount : 1) * sizeof(Material));
    if (!m.meshes || !m.meshMaterial || !m.materials) { MemFree(m.meshes); MemFree(m.meshMaterial); MemFree(m.materials); base->lod_state[j->level] = LOD_NONE; return; }
    for (int i = 0; i < j->n; i++) {
        m.meshes[i] = j->out[i];
        j->out[i] = (Mesh){ 0 };
        m.meshMaterial[i] = bm->meshMaterial ? bm->meshMaterial[i] : 0;
        if (m.meshes[i].vertices) UploadMesh(&m.meshes[i], false);
    }
    for (int i = 0; i < bm->materialCount; i++) {                 // the model's own materials, textures shared (lod_sync keeps them so)
        m.materials[i] = bm->materials[i];
        m.materials[i].maps = MemAlloc(MAX_MATERIAL_MAPS * sizeof(MaterialMap));
        if (m.materials[i].maps && bm->materials[i].maps) memcpy(m.materials[i].maps, bm->materials[i].maps, MAX_MATERIAL_MAPS * sizeof(MaterialMap));
    }
    char path[1100];
    snprintf(path, sizeof path, "auto:%d:%s", j->level + 1, base->path);
    CacheEntry *e = entry_of(c, path);
    if (!e) { unload_generated(&m); base->lod_state[j->level] = LOD_NONE; return; }
    if (e->loaded) unload_generated(&e->model);
    e->is_lod = true;
    e->model = m;
    e->loaded = true;
    e->bounds = base->bounds;
    e->loads++;
    free(e->slot_mat); free(e->slot_tex);
    e->slot_mat = NULL; e->slot_tex = NULL; e->slot_n = 0;
    if (base->slot_n > 0 && (e->slot_mat = calloc((size_t)base->slot_n, sizeof *e->slot_mat)) && (e->slot_tex = calloc((size_t)base->slot_n, sizeof *e->slot_tex))) {
        memcpy(e->slot_mat, base->slot_mat, (size_t)base->slot_n * sizeof *e->slot_mat);
        memcpy(e->slot_tex, base->slot_tex, (size_t)base->slot_n * sizeof *e->slot_tex);
        e->slot_n = base->slot_n;
    }
    base->lod[j->level] = e;
    base->lod_state[j->level] = LOD_READY;
    c->lods_made++;
}

// Every frame, before the visibility test (main thread): takes in the copies that are finished, and lets the ready ones follow their
// model's materials (a texture that is swapped or streamed in the model is the copy's too)
static void lod_poll(ModelCache *c) {
    if (!c || !c->gpu) return;
    for (LodJob **at = &c->jobs; *at;) {
        LodJob *j = *at;
        if (!atomic_load_explicit(&j->done, memory_order_acquire)) { at = &j->next; continue; }
        *at = j->next;
        c->job_n--;
        lod_adopt(c, j);
        lod_job_free(j);
    }
    if (!c->lods_made) return;
    for (int i = 0; i < c->cap; i++) {
        CacheEntry *b = c->slots[i];
        if (!b || b->is_lod || !b->loaded) continue;
        for (int l = 0; l < 2; l++) {
            CacheEntry *x = b->lod_state[l] == LOD_READY ? b->lod[l] : NULL;
            if (!x || !x->loaded) continue;
            for (int k = 0; k < x->model.materialCount && k < b->model.materialCount; k++)
                if (x->model.materials[k].maps && b->model.materials[k].maps) {
                    memcpy(x->model.materials[k].maps, b->model.materials[k].maps, MAX_MATERIAL_MAPS * sizeof(MaterialMap));
                    x->model.materials[k].shader = b->model.materials[k].shader;
                }
        }
    }
}

int ModelCache_SimplifiedTriangles(ModelCache *c, const char *path, int level) {
    CacheEntry *e = c && path && path[0] && c->cap && level >= 1 && level <= 2 ? c->slots[find_slot(c->slots, c->cap, path)] : NULL;
    if (!e || e->lod_state[level - 1] != LOD_READY || !e->lod[level - 1] || !e->lod[level - 1]->loaded) return 0;
    return model_triangles(&e->lod[level - 1]->model);
}

unsigned ModelCache_Loads(ModelCache *c, const char *path) {
    CacheEntry *e = c && path && path[0] && c->cap ? c->slots[find_slot(c->slots, c->cap, path)] : NULL;
    return e ? e->loads : 0;
}

bool ModelCache_Gpu(const ModelCache *c) { return c && c->gpu; }

ModelCache *ModelCache_Create(const char *root, bool gpu) {
    ModelCache *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    if (!root) root = "";
    c->root = malloc(strlen(root) + 1);
    if (!c->root) { free(c); return NULL; }
    strcpy(c->root, root);
    size_t n = strlen(c->root);
    while (n > 1 && (c->root[n - 1] == '/' || c->root[n - 1] == '\\')) c->root[--n] = 0;
    c->gpu = gpu;
    c->cook = gpu && c->root[0] && !VirtualFiles_IsPacked(c->root);
    for (int i = 0; i < MAX_LIVE_CACHES; i++)
        if (!live_caches[i]) { live_caches[i] = c; break; }
    Scene_SetBoneResolver(bone_matrix, NULL);
    return c;
}

void ModelCache_Destroy(ModelCache *c) {
    if (!c) return;
    Jobs_Wait(&c->job_counter);                            // simplified copies still being made
    while (c->jobs) { LodJob *j = c->jobs; c->jobs = j->next; lod_job_free(j); }
    for (int i = 0; i < MAX_LIVE_CACHES; i++) if (live_caches[i] == c) live_caches[i] = NULL;
    for (int i = 0; i < c->cap; i++) {
        CacheEntry *e = c->slots[i];
        if (!e) continue;
        if (e->loaded) { if (e->generated) unload_generated(&e->model); else UnloadModel(e->model); }
        free(e->tris);
        free(e->tris_old);
        if (e->clips) { skin_free(e); UnloadModelAnimations(e->clips, e->clip_count); }
        free(e->slot_mat);
        free(e->middle); free(e->cover); free(e->cover_at);
        free(e->slot_tex);
        free(e->path);
        free(e);
    }
    if (c->has_placeholder) UnloadModel(c->placeholder);
    if (c->has_sheet) UnloadModel(c->sheet);
    if (c->gpu) { MatCache_Clear(); MaterialShader_Clear(); Sprites_Clear(); Cards_Clear(); Grass_Clear(); GroundLayers_Clear(); WaterDraw_Unload(); Occlusion_Unload(); }   // loaded again as they are drawn
    free(c->slots);
    free(c->root);
    free(c);
}

const Model *ModelCache_Get(ModelCache *c, const char *path) {
    if (!c || !c->gpu) return NULL;
    CacheEntry *e = entry_of(c, path);
    if (!e) return NULL;
    if (e->loaded) return &e->model;
    if (e->generated) return NULL;                         // not made yet (or made empty): nothing to draw
    if (!c->has_placeholder) {
        // Magenta and black checks: unmistakably not a real model
        c->placeholder = LoadModelFromMesh(GenMeshCube(1, 1, 1));
        Image img = GenImageChecked(8, 8, 2, 2, (Color){ 255, 0, 220, 255 }, (Color){ 20, 0, 20, 255 });
        Texture2D tex = LoadTextureFromImage(img);
        UnloadImage(img);
        if (c->placeholder.materialCount > 0 && IsTextureValid(tex))
            c->placeholder.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = tex;
        c->has_placeholder = true;
    }
    return &c->placeholder;
}

BoundingBox ModelCache_Bounds(ModelCache *c, const char *path) {
    CacheEntry *e = entry_of(c, path);
    return e ? e->bounds : UNIT_CUBE;
}

void ModelCache_ReloadChanged(ModelCache *c) {
    if (!c) return;
    char full[1024];
    for (int i = 0; i < c->cap; i++) {
        CacheEntry *e = c->slots[i];
        if (!e || e->generated) continue;
        ModelCache_FullPath(c, e->path, full, sizeof full);
        long mtime = VirtualFiles_ModTime(full);
        if (mtime != e->mtime) {
            if (mtime) Log_Info("ModelCache: reloading '%s'", e->path);
            load_entry(c, e);
            continue;
        }
        char meta[1100];
        snprintf(meta, sizeof meta, "%s.meta", full);
        if (VirtualFiles_ModTime(meta) != e->meta_mtime) read_slots(c, e);    // import settings changed
    }
    if (c->gpu) { MatCache_ReloadChanged(); Sprites_ReloadChanged(); }
}

int ModelCache_Slots(ModelCache *c, const char *path) {
    const Model *m = ModelCache_Get(c, path);
    CacheEntry *e = entry_of(c, path);
    return m && e && e->loaded ? m->materialCount : 0;
}

void ModelCache_Reload(ModelCache *c, const char *path) {
    if (!c || !path) return;
    for (int i = 0; i < c->cap; i++) {
        CacheEntry *e = c->slots[i];
        if (!e || strcmp(e->path, path) != 0) continue;
        Log_Info("ModelCache: reloading '%s'", e->path);
        load_entry(c, e);
    }
}

void ModelCache_Refresh(ModelCache *c, const char *path) {
    if (!c || !path) return;
    for (int i = 0; i < c->cap; i++) {
        CacheEntry *e = c->slots[i];
        if (e && strcmp(e->path, path) == 0) load_entry(c, e);
    }
}

int ModelCache_Count(const ModelCache *c) { return c ? c->count : 0; }

// ---------- Animation ----------

#define ANIM_FRAME_TIME (1.0f / ANIM_FRAMES_PER_SECOND)


int ModelCache_Clips(ModelCache *c, const char *path, const ModelAnimation **clips) {
    *clips = NULL;
    if (!c || !c->gpu) return 0;
    CacheEntry *e = entry_of(c, path);
    if (!e) return 0;
    *clips = e->clips;
    return e->clip_count;
}

float ModelCache_ClipLength(const ModelAnimation *clip) {
    return clip && clip->keyframeCount > 1 ? (float)(clip->keyframeCount - 1) * ANIM_FRAME_TIME : 0.0f;
}

static void rest_pose(CacheEntry *e) {
    for (int k = 0; k < e->model.meshCount; k++) {
        Mesh *mesh = &e->model.meshes[k];
        if (!mesh->animVertices) continue;
        Render_UpdateBuffer((RenderBuffer){ mesh->vboId[RENDER_ATTR_POSITION] }, mesh->vertices, mesh->vertexCount * 3 * (int)sizeof(float), 0);
        if (mesh->normals) Render_UpdateBuffer((RenderBuffer){ mesh->vboId[RENDER_ATTR_NORMAL] }, mesh->normals, mesh->vertexCount * 3 * (int)sizeof(float), 0);
    }
    e->posed = false;
}

// Poses e's model for the animator (every entity shares the cache's mesh, so this runs just
// before each one is drawn), or puts the rest pose back
static int find_clip(const CacheEntry *e, const char *name) {
    for (int i = 0; i < e->clip_count; i++)
        if (!name[0] || strcmp(e->clips[i].name, name) == 0) return i;
    return -1;
}

static void pose(CacheEntry *e, const CAnimator *a) {
    int clip = a ? find_clip(e, a->clip) : -1;
    if (clip < 0 || e->clips[clip].keyframeCount <= 0) {
        if (e->posed) rest_pose(e);
        return;
    }
    const ModelAnimation *anim = &e->clips[clip];
    float at = Anim_Frame(anim, a->time, a->loop);
    int from = a->fade > 0 && a->from[0] ? find_clip(e, a->from) : -1;
    if (from >= 0 && from != clip && e->clips[from].keyframeCount > 0) {          // crossfading
        const ModelAnimation *out = &e->clips[from];
        UpdateModelAnimationEx(e->model, *out, Anim_Frame(out, a->from_time, a->loop), *anim, at,
                               Anim_Ease(a->fade_time / a->fade));
    } else {
        UpdateModelAnimation(e->model, *anim, at);
    }
    e->posed = true;
}

// ---------- Sockets ----------
// Where a bone is, in its model's space, for Scene_UpdateTransforms to pin Socket entities:
// found in whichever cache holds the model (more than one can exist: the editor's and the
// one a game being played in it makes)

static bool bone_matrix(const World *world, Entity me, const char *bone, Matrix *out, void *user) {
    (void)user;
    const CModel *m = World_GetRaw(world, me, World_FindComponent(world, "Model"));
    if (!m || !m->path[0]) return false;
    for (int i = 0; i < MAX_LIVE_CACHES; i++) {
        ModelCache *c = live_caches[i];
        if (!c || !c->gpu) continue;
        CacheEntry *e = entry_of(c, m->path);
        if (!e || !e->loaded) continue;
        int b = Anim_FindBone(&e->model, bone);
        if (b < 0) return false;
        Transform t = e->model.skeleton.bindPose ? e->model.skeleton.bindPose[b] : (Transform){ { 0, 0, 0 }, { 0, 0, 0, 1 }, { 1, 1, 1 } };
        const CAnimator *a = World_GetRaw(world, me, World_FindComponent(world, "Animator"));
        int clip = a ? find_clip(e, a->clip) : -1;
        if (clip >= 0 && e->clips[clip].keyframeCount > 0) {
            t = Anim_SampleBone(&e->clips[clip], Anim_Frame(&e->clips[clip], a->time, a->loop), b);
            int from = a->fade > 0 && a->from[0] ? find_clip(e, a->from) : -1;
            if (from >= 0 && from != clip && e->clips[from].keyframeCount > 0)
                t = Anim_BlendTransform(Anim_SampleBone(&e->clips[from], Anim_Frame(&e->clips[from], a->from_time, a->loop), b), t,
                                        Anim_Ease(a->fade_time / a->fade));
        }
        *out = Anim_TransformMatrix(t);
        return true;
    }
    return false;
}

static void make_triangles(CacheEntry *e) {
    const Model *m = &e->model;
    int total = 0;
    for (int i = 0; i < m->meshCount; i++)
        if (m->meshes[i].vertices) total += m->meshes[i].indices ? m->meshes[i].triangleCount : m->meshes[i].vertexCount / 3;
    if (total <= 0 || !(e->tris = malloc((size_t)total * 3 * sizeof(Vector3)))) return;
    free(e->tris_old);                                 // (made while the old ones still existed: the new ones are at another address)
    e->tris_old = NULL;
    int n = 0;
    for (int i = 0; i < m->meshCount; i++) {
        const Mesh *mesh = &m->meshes[i];
        if (!mesh->vertices) continue;
        int count = mesh->indices ? mesh->triangleCount : mesh->vertexCount / 3;
        for (int t = 0; t < count; t++)
            for (int k = 0; k < 3; k++) {
                int vi = mesh->indices ? mesh->indices[3 * t + k] : 3 * t + k;
                if (vi >= mesh->vertexCount) vi = 0;
                const float *v = &mesh->vertices[3 * vi];
                e->tris[3 * (n + t) + k] = Vector3Transform((Vector3){ v[0], v[1], v[2] }, m->transform);
            }
        n += count;
    }
    e->tri_count = n;
}

int ModelCache_Triangles(ModelCache *c, const char *path, const Vector3 **tris) {
    *tris = NULL;
    if (!c || !c->gpu) return 0;
    CacheEntry *e = entry_of(c, path);
    if (!e || !e->loaded) return 0;
    if (!e->tris) make_triangles(e);
    *tris = e->tris;
    return e->tri_count;
}

bool ModelCache_PhysicsMesh(const char *path, const Vector3 **tris, int *count, void *cache) {
    *count = ModelCache_Triangles(cache, path, tris);
    return *count > 0;
}

// ---------- Drawing ----------

// Models are shaded by their materials (material.h) under the scene's lights (lighting.h)
// and the sun's shadows (shadows.h). A mesh's material is, first of all: the entity's
// Model.material; else its slot's material in the model's import settings; else the
// model file's own (its colour and texture, or the slot's texture from the settings).
// Transparent materials are drawn after the rest, farthest first, without writing depth.
#if defined(RLC_HLSL)
static const char *MODEL_VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; float4x4 matModel; float4x4 matNormal; float4 matGrow; };\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float3 vertexNormal : NORMAL; float4 vertexColor : COLOR0; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float3 normal : TEXCOORD1; float4 color : COLOR0; float3 world : TEXCOORD2; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) {\n"
    "    vs_out o;\n"
    "    o.uv = i.vertexTexCoord; o.color = i.vertexColor;\n"
    "    o.normal = mul(matNormal, float4(i.vertexNormal, 0.0)).xyz;\n"
    "    float3 p = i.vertexPosition; if (matGrow.x > 0.0) p += i.vertexNormal * (matGrow.x / max(length(i.vertexNormal), 1e-6));\n"      // (ExtraPass)
    "    o.world = mul(matModel, float4(p, 1.0)).xyz;\n"
    "    o.pos = mul(mvp, float4(p, 1.0));\n"
    "    return o;\n"
    "}\n";
#else
static const char *MODEL_VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal; in vec4 vertexColor;\n"
    "uniform mat4 mvp; uniform mat4 matModel; uniform mat4 matNormal; uniform vec4 matGrow;\n"
    "out vec2 uv; out vec3 normal; out vec4 color; out vec3 world;\n"
    "void main() {\n"
    "    uv = vertexTexCoord; color = vertexColor;\n"
    "    normal = (matNormal * vec4(vertexNormal, 0.0)).xyz;\n"
    "    vec3 p = vertexPosition; if (matGrow.x > 0.0) p += vertexNormal * (matGrow.x / max(length(vertexNormal), 1e-6));\n"
    "    world = (matModel * vec4(p, 1.0)).xyz;\n"
    "    gl_Position = mvp * vec4(p, 1.0);\n"
    "}\n";
#endif

// The fragment shader, one text for both languages (V2, V3, V4: environment.h). SAMPLE(map, uv) reads a map; with relief the uv
// jumps from pixel to pixel, so it gives the slopes of the uv the relief started from.
#if defined(RLC_HLSL)
static const char *MODEL_FS_HEAD =
    "cbuffer fs_params : register(b0) { float4 colDiffuse; float4 matParams; float4 matTiling; float4 matEmission; float4 matMaps; float4 matCoat; float4 matDetail; float4 matSkin; float4 matSee[4]; };\n"
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "Texture2D texture1 : register(t1); SamplerState texture1_smp : register(s1);\n"
    "Texture2D texture2 : register(t2); SamplerState texture2_smp : register(s2);\n"
    "Texture2D metallicMap : register(t3); SamplerState metallicMap_smp : register(s3);\n"
    "Texture2D occlusionMap : register(t4); SamplerState occlusionMap_smp : register(s4);\n"
    "Texture2D emissionMap : register(t5); SamplerState emissionMap_smp : register(s5);\n"
    "Texture2D heightMap : register(t6); SamplerState heightMap_smp : register(s6);\n"
    "Texture2D detailMap : register(t11); SamplerState detailMap_smp : register(s11);\n"
    "Texture2D detailNormalMap : register(t12); SamplerState detailNormalMap_smp : register(s12);\n"
    "struct ps_in { float2 uv : TEXCOORD0; float3 normal : TEXCOORD1; float4 color : COLOR0; float3 world : TEXCOORD2; };\n"
    "static float2 eb_gx, eb_gy;\n"
    "float4 eb_sample(Texture2D map, SamplerState smp, float2 at) {\n"
    "    float4 c; if (matMaps.w > 0.0) c = map.SampleGrad(smp, at, eb_gx, eb_gy); else c = map.Sample(smp, at); return c;\n"
    "}\n"
    "#define SAMPLE(map, at) eb_sample(map, map##_smp, at)\n"
    "#define SAMPLE_GRAD(map, at) map.SampleGrad(map##_smp, at, eb_gx, eb_gy)\n"
    "#define SAMPLE_PLAIN(map, at) map.Sample(map##_smp, at)\n"
    "#define SAMPLE_TOP(map, at) map.SampleLevel(map##_smp, at, 0)\n"
    "#define SPECKLE frac(sin(dot(here.xy, float2(1271.3, 3117.7))) * 43758.5)\n"
    "#define DISCARD_BELOW(a, b) clip((a) - (b))\n";
#else
static const char *MODEL_FS_HEAD =
    "#version 330\n"
    "in vec2 uv; in vec3 normal; in vec4 color; in vec3 world;\n"
    "uniform sampler2D texture0;\n"
    "uniform sampler2D texture1;\n"
    "uniform sampler2D texture2;\n"
    "uniform sampler2D metallicMap;\n"
    "uniform sampler2D occlusionMap;\n"
    "uniform sampler2D emissionMap;\n"
    "uniform sampler2D heightMap;\n"
    "uniform sampler2D detailMap;\n"
    "uniform sampler2D detailNormalMap;\n"
    "uniform vec4 colDiffuse;\n"
    "uniform vec4 matParams;\n"
    "uniform vec4 matTiling;\n"
    "uniform vec4 matEmission;\n"
    "uniform vec4 matMaps;\n"
    "uniform vec4 matCoat;\n"
    "uniform vec4 matDetail;\n"
    "uniform vec4 matSkin;\n"
    "uniform vec4 matSee[4];\n"
    "out vec4 finalColor;\n"
    "vec2 eb_gx, eb_gy;\n"
    "#define SAMPLE(map, at) (matMaps.w > 0.0 ? textureGrad(map, at, eb_gx, eb_gy) : texture(map, at))\n"
    "#define SAMPLE_GRAD(map, at) textureGrad(map, at, eb_gx, eb_gy)\n"
    "#define SAMPLE_PLAIN(map, at) texture(map, at)\n"
    "#define SAMPLE_TOP(map, at) textureLod(map, at, 0.0)\n"
    "#define SPECKLE fract(sin(dot(here.xy, vec2(1271.3, 3117.7))) * 43758.5)\n"
    "#define DISCARD_BELOW(a, b) if ((a) < (b)) discard\n"
    "#define ddx dFdx\n"
    "#define ddy dFdy\n"
    "#define rsqrt inversesqrt\n";
#endif
// matParams: metallic, roughness, the opacity that is cut away, has a roughness map.  matTiling: x, y, two-sided, one packed map
// matEmission: colour, normal strength (0: no map).  matMaps: has metallic, occlusion strength (0: none), has emission, height in metres (0: none)
// matCoat: clear coat, its roughness, translucency, detail strength (0: none).  matDetail: tiling, has a detail map, a detail normal map
// matSkin: how much each colour spreads under the surface, how far (metres; 0: not at all)
// Glass: matMaps.w is below 0 (minus how much it refracts), heightMap holds the picture of what is behind it (PostFx_Behind);
// matSee: the camera's x, y and w rows, and the thickness.  matParams.z -1: the light is added to what is there
static const char *MODEL_FS_MAIN =
    V3 " eb_seen_at(" V3 " p) { " V4 " h = " V4 "(p, 1.0); float w = dot(matSee[2], h); return " V3 "(" V2 "(dot(matSee[0], h), dot(matSee[1], h)) / max(w, 1e-4) * 0.5 + 0.5, w); }\n"
    V3 " eb_behind(" V3 " P, " V3 " V, " V3 " N, float rough) {\n"
    "    " V3 " here = eb_seen_at(P), there = eb_seen_at(P + refract(-V, N, 1.0 / (1.0 - 0.6 * matMaps.w)) * matSee[3].x);\n"
    "    " V4 " c = SAMPLE_TOP(heightMap, there.xy); if (c.a < here.z) { there = here; c = SAMPLE_TOP(heightMap, here.xy); }\n"      // what is nearer than the glass is not seen through it
    "    float wide = rough * rough * 0.35 * clamp((c.a - here.z) / max(c.a, 0.01), 0.0, 1.0);\n"
    "    if (wide < 0.0005) return c.rgb;\n"
    "    " V3 " sum = c.rgb; float all = 1.0, turn = 6.2831853 * SPECKLE;\n"
    "    for (int i = 0; i < 24; i++) {\n"
    "        float a = float(i) * 2.39996323 + turn, r = sqrt((float(i) + 0.5) / 24.0) * wide;\n"
    "        " V4 " s = SAMPLE_TOP(heightMap, there.xy + " V2 "(cos(a) * matSee[3].y, sin(a)) * r); if (s.a < here.z) continue; sum += s.rgb; all += 1.0;\n"
    "    }\n"
    "    return sum / all;\n"
    "}\n"
    V4 " eb_surface(" V2 " at, " V3 " n, " V4 " tint, " V3 " P) {\n"
    "    " V2 " st = at * matTiling.xy; bool lit_ = dot(n, n) > 1e-6; " V3 " N = lit_ ? normalize(n) : " V3 "(0.0, 1.0, 0.0), V = ebView.xyz - P;\n"
    "    if (matTiling.z > 0.5 && dot(N, V) < 0.0) N = -N;\n"
    "    " V3 " Ng = N; float away = max(length(V), 1e-4); V /= away;\n"
    // Which way u and v run over the surface, from how position and uv change across the screen: models need no tangents.
    // (det is below 0 where the screen's y runs down: Direct3D's back buffer)
    "    " V3 " dp1 = ddx(P), dp2 = ddy(P); " V2 " du1 = ddx(st), du2 = ddy(st); eb_gx = du1; eb_gy = du2;\n"
    "    " V3 " p2 = cross(dp2, N), p1 = cross(N, dp1); float det = dot(dp1, p2);\n"
    "    " V3 " T = p2 * du1.x + p1 * du2.x, B = p2 * du1.y + p1 * du2.y;\n"
    "    if (matMaps.w > 0.0 && abs(det) > 1e-20 && matMaps.w > 0.5 * length(dp1)) {\n"       // relief: walk along the ray below the surface until it meets the height map (left out where it is under half a pixel deep)
    "        float NdV = max(dot(N, V), 0.08); " V3 " slide = (N * dot(N, V) - V) * (matMaps.w / NdV);\n"
    "        " V2 " way = " V2 "(dot(slide, T), dot(slide, B)) / det; float steps = floor(32.0 - 22.0 * NdV);\n"
    "        " V2 " move = way / steps, p = st; float depth = 0.0, below = 1.0 - SAMPLE_GRAD(heightMap, p).r, before = 0.0;\n"
    "        for (int i = 0; i < 32; i++) {\n"
    "            if (depth >= below) break;\n"
    "            before = below - depth; p += move; depth += 1.0 / steps; below = 1.0 - SAMPLE_GRAD(heightMap, p).r;\n"
    "        }\n"
    "        float past = depth - below; st = p - move * (past + before > 1e-5 ? past / (past + before) : 0.0);\n"
    "    }\n"
    "    " V4 " c = SAMPLE(texture0, st) * colDiffuse * tint;\n"
    "    DISCARD_BELOW(c.a, matParams.z);\n"
    "    " V2 " fine = at * matDetail.xy + (st - at * matTiling.xy) * matDetail.xy / max(abs(matTiling.xy), " V2 "(1e-4, 1e-4)); " V3 " bump = " V3 "(0.0, 0.0, 1.0);\n"
    "    if (matDetail.z > 0.5) c.rgb *= max(1.0 + (SAMPLE_PLAIN(detailMap, fine).rgb * 2.0 - 1.0) * matCoat.w, " V3 "(0.0, 0.0, 0.0));\n"
    "    if (matEmission.w > 0.0) { bump.xy = SAMPLE(texture2, st).xy * 2.0 - 1.0; bump.z = sqrt(max(1.0 - dot(bump.xy, bump.xy), 0.0)); bump.xy *= matEmission.w; }\n"
    "    if (matDetail.w > 0.5) bump.xy += (SAMPLE_PLAIN(detailNormalMap, fine).xy * 2.0 - 1.0) * matCoat.w;\n"
    "    float m = max(dot(T, T), dot(B, B));\n"
    "    if (matEmission.w + matDetail.w > 0.0 && m > 1e-20) { float k = rsqrt(m) * (det < 0.0 ? -1.0 : 1.0); N = normalize(T * (k * bump.x) - B * (k * bump.y) + N * bump.z); }\n"      // -B: v runs down the picture
    "    float rough = matParams.y, metal = matParams.x, open_ = 1.0; " V3 " glow = matEmission.rgb;\n"
    "    if (matParams.w > 0.5) { " V4 " r = SAMPLE(texture1, st); rough *= matTiling.w > 0.5 ? r.g : r.r; }\n"
    "    if (matMaps.x > 0.5) { " V4 " r = SAMPLE(metallicMap, st); metal *= matTiling.w > 0.5 ? r.b : r.r; }\n"
    "    if (matMaps.y > 0.0) open_ = 1.0 - matMaps.y * (1.0 - SAMPLE(occlusionMap, st).r);\n"
    "    if (matMaps.z > 0.5) glow *= SAMPLE(emissionMap, st).rgb;\n"
    "    " V3 " o = c.rgb * (ebAmbient.rgb + ebSunColor.rgb);\n"
    "    if (lit_ && matSkin.w > 0.0) eb_set_skin(1.0, matSkin.rgb, matSkin.w, Ng, P);\n"
    "    if (lit_ && matParams.y >= 0.0) o = eb_lit_full(matMaps.w < 0.0 ? c.rgb * c.a : c.rgb, metal, rough, N, P, open_, matCoat.xyz, Ng);\n"
    "    " V3 " none = " V3 "(0.0, 0.0, 0.0);\n"
    "    if (matMaps.w < 0.0) return " V4 "(eb_fog(o + glow, P) - eb_fog(none, P) * (1.0 - c.a) + eb_behind(P, V, N, rough) * c.rgb * (1.0 - c.a), 1.0);\n"
    "    if (matParams.z < -0.5) return " V4 "(eb_fog(o + glow, P) - eb_fog(none, P), c.a);\n"
    "    return " V4 "(eb_fog(o + glow, P), matParams.z >= 0.5 ? 1.0 : c.a);\n"
    "}\n"
#if defined(RLC_HLSL)
    "float4 main(ps_in i) : SV_Target0 { return eb_surface(i.uv, i.normal, i.color, i.world); }\n";
#else
    "void main() { finalColor = eb_surface(uv, normal, color, world); }\n";
#endif

// The same lit shader for many copies of a mesh (Scatter): each copy's matrix comes from an array,
// picked by the instance number. Draws are made with an identity model matrix, so 'mvp' is the
// view and projection alone.
#define INSTANCES 128
#if defined(RLC_HLSL)
static const char *INST_VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; float4x4 instModel[128]; float4 instTint[2]; " WIND_UNIFORMS " };\n" WIND_VS
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float3 vertexNormal : NORMAL; float4 vertexColor : COLOR0; float4 vertexTangent : TANGENT; uint iid : SV_InstanceID; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float3 normal : TEXCOORD1; float4 color : COLOR0; float3 world : TEXCOORD2; float4 pos : SV_Position; };\n"
    "vs_out main(vs_in i) {\n"
    "    vs_out o;\n"
    "    float4x4 m = instModel[i.iid]; float3 root = mul(m, float4(0.0, 0.0, 0.0, 1.0)).xyz;\n"
    "    o.uv = i.vertexTexCoord; o.color = i.vertexColor * lerp(instTint[0], instTint[1], eb_vary(root));\n"
    "    float3 c0 = float3(m[0][0], m[1][0], m[2][0]), c1 = float3(m[0][1], m[1][1], m[2][1]), c2 = float3(m[0][2], m[1][2], m[2][2]), n0 = cross(c1, c2);\n"
    "    o.normal = normalize(n0 * i.vertexNormal.x + cross(c2, c0) * i.vertexNormal.y + cross(c0, c1) * i.vertexNormal.z + float3(0.0, 1e-20, 0.0)) * (dot(c0, n0) < 0.0 ? -1.0 : 1.0);\n"
    "    float3 w = eb_wind(mul(m, float4(i.vertexPosition, 1.0)).xyz, root, length(mul(m, float4(0.0, 1.0, 0.0, 0.0)).xyz));\n"
    "    o.world = w + float3(step(1e30, abs(i.vertexTangent.w)), 0.0, 0.0);\n"
    "    o.pos = mul(mvp, float4(w, 1.0));\n"
    "    return o;\n"
    "}\n";
#else
static const char *INST_VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal; in vec4 vertexColor; in vec4 vertexTangent;\n"
    "uniform mat4 mvp; uniform mat4 instModel[128]; uniform vec4 instTint[2]; " WIND_UNIFORMS "\n" WIND_VS
    "out vec2 uv; out vec3 normal; out vec4 color; out vec3 world;\n"
    "void main() {\n"
    "    mat4 m = instModel[gl_InstanceID]; vec3 root = (m * vec4(0.0, 0.0, 0.0, 1.0)).xyz;\n"
    "    uv = vertexTexCoord; color = vertexColor * mix(instTint[0], instTint[1], eb_vary(root));\n"
    "    vec3 c0 = m[0].xyz, c1 = m[1].xyz, c2 = m[2].xyz, n0 = cross(c1, c2);\n"                    /* right for uneven scaling too */
    "    normal = normalize(n0 * vertexNormal.x + cross(c2, c0) * vertexNormal.y + cross(c0, c1) * vertexNormal.z + vec3(0.0, 1e-20, 0.0)) * (dot(c0, n0) < 0.0 ? -1.0 : 1.0);\n"
    "    vec3 w = eb_wind((m * vec4(vertexPosition, 1.0)).xyz, root, length((m * vec4(0.0, 1.0, 0.0, 0.0)).xyz));\n"
    "    world = w + vec3(step(1e30, abs(vertexTangent.w)), 0.0, 0.0);\n"       /* uses the tangent, which makes sokol draw instances */
    "    gl_Position = mvp * vec4(w, 1.0);\n"
    "}\n";
#endif

// The lit model shaders' text, for tests that compile it without a GPU (free the fragment text)
const char *scene_model_vs_source(void) { return MODEL_VS; }
char *scene_model_fs_source(void) {
    size_t n = strlen(MODEL_FS_HEAD) + strlen(LIGHTING_FS) + strlen(MODEL_FS_MAIN) + 1;
    char *fs = malloc(n);
    if (fs) snprintf(fs, n, "%s%s%s", MODEL_FS_HEAD, LIGHTING_FS, MODEL_FS_MAIN);
    return fs;
}

static RenderShader model_shader;
static bool         model_shader_failed;
static LightingLocs model_locs;
static int          model_grow;

// The maps a surface can have, and where a lit shader takes them and its numbers
enum { MAP_ALBEDO, MAP_ROUGH, MAP_NORMAL, MAP_METALLIC, MAP_OCCLUSION, MAP_EMISSION, MAP_HEIGHT, MAP_DETAIL, MAP_DETAIL_NORMAL, MAPS };
typedef struct { int see, params, tiling, emission, maps, coat, detail, skin, tex[MAPS]; } SurfaceLocs;
static SurfaceLocs model_surface, inst_surface, skin_surface;

static void locate_surface(RenderShader s, SurfaceLocs *l) {
    static const char *const names[MAPS] = { "texture0", "texture1", "texture2", "metallicMap", "occlusionMap", "emissionMap", "heightMap", "detailMap", "detailNormalMap" };
    l->params = Render_ShaderLocation(s, "matParams");
    l->tiling = Render_ShaderLocation(s, "matTiling");
    l->emission = Render_ShaderLocation(s, "matEmission");
    l->maps = Render_ShaderLocation(s, "matMaps");
    l->coat = Render_ShaderLocation(s, "matCoat");
    l->detail = Render_ShaderLocation(s, "matDetail");
    l->skin = Render_ShaderLocation(s, "matSkin");
    l->see = Render_ShaderLocation(s, "matSee");
    for (int i = 0; i < MAPS; i++) l->tex[i] = Render_ShaderLocation(s, names[i]) - RENDER_IMAGE_LOC;
}
static bool         lighting_ready;          // Scene_Lighting ran for this frame
static bool         still_models_only;       // leave out animated models (scene_draw_surroundings)

static bool model_shader_ready(void) {
    if (!model_shader.id && !model_shader_failed) {
        size_t n = strlen(MODEL_FS_HEAD) + strlen(LIGHTING_FS) + strlen(MODEL_FS_MAIN) + 1;
        char *fs = malloc(n);
        if (fs) {
            snprintf(fs, n, "%s%s%s", MODEL_FS_HEAD, LIGHTING_FS, MODEL_FS_MAIN);
            model_shader = Render_LoadShader(MODEL_VS, fs);
            free(fs);
        }
        model_shader_failed = !model_shader.id;
        Lighting_Locate(model_shader, &model_locs);
        locate_surface(model_shader, &model_surface);
        model_grow = Render_ShaderLocation(model_shader, "matGrow");
    }
    return Render_ShaderValid(model_shader);
}

static RenderShader inst_shader;
static bool         inst_shader_failed;
static LightingLocs inst_locs;
static int          inst_loc_models, inst_loc_tint;
static WindLocs     inst_wind;

static bool inst_shader_ready(void) {
    if (!inst_shader.id && !inst_shader_failed) {
        size_t n = strlen(MODEL_FS_HEAD) + strlen(LIGHTING_FS) + strlen(MODEL_FS_MAIN) + 1;
        char *fs = malloc(n);
        if (fs) {
            snprintf(fs, n, "%s%s%s", MODEL_FS_HEAD, LIGHTING_FS, MODEL_FS_MAIN);
            inst_shader = Render_LoadShader(INST_VS, fs);
            free(fs);
        }
        inst_shader_failed = !inst_shader.id;
        Lighting_Locate(inst_shader, &inst_locs);
        locate_surface(inst_shader, &inst_surface);
        inst_loc_models = Render_ShaderLocation(inst_shader, "instModel");
        inst_loc_tint = Render_ShaderLocation(inst_shader, "instTint");
        Wind_Locate(inst_shader, &inst_wind);
    }
    return Render_ShaderValid(inst_shader);
}


// Skinned copies: INST_VS plus the bones. instAnimA = (row, next row, how far between them, how much of B) of the clip a copy plays,
// instAnimB = the clip it is fading out of, instTint = its own colour. Few copies per draw (64): there is a lot to say about each.
#define SKIN_INSTANCES 64
#if defined(RLC_HLSL)
static const char *SKIN_VS =
    "cbuffer vs_params : register(b0) { float4x4 mvp; float4x4 instModel[64]; float4 instAnimA[64]; float4 instAnimB[64]; float4 instTint[64]; };\n"
    "Texture2D dataBones : register(t0);\n"
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float3 vertexNormal : NORMAL; float4 vertexColor : COLOR0; float4 vertexTangent : TANGENT; float4 vertexBoneIds : TEXCOORD2; float4 vertexBoneWeights : TEXCOORD3; uint iid : SV_InstanceID; };\n"
    "struct vs_out { float2 uv : TEXCOORD0; float3 normal : TEXCOORD1; float4 color : COLOR0; float3 world : TEXCOORD2; float4 pos : SV_Position; };\n"
    "void fetch(int bone, float4 a, out float4 r0, out float4 r1, out float4 r2) {\n"
    "    int x = bone * 3;\n"
    "    r0 = lerp(dataBones.Load(int3(x, (int)a.x, 0)), dataBones.Load(int3(x, (int)a.y, 0)), a.z);\n"
    "    r1 = lerp(dataBones.Load(int3(x + 1, (int)a.x, 0)), dataBones.Load(int3(x + 1, (int)a.y, 0)), a.z);\n"
    "    r2 = lerp(dataBones.Load(int3(x + 2, (int)a.x, 0)), dataBones.Load(int3(x + 2, (int)a.y, 0)), a.z);\n"
    "}\n"
    "vs_out main(vs_in i) {\n"
    "    vs_out o;\n"
    "    float4x4 m = instModel[i.iid];\n"
    "    float4 A = instAnimA[i.iid], B = instAnimB[i.iid];\n"
    "    float4 p4 = float4(i.vertexPosition, 1.0);\n"
    "    float3 sp = float3(0, 0, 0), sn = float3(0, 0, 0);\n"
    "    for (int k = 0; k < 4; k++) {\n"
    "        float w = i.vertexBoneWeights[k];\n"
    "        if (w <= 0.0) continue;\n"
    "        int b = (int)(i.vertexBoneIds[k] + 0.5);\n"
    "        float4 a0, a1, a2;\n"
    "        fetch(b, A, a0, a1, a2);\n"
    "        if (A.w > 0.0) { float4 b0, b1, b2; fetch(b, B, b0, b1, b2); a0 = lerp(a0, b0, A.w); a1 = lerp(a1, b1, A.w); a2 = lerp(a2, b2, A.w); }\n"
    "        sp += w * float3(dot(a0, p4), dot(a1, p4), dot(a2, p4));\n"
    "        sn += w * float3(dot(a0.xyz, i.vertexNormal), dot(a1.xyz, i.vertexNormal), dot(a2.xyz, i.vertexNormal));\n"
    "    }\n"
    "    o.uv = i.vertexTexCoord; o.color = i.vertexColor * instTint[i.iid];\n"
    "    o.normal = mul(m, float4(sn, 0.0)).xyz;\n"
    "    float4 w = mul(m, float4(sp, 1.0));\n"
    "    o.world = w.xyz + float3(step(1e30, abs(i.vertexTangent.w)), 0.0, 0.0);\n"
    "    o.pos = mul(mvp, w);\n"
    "    return o;\n"
    "}\n";
#else
static const char *SKIN_VS =
    "#version 330\n"
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal; in vec4 vertexColor; in vec4 vertexTangent; in vec4 vertexBoneIds; in vec4 vertexBoneWeights;\n"
    "uniform mat4 mvp; uniform mat4 instModel[64]; uniform vec4 instAnimA[64]; uniform vec4 instAnimB[64]; uniform vec4 instTint[64];\n"
    "uniform sampler2D dataBones;\n"
    "out vec2 uv; out vec3 normal; out vec4 color; out vec3 world;\n"
    "void fetchBone(int bone, vec4 a, out vec4 r0, out vec4 r1, out vec4 r2) {\n"
    "    int x = bone * 3;\n"
    "    r0 = mix(texelFetch(dataBones, ivec2(x, int(a.x)), 0), texelFetch(dataBones, ivec2(x, int(a.y)), 0), a.z);\n"
    "    r1 = mix(texelFetch(dataBones, ivec2(x + 1, int(a.x)), 0), texelFetch(dataBones, ivec2(x + 1, int(a.y)), 0), a.z);\n"
    "    r2 = mix(texelFetch(dataBones, ivec2(x + 2, int(a.x)), 0), texelFetch(dataBones, ivec2(x + 2, int(a.y)), 0), a.z);\n"
    "}\n"
    "void main() {\n"
    "    mat4 m = instModel[gl_InstanceID];\n"
    "    vec4 A = instAnimA[gl_InstanceID], B = instAnimB[gl_InstanceID];\n"
    "    vec4 p4 = vec4(vertexPosition, 1.0);\n"
    "    vec3 sp = vec3(0.0), sn = vec3(0.0);\n"
    "    for (int k = 0; k < 4; k++) {\n"
    "        float w = vertexBoneWeights[k];\n"
    "        if (w <= 0.0) continue;\n"
    "        int b = int(vertexBoneIds[k] + 0.5);\n"
    "        vec4 a0, a1, a2;\n"
    "        fetchBone(b, A, a0, a1, a2);\n"
    "        if (A.w > 0.0) { vec4 b0, b1, b2; fetchBone(b, B, b0, b1, b2); a0 = mix(a0, b0, A.w); a1 = mix(a1, b1, A.w); a2 = mix(a2, b2, A.w); }\n"
    "        sp += w * vec3(dot(a0, p4), dot(a1, p4), dot(a2, p4));\n"
    "        sn += w * vec3(dot(a0.xyz, vertexNormal), dot(a1.xyz, vertexNormal), dot(a2.xyz, vertexNormal));\n"
    "    }\n"
    "    uv = vertexTexCoord; color = vertexColor * instTint[gl_InstanceID];\n"
    "    normal = (m * vec4(sn, 0.0)).xyz;\n"
    "    vec4 w = m * vec4(sp, 1.0);\n"
    "    world = w.xyz + vec3(step(1e30, abs(vertexTangent.w)), 0.0, 0.0);\n"
    "    gl_Position = mvp * w;\n"
    "}\n";
#endif

static RenderShader skin_shader;
static bool         skin_shader_failed;
static LightingLocs skin_locs;
static int          skin_loc_models, skin_loc_a, skin_loc_b, skin_loc_tint, skin_loc_bones;

static bool skin_shader_ready(void) {
    if (!skin_shader.id && !skin_shader_failed) {
        size_t n = strlen(MODEL_FS_HEAD) + strlen(LIGHTING_FS) + strlen(MODEL_FS_MAIN) + 1;
        char *fs = malloc(n);
        if (fs) {
            snprintf(fs, n, "%s%s%s", MODEL_FS_HEAD, LIGHTING_FS, MODEL_FS_MAIN);
            skin_shader = Render_LoadShader(SKIN_VS, fs);
            free(fs);
        }
        skin_shader_failed = !skin_shader.id;
        Lighting_Locate(skin_shader, &skin_locs);
        locate_surface(skin_shader, &skin_surface);
        skin_loc_models = Render_ShaderLocation(skin_shader, "instModel");
        skin_loc_a = Render_ShaderLocation(skin_shader, "instAnimA");
        skin_loc_b = Render_ShaderLocation(skin_shader, "instAnimB");
        skin_loc_tint = Render_ShaderLocation(skin_shader, "instTint");
        skin_loc_bones = Render_ShaderLocation(skin_shader, "dataBones") - RENDER_IMAGE_LOC;
    }
    return Render_ShaderValid(skin_shader);
}

static Vector3 view_eye(void) {
    Matrix inv = MatrixInvert(Render_View());
    return (Vector3){ inv.m12, inv.m13, inv.m14 };
}

static float fog_before = -1;       // the fog before the water's took its place
static Terrain *ground_now;        // Scene_Lighting's terrain, for the grass of this frame

// With the eye in clear water, the water is the fog
static void under_water(const World *world, Vector3 eye) {
    float depth;
    const CWater *w = Water_Around(world, eye, &depth);
    if (!w) return;
    const CSky *sky = Sky_Find(world);
    const CLight *sun = NULL;
    float light = 0.15f;
    if (Lighting_Sun(NULL, &sun, NULL)) light += sun->intensity * (float)(sun->color.r + sun->color.g + sun->color.b) / 765.0f * 0.5f + (sky && sky->light > 0 ? 0 : (float)(sun->ambient.r + sun->ambient.g + sun->ambient.b) / 765.0f);
    if (sky && sky->light > 0) { const Color h = Sky_Horizon(sky); light += sky->light * (float)(h.r + h.g + h.b) / 765.0f; }
    light *= expf(-depth / fmaxf(w->clarity, 0.1f) * 0.6f);                  // darker further down
    const Color c = { (unsigned char)fminf((float)(w->deep_color.r + w->color.r / 4) * light, 255), (unsigned char)fminf((float)(w->deep_color.g + w->color.g / 4) * light, 255), (unsigned char)fminf((float)(w->deep_color.b + w->color.b / 4) * light, 255), 255 };
    fog_before = -1;
    Terrain_GetFog(NULL, &fog_before);
    Terrain_SetFog(c, 1.2f / fmaxf(w->clarity, 0.1f));
    Terrain_SetFogStart(0);
    Voxel_SetFogExp(c, 1.2f / fmaxf(w->clarity, 0.1f), 0);
}

void Scene_Lighting(const World *world, ModelCache *c, Terrain *terrain, Vector3 eye) {
    PROFILE_ZONE(z_light, "Lights");
    PROFILE_ZONE(z_shadow, "Shadow passes");
    Profiler_Begin(z_light);
    if (c && c->gpu) MatCache_Frame();
    Wind_Collect(world);
    ground_now = terrain;
    if (fog_before >= 0) { Vector3 f; float d; Terrain_GetFog(&f, &d); Terrain_SetFog(ColorFromNormalized((Vector4){ f.x, f.y, f.z, 1 }), fog_before); fog_before = -1; }
    Lighting_Collect(world, eye);
    Profiler_End(z_light);
    if (terrain && c && c->gpu) GroundLayers_SetRoot(c->root);
    if (terrain && c && c->gpu) {                                            // the ground's own shader, if the Terrain component names one
        ComponentId tid = World_FindComponent(world, "Terrain");
        const CTerrain *tc = NULL;
        if (tid != COMPONENT_NONE) for (Query q = World_Query((World *)world, &tid, 1); Query_Next(&q) && !tc;) if (((const CTerrain *)q.data[0])->path[0]) tc = q.data[0];
        float pr[16] = { 0 };
        unsigned mp[4] = { 0 };
        if (tc && tc->surface[0]) {
            memcpy(pr, &tc->param0, 16); memcpy(pr + 4, &tc->param1, 16); memcpy(pr + 8, &tc->param2, 16); memcpy(pr + 12, &tc->param3, 16);
            const char *mpath[4] = { tc->map0, tc->map1, tc->map2, tc->map3 };
            for (int k = 0; k < 4; k++) mp[k] = MatCache_Surface(c->root, mpath[k], TEX_DATA).id;
        }
        Terrain_SetSurfaceShader(c->root, tc ? tc->surface : "", pr, mp);
    }
    Environment_WantLamps(Lighting_Count() > 0);
    if (c && c->gpu) Environment_Update(world, c, c->root, terrain, eye);    // the sky's light, and the reflection probes that are due
    if (c && c->gpu) {
        Profiler_Begin(z_shadow);
        Shadows_Render(world, c, terrain, eye);
        LocalShadows_Render(world, c, terrain, eye);
        Profiler_End(z_shadow);
    }
    else { Shadows_Off(); LocalShadows_Off(); }
    if (c && c->gpu) Lighting_Upload();
    Sky_Draw(world, c ? c->root : NULL, eye);                             // the background, first
    PostFx_ApplyFog(world);                                               // (a PostFx's fog, over the sky's colour)
    under_water(world, eye);
    lighting_ready = true;
}

// What one mesh is drawn with
typedef struct {
    float color[4], params[4], tiling[4], emission[4], maps[4], coat[4], detail[4], skin[4];     // as the shader has them (MODEL_FS_MAIN)
    unsigned map[MAPS];
    float wind[4];                      // matWind (graphics/wind.h)
    float thick;                        // of glass (maps[3] below 0)
    int blend;
    int custom;                         // 1 + the CustomRef of a material with a shader of its own (0: none)
} Shade;

static bool see_through(const Shade *s) { return s->blend == MATERIAL_TRANSPARENT || s->blend == MATERIAL_ADDITIVE; }

// What a material with its own shader draws with: kept for the frame (the material cache may move its entries meanwhile)
typedef struct { char shader[MATERIAL_PATH_MAX]; Vector4 param[4]; unsigned map[4]; } CustomRef;
static CustomRef *custom_refs;               // the custom shaders used this frame; grows as needed
static int       custom_n, custom_cap;

static int custom_of(const LoadedMaterial *lm) {
    CustomRef r = { 0 };
    snprintf(r.shader, sizeof r.shader, "%s", lm->m.shader);
    r.param[0] = lm->m.param0; r.param[1] = lm->m.param1; r.param[2] = lm->m.param2; r.param[3] = lm->m.param3;
    for (int k = 0; k < 4; k++) r.map[k] = lm->map[k].id;
    for (int i = 0; i < custom_n; i++) if (memcmp(&custom_refs[i], &r, sizeof r) == 0) return i + 1;
    if (custom_n == custom_cap) {
        int cap = custom_cap ? custom_cap * 2 : 64;
        CustomRef *grown = realloc(custom_refs, sizeof *grown * (size_t)cap);
        if (!grown) return 0;
        custom_refs = grown; custom_cap = cap;
    }
    custom_refs[custom_n] = r;
    return ++custom_n;
}

// The shader's numbers and maps for a surface
static void bind_surface(RenderDraw *d, RenderShader sh, const SurfaceLocs *l, const Shade *s) {
    d->diffuse = s->color;
    for (int i = 0; i < MAPS; i++) if (l->tex[i] >= 0 && l->tex[i] < RENDER_MAX_IMAGES) d->images[l->tex[i]].id = s->map[i];
    Render_SetUniform(sh, l->params, s->params, 16);
    Render_SetUniform(sh, l->tiling, s->tiling, 16);
    Render_SetUniform(sh, l->emission, s->emission, 16);
    Render_SetUniform(sh, l->maps, s->maps, 16);
    Render_SetUniform(sh, l->coat, s->coat, 16);
    Render_SetUniform(sh, l->detail, s->detail, 16);
    Render_SetUniform(sh, l->skin, s->skin, 16);
    if (s->maps[3] < 0 && l->see >= 0) {
        Matrix m = MatrixMultiply(Render_View(), Render_Projection());
        float see[16] = { m.m0, m.m4, m.m8, m.m12, m.m1, m.m5, m.m9, m.m13, m.m3, m.m7, m.m11, m.m15, s->thick, Render_Projection().m0 / Render_Projection().m5, 0, 0 };
        Render_SetUniform(sh, l->see, see, 64);
    }
}

static void shade_of(ModelCache *c, const CacheEntry *e, const Model *model, const CModel *cm, int mesh, Shade *s) {
    int mi = model->meshMaterial ? model->meshMaterial[mesh] : 0;
    const Material *own = model->materials && mi >= 0 && mi < model->materialCount ? &model->materials[mi] : NULL;
    const char *mat_path = cm->material[0] ? cm->material : (e && mi >= 0 && mi < e->slot_n ? e->slot_mat[mi] : "");
    const LoadedMaterial *lm = mat_path[0] ? MatCache_Material(c->root, mat_path) : NULL;
    memset(s, 0, sizeof *s);                   // (shades are compared as bytes)
    float tint[4] = { cm->tint.r / 255.0f, cm->tint.g / 255.0f, cm->tint.b / 255.0f, cm->tint.a / 255.0f };
    if (lm) {
        const SurfaceMaterial *m = &lm->m;
        s->color[0] = tint[0] * m->albedo.r / 255.0f; s->color[1] = tint[1] * m->albedo.g / 255.0f;
        s->color[2] = tint[2] * m->albedo.b / 255.0f; s->color[3] = tint[3] * Clamp(m->opacity, 0, 1);
        s->params[0] = Clamp(m->metallic, 0, 1);
        s->params[1] = Clamp(m->roughness, 0.02f, 1);
        s->params[2] = m->blend == MATERIAL_CUTOUT ? 0.5f : m->blend == MATERIAL_TRANSPARENT ? 0.0f : m->blend == MATERIAL_ADDITIVE ? -1.0f : 0.02f;
        s->params[3] = lm->rough.id ? 1.0f : 0.0f;
        s->tiling[0] = m->tiling.x; s->tiling[1] = m->tiling.y; s->tiling[2] = m->double_sided ? 1.0f : 0.0f; s->tiling[3] = m->packed_map[0] ? 1.0f : 0.0f;
        float k = m->emission_strength / 255.0f;
        s->emission[0] = m->emission.r * k; s->emission[1] = m->emission.g * k; s->emission[2] = m->emission.b * k; s->emission[3] = lm->normal.id ? Clamp(m->normal_strength, 0, 4) : 0;
        s->maps[0] = lm->metallic.id ? 1.0f : 0.0f;
        s->maps[1] = lm->occlusion.id ? Clamp(m->occlusion_strength, 0, 1) : 0;
        s->maps[2] = lm->emission.id ? 1.0f : 0.0f;
        s->maps[3] = lm->height.id && Quality_Now()->relief ? fmaxf(m->height_depth, 0) : 0;
        if (m->blend == MATERIAL_TRANSPARENT && m->refraction > 0 && !m->shader[0]) { s->maps[3] = -fminf(m->refraction, 1); s->thick = fmaxf(m->thickness, 0); }
        s->coat[0] = Clamp(m->clear_coat, 0, 1); s->coat[1] = Clamp(m->clear_coat_roughness, 0.02f, 1);
        s->coat[2] = Clamp(m->translucency, 0, 1); s->coat[3] = Clamp(m->detail_strength, 0, 2);
        if (m->subsurface > 0 && m->subsurface_radius > 0) {
            float a = fminf(m->subsurface, 1) / 255.0f;
            s->skin[0] = m->subsurface_color.r * a; s->skin[1] = m->subsurface_color.g * a; s->skin[2] = m->subsurface_color.b * a;
            s->skin[3] = m->subsurface_radius;
        }
        s->detail[0] = m->detail_tiling.x; s->detail[1] = m->detail_tiling.y;
        s->detail[2] = lm->detail.id && s->coat[3] > 0 ? 1.0f : 0.0f; s->detail[3] = lm->detail_normal.id && s->coat[3] > 0 ? 1.0f : 0.0f;
        const unsigned map[MAPS] = { lm->albedo.id, lm->rough.id, lm->normal.id, lm->metallic.id, lm->occlusion.id, lm->emission.id, lm->height.id, lm->detail.id, lm->detail_normal.id };
        memcpy(s->map, map, sizeof map);
        if (m->wind > 0 || m->wind_flutter > 0) {
            BoundingBox b = e ? e->bounds : UNIT_CUBE;
            float high = fmaxf(b.max.y - b.min.y, 0.01f);
            s->wind[0] = Clamp(m->wind, 0, 1); s->wind[1] = Clamp(m->wind_flutter, 0, 1); s->wind[2] = high; s->wind[3] = b.min.y / high;
        }
        s->blend = m->blend;
        s->custom = m->shader[0] ? custom_of(lm) : 0;
        return;
    }
    Color oc = own && own->maps ? own->maps[MATERIAL_MAP_DIFFUSE].color : WHITE;
    s->color[0] = tint[0] * oc.r / 255.0f; s->color[1] = tint[1] * oc.g / 255.0f;
    s->color[2] = tint[2] * oc.b / 255.0f; s->color[3] = tint[3] * oc.a / 255.0f;
    float metal = own && own->maps ? own->maps[MATERIAL_MAP_METALNESS].value : 0;
    float rough = own && own->maps ? own->maps[MATERIAL_MAP_ROUGHNESS].value : 0;
    s->params[0] = Clamp(metal, 0, 1);
    s->params[1] = rough > 0 ? Clamp(rough, 0.02f, 1) : 0.8f;
    s->params[2] = 0.02f;
    s->tiling[0] = s->tiling[1] = 1;
    if (own && own->maps) {                    // the maps its file brings (glTF)
        const MaterialMap *f = own->maps;
        s->map[MAP_ROUGH] = f[MATERIAL_MAP_ROUGHNESS].texture.id; s->map[MAP_METALLIC] = f[MATERIAL_MAP_METALNESS].texture.id;
        s->map[MAP_NORMAL] = f[MATERIAL_MAP_NORMAL].texture.id; s->map[MAP_OCCLUSION] = f[MATERIAL_MAP_OCCLUSION].texture.id;
        s->map[MAP_EMISSION] = f[MATERIAL_MAP_EMISSION].texture.id;
        s->params[3] = s->map[MAP_ROUGH] ? 1.0f : 0.0f;
        s->maps[0] = s->map[MAP_METALLIC] ? 1.0f : 0.0f;
        s->maps[1] = s->map[MAP_OCCLUSION] ? 1.0f : 0.0f;
        s->emission[3] = s->map[MAP_NORMAL] ? 1.0f : 0.0f;
        if (s->map[MAP_EMISSION]) {
            Color g = f[MATERIAL_MAP_EMISSION].color;
            s->maps[2] = 1; s->emission[0] = g.r / 255.0f; s->emission[1] = g.g / 255.0f; s->emission[2] = g.b / 255.0f;
        }
    }
    const char *tex = e && mi >= 0 && mi < e->slot_n ? e->slot_tex[mi] : "";
    Texture2D slot = tex[0] ? MatCache_Surface(c->root, tex, TEX_COLOR) : (Texture2D){ 0 };
    s->map[MAP_ALBEDO] = slot.id ? slot.id : own && own->maps ? own->maps[MATERIAL_MAP_DIFFUSE].texture.id : 0;
    s->blend = s->color[3] < 0.999f ? MATERIAL_TRANSPARENT : MATERIAL_OPAQUE;
    s->custom = 0;
}

// What a bake sees of the models that stay where they are (light_volume.h)
void Scene_BakeModels(const World *w, ModelCache *c, BoundingBox reach, BakeScene *out) {
    ComponentId ids[] = { World_FindComponent(w, "Model"), World_FindComponent(w, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE || !c || !c->gpu) return;
    static const char *const moving[] = { "Animator", "RigidBody", "ViewModel" };
    for (Query q = World_Query((World *)w, ids, 2); Query_Next(&q);) {
        const CModel *cm = q.data[0];
        if (cm->hidden || !cm->path[0]) continue;
        bool moves = false;
        for (int i = 0; i < 3; i++) {
            ComponentId id = World_FindComponent(w, moving[i]);
            if (id != COMPONENT_NONE && World_GetRaw((World *)w, q.entity, id)) moves = true;
        }
        if (moves || !CheckCollisionBoxes(Scene_EntityBounds(w, c, q.entity), reach)) continue;
        CacheEntry *e = entry_of(c, cm->path);
        if (!e || !e->loaded) continue;
        const Model *model = &e->model;
        Matrix m = MatrixMultiply(model->transform, ((const CWorldTransform *)q.data[1])->matrix);
        bool mirrored = MatrixDeterminant(m) < 0;
        for (int i = 0; i < model->meshCount; i++) {
            const Mesh *mesh = &model->meshes[i];
            if (!mesh->vertices) continue;
            Shade s;
            shade_of(c, e, model, cm, i, &s);
            if (see_through(&s)) continue;
            int surface = BakeScene_Surface(out, (BakeSurface){ .color = { s.color[0], s.color[1], s.color[2], s.color[3] }, .emission = { s.emission[0], s.emission[1], s.emission[2] },
                                                                .cut = s.params[2], .color_map = (int)s.map[MAP_ALBEDO], .emission_map = (int)s.map[MAP_EMISSION], .two_sided = s.tiling[2] > 0.5f });
            int count = mesh->indices ? mesh->triangleCount : mesh->vertexCount / 3;
            for (int t = 0; t < count; t++) {
                BakeTriangle tri = { .surface = surface, .tint = WHITE };
                int sum[3] = { 0 };
                for (int k = 0; k < 3; k++) {
                    int v = mesh->indices ? mesh->indices[3 * t + k] : 3 * t + k, to = mirrored ? 2 - k : k;
                    if (v >= mesh->vertexCount) v = 0;
                    tri.p[to] = Vector3Transform((Vector3){ mesh->vertices[3 * v], mesh->vertices[3 * v + 1], mesh->vertices[3 * v + 2] }, m);
                    if (mesh->texcoords) { tri.uv[to][0] = mesh->texcoords[2 * v] * s.tiling[0]; tri.uv[to][1] = mesh->texcoords[2 * v + 1] * s.tiling[1]; }
                    for (int j = 0; j < 3; j++) sum[j] += mesh->colors ? mesh->colors[4 * v + j] : 255;
                }
                tri.tint = (Color){ (unsigned char)(sum[0] / 3), (unsigned char)(sum[1] / 3), (unsigned char)(sum[2] / 3), 255 };
                if (!BakeScene_Add(out, tri)) return;
            }
        }
    }
}

static int mesh_draw_calls;       // meshes sent to the GPU since Scene_Draw began (a batch of copies is one)
int Scene_DrawCalls(void) { return mesh_draw_calls; }
static bool batching = true;
void Scene_SetBatching(bool on) { batching = on; }

static const char *model_root;     // the project root the models were loaded from (materials' shaders are found there)

// What a material's own shader is given besides the mesh (images, parameters, time, lights)
static void custom_bind(RenderDraw *d, const MaterialShader *ms, const CustomRef *m, const Shade *s) {
    d->diffuse = s->color;
    if (ms->tex_albedo >= 0 && ms->tex_albedo < RENDER_MAX_IMAGES) d->images[ms->tex_albedo].id = s->map[MAP_ALBEDO];
    if (ms->tex_rough >= 0 && ms->tex_rough < RENDER_MAX_IMAGES) d->images[ms->tex_rough].id = s->map[MAP_ROUGH];
    for (int k = 0; k < 4; k++)
        if (ms->tex_map[k] >= 0 && ms->tex_map[k] < RENDER_MAX_IMAGES) d->images[ms->tex_map[k]].id = m->map[k];
    for (int k = 0; k < 4; k++) if (ms->param[k] >= 0) Render_SetUniform(ms->sh, ms->param[k], &m->param[k], 16);
    if (ms->tex_scene >= 0 && ms->tex_scene < RENDER_MAX_IMAGES) d->images[ms->tex_scene] = PostFx_Behind();
    if (ms->time >= 0) { float t = (float)GetTime(); Render_SetUniform(ms->sh, ms->time, &t, 4); }
    Lighting_Apply(ms->sh, &ms->locs, view_eye());
}

static float grow_by;             // ExtraPass: how far the next meshes stand out along their normals, in the model's own units

// Two-sided things: both sides; see-through ones the far side first, so that the near one lies over it
// A mirrored thing (scaled by less than 0) has its triangles the other way round
static bool is_mirrored(Matrix m) { return MatrixDeterminant(m) < 0; }
static RenderCull other_side(RenderCull c) { return c == RENDER_CULL_BACK ? RENDER_CULL_FRONT : c == RENDER_CULL_FRONT ? RENDER_CULL_BACK : c; }

static void draw_sided(const RenderDraw *d, const Shade *s) {
    const bool mirrored = is_mirrored(d->model);
    if (s->tiling[2] <= 0.5f && !mirrored) { Render_Draw(d); return; }
    RenderState saved = Render_GetState(), st = saved;
    if (s->tiling[2] <= 0.5f) {
        st.cull = other_side(st.cull);
        Render_SetState(st);
        Render_Draw(d);
        Render_SetState(saved);
        return;
    }
    if (see_through(s)) {
        st.cull = mirrored ? RENDER_CULL_BACK : RENDER_CULL_FRONT;
        Render_SetState(st);
        Render_Draw(d);
        st.cull = other_side(st.cull);
    } else st.cull = RENDER_CULL_NONE;
    Render_SetState(st);
    Render_Draw(d);
    Render_SetState(saved);
}

// A mesh with its material's own shader (material_shader.h); false if the shader is not usable: the normal one draws it
static bool draw_custom(const Model *model, int i, Matrix world, const Shade *s) {
    const CustomRef *m = &custom_refs[s->custom - 1];
    const MaterialShader *ms = MaterialShader_Get(model_root, m->shader);
    const Mesh *mesh = &model->meshes[i];
    if (!ms || !mesh->vboId || !mesh->vaoId) return false;
    RenderDraw d = { .shader = ms->sh, .model = MatrixMultiply(model->transform, world) };
    for (int a = 0; a < RENDER_MESH_ATTRS; a++) d.attrs[a].id = mesh->vboId[a];
    if (mesh->indices) d.indices.id = mesh->vboId[6];
    d.count = d.indices.id ? mesh->triangleCount * 3 : mesh->vertexCount;
    custom_bind(&d, ms, m, s);
    mesh_draw_calls++;
    draw_sided(&d, s);
    return true;
}

// n copies of a mesh at once with the material's own shader, when its file asks for it (//@instance); mats are the
// copies' full model matrices. False: not instanced (draw_custom, one by one, then)
static bool draw_custom_instanced(const Model *model, int i, const Matrix *mats, int n, const Shade *s) {
    const CustomRef *m = &custom_refs[s->custom - 1];
    const MaterialShader *ms = MaterialShader_GetInstanced(model_root, m->shader);
    const Mesh *mesh = &model->meshes[i];
    if (!ms || ms->models < 0 || !mesh->vboId || !mesh->vaoId || n > MATERIAL_SHADER_INSTANCES) return false;
    RenderDraw d = { .shader = ms->sh, .model = MatrixIdentity(), .instances = n };
    for (int a = 0; a < RENDER_MESH_ATTRS; a++) d.attrs[a].id = mesh->vboId[a];
    if (mesh->indices) d.indices.id = mesh->vboId[6];
    d.count = d.indices.id ? mesh->triangleCount * 3 : mesh->vertexCount;
    custom_bind(&d, ms, m, s);
    float packed[MATERIAL_SHADER_INSTANCES * 16];
    for (int k = 0; k < n; k++) memcpy(packed + k * 16, MatrixToFloatV(mats[k]).v, 64);
    Render_SetUniform(ms->sh, ms->models, packed, n * 64);
    mesh_draw_calls++;
    RenderState saved = Render_GetState();
    if (s->tiling[2] > 0.5f) { RenderState st = saved; st.cull = RENDER_CULL_NONE; Render_SetState(st); }
    Render_Draw(&d);
    if (s->tiling[2] > 0.5f) Render_SetState(saved);
    return true;
}

static void draw_mesh(const Model *model, int i, Matrix world, const Shade *s) {
    if (s->custom && draw_custom(model, i, world, s)) return;
    mesh_draw_calls++;
    const Mesh *mesh = &model->meshes[i];
    if (!mesh->vboId || !mesh->vaoId) return;
    RenderDraw d = { .shader = model_shader, .model = MatrixMultiply(model->transform, world) };
    for (int a = 0; a < RENDER_MESH_ATTRS; a++) d.attrs[a].id = mesh->vboId[a];
    if (mesh->indices) d.indices.id = mesh->vboId[6];
    d.count = d.indices.id ? mesh->triangleCount * 3 : mesh->vertexCount;
    bind_surface(&d, model_shader, &model_surface, s);
    float grow[4] = { grow_by };
    Render_SetUniform(model_shader, model_grow, grow, 16);
    draw_sided(&d, s);
}

// n copies of a mesh at once; mats are their full model matrices (the model's own node transform included)
// tints: two colours (8 numbers) the copies lie between, or NULL
static void draw_mesh_instanced(const Model *model, int i, const Matrix *mats, int n, const Shade *s, const float *tints) {
    const Mesh *mesh = &model->meshes[i];
    if (!mesh->vboId || !mesh->vaoId || n <= 0) return;
    mesh_draw_calls++;
    RenderDraw d = { .shader = inst_shader, .model = MatrixIdentity(), .instances = n };
    for (int a = 0; a < RENDER_MESH_ATTRS; a++) d.attrs[a].id = mesh->vboId[a];
    if (mesh->indices) d.indices.id = mesh->vboId[6];
    d.count = d.indices.id ? mesh->triangleCount * 3 : mesh->vertexCount;
    bind_surface(&d, inst_shader, &inst_surface, s);
    float packed[INSTANCES * 16];
    for (int k = 0; k < n; k++) memcpy(packed + k * 16, MatrixToFloatV(mats[k]).v, 64);
    Render_SetUniform(inst_shader, inst_loc_models, packed, n * 64);
    static const float plain[8] = { 1, 1, 1, 1, 1, 1, 1, 1 };
    Render_SetUniform(inst_shader, inst_loc_tint, tints ? tints : plain, 32);
    Wind_Apply(inst_shader, &inst_wind, s->wind);
    const bool mirrored = is_mirrored(mats[0]);                    // (all are, or none: draw_batched)
    RenderState saved = Render_GetState();
    if (s->tiling[2] > 0.5f || mirrored) { RenderState st = saved; st.cull = (uint8_t)(s->tiling[2] > 0.5f ? RENDER_CULL_NONE : other_side(st.cull)); Render_SetState(st); }
    Render_Draw(&d);
    if (s->tiling[2] > 0.5f || mirrored) Render_SetState(saved);
}


// One copy of a skinned mesh: where it stands and what it is playing
typedef struct { Matrix world; float a[4], b[4], tint[4]; } SkinCopy;

static void draw_mesh_skinned(const Model *model, int i, RenderImage bones, const SkinCopy *copies, int n, const Shade *s) {
    const Mesh *mesh = &model->meshes[i];
    if (!mesh->vboId || !mesh->vaoId || n <= 0 || !mesh->vboId[7] || !mesh->vboId[8]) return;
    mesh_draw_calls++;
    RenderDraw d = { .shader = skin_shader, .model = MatrixIdentity(), .instances = n };
    for (int a = 0; a < RENDER_MESH_ATTRS; a++) d.attrs[a].id = mesh->vboId[a];
    d.attrs[RENDER_ATTR_BONES].id = mesh->vboId[7];
    d.attrs[RENDER_ATTR_WEIGHTS].id = mesh->vboId[8];
    if (mesh->indices) d.indices.id = mesh->vboId[6];
    d.count = d.indices.id ? mesh->triangleCount * 3 : mesh->vertexCount;
    bind_surface(&d, skin_shader, &skin_surface, s);
    if (skin_loc_bones >= 0 && skin_loc_bones < RENDER_MAX_IMAGES) d.images[skin_loc_bones] = bones;
    float mats[SKIN_INSTANCES * 16], a[SKIN_INSTANCES * 4], b[SKIN_INSTANCES * 4], tint[SKIN_INSTANCES * 4];
    for (int k = 0; k < n; k++) {
        memcpy(mats + k * 16, MatrixToFloatV(MatrixMultiply(model->transform, copies[k].world)).v, 64);
        memcpy(a + k * 4, copies[k].a, 16);
        memcpy(b + k * 4, copies[k].b, 16);
        memcpy(tint + k * 4, copies[k].tint, 16);
    }
    Render_SetUniform(skin_shader, skin_loc_models, mats, n * 64);
    Render_SetUniform(skin_shader, skin_loc_a, a, n * 16);
    Render_SetUniform(skin_shader, skin_loc_b, b, n * 16);
    Render_SetUniform(skin_shader, skin_loc_tint, tint, n * 16);
    RenderState saved = Render_GetState();
    if (s->tiling[2] > 0.5f) { RenderState st = saved; st.cull = RENDER_CULL_NONE; Render_SetState(st); }
    Render_Draw(&d);
    if (s->tiling[2] > 0.5f) Render_SetState(saved);
}

// The shadow passes' depth shaders for scatter copies: the same depth the plain ones write
// (shadows.c: the sun's, local_shadows.c: point and spot lights'), with each copy's matrix
// picked by the instance number.
#if defined(RLC_HLSL)
#define DEPTH_VS(DEPTH) \
    "cbuffer vs_params : register(b0) { float4x4 mvp; float4x4 instModel[128]; };\n" \
    "struct vs_in { float3 vertexPosition : POSITION; float4 vertexTangent : TANGENT; uint iid : SV_InstanceID; };\n" \
    "struct vs_out { float depth : TEXCOORD0; float4 pos : SV_Position; };\n" \
    "vs_out main(vs_in i) { vs_out o; o.pos = mul(mvp, mul(instModel[i.iid], float4(i.vertexPosition, 1.0 + step(1e30, abs(i.vertexTangent.w))))); o.depth = " DEPTH "; return o; }\n"
static const char *DEPTH_FS =
    "struct ps_in { float depth : TEXCOORD0; };\n"
    "float4 main(ps_in i) : SV_Target0 { return float4(i.depth, 0.0, 0.0, 1.0); }\n";
static const char *DEPTH_VS_SUN = DEPTH_VS("o.pos.z / o.pos.w");
static const char *DEPTH_VS_LOCAL = DEPTH_VS("o.pos.w * 0.01");
#else
#define DEPTH_VS(DEPTH) \
    "#version 330\n" \
    "in vec3 vertexPosition; in vec4 vertexTangent; uniform mat4 mvp; uniform mat4 instModel[128]; out float depth;\n" \
    "void main() { gl_Position = mvp * (instModel[gl_InstanceID] * vec4(vertexPosition, 1.0 + step(1e30, abs(vertexTangent.w)))); depth = " DEPTH "; }\n"
static const char *DEPTH_FS =
    "#version 330\n"
    "in float depth; out vec4 finalColor;\n"
    "void main() { finalColor = vec4(depth, 0.0, 0.0, 1.0); }\n";
static const char *DEPTH_VS_SUN = DEPTH_VS("gl_Position.z / gl_Position.w * 0.5 + 0.5");
static const char *DEPTH_VS_LOCAL = DEPTH_VS("gl_Position.w * 0.01");
#endif

// The same for skinned copies: SKIN_VS's posing, writing depth only (a crowd casts the shadow of the pose it is in)
#if defined(RLC_HLSL)
#define SKIN_DEPTH_VS(DEPTH) \
    "cbuffer vs_params : register(b0) { float4x4 mvp; float4x4 instModel[64]; float4 instAnimA[64]; float4 instAnimB[64]; };\n" \
    "Texture2D dataBones : register(t0);\n" \
    "struct vs_in { float3 vertexPosition : POSITION; float4 vertexTangent : TANGENT; float4 vertexBoneIds : TEXCOORD2; float4 vertexBoneWeights : TEXCOORD3; uint iid : SV_InstanceID; };\n" \
    "struct vs_out { float depth : TEXCOORD0; float4 pos : SV_Position; };\n" \
    "float4 row(int x, float4 a, float4 b, float k) { float4 r = lerp(dataBones.Load(int3(x, (int)a.x, 0)), dataBones.Load(int3(x, (int)a.y, 0)), a.z);\n" \
    "    if (a.w > 0.0) r = lerp(r, lerp(dataBones.Load(int3(x, (int)b.x, 0)), dataBones.Load(int3(x, (int)b.y, 0)), b.z), a.w); return r; }\n" \
    "vs_out main(vs_in i) {\n" \
    "    vs_out o; float4 A = instAnimA[i.iid], B = instAnimB[i.iid]; float4 p4 = float4(i.vertexPosition, 1.0); float3 sp = float3(0, 0, 0);\n" \
    "    for (int k = 0; k < 4; k++) { float w = i.vertexBoneWeights[k]; if (w <= 0.0) continue; int x = (int)(i.vertexBoneIds[k] + 0.5) * 3;\n" \
    "        sp += w * float3(dot(row(x, A, B, 0), p4), dot(row(x + 1, A, B, 0), p4), dot(row(x + 2, A, B, 0), p4)); }\n" \
    "    o.pos = mul(mvp, mul(instModel[i.iid], float4(sp, 1.0 + step(1e30, abs(i.vertexTangent.w))))); o.depth = " DEPTH "; return o; }\n"
#else
#define SKIN_DEPTH_VS(DEPTH) \
    "#version 330\n" \
    "in vec3 vertexPosition; in vec4 vertexTangent; in vec4 vertexBoneIds; in vec4 vertexBoneWeights;\n" \
    "uniform mat4 mvp; uniform mat4 instModel[64]; uniform vec4 instAnimA[64]; uniform vec4 instAnimB[64]; uniform sampler2D dataBones; out float depth;\n" \
    "vec4 row(int x, vec4 a, vec4 b) { vec4 r = mix(texelFetch(dataBones, ivec2(x, int(a.x)), 0), texelFetch(dataBones, ivec2(x, int(a.y)), 0), a.z);\n" \
    "    if (a.w > 0.0) r = mix(r, mix(texelFetch(dataBones, ivec2(x, int(b.x)), 0), texelFetch(dataBones, ivec2(x, int(b.y)), 0), b.z), a.w); return r; }\n" \
    "void main() {\n" \
    "    vec4 A = instAnimA[gl_InstanceID], B = instAnimB[gl_InstanceID]; vec4 p4 = vec4(vertexPosition, 1.0); vec3 sp = vec3(0.0);\n" \
    "    for (int k = 0; k < 4; k++) { float w = vertexBoneWeights[k]; if (w <= 0.0) continue; int x = int(vertexBoneIds[k] + 0.5) * 3;\n" \
    "        sp += w * vec3(dot(row(x, A, B), p4), dot(row(x + 1, A, B), p4), dot(row(x + 2, A, B), p4)); }\n" \
    "    gl_Position = mvp * (instModel[gl_InstanceID] * vec4(sp, 1.0 + step(1e30, abs(vertexTangent.w)))); depth = " DEPTH "; }\n"
#endif
#if defined(RLC_HLSL)
static const char *SKIN_DEPTH_SUN = SKIN_DEPTH_VS("o.pos.z / o.pos.w");
static const char *SKIN_DEPTH_LOCAL = SKIN_DEPTH_VS("o.pos.w * 0.01");
#else
static const char *SKIN_DEPTH_SUN = SKIN_DEPTH_VS("gl_Position.z / gl_Position.w * 0.5 + 0.5");
static const char *SKIN_DEPTH_LOCAL = SKIN_DEPTH_VS("gl_Position.w * 0.01");
#endif
// Copies with holes (leaves, fences) and in the wind: the same depth, where the picture is not cut away
#if defined(RLC_HLSL)
#define CUT_DEPTH_VS(DEPTH) \
    "cbuffer vs_params : register(b0) { float4x4 mvp; float4x4 instModel[128]; " WIND_UNIFORMS " };\n" WIND_VS \
    "struct vs_in { float3 vertexPosition : POSITION; float2 vertexTexCoord : TEXCOORD0; float4 vertexColor : COLOR0; float4 vertexTangent : TANGENT; uint iid : SV_InstanceID; };\n" \
    "struct vs_out { float3 uv : TEXCOORD1; float depth : TEXCOORD0; float4 pos : SV_Position; };\n" \
    "vs_out main(vs_in i) { vs_out o; float4x4 m = instModel[i.iid]; float3 root = mul(m, float4(0.0, 0.0, 0.0, 1.0)).xyz;\n" \
    "    float3 w = eb_wind(mul(m, float4(i.vertexPosition, 1.0)).xyz, root, length(mul(m, float4(0.0, 1.0, 0.0, 0.0)).xyz));\n" \
    "    o.uv = float3(i.vertexTexCoord, i.vertexColor.a); o.pos = mul(mvp, float4(w, 1.0 + step(1e30, abs(i.vertexTangent.w)))); o.depth = " DEPTH "; return o; }\n"
static const char *CUT_DEPTH_FS =
    "cbuffer fs_params : register(b0) { float4 depthCut; };\n"      // tiling, the opacity that is cut away, the colour's own
    "Texture2D texture0 : register(t0); SamplerState texture0_smp : register(s0);\n"
    "struct ps_in { float3 uv : TEXCOORD1; float depth : TEXCOORD0; };\n"
    "float4 main(ps_in i) : SV_Target0 { clip(texture0.Sample(texture0_smp, i.uv.xy * depthCut.xy).a * i.uv.z * depthCut.w - depthCut.z); return float4(i.depth, 0.0, 0.0, 1.0); }\n";
static const char *CUT_DEPTH_SUN = CUT_DEPTH_VS("o.pos.z / o.pos.w");
static const char *CUT_DEPTH_LOCAL = CUT_DEPTH_VS("o.pos.w * 0.01");
#else
#define CUT_DEPTH_VS(DEPTH) \
    "#version 330\n" \
    "in vec3 vertexPosition; in vec2 vertexTexCoord; in vec4 vertexColor; in vec4 vertexTangent; uniform mat4 mvp; uniform mat4 instModel[128]; " WIND_UNIFORMS " out float depth; out vec3 uv;\n" WIND_VS \
    "void main() { mat4 m = instModel[gl_InstanceID]; vec3 root = (m * vec4(0.0, 0.0, 0.0, 1.0)).xyz;\n" \
    "    vec3 w = eb_wind((m * vec4(vertexPosition, 1.0)).xyz, root, length((m * vec4(0.0, 1.0, 0.0, 0.0)).xyz));\n" \
    "    uv = vec3(vertexTexCoord, vertexColor.a); gl_Position = mvp * vec4(w, 1.0 + step(1e30, abs(vertexTangent.w))); depth = " DEPTH "; }\n"
static const char *CUT_DEPTH_FS =
    "#version 330\n"
    "in float depth; in vec3 uv; uniform sampler2D texture0; uniform vec4 depthCut; out vec4 finalColor;\n"
    "void main() { if (texture(texture0, uv.xy * depthCut.xy).a * uv.z * depthCut.w < depthCut.z) discard; finalColor = vec4(depth, 0.0, 0.0, 1.0); }\n";
static const char *CUT_DEPTH_SUN = CUT_DEPTH_VS("gl_Position.z / gl_Position.w * 0.5 + 0.5");
static const char *CUT_DEPTH_LOCAL = CUT_DEPTH_VS("gl_Position.w * 0.01");
#endif
const char *scene_copies_vs_source(void) { return INST_VS; }              // for tests, as above
const char *scene_cut_depth_vs_source(bool local) { return local ? CUT_DEPTH_LOCAL : CUT_DEPTH_SUN; }
const char *scene_cut_depth_fs_source(void) { return CUT_DEPTH_FS; }
typedef struct { RenderShader sh; int models, cut, tex; WindLocs wind; } CutDepth;
static CutDepth depth_cut_sun, depth_cut_local;

static void load_cut_depth(CutDepth *d, const char *vs) {
    d->sh = Render_LoadShader(vs, CUT_DEPTH_FS);
    d->models = Render_ShaderLocation(d->sh, "instModel");
    d->cut = Render_ShaderLocation(d->sh, "depthCut");
    d->tex = Render_ShaderLocation(d->sh, "texture0") - RENDER_IMAGE_LOC;
    Wind_Locate(d->sh, &d->wind);
}

static RenderShader depth_inst_sun, depth_inst_local, depth_skin_sun, depth_skin_local;

RenderShader Scene_LoadDepthInstanced(bool local) {
    RenderShader r = Render_LoadShader(local ? DEPTH_VS_LOCAL : DEPTH_VS_SUN, DEPTH_FS);
    if (local) { depth_inst_local = r; depth_skin_local = Render_LoadShader(SKIN_DEPTH_LOCAL, DEPTH_FS); load_cut_depth(&depth_cut_local, CUT_DEPTH_LOCAL); }
    else { depth_inst_sun = r; depth_skin_sun = Render_LoadShader(SKIN_DEPTH_SUN, DEPTH_FS); load_cut_depth(&depth_cut_sun, CUT_DEPTH_SUN); }
    return r;
}

static void draw_mesh_depth_instanced(const Model *model, int i, const Matrix *mats, int n, RenderShader sh, int loc_models) {
    const Mesh *mesh = &model->meshes[i];
    if (!mesh->vboId || !mesh->vaoId || n <= 0) return;
    RenderDraw d = { .shader = sh, .model = MatrixIdentity(), .instances = n };
    for (int a = 0; a < RENDER_MESH_ATTRS; a++) d.attrs[a].id = mesh->vboId[a];
    if (mesh->indices) d.indices.id = mesh->vboId[6];
    d.count = d.indices.id ? mesh->triangleCount * 3 : mesh->vertexCount;
    float packed[INSTANCES * 16];
    for (int k = 0; k < n; k++) memcpy(packed + k * 16, MatrixToFloatV(mats[k]).v, 64);
    Render_SetUniform(sh, loc_models, packed, n * 64);
    Render_Draw(&d);
}

// What a mesh's shadow needs besides its shape: the holes of its picture, and the wind
static bool shadow_is_plain(const Shade *s) { return s->params[2] < 0.5f && s->wind[2] <= 0; }

static void draw_mesh_shadow(const Model *model, int i, const Matrix *mats, int n, RenderShader inst, const Shade *s) {
    const CutDepth *cut = inst.id == depth_inst_sun.id ? &depth_cut_sun : inst.id == depth_inst_local.id ? &depth_cut_local : NULL;
    if (shadow_is_plain(s) || !cut || !cut->sh.id) { draw_mesh_depth_instanced(model, i, mats, n, inst, Render_ShaderLocation(inst, "instModel")); return; }
    const Mesh *mesh = &model->meshes[i];
    if (!mesh->vboId || !mesh->vaoId || n <= 0) return;
    RenderDraw d = { .shader = cut->sh, .model = MatrixIdentity(), .instances = n };
    for (int a = 0; a < RENDER_MESH_ATTRS; a++) d.attrs[a].id = mesh->vboId[a];
    if (mesh->indices) d.indices.id = mesh->vboId[6];
    d.count = d.indices.id ? mesh->triangleCount * 3 : mesh->vertexCount;
    if (cut->tex >= 0 && cut->tex < RENDER_MAX_IMAGES) d.images[cut->tex].id = s->map[MAP_ALBEDO];
    float packed[INSTANCES * 16], hole[4] = { s->tiling[0], s->tiling[1], s->params[2] >= 0.5f ? s->params[2] : -1, s->color[3] };
    for (int k = 0; k < n; k++) memcpy(packed + k * 16, MatrixToFloatV(mats[k]).v, 64);
    Render_SetUniform(cut->sh, cut->models, packed, n * 64);
    Render_SetUniform(cut->sh, cut->cut, hole, 16);
    Wind_Apply(cut->sh, &cut->wind, s->wind);
    RenderState saved = Render_GetState();
    if (s->tiling[2] > 0.5f) { RenderState st = saved; st.cull = RENDER_CULL_NONE; Render_SetState(st); }
    Render_Draw(&d);
    if (s->tiling[2] > 0.5f) Render_SetState(saved);
}

static bool culling = true;
static SceneCullStats stats, scatter_stats;

// Every Scatter component: its copies, a chunk at a time, the chunks that are in view and in range
// depth: a shadow pass, drawn with this shader (Scene_LoadDepthInstanced) and no materials
void Scene_DrawCopies(ModelCache *c, const char *path, const char *material, const Matrix *places, int count) {
    const Model *model = ModelCache_Get(c, path);
    if (!model || !inst_shader_ready()) return;
    Lighting_Apply(inst_shader, &inst_locs, view_eye());
    CModel cm = { .tint = WHITE };
    snprintf(cm.path, sizeof cm.path, "%s", path);
    snprintf(cm.material, sizeof cm.material, "%s", material);
    CacheEntry *e = entry_of(c, path);
    for (int m = 0; m < model->meshCount; m++) {
        Shade sh;
        shade_of(c, e && e->loaded ? e : NULL, model, &cm, m, &sh);
        for (int i = 0; i < count; i += INSTANCES) {
            Matrix mats[INSTANCES];
            int n = count - i < INSTANCES ? count - i : INSTANCES;
            for (int k = 0; k < n; k++) mats[k] = MatrixMultiply(model->transform, places[i + k]);
            draw_mesh_instanced(model, m, mats, n, &sh, NULL);
        }
    }
}

static void draw_scatter(const World *w, ModelCache *c, const Frustum *view, Vector3 eye, const RenderShader *depth) {
    ComponentId id = World_FindComponent(w, CScatterType.name);
    if (id == COMPONENT_NONE) return;
    if (!depth && !inst_shader_ready()) return;
    const bool near_known = eye.x == eye.x;                               // (a baked shadow map has no eye: everything, whole)
    for (Query q = World_Query((World *)w, &id, 1); Query_Next(&q);) {
        const CScatter *sc = q.data[0];
        if (!sc->model[0]) continue;
        const Model *model = ModelCache_Get(c, sc->model);
        ScatterSet *set = Scatter_Get(c->root, sc->data);
        if (!model || !set) continue;
        const ScatterChunk *chunks;
        int nch = ScatterSet_Chunks(set, &chunks);
        const ScatterInstance *items = ScatterSet_Sorted(set);
        if (!nch || !items) continue;
        BoundingBox mb = ModelCache_Bounds(c, sc->model);
        float reach = box_empty(mb) ? 1.0f : fmaxf(Vector3Length(mb.min), Vector3Length(mb.max));
        float max_scale = 1;
        for (int i = 0; i < ScatterSet_Count(set); i++) if (items[i].scale > max_scale) max_scale = items[i].scale;
        reach *= max_scale;
        const Model *simple = sc->simpler[0] && sc->simpler_distance > 0 && near_known ? ModelCache_Get(c, sc->simpler) : NULL;
        const Model *looks[2] = { model, simple };
        const char *paths[2] = { sc->model, sc->simpler };
        static Shade shades[2][64];
        int ms[2] = { 0, 0 };
        float leafy = 0;
        for (int l = 0; l < 2; l++) {
            if (!looks[l]) continue;
            CModel cm = { .tint = WHITE };
            snprintf(cm.path, sizeof cm.path, "%s", paths[l]);
            snprintf(cm.material, sizeof cm.material, "%s", sc->material);
            CacheEntry *e = entry_of(c, paths[l]);
            ms[l] = looks[l]->meshCount < 64 ? looks[l]->meshCount : 64;
            for (int m = 0; m < ms[l]; m++) { shade_of(c, e && e->loaded ? e : NULL, looks[l], &cm, m, &shades[l][m]); if (!l) leafy = fmaxf(leafy, shades[l][m].coat[2]); }
        }
        const float tints[8] = { sc->tint_a.r / 255.0f, sc->tint_a.g / 255.0f, sc->tint_a.b / 255.0f, 1, sc->tint_b.r / 255.0f, sc->tint_b.g / 255.0f, sc->tint_b.b / 255.0f, 1 };
        const Card *card = NULL;                                          // flat pictures of it, for far away
        if (!depth && sc->card_distance > 0 && near_known && !box_empty(mb)) {
            CardPart parts[64];
            for (int m = 0; m < ms[0]; m++) {
                const Shade *sh = &shades[0][m];
                parts[m] = (CardPart){ .mesh = &model->meshes[m], .color = { sh->color[0], sh->color[1], sh->color[2], sh->color[3] }, .tiling = { sh->tiling[0], sh->tiling[1] },
                                       .cut = sh->params[2], .rough = sh->params[1], .two_sided = sh->tiling[2] > 0.5f, .albedo = sh->map[MAP_ALBEDO] };
            }
            if (!MatCache_Busy() || Cards_Has(sc->model, sc->material)) card = Cards_Of(sc->model, sc->material, ModelCache_Loads(c, sc->model) + (int)MatCache_Ready(), parts, ms[0], model->transform, mb);
        }
        if (!depth) Lighting_Apply(inst_shader, &inst_locs, eye);
        for (int ci = 0; ci < nch; ci++) {
            const ScatterChunk *ch = &chunks[ci];
            BoundingBox box = { { ch->min_x - reach, ch->min_y - reach, ch->min_z - reach }, { ch->max_x + reach, ch->max_y + reach, ch->max_z + reach } };
            if (sc->cull_distance > 0 && near_known) {                    // the nearest point of the box, flat
                float dx = fmaxf(fmaxf(box.min.x - eye.x, eye.x - box.max.x), 0), dz = fmaxf(fmaxf(box.min.z - eye.z, eye.z - box.max.z), 0);
                if (dx * dx + dz * dz > sc->cull_distance * sc->cull_distance) { if (!depth) scatter_stats.culled += ch->count; continue; }
            }
            if (culling && !Frustum_SeesBox(view, box)) { if (!depth) scatter_stats.culled += ch->count; continue; }
            if (!depth && Occlusion_Hides(box)) { scatter_stats.culled += ch->count; scatter_stats.hidden += ch->count; continue; }
            Matrix mats[2][INSTANCES];
            int kept[2] = { 0, 0 };
            for (int k = 0; k <= ch->count; k++) {
                for (int l = 0; l < 2; l++) {                             // a full batch, or the chunk's end
                    if (!kept[l] || (kept[l] < INSTANCES && k < ch->count)) continue;
                    const Model *mo = looks[l];
                    for (int m = 0; m < ms[l]; m++) {
                        const Shade *sh = &shades[l][m];
                        if (depth) { draw_mesh_shadow(mo, m, mats[l], kept[l], *depth, sh); continue; }
                        if (sh->custom) {                                  // the material's own shader: all at once, or one by one
                            if (draw_custom_instanced(mo, m, mats[l], kept[l], sh)) continue;
                            bool all = true;
                            for (int i = 0; i < kept[l] && all; i++) all = draw_custom(mo, m, MatrixMultiply(MatrixInvert(mo->transform), mats[l][i]), sh);
                            if (all) continue;
                        }
                        draw_mesh_instanced(mo, m, mats[l], kept[l], sh, tints);
                    }
                    kept[l] = 0;
                }
                if (k == ch->count) break;
                const ScatterInstance *in = &items[ch->first + k];
                float size = in->scale;
                int l = 0;
                if (near_known) {
                    float dx = in->x - eye.x, dz = in->z - eye.z, d = sqrtf(dx * dx + dz * dz);
                    if (sc->cull_distance > 0) {
                        if (d > sc->cull_distance) { if (!depth) scatter_stats.culled++; continue; }
                        size *= Clamp((sc->cull_distance - d) / (sc->cull_distance * 0.1f), 0.02f, 1);      // the last ones grow out of the ground
                    }
                    // Not all at the same distance, or a ring of changes runs through the forest
                    float jitter = 0.9f + 0.2f * (float)(((unsigned)(int)(in->x * 73.0f) * 7919u ^ (unsigned)(int)(in->z * 91.0f) * 104729u) % 1000u) / 1000.0f;
                    if (card && d > sc->card_distance * jitter) {
                        Cards_Add(card, (Vector3){ in->x, in->y, in->z }, in->yaw, size);
                        scatter_stats.drawn++;
                        continue;
                    }
                    if (simple && d > sc->simpler_distance * jitter) l = 1;
                }
                Matrix world = MatrixMultiply(MatrixMultiply(MatrixScale(size, size, size), MatrixRotateY(in->yaw)), MatrixTranslate(in->x, in->y, in->z));
                mats[l][kept[l]++] = MatrixMultiply(looks[l]->transform, world);
                if (!depth) scatter_stats.drawn++;
            }
        }
        if (card) mesh_draw_calls += Cards_Draw(card, eye, tints, leafy);
    }
}

// Something see-through. rank: which sheets of water it lies behind (draw_later)
typedef struct { Entity e; const Model *model; int mesh; Matrix world; Shade shade; Vector3 at; float dist; int rank; const CWater *water; } Later;     // water: a sheet that WaterDraw_Sheet draws
typedef struct { Later *at; int n, cap; } LaterList;

// Opaque meshes that are the same model, mesh and material are drawn together, up to INSTANCES copies a call
typedef struct { const Model *model; int mesh; Matrix world; Shade shade; bool mirrored; } Batched;

static int by_batch(const void *pa, const void *pb) {
    const Batched *a = pa, *b = pb;
    if (a->model != b->model) return a->model < b->model ? -1 : 1;
    if (a->mesh != b->mesh) return a->mesh - b->mesh;
    if (a->mirrored != b->mirrored) return (int)a->mirrored - (int)b->mirrored;
    return memcmp(&a->shade, &b->shade, sizeof a->shade);
}

static void draw_batched(Batched *list, int n, Vector3 eye) {
    Lighting_Apply(inst_shader, &inst_locs, eye);
    qsort(list, (size_t)n, sizeof *list, by_batch);
    Matrix mats[INSTANCES];
    for (int i = 0; i < n;) {
        int j = i + 1;
        while (j < n && j - i < INSTANCES && by_batch(&list[i], &list[j]) == 0) j++;
        if (j - i == 1 && list[i].shade.wind[2] <= 0) { draw_mesh(list[i].model, list[i].mesh, list[i].world, &list[i].shade); i = j; continue; }
        for (int k = i; k < j; k++) mats[k - i] = MatrixMultiply(list[i].model->transform, list[k].world);
        draw_mesh_instanced(list[i].model, list[i].mesh, mats, j - i, &list[i].shade, NULL);
        i = j;
    }
}

static int farthest_first(const void *a, const void *b) {
    const Later *x = a, *y = b;
    if (x->rank != y->rank) return x->rank < y->rank ? -1 : 1;
    if (x->dist != y->dist) return x->dist > y->dist ? -1 : 1;
    if (x->e != y->e) return x->e < y->e ? -1 : 1;               // (equally far: always the same order, or they flicker)
    return x->mesh - y->mesh;
}

static void add_later(LaterList *l, Later it) {
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 32;
        Later *grown = realloc(l->at, sizeof *l->at * (size_t)cap);
        if (!grown) return;
        l->at = grown; l->cap = cap;
    }
    l->at[l->n++] = it;
}

// Where the middle of one of a model's meshes is, in the model (worked out once): a car's windows are sorted each by itself
static Vector3 mesh_middle(CacheEntry *e, const Model *model, int mesh) {
    if (!e || !e->loaded || mesh >= model->meshCount) return (Vector3){ 0 };
    if (!e->middle || e->middle_loads != e->loads) {
        Vector3 *grown = realloc(e->middle, sizeof *e->middle * (size_t)model->meshCount);
        if (!grown) return (Vector3){ 0 };
        e->middle = grown;
        e->middle_loads = e->loads;
        for (int i = 0; i < model->meshCount; i++) {
            BoundingBox b = model->meshes[i].vertices ? GetMeshBoundingBox(model->meshes[i]) : (BoundingBox){ 0 };
            grown[i] = Vector3Transform(Vector3Scale(Vector3Add(b.min, b.max), 0.5f), model->transform);
        }
    }
    return e->middle[mesh];
}

// Water: every sheet is one of the see-through things
static void add_water(const World *world, ModelCache *c, LaterList *later) {
    ComponentId ids[] = { World_FindComponent(world, "Water"), World_FindComponent(world, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return;
    if (!c->has_sheet) {
        c->sheet = LoadModelFromMesh(GenMeshPlane(1, 1, 1, 1));
        c->has_sheet = true;
    }
    for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q);) {
        const CWater *wt = q.data[0];
        Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
        Matrix at = MatrixMultiply(MatrixScale(wt->size.x, 1, wt->size.y), MatrixTranslate(m.m12, m.m13, m.m14));
        Shade s = { 0 };
        s.color[0] = wt->color.r / 255.0f; s.color[1] = wt->color.g / 255.0f; s.color[2] = wt->color.b / 255.0f;
        s.color[3] = Clamp(wt->opacity, 0, 1) * wt->color.a / 255.0f;
        s.params[0] = 0.0f; s.params[1] = 0.04f; s.params[2] = 0.0f;        // smooth, see-through
        s.tiling[0] = s.tiling[1] = 1.0f; s.tiling[2] = 1.0f;               // (double sided)
        s.blend = MATERIAL_TRANSPARENT;
        add_later(later, (Later){ .e = q.entity, .model = &c->sheet, .world = at, .shade = s, .at = { m.m12, m.m13, m.m14 }, .rank = -1, .water = wt->clarity > 0 ? wt : NULL });
    }
}

// Everything see-through, the farthest first, without writing depth. A sheet of water is too big to have a distance: it goes
// after what lies on its other side and before what lies on the eye's. (That is exact: along a line of sight, what is beyond the
// sheet's height is behind the sheet.)
static void draw_later(LaterList *l, Vector3 eye) {
    float level[64];                            // the sheets' heights, the one farthest above or below the eye first
    int sheets = 0;
    for (int i = 0; i < l->n; i++) {
        if (l->at[i].rank >= 0 || sheets == 64) continue;
        float y = l->at[i].at.y;
        int k = sheets++;
        while (k > 0 && fabsf(level[k - 1] - eye.y) < fabsf(y - eye.y)) { level[k] = level[k - 1]; k--; }
        level[k] = y;
    }
    for (int i = 0; i < l->n; i++) {
        Later *it = &l->at[i];
        int k = 0;
        if (it->rank < 0) {
            while (k < sheets - 1 && level[k] != it->at.y) k++;
            it->rank = k * 2 + 1;
            it->dist = 0;
        } else {
            while (k < sheets && (it->at.y < level[k]) == (eye.y < level[k])) k++;       // the first it is behind
            it->rank = k * 2;
            it->dist = Vector3DistanceSqr(it->at, eye);
        }
        if (it->shade.maps[3] < 0 && !it->shade.custom) {        // glass: with no picture of what is behind it, plain see-through
            RenderImage behind = PostFx_Behind();
            if (behind.id) it->shade.map[MAP_HEIGHT] = behind.id;
            else it->shade.maps[3] = 0;
        }
    }
    qsort(l->at, (size_t)l->n, sizeof *l->at, farthest_first);
    RenderState saved = Render_GetState(), st = saved;
    st.depth_write = false;
    uint8_t add = Render_Blend((RenderBlend){ true, RENDER_SRC_ALPHA, RENDER_ONE, RENDER_ADD, RENDER_ZERO, RENDER_ONE, RENDER_ADD });
    for (int i = 0; i < l->n; i++) {
        st.blend = l->at[i].shade.blend == MATERIAL_ADDITIVE ? add : saved.blend;
        Render_SetState(st);
        if (l->at[i].water && WaterDraw_Sheet(l->at[i].water, l->at[i].at, eye, PostFx_Behind())) { mesh_draw_calls++; continue; }
        draw_mesh(l->at[i].model, l->at[i].mesh, l->at[i].world, &l->at[i].shade);
    }
    Render_SetState(saved);
}

// ---------- Culling ----------
// A model whose world box is wholly outside the view is not drawn. An animated one gets a
// generous box (its pose can reach beyond the rest pose's), and a model with no known bounds
// is always drawn.

void Scene_SetCulling(bool on) { culling = on; }
bool Scene_Culling(void) { return culling; }
SceneCullStats Scene_CullStats(void) { return stats; }

// A model's box in the world (empty: its bounds are not known)
static BoundingBox world_box(BoundingBox b, Matrix world, bool animated) {
    if (box_empty(b)) return b;
    BoundingBox wb = box_transform(b, world);
    if (animated) {
        Vector3 pad = Vector3Scale(Vector3Subtract(wb.max, wb.min), 0.5f);
        wb.min = Vector3Subtract(wb.min, pad);
        wb.max = Vector3Add(wb.max, pad);
    }
    return wb;
}

// ---------- Distance ----------

static float draw_distance_default;          // Scene_SetDrawDistance; 0 = no limit

void  Scene_SetDrawDistance(float metres) { draw_distance_default = metres > 0 ? metres : 0; }
float Scene_DrawDistance(void) { return draw_distance_default; }

// The file an entity's model is drawn from when seen from 'eye' (the model's own, or one of its
// ModelLod's simpler ones), or NULL when it is beyond its draw distance. Distances are to the
// nearest point of the model's box, so a big model does not vanish while you stand by it.
// 'base' is the model's cache entry when it is loaded and may be drawn from a simplified copy (not animated); *want is then set to
// 1 or 2 when that copy is due but not made (or asked for) yet.
static const char *path_from(const World *w, ComponentId lod_id, Entity entity, const CModel *m, BoundingBox wb,
                             Matrix world, Vector3 eye, const CacheEntry *base, int *want) {
    const CModelLod *lod = lod_id != COMPONENT_NONE ? World_GetRaw(w, entity, lod_id) : NULL;
    float limit = m->draw_distance != 0 ? m->draw_distance : draw_distance_default;
    if (want) *want = 0;
    if (lod || !base || !base->loaded || base->generated || (base->simplify < 0 ? !auto_lod_project : base->simplify == 0)) base = NULL;
    if (limit <= 0 && !lod && !base) return m->path;
    float far = Quality_Now()->draw_distance;
    Vector3 nearest = box_empty(wb) ? (Vector3){ world.m12, world.m13, world.m14 } : Vector3Max(wb.min, Vector3Min(eye, wb.max));
    float d = Vector3DistanceSqr(eye, nearest) / (far * far);
    if (limit > 0 && d > limit * limit) return NULL;
    if (lod && lod->mesh2[0] && lod->distance2 > 0 && d >= lod->distance2 * lod->distance2) return lod->mesh2;
    if (lod && lod->mesh1[0] && lod->distance1 > 0 && d >= lod->distance1 * lod->distance1) return lod->mesh1;
    if (base && !box_empty(wb)) {                  // by how many times its own size it is away
        Vector3 span = Vector3Subtract(wb.max, wb.min);
        float size = 0.5f * sqrtf(Vector3DotProduct(span, span)), dist = sqrtf(d);
        int level = dist >= fmaxf(24 * size, 60) ? 2 : dist >= fmaxf(8 * size, 20) ? 1 : 0;
        for (int l = level; l >= 1; l--) {
            if (base->lod_state[l - 1] == LOD_READY && base->lod[l - 1] && base->lod[l - 1]->loaded) return base->lod[l - 1]->path;
            if (base->lod_state[l - 1] == LOD_UNTRIED && want && !*want) *want = l;
        }
    }
    return m->path;
}

// An entity with a ViewModel, or under one: drawn by Scene_DrawViewModels, not with the world
static bool in_view_model(const World *world, Entity entity, ComponentId vm_id, float *fov, const CViewModel **found) {
    if (vm_id == COMPONENT_NONE) return false;
    for (int depth = 0; entity && depth < 4096; depth++, entity = Scene_Parent(world, entity)) {
        const CViewModel *v = World_GetRaw(world, entity, vm_id);
        if (v) { if (fov) *fov = v->fov; if (found) *found = v; return true; }
    }
    return false;
}

// Every Model is gathered, then tested on the job threads. A thread only reads: a model the cache
// has not met yet (which means loading it) is left for the main thread.
enum { CULL_NEW, CULL_SEEN, CULL_OUT, CULL_HIDDEN, CULL_SKIP };
typedef struct { Entity entity; const CModel *m; const CWorldTransform *wt; CacheEntry *entry; uint8_t state;
                 const char *path; BoundingBox box; } Candidate;     // path: the file to draw it from; box: in the world

typedef struct {
    const World   *world;
    ModelCache    *cache;
    const Frustum *view;             // NULL: everything is seen
    ComponentId    anim_id, vm_id, lod_id;
    bool           view_models;
    Vector3        eye;              // where distances are measured from
    Candidate     *items;
} CullPass;

static CacheEntry *cached_entry(const ModelCache *c, const char *path) {
    return c->cap && path[0] ? c->slots[find_slot(c->slots, c->cap, path)] : NULL;
}

// Decides what becomes of one. With 'load' false it gives up (CULL_NEW) on a model not yet in the cache.
static void test_candidate(const CullPass *p, Candidate *it, bool load) {
    it->state = CULL_NEW;
    CacheEntry *base = load ? entry_of(p->cache, it->m->path) : cached_entry(p->cache, it->m->path);
    if (!base && !load) return;
    it->entry = base;
    it->path = it->m->path;
    Matrix world = it->wt->matrix;
    bool animated = p->anim_id != COMPONENT_NONE && World_GetRaw(p->world, it->entity, p->anim_id);
    BoundingBox wb = world_box(base ? base->bounds : UNIT_CUBE, world, animated);
    it->box = wb;
    if (p->view && !box_empty(wb) && !Frustum_SeesBox(p->view, wb)) { it->state = CULL_OUT; return; }
    if (!p->view_models) {                     // (what is held in first person is never far)
        int want = 0;
        const char *path = path_from(p->world, p->lod_id, it->entity, it->m, wb, world, p->eye, animated ? NULL : base, &want);
        if (!path) { it->state = CULL_OUT; return; }
        if (want) {                                // its simplified copy is not started: asked for on the main thread, drawn whole meanwhile
            if (!load) { it->state = CULL_NEW; return; }
            lod_request(p->cache, base, want - 1);
        }
        if (path != it->m->path) {
            CacheEntry *far = load ? entry_of(p->cache, path) : cached_entry(p->cache, path);
            if (!far && !load) return;
            it->entry = far;
            it->path = path;
        }
    }
    it->state = CULL_SEEN;
}

static void cull_range(void *data, int begin, int end, int thread) {
    (void)thread;
    const CullPass *p = data;
    for (int i = begin; i < end; i++) {
        Candidate *it = &p->items[i];
        if (p->vm_id != COMPONENT_NONE && in_view_model(p->world, it->entity, p->vm_id, NULL, NULL) != p->view_models) {
            it->state = CULL_SKIP;
            continue;
        }
        test_candidate(p, it, false);
    }
}

// The tested models, in query order; valid until the next call
static Candidate *cull_models(CullPass *p, int *count) {
    static Candidate *items;            // kept between frames (main thread only)
    static int cap;
    int n = 0;
    ComponentId ids[] = { World_FindComponent(p->world, "Model"), World_FindComponent(p->world, "WorldTransform") };
    *count = 0;
    lod_poll(p->cache);
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return NULL;
    for (Query q = World_Query((World *)p->world, ids, 2); Query_Next(&q);) {
        if (((const CModel *)q.data[0])->hidden) continue;           // fog of war, or a game, says not drawn
        if (still_models_only && p->anim_id != COMPONENT_NONE && World_GetRaw(p->world, q.entity, p->anim_id)) continue;
        if (n == cap) {
            int next = cap ? cap * 2 : 256;
            Candidate *grown = realloc(items, sizeof *items * (size_t)next);
            if (!grown) break;
            items = grown; cap = next;
        }
        items[n++] = (Candidate){ q.entity, q.data[0], q.data[1], NULL, CULL_NEW, NULL, { { 0, 0, 0 }, { 0, 0, 0 } } };
    }
    p->items = items;
    Jobs_ParallelFor(n, 2048, cull_range, p);
    for (int i = 0; i < n; i++) {
        if (items[i].state == CULL_NEW) test_candidate(p, &items[i], true);
    }
    *count = n;
    return items;
}

SceneCullStats Scene_Cull(const World *w, ModelCache *c, const Frustum *view, Vector3 eye) {
    SceneCullStats out = { 0 };
    if (!c) return out;
    PROFILE_ZONE(z_cull, "Cull");
    Profiler_Begin(z_cull);
    CullPass p = { w, c, view, World_FindComponent(w, "Animator"), COMPONENT_NONE, World_FindComponent(w, "ModelLod"),
                   false, eye, NULL };
    int n;
    const Candidate *it = cull_models(&p, &n);
    for (int i = 0; i < n; i++) {
        if (it[i].state == CULL_SEEN) out.drawn++;
        else out.culled++;
    }
    Profiler_End(z_cull);
    return out;
}


// ---------- What is behind something big ----------

static bool hiding = true;
void Scene_SetHiding(bool on) { hiding = on; }
bool Scene_Hiding(void) { return hiding; }

typedef struct { float area; int tri; } Sized;
static int largest_first(const void *a, const void *b) { const float x = ((const Sized *)a)->area, y = ((const Sized *)b)->area; return (x < y) - (x > y); }

// The triangles that make up most of each mesh's surface. Leaving small ones out only makes holes, so nothing is hidden by mistake
#define COVER_MOST 3000
static bool cover_of(CacheEntry *e) {
    if (e->cover && e->cover_loads == e->loads) return true;
    free(e->cover); free(e->cover_at);
    e->cover = NULL; e->cover_at = NULL;
    const Model *m = &e->model;
    e->cover_loads = e->loads;
    e->cover = calloc((size_t)(m->meshCount > 0 ? m->meshCount : 1), sizeof *e->cover);
    if (!e->cover) return false;
    int all = 0;
    for (int i = 0; i < m->meshCount; i++) {
        const Mesh *mesh = &m->meshes[i];
        e->cover[i].first = all;
        const int count = mesh->indices ? mesh->triangleCount : mesh->vertexCount / 3;
        if (!mesh->vertices || mesh->boneWeights || count < 1) continue;
        Sized *by = malloc(sizeof *by * (size_t)count);
        Vector3 *grown = realloc(e->cover_at, sizeof(Vector3) * 3 * (size_t)(all + (count < COVER_MOST ? count : COVER_MOST)));
        if (grown) e->cover_at = grown;
        if (!by || !grown) { free(by); continue; }
        double sum = 0, got = 0;
        Vector3 p[3];
        for (int pass = 0; pass < 2; pass++) {
            for (int t = 0; t < count && (pass == 0 || (t < COVER_MOST && got < sum * 0.98)); t++) {
                const int from = pass ? by[t].tri : t;
                for (int k = 0; k < 3; k++) {
                    int v = mesh->indices ? mesh->indices[3 * from + k] : 3 * from + k;
                    if (v >= mesh->vertexCount) v = 0;
                    p[k] = Vector3Transform((Vector3){ mesh->vertices[3 * v], mesh->vertices[3 * v + 1], mesh->vertices[3 * v + 2] }, m->transform);
                }
                if (pass) { memcpy(e->cover_at + (all + t) * 3, p, sizeof p); got += by[t].area; e->cover[i].n = t + 1; continue; }
                by[t] = (Sized){ Vector3Length(Vector3CrossProduct(Vector3Subtract(p[1], p[0]), Vector3Subtract(p[2], p[0]))), t };
                sum += by[t].area;
            }
            if (!pass) qsort(by, (size_t)count, sizeof *by, largest_first);
        }
        free(by);
        all += e->cover[i].n;
    }
    return true;
}

typedef struct { Candidate *items; const World *world; ComponentId anim, extra; } HidePass;
static void hide_range(void *data, int begin, int end, int thread) {
    (void)thread;
    const HidePass *p = data;
    for (int i = begin; i < end; i++) {
        Candidate *it = &p->items[i];
        if (it->state != CULL_SEEN || !Occlusion_Hides(it->box)) continue;
        // (an animated one is posed when it is drawn, and its shadow may be in view; an ExtraPass can show what is hidden)
        if ((p->anim != COMPONENT_NONE && World_GetRaw(p->world, it->entity, p->anim)) || (p->extra != COMPONENT_NONE && World_GetRaw(p->world, it->entity, p->extra))) continue;
        it->state = CULL_HIDDEN;
    }
}

#define COVERS 256                       // things that hide others, and their triangles: the largest on the screen
#define COVER_TRIANGLES 60000
// Marks the models that lie behind others or behind hills; how many
static int hide_covered(const World *w, ModelCache *c, Candidate *items, int n, Vector3 eye, ComponentId anim_id) {
    Occlusion_End();
    if (!hiding || !culling || (n < 16 && World_FindComponent(w, CScatterType.name) == COMPONENT_NONE)) return 0;
    int tw, th;
    Render_TargetSize(&tw, &th);
    if (!Occlusion_Begin(Render_View(), Render_Projection(), tw, th)) return 0;
    PROFILE_ZONE(zone, "Hidden");
    Profiler_Begin(zone);
    static Sized best[COVERS];
    int best_n = 0;
    for (int i = 0; i < n; i++) {
        const Candidate *it = &items[i];
        if (it->state != CULL_SEEN || !it->entry || !it->entry->loaded || box_empty(it->box)) continue;
        const float across = Vector3Distance(it->box.min, it->box.max), size = across / fmaxf(Vector3Distance(eye, Vector3Clamp(eye, it->box.min, it->box.max)) + across * 0.1f, 0.01f);
        if (size < 0.12f || (best_n == COVERS && size <= best[COVERS - 1].area)) continue;
        if (anim_id != COMPONENT_NONE && World_GetRaw(w, it->entity, anim_id)) continue;
        int at = best_n < COVERS ? best_n++ : COVERS - 1;
        for (; at > 0 && best[at - 1].area < size; at--) best[at] = best[at - 1];
        best[at] = (Sized){ size, i };
    }
    int left = COVER_TRIANGLES;
    for (int k = 0; k < best_n && left > 0; k++) {
        const Candidate *it = &items[best[k].tri];
        if (!cover_of(it->entry)) continue;
        for (int i = 0; i < it->entry->model.meshCount; i++) {
            if (!it->entry->cover[i].n) continue;
            Shade s;
            shade_of(c, it->entry, &it->entry->model, it->m, i, &s);
            if (see_through(&s) || s.custom || !shadow_is_plain(&s)) continue;      // not one with holes, or that sways
            const int take = it->entry->cover[i].n < left ? it->entry->cover[i].n : left;
            Occlusion_Add(it->entry->cover_at + it->entry->cover[i].first * 3, take, it->wt->matrix, s.tiling[2] > 0.5f);
            left -= take;
        }
    }
    Occlusion_AddGround(ground_now, eye);
    Occlusion_Finish();
    HidePass p = { items, w, anim_id, World_FindComponent(w, "ExtraPass") };
    Jobs_ParallelFor(n, 256, hide_range, &p);
    int hidden = 0;
    for (int i = 0; i < n; i++) hidden += items[i].state == CULL_HIDDEN;
    Profiler_End(zone);
    return hidden;
}

// ---------- Animated copies on the GPU ----------

static int skin_min = 4;                 // copies of one model before they are skinned on the GPU
static int skin_drawn;                   // copies drawn that way since Scene_Draw began
void Scene_SetGpuSkinning(int min_copies) { skin_min = min_copies; }
int  Scene_GpuSkinned(void) { return skin_drawn; }

// The two rows of the baked texture a clip's frame lies between, and how far
static void skin_rows(const CacheEntry *e, int clip, float frame, bool loop, float *r0, float *r1, float *frac) {
    int n = e->clips[clip].keyframeCount, f = (int)frame;
    float t = frame - (float)f;
    if (f >= n) f %= n;
    int next = f + 1;
    if (next >= n) next = loop ? next % n : n - 1;
    *r0 = (float)(e->clip_row[clip] + f);
    *r1 = (float)(e->clip_row[clip] + next);
    *frac = Clamp(t, 0.0f, 1.0f);
}

// Where a copy's animator says it is, as instAnimA / instAnimB; false if it has no usable clip
static bool skin_pose(const CacheEntry *e, const CAnimator *a, float A[4], float B[4]) {
    int clip = find_clip(e, a->clip);
    if (clip < 0 || e->clips[clip].keyframeCount <= 0) return false;
    skin_rows(e, clip, Anim_Frame(&e->clips[clip], a->time, a->loop), a->loop, &A[0], &A[1], &A[2]);
    A[3] = 0;
    B[0] = B[1] = B[2] = B[3] = 0;
    int from = a->fade > 0 && a->from[0] ? find_clip(e, a->from) : -1;
    if (from >= 0 && from != clip && e->clips[from].keyframeCount > 0) {          // crossfading: the clip fading out is B
        skin_rows(e, from, Anim_Frame(&e->clips[from], a->from_time, a->loop), a->loop, &B[0], &B[1], &B[2]);
        A[3] = 1.0f - Anim_Ease(a->fade_time / a->fade);
    }
    return true;
}

typedef struct { CacheEntry *entry; const Model *model; int mesh; Shade shade; SkinCopy copy; } SkinQueued;

static int by_skin(const void *pa, const void *pb) {
    const SkinQueued *a = pa, *b = pb;
    if (a->entry != b->entry) return a->entry < b->entry ? -1 : 1;
    if (a->mesh != b->mesh) return a->mesh - b->mesh;
    return memcmp(&a->shade, &b->shade, sizeof a->shade);
}

static int by_skin_mesh(const void *pa, const void *pb) {
    const SkinQueued *a = pa, *b = pb;
    if (a->entry != b->entry) return a->entry < b->entry ? -1 : 1;
    return a->mesh - b->mesh;
}

static void draw_skinned(SkinQueued *list, int n, Vector3 eye) {
    Lighting_Apply(skin_shader, &skin_locs, eye);
    qsort(list, (size_t)n, sizeof *list, by_skin);
    SkinCopy copies[SKIN_INSTANCES];
    for (int i = 0; i < n;) {
        int j = i + 1;
        while (j < n && j - i < SKIN_INSTANCES && by_skin(&list[i], &list[j]) == 0) j++;
        for (int k = i; k < j; k++) copies[k - i] = list[k].copy;
        draw_mesh_skinned(list[i].model, list[i].mesh, list[i].entry->bone_tex, copies, j - i, &list[i].shade);
        i = j;
    }
}

// ---------- ExtraPass (extra_pass.h) ----------

typedef struct { const Candidate *seen; const CExtraPass *pass; } Extra;
typedef struct { Extra *at; int n; bool hidden; } ExtraList;      // those in view; hidden: some show what is hidden

static void find_extra(const World *w, ComponentId id, const Candidate *seen, int seen_n, ExtraList *out) {
    int cap = 0;
    for (int k = 0; k < seen_n; k++) {
        const CExtraPass *p = seen[k].state == CULL_SEEN ? World_GetRaw(w, seen[k].entity, id) : NULL;
        if (!p || !p->enabled) continue;
        if (out->n == cap) {
            cap = cap ? cap * 2 : 16;
            Extra *grown = realloc(out->at, sizeof *out->at * (size_t)cap);
            if (!grown) return;
            out->at = grown;
        }
        out->at[out->n++] = (Extra){ &seen[k], p };
        if (p->mode == EXTRA_PASS_HIDDEN) out->hidden = true;
    }
}

static void draw_extra(const World *w, ModelCache *c, const ExtraList *list, int mode, ComponentId anim_id) {
    RenderState saved = Render_GetState(), st = saved;
    Lighting_Apply(model_shader, &model_locs, view_eye());
    for (int k = 0; k < list->n; k++) {
        const CExtraPass *p = list->at[k].pass;
        const Candidate *it = list->at[k].seen;
        CacheEntry *e = it->entry;
        if (p->mode != mode || !e || !e->loaded) continue;
        const Model *model = &e->model;
        Matrix world = it->wt->matrix, whole = MatrixMultiply(model->transform, world);
        float scale = cbrtf(fabsf(MatrixDeterminant(whole)));
        if (scale < 1e-6f) continue;
        pose(e, anim_id != COMPONENT_NONE ? World_GetRaw(w, it->entity, anim_id) : NULL);
        CModel look = *it->m;
        look.tint = p->color;
        memcpy(look.material, p->material, sizeof look.material);
        for (int i = 0; i < model->meshCount; i++) {
            Shade s = { 0 };
            if (p->material[0]) shade_of(c, e, model, &look, i, &s);
            else {                                                  // the colour alone: it glows, no light falls on it
                s.color[3] = (float)p->color.a / 255.0f;
                s.emission[0] = (float)p->color.r / 255.0f; s.emission[1] = (float)p->color.g / 255.0f; s.emission[2] = (float)p->color.b / 255.0f;
                s.params[1] = -1;
                s.tiling[0] = s.tiling[1] = 1;
                s.blend = p->color.a < 255 ? MATERIAL_TRANSPARENT : MATERIAL_OPAQUE;
            }
            if (s.maps[3] < 0) s.maps[3] = 0;                       // (not glass)
            st = saved;
            st.depth_write = mode == EXTRA_PASS_OUTLINE && !see_through(&s);
            st.depth_beyond = mode == EXTRA_PASS_HIDDEN;
            if (mode == EXTRA_PASS_ALWAYS) st.depth_test = false;
            if (mode == EXTRA_PASS_OUTLINE) { st.cull = RENDER_CULL_FRONT; s.tiling[2] = 0; }      // the far side of a bigger one: the model hides all but the rim
            if (s.blend == MATERIAL_ADDITIVE) st.blend = Render_Blend((RenderBlend){ true, RENDER_SRC_ALPHA, RENDER_ONE, RENDER_ADD, RENDER_ZERO, RENDER_ONE, RENDER_ADD });
            Render_SetState(st);
            grow_by = fmaxf(p->width, 0) / scale;
            draw_mesh(model, i, world, &s);
            grow_by = 0;
        }
    }
    Render_SetState(saved);
}

// view_models: draws only what is in first person (and counts it), else only what is not
static int draw_models(const World *w, ModelCache *c, bool view_models) {
    if (!c || !c->gpu) return 0;
    Vector3 eye = view_eye();
    model_root = c->root;
    if (!view_models) custom_n = 0;
    if (!view_models) {       // (the first-person pass keeps the lights the world was drawn with)
        if (!lighting_ready) { Lighting_Collect(w, eye); Shadows_Off(); LocalShadows_Off(); Lighting_Upload(); }
        lighting_ready = false;
    }
    ComponentId vm_id = World_FindComponent(w, "ViewModel");
    int drawn = 0;
    ComponentId ids[] = { World_FindComponent(w, "Model"), World_FindComponent(w, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return 0;
    bool lit = model_shader_ready();
    if (lit) Lighting_Apply(model_shader, &model_locs, eye);
    ComponentId anim_id = World_FindComponent(w, "Animator");
    Frustum view = Frustum_Current();
    if (!view_models) stats = (SceneCullStats){ 0 };
    LaterList later = { 0 };
    Batched *batch = NULL;
    int batch_n = 0, batch_cap = 0;
    bool batch_ok = batching && !view_models && inst_shader_ready();      // first-person models are drawn as they are
    bool skin_ok = batch_ok && skin_min > 0 && anim_id != COMPONENT_NONE && skin_shader_ready();
    SkinQueued *skinq = NULL;
    int skin_n = 0, skin_cap = 0;
    if (!view_models) skin_drawn = 0;
    PROFILE_ZONE(z_cull, "Cull");
    PROFILE_ZONE(z_anim, "Animation");
    Profiler_Begin(z_cull);
    CullPass pass = { w, c, culling ? &view : NULL, anim_id, vm_id, World_FindComponent(w, "ModelLod"),
                      view_models, eye, NULL };
    int seen_n;
    Candidate *seen = cull_models(&pass, &seen_n);
    Profiler_End(z_cull);
    if (!view_models) stats.hidden = hide_covered(w, c, seen, seen_n, eye, anim_id);
    if (skin_ok) {                                         // how many animated copies of each model are in view
        for (int k = 0; k < seen_n; k++) if (seen[k].entry) seen[k].entry->anim_count = 0;
        for (int k = 0; k < seen_n; k++)
            if (seen[k].state == CULL_SEEN && seen[k].entry && seen[k].entry->loaded && World_GetRaw(w, seen[k].entity, anim_id)) seen[k].entry->anim_count++;
    }
    // Decals go on what is drawn first; then come the models that do not take them, and those with a pass that shows what is hidden
    ComponentId pass_id = view_models ? COMPONENT_NONE : World_FindComponent(w, "ExtraPass");
    struct DecalList decals = { 0 };
    if (!view_models && lit) Decals_Collect(w, eye, &decals);
    ExtraList extra = { 0 };
    if (pass_id != COMPONENT_NONE && lit) find_extra(w, pass_id, seen, seen_n, &extra);
    int parts = decals.n || extra.hidden ? 2 : 1;
    for (int part = 0; part < parts; part++) {
    for (int k = 0; k < seen_n; k++) {
        if (seen[k].state == CULL_SKIP) continue;
        Entity entity = seen[k].entity;
        const CModel *m = seen[k].m;
        const CExtraPass *xp = extra.n ? World_GetRaw(w, entity, pass_id) : NULL;
        if (parts == 2) {
            bool last = m->no_decals || (anim_id != COMPONENT_NONE && World_GetRaw(w, entity, anim_id)) || (xp && xp->enabled && xp->mode == EXTRA_PASS_HIDDEN);
            if (last != (part == 1)) continue;
        }
        CacheEntry *e = seen[k].entry;
        const Model *model = e && e->loaded ? &e->model : ModelCache_Get(c, seen[k].path ? seen[k].path : m->path);
        if (!model) continue;
        drawn++;
        if (seen[k].state == CULL_OUT || seen[k].state == CULL_HIDDEN) { stats.culled++; continue; }
        stats.drawn++;
        Matrix world = seen[k].wt->matrix;
        if (e && e->loaded) {
            const CAnimator *a = anim_id != COMPONENT_NONE ? World_GetRaw(w, entity, anim_id) : NULL;
            if (a) Profiler_Begin(z_anim);
            SkinCopy sc;
            bool gpu = false;
            if (skin_ok && a && lit && !xp && e->anim_count >= skin_min && skin_ready(e) && skin_pose(e, a, sc.a, sc.b)) {
                gpu = true;                                // opaque only: see-through copies are sorted and drawn one by one
                for (int i = 0; i < model->meshCount && gpu; i++) {
                    Shade probe;
                    shade_of(c, e, model, m, i, &probe);
                    if (see_through(&probe) || probe.custom) gpu = false;
                }
            }
            if (gpu) {
                if (e->posed) rest_pose(e);
                sc.world = world;
                sc.tint[0] = m->tint.r / 255.0f; sc.tint[1] = m->tint.g / 255.0f; sc.tint[2] = m->tint.b / 255.0f; sc.tint[3] = m->tint.a / 255.0f;
                CModel plain = *m;
                plain.tint = WHITE;                        // the tint is the copy's own, not part of what batches together
                for (int i = 0; i < model->meshCount; i++) {
                    Shade s;
                    if (model->meshes[i].boneWeights && model->meshes[i].vboId && model->meshes[i].vboId[7]) {
                        shade_of(c, e, model, &plain, i, &s);
                        if (skin_n == skin_cap) {
                            int cap = skin_cap ? skin_cap * 2 : 256;
                            SkinQueued *grown = realloc(skinq, sizeof *skinq * (size_t)cap);
                            if (!grown) continue;
                            skinq = grown; skin_cap = cap;
                        }
                        skinq[skin_n++] = (SkinQueued){ e, model, i, s, sc };
                    } else {                               // a part that is not skinned stands where the model does
                        shade_of(c, e, model, m, i, &s);
                        if (batch_n == batch_cap) {
                            int cap = batch_cap ? batch_cap * 2 : 256;
                            Batched *grown = realloc(batch, sizeof *batch * (size_t)cap);
                            if (!grown) { draw_mesh(model, i, world, &s); continue; }
                            batch = grown; batch_cap = cap;
                        }
                        batch[batch_n++] = (Batched){ model, i, world, s, is_mirrored(world) };
                    }
                }
                skin_drawn++;
                Profiler_End(z_anim);
                continue;
            }
            pose(e, a);
            if (a) Profiler_End(z_anim);
        }
        if (!lit) { ModelDraw(model, world, m->tint, (RenderShader){ 0 }); continue; }
        for (int i = 0; i < model->meshCount; i++) {
            Shade s;
            shade_of(c, e && e->loaded ? e : NULL, model, m, i, &s);
            if (!see_through(&s)) {
                if (batch_ok && !s.custom && !xp && !(anim_id != COMPONENT_NONE && World_GetRaw(w, entity, anim_id))) {      // an animated copy has a pose of its own
                    if (batch_n == batch_cap) {
                        int cap = batch_cap ? batch_cap * 2 : 256;
                        Batched *grown = realloc(batch, sizeof *batch * (size_t)cap);
                        if (!grown) { draw_mesh(model, i, world, &s); continue; }
                        batch = grown; batch_cap = cap;
                    }
                    batch[batch_n++] = (Batched){ model, i, world, s, is_mirrored(world) };
                } else draw_mesh(model, i, world, &s);
                continue;
            }
            add_later(&later, (Later){ .e = entity, .model = model, .mesh = i, .world = world, .shade = s, .at = Vector3Transform(mesh_middle(e, model, i), world) });
        }
    }
    if (batch_n) draw_batched(batch, batch_n, eye);
    if (skin_n) draw_skinned(skinq, skin_n, eye);
    batch_n = skin_n = 0;
    if (part == 0 && !view_models) {
        scatter_stats = (SceneCullStats){ 0 };
        if (lit) {
            draw_scatter(w, c, &view, eye, NULL);
            mesh_draw_calls += Grass_Draw(w, c, ground_now, &view, eye);
        }
        stats.drawn += scatter_stats.drawn;
        stats.culled += scatter_stats.culled;
        stats.hidden += scatter_stats.hidden;
        Occlusion_End();
        if (decals.n) Decals_Draw(&decals, c->root, postfx_distance_now(w), eye);
        if (extra.hidden) draw_extra(w, c, &extra, EXTRA_PASS_HIDDEN, anim_id);
    }
    }
    Decals_Free(&decals);
    free(batch);
    free(skinq);
    if (!view_models) {
        PostFx_Solids(w, c);                       // ambient occlusion goes under what is see-through
        if (extra.n) { draw_extra(w, c, &extra, EXTRA_PASS_OVER, anim_id); draw_extra(w, c, &extra, EXTRA_PASS_OUTLINE, anim_id); }
        Hooks_RunDrawNow(DRAW_AFTER_SOLIDS);
        if (lit) add_water(w, c, &later);
    }
    if (later.n) draw_later(&later, eye);
    free(later.at);
    if (extra.n) draw_extra(w, c, &extra, EXTRA_PASS_ALWAYS, anim_id);
    free(extra.at);
    return drawn;
}

void Scene_Draw(const World *world, ModelCache *c) {
    if (!c || !c->gpu) return;
    PROFILE_ZONE(z_models, "Models");
    mesh_draw_calls = 0;
    VoxelWorlds_SetRoot(c->root);
    VoxelWorlds_DrawSolids(world);
    Profiler_Begin(z_models);
    draw_models(world, c, false);                        // and water, among the see-through things
    Profiler_End(z_models);
    VoxelWorlds_DrawLiquids(world);
    Sprites_Draw(world, c->root);
    Hooks_RunDrawNow(DRAW_AFTER_MODELS);
}

void scene_draw_surroundings(const World *world, ModelCache *c, Terrain *terrain, Vector3 eye, bool still_only) {
    Sky_Draw(world, c->root, eye);
    PostFx_ApplyFog(world);
    if (terrain) Terrain_Draw(terrain, eye);
    lighting_ready = true;
    still_models_only = still_only;
    Scene_Draw(world, c);
    still_models_only = false;
}

int Scene_DrawViewModels(const World *world, ModelCache *c) {
    if (!c || !c->gpu) return 0;
    ComponentId vm_id = World_FindComponent(world, "ViewModel");
    if (vm_id == COMPONENT_NONE) return 0;
    float fov = 0;
    ComponentId ids[] = { World_FindComponent(world, "Model"), World_FindComponent(world, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return 0;
    bool any = false;
    for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q) && !any;)
        any = in_view_model(world, q.entity, vm_id, &fov, NULL);
    if (!any) return 0;
    int tw, th;
    Render_TargetSize(&tw, &th);
    Matrix saved = Render_Projection();
    PostFx_ViewModels();
    Render_ClearDepth();
    Render_SetProjection(MatrixPerspective(Clamp(fov, 20, 120) * DEG2RAD, (double)tw / (double)(th > 0 ? th : 1), 0.01, 20.0));
    int n = draw_models(world, c, true);
    Render_Flush();
    Render_SetProjection(saved);
    return n;
}

// Where every model in view was, for motion blur: an open hash table of entities, this frame's and the last one's
typedef struct { Entity entity; Matrix world; } Place;
static struct { Place *at; size_t cap, n; } places[2];

static Place *place_of(int which, Entity e) {                 // its place, or the free one where it goes (NULL: no table)
    size_t cap = places[which].cap;
    if (!cap) return NULL;
    size_t i = (size_t)((uint32_t)e * 2654435761u) & (cap - 1);
    while (places[which].at[i].entity != ENTITY_NULL && places[which].at[i].entity != e) i = (i + 1) & (cap - 1);
    return &places[which].at[i];
}

static void remember_place(Entity e, Matrix world) {
    if (places[1].n * 2 >= places[1].cap) {
        size_t cap = places[1].cap ? places[1].cap * 2 : 256, old_cap = places[1].cap;
        Place *old = places[1].at, *grown = calloc(cap, sizeof *grown);
        if (!grown) return;
        places[1].at = grown;
        places[1].cap = cap;
        for (size_t i = 0; i < old_cap; i++) if (old[i].entity != ENTITY_NULL) *place_of(1, old[i].entity) = old[i];
        free(old);
    }
    Place *p = place_of(1, e);
    if (p->entity == ENTITY_NULL) places[1].n++;
    *p = (Place){ e, world };
}

void scene_draw_moved(const World *w, ModelCache *c, RenderShader s, Matrix now, Matrix before, bool forget) {
    if (!c || !c->gpu) return;
    if (places[1].cap) memset(places[1].at, 0, places[1].cap * sizeof *places[1].at);
    places[1].n = 0;
    ComponentId vm_id = World_FindComponent(w, "ViewModel"), anim_id = World_FindComponent(w, "Animator"), lod_id = World_FindComponent(w, "ModelLod");
    ComponentId ids[] = { World_FindComponent(w, "Model"), World_FindComponent(w, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return;
    int loc_now = forget ? -1 : Render_ShaderLocation(s, "nowMvp"), loc_before = forget ? -1 : Render_ShaderLocation(s, "beforeMvp");
    Frustum view = Frustum_Current();
    Matrix eye_at = MatrixInvert(Render_View());
    Vector3 eye = { eye_at.m12, eye_at.m13, eye_at.m14 };
    for (Query q = World_Query((World *)w, ids, 2); Query_Next(&q);) {
        const CModel *m = q.data[0];
        if (m->hidden || in_view_model(w, q.entity, vm_id, NULL, NULL)) continue;
        Matrix world = ((const CWorldTransform *)q.data[1])->matrix;
        remember_place(q.entity, world);
        const Place *old = forget ? NULL : place_of(0, q.entity);
        if (!old || old->entity == ENTITY_NULL || memcmp(&old->world, &world, sizeof world) == 0) continue;
        const CAnimator *a = anim_id != COMPONENT_NONE ? World_GetRaw(w, q.entity, anim_id) : NULL;
        BoundingBox wb = world_box(ModelCache_Bounds(c, m->path), world, a != NULL);
        if (culling && !box_empty(wb) && !Frustum_SeesBox(&view, wb)) continue;
        const char *path = path_from(w, lod_id, q.entity, m, wb, world, eye, a ? NULL : cached_entry(c, m->path), NULL);
        const Model *model = path ? ModelCache_Get(c, path) : NULL;
        if (!model) continue;
        if (a && skin_min > 0) {                              // posed on the GPU: its vertices here are not in its pose
            CacheEntry *e = entry_of(c, path);
            float A[4], B[4];
            if (e && e->loaded && e->anim_count >= skin_min && skin_ready(e) && skin_pose(e, a, A, B)) continue;
        }
        Matrix here = MatrixMultiply(model->transform, world), there = MatrixMultiply(model->transform, old->world);
        Render_SetUniform(s, loc_now, MatrixToFloatV(MatrixMultiply(here, now)).v, 64);
        Render_SetUniform(s, loc_before, MatrixToFloatV(MatrixMultiply(there, before)).v, 64);
        for (int i = 0; i < model->meshCount; i++) {
            const Mesh *mesh = &model->meshes[i];
            if (!mesh->vboId || !mesh->vaoId) continue;
            RenderDraw d = { .shader = s, .model = here };
            for (int k = 0; k < RENDER_MESH_ATTRS; k++) d.attrs[k].id = mesh->vboId[k];
            if (mesh->indices) d.indices.id = mesh->vboId[6];
            d.count = d.indices.id ? mesh->triangleCount * 3 : mesh->vertexCount;
            Render_Draw(&d);
        }
    }
    Place *at = places[0].at;                                 // this frame's becomes the last one's
    size_t cap = places[0].cap;
    places[0] = places[1];
    places[1].at = at; places[1].cap = cap; places[1].n = 0;
}

// Every model with shader s (the shadow map's depth pass): no materials, no animation pose
// change (the pose last drawn is used)
// inst: the same for scatter copies (Scene_LoadDepthInstanced; id 0 skips them); eye is the
// camera's, which the copies' cull_distance is measured from.
void Scene_DrawWith(const World *w, ModelCache *c, RenderShader s, RenderShader inst, Vector3 eye) {
    if (!c || !c->gpu) return;
    ComponentId vm_id = World_FindComponent(w, "ViewModel");
    ComponentId ids[] = { World_FindComponent(w, "Model"), World_FindComponent(w, "WorldTransform") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE) return;
    ComponentId anim_id = World_FindComponent(w, "Animator");
    Frustum view = Frustum_Current();              // the light's view in a shadow pass
    ComponentId lod_id = World_FindComponent(w, "ModelLod");
    const RenderShader *skin_sh = NULL;               // the posing depth shader that goes with s, if baked poses can be used
    if (skin_min > 0 && anim_id != COMPONENT_NONE) {
        if (inst.id && inst.id == depth_inst_sun.id && depth_skin_sun.id) skin_sh = &depth_skin_sun;
        else if (inst.id && inst.id == depth_inst_local.id && depth_skin_local.id) skin_sh = &depth_skin_local;
    }
    SkinQueued *sq = NULL;
    int sq_n = 0, sq_cap = 0;
    Batched *casters = NULL;                          // what stands still, drawn many at a time
    int cast_n = 0, cast_cap = 0;
    for (Query q = World_Query((World *)w, ids, 2); Query_Next(&q);) {
        const CModel *m = q.data[0];
        if (m->hidden) continue;                                     // no shadow for what is not drawn
        const CViewModel *vm = NULL;
        if (in_view_model(w, q.entity, vm_id, NULL, &vm) && vm && !vm->shadows) continue;
        Matrix world = ((const CWorldTransform *)q.data[1])->matrix;
        bool animated = anim_id != COMPONENT_NONE && World_GetRaw(w, q.entity, anim_id);
        BoundingBox wb = world_box(ModelCache_Bounds(c, m->path), world, animated);
        if (culling && !box_empty(wb) && !Frustum_SeesBox(&view, wb)) continue;
        const char *path = vm ? m->path : path_from(w, lod_id, q.entity, m, wb, world, eye, animated ? NULL : cached_entry(c, m->path), NULL);
        const Model *model = path ? ModelCache_Get(c, path) : NULL;
        if (!model) continue;
        if (skin_sh && animated) {
            CacheEntry *e = entry_of(c, path);
            const CAnimator *a = World_GetRaw(w, q.entity, anim_id);
            SkinCopy sc = { .world = world };
            if (e && e->loaded && e->anim_count >= skin_min && skin_ready(e) && skin_pose(e, a, sc.a, sc.b)) {
                if (e->posed) rest_pose(e);
                for (int i = 0; i < model->meshCount; i++) {
                    if (model->meshes[i].boneWeights && model->meshes[i].vboId && model->meshes[i].vboId[7]) {
                        if (sq_n == sq_cap) {
                            int cap = sq_cap ? sq_cap * 2 : 256;
                            SkinQueued *grown = realloc(sq, sizeof *sq * (size_t)cap);
                            if (!grown) continue;
                            sq = grown; sq_cap = cap;
                        }
                        sq[sq_n++] = (SkinQueued){ .entry = e, .model = model, .mesh = i, .copy = sc };
                    } else if (inst.id) draw_mesh_depth_instanced(model, i, &world, 1, inst, Render_ShaderLocation(inst, "instModel"));
                }
                continue;
            }
        }
        if (!inst.id || animated) { ModelDraw(model, world, WHITE, s); continue; }
        CacheEntry *e = entry_of(c, path);
        for (int i = 0; i < model->meshCount; i++) {
            if (cast_n == cast_cap) {
                int cap = cast_cap ? cast_cap * 2 : 256;
                Batched *grown = realloc(casters, sizeof *casters * (size_t)cap);
                if (!grown) break;
                casters = grown; cast_cap = cap;
            }
            Shade look;
            shade_of(c, e && e->loaded ? e : NULL, model, m, i, &look);
            Shade kept;                               // only what the shadow depends on, so that more are drawn at once
            memset(&kept, 0, sizeof kept);
            if (!shadow_is_plain(&look)) {
                memcpy(kept.wind, look.wind, sizeof kept.wind);
                kept.params[2] = look.params[2]; kept.tiling[0] = look.tiling[0]; kept.tiling[1] = look.tiling[1]; kept.tiling[2] = look.tiling[2];
                kept.color[3] = look.color[3]; kept.map[MAP_ALBEDO] = look.map[MAP_ALBEDO];
            }
            casters[cast_n++] = (Batched){ model, i, world, kept, false };
        }
    }
    if (cast_n) qsort(casters, (size_t)cast_n, sizeof *casters, by_batch);
    for (int i = 0; i < cast_n;) {
        Matrix mats[INSTANCES];
        int j = i;
        for (; j < cast_n && j - i < INSTANCES && by_batch(&casters[i], &casters[j]) == 0; j++) mats[j - i] = MatrixMultiply(casters[i].model->transform, casters[j].world);
        draw_mesh_shadow(casters[i].model, casters[i].mesh, mats, j - i, inst, &casters[i].shade);
        i = j;
    }
    free(casters);
    if (sq_n) {
        int loc_m = Render_ShaderLocation(*skin_sh, "instModel"), loc_a = Render_ShaderLocation(*skin_sh, "instAnimA"),
            loc_b = Render_ShaderLocation(*skin_sh, "instAnimB"), loc_t = Render_ShaderLocation(*skin_sh, "dataBones") - RENDER_IMAGE_LOC;
        qsort(sq, (size_t)sq_n, sizeof *sq, by_skin_mesh);
        for (int i = 0; i < sq_n;) {
            int j = i + 1;
            while (j < sq_n && j - i < SKIN_INSTANCES && sq[j].entry == sq[i].entry && sq[j].mesh == sq[i].mesh) j++;
            const Mesh *mesh = &sq[i].model->meshes[sq[i].mesh];
            RenderDraw d = { .shader = *skin_sh, .model = MatrixIdentity(), .instances = j - i };
            for (int at = 0; at < RENDER_MESH_ATTRS; at++) d.attrs[at].id = mesh->vboId[at];
            d.attrs[RENDER_ATTR_BONES].id = mesh->vboId[7];
            d.attrs[RENDER_ATTR_WEIGHTS].id = mesh->vboId[8];
            if (mesh->indices) d.indices.id = mesh->vboId[6];
            d.count = d.indices.id ? mesh->triangleCount * 3 : mesh->vertexCount;
            if (loc_t >= 0 && loc_t < RENDER_MAX_IMAGES) d.images[loc_t] = sq[i].entry->bone_tex;
            float mats[SKIN_INSTANCES * 16], fa[SKIN_INSTANCES * 4], fb[SKIN_INSTANCES * 4];
            for (int k = i; k < j; k++) {
                memcpy(mats + (k - i) * 16, MatrixToFloatV(MatrixMultiply(sq[k].model->transform, sq[k].copy.world)).v, 64);
                memcpy(fa + (k - i) * 4, sq[k].copy.a, 16);
                memcpy(fb + (k - i) * 4, sq[k].copy.b, 16);
            }
            Render_SetUniform(*skin_sh, loc_m, mats, (j - i) * 64);
            Render_SetUniform(*skin_sh, loc_a, fa, (j - i) * 16);
            Render_SetUniform(*skin_sh, loc_b, fb, (j - i) * 16);
            Render_Draw(&d);
            i = j;
        }
    }
    free(sq);
    if (inst.id) draw_scatter(w, c, &view, eye, &inst);
}

// ---------- Bounds and picking ----------

static Matrix world_of(const World *world, Entity entity, ComponentId wt_id) {
    const CWorldTransform *wt = World_GetRaw(world, entity, wt_id);
    return wt ? wt->matrix : Scene_WorldMatrix(world, entity);
}

static BoundingBox bounds_with(const World *w, ModelCache *c, Entity entity, Matrix world, ComponentId model_id) {
    const CModel *m = World_GetRaw(w, entity, model_id);
    if (!m) {
        SpriteQuad quad;
        if (c && Sprite_EntityQuad(w, entity, c->root, c->gpu, &quad)) {
            BoundingBox b = { quad.pos[0], quad.pos[0] };
            for (int i = 1; i < 4; i++) { b.min = Vector3Min(b.min, quad.pos[i]); b.max = Vector3Max(b.max, quad.pos[i]); }
            b.min.z -= 0.005f; b.max.z += 0.005f;
            return b;
        }
        Vector3 p = { world.m12, world.m13, world.m14 }, h = { 0.25f, 0.25f, 0.25f };
        return (BoundingBox){ Vector3Subtract(p, h), Vector3Add(p, h) };
    }
    return box_transform(ModelCache_Bounds(c, m->path), world);
}

BoundingBox Scene_EntityBounds(const World *w, ModelCache *c, Entity entity) {
    Matrix world = world_of(w, entity, World_FindComponent(w, "WorldTransform"));
    return bounds_with(w, c, entity, world, World_FindComponent(w, "Model"));
}

// Slab test. Returns where the ray enters the box, or where it leaves if it starts
// inside; -1 if it misses. *enter gets the entry distance clamped to 0.
static float ray_box(Ray r, BoundingBox b, float *enter) {
    float tmin = -FLT_MAX, tmax = FLT_MAX;
    const float o[3] = { r.position.x, r.position.y, r.position.z };
    const float d[3] = { r.direction.x, r.direction.y, r.direction.z };
    const float lo[3] = { b.min.x, b.min.y, b.min.z }, hi[3] = { b.max.x, b.max.y, b.max.z };
    for (int i = 0; i < 3; i++) {
        if (fabsf(d[i]) < 1e-12f) {
            if (o[i] < lo[i] || o[i] > hi[i]) return -1;
            continue;
        }
        float t1 = (lo[i] - o[i]) / d[i], t2 = (hi[i] - o[i]) / d[i];
        if (t1 > t2) { float t = t1; t1 = t2; t2 = t; }
        if (t1 > tmin) tmin = t1;
        if (t2 < tmax) tmax = t2;
        if (tmin > tmax) return -1;
    }
    if (tmax < 0) return -1;
    *enter = tmin > 0 ? tmin : 0;
    return tmin >= 0 ? tmin : tmax;
}

static Entity pick_impl(const World *w, ModelCache *c, Ray ray, float *out_dist, bool models_only) {
    Entity best = ENTITY_NULL;
    float best_t = FLT_MAX;
    ComponentId model_id = World_FindComponent(w, "Model");
    ComponentId ids[] = { World_FindComponent(w, "WorldTransform") };
    ComponentId sprite_id = World_FindComponent(w, "Sprite"), camera2d_id = World_FindComponent(w, "Camera2D");
    Entity sprite = ENTITY_NULL;                       // the topmost sprite under the ray, as they are drawn
    SpriteSortKey sprite_key = { 0 };
    float sprite_t = FLT_MAX;
    if (ids[0] != COMPONENT_NONE && Vector3LengthSqr(ray.direction) > 0) {
        ray.direction = Vector3Normalize(ray.direction);
        for (Query q = World_Query((World *)w, ids, 1); Query_Next(&q);) {
            Matrix world = ((const CWorldTransform *)q.data[0])->matrix;
            const CModel *m0 = World_GetRaw(w, q.entity, model_id);
            if (m0 && m0->hidden) continue;                // not drawn (fog of war): not there to click
            if (models_only && !m0 && (sprite_id == COMPONENT_NONE || !World_GetRaw(w, q.entity, sprite_id))) continue;   // a camera or an empty is no model
            BoundingBox box = bounds_with(w, c, q.entity, world, model_id);
            float enter, t = ray_box(ray, box, &enter);
            if (t < 0) continue;
            const CModel *m = m0;
            const CSprite *s = m || sprite_id == COMPONENT_NONE ? NULL : World_GetRaw(w, q.entity, sprite_id);
            if (s && s->texture[0]) {
                SpriteSortKey key = Sprite_SortKey(s, world, q.entity);
                if (!sprite || Sprite_Compare(&sprite_key, &key) < 0) { sprite = q.entity; sprite_key = key; sprite_t = t; }
                continue;
            }
            if (enter >= best_t) continue;
            const Model *model = m ? ModelCache_Get(c, m->path) : NULL;
            if (model) {                                  // refine against the triangles
                Matrix mt = MatrixMultiply(model->transform, world);
                float mesh_t = FLT_MAX;
                bool have_triangles = false;
                for (int i = 0; i < model->meshCount; i++) {
                    if (!model->meshes[i].vertices) continue;
                    have_triangles = true;
                    RayCollision hit = GetRayCollisionMesh(ray, model->meshes[i], mt);
                    if (hit.hit && hit.distance >= 0 && hit.distance < mesh_t) mesh_t = hit.distance;
                }
                if (have_triangles) {
                    if (mesh_t == FLT_MAX) continue;      // through the box, past the model
                    t = mesh_t;
                }
            }
            if (t < best_t) { best_t = t; best = q.entity; }
        }
    }
    // a sprite in front of what was hit wins; so does one over a 2D camera, which sits among them
    if (sprite && (!best || sprite_t <= best_t || (camera2d_id != COMPONENT_NONE && World_Has(w, best, camera2d_id)))) {
        best = sprite; best_t = sprite_t;
    }
    if (out_dist) *out_dist = best ? best_t : 0;
    return best;
}

Entity Scene_Pick(const World *w, ModelCache *c, Ray ray, float *out_dist) { return pick_impl(w, c, ray, out_dist, false); }
Entity Scene_PickModel(const World *w, ModelCache *c, Ray ray, float *out_dist) { return pick_impl(w, c, ray, out_dist, true); }
