// Editable meshes: the data, its checks, and its files (.emesh JSON and OBJ). editmesh.h
#include "mesh/editmesh_internal.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "cJSON.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const float DEFAULT_UV[5] = { 1, 1, 0, 0, 0 };

static bool grow(void **p, int *cap, int need, size_t elem) {
    if (need <= *cap) return true;
    int c = *cap ? *cap : 16;
    while (c < need) c *= 2;
    void *n = realloc(*p, (size_t)c * elem);
    if (!n) return false;
    *p = n;
    *cap = c;
    return true;
}

EditMesh *EditMesh_New(void) { return calloc(1, sizeof(EditMesh)); }

void EditMesh_Clear(EditMesh *mesh) {
    if (!mesh) return;
    mesh->vert_count = mesh->face_count = mesh->corner_count = 0;
    mesh->version++;
}

void EditMesh_Free(EditMesh *mesh) {
    if (!mesh) return;
    free(mesh->verts); free(mesh->colors); free(mesh->faces); free(mesh->corners);
    free(mesh);
}

void EditMesh_Assign(EditMesh *dst, const EditMesh *src) {
    if (!dst || !src || dst == src) return;
    unsigned v = dst->version;
    dst->vert_count = dst->face_count = dst->corner_count = 0;
    if (!grow((void **)&dst->verts, &dst->vert_cap, src->vert_count, sizeof *dst->verts) ||
        !grow((void **)&dst->faces, &dst->face_cap, src->face_count, sizeof *dst->faces) ||
        !grow((void **)&dst->corners, &dst->corner_cap, src->corner_count, sizeof *dst->corners)) return;
    if (src->vert_count) memcpy(dst->verts, src->verts, (size_t)src->vert_count * sizeof *src->verts);
    if (src->face_count) memcpy(dst->faces, src->faces, (size_t)src->face_count * sizeof *src->faces);
    if (src->corner_count) memcpy(dst->corners, src->corners, (size_t)src->corner_count * sizeof *src->corners);
    if (src->colors) {
        if (!grow((void **)&dst->colors, &dst->color_cap, src->vert_count > 0 ? src->vert_count : 1, sizeof *dst->colors)) return;
        if (src->vert_count) memcpy(dst->colors, src->colors, (size_t)src->vert_count * sizeof *src->colors);
    } else {
        free(dst->colors);
        dst->colors = NULL;
        dst->color_cap = 0;
    }
    dst->vert_count = src->vert_count;
    dst->face_count = src->face_count;
    dst->corner_count = src->corner_count;
    dst->version = (v > src->version ? v : src->version) + 1;
}

EditMesh *EditMesh_Copy(const EditMesh *mesh) {
    if (!mesh) return NULL;
    EditMesh *c = EditMesh_New();
    if (!c) return NULL;
    EditMesh_Assign(c, mesh);
    if (c->vert_count != mesh->vert_count || c->face_count != mesh->face_count) { EditMesh_Free(c); return NULL; }
    c->version = mesh->version;
    return c;
}

bool EditMesh_Equal(const EditMesh *a, const EditMesh *b) {
    if (!a || !b) return a == b;
    if (a->vert_count != b->vert_count || a->face_count != b->face_count) return false;
    if (a->vert_count && memcmp(a->verts, b->verts, (size_t)a->vert_count * sizeof *a->verts) != 0) return false;
    for (int v = 0; v < a->vert_count; v++) {
        Color x = EditMesh_VertexColor(a, v), y = EditMesh_VertexColor(b, v);
        if (memcmp(&x, &y, sizeof x) != 0) return false;
    }
    for (int f = 0; f < a->face_count; f++) {
        const EMFace *x = &a->faces[f], *y = &b->faces[f];
        if (x->count != y->count || x->material != y->material || x->smooth != y->smooth || x->own_uvs != y->own_uvs ||
            memcmp(x->uv, y->uv, sizeof x->uv) != 0 || memcmp(&x->color, &y->color, sizeof x->color) != 0) return false;
        for (int i = 0; i < x->count; i++) {
            const EMCorner *p = &a->corners[x->start + i], *q = &b->corners[y->start + i];
            if (p->vertex != q->vertex || (x->own_uvs && (p->uv.x != q->uv.x || p->uv.y != q->uv.y))) return false;
        }
    }
    return true;
}

