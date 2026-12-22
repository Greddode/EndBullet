// Editable meshes: the edit operations (editmesh.h)
#include "mesh/editmesh_internal.h"
#include <raymath.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// ---------- Helpers ----------

static int cmp_int(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return x < y ? -1 : x > y; }

// A sorted copy of a list without repeats or indices outside 0..limit-1
static int unique(const int *in, int n, int limit, int **out) {
    *out = malloc(((size_t)n + 1) * sizeof **out);
    if (!*out) return 0;
    int k = 0;
    for (int i = 0; i < n; i++) if (in[i] >= 0 && in[i] < limit) (*out)[k++] = in[i];
    qsort(*out, (size_t)k, sizeof **out, cmp_int);
    int u = 0;
    for (int i = 0; i < k; i++) if (u == 0 || (*out)[u - 1] != (*out)[i]) (*out)[u++] = (*out)[i];
    return u;
}

static bool has(const int *sorted, int n, int v) { return bsearch(&v, sorted, (size_t)n, sizeof v, cmp_int) != NULL; }

// Replaces face f's corners with a new list (appended at the end of the corner pool)
static bool set_face(EditMesh *mesh, int f, const int *verts, int n) {
    if (n < 3) { mesh->faces[f].count = 0; return true; }
    int need = mesh->corner_count + n;
    if (need > mesh->corner_cap) {
        int cap = mesh->corner_cap ? mesh->corner_cap : 16;
        while (cap < need) cap *= 2;
        EMCorner *c = realloc(mesh->corners, (size_t)cap * sizeof *c);
        if (!c) return false;
        mesh->corners = c;
        mesh->corner_cap = cap;
    }
    EMFace *fc = &mesh->faces[f];
    for (int i = 0; i < n; i++) mesh->corners[mesh->corner_count + i] = (EMCorner){ verts[i], { 0, 0 } };
    fc->start = mesh->corner_count;
    fc->count = n;
    fc->own_uvs = false;
    mesh->corner_count += n;
    mesh->version++;
    return true;
}

// A new face with the settings of face `like`
static int add_like(EditMesh *mesh, const int *verts, int n, int like) {
    EMFace copy = like >= 0 ? mesh->faces[like] : (EMFace){ 0 };
    int f = EditMesh_AddFace(mesh, verts, n);
    if (f >= 0 && like >= 0) {
        mesh->faces[f].material = copy.material;
        mesh->faces[f].smooth = copy.smooth;
        mesh->faces[f].color = copy.color;
        memcpy(mesh->faces[f].uv, copy.uv, sizeof copy.uv);
    }
    return f;
}

// Key-value map from a pair of ints to an int (vertex pairs to new vertices)
typedef struct { long long *keys; int *vals; int cap, n; } PairMap;
static long long pkey(int a, int b) { return ((long long)a << 32) | (unsigned)b; }
static void pm_free(PairMap *p) { free(p->keys); free(p->vals); memset(p, 0, sizeof *p); }
static int pm_slot(const PairMap *p, long long k) {
    unsigned long long h = (unsigned long long)k * 0x9E3779B97F4A7C15ull;
    int i = (int)(h >> 40) & (p->cap - 1);
    while (p->keys[i] != -1 && p->keys[i] != k) i = (i + 1) & (p->cap - 1);
    return i;
}
static bool pm_grow(PairMap *p) {
    int cap = p->cap ? p->cap * 2 : 64;
    PairMap n = { malloc((size_t)cap * sizeof *n.keys), malloc((size_t)cap * sizeof *n.vals), cap, 0 };
    if (!n.keys || !n.vals) { pm_free(&n); return false; }
    for (int i = 0; i < cap; i++) n.keys[i] = -1;
    for (int i = 0; i < p->cap; i++)
        if (p->keys[i] != -1) { int s = pm_slot(&n, p->keys[i]); n.keys[s] = p->keys[i]; n.vals[s] = p->vals[i]; n.n++; }
    pm_free(p);
    *p = n;
    return true;
}
static int pm_get(const PairMap *p, int a, int b) {
    if (!p->cap) return -1;
    int s = pm_slot(p, pkey(a, b));
    return p->keys[s] == -1 ? -1 : p->vals[s];
}
static bool pm_set(PairMap *p, int a, int b, int v) {
    if ((p->n + 1) * 2 > p->cap && !pm_grow(p)) return false;
    int s = pm_slot(p, pkey(a, b));
    if (p->keys[s] == -1) p->n++;
    p->keys[s] = pkey(a, b);
    p->vals[s] = v;
    return true;
}

// ---------- Moving ----------

void EditMesh_MoveVertices(EditMesh *mesh, const int *verts, int n, Vector3 delta) {
    for (int i = 0; mesh && i < n; i++)
        if (verts[i] >= 0 && verts[i] < mesh->vert_count) mesh->verts[verts[i]] = Vector3Add(mesh->verts[verts[i]], delta);
    if (mesh) mesh->version++;
}

void EditMesh_TransformVertices(EditMesh *mesh, const int *verts, int n, Vector3 pivot, Matrix t) {
    for (int i = 0; mesh && i < n; i++) {
        if (verts[i] < 0 || verts[i] >= mesh->vert_count) continue;
        Vector3 d = Vector3Subtract(mesh->verts[verts[i]], pivot);
        Vector3 r = { t.m0 * d.x + t.m4 * d.y + t.m8 * d.z, t.m1 * d.x + t.m5 * d.y + t.m9 * d.z, t.m2 * d.x + t.m6 * d.y + t.m10 * d.z };
        mesh->verts[verts[i]] = Vector3Add(pivot, r);
    }
    if (mesh) mesh->version++;
}

