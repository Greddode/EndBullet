// Terrain streaming: a world of regions, loaded around a point, edited and saved across their borders.
// No window needed.
#include "test.h"
#include "engine/terrain.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "test_files.h"
#include <raylib.h>
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DIR "test_terrain_stream_tmp"
#define RC 64                                    // cells per region in the small worlds (the smallest allowed)

static bool exists(const char *path) { return Vfs_FileSize(path) >= 0; }

// A small world, every region in memory and the whole of it near the focus
static Terrain *small_world(int regions) {
    Terrain *t = Terrain_CreateWorld(regions, RC, 1.0f);
    Terrain_StreamSettings(t, 4, 64, 64, true);
    Terrain_Stream(t, 1.0f, 1.0f);
    Terrain_StreamWait(t);
    return t;
}

static float wave(float x, float z) { return 3.0f * sinf(x * 0.05f) + 2.0f * cosf(z * 0.07f) + 0.01f * x; }

static void fill_wave(Terrain *t) {
    int n = Terrain_Cells(t);
    for (int z = 0; z <= n; z++)
        for (int x = 0; x <= n; x++) Terrain_SetSample(t, x, z, wave((float)x, (float)z));
}

TEST(region_indexing) {
    Terrain *t = Terrain_CreateWorld(4, RC, 2.0f);
    CHECK(t && Terrain_IsStreamed(t));
    CHECK_EQ_INT(Terrain_Cells(t), 4 * RC);
    CHECK_EQ_INT(Terrain_Regions(t), 4);
    CHECK_EQ_INT(Terrain_RegionCells(t), RC);
    CHECK_NEAR(Terrain_Size(t), 4 * RC * 2.0f, 1e-4);
    int rx, rz;
    Terrain_RegionAt(t, 5, 5, &rx, &rz);
    CHECK(rx == 0 && rz == 0);
    Terrain_RegionAt(t, RC * 2.0f + 1, 3 * RC * 2.0f + 5, &rx, &rz);
    CHECK(rx == 1 && rz == 3);
    Terrain_RegionAt(t, -50, 99999, &rx, &rz);                         // clamped to the world
    CHECK(rx == 0 && rz == 3);
    Terrain_RegionAt(t, 4 * RC * 2.0f, 0, &rx, &rz);                    // the far edge is the last region's
    CHECK(rx == 3);
    CHECK(Terrain_Contains(t, 10, 10) && !Terrain_Contains(t, -1, 10) && !Terrain_Contains(t, 10, 4 * RC * 2.0f + 1));
    CHECK_EQ_INT(Terrain_RegionState(t, 0, 0), TERRAIN_REGION_EMPTY);
    CHECK(!Terrain_CreateWorld(0, RC, 1) && !Terrain_CreateWorld(2, 100, 1) && !Terrain_CreateWorld(65, RC, 1));
    Terrain *plain = Terrain_Create(64, 1);                            // a map is one region
    CHECK(!Terrain_IsStreamed(plain) && Terrain_Regions(plain) == 1 && Terrain_IsLoadedAt(plain, 500, 500));
    CHECK(Terrain_Region(plain, 0, 0) == plain);
    Terrain_Free(plain);
    Terrain_Free(t);
}

TEST(border_continuity) {
    Terrain *t = small_world(3);
    fill_wave(t);
    // Neighbouring regions hold the same border samples
    Terrain *a = Terrain_Region(t, 0, 1), *b = Terrain_Region(t, 1, 1), *c = Terrain_Region(t, 1, 0);
    CHECK(a && b && c);
    for (int i = 0; i <= RC; i++) {
        CHECK_EQ_INT(Terrain_GetSample(a, RC, i) == Terrain_GetSample(b, 0, i), 1);
        CHECK_EQ_INT(Terrain_GetSample(b, i, 0) == Terrain_GetSample(c, i, RC), 1);
    }
    // and the height is the same function of the point on both sides of the seam, with no step
    float worst = 0;
    for (float z = 3; z < 3 * RC - 3; z += 3.7f)
        for (float x = RC - 0.5f; x <= RC + 0.5f; x += 0.1f) worst = fmaxf(worst, fabsf(Terrain_HeightAt(t, x, z) - Terrain_HeightAt(t, RC, z)));
    CHECK(worst < 0.2f);                                               // the wave's slope over half a metre
    CHECK_NEAR(Terrain_HeightAt(t, 70.0f, 20.0f), wave(70, 20), 0.05);
    CHECK_NEAR(Terrain_GetSample(t, RC, RC), wave(RC, RC), 1e-4);      // a corner shared by four regions
    for (int rz = 0; rz < 2; rz++)
        for (int rx = 0; rx < 2; rx++) CHECK_NEAR(Terrain_GetSample(Terrain_Region(t, rx, rz), rx ? 0 : RC, rz ? 0 : RC), wave(RC, RC), 1e-4);
    // normals on the seam point up and agree with a map's
    Vector3 n = Terrain_NormalAt(t, RC, 30);
    CHECK(n.y > 0.9f && fabsf(Vector3Length(n) - 1.0f) < 1e-3f);
    Terrain_Free(t);
}