size_t EditMesh_Bytes(const EditMesh *mesh) {
    if (!mesh) return 0;
    return sizeof *mesh + (size_t)mesh->vert_cap * sizeof *mesh->verts + (size_t)mesh->color_cap * sizeof *mesh->colors + (size_t)mesh->face_cap * sizeof *mesh->faces +
           (size_t)mesh->corner_cap * sizeof *mesh->corners;
}

int EditMesh_AddVertex(EditMesh *mesh, Vector3 p) {
    if (!mesh || !grow((void **)&mesh->verts, &mesh->vert_cap, mesh->vert_count + 1, sizeof *mesh->verts)) return -1;
    if (mesh->colors && !grow((void **)&mesh->colors, &mesh->color_cap, mesh->vert_count + 1, sizeof *mesh->colors)) return -1;
    mesh->verts[mesh->vert_count] = p;
    if (mesh->colors) mesh->colors[mesh->vert_count] = WHITE;
    mesh->version++;
    return mesh->vert_count++;
}

// ---------- Vertex colours ----------

Color EditMesh_VertexColor(const EditMesh *mesh, int v) {
    return mesh && mesh->colors && v >= 0 && v < mesh->vert_count ? mesh->colors[v] : WHITE;
}

bool EditMesh_HasVertexColors(const EditMesh *mesh) {
    for (int v = 0; mesh && mesh->colors && v < mesh->vert_count; v++)
        if (mesh->colors[v].r != 255 || mesh->colors[v].g != 255 || mesh->colors[v].b != 255 || mesh->colors[v].a != 255) return true;
    return false;
}

static bool ensure_colors(EditMesh *mesh) {
    if (mesh->colors) return true;
    if (!grow((void **)&mesh->colors, &mesh->color_cap, mesh->vert_cap > 0 ? mesh->vert_cap : 1, sizeof *mesh->colors)) return false;
    for (int v = 0; v < mesh->vert_count; v++) mesh->colors[v] = WHITE;
    return true;
}

bool EditMesh_SetVertexColor(EditMesh *mesh, int v, Color c) {
    if (!mesh || v < 0 || v >= mesh->vert_count) return false;
    Color old = EditMesh_VertexColor(mesh, v);
    if (memcmp(&old, &c, sizeof c) == 0) return false;
    if (!ensure_colors(mesh)) return false;
    mesh->colors[v] = c;
    mesh->version++;
    return true;
}

bool EditMesh_SetVertexColors(EditMesh *mesh, const int *verts, int n, Color c) {
    bool changed = false;
    for (int i = 0; mesh && i < n; i++) changed |= EditMesh_SetVertexColor(mesh, verts[i], c);
    return changed;
}

void EditMesh_ClearVertexColors(EditMesh *mesh) {
    if (!mesh || !mesh->colors) return;
    free(mesh->colors);
    mesh->colors = NULL;
    mesh->color_cap = 0;
    mesh->version++;
}

void EditMesh__CopyVertexColor(EditMesh *mesh, int dst, int src) {
    if (mesh->colors && dst >= 0 && dst < mesh->vert_count && src >= 0 && src < mesh->vert_count) mesh->colors[dst] = mesh->colors[src];
}

void EditMesh__MixVertexColor(EditMesh *mesh, int dst, int a, int b, float t) {
    if (!mesh->colors || dst < 0 || dst >= mesh->vert_count) return;
    Color x = EditMesh_VertexColor(mesh, a), y = EditMesh_VertexColor(mesh, b);
    mesh->colors[dst] = (Color){ (unsigned char)(x.r + (y.r - x.r) * t + 0.5f), (unsigned char)(x.g + (y.g - x.g) * t + 0.5f),
                              (unsigned char)(x.b + (y.b - x.b) * t + 0.5f), (unsigned char)(x.a + (y.a - x.a) * t + 0.5f) };
}