// ---------- Deleting, flipping ----------

bool EditMesh_DeleteFaces(EditMesh *mesh, const int *faces, int n) {
    int *sel, k = unique(faces, n, mesh->face_count, &sel);
    for (int i = 0; i < k; i++) mesh->faces[sel[i]].count = 0;
    free(sel);
    if (!k) return false;
    EditMesh_Compact(mesh);
    return true;
}

bool EditMesh_DeleteVertices(EditMesh *mesh, const int *verts, int n) {
    int *sel, k = unique(verts, n, mesh->vert_count, &sel);
    for (int f = 0; f < mesh->face_count; f++)
        for (int i = 0; i < mesh->faces[f].count; i++)
            if (has(sel, k, mesh->corners[mesh->faces[f].start + i].vertex)) { mesh->faces[f].count = 0; break; }
    free(sel);
    if (!k) return false;
    EditMesh_Compact(mesh);
    return true;
}

bool EditMesh_FlipFaces(EditMesh *mesh, const int *faces, int n) {
    bool any = false;
    for (int i = 0; i < n; i++) {
        int f = faces[i];
        if (f < 0 || f >= mesh->face_count) continue;
        EMFace *fc = &mesh->faces[f];
        for (int a = 0, b = fc->count - 1; a < b; a++, b--) {
            EMCorner t = mesh->corners[fc->start + a];
            mesh->corners[fc->start + a] = mesh->corners[fc->start + b];
            mesh->corners[fc->start + b] = t;
        }
        any = true;
    }
    if (any) mesh->version++;
    return any;
}

int EditMesh_FacesVertices(const EditMesh *mesh, const int *faces, int n, int **out) {
    int total = 0;
    for (int i = 0; i < n; i++) if (faces[i] >= 0 && faces[i] < mesh->face_count) total += mesh->faces[faces[i]].count;
    int *all = malloc(((size_t)total + 1) * sizeof *all);
    if (!all) { *out = NULL; return 0; }
    int k = 0;
    for (int i = 0; i < n; i++) {
        if (faces[i] < 0 || faces[i] >= mesh->face_count) continue;
        for (int c = 0; c < mesh->faces[faces[i]].count; c++) all[k++] = mesh->corners[mesh->faces[faces[i]].start + c].vertex;
    }
    int r = unique(all, k, mesh->vert_count, out);
    free(all);
    return r;
}

// ---------- Extrude ----------

bool EditMesh_ExtrudeFaces(EditMesh *mesh, const int *faces, int n, float distance) {
    int *sel, k = unique(faces, n, mesh->face_count, &sel);
    if (!k) { free(sel); return false; }
    int *verts, nv = EditMesh_FacesVertices(mesh, sel, k, &verts);
    int *dup = malloc(((size_t)mesh->vert_count + 1) * sizeof *dup);
    Vector3 *dir = calloc((size_t)mesh->vert_count + 1, sizeof *dir);
    PairMap inside = { 0 };      // directed edges of the selected faces
    bool ok = verts && dup && dir;
    for (int i = 0; ok && i < k; i++) {
        Vector3 nrm = EditMesh_FaceNormal(mesh, sel[i]);
        for (int c = 0; c < mesh->faces[sel[i]].count; c++) {
            int a = EditMesh_FaceVertex(mesh, sel[i], c), b = EditMesh_FaceVertex(mesh, sel[i], c + 1);
            dir[a] = Vector3Add(dir[a], nrm);
            if (!pm_set(&inside, a, b, 1)) ok = false;
        }
    }
    for (int i = 0; ok && i < nv; i++) {
        int v = verts[i];
        Vector3 d = Vector3LengthSqr(dir[v]) > 1e-12f ? Vector3Normalize(dir[v]) : (Vector3){ 0, 1, 0 };
        // keep flat faces at the full distance where normals meet at an angle
        float cosang = 1.0f, cnt = 0;
        for (int s = 0; s < k; s++) {
            const EMFace *fc = &mesh->faces[sel[s]];
            for (int c = 0; c < fc->count; c++)
                if (mesh->corners[fc->start + c].vertex == v) { cosang += Vector3DotProduct(d, EditMesh_FaceNormal(mesh, sel[s])); cnt++; break; }
        }
        cosang = cnt > 0 ? (cosang - 1.0f) / cnt : 1.0f;
        float len = distance / (cosang > 0.25f ? cosang : 0.25f);
        dup[v] = EditMesh_AddVertex(mesh, Vector3Add(mesh->verts[v], Vector3Scale(d, len)));
        EditMesh__CopyVertexColor(mesh, dup[v], v);
        if (dup[v] < 0) ok = false;
    }
    for (int i = 0; ok && i < k; i++) {
        int f = sel[i], cnt = mesh->faces[f].count;
        int *old = malloc((size_t)cnt * sizeof *old), *nw = malloc((size_t)cnt * sizeof *nw);
        if (!old || !nw) { free(old); free(nw); ok = false; break; }
        for (int c = 0; c < cnt; c++) { old[c] = EditMesh_FaceVertex(mesh, f, c); nw[c] = dup[old[c]]; }
        for (int c = 0; c < cnt; c++) {
            int a = old[c], b = old[(c + 1) % cnt];
            if (pm_get(&inside, b, a) >= 0) continue;          // inner edge: both sides move
            int q[4] = { a, b, dup[b], dup[a] };
            add_like(mesh, q, 4, f);
        }
        set_face(mesh, f, nw, cnt);
        free(old);
        free(nw);
    }
    pm_free(&inside);
    free(sel); free(verts); free(dup); free(dir);
    if (ok) EditMesh_Compact(mesh);
    return ok;
}

