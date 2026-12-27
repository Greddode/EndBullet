// Terrain overlays and decals (terrain.h): the numbers, the ramp and the lists, without a window.
#include "test.h"
#include "engine/terrain.h"
#include <math.h>

TEST(overlay_values) {
    Terrain *t = Terrain_Create(64, 1.0f);
    CHECK(!Terrain_SetOverlay(t, 2, 16, 16, 0, 0, 64, 64));            // only slots 0 and 1
    CHECK(!Terrain_SetOverlay(t, 0, 5000, 16, 0, 0, 64, 64));           // too big
    CHECK(Terrain_SetOverlay(t, 0, 16, 16, 8, 8, 32, 32));
    CHECK(isnan(Terrain_OverlayAt(t, 0, 0, 0)));                        // outside the rectangle
    CHECK_NEAR(Terrain_OverlayAt(t, 0, 10, 10), 0, 1e-6);
    float row[4] = { 1, 2, 3, 4 };
    Terrain_UpdateOverlay(t, 0, 2, 3, 4, 1, row);                       // cells 2..5 of row 3: each cell is 2 m
    CHECK_NEAR(Terrain_OverlayAt(t, 0, 8 + 2 * 2 + 0.5f, 8 + 3 * 2 + 0.5f), 1, 1e-6);
    CHECK_NEAR(Terrain_OverlayAt(t, 0, 8 + 5 * 2 + 0.5f, 8 + 3 * 2 + 0.5f), 4, 1e-6);
    CHECK_NEAR(Terrain_OverlayAt(t, 0, 8 + 6 * 2 + 0.5f, 8 + 3 * 2 + 0.5f), 0, 1e-6);
    Terrain_UpdateOverlay(t, 0, 14, 15, 4, 2, (float[]){ 9, 9, 9, 9, 9, 9, 9, 9 });   // partly outside: clipped
    CHECK_NEAR(Terrain_OverlayAt(t, 0, 8 + 15 * 2 + 0.5f, 8 + 15 * 2 + 0.5f), 9, 1e-6);
    Terrain_FillOverlay(t, 0, 5);
    CHECK_NEAR(Terrain_OverlayAt(t, 0, 20, 20), 5, 1e-6);
    Terrain_PaintOverlay(t, 0, 20, 20, 3, 7);
    CHECK_NEAR(Terrain_OverlayAt(t, 0, 20, 20), 7, 1e-6);
    CHECK_NEAR(Terrain_OverlayAt(t, 0, 20 + 6, 20), 5, 1e-6);
    CHECK(Terrain_SetOverlay(t, 0, 0, 0, 0, 0, 1, 1));                  // removed
    CHECK(isnan(Terrain_OverlayAt(t, 0, 20, 20)));
    Terrain_Free(t);
}

TEST(overlay_ramp_and_decals) {
    Terrain *t = Terrain_Create(64, 1.0f);
    Terrain_SetOverlay(t, 1, 8, 8, 0, 0, 64, 64);
    Color ramp[2] = { { 0, 0, 0, 0 }, { 255, 128, 0, 255 } };
    Terrain_SetOverlayRamp(t, 1, ramp, 2, 0, 10);                       // no window: nothing to draw, nothing to fail
    Terrain_SetOverlayColors(t, 1, ramp[0], ramp[1], ramp[1], 0, 10);
    Terrain_UpdateOverlay(t, 1, 0, 0, 1, 1, (float[]){ NAN });
    TerrainDecal d[3] = { { { 10, 10 }, { 2, 2 }, 0, TERRAIN_DECAL_RING, WHITE, 0.2f }, { { 20, 20 }, { 3, 1 }, 1, TERRAIN_DECAL_FRAME, RED, 0.1f },
                          { { 30, 30 }, { 2, 2 }, 0, TERRAIN_DECAL_DISC, GREEN, 1 } };
    Terrain_SetDecals(t, d, 3);
    Terrain_SetDecal(t, 3, (Vector2){ 1, 1 }, (Vector2){ 1, 1 }, 0, 0, BLUE, 1);   // one past the last: added
    Terrain_SetDecal(t, 9, (Vector2){ 1, 1 }, (Vector2){ 1, 1 }, 0, 0, BLUE, 1);   // a gap: ignored
    Terrain_ClearDecals(t);
    Terrain_Free(t);                                                    // frees the overlay data too
}

int main(void) {
    RUN(overlay_values);
    RUN(overlay_ramp_and_decals);
    return TEST_RESULT();
}
