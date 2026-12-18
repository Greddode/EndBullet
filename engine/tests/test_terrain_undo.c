// Tests for terrain undo (engine/src/world/terrain.c): a stroke kept as a delta of the 16 x 16
// sample blocks it changed, undone and redone exactly.
#include "test.h"
#include "engine/terrain.h"
#include <stdlib.h>
#include <string.h>

static Terrain *t;
static float  *h0;
static Color  *s0;
static int     n;

static void snapshot(float **h, Color **s) {
    *h = malloc((size_t)n * n * sizeof **h); *s = malloc((size_t)n * n * sizeof **s);
    for (int z = 0; z < n; z++)
        for (int x = 0; x < n; x++) { (*h)[z * n + x] = Terrain_GetSample(t, x, z); (*s)[z * n + x] = Terrain_GetSplat(t, x, z); }
}

static bool same(const float *h, const Color *s) {
    for (int z = 0; z < n; z++)
        for (int x = 0; x < n; x++) {
            Color c = Terrain_GetSplat(t, x, z), d = s[z * n + x];
            if (Terrain_GetSample(t, x, z) != h[z * n + x] || memcmp(&c, &d, sizeof c)) return false;
        }
    return true;
}

static void fresh(void) {
    Terrain_Free(t); free(h0); free(s0);
    t = Terrain_Create(64, 1.0f);
    n = 65;
    for (int z = 0; z < n; z++)
        for (int x = 0; x < n; x++) Terrain_SetSample(t, x, z, (float)((x * 7 + z * 3) % 11));
    snapshot(&h0, &s0);
}

TEST(stroke_round_trip) {
    fresh();
    Terrain_BeginEdit(t);
    TerrainBrush b = { TERRAIN_BRUSH_RAISE, { 20, 20 }, 5, 4, 0.5f, 0, 0 };
    for (int i = 0; i < 5; i++) Terrain_ApplyBrush(t, &b, 0.1f);
    b.op = TERRAIN_BRUSH_PAINT; b.layer = 2; b.center = (Vector2){ 40, 25 };
    Terrain_ApplyBrush(t, &b, 0.5f);
    float *h1; Color *s1; snapshot(&h1, &s1);
    TerrainUndo *u = Terrain_EndEdit(t);
    CHECK(u != NULL);
    CHECK(!same(h0, s0));
    Terrain_Undo(t, u);
    CHECK(same(h0, s0));
    Terrain_Redo(t, u);
    CHECK(same(h1, s1));
    Terrain_Undo(t, u);
    CHECK(same(h0, s0));
    Terrain_FreeUndo(u); free(h1); free(s1);
}

TEST(keeps_only_changed_blocks) {
    fresh();
    Terrain_BeginEdit(t);
    Terrain_SetSample(t, 1, 1, 50);                    // block (0,0)
    Terrain_SetSample(t, 64, 64, 50);                  // the last, cut-short block (4,4)
    Terrain_SetSample(t, 33, 33, Terrain_GetSample(t, 33, 33));   // written, not changed
    TerrainUndo *u = Terrain_EndEdit(t);
    CHECK(Terrain_UndoBlocks(u) == 2);
    CHECK(Terrain_UndoBytes(u) < 2 * 16 * 16 * 18 + 256);   // no whole-rectangle copy (18 bytes a sample: heights, splat, hole flag, before and after)
    Terrain_Undo(t, u);
    CHECK(same(h0, s0));
    Terrain_FreeUndo(u);
}

TEST(no_change_is_null) {
    fresh();
    Terrain_BeginEdit(t);
    CHECK(Terrain_EndEdit(t) == NULL);
    Terrain_BeginEdit(t);
    Terrain_SetSample(t, 5, 5, Terrain_GetSample(t, 5, 5));
    CHECK(Terrain_EndEdit(t) == NULL);
    CHECK(Terrain_EndEdit(t) == NULL);                 // not editing
}

TEST(strokes_undo_in_order) {
    fresh();
    Terrain_BeginEdit(t); Terrain_SetSample(t, 10, 10, 30); TerrainUndo *a = Terrain_EndEdit(t);
    float *h1; Color *s1; snapshot(&h1, &s1);
    Terrain_BeginEdit(t); Terrain_SetSample(t, 10, 10, 60); Terrain_SetSample(t, 50, 3, 9); TerrainUndo *b = Terrain_EndEdit(t);
    CHECK(Terrain_GetSample(t, 10, 10) == 60);
    Terrain_Undo(t, b); CHECK(same(h1, s1));
    Terrain_Undo(t, a); CHECK(same(h0, s0));
    Terrain_Redo(t, a); Terrain_Redo(t, b);
    CHECK(Terrain_GetSample(t, 10, 10) == 60 && Terrain_GetSample(t, 50, 3) == 9);
    Terrain_FreeUndo(a); Terrain_FreeUndo(b); free(h1); free(s1);
}

TEST(edits_outside_a_stroke_record_nothing) {
    fresh();
    Terrain_SetSample(t, 3, 3, 99);                    // no BeginEdit
    Terrain_BeginEdit(t); Terrain_SetSample(t, 4, 4, 1); TerrainUndo *u = Terrain_EndEdit(t);
    CHECK(Terrain_UndoBlocks(u) == 1);
    Terrain_Undo(t, u);
    CHECK(Terrain_GetSample(t, 3, 3) == 99);
    Terrain_FreeUndo(u);
    Terrain_Free(t); t = NULL; free(h0); h0 = NULL; free(s0); s0 = NULL;
}

int main(void) {
    RUN(stroke_round_trip);
    RUN(keeps_only_changed_blocks);
    RUN(no_change_is_null);
    RUN(strokes_undo_in_order);
    RUN(edits_outside_a_stroke_record_nothing);
    return TEST_RESULT();
}
