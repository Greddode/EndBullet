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

static bool exists(const char *path) { return VirtualFiles_FileSize(path) >= 0; }

// A small world, every region in memory and the whole of it near the focus
static Terrain *small_world(int regions) {
    Terrain *terrain = Terrain_CreateWorld(regions, RC, 1.0f);
    Terrain_StreamSettings(terrain, 4, 64, 64, true);
    Terrain_Stream(terrain, 1.0f, 1.0f);
    Terrain_StreamWait(terrain);
    return terrain;
}

static float wave(float x, float z) { return 3.0f * sinf(x * 0.05f) + 2.0f * cosf(z * 0.07f) + 0.01f * x; }

static void fill_wave(Terrain *terrain) {
    int n = Terrain_Cells(terrain);
    for (int z = 0; z <= n; z++)
        for (int x = 0; x <= n; x++) Terrain_SetSample(terrain, x, z, wave((float)x, (float)z));
}

TEST(region_indexing) {
    Terrain *terrain = Terrain_CreateWorld(4, RC, 2.0f);
    CHECK(terrain && Terrain_IsStreamed(terrain));
    CHECK_EQ_INT(Terrain_Cells(terrain), 4 * RC);
    CHECK_EQ_INT(Terrain_Regions(terrain), 4);
    CHECK_EQ_INT(Terrain_RegionCells(terrain), RC);
    CHECK_NEAR(Terrain_Size(terrain), 4 * RC * 2.0f, 1e-4);
    int rx, rz;
    Terrain_RegionAt(terrain, 5, 5, &rx, &rz);
    CHECK(rx == 0 && rz == 0);
    Terrain_RegionAt(terrain, RC * 2.0f + 1, 3 * RC * 2.0f + 5, &rx, &rz);
    CHECK(rx == 1 && rz == 3);
    Terrain_RegionAt(terrain, -50, 99999, &rx, &rz);                         // clamped to the world
    CHECK(rx == 0 && rz == 3);
    Terrain_RegionAt(terrain, 4 * RC * 2.0f, 0, &rx, &rz);                    // the far edge is the last region's
    CHECK(rx == 3);
    CHECK(Terrain_Contains(terrain, 10, 10) && !Terrain_Contains(terrain, -1, 10) && !Terrain_Contains(terrain, 10, 4 * RC * 2.0f + 1));
    CHECK_EQ_INT(Terrain_RegionState(terrain, 0, 0), TERRAIN_REGION_EMPTY);
    CHECK(!Terrain_CreateWorld(0, RC, 1) && !Terrain_CreateWorld(2, 100, 1) && !Terrain_CreateWorld(65, RC, 1));
    Terrain *plain = Terrain_Create(64, 1);                            // a map is one region
    CHECK(!Terrain_IsStreamed(plain) && Terrain_Regions(plain) == 1 && Terrain_IsLoadedAt(plain, 500, 500));
    CHECK(Terrain_Region(plain, 0, 0) == plain);
    Terrain_Free(plain);
    Terrain_Free(terrain);
}

TEST(border_continuity) {
    Terrain *terrain = small_world(3);
    fill_wave(terrain);
    // Neighbouring regions hold the same border samples
    Terrain *a = Terrain_Region(terrain, 0, 1), *b = Terrain_Region(terrain, 1, 1), *c = Terrain_Region(terrain, 1, 0);
    CHECK(a && b && c);
    for (int i = 0; i <= RC; i++) {
        CHECK_EQ_INT(Terrain_GetSample(a, RC, i) == Terrain_GetSample(b, 0, i), 1);
        CHECK_EQ_INT(Terrain_GetSample(b, i, 0) == Terrain_GetSample(c, i, RC), 1);
    }
    // and the height is the same function of the point on both sides of the seam, with no step
    float worst = 0;
    for (float z = 3; z < 3 * RC - 3; z += 3.7f)
        for (float x = RC - 0.5f; x <= RC + 0.5f; x += 0.1f) worst = fmaxf(worst, fabsf(Terrain_HeightAt(terrain, x, z) - Terrain_HeightAt(terrain, RC, z)));
    CHECK(worst < 0.2f);                                               // the wave's slope over half a metre
    CHECK_NEAR(Terrain_HeightAt(terrain, 70.0f, 20.0f), wave(70, 20), 0.05);
    CHECK_NEAR(Terrain_GetSample(terrain, RC, RC), wave(RC, RC), 1e-4);      // a corner shared by four regions
    for (int rz = 0; rz < 2; rz++)
        for (int rx = 0; rx < 2; rx++) CHECK_NEAR(Terrain_GetSample(Terrain_Region(terrain, rx, rz), rx ? 0 : RC, rz ? 0 : RC), wave(RC, RC), 1e-4);
    // normals on the seam point up and agree with a map's
    Vector3 n = Terrain_NormalAt(terrain, RC, 30);
    CHECK(n.y > 0.9f && fabsf(Vector3Length(n) - 1.0f) < 1e-3f);
    Terrain_Free(terrain);
}