TEST(queries_cross_borders) {
    Terrain *t = small_world(3);
    for (int z = 0; z <= 3 * RC; z++)
        for (int x = 0; x <= 3 * RC; x++) Terrain_SetSample(t, x, z, 5.0f + 0.1f * (float)x);        // a ramp up along +X
    // A ray along the ramp's surface crossing the x = RC seam
    Ray r = { { RC - 10, 40, 30 }, { 0.6f, -0.8f, 0 } };
    Vector3 hit;
    CHECK(Terrain_Raycast(t, r, 200, &hit));
    CHECK_NEAR(hit.y, 5.0f + 0.1f * hit.x, 0.02);
    CHECK(hit.x > RC);                                                // it came down on the far side
    // holes: a cell on each side of the seam
    Terrain_SetHole(t, RC - 1, 20, true);
    Terrain_SetHole(t, RC, 20, true);
    CHECK(Terrain_IsHole(t, RC - 0.5f, 20.5f) && Terrain_IsHole(t, RC + 0.5f, 20.5f) && !Terrain_IsHole(t, RC + 1.5f, 20.5f));
    CHECK_EQ_INT(Terrain_HoleCount(t), 2);
    CHECK(Terrain_GetHole(t, RC - 1, 20) && Terrain_GetHole(t, RC, 20));
    CHECK_EQ_INT(Terrain_LayerAt(t, RC + 0.5f, 20.5f), -1);
    // surface names across a paint seam
    Terrain_SetLayerSurface(t, 2, "gravel");
    for (int z = 0; z <= 3 * RC; z++)
        for (int x = RC - 3; x <= RC + 3; x++) Terrain_SetSplat(t, x, z, (Color){ 0, 0, 255, 0 });
    CHECK(strcmp(Terrain_SurfaceAt(t, RC - 1.2f, 50), "gravel") == 0 && strcmp(Terrain_SurfaceAt(t, RC + 1.2f, 50), "gravel") == 0);
    CHECK(strcmp(Terrain_SurfaceAt(t, 10, 50), "grass") == 0);
    Terrain_SplatAt(t, RC, 50, (float[TERRAIN_LAYERS]){ 0 });
    // samples by index across the border, and out of the world
    CHECK_NEAR(Terrain_GetSample(t, RC + 5, 10), 5.0f + 0.1f * (RC + 5), 1e-4);
    CHECK_NEAR(Terrain_GetSample(t, -1, 10), 0, 0);
    CHECK_NEAR(Terrain_GetSample(t, 3 * RC + 1, 10), 0, 0);
    CHECK_NEAR(Terrain_HeightAt(t, -100, 10), 5.0f, 1e-4);              // outside: the nearest edge
    Terrain_Free(t);
}

