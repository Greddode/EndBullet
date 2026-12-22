// Sculpting and painting editable meshes with a round brush, and the UV tools (unwrapping,
// fitting, moving faces' own UVs). editmesh.h
#include "mesh/editmesh_internal.h"
#include <raymath.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// ---------- Brushes ----------

float EditMesh_BrushFalloff(float dist, float radius, float hardness) {
    if (radius <= 0 || dist >= radius) return 0;
    float d = dist / radius, h = Clamp(hardness, 0, 0.999f);
    if (d <= h) return 1;
    float t = (d - h) / (1 - h);
    return 1 - t * t * (3 - 2 * t);
}

Vector3 *EditMesh_VertexNormals(const EditMesh *mesh) {
    if (!mesh) return NULL;
    Vector3 *n = calloc((size_t)mesh->vert_count + 1, sizeof *n);
    if (!n) return NULL;
    for (int f = 0; f < mesh->face_count; f++) {
        // Newell's vector, not normalised: bigger faces count more
        const EMFace *fc = &mesh->faces[f];
        Vector3 a = { 0 };
        for (int i = 0; i < fc->count; i++) {
            Vector3 p = mesh->verts[mesh->corners[fc->start + i].vertex], q = mesh->verts[mesh->corners[fc->start + (i + 1) % fc->count].vertex];
            a.x += (p.y - q.y) * (p.z + q.z);
            a.y += (p.z - q.z) * (p.x + q.x);
            a.z += (p.x - q.x) * (p.y + q.y);
        }
        for (int i = 0; i < fc->count; i++) { int v = mesh->corners[fc->start + i].vertex; n[v] = Vector3Add(n[v], a); }
    }
    for (int v = 0; v < mesh->vert_count; v++) n[v] = Vector3LengthSqr(n[v]) > 1e-20f ? Vector3Normalize(n[v]) : (Vector3){ 0, 1, 0 };
    return n;
}

static Color mix_color(Color a, Color b, float t) {
    return (Color){ (unsigned char)(a.r + (b.r - a.r) * t + 0.5f), (unsigned char)(a.g + (b.g - a.g) * t + 0.5f),
                    (unsigned char)(a.b + (b.b - a.b) * t + 0.5f), (unsigned char)(a.a + (b.a - a.a) * t + 0.5f) };
}

int EditMesh_Brush(EditMesh *mesh, const EditMeshBrush *b) {
    if (!mesh || !b || b->radius <= 0 || mesh->vert_count == 0) return 0;
    float *w = calloc((size_t)mesh->vert_count, sizeof *w);
    if (!w) return 0;
    int hit = 0;
    for (int v = 0; v < mesh->vert_count; v++) {
        w[v] = EditMesh_BrushFalloff(Vector3Distance(mesh->verts[v], b->center), b->radius, b->hardness);
        if (w[v] > 0) hit++;
    }
    if (!hit) { free(w); return 0; }
    // only vertices that faces use: a loose one has nothing to follow
    int changed = 0;
    float s = b->strength;
    Vector3 bn = Vector3LengthSqr(b->normal) > 1e-12f ? Vector3Normalize(b->normal) : (Vector3){ 0, 1, 0 };
    switch (b->mode) {
    case EDITMESH_BRUSH_RAISE:
    case EDITMESH_BRUSH_LOWER: {
        Vector3 *n = EditMesh_VertexNormals(mesh);
        if (!n) break;
        float sign = b->mode == EDITMESH_BRUSH_RAISE ? 1.0f : -1.0f;
        for (int v = 0; v < mesh->vert_count; v++)
            if (w[v] > 0) { mesh->verts[v] = Vector3Add(mesh->verts[v], Vector3Scale(n[v], sign * s * w[v])); changed++; }
        free(n);
        break;
    }
    case EDITMESH_BRUSH_SMOOTH: {
        // each vertex toward the middle of the vertices it shares an edge with
        Vector3 *sum = calloc((size_t)mesh->vert_count, sizeof *sum);
        int *cnt = calloc((size_t)mesh->vert_count, sizeof *cnt);
        if (sum && cnt) {
            for (int f = 0; f < mesh->face_count; f++)
                for (int i = 0; i < mesh->faces[f].count; i++) {
                    int a = EditMesh_FaceVertex(mesh, f, i), c = EditMesh_FaceVertex(mesh, f, i + 1);
                    // each edge seen from both sides once per face: count it for both ends
                    if (w[a] > 0) { sum[a] = Vector3Add(sum[a], mesh->verts[c]); cnt[a]++; }
                    if (w[c] > 0) { sum[c] = Vector3Add(sum[c], mesh->verts[a]); cnt[c]++; }
                }
            float k = Clamp(s, 0, 1);
            Vector3 *to = sum;                                     // the goals, then applied all at once
            for (int v = 0; v < mesh->vert_count; v++)
                to[v] = w[v] > 0 && cnt[v] ? Vector3Scale(sum[v], 1.0f / (float)cnt[v]) : mesh->verts[v];
            for (int v = 0; v < mesh->vert_count; v++)
                if (w[v] > 0 && cnt[v]) { mesh->verts[v] = Vector3Lerp(mesh->verts[v], to[v], k * w[v]); changed++; }
        }
        free(sum);
        free(cnt);
        break;
    }
    case EDITMESH_BRUSH_FLATTEN: {
        float k = Clamp(s, 0, 1);
        for (int v = 0; v < mesh->vert_count; v++) {
            if (w[v] <= 0) continue;
            float d = Vector3DotProduct(Vector3Subtract(mesh->verts[v], b->center), bn);
            mesh->verts[v] = Vector3Subtract(mesh->verts[v], Vector3Scale(bn, d * k * w[v]));
            changed++;
        }
        break;
    }
    case EDITMESH_BRUSH_PINCH: {
        float k = Clamp(s, 0, 1) * 0.5f;
        for (int v = 0; v < mesh->vert_count; v++) {
            if (w[v] <= 0) continue;
            Vector3 d = Vector3Subtract(b->center, mesh->verts[v]);
            d = Vector3Subtract(d, Vector3Scale(bn, Vector3DotProduct(d, bn)));   // along the surface only
            mesh->verts[v] = Vector3Add(mesh->verts[v], Vector3Scale(d, k * w[v]));
            changed++;
        }
        break;
    }
    case EDITMESH_BRUSH_PAINT: {
        float k = Clamp(s, 0, 1);
        for (int v = 0; v < mesh->vert_count; v++) {
            if (w[v] <= 0) continue;
            Color c = mix_color(EditMesh_VertexColor(mesh, v), b->color, fminf(k * w[v], 1.0f));
            if (EditMesh_SetVertexColor(mesh, v, c)) changed++;
        }
        break;
    }
    default: break;
    }
    free(w);
    if (changed) mesh->version++;
    return changed;
}

