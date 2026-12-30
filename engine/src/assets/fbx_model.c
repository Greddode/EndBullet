#include "assets/fbx_model.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "core/path_util.h"
#include "ufbx.h"
#include <raymath.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static ufbx_scene *load_scene(const unsigned char *data, size_t size, const char *name) {
    ufbx_load_opts opt;
    memset(&opt, 0, sizeof opt);
    opt.target_axes = ufbx_axes_right_handed_y_up;
    opt.target_unit_meters = 1.0f;
    opt.generate_missing_normals = true;
    ufbx_error err;
    ufbx_scene *s = ufbx_load_memory(data, size, &opt, &err);
    if (!s && name) {
        char msg[256];
        ufbx_format_error(msg, sizeof msg, &err);
        Log_Error("FBX: %s: %s", name, msg);
    }
    return s;
}

static Vector3 v3(ufbx_vec3 v) { return (Vector3){ (float)v.x, (float)v.y, (float)v.z }; }

bool FbxModel_Bounds(const unsigned char *data, size_t size, BoundingBox *out) {
    ufbx_scene *s = load_scene(data, size, NULL);
    if (!s) return false;
    BoundingBox b = { { FLT_MAX, FLT_MAX, FLT_MAX }, { -FLT_MAX, -FLT_MAX, -FLT_MAX } };
    for (size_t m = 0; m < s->meshes.count; m++) {
        const ufbx_mesh *mesh = s->meshes.data[m];
        for (size_t k = 0; k < mesh->instances.count; k++) {
            const ufbx_matrix *to_world = &mesh->instances.data[k]->geometry_to_world;
            for (size_t i = 0; i < mesh->vertices.count; i++) {
                Vector3 p = v3(ufbx_transform_position(to_world, mesh->vertices.data[i]));
                b.min = (Vector3){ fminf(b.min.x, p.x), fminf(b.min.y, p.y), fminf(b.min.z, p.z) };
                b.max = (Vector3){ fmaxf(b.max.x, p.x), fmaxf(b.max.y, p.y), fmaxf(b.max.z, p.z) };
            }
        }
    }
    ufbx_free_scene(s);
    if (b.min.x > b.max.x) return false;
    *out = b;
    return true;
}

// ---------- Bones ----------
// The bones are the nodes the skin clusters name, in the order they are first met. A bone's
// bind pose is where it was when the mesh was bound, worked out so that the mesh, baked in
// place by geometry_to_world, comes out right: bind = geometry_to_world * inverse(geometry_to_bone).

#define MAX_BONES 256          // raylib keeps bone indices in bytes

typedef struct {
    const ufbx_node *node[MAX_BONES];
    ufbx_matrix      bind[MAX_BONES];
    int              parent[MAX_BONES];
    int              count;
} FbxBones;

static int bone_index(const FbxBones *b, const ufbx_node *n) {
    for (int i = 0; i < b->count; i++) if (b->node[i] == n) return i;
    return -1;
}

static void collect_bones(const ufbx_scene *s, FbxBones *b) {
    b->count = 0;
    for (size_t m = 0; m < s->meshes.count; m++) {
        const ufbx_mesh *mesh = s->meshes.data[m];
        if (!mesh->skin_deformers.count || !mesh->instances.count) continue;
        const ufbx_skin_deformer *skin = mesh->skin_deformers.data[0];
        const ufbx_matrix *g = &mesh->instances.data[0]->geometry_to_world;
        for (size_t c = 0; c < skin->clusters.count; c++) {
            const ufbx_skin_cluster *cl = skin->clusters.data[c];
            if (!cl->bone_node || bone_index(b, cl->bone_node) >= 0 || b->count >= MAX_BONES) continue;
            ufbx_matrix bone_to_geometry = ufbx_matrix_invert(&cl->geometry_to_bone);
            b->node[b->count] = cl->bone_node;
            b->bind[b->count] = ufbx_matrix_mul(g, &bone_to_geometry);
            b->count++;
        }
    }
    for (int i = 0; i < b->count; i++) {
        int p = -1;
        for (const ufbx_node *n = b->node[i]->parent; n && p < 0; n = n->parent) p = bone_index(b, n);
        b->parent[i] = p;
    }
}

static Transform to_transform(const ufbx_matrix *m) {
    ufbx_transform t = ufbx_matrix_to_transform(m);
    return (Transform){ { (float)t.translation.x, (float)t.translation.y, (float)t.translation.z },
                        { (float)t.rotation.x, (float)t.rotation.y, (float)t.rotation.z, (float)t.rotation.w },
                        { (float)t.scale.x, (float)t.scale.y, (float)t.scale.z } };
}

