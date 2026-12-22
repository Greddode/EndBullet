// Terrain, hard: random edits applied to a map and to the same ground as a streamed world must come out
// identical, and bad input of every kind (files, indexes, numbers) must fail cleanly. No window needed.
#include "test.h"
#include "engine/terrain.h"
#include "engine/log.h"
#include "engine/vfs.h"
#include "test_files.h"
#include <raylib.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DIR "test_terrain_hard_tmp"

static uint32_t rng_state = 12345;
static float rnd(void) { rng_state ^= rng_state << 13; rng_state ^= rng_state >> 17; rng_state ^= rng_state << 5; return (rng_state & 0xFFFFFF) / (float)0x1000000; }
static float rr(float a, float b) { return a + (b - a) * rnd(); }

static int compare(Terrain *a, Terrain *b, int n, const char *what) {
    int bad = 0;
    for (int z = 0; z <= n; z++)
        for (int x = 0; x <= n; x++) {
            float ha = Terrain_GetSample(a, x, z), hb = Terrain_GetSample(b, x, z);
            Color ca = Terrain_GetSplat(a, x, z), cb = Terrain_GetSplat(b, x, z);
            bool hole = x < n && z < n && Terrain_GetHole(a, x, z) != Terrain_GetHole(b, x, z);
            if (fabsf(ha - hb) > 2e-3f || abs(ca.r - cb.r) > 2 || abs(ca.g - cb.g) > 2 || abs(ca.b - cb.b) > 2 || abs(ca.a - cb.a) > 2 || hole) {
                if (bad < 5) printf("    %s: sample %d,%d: h %g vs %g, splat %d,%d,%d,%d vs %d,%d,%d,%d, hole differs %d\n", what, x, z, ha, hb,
                                    ca.r, ca.g, ca.b, ca.a, cb.r, cb.g, cb.b, cb.a, hole);
                bad++;
            }
        }
    return bad;
}

static Terrain *world_of(int regions) {
    Terrain *w = Terrain_CreateWorld(regions, 512, 1.0f);
    Terrain_StreamSettings(w, 4, 64, 64, true);
    Terrain_Stream(w, 1, 1);
    Terrain_StreamWait(w);
    return w;
}

static void random_edit(Terrain *a, Terrain *b, int n, bool near_seam) {
    int kind = (int)(rnd() * 11);
    float cx = near_seam ? 512.0f + rr(-40, 40) : rr(0, (float)n), cz = rr(0, (float)n);
    if (rnd() < 0.3f) cz = 512.0f + rr(-40, 40);
    if (kind == 10) {
        Vector3 p[3] = { { cx, rr(0, 20), cz }, { cx + rr(-90, 90), rr(0, 20), cz + rr(-90, 90) }, { cx + rr(-90, 90), rr(0, 20), cz + rr(-90, 90) } };
        TerrainRoad r = { rr(2, 12), rr(0, 10), (int)(rnd() * 4), rnd() < 0.7f };
        Terrain_BeginEdit(a); Terrain_ApplyRoad(a, p, 3, &r); TerrainUndo *ua = Terrain_EndEdit(a); Terrain_FreeUndo(ua);
        Terrain_BeginEdit(b); Terrain_ApplyRoad(b, p, 3, &r); TerrainUndo *ub = Terrain_EndEdit(b); Terrain_FreeUndo(ub);
        return;
    }
    TerrainBrush br = { .op = (TerrainBrushOp)kind, .center = { cx, cz }, .radius = rr(2, 60), .strength = rr(0.5f, 12), .falloff = rnd(),
                        .target_height = rr(-5, 30), .layer = (int)(rnd() * 4) };
    Terrain_BeginEdit(a); Terrain_ApplyBrush(a, &br, 0.1f); TerrainUndo *ua = Terrain_EndEdit(a); Terrain_FreeUndo(ua);
    Terrain_BeginEdit(b); Terrain_ApplyBrush(b, &br, 0.1f); TerrainUndo *ub = Terrain_EndEdit(b); Terrain_FreeUndo(ub);
}

