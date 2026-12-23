// Tests for building chunks in the background and for the chunk limit (engine/src/world/chunkmap.c).
#include "test.h"
#include "engine/chunkmap.h"
#include "engine/jobs.h"
#include <stdatomic.h>
#include <string.h>
#include <time.h>

// The mesher's own source, with the copy to the graphics card left out: tests have no card.
#define UploadMesh(mesh, dynamic) ((void)(mesh))
#include "world/voxel.c"

static atomic_int fills;
static float ground(float x, float y, float z, void *user, VoxelMaterial *mat) {
    (void)user;
    atomic_fetch_add(&fills, 1);
    *mat = 1;
    return 6.0f + 3.0f * sinf(x * 0.2f) * cosf(z * 0.2f) - y;       // hills
}

static void run(ChunkMap *m, float x, float y, float z, int frames) {
    for (int i = 0; i < frames; i++) { ChunkMap_Update(m, x, y, z); }
}

// Update until nothing changes any more: no chunk loads or meshes for a while and no job is in flight
static void settle(ChunkMap *m, float x, float y, float z) {
    int quiet = 0, last = -1;
    for (int i = 0; i < 20000 && quiet < 300; i++) {
        ChunkMap_Update(m, x, y, z);
        if (m->jobs) { struct timespec t = { 0, 100000 }; nanosleep(&t, NULL); }   // let the workers work
        int dirty = 0;
        for (int k = 0; k < m->count; k++) dirty += m->slots[k]->dirty;
        int state = m->count * 4 + dirty;
        quiet = (state == last && !ChunkMap_PendingJobs(m) && !dirty) ? quiet + 1 : 0;
        last = state;
    }
}

TEST(background_gives_the_same_chunks_as_the_main_thread) {
    ChunkMap a, b;
    ChunkMap_Init(&a, ground, NULL, NULL, 3, 1, -2, 3);
    ChunkMap_Init(&b, ground, NULL, NULL, 3, 1, -2, 3);
    ChunkMap_SetBackground(&b, true);
    settle(&a, 8, 8, 8);
    settle(&b, 8, 8, 8);
    CHECK_EQ_INT(a.count, b.count);
    CHECK(a.count > 10);
    int same = 0;
    for (int i = 0; i < a.count; i++) {
        Chunk *p = a.slots[i], *q = ChunkMap_Get(&b, p->cx, p->cy, p->cz);
        CHECK(q != NULL);
        if (!q) continue;
        same += memcmp(p->density, q->density, sizeof p->density) == 0 && memcmp(p->material, q->material, sizeof p->material) == 0;
        CHECK_EQ_INT(p->has_model, q->has_model);               // meshed too
        if (p->has_model && q->has_model) CHECK_EQ_INT(p->model.meshes[0].vertexCount, q->model.meshes[0].vertexCount);
    }
    CHECK_EQ_INT(same, a.count);
    ChunkMap_Free(&a);
    ChunkMap_Free(&b);
}

TEST(background_edits_and_unloading) {
    ChunkMap m;
    ChunkMap_Init(&m, ground, NULL, NULL, 2, 1, -2, 3);
    ChunkMap_SetBackground(&m, true);
    settle(&m, 8, 8, 8);
    CHECK(ChunkMap_SetVoxel(&m, 3, 5, 3, VOXEL_AIR, 7));
    float d = 0; VoxelMaterial v = 0;
    ChunkMap_GetVoxel(&m, 3, 5, 3, &d, &v);
    CHECK_NEAR(d, VOXEL_AIR, 1e-6);
    settle(&m, 8, 8, 8);                                        // the edited chunk is meshed again
    Chunk *c = ChunkMap_Get(&m, 0, 0, 0);
    CHECK(c && !c->dirty);
    settle(&m, 16.0f * 30, 8, 8);                               // walk far away: old chunks go, new ones come
    CHECK(ChunkMap_Get(&m, 0, 0, 0) == NULL);
    CHECK(ChunkMap_Get(&m, 30, 0, 0) != NULL);
    settle(&m, 8, 8, 8);                                        // and back: the edit is still there
    float d2 = 0;
    ChunkMap_GetVoxel(&m, 3, 5, 3, &d2, &v);
    CHECK_NEAR(d2, VOXEL_AIR, 1e-6);
    Chunk *back = ChunkMap_Get(&m, 0, 0, 0);
    CHECK(back != NULL);
    float inside = 0;
    CHECK(back && Chunk_GetVoxel(back, 3, 5, 3, &inside, &v) && inside == VOXEL_AIR);
    ChunkMap_Free(&m);
}

TEST(the_limit_can_be_raised_and_lowered) {
    ChunkMap m;
    ChunkMap_Init(&m, ground, NULL, NULL, 0, 0, -50, 50);
    ChunkMap_SetBall(&m, 8);                                    // about 2100 chunks: more than the old limit of 1024
    settle(&m, 8, 8, 8);
    CHECK(m.count > 1024);
    ChunkMap_Free(&m);
    ChunkMap_Init(&m, ground, NULL, NULL, 0, 0, -50, 50);
    ChunkMap_SetBall(&m, 8);
    ChunkMap_SetLimit(&m, 100);
    settle(&m, 8, 8, 8);
    CHECK_EQ_INT(m.count, 100);
    ChunkMap_Free(&m);
}

int main(void) {
    Voxel_SetMaterial(1, (Color){ 100, 100, 100, 255 }, (Color){ 90, 160, 70, 255 });
    RUN(the_limit_can_be_raised_and_lowered);
    Jobs_Init(2);
    RUN(background_gives_the_same_chunks_as_the_main_thread);
    RUN(background_edits_and_unloading);
    Jobs_Shutdown();
    (void)run;
    return TEST_RESULT();
}