// ---------- UVs ----------

static int unique_faces(const EditMesh *mesh, const int *faces, int n, int **out) {
    *out = malloc(((size_t)n + 1) * sizeof **out);
    if (!*out) return 0;
    int k = 0;
    for (int i = 0; i < n; i++) {
        if (faces[i] < 0 || faces[i] >= mesh->face_count) continue;
        bool dup = false;
        for (int j = 0; j < k && !dup; j++) dup = (*out)[j] == faces[i];
        if (!dup) (*out)[k++] = faces[i];
    }
    return k;
}

bool EditMesh_MakeOwnUVs(EditMesh *mesh, const int *faces, int n) {
    if (!mesh) return false;
    bool any = false;
    Vector2 stack[64];
    for (int i = 0; i < n; i++) {
        int f = faces[i];
        if (f < 0 || f >= mesh->face_count || mesh->faces[f].own_uvs) continue;
        int cnt = mesh->faces[f].count;
        Vector2 *uv = cnt <= 64 ? stack : malloc((size_t)cnt * sizeof *uv);
        if (!uv) return any;
        EditMesh__FaceUVs(mesh, f, uv);
        for (int c = 0; c < cnt; c++) mesh->corners[mesh->faces[f].start + c].uv = uv[c];
        mesh->faces[f].own_uvs = true;
        if (uv != stack) free(uv);
        any = true;
    }
    if (any) mesh->version++;
    return any;
}

// The UVs' bounds over the faces' corners
static bool uv_bounds(const EditMesh *mesh, const int *faces, int n, Vector2 *lo, Vector2 *hi) {
    *lo = (Vector2){ INFINITY, INFINITY };
    *hi = (Vector2){ -INFINITY, -INFINITY };
    for (int i = 0; i < n; i++) {
        const EMFace *fc = &mesh->faces[faces[i]];
        for (int c = 0; c < fc->count; c++) {
            Vector2 u = mesh->corners[fc->start + c].uv;
            lo->x = fminf(lo->x, u.x); lo->y = fminf(lo->y, u.y);
            hi->x = fmaxf(hi->x, u.x); hi->y = fmaxf(hi->y, u.y);
        }
    }
    return lo->x <= hi->x;
}

bool EditMesh_FitUVs(EditMesh *mesh, const int *faces, int n) {
    if (!mesh) return false;
    int *sel, k = unique_faces(mesh, faces, n, &sel);
    if (!k) { free(sel); return false; }
    EditMesh_MakeOwnUVs(mesh, sel, k);
    Vector2 lo, hi;
    bool ok = uv_bounds(mesh, sel, k, &lo, &hi);
    float size = ok ? fmaxf(hi.x - lo.x, hi.y - lo.y) : 0;
    if (ok && size > 1e-9f) {
        float sc = 1.0f / size;
        for (int i = 0; i < k; i++) {
            const EMFace *fc = &mesh->faces[sel[i]];
            for (int c = 0; c < fc->count; c++) {
                Vector2 *u = &mesh->corners[fc->start + c].uv;
                *u = (Vector2){ (u->x - lo.x) * sc, (u->y - lo.y) * sc };
            }
        }
        mesh->version++;
    }
    free(sel);
    return ok && size > 1e-9f;
}

