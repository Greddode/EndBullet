// The Level brush, roads along a path, and water queries. No window needed.
#include "test.h"
#include "engine/terrain.h"
#include "engine/water.h"
#include "engine/scene.h"
#include <raylib.h>
#include <math.h>

static Terrain *hilly(void) {
    Terrain *terrain = Terrain_Create(64, 1.0f);
    for (int z = 0; z <= 64; z++)
        for (int x = 0; x <= 64; x++) Terrain_SetSample(terrain, x, z, 5.0f + 3.0f * sinf(x * 0.3f) + 2.0f * cosf(z * 0.25f));
    return terrain;
}

TEST(level_brush_makes_a_plateau) {
    Terrain *terrain = hilly();
    TerrainBrush b = { .op = TERRAIN_BRUSH_LEVEL, .center = { 32, 32 }, .radius = 10, .falloff = 0.5f, .target_height = 7.0f };
    Terrain_BeginEdit(terrain);
    Terrain_ApplyBrush(terrain, &b, 0.016f);
    TerrainUndo *u = Terrain_EndEdit(terrain);
    CHECK(u != NULL);
    for (int i = 0; i < 360; i += 30) {                            // everywhere in the inner half: exactly flat at 7
        float a = i * DEG2RAD;
        int x = (int)roundf(32 + 4.5f * cosf(a)), z = (int)roundf(32 + 4.5f * sinf(a));
        CHECK_NEAR(Terrain_GetSample(terrain, x, z), 7.0, 1e-4);
    }
    CHECK_NEAR(Terrain_GetSample(terrain, 32, 32), 7.0, 1e-4);
    float before = 5.0f + 3.0f * sinf(45 * 0.3f) + 2.0f * cosf(32 * 0.25f);
    CHECK_NEAR(Terrain_GetSample(terrain, 45, 32), before, 1e-4);        // outside the brush: untouched
    Terrain_Undo(terrain, u);
    CHECK_NEAR(Terrain_GetSample(terrain, 33, 33), 5.0 + 3.0 * sin(33 * 0.3) + 2.0 * cos(33 * 0.25), 1e-4);
    Terrain_FreeUndo(u);
    Terrain_Free(terrain);
}

TEST(road_levels_blends_and_paints) {
    Terrain *terrain = hilly();
    Vector3 pts[3] = { { 10, 4, 32 }, { 30, 8, 32 }, { 50, 8, 40 } };
    TerrainRoad r = { .width = 4, .shoulder = 6, .layer = 1, .level = true };
    Terrain_BeginEdit(terrain);
    Terrain_ApplyRoad(terrain, pts, 3, &r);
    TerrainUndo *u = Terrain_EndEdit(terrain);
    CHECK(u != NULL);
    CHECK_NEAR(Terrain_GetSample(terrain, 20, 32), 6.0, 1e-3);           // halfway up the first leg: 4 -> 8
    CHECK_NEAR(Terrain_GetSample(terrain, 20, 33), 6.0, 1e-3);           // within half the width: the same
    CHECK_NEAR(Terrain_GetSample(terrain, 30, 32), 8.0, 1e-3);
    float far_old = 5.0f + 3.0f * sinf(20 * 0.3f) + 2.0f * cosf(45 * 0.25f);
    CHECK_NEAR(Terrain_GetSample(terrain, 20, 45), far_old, 1e-4);       // 13 m away: untouched
    float old_mid = 5.0f + 3.0f * sinf(20 * 0.3f) + 2.0f * cosf(37 * 0.25f);   // 5 m from the line: on the shoulder
    float mid = Terrain_GetSample(terrain, 20, 37);
    CHECK(mid != old_mid && (mid - old_mid) * (6.0f - old_mid) > 0);       // pulled toward the road's height, not past it
    Color c = Terrain_GetSplat(terrain, 20, 32);
    CHECK(c.g == 255 && c.r == 0 && c.b == 0 && c.a == 0);         // the road's layer
    CHECK(Terrain_GetSplat(terrain, 20, 36).g < 5);                       // not beside it (past the soft edge)
    Terrain_Undo(terrain, u);
    CHECK_NEAR(Terrain_GetSample(terrain, 20, 32), 5.0 + 3.0 * sin(20 * 0.3) + 2.0 * cos(32 * 0.25), 1e-4);
    CHECK(Terrain_GetSplat(terrain, 20, 32).r == 255);
    Terrain_FreeUndo(u);
    // paint only: heights stay
    TerrainRoad p = { .width = 4, .layer = 3, .level = false };
    float h = Terrain_GetSample(terrain, 20, 32);
    Terrain_ApplyRoad(terrain, pts, 3, &p);
    CHECK_NEAR(Terrain_GetSample(terrain, 20, 32), h, 0);
    CHECK(Terrain_GetSplat(terrain, 20, 32).a == 255);
    Terrain_ApplyRoad(terrain, pts, 1, &p);                               // one point: nothing
    Terrain_ApplyRoad(terrain, NULL, 3, &p);
    Terrain_Free(terrain);
}