int EditMesh_AddFace(EditMesh *mesh, const int *verts, int n) {
    if (!mesh || n < 3) return -1;
    for (int i = 0; i < n; i++) if (verts[i] < 0 || verts[i] >= mesh->vert_count) return -1;
    if (!grow((void **)&mesh->faces, &mesh->face_cap, mesh->face_count + 1, sizeof *mesh->faces) ||
        !grow((void **)&mesh->corners, &mesh->corner_cap, mesh->corner_count + n, sizeof *mesh->corners)) return -1;
    EMFace *f = &mesh->faces[mesh->face_count];
    memset(f, 0, sizeof *f);
    f->start = mesh->corner_count;
    f->count = n;
    memcpy(f->uv, DEFAULT_UV, sizeof f->uv);
    f->color = (Color){ 255, 255, 255, 255 };
    for (int i = 0; i < n; i++) mesh->corners[mesh->corner_count++] = (EMCorner){ verts[i], { 0, 0 } };
    mesh->version++;
    return mesh->face_count++;
}

Vector3 EditMesh_FaceNormal(const EditMesh *mesh, int f) {
    const EMFace *fc = &mesh->faces[f];
    Vector3 n = { 0 };
    for (int i = 0; i < fc->count; i++) {
        Vector3 a = mesh->verts[mesh->corners[fc->start + i].vertex];
        Vector3 b = mesh->verts[mesh->corners[fc->start + (i + 1) % fc->count].vertex];
        n.x += (a.y - b.y) * (a.z + b.z);
        n.y += (a.z - b.z) * (a.x + b.x);
        n.z += (a.x - b.x) * (a.y + b.y);
    }
    float len = Vector3Length(n);
    return len > 1e-12f ? Vector3Scale(n, 1.0f / len) : (Vector3){ 0 };
}

Vector3 EditMesh_FaceCenter(const EditMesh *mesh, int f) {
    const EMFace *fc = &mesh->faces[f];
    Vector3 c = { 0 };
    for (int i = 0; i < fc->count; i++) c = Vector3Add(c, mesh->verts[mesh->corners[fc->start + i].vertex]);
    return fc->count ? Vector3Scale(c, 1.0f / (float)fc->count) : c;
}

BoundingBox EditMesh_Bounds(const EditMesh *mesh) {
    BoundingBox b = { { 0, 0, 0 }, { 0, 0, 0 } };
    bool any = false;
    for (int f = 0; mesh && f < mesh->face_count; f++)
        for (int i = 0; i < mesh->faces[f].count; i++) {
            Vector3 p = mesh->verts[mesh->corners[mesh->faces[f].start + i].vertex];
            if (!any) { b.min = b.max = p; any = true; continue; }
            b.min = Vector3Min(b.min, p);
            b.max = Vector3Max(b.max, p);
        }
    return b;
}

bool EditMesh_Compact(EditMesh *mesh) {
    if (!mesh) return false;
    int *remap = malloc(((size_t)mesh->vert_count + 1) * sizeof *remap);
    EMCorner *corners = malloc(((size_t)mesh->corner_count + 1) * sizeof *corners);
    if (!remap || !corners) { free(remap); free(corners); return false; }
    int nc = 0, nf = 0;
    for (int f = 0; f < mesh->face_count; f++) {
        EMFace fc = mesh->faces[f];
        if (fc.count < 3) continue;
        int start = nc;
        for (int i = 0; i < fc.count; i++) corners[nc++] = mesh->corners[fc.start + i];
        fc.start = start;
        mesh->faces[nf++] = fc;
    }
    for (int i = 0; i < mesh->vert_count; i++) remap[i] = 0;
    for (int i = 0; i < nc; i++) remap[corners[i].vertex] = 1;
    int nv = 0;
    for (int i = 0; i < mesh->vert_count; i++) {        // used vertices keep their order
        if (!remap[i]) { remap[i] = -1; continue; }
        mesh->verts[nv] = mesh->verts[i];
        if (mesh->colors) mesh->colors[nv] = mesh->colors[i];
        remap[i] = nv++;
    }
    for (int i = 0; i < nc; i++) corners[i].vertex = remap[corners[i].vertex];
    memcpy(mesh->corners, corners, (size_t)nc * sizeof *corners);
    mesh->corner_count = nc;
    mesh->face_count = nf;
    mesh->vert_count = nv;
    mesh->version++;
    free(corners);
    free(remap);
    return true;
}