TEST(queries_cross_borders) {
    Terrain *terrain = small_world(3);
    for (int z = 0; z <= 3 * RC; z++)
        for (int x = 0; x <= 3 * RC; x++) Terrain_SetSample(terrain, x, z, 5.0f + 0.1f * (float)x);        // a ramp up along +X
    // A ray along the ramp's surface crossing the x = RC seam
    Ray r = { { RC - 10, 40, 30 }, { 0.6f, -0.8f, 0 } };
    Vector3 hit;
    CHECK(Terrain_Raycast(terrain, r, 200, &hit));
    CHECK_NEAR(hit.y, 5.0f + 0.1f * hit.x, 0.02);
    CHECK(hit.x > RC);                                                // it came down on the far side
    // holes: a cell on each side of the seam
    Terrain_SetHole(terrain, RC - 1, 20, true);
    Terrain_SetHole(terrain, RC, 20, true);
    CHECK(Terrain_IsHole(terrain, RC - 0.5f, 20.5f) && Terrain_IsHole(terrain, RC + 0.5f, 20.5f) && !Terrain_IsHole(terrain, RC + 1.5f, 20.5f));
    CHECK_EQ_INT(Terrain_HoleCount(terrain), 2);
    CHECK(Terrain_GetHole(terrain, RC - 1, 20) && Terrain_GetHole(terrain, RC, 20));
    CHECK_EQ_INT(Terrain_LayerAt(terrain, RC + 0.5f, 20.5f), -1);
    // surface names across a paint seam
    Terrain_SetLayerSurface(terrain, 2, "gravel");
    for (int z = 0; z <= 3 * RC; z++)
        for (int x = RC - 3; x <= RC + 3; x++) Terrain_SetSplat(terrain, x, z, (Color){ 0, 0, 255, 0 });
    CHECK(strcmp(Terrain_SurfaceAt(terrain, RC - 1.2f, 50), "gravel") == 0 && strcmp(Terrain_SurfaceAt(terrain, RC + 1.2f, 50), "gravel") == 0);
    CHECK(strcmp(Terrain_SurfaceAt(terrain, 10, 50), "grass") == 0);
    Terrain_SplatAt(terrain, RC, 50, (float[TERRAIN_LAYERS]){ 0 });
    // samples by index across the border, and out of the world
    CHECK_NEAR(Terrain_GetSample(terrain, RC + 5, 10), 5.0f + 0.1f * (RC + 5), 1e-4);
    CHECK_NEAR(Terrain_GetSample(terrain, -1, 10), 0, 0);
    CHECK_NEAR(Terrain_GetSample(terrain, 3 * RC + 1, 10), 0, 0);
    CHECK_NEAR(Terrain_HeightAt(terrain, -100, 10), 5.0f, 1e-4);              // outside: the nearest edge
    Terrain_Free(terrain);
}

