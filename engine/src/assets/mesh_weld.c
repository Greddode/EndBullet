#include "assets/mesh_weld.h"
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// ---------- The arrays of a mesh, all alike ----------

#define ARRAYS 8
typedef struct { size_t offset, size; } ArrayInfo;
static const ArrayInfo arrays[ARRAYS] = {
    { offsetof(Mesh, vertices), 12 }, { offsetof(Mesh, texcoords), 8 }, { offsetof(Mesh, texcoords2), 8 }, { offsetof(Mesh, normals), 12 },
    { offsetof(Mesh, tangents), 16 }, { offsetof(Mesh, colors), 4 }, { offsetof(Mesh, boneIndices), 4 }, { offsetof(Mesh, boneWeights), 16 },
};
#define VERTEX_MAX 80

static void *array_of(const Mesh *m, int k) {
    void *p;
    memcpy(&p, (const char *)m + arrays[k].offset, sizeof p);
    return p;
}
static void set_array(Mesh *m, int k, void *p) { memcpy((char *)m + arrays[k].offset, &p, sizeof p); }

static size_t read_vertex(const Mesh *m, int v, unsigned char *out) {
    size_t n = 0;
    for (int k = 0; k < ARRAYS; k++) {
        const char *a = array_of(m, k);
        if (!a) continue;
        memcpy(out + n, a + (size_t)v * arrays[k].size, arrays[k].size);
        n += arrays[k].size;
    }
    return n;
}

static uint32_t hash_bytes(const unsigned char *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i += 4) {                 // every array is a whole number of 4-byte words
        uint32_t w;
        memcpy(&w, p + i, 4);
        if (w == 0x80000000u) w = 0;                    // -0 finds 0 (the compare below still tells them apart)
        h = (h ^ w) * 16777619u;
        h ^= h >> 15;
    }
    return h;
}

// ---------- One mesh ----------

typedef struct {
    int      *from;                    // for each vertex of the piece, the corner it came from
    uint16_t *index;
    int       vertices, indices;
} Piece;

static bool close_piece(const Mesh *src, const Piece *p, Mesh *out) {
    memset(out, 0, sizeof *out);
    out->vertexCount = p->vertices;
    out->triangleCount = p->indices / 3;
    out->boneCount = src->boneCount;
    bool ok = (out->indices = MemAlloc((unsigned)((size_t)p->indices * sizeof *out->indices))) != NULL;
    if (ok) memcpy(out->indices, p->index, (size_t)p->indices * sizeof *out->indices);
    for (int k = 0; k < ARRAYS && ok; k++) {
        const char *a = array_of(src, k);
        if (!a) continue;
        size_t size = arrays[k].size;
        char *to = MemAlloc((unsigned)((size_t)p->vertices * size));
        set_array(out, k, to);
        ok = to != NULL;
        for (int v = 0; v < p->vertices && ok; v++) memcpy(to + (size_t)v * size, a + (size_t)p->from[v] * size, size);
    }
    return ok;
}

static void free_piece(Mesh *m) {
    if (m->indices) MemFree(m->indices);
    for (int k = 0; k < ARRAYS; k++) if (array_of(m, k)) MemFree(array_of(m, k));
}

