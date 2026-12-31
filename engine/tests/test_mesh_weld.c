// Meshes with a vertex for every corner, welded and cut into pieces
#include "assets/mesh_weld.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failed;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

// n x n squares, two triangles each, a vertex per corner
static Mesh grid(int n) {
    Mesh m = { 0 };
    m.triangleCount = n * n * 2;
    m.vertexCount = m.triangleCount * 3;
    m.vertices = MemAlloc((unsigned)m.vertexCount * 12);
    m.texcoords = MemAlloc((unsigned)m.vertexCount * 8);
    m.normals = MemAlloc((unsigned)m.vertexCount * 12);
    static const int cx[6] = { 0, 1, 1, 0, 1, 0 }, cy[6] = { 0, 0, 1, 0, 1, 1 };
    int v = 0;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
            for (int k = 0; k < 6; k++, v++) {
                m.vertices[v * 3] = (float)(x + cx[k]);
                m.vertices[v * 3 + 2] = (float)(y + cy[k]);
                m.normals[v * 3 + 1] = 1;
                m.texcoords[v * 2] = (float)(x + cx[k]) / (float)n;
                m.texcoords[v * 2 + 1] = (float)(y + cy[k]) / (float)n;
            }
    return m;
}

static void check_same(const Mesh *src, const Mesh *pieces, int count, int max) {
    int corner = 0, wrong = 0;
    for (int i = 0; i < count; i++) {
        CHECK(pieces[i].vertexCount <= max);
        for (int k = 0; k < pieces[i].triangleCount * 3; k++, corner++) {
            int v = pieces[i].indices[k];
            wrong += v >= pieces[i].vertexCount || memcmp(pieces[i].vertices + v * 3, src->vertices + corner * 3, 12) ||
                     memcmp(pieces[i].texcoords + v * 2, src->texcoords + corner * 2, 8) || memcmp(pieces[i].normals + v * 3, src->normals + corner * 3, 12);
        }
    }
    CHECK(corner == src->vertexCount);
    CHECK(wrong == 0);
}

int main(void) {
    int count = 0;
    Mesh m = grid(10);
    Mesh *p = MeshWeld_Split(&m, MESH_WELD_MAX, &count);
    CHECK(p && count == 1 && p[0].vertexCount == 11 * 11);
    if (p) { check_same(&m, p, count, MESH_WELD_MAX); for (int i = 0; i < count; i++) UnloadMesh(p[i]); MemFree(p); }

    p = MeshWeld_Split(&m, 50, &count);                 // cut up
    CHECK(p && count > 2);
    if (p) { check_same(&m, p, count, 50); for (int i = 0; i < count; i++) UnloadMesh(p[i]); MemFree(p); }

    m.normals[3] = 1;                                   // one corner that differs keeps its own vertex
    p = MeshWeld_Split(&m, MESH_WELD_MAX, &count);
    CHECK(p && count == 1 && p[0].vertexCount == 11 * 11 + 1);
    if (p) { UnloadMesh(p[0]); MemFree(p); }

    m.indices = MemAlloc(6);                            // has indices: left alone
    CHECK(!MeshWeld_Split(&m, MESH_WELD_MAX, &count) && count == 0);
    UnloadMesh(m);

    m = grid(300);                                      // 90,601 different vertices
    p = MeshWeld_Split(&m, MESH_WELD_MAX, &count);
    CHECK(p && count == 2);
    if (p) { check_same(&m, p, count, MESH_WELD_MAX); for (int i = 0; i < count; i++) UnloadMesh(p[i]); MemFree(p); }
    UnloadMesh(m);

    printf("test_mesh_weld: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