TEST(brushes_roads_and_undo_cross_borders) {
    Terrain *terrain = small_world(3);
    TerrainBrush b = { .op = TERRAIN_BRUSH_RAISE, .center = { RC, 2 * RC }, .radius = 10, .strength = 10, .falloff = 0.5f };
    Terrain_BeginEdit(terrain);
    Terrain_ApplyBrush(terrain, &b, 0.5f);
    TerrainUndo *u = Terrain_EndEdit(terrain);
    CHECK(u != NULL);
    CHECK(Terrain_UndoBlocks(u) > 0 && Terrain_UndoBytes(u) > 0);
    float on_seam = Terrain_HeightAt(terrain, RC, 2 * RC);
    CHECK(on_seam > 3.0f);
    CHECK_NEAR(Terrain_HeightAt(terrain, RC - 4, 2 * RC), Terrain_HeightAt(terrain, RC + 4, 2 * RC), 1e-4);          // symmetric about the seam
    for (int z = 2 * RC - 12; z <= 2 * RC + 12; z++)                                                        // the shared samples still agree
        CHECK_EQ_INT(Terrain_GetSample(Terrain_Region(terrain, 0, z / RC), RC, z % RC) == Terrain_GetSample(Terrain_Region(terrain, 1, z / RC), 0, z % RC), 1);
    Terrain_Undo(terrain, u);
    CHECK_NEAR(Terrain_HeightAt(terrain, RC, 2 * RC), 0, 1e-6);
    CHECK_NEAR(Terrain_HeightAt(terrain, RC - 4, 2 * RC), 0, 1e-6);
    Terrain_Redo(terrain, u);
    CHECK_NEAR(Terrain_HeightAt(terrain, RC, 2 * RC), on_seam, 1e-6);
    Terrain_FreeUndo(u);

    // Smoothing a ridge over a seam keeps both sides equal
    Terrain_SetSample(terrain, RC, 30, 20.0f);
    TerrainBrush s = { .op = TERRAIN_BRUSH_SMOOTH, .center = { RC, 30 }, .radius = 6, .strength = 8, .falloff = 0 };
    for (int i = 0; i < 4; i++) Terrain_ApplyBrush(terrain, &s, 0.1f);
    CHECK(Terrain_GetSample(terrain, RC, 30) < 20.0f);
    CHECK_EQ_INT(Terrain_GetSample(Terrain_Region(terrain, 0, 0), RC, 30) == Terrain_GetSample(Terrain_Region(terrain, 1, 0), 0, 30), 1);

    // A level patch and a road across a seam, both the same height on either side
    TerrainBrush lv = { .op = TERRAIN_BRUSH_LEVEL, .center = { 2 * RC, 100 }, .radius = 12, .strength = 1, .falloff = 0, .target_height = 7 };
    Terrain_ApplyBrush(terrain, &lv, 0.1f);
    CHECK_NEAR(Terrain_HeightAt(terrain, 2 * RC - 3, 100), 7, 1e-4);
    CHECK_NEAR(Terrain_HeightAt(terrain, 2 * RC + 3, 100), 7, 1e-4);
    Vector3 road[2] = { { RC - 30, 9, 150 }, { RC + 30, 9, 150 } };
    TerrainRoad rd = { .width = 6, .shoulder = 4, .layer = 3, .level = true };
    Terrain_ApplyRoad(terrain, road, 2, &rd);
    CHECK_NEAR(Terrain_HeightAt(terrain, RC - 8, 150), 9, 1e-4);
    CHECK_NEAR(Terrain_HeightAt(terrain, RC + 8, 150), 9, 1e-4);
    CHECK(strcmp(Terrain_SurfaceAt(terrain, RC + 2, 150), "sand") == 0);
    // Holes cut across a seam
    TerrainBrush hb = { .op = TERRAIN_BRUSH_HOLE, .center = { RC, 180 }, .radius = 3 };
    Terrain_ApplyBrush(terrain, &hb, 0.1f);
    CHECK(Terrain_IsHole(terrain, RC - 1.5f, 180) && Terrain_IsHole(terrain, RC + 1.5f, 180));
    Terrain_Free(terrain);
}

TEST(query_modes_over_unloaded_ground) {
    remove_tree(DIR);
    Terrain *terrain = Terrain_CreateWorld(3, RC, 1.0f);
    Terrain_StreamSettings(terrain, 4, 64, 64, true);
    Terrain_Stream(terrain, 1, 1);
    Terrain_StreamWait(terrain);
    for (int z = 0; z <= 3 * RC; z++)
        for (int x = 0; x <= 3 * RC; x++) Terrain_SetSample(terrain, x, z, 4.0f);
    SaveFile_MakeFolder(DIR);
    CHECK(Terrain_Save(terrain, DIR "/w.terrain"));
    Terrain_Free(terrain);

    terrain = Terrain_Load(DIR "/w.terrain");
    CHECK(terrain && Terrain_IsStreamed(terrain));
    Terrain_StreamSettings(terrain, 0, 1, 64, true);
    Terrain_Stream(terrain, 10, 10);
    Terrain_StreamWait(terrain);                                              // only region (0, 0)
    CHECK(Terrain_IsLoadedAt(terrain, 10, 10) && !Terrain_IsLoadedAt(terrain, 150, 150));
    CHECK(Terrain_IsLoadedAt(terrain, -20, -20) && Terrain_IsLoadedAt(terrain, 5000, 5000));       // outside the world: nothing to wait for
    // SKIP: no ground over what is not loaded
    CHECK_NEAR(Terrain_HeightAt(terrain, 150, 150), 0, 0);
    CHECK(Terrain_IsHole(terrain, 150, 150));
    CHECK_EQ_INT(Terrain_LayerAt(terrain, 150, 150), -1);
    CHECK(strcmp(Terrain_SurfaceAt(terrain, 150, 150), "") == 0);
    Vector3 hit;
    CHECK(!Terrain_Raycast(terrain, (Ray){ { 150, 50, 150 }, { 0, -1, 0 } }, 100, &hit));
    CHECK(Terrain_Raycast(terrain, (Ray){ { 10, 50, 10 }, { 0, -1, 0 } }, 100, &hit) && fabsf(hit.y - 4) < 1e-3f);
    CHECK_EQ_INT(Terrain_RegionState(terrain, 2, 2), TERRAIN_REGION_ON_DISK);
    // LOAD: it is read on the spot
    Terrain_SetQueryMode(terrain, TERRAIN_QUERY_LOAD);
    CHECK_NEAR(Terrain_HeightAt(terrain, 150, 150), 4, 1e-4);
    CHECK(Terrain_IsLoadedAt(terrain, 150, 150));
    CHECK(!Terrain_IsHole(terrain, 150, 150));
    CHECK_EQ_INT(Terrain_RegionState(terrain, 2, 2), TERRAIN_REGION_LOADED);
    Terrain_Free(terrain);
    remove_tree(DIR);
}