bool EditMesh_ExtrudeEdges(EditMesh *mesh, const EMEdge *edges, int n, Vector3 offset) {
    PairMap dup = { 0 };
    bool any = false;
    for (int i = 0; i < n; i++) {
        EMEdge e = edges[i];
        int fl[2];
        if (e.a < 0 || e.b < 0 || e.a >= mesh->vert_count || e.b >= mesh->vert_count) continue;
        if (EditMesh_EdgeFaces(mesh, e, fl, 2) != 1) continue;      // only open edges
        // the face's direction along the edge: the new face runs the other way
        int f = fl[0], a = e.a, b = e.b;
        for (int c = 0; c < mesh->faces[f].count; c++)
            if (EditMesh_FaceVertex(mesh, f, c) == e.b && EditMesh_FaceVertex(mesh, f, c + 1) == e.a) { a = e.b; b = e.a; break; }
        int da = pm_get(&dup, a, 0), db = pm_get(&dup, b, 0);
        if (da < 0) { da = EditMesh_AddVertex(mesh, Vector3Add(mesh->verts[a], offset)); EditMesh__CopyVertexColor(mesh, da, a); pm_set(&dup, a, 0, da); }
        if (db < 0) { db = EditMesh_AddVertex(mesh, Vector3Add(mesh->verts[b], offset)); EditMesh__CopyVertexColor(mesh, db, b); pm_set(&dup, b, 0, db); }
        int q[4] = { b, a, da, db };
        add_like(mesh, q, 4, f);
        any = true;
    }
    pm_free(&dup);
    return any;
}

// ---------- Inset ----------

// The point inside a corner, amount from both edges, in the face's plane
static Vector3 corner_offset(Vector3 prev, Vector3 v, Vector3 next, Vector3 n, float amount) {
    Vector3 d1 = Vector3Normalize(Vector3Subtract(v, prev)), d2 = Vector3Normalize(Vector3Subtract(next, v));
    Vector3 p1 = Vector3CrossProduct(n, d1), p2 = Vector3CrossProduct(n, d2);
    float c = Vector3DotProduct(p1, p2);
    if (c < -0.95f) c = -0.95f;
    return Vector3Add(v, Vector3Scale(Vector3Add(p1, p2), amount / (1.0f + c)));
}

bool EditMesh_InsetFaces(EditMesh *mesh, const int *faces, int n, float amount) {
    int *sel, k = unique(faces, n, mesh->face_count, &sel);
    bool ok = k > 0 && amount > 0;
    for (int i = 0; ok && i < k; i++) {
        int f = sel[i], cnt = mesh->faces[f].count;
        Vector3 nrm = EditMesh_FaceNormal(mesh, f);
        if (Vector3LengthSqr(nrm) < 0.5f) continue;
        // no further than most of the way to the centre
        Vector3 ctr = EditMesh_FaceCenter(mesh, f);
        float near = INFINITY;
        for (int c = 0; c < cnt; c++) {
            Vector3 a = mesh->verts[EditMesh_FaceVertex(mesh, f, c)], b = mesh->verts[EditMesh_FaceVertex(mesh, f, c + 1)];
            Vector3 ab = Vector3Subtract(b, a);
            float t = Vector3LengthSqr(ab) > 0 ? Clamp(Vector3DotProduct(Vector3Subtract(ctr, a), ab) / Vector3LengthSqr(ab), 0, 1) : 0;
            float d = Vector3Distance(ctr, Vector3Add(a, Vector3Scale(ab, t)));
            if (d < near) near = d;
        }
        float amt = fminf(amount, near * 0.9f);
        int *old = malloc((size_t)cnt * sizeof *old), *in = malloc((size_t)cnt * sizeof *in);
        if (!old || !in) { free(old); free(in); ok = false; break; }
        for (int c = 0; c < cnt; c++) old[c] = EditMesh_FaceVertex(mesh, f, c);
        for (int c = 0; c < cnt; c++) {
            Vector3 p = corner_offset(mesh->verts[old[(c + cnt - 1) % cnt]], mesh->verts[old[c]], mesh->verts[old[(c + 1) % cnt]], nrm, amt);
            in[c] = EditMesh_AddVertex(mesh, p);
            EditMesh__CopyVertexColor(mesh, in[c], old[c]);
        }
        for (int c = 0; c < cnt; c++) {
            int j = (c + 1) % cnt;
            int q[4] = { old[c], old[j], in[j], in[c] };
            add_like(mesh, q, 4, f);
        }
        set_face(mesh, f, in, cnt);
        free(old);
        free(in);
    }
    free(sel);
    if (ok) EditMesh_Compact(mesh);
    return ok;
}

// ---------- Bevel ----------