bool EditMesh_Validate(const EditMesh *mesh, char *why, size_t size) {
    char dummy[8];
    if (!why) { why = dummy; size = sizeof dummy; }
    why[0] = '\0';
    if (!mesh) { snprintf(why, size, "no mesh"); return false; }
    for (int f = 0; f < mesh->face_count; f++) {
        const EMFace *fc = &mesh->faces[f];
        if (fc->count < 3) { snprintf(why, size, "face %d has %d corners", f, fc->count); return false; }
        if (fc->start < 0 || fc->start + fc->count > mesh->corner_count) { snprintf(why, size, "face %d: corners out of range", f); return false; }
        if (fc->material < 0) { snprintf(why, size, "face %d: material %d", f, fc->material); return false; }
        for (int i = 0; i < fc->count; i++) {
            int v = mesh->corners[fc->start + i].vertex;
            if (v < 0 || v >= mesh->vert_count) { snprintf(why, size, "face %d names vertex %d of %d", f, v, mesh->vert_count); return false; }
        }
    }
    for (int v = 0; v < mesh->vert_count; v++)
        if (!isfinite(mesh->verts[v].x) || !isfinite(mesh->verts[v].y) || !isfinite(mesh->verts[v].z)) {
            snprintf(why, size, "vertex %d is not a number", v);
            return false;
        }
    return true;
}

static int edge_cmp(const void *a, const void *b) {
    const EMEdge *x = a, *y = b;
    if (x->a != y->a) return x->a < y->a ? -1 : 1;
    return x->b < y->b ? -1 : x->b > y->b;
}

int EditMesh_Edges(const EditMesh *mesh, EMEdge **out) {
    *out = NULL;
    if (!mesh || !mesh->corner_count) return 0;
    EMEdge *e = malloc((size_t)mesh->corner_count * sizeof *e);
    if (!e) return 0;
    int n = 0;
    for (int f = 0; f < mesh->face_count; f++)
        for (int i = 0; i < mesh->faces[f].count; i++)
            e[n++] = EMEdge_Make(EditMesh_FaceVertex(mesh, f, i), EditMesh_FaceVertex(mesh, f, i + 1));
    qsort(e, (size_t)n, sizeof *e, edge_cmp);
    int k = 0;
    for (int i = 0; i < n; i++)
        if (e[i].a != e[i].b && (k == 0 || edge_cmp(&e[k - 1], &e[i]) != 0)) e[k++] = e[i];
    *out = e;
    return k;
}

int EditMesh_EdgeFaces(const EditMesh *mesh, EMEdge e, int *out, int max) {
    int n = 0;
    for (int f = 0; mesh && f < mesh->face_count; f++)
        for (int i = 0; i < mesh->faces[f].count; i++) {
            int a = EditMesh_FaceVertex(mesh, f, i), b = EditMesh_FaceVertex(mesh, f, i + 1);
            if ((a == e.a && b == e.b) || (a == e.b && b == e.a)) {
                if (n < max && out) out[n] = f;
                n++;
                break;
            }
        }
    return n;
}

// ---------- .emesh files ----------