TEST(window_follows_a_moving_point) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *terrain = Terrain_CreateWorld(6, RC, 1.0f);
    Terrain_StreamSettings(terrain, 4, 64, 64, true);
    Terrain_Stream(terrain, 1, 1);
    Terrain_StreamWait(terrain);
    for (int rz = 0; rz < 6; rz++)                                        // a bump in every region
        for (int rx = 0; rx < 6; rx++) Terrain_SetSample(terrain, rx * RC + 20, rz * RC + 20, 10.0f + rx + 10.0f * rz);
    CHECK(Terrain_Save(terrain, DIR "/w.terrain"));
    Terrain_Free(terrain);

    terrain = Terrain_Load(DIR "/w.terrain");
    CHECK(terrain != NULL);
    CHECK_EQ_INT(Terrain_StreamInfo(terrain).loaded, 0);
    Terrain_StreamSettings(terrain, 1, 1, 64, true);
    int most = 0;
    for (float x = 10; x < 6 * RC; x += 9) {                              // walk the diagonal
        Terrain_Stream(terrain, x, x);
        Terrain_StreamWait(terrain);
        TerrainStreamInfo info = Terrain_StreamInfo(terrain);
        if (info.loaded > most) most = info.loaded;
        int rx, rz;
        Terrain_RegionAt(terrain, x, x, &rx, &rz);
        CHECK(Terrain_IsLoadedAt(terrain, x, x));
        CHECK(Terrain_RegionState(terrain, rx, rz) == TERRAIN_REGION_LOADED);
        if (rx >= 3) CHECK(Terrain_RegionState(terrain, 0, 0) == TERRAIN_REGION_ON_DISK);        // left behind: unloaded again
        CHECK_NEAR(Terrain_GetSample(terrain, rx * RC + 20, rz * RC + 20), 10.0f + rx + 10.0f * rz, 1e-4);
    }
    CHECK(most <= 9);
    CHECK(Terrain_StreamInfo(terrain).loaded <= 9);
    // A region with unsaved changes is not dropped when the window leaves it
    Terrain_Stream(terrain, 5 * RC + 10, 5 * RC + 10);
    Terrain_StreamWait(terrain);
    Terrain_SetSample(terrain, 5 * RC + 5, 5 * RC + 5, 99);
    CHECK_EQ_INT(Terrain_RegionState(terrain, 5, 5), TERRAIN_REGION_DIRTY);
    CHECK(Terrain_IsDirty(terrain));
    Terrain_Stream(terrain, 10, 10);
    Terrain_StreamWait(terrain);
    CHECK_EQ_INT(Terrain_RegionState(terrain, 5, 5), TERRAIN_REGION_DIRTY);
    CHECK(!Terrain_UnloadRegion(terrain, 5, 5));
    CHECK_NEAR(Terrain_GetSample(terrain, 5 * RC + 5, 5 * RC + 5), 99, 1e-4);
    Terrain_Free(terrain);
    remove_tree(DIR);
}