static void set_skeleton(Model *model, const FbxBones *b) {
    if (b->count == 0) return;
    model->skeleton.boneCount = (unsigned)b->count;
    model->skeleton.bones = MemAlloc(sizeof(BoneInfo) * (unsigned)b->count);
    model->skeleton.bindPose = MemAlloc(sizeof(Transform) * (unsigned)b->count);
    model->currentPose = MemAlloc(sizeof(Transform) * (unsigned)b->count);
    model->boneMatrices = MemAlloc(sizeof(Matrix) * (unsigned)b->count);
    for (int i = 0; i < b->count; i++) {
        snprintf(model->skeleton.bones[i].name, sizeof model->skeleton.bones[i].name, "%s", b->node[i]->name.data);
        model->skeleton.bones[i].parent = b->parent[i];
        model->skeleton.bindPose[i] = model->currentPose[i] = to_transform(&b->bind[i]);
        model->boneMatrices[i] = MatrixIdentity();
    }
}

// Up to four weights of a mesh vertex, as bone numbers, summing to 1
static void vertex_weights(const ufbx_skin_deformer *skin, const int *cluster_bone, uint32_t v,
                           unsigned char ids[4], float w[4]) {
    memset(ids, 0, 4);
    memset(w, 0, 4 * sizeof(float));
    if (v >= skin->vertices.count) return;
    ufbx_skin_vertex sv = skin->vertices.data[v];
    float sum = 0;
    for (uint32_t j = 0; j < sv.num_weights && j < 4; j++) {      // sorted, biggest first
        ufbx_skin_weight sw = skin->weights.data[sv.weight_begin + j];
        int bone = sw.cluster_index < skin->clusters.count ? cluster_bone[sw.cluster_index] : -1;
        if (bone < 0) continue;
        ids[j] = (unsigned char)bone;
        w[j] = (float)sw.weight;
        sum += w[j];
    }
    if (sum > 0) for (int j = 0; j < 4; j++) w[j] /= sum;
    else w[0] = 1;
}

ModelAnimation *FbxModel_LoadAnimations(const char *path, int *count) {
    *count = 0;
    size_t size = 0;
    unsigned char *data = VirtualFiles_ReadFile(path, &size);
    if (!data) return NULL;
    ufbx_scene *s = load_scene(data, size, path);
    VirtualFiles_Free(data);
    if (!s) return NULL;
    static FbxBones b;                       // big: kept off the stack
    collect_bones(s, &b);
    ModelAnimation *clips = NULL;
    int n = 0;
    if (b.count > 0 && s->anim_stacks.count > 0)
        clips = MemAlloc(sizeof(ModelAnimation) * (unsigned)s->anim_stacks.count);
    for (size_t i = 0; clips && i < s->anim_stacks.count; i++) {
        const ufbx_anim_stack *st = s->anim_stacks.data[i];
        double length = st->time_end - st->time_begin;
        if (!(length >= 0)) continue;
        int frames = (int)ceil(length / FBX_FRAME_TIME) + 1;
        if (frames > 60 * 60 * 10) frames = 60 * 60 * 10;          // ten minutes is plenty
        ModelAnimation *a = &clips[n];
        memset(a, 0, sizeof *a);
        snprintf(a->name, sizeof a->name, "%s", st->name.data);
        a->boneCount = (unsigned)b.count;
        a->keyframeCount = frames;
        a->keyframePoses = MemAlloc(sizeof(ModelAnimPose) * (unsigned)frames);
        for (int f = 0; f < frames; f++) {
            a->keyframePoses[f] = MemAlloc(sizeof(Transform) * (unsigned)b.count);
            double t = st->time_begin + fmin(f * (double)FBX_FRAME_TIME, length);
            ufbx_scene *e = ufbx_evaluate_scene(s, st->anim, t, NULL, NULL);
            for (int k = 0; k < b.count; k++) {
                const ufbx_node *node = e ? e->nodes.data[b.node[k]->typed_id] : b.node[k];
                a->keyframePoses[f][k] = to_transform(&node->node_to_world);
            }
            if (e) ufbx_free_scene(e);
        }
        n++;
    }
    ufbx_free_scene(s);
    if (n == 0) { MemFree(clips); return NULL; }
    *count = n;
    return clips;
}