bool EditMesh_BevelEdges(EditMesh *mesh, const EMEdge *edges, int n, float amount) {
    if (amount <= 0) return false;
    PairMap bev = { 0 };                // edge (a<b) -> 1: beveled
    int nb = 0;
    for (int i = 0; i < n; i++) {
        EMEdge e = EMEdge_Make(edges[i].a, edges[i].b);
        if (e.a < 0 || e.b >= mesh->vert_count || e.a == e.b) continue;
        if (EditMesh_EdgeFaces(mesh, e, NULL, 0) != 2) continue;
        if (pm_get(&bev, e.a, e.b) < 0) { pm_set(&bev, e.a, e.b, 1); nb++; }
    }
    if (!nb) { pm_free(&bev); return false; }
    int faces0 = mesh->face_count, verts0 = mesh->vert_count;   // what is new comes after these
    // 1. Points slid along unbeveled edges: (v, other end) -> new vertex, where a face at v
    // has one beveled and one unbeveled edge there
    PairMap slide = { 0 };
    for (int f = 0; f < faces0; f++) {
        int cnt = mesh->faces[f].count;
        for (int c = 0; c < cnt; c++) {
            int u = EditMesh_FaceVertex(mesh, f, c - 1), v = EditMesh_FaceVertex(mesh, f, c), w = EditMesh_FaceVertex(mesh, f, c + 1);
            EMEdge in = EMEdge_Make(u, v), out = EMEdge_Make(v, w);
            bool bi = pm_get(&bev, in.a, in.b) >= 0, bo = pm_get(&bev, out.a, out.b) >= 0;
            if (bi == bo) continue;
            int other = bi ? w : u;
            if (pm_get(&slide, v, other) >= 0) continue;
            Vector3 d = Vector3Subtract(mesh->verts[other], mesh->verts[v]);
            float len = Vector3Length(d);
            float t = len > 0 ? fminf(amount, len * 0.45f) / len : 0;
            int nvx = EditMesh_AddVertex(mesh, Vector3Add(mesh->verts[v], Vector3Scale(d, t)));
            EditMesh__CopyVertexColor(mesh, nvx, v);
            pm_set(&slide, v, other, nvx);
        }
    }
    // 2. Each face's corners again: (face, v) -> what replaces v, and the beveled edges' sides
    PairMap side = { 0 };               // (face, v) -> the face's own point for v (beveled edges' ends)
    int *buf = NULL, cap = 0;
    bool ok = true;
    for (int f = 0; f < faces0 && ok; f++) {
        int cnt = mesh->faces[f].count;
        if (cap < cnt * 3) { cap = cnt * 3; int *nbuf = realloc(buf, (size_t)cap * sizeof *buf); if (!nbuf) { ok = false; break; } buf = nbuf; }
        int k = 0;
        bool changed = false;
        Vector3 nrm = EditMesh_FaceNormal(mesh, f);
        for (int c = 0; c < cnt; c++) {
            int u = EditMesh_FaceVertex(mesh, f, c - 1), v = EditMesh_FaceVertex(mesh, f, c), w = EditMesh_FaceVertex(mesh, f, c + 1);
            EMEdge in = EMEdge_Make(u, v), out = EMEdge_Make(v, w);
            bool bi = pm_get(&bev, in.a, in.b) >= 0, bo = pm_get(&bev, out.a, out.b) >= 0;
            if (bi && bo) {
                int p = EditMesh_AddVertex(mesh, corner_offset(mesh->verts[u], mesh->verts[v], mesh->verts[w], nrm, amount));
                EditMesh__CopyVertexColor(mesh, p, v);
                pm_set(&side, f, v, p);
                buf[k++] = p;
                changed = true;
            } else if (bi || bo) {
                int p = pm_get(&slide, v, bi ? w : u);
                pm_set(&side, f, v, p);
                buf[k++] = p;
                changed = true;
            } else {
                int pu = pm_get(&slide, v, u), pw = pm_get(&slide, v, w);
                if (pu >= 0) { buf[k++] = pu; changed = true; }
                if (pu < 0 || pw < 0) buf[k++] = v;
                if (pw >= 0) { buf[k++] = pw; changed = true; }
            }
        }
        if (changed && !set_face(mesh, f, buf, k)) ok = false;
    }
    // 3. A face along each beveled edge, joining the two faces' points
    for (int i = 0; i < bev.cap && ok; i++) {
        if (bev.keys[i] == -1) continue;
        int a = (int)(bev.keys[i] >> 32), b = (int)(bev.keys[i] & 0xffffffff);
        // find the two faces that had (a, b): those with side entries for both a and b whose
        // points are adjacent in their winding
        int found[2], dir_ab[2], nf = 0;
        for (int f = 0; f < faces0 && nf < 2; f++) {
            int pa = pm_get(&side, f, a), pb = pm_get(&side, f, b);
            if (pa < 0 || pb < 0) continue;
            int cntf = mesh->faces[f].count;
            for (int c = 0; c < cntf; c++) {
                int x = EditMesh_FaceVertex(mesh, f, c), y = EditMesh_FaceVertex(mesh, f, c + 1);
                if (x == pa && y == pb) { found[nf] = f; dir_ab[nf] = 1; nf++; break; }
                if (x == pb && y == pa) { found[nf] = f; dir_ab[nf] = 0; nf++; break; }
            }
        }
        if (nf != 2) continue;
        int f1 = dir_ab[0] ? found[0] : found[1], f2 = dir_ab[0] ? found[1] : found[0];
        int q[4] = { pm_get(&side, f1, b), pm_get(&side, f1, a), pm_get(&side, f2, a), pm_get(&side, f2, b) };
        int smooth_like = f1;
        add_like(mesh, q, 4, smooth_like);
    }
    // 4. Holes left at corners where three or more beveled points meet: their open edges
    // (directed edges with no twin) among the new points of one original vertex make loops
    if (ok) {
        PairMap dir = { 0 };              // directed edge -> count
        for (int f = 0; f < mesh->face_count; f++)
            for (int c = 0; c < mesh->faces[f].count; c++) {
                int x = EditMesh_FaceVertex(mesh, f, c), y = EditMesh_FaceVertex(mesh, f, c + 1);
                int cur = pm_get(&dir, x, y);
                pm_set(&dir, x, y, cur < 0 ? 1 : cur + 1);
            }
        // open edges between new points: next[x] = y for each open x -> y (x, y >= verts0)
        int total = mesh->vert_count;
        int *next = malloc((size_t)total * sizeof *next);
        if (next) {
            for (int v = 0; v < total; v++) next[v] = -1;
            for (int i = 0; i < dir.cap; i++) {
                if (dir.keys[i] == -1) continue;
                int x = (int)(dir.keys[i] >> 32), y = (int)(dir.keys[i] & 0xffffffff);
                if (x < verts0 && y < verts0) continue;
                if (pm_get(&dir, y, x) >= 0) continue;
                next[x] = y;
            }
            int *loop = malloc((size_t)total * sizeof *loop);
            for (int s = verts0; loop && s < total; s++) {
                if (next[s] < 0) continue;
                int len = 0, v = s;
                while (v >= 0 && next[v] >= 0 && len < total) { loop[len++] = v; int t = next[v]; next[v] = -1; v = t; if (v == s) break; }
                if (v != s || len < 3) continue;
                // the hole runs the way the faces round it do: its face runs the other way
                for (int a = 0, b = len - 1; a < b; a++, b--) { int t = loop[a]; loop[a] = loop[b]; loop[b] = t; }
                add_like(mesh, loop, len, -1);
            }
            free(loop);
            free(next);
        }
        pm_free(&dir);
    }
    free(buf);
    pm_free(&bev);
    pm_free(&slide);
    pm_free(&side);
    if (ok) EditMesh_Compact(mesh);
    return ok;
}