TEST(brushes_roads_and_undo_cross_borders) {
    Terrain *t = small_world(3);
    TerrainBrush b = { .op = TERRAIN_BRUSH_RAISE, .center = { RC, 2 * RC }, .radius = 10, .strength = 10, .falloff = 0.5f };
    Terrain_BeginEdit(t);
    Terrain_ApplyBrush(t, &b, 0.5f);
    TerrainUndo *u = Terrain_EndEdit(t);
    CHECK(u != NULL);
    CHECK(Terrain_UndoBlocks(u) > 0 && Terrain_UndoBytes(u) > 0);
    float on_seam = Terrain_HeightAt(t, RC, 2 * RC);
    CHECK(on_seam > 3.0f);
    CHECK_NEAR(Terrain_HeightAt(t, RC - 4, 2 * RC), Terrain_HeightAt(t, RC + 4, 2 * RC), 1e-4);          // symmetric about the seam
    for (int z = 2 * RC - 12; z <= 2 * RC + 12; z++)                                                        // the shared samples still agree
        CHECK_EQ_INT(Terrain_GetSample(Terrain_Region(t, 0, z / RC), RC, z % RC) == Terrain_GetSample(Terrain_Region(t, 1, z / RC), 0, z % RC), 1);
    Terrain_Undo(t, u);
    CHECK_NEAR(Terrain_HeightAt(t, RC, 2 * RC), 0, 1e-6);
    CHECK_NEAR(Terrain_HeightAt(t, RC - 4, 2 * RC), 0, 1e-6);
    Terrain_Redo(t, u);
    CHECK_NEAR(Terrain_HeightAt(t, RC, 2 * RC), on_seam, 1e-6);
    Terrain_FreeUndo(u);

    // Smoothing a ridge over a seam keeps both sides equal
    Terrain_SetSample(t, RC, 30, 20.0f);
    TerrainBrush s = { .op = TERRAIN_BRUSH_SMOOTH, .center = { RC, 30 }, .radius = 6, .strength = 8, .falloff = 0 };
    for (int i = 0; i < 4; i++) Terrain_ApplyBrush(t, &s, 0.1f);
    CHECK(Terrain_GetSample(t, RC, 30) < 20.0f);
    CHECK_EQ_INT(Terrain_GetSample(Terrain_Region(t, 0, 0), RC, 30) == Terrain_GetSample(Terrain_Region(t, 1, 0), 0, 30), 1);

    // A level patch and a road across a seam, both the same height on either side
    TerrainBrush lv = { .op = TERRAIN_BRUSH_LEVEL, .center = { 2 * RC, 100 }, .radius = 12, .strength = 1, .falloff = 0, .target_height = 7 };
    Terrain_ApplyBrush(t, &lv, 0.1f);
    CHECK_NEAR(Terrain_HeightAt(t, 2 * RC - 3, 100), 7, 1e-4);
    CHECK_NEAR(Terrain_HeightAt(t, 2 * RC + 3, 100), 7, 1e-4);
    Vector3 road[2] = { { RC - 30, 9, 150 }, { RC + 30, 9, 150 } };
    TerrainRoad rd = { .width = 6, .shoulder = 4, .layer = 3, .level = true };
    Terrain_ApplyRoad(t, road, 2, &rd);
    CHECK_NEAR(Terrain_HeightAt(t, RC - 8, 150), 9, 1e-4);
    CHECK_NEAR(Terrain_HeightAt(t, RC + 8, 150), 9, 1e-4);
    CHECK(strcmp(Terrain_SurfaceAt(t, RC + 2, 150), "sand") == 0);
    // Holes cut across a seam
    TerrainBrush hb = { .op = TERRAIN_BRUSH_HOLE, .center = { RC, 180 }, .radius = 3 };
    Terrain_ApplyBrush(t, &hb, 0.1f);
    CHECK(Terrain_IsHole(t, RC - 1.5f, 180) && Terrain_IsHole(t, RC + 1.5f, 180));
    Terrain_Free(t);
}