static Texture2D load_texture(const ufbx_texture *t, const char *dir) {
    Texture2D tex = { 0 };
    if (!t) return tex;
    Image img = { 0 };
    if (t->content.size > 0 && t->content.size < 0x7fffffff) {        // embedded in the FBX
        const char *ext = strrchr(t->filename.data, '.');
        img = LoadImageFromMemory(ext ? ext : ".png", t->content.data, (int)t->content.size);
    } else {
        const char *tries[] = { t->relative_filename.data, t->filename.data, GetFileName(t->filename.data) };
        for (int i = 0; i < 3 && !img.data; i++) {
            if (!tries[i] || !tries[i][0]) continue;
            char p[PATH_UTIL_MAX * 2];
            bool absolute = tries[i][0] == '/' || (tries[i][0] && tries[i][1] == ':');
            snprintf(p, sizeof p, absolute ? "%s%s" : "%s/%s", absolute ? "" : dir, tries[i]);
            for (char *c = p; *c; c++) if (*c == '\\') *c = '/';
            if (VirtualFiles_Exists(p)) img = LoadImage(p);
        }
    }
    if (img.data) {
        tex = LoadTextureFromImage(img);
        UnloadImage(img);
        if (tex.id) { GenTextureMipmaps(&tex); SetTextureFilter(tex, TEXTURE_FILTER_TRILINEAR); }
    }
    return tex;
}

static Color map_color(const ufbx_material_map *m, Color fallback) {
    if (!m->has_value) return fallback;
    ufbx_vec4 v = m->value_vec4;
    return (Color){ (unsigned char)(fminf(fmaxf((float)v.x, 0), 1) * 255), (unsigned char)(fminf(fmaxf((float)v.y, 0), 1) * 255),
                    (unsigned char)(fminf(fmaxf((float)v.z, 0), 1) * 255), 255 };
}