// ---------- Subdivide ----------

// Inserts the midpoint vertex mid between a and b in every face not in sel that has that edge
static void split_edge_in_faces(EditMesh *mesh, int a, int b, int mid, const int *sel, int k, int faces0) {
    for (int f = 0; f < faces0; f++) {
        if (sel && has(sel, k, f)) continue;
        int cnt = mesh->faces[f].count;
        for (int c = 0; c < cnt; c++) {
            int x = EditMesh_FaceVertex(mesh, f, c), y = EditMesh_FaceVertex(mesh, f, c + 1);
            if (!((x == a && y == b) || (x == b && y == a))) continue;
            int *v = malloc(((size_t)cnt + 1) * sizeof *v);
            if (!v) return;
            int n = 0;
            for (int i = 0; i < cnt; i++) {
                v[n++] = EditMesh_FaceVertex(mesh, f, i);
                if (i == c) v[n++] = mid;
            }
            set_face(mesh, f, v, n);
            free(v);
            break;
        }
    }
}

bool EditMesh_SubdivideFaces(EditMesh *mesh, const int *faces, int n) {
    int *sel, k = unique(faces, n, mesh->face_count, &sel);
    if (!k) { free(sel); return false; }
    int faces0 = mesh->face_count;
    PairMap mid = { 0 };
    bool ok = true;
    for (int i = 0; i < k && ok; i++) {
        int f = sel[i], cnt = mesh->faces[f].count;
        int *v = malloc((size_t)cnt * sizeof *v), *e = malloc((size_t)cnt * sizeof *e);
        if (!v || !e) { free(v); free(e); ok = false; break; }
        for (int c = 0; c < cnt; c++) v[c] = EditMesh_FaceVertex(mesh, f, c);
        for (int c = 0; c < cnt; c++) {
            EMEdge ed = EMEdge_Make(v[c], v[(c + 1) % cnt]);
            int p = pm_get(&mid, ed.a, ed.b);
            if (p < 0) {
                p = EditMesh_AddVertex(mesh, Vector3Scale(Vector3Add(mesh->verts[ed.a], mesh->verts[ed.b]), 0.5f));
                EditMesh__MixVertexColor(mesh, p, ed.a, ed.b, 0.5f);
                pm_set(&mid, ed.a, ed.b, p);
                split_edge_in_faces(mesh, ed.a, ed.b, p, sel, k, faces0);
            }
            e[c] = p;
        }
        int ctr = EditMesh_AddVertex(mesh, EditMesh_FaceCenter(mesh, f));
        if (mesh->colors && ctr >= 0) {                      // the corners' average colour
            int sum[4] = { 0 };
            for (int ci = 0; ci < cnt; ci++) { Color col = mesh->colors[v[ci]]; sum[0] += col.r; sum[1] += col.g; sum[2] += col.b; sum[3] += col.a; }
            mesh->colors[ctr] = (Color){ (unsigned char)(sum[0] / cnt), (unsigned char)(sum[1] / cnt), (unsigned char)(sum[2] / cnt), (unsigned char)(sum[3] / cnt) };
        }
        for (int c = 1; c < cnt; c++) {
            int q[4] = { v[c], e[c], ctr, e[c - 1] };
            add_like(mesh, q, 4, f);
        }
        int q0[4] = { v[0], e[0], ctr, e[cnt - 1] };
        set_face(mesh, f, q0, 4);
        free(v);
        free(e);
    }
    pm_free(&mid);
    free(sel);
    if (ok) EditMesh_Compact(mesh);
    return ok;
}