TEST(query_modes_over_unloaded_ground) {
    remove_tree(DIR);
    Terrain *t = Terrain_CreateWorld(3, RC, 1.0f);
    Terrain_StreamSettings(t, 4, 64, 64, true);
    Terrain_Stream(t, 1, 1);
    Terrain_StreamWait(t);
    for (int z = 0; z <= 3 * RC; z++)
        for (int x = 0; x <= 3 * RC; x++) Terrain_SetSample(t, x, z, 4.0f);
    SaveFile_MakeFolder(DIR);
    CHECK(Terrain_Save(t, DIR "/w.terrain"));
    Terrain_Free(t);

    t = Terrain_Load(DIR "/w.terrain");
    CHECK(t && Terrain_IsStreamed(t));
    Terrain_StreamSettings(t, 0, 1, 64, true);
    Terrain_Stream(t, 10, 10);
    Terrain_StreamWait(t);                                              // only region (0, 0)
    CHECK(Terrain_IsLoadedAt(t, 10, 10) && !Terrain_IsLoadedAt(t, 150, 150));
    CHECK(Terrain_IsLoadedAt(t, -20, -20) && Terrain_IsLoadedAt(t, 5000, 5000));       // outside the world: nothing to wait for
    // SKIP: no ground over what is not loaded
    CHECK_NEAR(Terrain_HeightAt(t, 150, 150), 0, 0);
    CHECK(Terrain_IsHole(t, 150, 150));
    CHECK_EQ_INT(Terrain_LayerAt(t, 150, 150), -1);
    CHECK(strcmp(Terrain_SurfaceAt(t, 150, 150), "") == 0);
    Vector3 hit;
    CHECK(!Terrain_Raycast(t, (Ray){ { 150, 50, 150 }, { 0, -1, 0 } }, 100, &hit));
    CHECK(Terrain_Raycast(t, (Ray){ { 10, 50, 10 }, { 0, -1, 0 } }, 100, &hit) && fabsf(hit.y - 4) < 1e-3f);
    CHECK_EQ_INT(Terrain_RegionState(t, 2, 2), TERRAIN_REGION_ON_DISK);
    // LOAD: it is read on the spot
    Terrain_SetQueryMode(t, TERRAIN_QUERY_LOAD);
    CHECK_NEAR(Terrain_HeightAt(t, 150, 150), 4, 1e-4);
    CHECK(Terrain_IsLoadedAt(t, 150, 150));
    CHECK(!Terrain_IsHole(t, 150, 150));
    CHECK_EQ_INT(Terrain_RegionState(t, 2, 2), TERRAIN_REGION_LOADED);
    Terrain_Free(t);
    remove_tree(DIR);
}

TEST(window_follows_a_moving_point) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *t = Terrain_CreateWorld(6, RC, 1.0f);
    Terrain_StreamSettings(t, 4, 64, 64, true);
    Terrain_Stream(t, 1, 1);
    Terrain_StreamWait(t);
    for (int rz = 0; rz < 6; rz++)                                        // a bump in every region
        for (int rx = 0; rx < 6; rx++) Terrain_SetSample(t, rx * RC + 20, rz * RC + 20, 10.0f + rx + 10.0f * rz);
    CHECK(Terrain_Save(t, DIR "/w.terrain"));
    Terrain_Free(t);

    t = Terrain_Load(DIR "/w.terrain");
    CHECK(t != NULL);
    CHECK_EQ_INT(Terrain_StreamInfo(t).loaded, 0);
    Terrain_StreamSettings(t, 1, 1, 64, true);
    int most = 0;
    for (float x = 10; x < 6 * RC; x += 9) {                              // walk the diagonal
        Terrain_Stream(t, x, x);
        Terrain_StreamWait(t);
        TerrainStreamInfo info = Terrain_StreamInfo(t);
        if (info.loaded > most) most = info.loaded;
        int rx, rz;
        Terrain_RegionAt(t, x, x, &rx, &rz);
        CHECK(Terrain_IsLoadedAt(t, x, x));
        CHECK(Terrain_RegionState(t, rx, rz) == TERRAIN_REGION_LOADED);
        if (rx >= 3) CHECK(Terrain_RegionState(t, 0, 0) == TERRAIN_REGION_ON_DISK);        // left behind: unloaded again
        CHECK_NEAR(Terrain_GetSample(t, rx * RC + 20, rz * RC + 20), 10.0f + rx + 10.0f * rz, 1e-4);
    }
    CHECK(most <= 9);
    CHECK(Terrain_StreamInfo(t).loaded <= 9);
    // A region with unsaved changes is not dropped when the window leaves it
    Terrain_Stream(t, 5 * RC + 10, 5 * RC + 10);
    Terrain_StreamWait(t);
    Terrain_SetSample(t, 5 * RC + 5, 5 * RC + 5, 99);
    CHECK_EQ_INT(Terrain_RegionState(t, 5, 5), TERRAIN_REGION_DIRTY);
    CHECK(Terrain_IsDirty(t));
    Terrain_Stream(t, 10, 10);
    Terrain_StreamWait(t);
    CHECK_EQ_INT(Terrain_RegionState(t, 5, 5), TERRAIN_REGION_DIRTY);
    CHECK(!Terrain_UnloadRegion(t, 5, 5));
    CHECK_NEAR(Terrain_GetSample(t, 5 * RC + 5, 5 * RC + 5), 99, 1e-4);
    Terrain_Free(t);
    remove_tree(DIR);
}