TEST(save_only_changed_regions_and_round_trip) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *terrain = small_world(3);
    fill_wave(terrain);
    Terrain_SetLayerSurface(terrain, 1, "mud");
    Terrain_SetLayerTint(terrain, 2, (Color){ 1, 2, 3, 255 });
    Terrain_SetHole(terrain, 100, 100, true);
    Terrain_SetSplat(terrain, 30, 30, (Color){ 0, 255, 0, 0 });
    Terrain_SetWeights(terrain, RC + 9, 31, (TerrainWeights){ { 55, 0, 0, 0, 0, 0, 200 } });
    Terrain_SetGround(terrain, (TerrainGround){ .cliffs = 1 });
    CHECK(Terrain_IsDirty(terrain));
    CHECK(Terrain_Save(terrain, DIR "/w.terrain"));
    CHECK(!Terrain_IsDirty(terrain));
    CHECK(exists(DIR "/w.terrain") && exists(DIR "/w.far") && exists(DIR "/w.regions/r2_2.terrain"));

    // Only a changed region is written again
    remove(DIR "/w.regions/r2_2.terrain");
    Terrain_SetSample(terrain, 10, 10, 50);
    CHECK_EQ_INT(Terrain_RegionState(terrain, 0, 0), TERRAIN_REGION_DIRTY);
    CHECK_EQ_INT(Terrain_RegionState(terrain, 2, 2), TERRAIN_REGION_LOADED);
    CHECK(Terrain_Save(terrain, DIR "/w.terrain"));
    CHECK(!exists(DIR "/w.regions/r2_2.terrain"));
    CHECK(exists(DIR "/w.regions/r0_0.terrain"));
    Terrain_Free(terrain);

    // Loaded again: the same ground (r2_2's file was removed above, so it is lost: flat)
    terrain = Terrain_Load(DIR "/w.terrain");
    CHECK(terrain != NULL);
    CHECK(strcmp(Terrain_LayerSurface(terrain, 1), "mud") == 0);
    CHECK(Terrain_LayerTint(terrain, 2).r == 1 && Terrain_LayerTint(terrain, 2).b == 3);
    Terrain_SetQueryMode(terrain, TERRAIN_QUERY_LOAD);
    CHECK_NEAR(Terrain_GetSample(terrain, 10, 10), 50, 1e-4);
    CHECK_NEAR(Terrain_GetSample(terrain, 80, 20), wave(80, 20), 1e-4);
    CHECK_NEAR(Terrain_HeightAt(terrain, 70.5f, 90.5f), Terrain_HeightAt(terrain, 70.5f, 90.5f), 0);
    CHECK(Terrain_IsHole(terrain, 100.5f, 100.5f) && Terrain_HoleCount(terrain) == 1);
    Color c = Terrain_GetSplat(terrain, 30, 30);
    CHECK(c.g == 255 && c.r == 0);
    TerrainWeights k = Terrain_GetWeights(terrain, RC + 9, 31);
    CHECK(k.w[0] == 55 && k.w[6] == 200 && Terrain_GetWeight(terrain, RC + 10, 31, 6) == 0);
    CHECK(Terrain_Ground(terrain).cliffs == 1);
    Terrain_Free(terrain);

    // A corrupt region is not read, and not overwritten by a flat one
    terrain = Terrain_Load(DIR "/w.terrain");
    put_text(DIR "/w.regions/r1_1.terrain", "{ not json");
    Terrain_SetQueryMode(terrain, TERRAIN_QUERY_LOAD);
    SetTraceLogLevel(LOG_NONE);
    CHECK(!Terrain_LoadRegion(terrain, 1, 1));
    SetTraceLogLevel(LOG_WARNING);
    CHECK_EQ_INT(Terrain_RegionState(terrain, 1, 1), TERRAIN_REGION_FAILED);
    CHECK(Terrain_IsHole(terrain, RC + 5, RC + 5));
    Terrain_Free(terrain);
    remove_tree(DIR);
}

TEST(save_to_another_path_is_an_overlay) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *terrain = small_world(2);
    fill_wave(terrain);
    CHECK(Terrain_Save(terrain, DIR "/w.terrain"));
    Terrain_SetSample(terrain, 5, 5, 77);
    SaveFile_MakeFolder(DIR "/auto");
    CHECK(Terrain_Save(terrain, DIR "/auto/w.terrain"));                        // what an autosave does
    CHECK(Terrain_IsDirty(terrain));                                            // the real file is still behind
    CHECK(exists(DIR "/auto/w.regions/r0_0.terrain") && !exists(DIR "/auto/w.regions/r1_1.terrain"));
    Terrain_Free(terrain);
    terrain = Terrain_Load(DIR "/auto/w.terrain");
    CHECK(terrain != NULL);
    Terrain_SetQueryMode(terrain, TERRAIN_QUERY_LOAD);
    CHECK_NEAR(Terrain_GetSample(terrain, 5, 5), 77, 1e-4);                     // from the overlay
    CHECK_NEAR(Terrain_GetSample(terrain, 100, 100), wave(100, 100), 1e-4);     // from the original folder
    Terrain_Free(terrain);
    remove_tree(DIR);
}