// ---------- Weld ----------

int EditMesh_Weld(EditMesh *mesh, const int *verts, int n, float distance) {
    int *sel = NULL, k;
    if (verts) k = unique(verts, n, mesh->vert_count, &sel);
    else {
        k = mesh->vert_count;
        sel = malloc(((size_t)k + 1) * sizeof *sel);
        if (!sel) return 0;
        for (int i = 0; i < k; i++) sel[i] = i;
    }
    int *to = malloc(((size_t)mesh->vert_count + 1) * sizeof *to);
    if (!to) { free(sel); return 0; }
    for (int i = 0; i < mesh->vert_count; i++) to[i] = i;
    int merged = 0;
    float d2 = distance * distance;
    for (int i = 0; i < k; i++) {
        int a = sel[i];
        if (to[a] != a) continue;
        for (int j = i + 1; j < k; j++) {
            int b = sel[j];
            if (to[b] != b) continue;
            if (Vector3DistanceSqr(mesh->verts[a], mesh->verts[b]) <= d2) { to[b] = a; merged++; }
        }
    }
    if (merged) {
        for (int f = 0; f < mesh->face_count; f++) {
            EMFace *fc = &mesh->faces[f];
            int w = 0;
            for (int c = 0; c < fc->count; c++) {
                int v = to[mesh->corners[fc->start + c].vertex];
                if (w > 0 && mesh->corners[fc->start + w - 1].vertex == v) continue;
                mesh->corners[fc->start + w] = mesh->corners[fc->start + c];
                mesh->corners[fc->start + w].vertex = v;
                w++;
            }
            if (w > 1 && mesh->corners[fc->start + w - 1].vertex == mesh->corners[fc->start].vertex) w--;
            fc->count = w >= 3 ? w : 0;
        }
        EditMesh_Compact(mesh);
    }
    free(to);
    free(sel);
    return merged;
}

// ---------- Bridge, connect, detach ----------

// a -> b as the faces holding it run (it is open: one face), else as given
static EMEdge face_dir(const EditMesh *mesh, EMEdge e) {
    for (int f = 0; f < mesh->face_count; f++)
        for (int c = 0; c < mesh->faces[f].count; c++)
            if (EditMesh_FaceVertex(mesh, f, c) == e.b && EditMesh_FaceVertex(mesh, f, c + 1) == e.a) return (EMEdge){ e.b, e.a };
    return e;
}

bool EditMesh_Bridge(EditMesh *mesh, EMEdge a, EMEdge b) {
    if (a.a < 0 || a.b < 0 || b.a < 0 || b.b < 0 || a.a >= mesh->vert_count || a.b >= mesh->vert_count ||
        b.a >= mesh->vert_count || b.b >= mesh->vert_count) return false;
    a = face_dir(mesh, a);
    b = face_dir(mesh, b);
    int q[4] = { a.b, a.a, b.b, b.a };
    int distinct = 0;
    for (int i = 0; i < 4; i++) { bool dup = false; for (int j = 0; j < i; j++) if (q[i] == q[j]) dup = true; if (!dup) q[distinct++] = q[i]; }
    if (distinct < 3) return false;
    int fl[1];
    int like = EditMesh_EdgeFaces(mesh, EMEdge_Make(a.a, a.b), fl, 1) ? fl[0] : -1;
    return add_like(mesh, q, distinct, like) >= 0;
}

// Splits face f between its corners i and j (not neighbours)
static bool split_face(EditMesh *mesh, int f, int i, int j) {
    int cnt = mesh->faces[f].count;
    if (i > j) { int t = i; i = j; j = t; }
    if (j - i < 2 || (i == 0 && j == cnt - 1)) return false;
    int *v = malloc((size_t)cnt * sizeof *v), *p = malloc((size_t)cnt * sizeof *p), *q = malloc((size_t)cnt * sizeof *q);
    if (!v || !p || !q) { free(v); free(p); free(q); return false; }
    for (int c = 0; c < cnt; c++) v[c] = EditMesh_FaceVertex(mesh, f, c);
    int np = 0, nq = 0;
    for (int c = i; c <= j; c++) p[np++] = v[c];
    for (int c = j; c != i; c = (c + 1) % cnt) q[nq++] = v[c];
    q[nq++] = v[i];
    add_like(mesh, q, nq, f);
    set_face(mesh, f, p, np);
    free(v); free(p); free(q);
    return true;
}

bool EditMesh_ConnectVertices(EditMesh *mesh, const int *verts, int n) {
    int *sel, k = unique(verts, n, mesh->vert_count, &sel);
    bool any = false;
    int faces0 = mesh->face_count;
    for (int f = 0; f < faces0; f++) {
        int cnt = mesh->faces[f].count, first = -1, second = -1;
        for (int c = 0; c < cnt; c++) {
            if (!has(sel, k, EditMesh_FaceVertex(mesh, f, c))) continue;
            if (first < 0) first = c; else if (second < 0) second = c;
        }
        if (first >= 0 && second >= 0 && split_face(mesh, f, first, second)) any = true;
    }
    free(sel);
    if (any) EditMesh_Compact(mesh);
    return any;
}