// The same random brushes, roads and holes on a 1024-cell map and on a 2 x 2 world of 512-cell regions
TEST(a_world_edits_like_a_map) {
    Terrain *map = Terrain_Create(1024, 1.0f), *w = world_of(2);
    for (int z = 0; z <= 1024; z += 1)
        for (int x = 0; x <= 1024; x += 1) {
            float h = 6.0f * sinf(x * 0.03f) * cosf(z * 0.021f) + 0.002f * x;
            Terrain_SetSample(map, x, z, h);
            Terrain_SetSample(w, x, z, h);
        }
    CHECK_EQ_INT(compare(map, w, 1024, "start"), 0);
    for (int i = 0; i < 160; i++) {
        random_edit(map, w, 1024, i % 2 == 0);
        if (i % 40 == 39) CHECK_EQ_INT(compare(map, w, 1024, "after edits"), 0);
    }
    CHECK_EQ_INT(Terrain_HoleCount(map), Terrain_HoleCount(w));
    Terrain_Free(map);
    Terrain_Free(w);
}

// Undo and redo of a random stroke sequence over the seams returns exactly the earlier ground
TEST(undo_and_redo_over_seams) {
    Terrain *w = world_of(2);
    Terrain *ref[3] = { 0 };
    TerrainUndo *undo[40];
    int count = 0;
    for (int i = 0; i < 40; i++) {
        int kind = (int)(rnd() * 9);
        TerrainBrush br = { .op = (TerrainBrushOp)kind, .center = { 512 + rr(-30, 30), 512 + rr(-30, 30) }, .radius = rr(5, 50),
                            .strength = rr(1, 10), .falloff = rnd(), .target_height = rr(0, 20), .layer = (int)(rnd() * 4) };
        Terrain_BeginEdit(w);
        Terrain_ApplyBrush(w, &br, 0.1f);
        undo[count] = Terrain_EndEdit(w);
        if (undo[count]) count++;
    }
    CHECK(count > 20);
    Terrain *after = Terrain_Clone(w);
    Terrain_SetQueryMode(after, TERRAIN_QUERY_LOAD);
    for (int i = count - 1; i >= 0; i--) Terrain_Undo(w, undo[i]);
    for (int z = 0; z <= 1024; z += 7)
        for (int x = 0; x <= 1024; x += 7) CHECK_NEAR(Terrain_GetSample(w, x, z), 0, 1e-6);
    CHECK_EQ_INT(Terrain_HoleCount(w), 0);
    for (int i = 0; i < count; i++) Terrain_Redo(w, undo[i]);
    CHECK_EQ_INT(compare(w, after, 1024, "redo"), 0);
    for (int i = 0; i < count; i++) Terrain_FreeUndo(undo[i]);
    (void)ref;
    Terrain_Free(after);
    Terrain_Free(w);
}

static void write_json(const char *name, const char *text) { char p[256]; snprintf(p, sizeof p, DIR "/%s", name); put_text(p, text); }

