// Tests for far-away chunk meshes (engine/src/world/voxel.c, chunkmap.c): coarser levels use fewer
// triangles, stay on the same surface, and are given to chunks by their distance.
#include "test.h"
#include "engine/chunkmap.h"

// The mesher's own source, with the copy to the graphics card left out: tests have no card.
#define UploadMesh(mesh, dynamic) ((void)(mesh))
#include "world/voxel.c"

#define STONE 1

// Rolling ground, so there is something to simplify
static float hills(float x, float y, float z, void *user, VoxelMaterial *mat) {
    (void)user;
    *mat = STONE;
    return 8.3f + 2.5f * sinf(x * 0.45f) * cosf(z * 0.4f) - y;
}

static float flat(float x, float y, float z, void *user, VoxelMaterial *mat) {
    (void)x; (void)z; (void)user;
    *mat = STONE;
    return 8.4f - y;
}

static int vertices_at(DensityFn fn, int lod, float *lowest, float *highest) {
    static Chunk c;
    Chunk_Init(&c, 0, 0, 0);
    Chunk_Fill(&c, fn, NULL);
    c.lod = lod;
    Chunk_Remesh(&c);
    int n = c.has_model ? c.model.meshes[0].vertexCount : 0;
    *lowest = 1e9f; *highest = -1e9f;
    for (int i = 0; i < n; i++) {
        float y = c.model.meshes[0].vertices[i * 3 + 1];
        if (y < *lowest) *lowest = y;
        if (y > *highest) *highest = y;
    }
    Chunk_Free(&c);
    return n;
}

TEST(coarser_levels_use_fewer_triangles) {
    float lo, hi;
    int v0 = vertices_at(hills, 0, &lo, &hi);
    int v1 = vertices_at(hills, 1, &lo, &hi);
    int v2 = vertices_at(hills, 2, &lo, &hi);
    int v3 = vertices_at(hills, 3, &lo, &hi);
    CHECK(v0 > 0);
    CHECK(v1 < v0 / 2);                 // about a quarter, plus the skirt
    CHECK(v2 < v1);
    CHECK(v3 < v2);
}

TEST(flat_ground_stays_where_it_was) {
    // Coarse levels sample the ground every few metres, so the surface can sit up to one of their cells off
    float lo0, hi0, lo2, hi2;
    vertices_at(flat, 0, &lo0, &hi0);
    vertices_at(flat, 2, &lo2, &hi2);
    CHECK(fabsf(hi2 - hi0) <= 4.0f);   // level 2 cells are 4 m wide
    CHECK(lo2 < hi2 - 0.5f);            // and the skirt hangs below it at the chunk's edges
}

TEST(chunks_take_a_level_from_their_distance) {
    ChunkMap m;
    ChunkMap_Init(&m, hills, NULL, NULL, 6, 1, -1, 1);
    ChunkMap_SetLod(&m, 2, 4, 0);
    for (int i = 0; i < 400; i++) ChunkMap_Update(&m, 8, 8, 8);
    CHECK_EQ_INT(ChunkMap_Get(&m, 0, 0, 0)->lod, 0);
    CHECK_EQ_INT(ChunkMap_Get(&m, 1, 0, 0)->lod, 0);
    CHECK_EQ_INT(ChunkMap_Get(&m, 3, 0, 0)->lod, 1);
    CHECK_EQ_INT(ChunkMap_Get(&m, 5, 0, 0)->lod, 2);
    for (int k = 0; k < m.count; k++) CHECK(!m.slots[k]->dirty);
    for (int i = 0; i < 400; i++) ChunkMap_Update(&m, 8 + 16 * 5, 8, 8);     // walk 5 chunks east
    CHECK_EQ_INT(ChunkMap_Get(&m, 5, 0, 0)->lod, 0);
    CHECK_EQ_INT(ChunkMap_Get(&m, 0, 0, 0)->lod, 2);
    ChunkMap_SetLod(&m, 0, 0, 0);
    for (int i = 0; i < 400; i++) ChunkMap_Update(&m, 8 + 16 * 5, 8, 8);
    CHECK_EQ_INT(ChunkMap_Get(&m, 0, 0, 0)->lod, 0);
    ChunkMap_Free(&m);
}

int main(void) {
    Voxel_SetMaterial(STONE, (Color){ 100, 100, 100, 255 }, (Color){ 90, 160, 70, 255 });
    RUN(coarser_levels_use_fewer_triangles);
    RUN(flat_ground_stays_where_it_was);
    RUN(chunks_take_a_level_from_their_distance);
    return TEST_RESULT();
}