bool EditMesh_ConnectEdges(EditMesh *mesh, const EMEdge *edges, int n) {
    int *mids = malloc(((size_t)n + 1) * sizeof *mids);
    if (!mids) return false;
    int k = 0;
    int faces0 = mesh->face_count;
    for (int i = 0; i < n; i++) {
        EMEdge e = EMEdge_Make(edges[i].a, edges[i].b);
        if (e.a < 0 || e.b >= mesh->vert_count || !EditMesh_EdgeFaces(mesh, e, NULL, 0)) continue;
        int mid = EditMesh_AddVertex(mesh, Vector3Scale(Vector3Add(mesh->verts[e.a], mesh->verts[e.b]), 0.5f));
        EditMesh__MixVertexColor(mesh, mid, e.a, e.b, 0.5f);
        split_edge_in_faces(mesh, e.a, e.b, mid, NULL, 0, faces0);
        mids[k++] = mid;
    }
    bool any = k > 0;
    if (k >= 2) EditMesh_ConnectVertices(mesh, mids, k);
    free(mids);
    if (any) EditMesh_Compact(mesh);
    return any;
}

typedef struct { int x, y, z, index; } GridPoint;
static int grid_cmp(const void *a, const void *b) {
    const GridPoint *p = a, *q = b;
    if (p->x != q->x) return p->x < q->x ? -1 : 1;
    if (p->y != q->y) return p->y < q->y ? -1 : 1;
    if (p->z != q->z) return p->z < q->z ? -1 : 1;
    return p->index < q->index ? -1 : p->index > q->index;
}

// Whether polygon v (n points) turns the same way at every corner, around normal nrm
static bool convex(const EditMesh *mesh, const int *v, int n, Vector3 nrm) {
    for (int i = 0; i < n; i++) {
        Vector3 a = mesh->verts[v[i]], b = mesh->verts[v[(i + 1) % n]], c = mesh->verts[v[(i + 2) % n]];
        if (Vector3DotProduct(Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, b)), nrm) <= 1e-9f) return false;
    }
    return true;
}

EditMesh *EditMesh_FromTriangles(const Vector3 *tris, int count, float weld) {
    if (!tris || count <= 0) return NULL;
    if (weld <= 0) weld = 1e-4f;
    int np = count * 3;
    GridPoint *g = malloc((size_t)np * sizeof *g);
    int *vert_of = malloc((size_t)np * sizeof *vert_of);
    EditMesh *mesh = EditMesh_New();
    if (!g || !vert_of || !mesh) { free(g); free(vert_of); EditMesh_Free(mesh); return NULL; }
    for (int i = 0; i < np; i++)
        g[i] = (GridPoint){ (int)floorf(tris[i].x / weld + 0.5f), (int)floorf(tris[i].y / weld + 0.5f), (int)floorf(tris[i].z / weld + 0.5f), i };
    qsort(g, (size_t)np, sizeof *g, grid_cmp);
    for (int i = 0; i < np; i++) {
        if (i == 0 || grid_cmp(&(GridPoint){ g[i].x, g[i].y, g[i].z, 0 }, &(GridPoint){ g[i - 1].x, g[i - 1].y, g[i - 1].z, 0 }) != 0)
            EditMesh_AddVertex(mesh, tris[g[i].index]);
        vert_of[g[i].index] = mesh->vert_count - 1;
    }
    free(g);
    PairMap edge = { 0 };                                     // directed edge -> its face
    for (int t = 0; t < count; t++) {
        int v[3] = { vert_of[t * 3], vert_of[t * 3 + 1], vert_of[t * 3 + 2] };
        if (v[0] == v[1] || v[1] == v[2] || v[0] == v[2]) continue;
        if (Vector3LengthSqr(Vector3CrossProduct(Vector3Subtract(mesh->verts[v[1]], mesh->verts[v[0]]), Vector3Subtract(mesh->verts[v[2]], mesh->verts[v[0]]))) < 1e-14f) continue;
        int f = EditMesh_AddFace(mesh, v, 3);
        for (int k = 0; f >= 0 && k < 3; k++) if (pm_get(&edge, v[k], v[(k + 1) % 3]) < 0) pm_set(&edge, v[k], v[(k + 1) % 3], f);
    }
    free(vert_of);
    // pairs of triangles, flat together, into quads
    int faces0 = mesh->face_count;
    for (int f = 0; f < faces0; f++) {
        if (mesh->faces[f].count != 3) continue;
        Vector3 nf = EditMesh_FaceNormal(mesh, f);
        for (int k = 0; k < 3; k++) {
            int a = EditMesh_FaceVertex(mesh, f, k), b = EditMesh_FaceVertex(mesh, f, k + 1), c = EditMesh_FaceVertex(mesh, f, k + 2);
            int o = pm_get(&edge, b, a);
            if (o < 0 || o == f || mesh->faces[o].count != 3 || Vector3DotProduct(nf, EditMesh_FaceNormal(mesh, o)) < 0.9999f) continue;
            int d = -1;
            for (int i = 0; i < 3; i++) { int x = EditMesh_FaceVertex(mesh, o, i); if (x != a && x != b) d = x; }
            int q[4] = { b, c, a, d };
            if (d < 0 || d == c || !convex(mesh, q, 4, nf)) continue;
            set_face(mesh, f, q, 4);
            set_face(mesh, o, q, 0);                             // gone
            break;
        }
    }
    pm_free(&edge);
    EditMesh_Compact(mesh);
    if (!mesh->face_count) { EditMesh_Free(mesh); return NULL; }
    return mesh;
}

