// Simpler copies of meshes: fewer triangles, same outline and texture seams, nothing turned inside out
#include "assets/mesh_simplify.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int checks, failed;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

// A sphere of 'rings' x 'segs' with a seam (its first and last column are separate vertices, as a UV seam makes them)
static Mesh sphere(int rings, int segs) {
    Mesh m = { 0 };
    int cols = segs + 1;
    m.vertexCount = (rings + 1) * cols;
    m.triangleCount = rings * segs * 2;
    m.vertices = MemAlloc((unsigned)m.vertexCount * 12);
    m.normals = MemAlloc((unsigned)m.vertexCount * 12);
    m.texcoords = MemAlloc((unsigned)m.vertexCount * 8);
    m.indices = MemAlloc((unsigned)m.triangleCount * 6);
    for (int r = 0; r <= rings; r++)
        for (int s = 0; s <= segs; s++) {
            int v = r * cols + s;
            float a = 3.14159265f * (float)r / (float)rings, b = 6.2831853f * (float)s / (float)segs;
            float x = sinf(a) * cosf(b), y = cosf(a), z = sinf(a) * sinf(b);
            m.vertices[v * 3] = x * 2; m.vertices[v * 3 + 1] = y * 2; m.vertices[v * 3 + 2] = z * 2;
            m.normals[v * 3] = x; m.normals[v * 3 + 1] = y; m.normals[v * 3 + 2] = z;
            m.texcoords[v * 2] = (float)s / (float)segs; m.texcoords[v * 2 + 1] = (float)r / (float)rings;
        }
    int n = 0;
    for (int r = 0; r < rings; r++)
        for (int s = 0; s < segs; s++) {
            int a = r * cols + s, b = a + 1, c = a + cols, d = c + 1;
            m.indices[n++] = (unsigned short)a; m.indices[n++] = (unsigned short)c; m.indices[n++] = (unsigned short)b;
            m.indices[n++] = (unsigned short)b; m.indices[n++] = (unsigned short)c; m.indices[n++] = (unsigned short)d;
        }
    return m;
}

// A flat n x n sheet with a bump, so some of it is worth keeping
static Mesh sheet(int n) {
    Mesh m = { 0 };
    m.vertexCount = (n + 1) * (n + 1);
    m.triangleCount = n * n * 2;
    m.vertices = MemAlloc((unsigned)m.vertexCount * 12);
    m.normals = MemAlloc((unsigned)m.vertexCount * 12);
    m.texcoords = MemAlloc((unsigned)m.vertexCount * 8);
    m.indices = MemAlloc((unsigned)m.triangleCount * 6);
    for (int y = 0; y <= n; y++)
        for (int x = 0; x <= n; x++) {
            int v = y * (n + 1) + x;
            m.vertices[v * 3] = (float)x; m.vertices[v * 3 + 2] = (float)y;
            m.vertices[v * 3 + 1] = (x > n / 3 && x < n / 2 && y > n / 3 && y < n / 2) ? 2.0f : 0;
            m.normals[v * 3 + 1] = 1;
            m.texcoords[v * 2] = (float)x / (float)n; m.texcoords[v * 2 + 1] = (float)y / (float)n;
        }
    int k = 0;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            int a = y * (n + 1) + x, b = a + 1, c = a + n + 1, d = c + 1;
            m.indices[k++] = (unsigned short)a; m.indices[k++] = (unsigned short)c; m.indices[k++] = (unsigned short)b;
            m.indices[k++] = (unsigned short)b; m.indices[k++] = (unsigned short)c; m.indices[k++] = (unsigned short)d;
        }
    return m;
}

static bool has_vertex(const Mesh *m, float x, float y, float z) {
    for (int v = 0; v < m->vertexCount; v++)
        if (m->vertices[v * 3] == x && m->vertices[v * 3 + 1] == y && m->vertices[v * 3 + 2] == z) return true;
    return false;
}

