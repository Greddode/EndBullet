// Tests for Voxel_SetUpFn (engine/src/world/voxel.c): the mesher asks the game which way is up,
// so ground on any side of a round world gets the top tile and the same light as flat ground.
#include "test.h"
#include "engine/voxel.h"
#include <stdbool.h>

// The mesher's own source, with the copy to the graphics card left out: tests have no card, and
// what matters is the vertices it makes.
#define UploadMesh(mesh, dynamic) ((void)(mesh))
#include "world/voxel.c"

#define MAT       1
#define SIDE_TILE 3
#define TOP_TILE  4

// Flat ground across the middle of a chunk, facing one axis (0 = x, 1 = y, 2 = z) either way
typedef struct { int axis; float sign; } Facing;

static float slab(float x, float y, float z, void *user, VoxelMaterial *mat) {
    const Facing *f = user;
    float along = f->axis == 0 ? x : f->axis == 1 ? y : z;
    *mat = MAT;
    return (8.25f - along) * f->sign;
}

static Facing facing;                                    // which way is up, for answer()
static Vector3 asked;                                    // where the mesher asked last
static Vector3 answer(Vector3 p) {
    asked = p;
    return (Vector3){ facing.axis == 0 ? facing.sign : 0, facing.axis == 1 ? facing.sign : 0, facing.axis == 2 ? facing.sign : 0 };
}

// Meshes the slab and reports its tile and light. False unless every vertex agrees.
static bool look(Facing ground, int *tile, float *light) {
    static Chunk c;
    Chunk_Init(&c, 0, 0, 0);
    Chunk_Fill(&c, slab, &ground);
    Chunk_Remesh(&c);
    bool ok = c.has_model && c.model.meshes[0].vertexCount > 0;
    if (ok) {
        const Mesh *m = &c.model.meshes[0];
        *tile = (int)m->texcoords[0]; *light = m->texcoords[1];
        for (int i = 1; i < m->vertexCount; i++)
            if ((int)m->texcoords[i * 2] != *tile || fabsf(m->texcoords[i * 2 + 1] - *light) > 1e-4f) ok = false;
    }
    Chunk_Free(&c);
    return ok;
}

TEST(no_function_means_plus_y) {
    int tile = 0; float light = 0;
    Voxel_SetUpFn(NULL);
    CHECK(look((Facing){ 1, 1 }, &tile, &light));
    CHECK_EQ_INT(tile, TOP_TILE);
    CHECK_NEAR(light, 0.35 + 0.65 * 0.8, 1e-5);
    CHECK(look((Facing){ 0, 1 }, &tile, &light));         // a wall
    CHECK_EQ_INT(tile, SIDE_TILE);
    CHECK_NEAR(light, 0.35 + 0.65 * 0.4, 1e-5);
}

TEST(plus_y_from_a_function_changes_nothing) {
    int tile = 0; float light = 0;
    facing = (Facing){ 1, 1 };
    Voxel_SetUpFn(answer);
    CHECK(look((Facing){ 0, 1 }, &tile, &light));
    CHECK_EQ_INT(tile, SIDE_TILE);
    CHECK_NEAR(light, 0.35 + 0.65 * 0.4, 1e-5);
    CHECK(look((Facing){ 2, 1 }, &tile, &light));
    CHECK_NEAR(light, 0.35 + 0.65 * 0.3, 1e-5);
}

TEST(ground_looks_the_same_on_every_side) {
    Voxel_SetUpFn(answer);
    for (int axis = 0; axis < 3; axis++)
        for (int s = -1; s <= 1; s += 2) {
            int tile = 0; float light = 0;
            facing = (Facing){ axis, (float)s };
            CHECK(look(facing, &tile, &light));
            CHECK_EQ_INT(tile, TOP_TILE);
            CHECK_NEAR(light, 0.35 + 0.65 * 0.8, 1e-5);
        }
}

TEST(asks_at_the_chunk_centre) {
    static Chunk c;
    Voxel_SetUpFn(answer);
    Chunk_Init(&c, -2, 3, 10);
    Chunk_Remesh(&c);
    CHECK_NEAR(asked.x, -2 * CHUNK_N + CHUNK_N * 0.5, 1e-6);
    CHECK_NEAR(asked.y, 3 * CHUNK_N + CHUNK_N * 0.5, 1e-6);
    CHECK_NEAR(asked.z, 10 * CHUNK_N + CHUNK_N * 0.5, 1e-6);
    Chunk_Free(&c);
}

int main(void) {
    Voxel_SetTiles(MAT, SIDE_TILE, TOP_TILE);
    RUN(no_function_means_plus_y);
    RUN(plus_y_from_a_function_changes_nothing);
    RUN(ground_looks_the_same_on_every_side);
    RUN(asks_at_the_chunk_centre);
    Voxel_SetUpFn(NULL);
    return TEST_RESULT();
}