Mesh *MeshWeld_Split(const Mesh *mesh, int max_vertices, int *count) {
    *count = 0;
    int corners = mesh->vertexCount - mesh->vertexCount % 3;
    if (mesh->indices || !mesh->vertices || corners < 3) return NULL;
    if (max_vertices > MESH_WELD_MAX) max_vertices = MESH_WELD_MAX;
    if (max_vertices < 3) return NULL;
    size_t slots = 256;
    while (slots < (size_t)max_vertices * 2) slots *= 2;
    int *table = malloc(slots * sizeof *table);         // vertex of the open piece + 1
    Piece p = { malloc((size_t)max_vertices * sizeof(int)), malloc((size_t)corners * sizeof(uint16_t)), 0, 0 };
    Mesh *out = NULL;
    int n = 0;
    bool ok = table && p.from && p.index;
    if (ok) memset(table, 0, slots * sizeof *table);
    for (int c = 0; c < corners && ok; c += 3) {
        if (p.vertices + 3 > max_vertices) {            // no room for a whole new triangle: the next piece
            Mesh *more = realloc(out, (size_t)(n + 1) * sizeof *more);
            ok = more != NULL;
            if (!ok) break;
            out = more;
            ok = close_piece(mesh, &p, &out[n++]);
            p.vertices = p.indices = 0;
            memset(table, 0, slots * sizeof *table);
        }
        for (int k = 0; k < 3; k++) {
            unsigned char a[VERTEX_MAX], b[VERTEX_MAX];
            size_t size = read_vertex(mesh, c + k, a);
            size_t at = hash_bytes(a, size) & (slots - 1);
            for (; table[at]; at = (at + 1) & (slots - 1)) {
                read_vertex(mesh, p.from[table[at] - 1], b);
                if (memcmp(a, b, size) == 0) break;
            }
            if (!table[at]) {
                p.from[p.vertices] = c + k;
                table[at] = ++p.vertices;
            }
            p.index[p.indices++] = (uint16_t)(table[at] - 1);
        }
    }
    if (ok && p.indices) {
        Mesh *more = realloc(out, (size_t)(n + 1) * sizeof *more);
        ok = more != NULL;
        if (ok) { out = more; ok = close_piece(mesh, &p, &out[n++]); }
    }
    free(table);
    free(p.from);
    free(p.index);
    if (!ok) {
        for (int i = 0; i < n; i++) free_piece(&out[i]);
        free(out);
        return NULL;
    }
    Mesh *result = MemAlloc((unsigned)((size_t)n * sizeof *result));     // raylib's allocator, as the rest of a model
    if (result) { memcpy(result, out, (size_t)n * sizeof *result); *count = n; }
    else for (int i = 0; i < n; i++) free_piece(&out[i]);
    free(out);
    return result;
}

// ---------- A model ----------

void MeshWeld_Model(Model *m) {
    if (!m->meshes || !m->meshMaterial || m->meshCount < 1) return;
    Mesh **pieces = calloc((size_t)m->meshCount, sizeof *pieces);
    int *counts = calloc((size_t)m->meshCount, sizeof *counts);
    int total = 0, before = m->meshCount;
    bool any = false;
    for (int i = 0; i < m->meshCount && pieces && counts; i++) {
        pieces[i] = MeshWeld_Split(&m->meshes[i], MESH_WELD_MAX, &counts[i]);
        any |= pieces[i] != NULL;
        total += pieces[i] ? counts[i] : 1;
    }
    Mesh *meshes = any ? MemAlloc((unsigned)((size_t)total * sizeof *meshes)) : NULL;
    int *materials = any ? MemAlloc((unsigned)((size_t)total * sizeof *materials)) : NULL;
    if (meshes && materials) {
        int n = 0;
        for (int i = 0; i < m->meshCount; i++) {
            if (!pieces[i]) {
                meshes[n] = m->meshes[i];
                materials[n++] = m->meshMaterial[i];
                continue;
            }
            for (int k = 0; k < counts[i]; k++) {
                meshes[n] = pieces[i][k];
                UploadMesh(&meshes[n], meshes[n].boneWeights != NULL);
                materials[n++] = m->meshMaterial[i];
            }
            UnloadMesh(m->meshes[i]);
        }
        MemFree(m->meshes);
        MemFree(m->meshMaterial);
        m->meshes = meshes;
        m->meshMaterial = materials;
        m->meshCount = n;
    } else {
        if (meshes) MemFree(meshes);
        if (materials) MemFree(materials);
        for (int i = 0; i < m->meshCount && pieces && counts; i++)
            for (int k = 0; k < counts[i]; k++) free_piece(&pieces[i][k]);
    }
    for (int i = 0; i < before && pieces; i++) if (pieces[i]) MemFree(pieces[i]);
    free(pieces);
    free(counts);
}