int main(void) {
    Mesh s = sphere(24, 32), o = { 0 };
    CHECK(MeshSimplify(&s, 0.25f, &o));
    CHECK(o.triangleCount <= s.triangleCount / 2 && o.triangleCount >= 4);
    printf("sphere: %d -> %d triangles\n", s.triangleCount, o.triangleCount);
    int bad = 0, outward = 0, wrong_attr = 0;
    for (int i = 0; i < o.triangleCount * 3; i++) bad += o.indices[i] >= o.vertexCount;
    for (int t = 0; t < o.triangleCount; t++) {                 // the surface still faces out: the winding agrees with the normals
        const float *p[3]; float cx = 0, cy = 0, cz = 0;
        for (int k = 0; k < 3; k++) { p[k] = o.vertices + o.indices[t * 3 + k] * 3; cx += p[k][0]; cy += p[k][1]; cz += p[k][2]; }
        float ux = p[1][0] - p[0][0], uy = p[1][1] - p[0][1], uz = p[1][2] - p[0][2], vx = p[2][0] - p[0][0], vy = p[2][1] - p[0][1], vz = p[2][2] - p[0][2];
        float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
                outward += (nx * cx + ny * cy + nz * cz) > 1e-4f;      // (slivers at the poles are rounding)
    }
    for (int v = 0; v < o.vertexCount; v++) {                   // every vertex is one of the original ones, with its own normal and uv
        bool found = false;
        for (int u = 0; u < s.vertexCount && !found; u++)
            found = !memcmp(o.vertices + v * 3, s.vertices + u * 3, 12) && !memcmp(o.normals + v * 3, s.normals + u * 3, 12) &&
                    !memcmp(o.texcoords + v * 2, s.texcoords + u * 2, 8);
        wrong_attr += !found;
    }
    CHECK(bad == 0);
    
    // (this winding faces the way the original's does, which is 'inward' by this test's sign)
    CHECK(outward == 0);
    CHECK(wrong_attr == 0);
    // The seam (first and last column share positions, not uvs) keeps both sides: uv.x == 0 and == 1 still appear
    bool left = false, right = false;
    for (int v = 0; v < o.vertexCount; v++) { left |= o.texcoords[v * 2] == 0; right |= o.texcoords[v * 2] == 1; }
    CHECK(left && right);
    UnloadMesh(o); UnloadMesh(s);

    Mesh sh = sheet(40);
    CHECK(MeshSimplify(&sh, 0.1f, &o));
    printf("sheet: %d -> %d triangles\n", sh.triangleCount, o.triangleCount);
    CHECK(o.triangleCount < sh.triangleCount / 4);
    CHECK(has_vertex(&o, 0, 0, 0) && has_vertex(&o, 40, 0, 0) && has_vertex(&o, 0, 0, 40) && has_vertex(&o, 40, 0, 40));   // the corners
    float lo = 1e9f, hi = -1e9f;
    for (int v = 0; v < o.vertexCount; v++) { float y = o.vertices[v * 3 + 1]; if (y < lo) lo = y; if (y > hi) hi = y; }
    CHECK(lo == 0 && hi == 2);                                  // the bump is still there
    UnloadMesh(o);


    Mesh big = sphere(180, 360);                                // 129,600 triangles in one piece: the time is printed, not checked
    clock_t t0 = clock();
    CHECK(MeshSimplify(&big, 0.25f, &o));
    printf("big sphere: %d -> %d triangles in %.0f ms\n", big.triangleCount, o.triangleCount, (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC);
    CHECK(o.triangleCount < big.triangleCount / 3);
    UnloadMesh(o); UnloadMesh(big);
    Mesh tiny = sheet(1);
    CHECK(!MeshSimplify(&tiny, 0.5f, &o));                      // nothing to take from two triangles
    Mesh copy = MeshSimplify_Copy(&sh);
    CHECK(copy.vertexCount == sh.vertexCount && !memcmp(copy.indices, sh.indices, (size_t)sh.triangleCount * 6));
    UnloadMesh(copy); UnloadMesh(tiny); UnloadMesh(sh);
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