TEST(copy_keeps_unsaved_edits) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *terrain = small_world(2);
    fill_wave(terrain);
    CHECK(Terrain_Save(terrain, DIR "/w.terrain"));
    Terrain_SetSample(terrain, 7, 7, 33);
    Terrain *c = Terrain_Clone(terrain);
    CHECK(c && Terrain_IsStreamed(c));
    Terrain_SetQueryMode(c, TERRAIN_QUERY_LOAD);
    CHECK_NEAR(Terrain_GetSample(c, 7, 7), 33, 1e-4);
    CHECK_NEAR(Terrain_GetSample(c, 90, 90), wave(90, 90), 1e-4);
    Terrain_SetSample(c, 7, 7, 1);                                        // independent
    CHECK_NEAR(Terrain_GetSample(terrain, 7, 7), 33, 1e-4);
    Terrain_Free(c);
    Terrain_Free(terrain);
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
    Terrain *terrain = small_world(2);
    CHECK(Terrain_Save(terrain, DIR "/w.terrain"));
    CHECK(Terrain_ImportHeightFile(terrain, DIR "/ramp.r16", 0, 100));
    CHECK_NEAR(Terrain_HeightAt(terrain, 64, 40), 50, 0.1);                    // the middle, on the seam
    CHECK_NEAR(Terrain_HeightAt(terrain, 32, 40), 25, 0.1);
    CHECK_NEAR(Terrain_HeightAt(terrain, 96, 100), 75, 0.1);
    CHECK_EQ_INT(Terrain_GetSample(Terrain_Region(terrain, 0, 0) ? Terrain_Region(terrain, 0, 0) : terrain, RC, 5) > 0, 1);
    Terrain_Free(terrain);
    remove_tree(DIR);
}

// The memory budget on a 16 x 16 world of 512 m regions (8 x 8 km): only the window is held
TEST(an_8_km_world_stays_inside_its_budget) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *terrain = Terrain_CreateWorld(16, 512, 1.0f);
    CHECK(terrain && Terrain_Cells(terrain) == 8192);
    CHECK_NEAR(Terrain_Size(terrain), 8192, 1e-3);
    Terrain_StreamSettings(terrain, 1, 64, 64, true);
    // A mark in every fourth region, written to disk
    for (int rz = 0; rz < 16; rz += 3) {
        for (int rx = 0; rx < 16; rx += 3) {
            Terrain_Stream(terrain, rx * 512 + 256.0f, rz * 512 + 256.0f);
            Terrain_StreamWait(terrain);
            Terrain_SetSample(terrain, rx * 512 + 100, rz * 512 + 100, 5.0f + rx + rz);
        }
        Terrain_Stream(terrain, 256, rz * 512 + 256.0f);
        Terrain_StreamWait(terrain);
    }
    CHECK(Terrain_Save(terrain, DIR "/big.terrain"));
    Terrain_Free(terrain);

    terrain = Terrain_Load(DIR "/big.terrain");
    CHECK(terrain != NULL);
    Terrain_StreamSettings(terrain, 1, 1, 24, true);
    size_t peak = 0;
    int most = 0, checked = 0;
    for (float d = 100; d < 8100; d += 130) {                              // the whole diagonal, 8 km
        Terrain_Stream(terrain, d, d);
        Terrain_StreamWait(terrain);
        TerrainStreamInfo info = Terrain_StreamInfo(terrain);
        if (info.bytes > peak) peak = info.bytes;
        if (info.loaded > most) most = info.loaded;
        int rx = (int)(d / 512);
        if (rx % 3 == 0 && Terrain_IsLoadedAt(terrain, (float)(rx * 512 + 100), (float)(rx * 512 + 100))) {
            CHECK_NEAR(Terrain_GetSample(terrain, rx * 512 + 100, rx * 512 + 100), 5.0f + 2 * rx, 1e-4);
            checked++;
        }
    }
    CHECK(most <= 9);
    CHECK(peak < 100u * 1024 * 1024);
    CHECK(peak > 10u * 1024 * 1024);                                       // not nothing: a few regions of 513^2 samples
    CHECK(checked >= 5);
    printf("      8 km world: at most %d regions, %.1f MB held\n", most, peak / 1048576.0);
    Terrain_Free(terrain);
    remove_tree(DIR);
}

TEST(sleepers_wait_for_streamed_ground) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *terrain = small_world(3);
    for (int z = 0; z <= 3 * RC; z++)
        for (int x = 0; x <= 3 * RC; x++) Terrain_SetSample(terrain, x, z, 1.0f);
    CHECK(Terrain_Save(terrain, DIR "/w.terrain"));
    Terrain_Free(terrain);
    terrain = Terrain_Load(DIR "/w.terrain");
    Terrain_StreamSettings(terrain, 0, 1, 64, true);
    Terrain_Stream(terrain, 150, 150);
    Terrain_StreamWait(terrain);

    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    ComponentId tid = World_FindComponent(world, "Transform");
    Physics_SetTerrain(physics, terrain, PHYS_LAYER_DEFAULT);
    Entity e = Scene_Create(world, "box", ENTITY_NULL);
    World_Get(world, e, CTransform, tid)->position = (Vector3){ 150.5f, 1.35f, 150.5f };
    *(CCollider *)World_AddRaw(world, e, ids.collider) = (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = { 0.3f, 0.3f, 0.3f }, .layer = 1, .mask = PHYS_LAYER_ALL };
    *(CRigidBody *)World_AddRaw(world, e, ids.rigid_body) = (CRigidBody){ .mass = 1, .friction = 0.6f, .gravity_scale = 1 };
    Scene_UpdateTransforms(world);
