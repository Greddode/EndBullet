// Editable meshes as triangles: triangulation, normals, UVs, models, ray hits, and the
// meshes being edited that the model cache bakes instead of their files. editmesh.h
#include "mesh/editmesh_internal.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- Triangulation ----------

// A basis in the face's plane
static void plane_basis(Vector3 n, Vector3 *u, Vector3 *v) {
    Vector3 a = fabsf(n.x) < 0.9f ? (Vector3){ 1, 0, 0 } : (Vector3){ 0, 1, 0 };
    *u = Vector3Normalize(Vector3CrossProduct(a, n));
    *v = Vector3CrossProduct(n, *u);
}

static float cross2(Vector2 a, Vector2 b, Vector2 c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

static bool in_triangle(Vector2 p, Vector2 a, Vector2 b, Vector2 c) {
    float d1 = cross2(a, b, p), d2 = cross2(b, c, p), d3 = cross2(c, a, p);
    return d1 >= -1e-9f && d2 >= -1e-9f && d3 >= -1e-9f;
}

int EditMesh_TriangulateFace(const EditMesh *mesh, int f, int *tris, int max) {
    const EMFace *fc = &mesh->faces[f];
    int n = fc->count, out = 0;
    if (n < 3) return 0;
    if (n == 3) {
        if (max >= 1) { tris[0] = 0; tris[1] = 1; tris[2] = 2; }
        return 1;
    }
    Vector3 nrm = EditMesh_FaceNormal(mesh, f);
    int stack_idx[64];
    Vector2 stack_pts[64];
    int *idx = n <= 64 ? stack_idx : malloc((size_t)n * sizeof *idx);
    Vector2 *pts = n <= 64 ? stack_pts : malloc((size_t)n * sizeof *pts);
    bool fan = Vector3LengthSqr(nrm) < 0.5f || !idx || !pts;
    if (!fan) {
        Vector3 u, v;
        plane_basis(nrm, &u, &v);
        for (int i = 0; i < n; i++) {
            Vector3 p = mesh->verts[mesh->corners[fc->start + i].vertex];
            pts[i] = (Vector2){ Vector3DotProduct(p, u), Vector3DotProduct(p, v) };
            idx[i] = i;
        }
        int left = n, guard = 0;
        while (left > 3 && guard++ < n * n) {
            bool cut = false;
            for (int i = 0; i < left; i++) {
                int a = idx[(i + left - 1) % left], b = idx[i], c = idx[(i + 1) % left];
                if (cross2(pts[a], pts[b], pts[c]) <= 1e-12f) continue;        // reflex or flat
                bool clear = true;
                for (int k = 0; k < left && clear; k++) {
                    int p = idx[k];
                    if (p == a || p == b || p == c) continue;
                    if (in_triangle(pts[p], pts[a], pts[b], pts[c])) clear = false;
                }
                if (!clear) continue;
                if (out < max) { tris[out * 3] = a; tris[out * 3 + 1] = b; tris[out * 3 + 2] = c; }
                out++;
                memmove(&idx[i], &idx[i + 1], (size_t)(left - i - 1) * sizeof *idx);
                left--;
                cut = true;
                break;
            }
            if (!cut) break;                                              // not simple: fan the rest
        }
        if (left == 3) {
            if (out < max) { tris[out * 3] = idx[0]; tris[out * 3 + 1] = idx[1]; tris[out * 3 + 2] = idx[2]; }
            out++;
        } else if (left > 3) {
            for (int i = 1; i + 1 < left; i++) {
                if (out < max) { tris[out * 3] = idx[0]; tris[out * 3 + 1] = idx[i]; tris[out * 3 + 2] = idx[i + 1]; }
                out++;
            }
        }
    } else {
        for (int i = 1; i + 1 < n; i++) {
            if (out < max) { tris[out * 3] = 0; tris[out * 3 + 1] = i; tris[out * 3 + 2] = i + 1; }
            out++;
        }
    }
    if (idx != stack_idx) free(idx);
    if (pts != stack_pts) free(pts);
    return out;
}

// ---------- UVs ----------

void EditMesh__FaceUVs(const EditMesh *mesh, int f, Vector2 *out) {
    const EMFace *fc = &mesh->faces[f];
    if (fc->own_uvs) {
        for (int i = 0; i < fc->count; i++) out[i] = mesh->corners[fc->start + i].uv;
        return;
    }
    Vector3 n = EditMesh_FaceNormal(mesh, f);
    float ax = fabsf(n.x), ay = fabsf(n.y), az = fabsf(n.z);
    float rot = fc->uv[4] * DEG2RAD, cs = cosf(rot), sn = sinf(rot);
    for (int i = 0; i < fc->count; i++) {
        Vector3 p = mesh->verts[mesh->corners[fc->start + i].vertex];
        Vector2 uv;
        if (ax >= ay && ax >= az) uv = (Vector2){ n.x > 0 ? -p.z : p.z, -p.y };
        else if (ay >= az)        uv = (Vector2){ p.x, n.y > 0 ? p.z : -p.z };
        else                      uv = (Vector2){ n.z > 0 ? p.x : -p.x, -p.y };
        uv.x *= fc->uv[0];
        uv.y *= fc->uv[1];
        out[i] = (Vector2){ uv.x * cs - uv.y * sn + fc->uv[2], uv.x * sn + uv.y * cs + fc->uv[3] };
    }
}

// ---------- Baking ----------

int EditMesh_MaterialCount(const EditMesh *mesh) {
    int n = 1;
    for (int f = 0; mesh && f < mesh->face_count; f++) if (mesh->faces[f].material + 1 > n) n = mesh->faces[f].material + 1;
    return n;
}

void EditMesh_FreeBaked(EMBaked *b) {
    if (!b) return;
    for (int i = 0; i < b->part_count; i++) {
        free(b->parts[i].positions); free(b->parts[i].normals); free(b->parts[i].uvs); free(b->parts[i].colors);
    }
    free(b->parts);
    memset(b, 0, sizeof *b);
}

bool EditMesh_Bake(const EditMesh *mesh, EMBaked *out) {
    memset(out, 0, sizeof *out);
    if (!mesh) return false;
    int slots = EditMesh_MaterialCount(mesh);
    int *tri_n = calloc((size_t)slots, sizeof *tri_n);
    Vector3 *fnorm = malloc(((size_t)mesh->face_count + 1) * sizeof *fnorm);
    // vertex -> faces (CSR), for smoothing groups
    int *vstart = calloc((size_t)mesh->vert_count + 1, sizeof *vstart);
    int *vfaces = malloc(((size_t)mesh->corner_count + 1) * sizeof *vfaces);
    bool ok = tri_n && fnorm && vstart && vfaces;
    int max_count = 3;
    for (int f = 0; ok && f < mesh->face_count; f++) {
        fnorm[f] = EditMesh_FaceNormal(mesh, f);
        if (mesh->faces[f].count > max_count) max_count = mesh->faces[f].count;
        tri_n[mesh->faces[f].material] += mesh->faces[f].count - 2;
        for (int i = 0; i < mesh->faces[f].count; i++) vstart[mesh->corners[mesh->faces[f].start + i].vertex + 1]++;
    }
    for (int v = 0; ok && v < mesh->vert_count; v++) vstart[v + 1] += vstart[v];
    int *fill = ok ? calloc((size_t)mesh->vert_count + 1, sizeof *fill) : NULL;
    if (!fill) ok = false;
    for (int f = 0; ok && f < mesh->face_count; f++)
        for (int i = 0; i < mesh->faces[f].count; i++) {
            int v = mesh->corners[mesh->faces[f].start + i].vertex;
            vfaces[vstart[v] + fill[v]++] = f;
        }
    free(fill);
    int *tris = ok ? malloc((size_t)(max_count) * 3 * sizeof *tris) : NULL;
    Vector2 *uvs = ok ? malloc((size_t)max_count * sizeof *uvs) : NULL;
    Vector3 *cn = ok ? malloc((size_t)max_count * sizeof *cn) : NULL;
    if (!tris || !uvs || !cn) ok = false;
    if (ok && !(out->parts = calloc((size_t)slots, sizeof *out->parts))) ok = false;
    for (int s = 0; ok && s < slots; s++) {
        if (!tri_n[s]) continue;
        EMBakedPart *p = &out->parts[out->part_count++];
        p->material = s;
        size_t verts = (size_t)tri_n[s] * 3;
        p->positions = malloc(verts * 3 * sizeof(float));
        p->normals = malloc(verts * 3 * sizeof(float));
        p->uvs = malloc(verts * 2 * sizeof(float));
        p->colors = malloc(verts * 4);
        if (!p->positions || !p->normals || !p->uvs || !p->colors) ok = false;
    }
    for (int f = 0; ok && f < mesh->face_count; f++) {
        const EMFace *fc = &mesh->faces[f];
        EMBakedPart *p = NULL;
        for (int k = 0; k < out->part_count; k++) if (out->parts[k].material == fc->material) p = &out->parts[k];
        if (!p) continue;
        EditMesh__FaceUVs(mesh, f, uvs);
        for (int i = 0; i < fc->count; i++) {
            cn[i] = fnorm[f];
            if (!fc->smooth) continue;
            int v = mesh->corners[fc->start + i].vertex;
            Vector3 sum = { 0 };
            for (int k = vstart[v]; k < vstart[v + 1]; k++)
                if (mesh->faces[vfaces[k]].smooth == fc->smooth) sum = Vector3Add(sum, fnorm[vfaces[k]]);
            if (Vector3LengthSqr(sum) > 1e-12f) cn[i] = Vector3Normalize(sum);
        }
        int t = EditMesh_TriangulateFace(mesh, f, tris, max_count);
        for (int k = 0; k < t * 3; k++) {
            int c = tris[k];
            Vector3 pos = mesh->verts[mesh->corners[fc->start + c].vertex];
            int at = p->vertex_count++;
            p->positions[at * 3] = pos.x; p->positions[at * 3 + 1] = pos.y; p->positions[at * 3 + 2] = pos.z;
            p->normals[at * 3] = cn[c].x; p->normals[at * 3 + 1] = cn[c].y; p->normals[at * 3 + 2] = cn[c].z;
            p->uvs[at * 2] = uvs[c].x; p->uvs[at * 2 + 1] = uvs[c].y;
            Color vc = EditMesh_VertexColor(mesh, mesh->corners[fc->start + c].vertex), out_c = fc->color;
            if (vc.r != 255 || vc.g != 255 || vc.b != 255 || vc.a != 255)
                out_c = (Color){ (unsigned char)(out_c.r * vc.r / 255), (unsigned char)(out_c.g * vc.g / 255),
                                 (unsigned char)(out_c.b * vc.b / 255), (unsigned char)(out_c.a * vc.a / 255) };
            memcpy(&p->colors[at * 4], &out_c, 4);
        }
        out->triangles += t;
    }
    free(tri_n); free(fnorm); free(vstart); free(vfaces); free(tris); free(uvs); free(cn);
    if (!ok) EditMesh_FreeBaked(out);
    return ok;
}

Model EditMesh_ToModel(const EditMesh *m) {
    Model model = { 0 };
    EMBaked b;
    if (!m || !EditMesh_Bake(m, &b)) return model;
    if (b.part_count == 0) { EditMesh_FreeBaked(&b); return model; }
    int slots = EditMesh_MaterialCount(m);
    model.transform = MatrixIdentity();
    model.meshCount = b.part_count;
    model.meshes = MemAlloc((unsigned)(sizeof(Mesh) * (size_t)b.part_count));
    model.meshMaterial = MemAlloc((unsigned)(sizeof(int) * (size_t)b.part_count));
    model.materialCount = slots;
    model.materials = MemAlloc((unsigned)(sizeof(Material) * (size_t)slots));
    if (!model.meshes || !model.meshMaterial || !model.materials) {
        MemFree(model.meshes); MemFree(model.meshMaterial); MemFree(model.materials);
        EditMesh_FreeBaked(&b);
        return (Model){ 0 };
    }
    for (int s = 0; s < slots; s++) model.materials[s] = LoadMaterialDefault();
    for (int i = 0; i < b.part_count; i++) {
        EMBakedPart *p = &b.parts[i];
        Mesh *mesh = &model.meshes[i];
        memset(mesh, 0, sizeof *mesh);
        mesh->vertexCount = p->vertex_count;
        mesh->triangleCount = p->vertex_count / 3;
        mesh->vertices = MemAlloc((unsigned)((size_t)p->vertex_count * 3 * sizeof(float)));
        mesh->normals = MemAlloc((unsigned)((size_t)p->vertex_count * 3 * sizeof(float)));
        mesh->texcoords = MemAlloc((unsigned)((size_t)p->vertex_count * 2 * sizeof(float)));
        if (mesh->vertices) memcpy(mesh->vertices, p->positions, (size_t)p->vertex_count * 3 * sizeof(float));
        if (mesh->normals) memcpy(mesh->normals, p->normals, (size_t)p->vertex_count * 3 * sizeof(float));
        if (mesh->texcoords) memcpy(mesh->texcoords, p->uvs, (size_t)p->vertex_count * 2 * sizeof(float));
        bool tinted = false;                                  // vertex colours only when a face has one
        for (int k = 0; k < p->vertex_count * 4 && !tinted; k++) tinted = p->colors[k] != 255;
        if (tinted && (mesh->colors = MemAlloc((unsigned)((size_t)p->vertex_count * 4))))
            memcpy(mesh->colors, p->colors, (size_t)p->vertex_count * 4);
        UploadMesh(mesh, false);
        model.meshMaterial[i] = p->material;
    }
    EditMesh_FreeBaked(&b);
    return model;
}

// ---------- Rays ----------

static bool ray_tri(Ray r, Vector3 a, Vector3 b, Vector3 c, float *t) {
    Vector3 e1 = Vector3Subtract(b, a), e2 = Vector3Subtract(c, a);
    Vector3 p = Vector3CrossProduct(r.direction, e2);
    float det = Vector3DotProduct(e1, p);
    if (fabsf(det) < 1e-12f) return false;
    float inv = 1.0f / det;
    Vector3 s = Vector3Subtract(r.position, a);
    float u = Vector3DotProduct(s, p) * inv;
    if (u < 0 || u > 1) return false;
    Vector3 q = Vector3CrossProduct(s, e1);
    float v = Vector3DotProduct(r.direction, q) * inv;
    if (v < 0 || u + v > 1) return false;
    *t = Vector3DotProduct(e2, q) * inv;
    return *t > 0;
}

int EditMesh_RayFace(const EditMesh *mesh, Ray ray, float *dist) {
    int best = -1;
    float best_t = INFINITY;
    int stack[192];
    for (int f = 0; mesh && f < mesh->face_count; f++) {
        int n = mesh->faces[f].count;
        int *tris = n <= 64 ? stack : malloc((size_t)n * 3 * sizeof *tris);
        if (!tris) continue;
        int t = EditMesh_TriangulateFace(mesh, f, tris, n);
        for (int k = 0; k < t; k++) {
            Vector3 a = mesh->verts[EditMesh_FaceVertex(mesh, f, tris[k * 3])];
            Vector3 b = mesh->verts[EditMesh_FaceVertex(mesh, f, tris[k * 3 + 1])];
            Vector3 c = mesh->verts[EditMesh_FaceVertex(mesh, f, tris[k * 3 + 2])];
            float d;
            if (ray_tri(ray, a, b, c, &d) && d < best_t) { best_t = d; best = f; }
        }
        if (tris != stack) free(tris);
    }
    if (dist) *dist = best >= 0 ? best_t : 0;
    return best;
}

// ---------- Live meshes and the model loader ----------

#define MAX_LIVE 64
typedef struct { char path[1024]; EditMesh *mesh; } Live;
static Live live[MAX_LIVE];

static void normal_path(const char *in, char *out, size_t size) {
    size_t k = 0;
    for (; *in && k + 1 < size; in++) {
        char c = *in == '\\' ? '/' : *in;
        if (c == '/' && k > 0 && out[k - 1] == '/') continue;
        out[k++] = c;
    }
    out[k] = '\0';
}

static Live *find_live(const char *full) {
    char p[1024];
    normal_path(full, p, sizeof p);
    for (int i = 0; i < MAX_LIVE; i++) if (live[i].mesh && strcmp(live[i].path, p) == 0) return &live[i];
    return NULL;
}

void EditMesh_SetLive(const char *full_path, const EditMesh *mesh) {
    if (!full_path) return;
    Live *l = find_live(full_path);
    if (!mesh) {
        if (l) { EditMesh_Free(l->mesh); l->mesh = NULL; l->path[0] = '\0'; }
        return;
    }
    if (l) { EditMesh_Assign(l->mesh, mesh); return; }
    for (int i = 0; i < MAX_LIVE; i++)
        if (!live[i].mesh) {
            if (!(live[i].mesh = EditMesh_Copy(mesh))) return;
            normal_path(full_path, live[i].path, sizeof live[i].path);
            return;
        }
    Log_Warning("EditMesh: more than %d meshes open for editing: %s is drawn from its file", MAX_LIVE, full_path);
}

void EditMesh_ClearAllLive(void) {
    for (int i = 0; i < MAX_LIVE; i++) { EditMesh_Free(live[i].mesh); live[i].mesh = NULL; live[i].path[0] = '\0'; }
}

const EditMesh *EditMesh_Live(const char *full_path) {
    Live *l = full_path ? find_live(full_path) : NULL;
    return l ? l->mesh : NULL;
}

bool EditMesh_LoadModel(const char *full_path, Model *out) {
    const EditMesh *mesh = EditMesh_Live(full_path);
    EditMesh *loaded = NULL;
    if (!mesh) mesh = loaded = EditMesh_Load(full_path);
    if (!mesh) return false;
    *out = EditMesh_ToModel(mesh);
    EditMesh_Free(loaded);
    return out->meshCount > 0;
}

bool EditMesh_FileBounds(const char *full_path, BoundingBox *out) {
    const EditMesh *mesh = EditMesh_Live(full_path);
    EditMesh *loaded = NULL;
    if (!mesh) mesh = loaded = EditMesh_Load(full_path);
    if (!mesh || mesh->face_count == 0) { EditMesh_Free(loaded); return false; }
    *out = EditMesh_Bounds(mesh);
    EditMesh_Free(loaded);
    return true;
}