TEST(bad_world_files_fail_cleanly) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    SetTraceLogLevel(LOG_NONE);
    static const char *bad[] = {
        "{\"format\":3}",
        "{\"format\":3,\"regions\":0,\"region_cells\":512,\"spacing\":1,\"region_dir\":\"a\"}",
        "{\"format\":3,\"regions\":99999,\"region_cells\":512,\"spacing\":1,\"region_dir\":\"a\"}",
        "{\"format\":3,\"regions\":2,\"region_cells\":100,\"spacing\":1,\"region_dir\":\"a\"}",
        "{\"format\":3,\"regions\":2,\"region_cells\":512,\"spacing\":0,\"region_dir\":\"a\"}",
        "{\"format\":3,\"regions\":2,\"region_cells\":512,\"spacing\":-4,\"region_dir\":\"a\"}",
        "{\"format\":3,\"regions\":2.5,\"region_cells\":512,\"spacing\":1,\"region_dir\":\"a\"}",
        "{\"format\":3,\"regions\":2,\"region_cells\":512,\"spacing\":1}",
        "{\"format\":3,\"regions\":2,\"region_cells\":512,\"spacing\":1,\"region_dir\":\"../x\"}",
        "{\"format\":3,\"regions\":2,\"region_cells\":512,\"spacing\":1,\"region_dir\":\"a/b\"}",
        "{\"format\":3,\"regions\":2,\"region_cells\":512,\"spacing\":1,\"region_dir\":\"a\",\"present\":[7]}",
        "{\"format\":3,\"regions\":2,\"region_cells\":512,\"spacing\":1,\"region_dir\":\"a\",\"present\":[-1]}",
        "{\"format\":3,\"regions\":2,\"region_cells\":512,\"spacing\":1,\"region_dir\":\"a\",\"present\":\"x\"}",
        "{\"format\":3,\"regions\":2,\"region_cells\":512,\"spacing\":1,\"region_dir\":\"a\",\"layers\":5}",
        "{\"format\":3,\"regions\":\"two\",\"region_cells\":512,\"spacing\":1,\"region_dir\":\"a\"}",
        "[]", "{", "", "{\"format\":3,\"regions\":2,\"region_cells\":512,\"spacing\":1e999,\"region_dir\":\"a\"}",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        write_json("bad.terrain", bad[i]);
        Terrain *terrain = Terrain_Load(DIR "/bad.terrain");
        if (terrain) { printf("    bad index %zu loaded: %s\n", i, bad[i]); Terrain_Free(terrain); }
        CHECK(terrain == NULL);
    }
    // A good index whose far file is cut short, or whose region is the wrong size
    write_json("ok.terrain", "{\"format\":3,\"regions\":2,\"region_cells\":64,\"spacing\":1,\"region_dir\":\"ok.regions\",\"far\":\"ok.far\",\"present\":[0]}");
    put_text(DIR "/ok.far", "short");
    Terrain *terrain = Terrain_Load(DIR "/ok.terrain");                    // far data unusable, region 0 unreadable: still a world
    CHECK(terrain == NULL || Terrain_IsStreamed(terrain));
    Terrain_Free(terrain);
    Terrain *small = Terrain_Create(128, 1);                          // the wrong size for a 64-cell region
    SaveFile_MakeFolder(DIR "/ok.regions");
    CHECK(Terrain_Save(small, DIR "/ok.regions/r0_0.terrain"));
    Terrain_Free(small);
    terrain = Terrain_Load(DIR "/ok.terrain");
    CHECK(terrain != NULL);
    if (terrain) {
        CHECK(!Terrain_LoadRegion(terrain, 0, 0));
        CHECK_EQ_INT(Terrain_RegionState(terrain, 0, 0), TERRAIN_REGION_FAILED);
        CHECK(!Terrain_LoadRegion(terrain, -1, 0) && !Terrain_LoadRegion(terrain, 0, 99));
        Terrain_Free(terrain);
    }
    SetTraceLogLevel(LOG_WARNING);
    remove_tree(DIR);
}

TEST(extreme_numbers_do_not_break_a_world) {
    Terrain *w = world_of(2);
    float big[] = { 1e30f, -1e30f, INFINITY, -INFINITY, NAN, 1e-30f };
    for (size_t i = 0; i < sizeof big / sizeof *big; i++) {
        float v = big[i];
        (void)Terrain_HeightAt(w, v, v); (void)Terrain_NormalAt(w, v, 5); (void)Terrain_IsHole(w, v, v);
        (void)Terrain_SurfaceAt(w, v, v); (void)Terrain_LayerAt(w, v, v); (void)Terrain_Contains(w, v, v);
        (void)Terrain_IsLoadedAt(w, v, v);
        Ray r = { { v, 10, v }, { 0, -1, 0 } }; Vector3 hit;
        (void)Terrain_Raycast(w, r, 1000, &hit);
        Terrain_Stream(w, v, v);
        TerrainBrush b = { .op = TERRAIN_BRUSH_RAISE, .center = { v, 50 }, .radius = 10, .strength = 5 };
        Terrain_ApplyBrush(w, &b, 0.1f);
        b.center = (Vector2){ 50, 50 }; b.radius = v; Terrain_ApplyBrush(w, &b, 0.1f);
        b.radius = 10; b.strength = v; Terrain_ApplyBrush(w, &b, v);
        Vector3 p[2] = { { v, 1, v }, { 50, 1, 50 } };
        TerrainRoad road = { 4, 3, 0, true };
        Terrain_ApplyRoad(w, p, 2, &road);
        road.width = v; Terrain_ApplyRoad(w, p, 2, &road);
    }
    // whatever happened, the heights it holds are finite and queries answer
    bool finite = true;
    for (int z = 0; z <= 1024; z += 13) for (int x = 0; x <= 1024; x += 13) if (!isfinite(Terrain_GetSample(w, x, z))) finite = false;
    CHECK(finite);
    Terrain_Stream(w, 100, 100);
    Terrain_StreamWait(w);
    CHECK(Terrain_IsLoadedAt(w, 100, 100));
    Terrain_Free(w);
}

