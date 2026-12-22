// Tests for voxel undo (engine/src/world/chunkmap_undo.c): a stroke's changes kept as per-voxel
// deltas, undone and redone, with the edit map left exactly as it was.
#include "test.h"
#include "engine/chunkmap.h"

// The generator: solid below y = 5, material 1
static float ground(float x, float y, float z, void *user, VoxelMaterial *mat) {
    (void)x; (void)z; (void)user;
    *mat = 1;
    return y - 5.0f;
}

static ChunkMap m;

static void fresh(void) {
    ChunkMap_Free(&m);
    ChunkMap_Init(&m, ground, NULL, NULL, 0, 0, -2, 2);
}

static float density_at(int x, int y, int z) { float d; ChunkMap_GetVoxel(&m, x, y, z, &d, NULL); return d; }
static VoxelMaterial mat_at(int x, int y, int z) { VoxelMaterial v; ChunkMap_GetVoxel(&m, x, y, z, NULL, &v); return v; }

TEST(stroke_round_trip) {
    fresh();
    ChunkMap_BeginEdit(&m);
    ChunkMap_SetVoxel(&m, 1, 2, 3, 0.5f, 7);
    ChunkMap_SetVoxel(&m, 1, 2, 3, 0.25f, 8);          // same voxel again: one change
    ChunkMap_SetVoxel(&m, -4, 0, 9, -1.0f, 2);
    VoxelUndo *u = ChunkMap_EndEdit(&m);
    CHECK(u != NULL);
    CHECK_EQ_INT(VoxelUndo_Count(u), 2);
    CHECK(VoxelUndo_Bytes(u) > 0);
    ChunkMap_Undo(&m, u);
    CHECK_EQ_INT(ChunkMap_EditCount(&m), 0);           // back to the generator: no edits
    CHECK_NEAR(density_at(1, 2, 3), VOXEL_AIR, 1e-6);     // the generator's, clamped
    CHECK_EQ_INT(mat_at(1, 2, 3), 1);
    ChunkMap_Redo(&m, u);
    CHECK_EQ_INT(ChunkMap_EditCount(&m), 2);
    CHECK_NEAR(density_at(1, 2, 3), 0.25, 1e-6);
    CHECK_EQ_INT(mat_at(1, 2, 3), 8);
    CHECK_NEAR(density_at(-4, 0, 9), -1.0, 1e-6);
    VoxelUndo_Free(u);
}

TEST(earlier_edit_comes_back) {
    fresh();
    ChunkMap_SetVoxel(&m, 0, 0, 0, 0.45f, 3);          // before the stroke, not recorded
    ChunkMap_BeginEdit(&m);
    ChunkMap_SetVoxel(&m, 0, 0, 0, -0.5f, 4);
    VoxelUndo *u = ChunkMap_EndEdit(&m);
    ChunkMap_Undo(&m, u);
    CHECK_EQ_INT(ChunkMap_EditCount(&m), 1);
    CHECK_NEAR(density_at(0, 0, 0), 0.45, 1e-6);
    CHECK_EQ_INT(mat_at(0, 0, 0), 3);
    VoxelUndo_Free(u);
}

TEST(no_change_gives_null) {
    fresh();
    ChunkMap_BeginEdit(&m);
    CHECK(ChunkMap_EndEdit(&m) == NULL);
    ChunkMap_SetVoxel(&m, 2, 2, 2, 0.5f, 1);
    ChunkMap_BeginEdit(&m);
    ChunkMap_SetVoxel(&m, 2, 2, 2, -0.5f, 1);
    ChunkMap_SetVoxel(&m, 2, 2, 2, 0.5f, 1);           // and back
    CHECK(ChunkMap_EndEdit(&m) == NULL);
    CHECK(ChunkMap_EndEdit(&m) == NULL);               // none open
}

TEST(undo_is_not_recorded) {
    fresh();
    ChunkMap_BeginEdit(&m);
    ChunkMap_SetVoxel(&m, 5, 5, 5, 0.5f, 2);
    VoxelUndo *u = ChunkMap_EndEdit(&m);
    ChunkMap_BeginEdit(&m);
    ChunkMap_Undo(&m, u);
    CHECK(ChunkMap_EndEdit(&m) == NULL);
    VoxelUndo_Free(u);
}

// Many edits, so removals shift colliding table slots: every earlier edit must still be found
TEST(removing_many_keeps_the_rest) {
    fresh();
    for (int i = 0; i < 3000; i++) ChunkMap_SetVoxel(&m, i % 40, i / 40, 1, 0.5f, 9);
    ChunkMap_BeginEdit(&m);
    for (int i = 0; i < 70000; i++) ChunkMap_SetVoxel(&m, i % 300, i / 300, 2 + (i % 3), -0.25f, 6);
    VoxelUndo *u = ChunkMap_EndEdit(&m);
    CHECK_EQ_INT(VoxelUndo_Count(u), 70000);
    ChunkMap_Undo(&m, u);
    CHECK_EQ_INT(ChunkMap_EditCount(&m), 3000);
    int missing = 0;
    for (int i = 0; i < 3000; i++) if (mat_at(i % 40, i / 40, 1) != 9) missing++;
    CHECK_EQ_INT(missing, 0);
    int left = 0;
    for (int i = 0; i < 70000; i++) if (mat_at(i % 300, i / 300, 2 + (i % 3)) != 1) left++;
    CHECK_EQ_INT(left, 0);
    ChunkMap_Redo(&m, u);
    CHECK_EQ_INT(ChunkMap_EditCount(&m), 73000);
    VoxelUndo_Free(u);
}

// A loaded chunk gets the generator's value back (the chunk is uniform, so loading it
// builds no mesh and needs no GPU)
TEST(loaded_chunk_reverts) {
    ChunkMap_Free(&m);
    ChunkMap_Init(&m, ground, NULL, NULL, 0, 0, 1, 1);
    ChunkMap_Update(&m, 4, 20, 4);
    Chunk *c = ChunkMap_Get(&m, 0, 1, 0);
    CHECK(c != NULL);
    if (!c) return;
    float d; VoxelMaterial v;
    ChunkMap_BeginEdit(&m);
    ChunkMap_SetVoxel(&m, 3, 20, 3, VOXEL_AIR, 5);
    VoxelUndo *u = ChunkMap_EndEdit(&m);
    Chunk_GetVoxel(c, 3, 20, 3, &d, &v);
    CHECK_NEAR(d, VOXEL_AIR, 1e-6); CHECK_EQ_INT(v, 5);
    ChunkMap_Undo(&m, u);
    Chunk_GetVoxel(c, 3, 20, 3, &d, &v);
    CHECK_NEAR(d, VOXEL_SOLID, 1e-6); CHECK_EQ_INT(v, 1);
    ChunkMap_Redo(&m, u);
    Chunk_GetVoxel(c, 3, 20, 3, &d, &v);
    CHECK_NEAR(d, VOXEL_AIR, 1e-6);
    VoxelUndo_Free(u);
}

int main(void) {
    RUN(stroke_round_trip);
    RUN(earlier_edit_comes_back);
    RUN(no_change_gives_null);
    RUN(undo_is_not_recorded);
    RUN(removing_many_keeps_the_rest);
    RUN(loaded_chunk_reverts);
    ChunkMap_Free(&m);
    return TEST_RESULT();
}
