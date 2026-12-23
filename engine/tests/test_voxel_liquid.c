// Tests for the liquid surface (engine/src/world/voxel.c): smooth, level at the same height above
// the liquid whichever way is up, and only where liquid meets air.
#include "test.h"
#include "engine/voxel.h"
#include <stdbool.h>

// The mesher's own source, with the copy to the graphics card left out: tests have no card.
#define UploadMesh(mesh, dynamic) ((void)(mesh))
#include "world/voxel.c"

#define STONE 1
#define WATER 2

// Water up to and including sample 8 along one axis (0 = x, 1 = y, 2 = z), stone from 0 to 3, air above
static int axis;
static void fill(int ox, int oy, int oz, float *density, VoxelMaterial *material, void *user) {
    (void)user;
    for (int z = 0; z < CHUNK_S; z++) for (int y = 0; y < CHUNK_S; y++) for (int x = 0; x < CHUNK_S; x++) {
        int i = x + CHUNK_S * (y + CHUNK_S * z);
        int w[3] = { ox + x, oy + y, oz + z };
        int a = w[axis];
        if (a <= 3)      { density[i] = VOXEL_SOLID; material[i] = STONE; }
        else if (a <= 8) { density[i] = VOXEL_AIR;   material[i] = WATER; }
        else             { density[i] = VOXEL_AIR;   material[i] = 0; }
    }
}

static Vector3 up_x(Vector3 p) { (void)p; return (Vector3){ 1, 0, 0 }; }

static bool surface_at(int ax, float level, float *normal_up) {
    static Chunk c;
    axis = ax;
    Chunk_Init(&c, 0, 0, 0);
    Chunk_FillWith(&c, fill, NULL);
    Chunk_Remesh(&c);
    bool ok = c.has_liquid && c.liquid.meshes[0].vertexCount > 0;
    *normal_up = 1.0f;
    if (ok) {
        const Mesh *m = &c.liquid.meshes[0];
        for (int i = 0; i < m->vertexCount; i++) {
            if (fabsf(m->vertices[i * 3 + ax] - level) > 1e-4f) ok = false;
            if (m->normals[i * 3 + ax] < 0.99f) *normal_up = m->normals[i * 3 + ax];
        }
    }
    Chunk_Free(&c);
    return ok;
}

TEST(no_liquid_no_mesh) {
    static Chunk c;
    Chunk_Init(&c, 0, 0, 0);
    for (int i = 0; i < CHUNK_S * CHUNK_S * CHUNK_S; i++) { c.density[i] = (i % 3) ? VOXEL_SOLID : VOXEL_AIR; c.material[i] = STONE; }
    Chunk_Remesh(&c);
    CHECK(!c.has_liquid);
    Chunk_Free(&c);
}

TEST(water_top_is_level_and_faces_up) {
    float n;
    Voxel_SetUpFn(NULL);
    CHECK(surface_at(1, 8.0f + LIQUID_SURFACE, &n));       // sits LIQUID_SURFACE above the top water sample
    CHECK_NEAR(n, 1.0, 1e-3);
}

TEST(water_top_follows_up_on_another_axis) {
    float n;
    Voxel_SetUpFn(up_x);
    CHECK(surface_at(0, 8.0f + LIQUID_SURFACE, &n));
    CHECK_NEAR(n, 1.0, 1e-3);
    Voxel_SetUpFn(NULL);
}

// Water along y with the fill of its top sample set by 'top_fill' (density = -fill); stone below 4
static float top_fill;
static void fill_level(int ox, int oy, int oz, float *density, VoxelMaterial *material, void *user) {
    (void)user; (void)ox; (void)oz;
    for (int z = 0; z < CHUNK_S; z++) for (int y = 0; y < CHUNK_S; y++) for (int x = 0; x < CHUNK_S; x++) {
        int i = x + CHUNK_S * (y + CHUNK_S * z), a = oy + y;
        if (a <= 3)      { density[i] = VOXEL_SOLID; material[i] = STONE; }
        else if (a < 8)  { density[i] = -1.0f;       material[i] = WATER; }
        else if (a == 8) { density[i] = -top_fill;   material[i] = WATER; }
        else             { density[i] = VOXEL_AIR;   material[i] = 0; }
    }
}

static float surface_height(float fill) {
    static Chunk c;
    top_fill = fill;
    Chunk_Init(&c, 0, 0, 0);
    Chunk_FillWith(&c, fill_level, NULL);
    Chunk_Remesh(&c);
    float lo = 1e9f, hi = -1e9f;
    if (c.has_liquid) {
        const Mesh *m = &c.liquid.meshes[0];
        for (int i = 0; i < m->vertexCount; i++) { float y = m->vertices[i * 3 + 1]; if (y < lo) lo = y; if (y > hi) hi = y; }
    }
    Chunk_Free(&c);
    return hi - lo < 1e-4f ? lo : -1.0f;      // -1: no surface, or not level
}

TEST(a_part_filled_top_sample_lowers_or_raises_the_surface) {
    Voxel_SetUpFn(NULL);
    CHECK_NEAR(surface_height(1.0f), 8.0 + LIQUID_SURFACE, 1e-4);         // brim full: as before
    CHECK_NEAR(surface_height(0.85f), 8.0 + 0.15 / 0.85, 1e-3);           // field 0.15 over the air's -0.7
    CHECK_NEAR(surface_height(0.55f), 7.0 + 0.3 / 0.45, 1e-3);            // field -0.15: the surface dips below that sample
}

int main(void) {
    Voxel_SetMaterial(STONE, (Color){ 100, 100, 100, 255 }, (Color){ 90, 160, 70, 255 });
    Voxel_SetMaterial(WATER, (Color){ 30, 60, 200, 120 }, (Color){ 40, 90, 220, 120 });
    Voxel_SetLiquid(WATER, true);
    RUN(a_part_filled_top_sample_lowers_or_raises_the_surface);
    RUN(no_liquid_no_mesh);
    RUN(water_top_is_level_and_faces_up);
    RUN(water_top_follows_up_on_another_axis);
    return TEST_RESULT();
}
