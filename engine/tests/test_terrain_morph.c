// Terrain geomorphing: the height change that carries a fine vertex onto the next coarser level's surface.
// No window needed.
#include "test.h"
#include "engine/terrain.h"
#include "world/terrain_internal.h"
#include <math.h>

// a tile's first sample is (0, 0): the terrain's first tile
static float dy(const Terrain *t, int ix, int iz, int step) { return terrain_morph_dy(t, 0, 0, ix, iz, step); }

TEST(vertices_of_the_coarse_grid_do_not_move) {
    Terrain *t = Terrain_Create(64, 1);
    for (int z = 0; z <= 64; z++)
        for (int x = 0; x <= 64; x++) Terrain_SetSample(t, x, z, sinf(x * 0.7f) * 3.0f + cosf(z * 1.3f) * 2.0f);
    for (int step = 1; step <= 4; step *= 2)
        for (int z = 0; z <= 32; z += step * 2)
            for (int x = 0; x <= 32; x += step * 2) CHECK_NEAR(dy(t, x, z, step), 0, 0);
    Terrain_Free(t);
}

TEST(a_flat_or_sloped_surface_does_not_morph) {
    Terrain *t = Terrain_Create(64, 1);
    for (int z = 0; z <= 64; z++)
        for (int x = 0; x <= 64; x++) Terrain_SetSample(t, x, z, 5.0f + 0.25f * x - 0.5f * z);     // a plane
    for (int step = 1; step <= 4; step *= 2)
        for (int z = 0; z <= 32; z += step)
            for (int x = 0; x <= 32; x += step) CHECK_NEAR(dy(t, x, z, step), 0, 1e-4);
    Terrain_Free(t);
}

TEST(a_midpoint_moves_to_the_average_of_its_neighbours) {
    Terrain *t = Terrain_Create(64, 1);
    for (int z = 0; z <= 64; z++)
        for (int x = 0; x <= 64; x++) Terrain_SetSample(t, x, z, 0);
    Terrain_SetSample(t, 1, 0, 4.0f);                 // a spike between the coarse samples (0, 0) and (2, 0), both 0
    CHECK_NEAR(dy(t, 1, 0, 1), -4.0, 1e-5);           // it is pulled down onto the coarse edge (height 0)
    Terrain_SetSample(t, 0, 0, 2.0f);                 // an edge from 2 to 0: the midpoint of the coarse surface is 1
    CHECK_NEAR(dy(t, 1, 0, 1), 1.0 - 4.0, 1e-5);
    // Along a coarse cell's diagonal (from (2, 0) to (0, 2) here) the surface is that line
    Terrain_SetSample(t, 0, 2, 4.0f);
    Terrain_SetSample(t, 2, 0, 0.0f);
    Terrain_SetSample(t, 1, 1, 7.0f);
    CHECK_NEAR(dy(t, 1, 1, 1), 2.0 - 7.0, 1e-5);      // (c + b) / 2 = (0 + 4) / 2
    Terrain_Free(t);
}

TEST(the_coarsest_level_has_nothing_to_morph_to) {
    Terrain *t = Terrain_Create(64, 1);
    for (int z = 0; z <= 64; z++)
        for (int x = 0; x <= 64; x++) Terrain_SetSample(t, x, z, (float)((x * 7 + z * 13) % 5));
    for (int z = 0; z <= 32; z += 8)
        for (int x = 0; x <= 32; x += 8) CHECK_NEAR(dy(t, x, z, 8), 0, 0);
    Terrain_Free(t);
}

int main(void) {
    RUN(vertices_of_the_coarse_grid_do_not_move);
    RUN(a_flat_or_sloped_surface_does_not_morph);
    RUN(a_midpoint_moves_to_the_average_of_its_neighbours);
    RUN(the_coarsest_level_has_nothing_to_morph_to);
    return TEST_RESULT();
}