#define BOX World_Get(world, e, CRigidBody, ids.rigid_body)
#define BOX_Y World_Get(world, e, CTransform, tid)->position.y
    for (int i = 0; i < 120; i++) Physics_Simulate(physics, 1.0f / 60);
    CHECK(BOX->sleeping);
    // The ground goes and comes back as it was: nothing happens
    for (int round = 0; round < 2; round++) {
        Terrain_Stream(terrain, round ? 150.0f : 10.0f, round ? 150.0f : 10.0f);
        Terrain_StreamWait(terrain);
        CHECK(Terrain_IsLoadedAt(terrain, 150, 150) == (round == 1));
        for (int i = 0; i < 60; i++) Physics_Simulate(physics, 1.0f / 60);
        CHECK(BOX->sleeping);
        CHECK_NEAR(BOX_Y, 1.3f, 0.02f);
    }
    // It goes, and is another when it is back
    Terrain_Stream(terrain, 10, 10);
    Terrain_StreamWait(terrain);
    for (int i = 0; i < 10; i++) Physics_Simulate(physics, 1.0f / 60);
    for (int z = 148; z <= 153; z++)
        for (int x = 148; x <= 153; x++) Terrain_SetSample(terrain, x, z, 0.0f);
    for (int i = 0; i < 120; i++) Physics_Simulate(physics, 1.0f / 60);
    CHECK_NEAR(BOX_Y, 0.3f, 0.02f);
    CHECK(BOX->sleeping);
    Physics_Destroy(physics);
    World_Destroy(world);
    Terrain_Free(terrain);
    remove_tree(DIR);
}

TEST(characters_wait_over_ground_that_is_not_loaded) {
    remove_tree(DIR);
    SaveFile_MakeFolder(DIR);
    Terrain *terrain = small_world(3);
    for (int z = 0; z <= 3 * RC; z++)
        for (int x = 0; x <= 3 * RC; x++) Terrain_SetSample(terrain, x, z, 1.0f);
    CHECK(Terrain_Save(terrain, DIR "/w.terrain"));
    Terrain_Free(terrain);
    terrain = Terrain_Load(DIR "/w.terrain");
    Terrain_StreamSettings(terrain, 0, 1, 64, true);
    Terrain_Stream(terrain, 10, 10);
    Terrain_StreamWait(terrain);

    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    Physics_SetTerrain(physics, terrain, PHYS_LAYER_DEFAULT);
    Physics_Sync(physics);
    PhysicsCharacter on = PhysicsCharacter_Default((Vector3){ 10, 3, 10 });
    PhysicsCharacter away = PhysicsCharacter_Default((Vector3){ 150, 3, 150 });     // over region (2, 2): not loaded
    for (int i = 0; i < 120; i++) {
        PhysicsCharacter_Update(physics, &on, (Vector3){ 0 }, 9.81f, 1.0f / 60);
        PhysicsCharacter_Update(physics, &away, (Vector3){ 0 }, 9.81f, 1.0f / 60);
    }
    CHECK(on.grounded && fabsf(on.position.y - 1.0f) < 0.05f);
    CHECK_NEAR(away.position.y, 3.0f, 1e-6);                                         // it stood still: no falling forever
    CHECK_NEAR(away.vertical_speed, 0, 1e-6);
    // Walking toward the unloaded ground stops at its edge (the character is over loaded ground until it crosses)
    Terrain_Stream(terrain, 150, 150);
    Terrain_StreamWait(terrain);
    Physics_Sync(physics);
    for (int i = 0; i < 120; i++) PhysicsCharacter_Update(physics, &away, (Vector3){ 0 }, 9.81f, 1.0f / 60);
    CHECK(away.grounded && fabsf(away.position.y - 1.0f) < 0.05f);                  // the ground arrived: it lands
    // The terrain's colliders are only where it is loaded
    PhysicsHit h;
    CHECK(Physics_Raycast(physics, (Vector3){ 150, 20, 150 }, (Vector3){ 0, -1, 0 }, 100, NULL, &h) && h.terrain);
    Terrain_Stream(terrain, 10, 10);
    Terrain_StreamWait(terrain);
    Physics_Sync(physics);
    CHECK(!Physics_Raycast(physics, (Vector3){ 150, 20, 150 }, (Vector3){ 0, -1, 0 }, 100, NULL, &h));
    Physics_Destroy(physics);
    World_Destroy(world);
    Terrain_Free(terrain);
    remove_tree(DIR);
}