Model FbxModel_Load(const char *path) {
    Model model = { 0 };
    size_t size = 0;
    unsigned char *data = VirtualFiles_ReadFile(path, &size);
    if (!data) { Log_Error("FBX: cannot read %s", path); return model; }
    ufbx_scene *s = load_scene(data, size, path);
    VirtualFiles_Free(data);
    if (!s) return model;
    char dir[PATH_UTIL_MAX];
    Path_Parent(path, dir, sizeof dir);

    // Materials: 0 is the default, then one per FBX material.
    model.materialCount = (int)s->materials.count + 1;
    model.materials = MemAlloc(sizeof(Material) * (unsigned)model.materialCount);
    model.materials[0] = LoadMaterialDefault();
    for (size_t i = 0; i < s->materials.count; i++) {
        const ufbx_material *mat = s->materials.data[i];
        Material *out = &model.materials[i + 1];
        *out = LoadMaterialDefault();
        const ufbx_material_map *base = mat->pbr.base_color.has_value ? &mat->pbr.base_color : &mat->fbx.diffuse_color;
        out->maps[MATERIAL_MAP_DIFFUSE].color = map_color(base, WHITE);
        const ufbx_texture *t = mat->pbr.base_color.texture ? mat->pbr.base_color.texture : mat->fbx.diffuse_color.texture;
        Texture2D tex = load_texture(t, dir);
        if (tex.id) out->maps[MATERIAL_MAP_DIFFUSE].texture = tex;
    }

    static FbxBones bones;                   // big: kept off the stack
    collect_bones(s, &bones);
    set_skeleton(&model, &bones);

    // Meshes: one per (mesh instance, material part), triangulated and placed.
    int count = 0;
    for (size_t m = 0; m < s->meshes.count; m++)
        count += (int)(s->meshes.data[m]->instances.count * s->meshes.data[m]->material_parts.count);
    model.meshes = MemAlloc(sizeof(Mesh) * (unsigned)(count ? count : 1));
    model.meshMaterial = MemAlloc(sizeof(int) * (unsigned)(count ? count : 1));
    for (size_t m = 0; m < s->meshes.count; m++) {
        const ufbx_mesh *mesh = s->meshes.data[m];
        size_t cap = mesh->max_face_triangles * 3;
        uint32_t *tri = MemAlloc(sizeof(uint32_t) * (unsigned)(cap ? cap : 3));
        const ufbx_skin_deformer *skin = bones.count && mesh->skin_deformers.count ? mesh->skin_deformers.data[0] : NULL;
        int *cluster_bone = skin ? MemAlloc(sizeof(int) * (unsigned)(skin->clusters.count + 1)) : NULL;
        for (size_t c = 0; skin && c < skin->clusters.count; c++)
            cluster_bone[c] = bone_index(&bones, skin->clusters.data[c]->bone_node);
        for (size_t k = 0; k < mesh->instances.count; k++) {
            const ufbx_matrix *to_world = &mesh->instances.data[k]->geometry_to_world;
            ufbx_matrix normal_m = ufbx_matrix_for_normals(to_world);
            for (size_t pi = 0; pi < mesh->material_parts.count; pi++) {
                const ufbx_mesh_part *part = &mesh->material_parts.data[pi];
                if (part->num_triangles == 0) continue;
                Mesh out = { 0 };
                out.triangleCount = (int)part->num_triangles;
                out.vertexCount = out.triangleCount * 3;
                out.vertices = MemAlloc(sizeof(float) * 3 * (unsigned)out.vertexCount);
                out.normals = MemAlloc(sizeof(float) * 3 * (unsigned)out.vertexCount);
                out.texcoords = MemAlloc(sizeof(float) * 2 * (unsigned)out.vertexCount);
                if (skin) {
                    out.boneCount = bones.count;
                    out.boneIndices = MemAlloc(4 * (unsigned)out.vertexCount);
                    out.boneWeights = MemAlloc(sizeof(float) * 4 * (unsigned)out.vertexCount);
                }
                int v = 0;
                for (size_t f = 0; f < part->face_indices.count; f++) {
                    ufbx_face face = mesh->faces.data[part->face_indices.data[f]];
                    uint32_t n = ufbx_triangulate_face(tri, cap, mesh, face);
                    for (uint32_t i = 0; i < n * 3 && v < out.vertexCount; i++, v++) {
                        Vector3 p = v3(ufbx_transform_position(to_world, ufbx_get_vertex_vec3(&mesh->vertex_position, tri[i])));
                        Vector3 nn = { 0, 1, 0 };
                        if (mesh->vertex_normal.exists) {
                            ufbx_vec3 d = ufbx_transform_direction(&normal_m, ufbx_get_vertex_vec3(&mesh->vertex_normal, tri[i]));
                            float len = sqrtf((float)(d.x * d.x + d.y * d.y + d.z * d.z));
                            if (len > 0) nn = (Vector3){ (float)d.x / len, (float)d.y / len, (float)d.z / len };
                        }
                        if (skin) vertex_weights(skin, cluster_bone, mesh->vertex_indices.data[tri[i]],
                                                 &out.boneIndices[v * 4], &out.boneWeights[v * 4]);
                        memcpy(&out.vertices[v * 3], &p, sizeof p);
                        memcpy(&out.normals[v * 3], &nn, sizeof nn);
                        if (mesh->vertex_uv.exists) {
                            ufbx_vec2 uv = ufbx_get_vertex_vec2(&mesh->vertex_uv, tri[i]);
                            out.texcoords[v * 2] = (float)uv.x;
                            out.texcoords[v * 2 + 1] = 1.0f - (float)uv.y;    // FBX's V runs up
                        }
                    }
                }
                out.vertexCount = v;
                out.triangleCount = v / 3;
                if (out.boneWeights) {                     // posed on the CPU (fbx_model.h)
                    out.animVertices = MemAlloc(sizeof(float) * 3 * (unsigned)(v ? v : 1));
                    out.animNormals = MemAlloc(sizeof(float) * 3 * (unsigned)(v ? v : 1));
                    memcpy(out.animVertices, out.vertices, sizeof(float) * 3 * (unsigned)v);
                    memcpy(out.animNormals, out.normals, sizeof(float) * 3 * (unsigned)v);
                }
                UploadMesh(&out, out.boneWeights != NULL);
                const ufbx_material *mat = pi < mesh->materials.count ? mesh->materials.data[pi] : NULL;
                model.meshMaterial[model.meshCount] = mat ? (int)mat->typed_id + 1 : 0;
                model.meshes[model.meshCount++] = out;
            }
        }
        MemFree(tri);
        MemFree(cluster_bone);
    }
    ufbx_free_scene(s);
    model.transform = MatrixIdentity();
    return model;
}

int FbxModel_MaterialNames(const char *path, char (*out)[64], int max) {
    size_t size = 0;
    unsigned char *data = VirtualFiles_ReadFile(path, &size);
    if (!data) return 0;
    ufbx_load_opts opt;
    memset(&opt, 0, sizeof opt);
    opt.ignore_geometry = true;
    opt.ignore_animation = true;
    ufbx_scene *s = ufbx_load_memory(data, size, &opt, NULL);
    VirtualFiles_Free(data);
    if (!s) return 0;
    int n = (int)s->materials.count + 1;
    if (max > 0) out[0][0] = '\0';
    for (int i = 1; i < n && i < max; i++) snprintf(out[i], 64, "%s", s->materials.data[i - 1]->name.data);
    ufbx_free_scene(s);
    return n;
}