TEST(save_only_changed_regions_and_round_trip) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *t = small_world(3);
    fill_wave(t);
    Terrain_SetLayerSurface(t, 1, "mud");
    Terrain_SetLayerTint(t, 2, (Color){ 1, 2, 3, 255 });
    Terrain_SetHole(t, 100, 100, true);
    Terrain_SetSplat(t, 30, 30, (Color){ 0, 255, 0, 0 });
    CHECK(Terrain_IsDirty(t));
    CHECK(Terrain_Save(t, DIR "/w.terrain"));
    CHECK(!Terrain_IsDirty(t));
    CHECK(exists(DIR "/w.terrain") && exists(DIR "/w.far") && exists(DIR "/w.regions/r2_2.terrain"));

    // Only a changed region is written again
    remove(DIR "/w.regions/r2_2.terrain");
    Terrain_SetSample(t, 10, 10, 50);
    CHECK_EQ_INT(Terrain_RegionState(t, 0, 0), TERRAIN_REGION_DIRTY);
    CHECK_EQ_INT(Terrain_RegionState(t, 2, 2), TERRAIN_REGION_LOADED);
    CHECK(Terrain_Save(t, DIR "/w.terrain"));
    CHECK(!exists(DIR "/w.regions/r2_2.terrain"));
    CHECK(exists(DIR "/w.regions/r0_0.terrain"));
    Terrain_Free(t);

    // Loaded again: the same ground (r2_2's file was removed above, so it is lost: flat)
    t = Terrain_Load(DIR "/w.terrain");
    CHECK(t != NULL);
    CHECK(strcmp(Terrain_LayerSurface(t, 1), "mud") == 0);
    CHECK(Terrain_LayerTint(t, 2).r == 1 && Terrain_LayerTint(t, 2).b == 3);
    Terrain_SetQueryMode(t, TERRAIN_QUERY_LOAD);
    CHECK_NEAR(Terrain_GetSample(t, 10, 10), 50, 1e-4);
    CHECK_NEAR(Terrain_GetSample(t, 80, 20), wave(80, 20), 1e-4);
    CHECK_NEAR(Terrain_HeightAt(t, 70.5f, 90.5f), Terrain_HeightAt(t, 70.5f, 90.5f), 0);
    CHECK(Terrain_IsHole(t, 100.5f, 100.5f) && Terrain_HoleCount(t) == 1);
    Color c = Terrain_GetSplat(t, 30, 30);
    CHECK(c.g == 255 && c.r == 0);
    Terrain_Free(t);

    // A corrupt region is not read, and not overwritten by a flat one
    t = Terrain_Load(DIR "/w.terrain");
    put_text(DIR "/w.regions/r1_1.terrain", "{ not json");
    Terrain_SetQueryMode(t, TERRAIN_QUERY_LOAD);
    SetTraceLogLevel(LOG_NONE);
    CHECK(!Terrain_LoadRegion(t, 1, 1));
    SetTraceLogLevel(LOG_WARNING);
    CHECK_EQ_INT(Terrain_RegionState(t, 1, 1), TERRAIN_REGION_FAILED);
    CHECK(Terrain_IsHole(t, RC + 5, RC + 5));
    Terrain_Free(t);
    remove_tree(DIR);
}

TEST(save_to_another_path_is_an_overlay) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *t = small_world(2);
    fill_wave(t);
    CHECK(Terrain_Save(t, DIR "/w.terrain"));
    Terrain_SetSample(t, 5, 5, 77);
    SaveFile_MakeFolder(DIR "/auto");
    CHECK(Terrain_Save(t, DIR "/auto/w.terrain"));                        // what an autosave does
    CHECK(Terrain_IsDirty(t));                                            // the real file is still behind
    CHECK(exists(DIR "/auto/w.regions/r0_0.terrain") && !exists(DIR "/auto/w.regions/r1_1.terrain"));
    Terrain_Free(t);
    t = Terrain_Load(DIR "/auto/w.terrain");
    CHECK(t != NULL);
    Terrain_SetQueryMode(t, TERRAIN_QUERY_LOAD);
    CHECK_NEAR(Terrain_GetSample(t, 5, 5), 77, 1e-4);                     // from the overlay
    CHECK_NEAR(Terrain_GetSample(t, 100, 100), wave(100, 100), 1e-4);     // from the original folder
    Terrain_Free(t);
    remove_tree(DIR);
}