bool EditMesh_UnwrapFaces(EditMesh *mesh, const int *faces, int n, EditMeshUnwrap mode) {
    if (!mesh) return false;
    int *sel, k = unique_faces(mesh, faces, n, &sel);
    if (!k) { free(sel); return false; }
    if (mode == EDITMESH_UNWRAP_PLANAR) {
        // one projection for all of them, along their summed normal
        Vector3 nrm = { 0 };
        for (int i = 0; i < k; i++) {
            Vector3 fn = EditMesh_FaceNormal(mesh, sel[i]);
            int cnt = mesh->faces[sel[i]].count;
            nrm = Vector3Add(nrm, Vector3Scale(fn, (float)cnt));
        }
        if (Vector3LengthSqr(nrm) < 1e-12f) nrm = (Vector3){ 0, 1, 0 };
        nrm = Vector3Normalize(nrm);
        Vector3 up = fabsf(nrm.y) < 0.99f ? (Vector3){ 0, 1, 0 } : (Vector3){ 0, 0, -1 };
        Vector3 u = Vector3Normalize(Vector3CrossProduct(up, nrm)), v = Vector3CrossProduct(nrm, u);
        for (int i = 0; i < k; i++) {
            EMFace *fc = &mesh->faces[sel[i]];
            for (int c = 0; c < fc->count; c++) {
                Vector3 p = mesh->verts[mesh->corners[fc->start + c].vertex];
                mesh->corners[fc->start + c].uv = (Vector2){ Vector3DotProduct(p, u), -Vector3DotProduct(p, v) };
            }
            fc->own_uvs = true;
        }
    } else {
        // each face along its main axis (the default projection, without its settings)
        for (int i = 0; i < k; i++) {
            EMFace *fc = &mesh->faces[sel[i]];
            float keep[5];
            memcpy(keep, fc->uv, sizeof keep);
            const float plain[5] = { 1, 1, 0, 0, 0 };
            memcpy(fc->uv, plain, sizeof plain);
            fc->own_uvs = false;
            EditMesh_MakeOwnUVs(mesh, &sel[i], 1);
            memcpy(fc->uv, keep, sizeof keep);
        }
    }
    mesh->version++;
    EditMesh_FitUVs(mesh, sel, k);
    free(sel);
    return true;
}

bool EditMesh_TransformUVs(EditMesh *mesh, const int *faces, int n, Vector2 pivot, float degrees, Vector2 scale, Vector2 offset) {
    if (!mesh) return false;
    int *sel, k = unique_faces(mesh, faces, n, &sel);
    if (!k) { free(sel); return false; }
    EditMesh_MakeOwnUVs(mesh, sel, k);
    float a = degrees * DEG2RAD, cs = cosf(a), sn = sinf(a);
    for (int i = 0; i < k; i++) {
        const EMFace *fc = &mesh->faces[sel[i]];
        for (int c = 0; c < fc->count; c++) {
            Vector2 *u = &mesh->corners[fc->start + c].uv;
            Vector2 d = { (u->x - pivot.x) * scale.x, (u->y - pivot.y) * scale.y };
            *u = (Vector2){ pivot.x + d.x * cs - d.y * sn + offset.x, pivot.y + d.x * sn + d.y * cs + offset.y };
        }
    }
    mesh->version++;
    free(sel);
    return true;
}

bool EditMesh_SetCornerUV(EditMesh *mesh, int f, int corner, Vector2 uv) {
    if (!mesh || f < 0 || f >= mesh->face_count || corner < 0 || corner >= mesh->faces[f].count) return false;
    EditMesh_MakeOwnUVs(mesh, &f, 1);
    mesh->corners[mesh->faces[f].start + corner].uv = uv;
    mesh->version++;
    return true;
}

Vector2 EditMesh_CornerUV(const EditMesh *mesh, int f, int corner) {
    if (!mesh || f < 0 || f >= mesh->face_count || corner < 0 || corner >= mesh->faces[f].count) return (Vector2){ 0, 0 };
    const EMFace *fc = &mesh->faces[f];
    if (fc->own_uvs) return mesh->corners[fc->start + corner].uv;
    Vector2 stack[64];
    Vector2 *uv = fc->count <= 64 ? stack : malloc((size_t)fc->count * sizeof *uv);
    if (!uv) return (Vector2){ 0, 0 };
    EditMesh__FaceUVs(mesh, f, uv);
    Vector2 r = uv[corner];
    if (uv != stack) free(uv);
    return r;
}
