#include "fbx_model.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "path_util.h"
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
            if (Vfs_Exists(p)) img = LoadImage(p);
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
    unsigned char *data = Vfs_ReadFile(path, &size);
    if (!data) { Log_Error("FBX: cannot read %s", path); return model; }
    ufbx_scene *s = load_scene(data, size, path);
    Vfs_Free(data);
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
                UploadMesh(&out, false);
                const ufbx_material *mat = pi < mesh->materials.count ? mesh->materials.data[pi] : NULL;
                model.meshMaterial[model.meshCount] = mat ? (int)mat->typed_id + 1 : 0;
                model.meshes[model.meshCount++] = out;
            }
        }
        MemFree(tri);
    }
    ufbx_free_scene(s);
    model.transform = MatrixIdentity();
    return model;
}