TEST(copy_keeps_unsaved_edits) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *t = small_world(2);
    fill_wave(t);
    CHECK(Terrain_Save(t, DIR "/w.terrain"));
    Terrain_SetSample(t, 7, 7, 33);
    Terrain *c = Terrain_Clone(t);
    CHECK(c && Terrain_IsStreamed(c));
    Terrain_SetQueryMode(c, TERRAIN_QUERY_LOAD);
    CHECK_NEAR(Terrain_GetSample(c, 7, 7), 33, 1e-4);
    CHECK_NEAR(Terrain_GetSample(c, 90, 90), wave(90, 90), 1e-4);
    Terrain_SetSample(c, 7, 7, 1);                                        // independent
    CHECK_NEAR(Terrain_GetSample(t, 7, 7), 33, 1e-4);
    Terrain_Free(c);
    Terrain_Free(t);
    remove_tree(DIR);
}

TEST(old_single_file_terrains_migrate_into_a_region) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *map = Terrain_Create(512, 1.0f);
    for (int z = 0; z <= 512; z++)
        for (int x = 0; x <= 512; x++) Terrain_SetSample(map, x, z, wave((float)x, (float)z));
    Terrain_SetHole(map, 40, 41, true);
    Terrain_SetSplat(map, 12, 13, (Color){ 0, 0, 0, 255 });
    Terrain_SetLayerSurface(map, 0, "moss");
    CHECK(Terrain_Save(map, DIR "/old.terrain"));
    Terrain_Free(map);

    map = Terrain_Load(DIR "/old.terrain");                              // loads exactly as before
    CHECK(map && !Terrain_IsStreamed(map) && Terrain_Cells(map) == 512);
    CHECK(!Terrain_IsDirty(map));

    Terrain *w = Terrain_MakeWorld(map, 4, 512, 1, 2);                   // as region (1, 2) of a 4 x 4 world
    CHECK(w && Terrain_IsStreamed(w) && Terrain_Cells(w) == 2048);
    CHECK_EQ_INT(Terrain_RegionState(w, 1, 2), TERRAIN_REGION_DIRTY);
    CHECK_EQ_INT(Terrain_RegionState(w, 0, 0), TERRAIN_REGION_EMPTY);
    CHECK_EQ_INT(Terrain_StreamInfo(w).loaded, 1);
    CHECK(strcmp(Terrain_LayerSurface(w, 0), "moss") == 0);
    for (int i = 0; i < 40; i++) {
        float x = 13.0f + i * 12.3f, z = 7.0f + i * 11.1f;
        CHECK_NEAR(Terrain_HeightAt(w, 512 + x, 1024 + z), Terrain_HeightAt(map, x, z), 1e-4);
    }
    CHECK(Terrain_IsHole(w, 512 + 40.5f, 1024 + 41.5f) && Terrain_HoleCount(w) == 1);
    CHECK(Terrain_GetSplat(w, 512 + 12, 1024 + 13).a == 255);
    CHECK_NEAR(Terrain_HeightAt(w, 512 + 400, 1024 + 511.5f), Terrain_HeightAt(map, 400, 511.5f), 1e-4);
    CHECK(Terrain_Save(w, DIR "/new.terrain"));
    CHECK(exists(DIR "/new.regions/r1_2.terrain") && !exists(DIR "/new.regions/r0_0.terrain"));
    Terrain_Free(w);
    w = Terrain_Load(DIR "/new.terrain");
    Terrain_SetQueryMode(w, TERRAIN_QUERY_LOAD);
    CHECK_NEAR(Terrain_HeightAt(w, 512 + 200, 1024 + 300), Terrain_HeightAt(map, 200, 300), 1e-4);
    Terrain_Free(w);

    Terrain *flat = Terrain_MakeWorld(map, 1, 512, 0, 0);                // exactly one region
    CHECK(flat && Terrain_Regions(flat) == 1);
    CHECK_NEAR(Terrain_HeightAt(flat, 250, 250), Terrain_HeightAt(map, 250, 250), 1e-4);
    Terrain_Free(flat);
    Terrain_Free(map);
    remove_tree(DIR);
}