TEST(save_load_cycles_and_resaves) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *w = world_of(2);
    for (int i = 0; i < 30; i++) {
        TerrainBrush b = { .op = (TerrainBrushOp)(i % 9), .center = { rr(0, 1024), rr(0, 1024) }, .radius = rr(5, 40), .strength = 6, .falloff = 0.4f, .target_height = 9, .layer = i % 4 };
        Terrain_ApplyBrush(w, &b, 0.1f);
    }
    Terrain *copy = Terrain_Clone(w);
    for (int cycle = 0; cycle < 3; cycle++) {
        CHECK(Terrain_Save(w, DIR "/a.terrain"));
        CHECK(!Terrain_IsDirty(w));
        CHECK(Terrain_Save(w, DIR "/a.terrain"));                           // saving a clean world again
        Terrain_Free(w);
        w = Terrain_Load(DIR "/a.terrain");
        CHECK(w != NULL);
        if (!w) return;
        Terrain_StreamSettings(w, 4, 64, 64, true);
        Terrain_Stream(w, 1, 1);
        Terrain_StreamWait(w);
        CHECK_EQ_INT(compare(w, copy, 1024, "reloaded"), 0);
        TerrainBrush b = { .op = TERRAIN_BRUSH_LEVEL, .center = { 512, 512.0f + cycle * 50.0f }, .radius = 20, .strength = 1, .target_height = (float)cycle, .falloff = 0 };
        Terrain_ApplyBrush(w, &b, 0.1f);
        Terrain_ApplyBrush(copy, &b, 0.1f);
    }
    Terrain_Free(w);
    Terrain_Free(copy);
    remove_tree(DIR);
}

TEST(stream_settings_and_misuse) {
    Terrain *w = Terrain_CreateWorld(3, 64, 1.0f);
    Terrain_StreamSettings(w, -5, 0, 0, true);                              // clamped
    Terrain_StreamSettings(w, 100, 100000, -1, false);
    Terrain_StreamSettings(w, 1, 1, 8, true);
    Terrain_StreamWait(w);                                                  // no focus yet: nothing to wait for
    CHECK(Terrain_RegionState(w, -1, 0) == TERRAIN_REGION_EMPTY && Terrain_RegionState(w, 3, 3) == TERRAIN_REGION_EMPTY);
    CHECK(Terrain_Region(w, 9, 9) == NULL && !Terrain_UnloadRegion(w, 9, 9));
    for (int i = 0; i < 50; i++) { Terrain_Stream(w, rr(-100, 300), rr(-100, 300)); }
    Terrain_StreamWait(w);
    TerrainStreamInfo info = Terrain_StreamInfo(w);
    CHECK(info.loaded <= 9 && info.loaded >= 1);
    Terrain_Free(w);
    Terrain_Free(NULL);
    // A world freed with reads still running
    w = Terrain_CreateWorld(4, 512, 1.0f);
    Terrain_Stream(w, 700, 700);
    Terrain_Free(w);
    CHECK(true);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    RUN(a_world_edits_like_a_map);
    RUN(undo_and_redo_over_seams);
    RUN(bad_world_files_fail_cleanly);
    RUN(extreme_numbers_do_not_break_a_world);
    RUN(save_load_cycles_and_resaves);
    RUN(stream_settings_and_misuse);
    return TEST_RESULT();
}