cJSON *EditMesh_ToJSON(const EditMesh *mesh) {
    cJSON *j = cJSON_CreateObject();
    if (!j || !mesh) return j;
    cJSON_AddNumberToObject(j, "format", EDITMESH_FORMAT);
    cJSON *v = cJSON_AddArrayToObject(j, "vertices");
    for (int i = 0; i < mesh->vert_count; i++) {
        cJSON_AddItemToArray(v, cJSON_CreateNumber(mesh->verts[i].x));
        cJSON_AddItemToArray(v, cJSON_CreateNumber(mesh->verts[i].y));
        cJSON_AddItemToArray(v, cJSON_CreateNumber(mesh->verts[i].z));
    }
    if (EditMesh_HasVertexColors(mesh)) {
        cJSON *cols = cJSON_AddArrayToObject(j, "colors");
        for (int i = 0; i < mesh->vert_count; i++) {
            const Color c = mesh->colors[i];
            cJSON_AddItemToArray(cols, cJSON_CreateNumber(c.r));
            cJSON_AddItemToArray(cols, cJSON_CreateNumber(c.g));
            cJSON_AddItemToArray(cols, cJSON_CreateNumber(c.b));
            cJSON_AddItemToArray(cols, cJSON_CreateNumber(c.a));
        }
    }
    cJSON *faces = cJSON_AddArrayToObject(j, "faces");
    for (int f = 0; f < mesh->face_count; f++) {
        const EMFace *fc = &mesh->faces[f];
        cJSON *o = cJSON_CreateObject();
        cJSON *iv = cJSON_AddArrayToObject(o, "v");
        for (int i = 0; i < fc->count; i++) cJSON_AddItemToArray(iv, cJSON_CreateNumber(mesh->corners[fc->start + i].vertex));
        if (fc->material) cJSON_AddNumberToObject(o, "mat", fc->material);
        if (fc->smooth) cJSON_AddNumberToObject(o, "smooth", fc->smooth);
        if (memcmp(fc->uv, DEFAULT_UV, sizeof fc->uv) != 0) {
            cJSON *uv = cJSON_AddArrayToObject(o, "uv");
            for (int i = 0; i < 5; i++) cJSON_AddItemToArray(uv, cJSON_CreateNumber(fc->uv[i]));
        }
        if (fc->color.r != 255 || fc->color.g != 255 || fc->color.b != 255 || fc->color.a != 255) {
            cJSON *col = cJSON_AddArrayToObject(o, "color");
            cJSON_AddItemToArray(col, cJSON_CreateNumber(fc->color.r));
            cJSON_AddItemToArray(col, cJSON_CreateNumber(fc->color.g));
            cJSON_AddItemToArray(col, cJSON_CreateNumber(fc->color.b));
            cJSON_AddItemToArray(col, cJSON_CreateNumber(fc->color.a));
        }
        if (fc->own_uvs) {
            cJSON *uvs = cJSON_AddArrayToObject(o, "uvs");
            for (int i = 0; i < fc->count; i++) {
                cJSON_AddItemToArray(uvs, cJSON_CreateNumber(mesh->corners[fc->start + i].uv.x));
                cJSON_AddItemToArray(uvs, cJSON_CreateNumber(mesh->corners[fc->start + i].uv.y));
            }
        }
        cJSON_AddItemToArray(faces, o);
    }
    return j;
}

static double num_at(const cJSON *a, int i) {
    const cJSON *n = cJSON_GetArrayItem(a, i);
    return cJSON_IsNumber(n) ? n->valuedouble : 0.0;
}