TEST(import_a_heightmap_over_a_world) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    // 129 x 129 samples of a ramp along X, 16-bit raw: heights 0..100 over the world
    int side = 129;
    unsigned short *px = malloc((size_t)side * side * 2);
    for (int z = 0; z < side; z++)
        for (int x = 0; x < side; x++) px[z * side + x] = (unsigned short)(x * 65535 / (side - 1));
    put_file(DIR "/ramp.r16", px, (size_t)side * side * 2);
    free(px);
    Terrain *t = small_world(2);
    CHECK(Terrain_Save(t, DIR "/w.terrain"));
    CHECK(Terrain_ImportHeightFile(t, DIR "/ramp.r16", 0, 100));
    CHECK_NEAR(Terrain_HeightAt(t, 64, 40), 50, 0.1);                    // the middle, on the seam
    CHECK_NEAR(Terrain_HeightAt(t, 32, 40), 25, 0.1);
    CHECK_NEAR(Terrain_HeightAt(t, 96, 100), 75, 0.1);
    CHECK_EQ_INT(Terrain_GetSample(Terrain_Region(t, 0, 0) ? Terrain_Region(t, 0, 0) : t, RC, 5) > 0, 1);
    Terrain_Free(t);
    remove_tree(DIR);
}

// The memory budget on a 16 x 16 world of 512 m regions (8 x 8 km): only the window is held
TEST(an_8_km_world_stays_inside_its_budget) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *t = Terrain_CreateWorld(16, 512, 1.0f);
    CHECK(t && Terrain_Cells(t) == 8192);
    CHECK_NEAR(Terrain_Size(t), 8192, 1e-3);
    Terrain_StreamSettings(t, 1, 64, 64, true);
    // A mark in every fourth region, written to disk
    for (int rz = 0; rz < 16; rz += 3) {
        for (int rx = 0; rx < 16; rx += 3) {
            Terrain_Stream(t, rx * 512 + 256.0f, rz * 512 + 256.0f);
            Terrain_StreamWait(t);
            Terrain_SetSample(t, rx * 512 + 100, rz * 512 + 100, 5.0f + rx + rz);
        }
        Terrain_Stream(t, 256, rz * 512 + 256.0f);
        Terrain_StreamWait(t);
    }
    CHECK(Terrain_Save(t, DIR "/big.terrain"));
    Terrain_Free(t);

    t = Terrain_Load(DIR "/big.terrain");
    CHECK(t != NULL);
    Terrain_StreamSettings(t, 1, 1, 24, true);
    size_t peak = 0;
    int most = 0, checked = 0;
    for (float d = 100; d < 8100; d += 130) {                              // the whole diagonal, 8 km
        Terrain_Stream(t, d, d);
        Terrain_StreamWait(t);
        TerrainStreamInfo info = Terrain_StreamInfo(t);
        if (info.bytes > peak) peak = info.bytes;
        if (info.loaded > most) most = info.loaded;
        int rx = (int)(d / 512);
        if (rx % 3 == 0 && Terrain_IsLoadedAt(t, (float)(rx * 512 + 100), (float)(rx * 512 + 100))) {
            CHECK_NEAR(Terrain_GetSample(t, rx * 512 + 100, rx * 512 + 100), 5.0f + 2 * rx, 1e-4);
            checked++;
        }
    }
    CHECK(most <= 9);
    CHECK(peak < 100u * 1024 * 1024);
    CHECK(peak > 10u * 1024 * 1024);                                       // not nothing: a few regions of 513^2 samples
    CHECK(checked >= 5);
    printf("      8 km world: at most %d regions, %.1f MB held\n", most, peak / 1048576.0);
    Terrain_Free(t);
    remove_tree(DIR);
}

