// Tests for ChunkMap_SetBall (engine/src/world/chunkmap.c): chunks load in a ball around the
// player, nearest first, and unload when they fall outside it.
#include "test.h"
#include "engine/chunkmap.h"

// The mesher's own source, with the copy to the graphics card left out: tests have no card.
#define UploadMesh(mesh, dynamic) ((void)(mesh))
#include "world/voxel.c"

static float ground(float x, float y, float z, void *user, VoxelMaterial *mat) {
    (void)x; (void)z; (void)user;
    *mat = 1;
    return y;
}

// Frames until nothing more loads (one chunk loads per frame)
static void settle(ChunkMap *m, float x, float y, float z) {
    for (int i = 0; i < 400; i++) ChunkMap_Update(m, x, y, z);
}

static bool loaded(ChunkMap *m, int cx, int cy, int cz) { return ChunkMap_Get(m, cx, cy, cz) != NULL; }

TEST(loads_a_ball) {
    ChunkMap m;
    ChunkMap_Init(&m, ground, NULL, NULL, 0, 0, -100, 100);
    ChunkMap_SetBall(&m, 2);
    settle(&m, 8, 8, 8);                                  // inside chunk (0,0,0)
    int expected = 0;
    for (int z = -2; z <= 2; z++) for (int y = -2; y <= 2; y++) for (int x = -2; x <= 2; x++)
        if (x*x + y*y + z*z <= 4) { expected++; CHECK(loaded(&m, x, y, z)); }
    CHECK_EQ_INT(m.count, expected);
    CHECK(!loaded(&m, 2, 1, 0));                          // outside the ball
    CHECK(!loaded(&m, 0, 3, 0));
    ChunkMap_Free(&m);
}

TEST(unloads_behind_and_keeps_the_height_limit) {
    ChunkMap m;
    ChunkMap_Init(&m, ground, NULL, NULL, 0, 0, 0, 1);    // only chunk rows 0 and 1 exist
    ChunkMap_SetBall(&m, 3);
    settle(&m, 8, 8, 8);
    for (int i = 0; i < m.count; i++) CHECK(m.slots[i]->cy >= 0 && m.slots[i]->cy <= 1);
    CHECK(loaded(&m, 0, 1, 0));
    CHECK(!loaded(&m, 0, -1, 0));
    settle(&m, 16.0f * 20 + 8, 8, 8);                     // walk far away
    CHECK(!loaded(&m, 0, 0, 0));
    CHECK(loaded(&m, 20, 0, 0));
    ChunkMap_Free(&m);
}

TEST(radius_zero_is_the_cylinder_again) {
    ChunkMap m;
    ChunkMap_Init(&m, ground, NULL, NULL, 1, 0, -5, 5);
    ChunkMap_SetBall(&m, 3);
    ChunkMap_SetBall(&m, 0);
    settle(&m, 8, 8, 8);
    CHECK(!m.ball);
    CHECK(!loaded(&m, 0, 1, 0));                          // vradius 0: one row only
    CHECK(loaded(&m, 1, 0, 0));
    ChunkMap_Free(&m);
}

int main(void) {
    RUN(loads_a_ball);
    RUN(unloads_behind_and_keeps_the_height_limit);
    RUN(radius_zero_is_the_cylinder_again);
    return TEST_RESULT();
}