EditMesh *EditMesh_FromJSON(const cJSON *j, char *why, size_t size) {
    char dummy[8];
    if (!why) { why = dummy; size = sizeof dummy; }
    why[0] = '\0';
    const cJSON *verts = cJSON_GetObjectItemCaseSensitive(j, "vertices");
    const cJSON *faces = cJSON_GetObjectItemCaseSensitive(j, "faces");
    if (!cJSON_IsArray(verts) || !cJSON_IsArray(faces)) { snprintf(why, size, "no vertices and faces"); return NULL; }
    const cJSON *format = cJSON_GetObjectItemCaseSensitive(j, "format");
    if (cJSON_IsNumber(format) && format->valueint > EDITMESH_FORMAT) {
        snprintf(why, size, "format %d is newer than this engine reads (%d)", format->valueint, EDITMESH_FORMAT);
        return NULL;
    }
    EditMesh *mesh = EditMesh_New();
    if (!mesh) { snprintf(why, size, "out of memory"); return NULL; }
    int nv = cJSON_GetArraySize(verts) / 3;
    for (int i = 0; i < nv; i++)
        EditMesh_AddVertex(mesh, (Vector3){ (float)num_at(verts, i * 3), (float)num_at(verts, i * 3 + 1), (float)num_at(verts, i * 3 + 2) });
    const cJSON *cols = cJSON_GetObjectItemCaseSensitive(j, "colors");
    if (cJSON_IsArray(cols) && cJSON_GetArraySize(cols) >= nv * 4 && nv > 0 && ensure_colors(mesh))
    {
        const cJSON *item = cols->child;                // walked in order: indexing each is slow
        for (int i = 0; i < nv && item; i++) {
            unsigned char c[4] = { 255, 255, 255, 255 };
            for (int k = 0; k < 4 && item; k++, item = item->next) {
                double x = cJSON_IsNumber(item) ? item->valuedouble : 255;
                c[k] = (unsigned char)(x < 0 ? 0 : x > 255 ? 255 : x);
            }
            mesh->colors[i] = (Color){ c[0], c[1], c[2], c[3] };
        }
    }
    const cJSON *f;
    int idx[1024];
    cJSON_ArrayForEach(f, faces) {
        const cJSON *iv = cJSON_GetObjectItemCaseSensitive(f, "v");
        int n = cJSON_IsArray(iv) ? cJSON_GetArraySize(iv) : 0;
        if (n > (int)(sizeof idx / sizeof idx[0])) n = (int)(sizeof idx / sizeof idx[0]);
        for (int i = 0; i < n; i++) idx[i] = (int)num_at(iv, i);
        int face = EditMesh_AddFace(mesh, idx, n);
        if (face < 0) { snprintf(why, size, "face %d is broken", cJSON_GetArraySize(faces)); EditMesh_Free(mesh); return NULL; }
        EMFace *fc = &mesh->faces[face];
        const cJSON *mat = cJSON_GetObjectItemCaseSensitive(f, "mat"), *sm = cJSON_GetObjectItemCaseSensitive(f, "smooth");
        if (cJSON_IsNumber(mat) && mat->valueint >= 0) fc->material = mat->valueint;
        if (cJSON_IsNumber(sm)) fc->smooth = sm->valueint;
        const cJSON *uv = cJSON_GetObjectItemCaseSensitive(f, "uv");
        if (cJSON_IsArray(uv) && cJSON_GetArraySize(uv) >= 5)
            for (int i = 0; i < 5; i++) fc->uv[i] = (float)num_at(uv, i);
        const cJSON *col = cJSON_GetObjectItemCaseSensitive(f, "color");
        if (cJSON_IsArray(col) && cJSON_GetArraySize(col) >= 4) {
            unsigned char c[4];
            for (int i = 0; i < 4; i++) { double x = num_at(col, i); c[i] = (unsigned char)(x < 0 ? 0 : x > 255 ? 255 : x); }
            fc->color = (Color){ c[0], c[1], c[2], c[3] };
        }
        const cJSON *uvs = cJSON_GetObjectItemCaseSensitive(f, "uvs");
        if (cJSON_IsArray(uvs) && cJSON_GetArraySize(uvs) >= n * 2) {
            fc->own_uvs = true;
            for (int i = 0; i < n; i++)
                mesh->corners[fc->start + i].uv = (Vector2){ (float)num_at(uvs, i * 2), (float)num_at(uvs, i * 2 + 1) };
        }
    }
    if (!EditMesh_Validate(mesh, why, size)) { EditMesh_Free(mesh); return NULL; }
    return mesh;
}

bool EditMesh_Save(const EditMesh *mesh, const char *path) {
    cJSON *j = EditMesh_ToJSON(mesh);
    char *text = j ? cJSON_PrintUnformatted(j) : NULL;
    cJSON_Delete(j);
    if (!text) return false;
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    bool ok = f && fwrite(text, 1, strlen(text), f) == strlen(text);
    if (f && fclose(f) != 0) ok = false;
    free(text);
    if (ok) {
        remove(path);
        ok = rename(tmp, path) == 0;
    }
    if (!ok) { remove(tmp); Log_Error("EditMesh: cannot write %s", path); }
    return ok;
}

EditMesh *EditMesh_Load(const char *path) {
    cJSON *j = VirtualFiles_LoadJSON(path);
    if (!j) { Log_Error("EditMesh: cannot read %s", path); return NULL; }
    char why[128];
    EditMesh *mesh = EditMesh_FromJSON(j, why, sizeof why);
    cJSON_Delete(j);
    if (!mesh) Log_Error("EditMesh: %s: %s", path, why);
    return mesh;
}

// ---------- OBJ ----------