TEST(water_levels_and_depth) {
    World *world = World_Create();
    Scene_Register(world);
    ComponentId wid = World_FindComponent(world, "Water");
    CHECK(wid != COMPONENT_NONE);
    CHECK_NEAR(Water_LevelAt(world, 0, 0), WATER_NONE, 0);
    Entity lake = Scene_Create(world, "Lake", ENTITY_NULL);
    CWater *a = World_AddRaw(world, lake, wid);
    Reflect_SetDefaults(&CWaterType, a);
    a->size = (Vector2){ 100, 60 };
    Scene_SetWorldPosition(world, lake, (Vector3){ 50, 10, 30 });
    Entity pond = Scene_Create(world, "Pond", ENTITY_NULL);
    CWater *b = World_AddRaw(world, pond, wid);
    Reflect_SetDefaults(&CWaterType, b);
    b->size = (Vector2){ 10, 10 };
    Scene_SetWorldPosition(world, pond, (Vector3){ 50, 12, 30 });
    Scene_UpdateTransforms(world);
    CHECK_NEAR(Water_LevelAt(world, 10, 30), 10, 1e-5);                 // the lake
    CHECK_NEAR(Water_LevelAt(world, 50, 30), 12, 1e-5);                 // the pond sits higher: it wins
    CHECK_NEAR(Water_LevelAt(world, 101, 30), WATER_NONE, 0);           // past the lake's edge
    CHECK_NEAR(Water_LevelAt(world, 50, 61), WATER_NONE, 0);
    CHECK_NEAR(Water_Depth(world, (Vector3){ 10, 7.5f, 30 }), 2.5, 1e-5);
    CHECK(Water_Contains(world, (Vector3){ 10, 9.9f, 30 }));
    CHECK(!Water_Contains(world, (Vector3){ 10, 10.1f, 30 }));          // above it
    CHECK(!Water_Contains(world, (Vector3){ 200, 0, 30 }));             // not over any water
    CHECK_NEAR(Water_Depth(world, (Vector3){ 10, 11, 30 }), 0, 0);

    CHECK_NEAR(Water_WaveAt(world, 10, 30), 10, 1e-5);                  // calm
    float depth = -1;
    CHECK(!Water_Around(world, (Vector3){ 10, 7, 30 }, &depth));        // not a clear one
    a->clarity = 5; a->waves = 2;
    CHECK(Water_Around(world, (Vector3){ 10, 7, 30 }, &depth) == a && depth > 1 && depth < 6);
    CHECK(!Water_Around(world, (Vector3){ 10, 13, 30 }, &depth));
    CHECK_NEAR(Water_WaveAt(world, 200, 30), WATER_NONE, 0);
    float low = 1e9f, high = -1e9f, sum = 0;
    int n = 0;
    for (float z = 1; z < 59; z += 1.3f) for (float x = 1; x < 44; x += 1.3f, n++) {
        const float h = Water_WaveAt(world, x, z);
        low = fminf(low, h); high = fmaxf(high, h); sum += h;
    }
    CHECK(high - low > 1 && high - low < 3.5f);                         // about 'waves' from the lowest to the highest
    CHECK_NEAR(sum / (float)n, 10, 0.25);                               // around the water's own height
    World_Destroy(world);
}

int main(void) {
    RUN(level_brush_makes_a_plateau);
    RUN(road_levels_blends_and_paints);
    RUN(water_levels_and_depth);
    return TEST_RESULT();
}