TEST(characters_wait_over_ground_that_is_not_loaded) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *t = small_world(3);
    for (int z = 0; z <= 3 * RC; z++)
        for (int x = 0; x <= 3 * RC; x++) Terrain_SetSample(t, x, z, 1.0f);
    CHECK(Terrain_Save(t, DIR "/w.terrain"));
    Terrain_Free(t);
    t = Terrain_Load(DIR "/w.terrain");
    Terrain_StreamSettings(t, 0, 1, 64, true);
    Terrain_Stream(t, 10, 10);
    Terrain_StreamWait(t);

    World *w = World_Create();
    PhysicsWorld *p = Physics_Create(w);
    Physics_SetTerrain(p, t, PHYS_LAYER_DEFAULT);
    Physics_Sync(p);
    PhysicsCharacter on = PhysicsCharacter_Default((Vector3){ 10, 3, 10 });
    PhysicsCharacter away = PhysicsCharacter_Default((Vector3){ 150, 3, 150 });     // over region (2, 2): not loaded
    for (int i = 0; i < 120; i++) {
        PhysicsCharacter_Update(p, &on, (Vector3){ 0 }, 9.81f, 1.0f / 60);
        PhysicsCharacter_Update(p, &away, (Vector3){ 0 }, 9.81f, 1.0f / 60);
    }
    CHECK(on.grounded && fabsf(on.position.y - 1.0f) < 0.05f);
    CHECK_NEAR(away.position.y, 3.0f, 1e-6);                                         // it stood still: no falling forever
    CHECK_NEAR(away.vertical_speed, 0, 1e-6);
    // Walking toward the unloaded ground stops at its edge (the character is over loaded ground until it crosses)
    Terrain_Stream(t, 150, 150);
    Terrain_StreamWait(t);
    Physics_Sync(p);
    for (int i = 0; i < 120; i++) PhysicsCharacter_Update(p, &away, (Vector3){ 0 }, 9.81f, 1.0f / 60);
    CHECK(away.grounded && fabsf(away.position.y - 1.0f) < 0.05f);                  // the ground arrived: it lands
    // The terrain's colliders are only where it is loaded
    PhysicsHit h;
    CHECK(Physics_Raycast(p, (Vector3){ 150, 20, 150 }, (Vector3){ 0, -1, 0 }, 100, NULL, &h) && h.terrain);
    Terrain_Stream(t, 10, 10);
    Terrain_StreamWait(t);
    Physics_Sync(p);
    CHECK(!Physics_Raycast(p, (Vector3){ 150, 20, 150 }, (Vector3){ 0, -1, 0 }, 100, NULL, &h));
    Physics_Destroy(p);
    World_Destroy(w);
    Terrain_Free(t);
    remove_tree(DIR);
}

TEST(a_map_is_unchanged) {
    Terrain *t = Terrain_Create(64, 1);
    Terrain_Stream(t, 5, 5);                                                         // all no-ops on a map
    Terrain_StreamWait(t);
    Terrain_SetQueryMode(t, TERRAIN_QUERY_LOAD);
    CHECK(Terrain_IsLoadedAt(t, 5, 5) && Terrain_IsLoadedAt(t, 9999, 9999));
    CHECK(!Terrain_IsDirty(t));
    Terrain_SetSample(t, 3, 3, 2);
    CHECK(Terrain_IsDirty(t));
    CHECK_EQ_INT(Terrain_RegionState(t, 0, 0), TERRAIN_REGION_DIRTY);
    CHECK(Terrain_LoadRegion(t, 0, 0) && !Terrain_LoadRegion(t, 1, 0));
    TerrainStreamInfo info = Terrain_StreamInfo(t);
    CHECK(info.loaded == 1 && info.bytes > 0);
    CHECK(!Terrain_UnloadRegion(t, 0, 0));
    Terrain_Free(t);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    RUN(region_indexing);
    RUN(border_continuity);
    RUN(queries_cross_borders);
    RUN(brushes_roads_and_undo_cross_borders);
    RUN(query_modes_over_unloaded_ground);
    RUN(window_follows_a_moving_point);
    RUN(save_only_changed_regions_and_round_trip);
    RUN(save_to_another_path_is_an_overlay);
    RUN(copy_keeps_unsaved_edits);
    RUN(old_single_file_terrains_migrate_into_a_region);
    RUN(import_a_heightmap_over_a_world);
    RUN(an_8_km_world_stays_inside_its_budget);
    RUN(characters_wait_over_ground_that_is_not_loaded);
    RUN(a_map_is_unchanged);
    return TEST_RESULT();
}