bool EditMesh_ExportOBJ(const EditMesh *mesh, const char *path) {
    if (!mesh) return false;
    FILE *f = fopen(path, "wb");
    if (!f) { Log_Error("EditMesh: cannot write %s", path); return false; }
    fprintf(f, "# EndBullet mesh: %d vertices, %d faces\n", mesh->vert_count, mesh->face_count);
    for (int i = 0; i < mesh->vert_count; i++) fprintf(f, "v %.6g %.6g %.6g\n", mesh->verts[i].x, mesh->verts[i].y, mesh->verts[i].z);
    // One normal and one UV per corner, in the order the faces are written (from the bake's
    // per-face projection: the triangles of a face come out in fan order of its corners)
    int written = 0;
    for (int fi = 0; fi < mesh->face_count; fi++) {
        const EMFace *fc = &mesh->faces[fi];
        Vector3 n = EditMesh_FaceNormal(mesh, fi);
        for (int i = 0; i < fc->count; i++) fprintf(f, "vn %.5f %.5f %.5f\n", n.x, n.y, n.z);
    }
    for (int fi = 0; fi < mesh->face_count; fi++) {
        Vector2 *uvs = malloc((size_t)mesh->faces[fi].count * sizeof *uvs);
        if (!uvs) break;
        EditMesh__FaceUVs(mesh, fi, uvs);
        for (int i = 0; i < mesh->faces[fi].count; i++) fprintf(f, "vt %.5f %.5f\n", uvs[i].x, uvs[i].y);
        free(uvs);
    }
    int mat = -1;
    for (int fi = 0; fi < mesh->face_count; fi++) {
        const EMFace *fc = &mesh->faces[fi];
        if (fc->material != mat) { mat = fc->material; fprintf(f, "usemtl slot%d\n", mat); }
        fprintf(f, "f");
        for (int i = 0; i < fc->count; i++) {
            int k = written + i + 1;
            fprintf(f, " %d/%d/%d", mesh->corners[fc->start + i].vertex + 1, k, k);
        }
        fprintf(f, "\n");
        written += fc->count;
    }
    bool ok = !ferror(f);
    if (fclose(f) != 0) ok = false;
    return ok;
}

EditMesh *EditMesh_FromOBJText(const char *text) {
    EditMesh *mesh = EditMesh_New();
    if (!mesh || !text) return mesh;
    char mats[64][64];
    int mat_n = 0, mat = 0;
    int idx[1024];
    for (const char *line = text; line && *line;) {
        const char *end = strchr(line, '\n');
        size_t len = end ? (size_t)(end - line) : strlen(line);
        char buf[4096];
        if (len >= sizeof buf) len = sizeof buf - 1;
        memcpy(buf, line, len);
        buf[len] = '\0';
        line = end ? end + 1 : NULL;
        char *s = buf;
        while (*s == ' ' || *s == '\t') s++;
        if (s[0] == 'v' && (s[1] == ' ' || s[1] == '\t')) {
            Vector3 p = { 0 };
            if (sscanf(s + 2, "%f %f %f", &p.x, &p.y, &p.z) >= 3) EditMesh_AddVertex(mesh, p);
        } else if (strncmp(s, "usemtl", 6) == 0) {
            char name[64] = "";
            sscanf(s + 6, " %63s", name);
            mat = -1;
            for (int i = 0; i < mat_n; i++) if (strcmp(mats[i], name) == 0) mat = i;
            if (mat < 0 && mat_n < 64) { snprintf(mats[mat_n], sizeof mats[0], "%s", name); mat = mat_n++; }
            if (mat < 0) mat = 0;
        } else if (s[0] == 'f' && (s[1] == ' ' || s[1] == '\t')) {
            int n = 0;
            char *p = s + 2;
            while (*p && n < 1024) {
                while (*p == ' ' || *p == '\t' || *p == '\r') p++;
                if (!*p) break;
                int v = atoi(p);
                if (v < 0) v = mesh->vert_count + v + 1;      // relative indices
                if (v > 0) idx[n++] = v - 1;
                while (*p && *p != ' ' && *p != '\t') p++;
            }
            int face = EditMesh_AddFace(mesh, idx, n);
            if (face >= 0) mesh->faces[face].material = mat;
        }
    }
    return mesh;
}

EditMesh *EditMesh_ImportOBJ(const char *path) {
    char *text = VirtualFiles_ReadText(path);
    if (!text) { Log_Error("EditMesh: cannot read %s", path); return NULL; }
    EditMesh *mesh = EditMesh_FromOBJText(text);
    VirtualFiles_Free(text);
    if (mesh && mesh->face_count == 0) { Log_Error("EditMesh: %s has no faces", path); EditMesh_Free(mesh); return NULL; }
    return mesh;
}