int EditMesh_SplitEdge(EditMesh *mesh, EMEdge e, float t) {
    if (!mesh || e.a < 0 || e.b < 0 || e.a >= mesh->vert_count || e.b >= mesh->vert_count || e.a == e.b) return -1;
    if (!EditMesh_EdgeFaces(mesh, EMEdge_Make(e.a, e.b), NULL, 0)) return -1;
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    int v = EditMesh_AddVertex(mesh, Vector3Lerp(mesh->verts[e.a], mesh->verts[e.b], t));
    if (v < 0) return -1;
    EditMesh__MixVertexColor(mesh, v, e.a, e.b, t);
    split_edge_in_faces(mesh, e.a, e.b, v, NULL, 0, mesh->face_count);
    mesh->version++;
    return v;
}

bool EditMesh_DetachFaces(EditMesh *mesh, const int *faces, int n) {
    int *sel, k = unique(faces, n, mesh->face_count, &sel);
    if (!k) { free(sel); return false; }
    PairMap dup = { 0 };
    for (int i = 0; i < k; i++) {
        EMFace *fc = &mesh->faces[sel[i]];
        for (int c = 0; c < fc->count; c++) {
            int v = mesh->corners[fc->start + c].vertex, d = pm_get(&dup, v, 0);
            if (d < 0) { d = EditMesh_AddVertex(mesh, mesh->verts[v]); EditMesh__CopyVertexColor(mesh, d, v); pm_set(&dup, v, 0, d); fc = &mesh->faces[sel[i]]; }
            mesh->corners[fc->start + c].vertex = d;
        }
    }
    pm_free(&dup);
    free(sel);
    EditMesh_Compact(mesh);
    return true;
}

bool EditMesh_SetFaceMaterial(EditMesh *mesh, const int *faces, int n, int material) {
    bool any = false;
    if (material < 0) material = 0;
    for (int i = 0; i < n; i++)
        if (faces[i] >= 0 && faces[i] < mesh->face_count && mesh->faces[faces[i]].material != material) { mesh->faces[faces[i]].material = material; any = true; }
    if (any) mesh->version++;
    return any;
}

bool EditMesh_SetFaceSmooth(EditMesh *mesh, const int *faces, int n, int group) {
    bool any = false;
    for (int i = 0; i < n; i++)
        if (faces[i] >= 0 && faces[i] < mesh->face_count && mesh->faces[faces[i]].smooth != group) { mesh->faces[faces[i]].smooth = group; any = true; }
    if (any) mesh->version++;
    return any;
}

bool EditMesh_SetFaceUV(EditMesh *mesh, const int *faces, int n, const float *uv) {
    static const float plain[5] = { 1, 1, 0, 0, 0 };
    if (!uv) uv = plain;
    bool any = false;
    for (int i = 0; i < n; i++) {
        if (faces[i] < 0 || faces[i] >= mesh->face_count) continue;
        EMFace *fc = &mesh->faces[faces[i]];
        if (!fc->own_uvs && memcmp(fc->uv, uv, sizeof fc->uv) == 0) continue;
        memcpy(fc->uv, uv, sizeof fc->uv);
        fc->own_uvs = false;
        any = true;
    }
    if (any) mesh->version++;
    return any;
}

bool EditMesh_SetFaceColor(EditMesh *mesh, const int *faces, int n, Color color) {
    bool any = false;
    for (int i = 0; i < n; i++) {
        if (faces[i] < 0 || faces[i] >= mesh->face_count) continue;
        EMFace *fc = &mesh->faces[faces[i]];
        if (memcmp(&fc->color, &color, sizeof color) == 0) continue;
        fc->color = color;
        any = true;
    }
    if (any) mesh->version++;
    return any;
}

void EditMesh_Append(EditMesh *mesh, const EditMesh *src, Matrix mat) {
    if (!mesh || !src) return;
    int base = mesh->vert_count;
    for (int i = 0; i < src->vert_count; i++) EditMesh_AddVertex(mesh, Vector3Transform(src->verts[i], mat));
    if (src->colors && EditMesh_HasVertexColors(src))
        for (int i = 0; i < src->vert_count; i++) EditMesh_SetVertexColor(mesh, base + i, src->colors[i]);
    for (int f = 0; f < src->face_count; f++) {
        const EMFace *fc = &src->faces[f];
        int *v = malloc((size_t)fc->count * sizeof *v);
        if (!v) return;
        for (int c = 0; c < fc->count; c++) v[c] = base + src->corners[fc->start + c].vertex;
        int nf = EditMesh_AddFace(mesh, v, fc->count);
        if (nf >= 0) {
            EMFace keep = mesh->faces[nf];
            mesh->faces[nf] = *fc;
            mesh->faces[nf].start = keep.start;
            for (int c = 0; c < fc->count; c++) mesh->corners[keep.start + c].uv = src->corners[fc->start + c].uv;
        }
        free(v);
    }
}