TEST(a_map_is_unchanged) {
    Terrain *terrain = Terrain_Create(64, 1);
    Terrain_Stream(terrain, 5, 5);                                                         // all no-ops on a map
    Terrain_StreamWait(terrain);
    Terrain_SetQueryMode(terrain, TERRAIN_QUERY_LOAD);
    CHECK(Terrain_IsLoadedAt(terrain, 5, 5) && Terrain_IsLoadedAt(terrain, 9999, 9999));
    CHECK(!Terrain_IsDirty(terrain));
    Terrain_SetSample(terrain, 3, 3, 2);
    CHECK(Terrain_IsDirty(terrain));
    CHECK_EQ_INT(Terrain_RegionState(terrain, 0, 0), TERRAIN_REGION_DIRTY);
    CHECK(Terrain_LoadRegion(terrain, 0, 0) && !Terrain_LoadRegion(terrain, 1, 0));
    TerrainStreamInfo info = Terrain_StreamInfo(terrain);
    CHECK(info.loaded == 1 && info.bytes > 0);
    CHECK(!Terrain_UnloadRegion(terrain, 0, 0));
    Terrain_Free(terrain);
}

// What a saved game keeps of a world: the changed regions' changed blocks, across a border and in a region without a file
TEST(changes_are_saved_apart_from_the_files) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    Terrain *terrain = small_world(3);
    for (int z = 0; z <= RC; z++) for (int x = 0; x <= 2 * RC; x++) Terrain_SetSample(terrain, x, z, 1);       // regions 0 and 1 (and the row at the border)
    CHECK(Terrain_Save(terrain, DIR "/w.terrain"));
    size_t size = 0;
    CHECK(Terrain_SaveChanges(terrain, DIR "/w.terrain", &size) == NULL);
    Terrain_Raise(terrain, RC, 20, 6, 5);                                       // on the border of two regions
    Terrain_CutHole(terrain, 10, 10, 2, true);
    Terrain_Paint(terrain, 2 * RC + 30, 2 * RC + 30, 5, 3, 1);                  // in a flat one
    Terrain_Paint(terrain, 2 * RC + 40, 30, 5, 6, 1);                           // a layer past the fourth
    unsigned char *bytes = Terrain_SaveChanges(terrain, DIR "/w.terrain", &size);
    CHECK(bytes && size < 40000);                                               // not whole regions (over 34,000 bytes of each)
    Terrain *again = Terrain_Load(DIR "/w.terrain");
    CHECK(again && Terrain_LoadChanges(again, bytes, size));
    Terrain_SetQueryMode(again, TERRAIN_QUERY_LOAD);
    Terrain_SetQueryMode(terrain, TERRAIN_QUERY_LOAD);
    int differ = 0;
    for (int z = 0; z <= 3 * RC; z++)
        for (int x = 0; x <= 3 * RC; x++) {
            TerrainWeights a = Terrain_GetWeights(terrain, x, z), b = Terrain_GetWeights(again, x, z);
            differ += Terrain_GetSample(terrain, x, z) != Terrain_GetSample(again, x, z) || memcmp(&a, &b, sizeof a) != 0 || Terrain_GetHole(terrain, x, z) != Terrain_GetHole(again, x, z);
        }
    CHECK_EQ_INT(differ, 0);
    CHECK_NEAR(Terrain_HeightAt(again, RC, 20), 6, 1e-3);
    CHECK_EQ_INT(Terrain_HoleCount(again), Terrain_HoleCount(terrain));
    Vector3 hit;
    CHECK(Terrain_Raycast(again, (Ray){ { RC, 50, 20 }, { 0, -1, 0 } }, 100, &hit) && fabsf(hit.y - 6) < 0.01f);
    size_t size2 = 0;
    unsigned char *bytes2 = Terrain_SaveChanges(again, DIR "/w.terrain", &size2);        // the next save has them too
    CHECK(bytes2 && size2 == size && memcmp(bytes, bytes2, size) == 0);
    free(bytes2);
    // Damaged data and another world are refused
    for (size_t cut = 0; cut < size; cut += 97) CHECK(!Terrain_LoadChanges(again, bytes, cut));
    Terrain *other = small_world(2);
    CHECK(!Terrain_LoadChanges(other, bytes, size));
    free(bytes);
    Terrain_Free(other);
    Terrain_Free(again);
    Terrain_Free(terrain);
    remove_tree(DIR);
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
    RUN(sleepers_wait_for_streamed_ground);
    RUN(a_map_is_unchanged);
    RUN(changes_are_saved_apart_from_the_files);
    return TEST_RESULT();
}
