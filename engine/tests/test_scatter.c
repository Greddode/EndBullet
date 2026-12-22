// Scatter: placing by rules, erasing, chunks, the file, and the component.
#include "test.h"
#include "test_files.h"
#include "engine/scatter.h"
#include "engine/scene.h"
#include "engine/terrain.h"
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DIR "test_scatter_tmp"

static ScatterRules rules(float density, uint32_t seed) {
    return (ScatterRules){ .density = density, .min_scale = 1, .max_scale = 1, .max_slope = 90, .seed = seed };
}

TEST(fill_is_repeatable_and_dense_enough) {
    Scatter_FreeAll();
    ScatterSet *a = Scatter_Get(DIR, "a.scatter"), *b = Scatter_Get(DIR, "b.scatter");
    ScatterRules r = rules(10, 7);                       // 10 per 100 m2 over 100 x 100 m = 1000
    int na = Scatter_FillRect(a, NULL, 0, 0, 100, 100, &r), nb = Scatter_FillRect(b, NULL, 0, 0, 100, 100, &r);
    CHECK_EQ_INT(na, nb);
    CHECK(na >= 990 && na <= 1010);
    for (int i = 0; i < na; i++) {
        CHECK(ScatterSet_Items(a)[i].x == ScatterSet_Items(b)[i].x && ScatterSet_Items(a)[i].z == ScatterSet_Items(b)[i].z);
        CHECK(ScatterSet_Items(a)[i].x >= 0 && ScatterSet_Items(a)[i].x <= 100);
    }
    ScatterSet *c = Scatter_Get(DIR, "c.scatter");
    r.seed = 8;
    Scatter_FillRect(c, NULL, 0, 0, 100, 100, &r);
    CHECK(ScatterSet_Items(c)[0].x != ScatterSet_Items(a)[0].x);      // another seed, another forest
    Scatter_FreeAll();
}

TEST(rules_slope_height_spacing_and_scale) {
    Scatter_FreeAll();
    Terrain *terrain = Terrain_Create(64, 1.0f);               // 64 m square; a ramp up in x, flat in z: 1 m rise per 2 m
    for (int z = 0; z <= Terrain_Cells(terrain); z++)
        for (int x = 0; x <= Terrain_Cells(terrain); x++) Terrain_SetSample(terrain, x, z, x < 32 ? 0.0f : (float)(x - 32) * 0.5f);
    ScatterSet *s = Scatter_Get(DIR, "rules.scatter");
    ScatterRules r = rules(20, 3);
    r.max_slope = 10;                                     // the ramp is ~27 degrees: only the flat half
    int n = Scatter_FillRect(s, terrain, 0, 0, 64, 64, &r);
    CHECK(n > 100);
    for (int i = 0; i < n; i++) {
        CHECK(ScatterSet_Items(s)[i].x < 33.5f);
        CHECK_NEAR(ScatterSet_Items(s)[i].y, Terrain_HeightAt(terrain, ScatterSet_Items(s)[i].x, ScatterSet_Items(s)[i].z), 1e-4);
    }
    ScatterSet_Clear(s);
    r = rules(20, 3);
    r.min_height = 4; r.max_height = 100;                 // only the high end of the ramp
    n = Scatter_FillRect(s, terrain, 0, 0, 64, 64, &r);
    CHECK(n > 0);
    for (int i = 0; i < n; i++) CHECK(ScatterSet_Items(s)[i].y >= 4);
    ScatterSet_Clear(s);
    r = rules(30, 5);
    r.min_spacing = 3;
    n = Scatter_FillRect(s, terrain, 0, 0, 20, 20, &r);
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++) {
            float dx = ScatterSet_Items(s)[i].x - ScatterSet_Items(s)[j].x, dz = ScatterSet_Items(s)[i].z - ScatterSet_Items(s)[j].z;
            CHECK(dx * dx + dz * dz >= 9 - 1e-3f);
        }
    ScatterSet_Clear(s);
    r = rules(20, 9);
    r.min_scale = 0.5f; r.max_scale = 2;
    n = Scatter_FillCircle(s, terrain, 16, 16, 10, &r);        // a disc of 10 m: ~63 expected
    CHECK(n > 40 && n < 90);
    for (int i = 0; i < n; i++) {
        const ScatterInstance *p = &ScatterSet_Items(s)[i];
        CHECK(p->scale >= 0.5f && p->scale <= 2);
        CHECK((p->x - 16) * (p->x - 16) + (p->z - 16) * (p->z - 16) <= 100.01f);
    }
    Terrain_Free(terrain);
    Scatter_FreeAll();
}

TEST(erase_and_chunks) {
    Scatter_FreeAll();
    ScatterSet *s = Scatter_Get(DIR, "chunks.scatter");
    ScatterRules r = rules(10, 1);
    int n = Scatter_FillRect(s, NULL, -50, -50, 50, 50, &r);
    const ScatterChunk *ch;
    int nc = ScatterSet_Chunks(s, &ch);
    CHECK(nc >= 9 && nc <= 16);                           // 100 m over 32 m chunks
    int total = 0;
    const ScatterInstance *sorted = ScatterSet_Sorted(s);
    for (int i = 0; i < nc; i++) {
        total += ch[i].count;
        for (int k = 0; k < ch[i].count; k++) {
            const ScatterInstance *p = &sorted[ch[i].first + k];
            CHECK(p->x >= ch[i].min_x && p->x <= ch[i].max_x && p->z >= ch[i].min_z && p->z <= ch[i].max_z);
        }
    }
    CHECK_EQ_INT(total, n);
    unsigned v = ScatterSet_Version(s);
    int gone = ScatterSet_Erase(s, 0, 0, 10);
    CHECK(gone > 15 && gone < 60);                         // ~31 expected (a 314 m2 disc, 10 per 100 m2)
    CHECK(ScatterSet_Version(s) > v);
    CHECK_EQ_INT(ScatterSet_Count(s), n - gone);
    nc = ScatterSet_Chunks(s, &ch);                        // rebuilt after the change
    total = 0;
    for (int i = 0; i < nc; i++) total += ch[i].count;
    CHECK_EQ_INT(total, n - gone);
    CHECK_EQ_INT(ScatterSet_Erase(s, 1000, 1000, 5), 0);
    Scatter_FreeAll();
}

TEST(file_round_trip) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    Scatter_FreeAll();
    ScatterSet *s = Scatter_Get(DIR, "scatter/forest.scatter");
    ScatterSet_Add(s, (ScatterInstance){ 1, 2, 3, 0.5f, 1.5f });
    ScatterSet_Add(s, (ScatterInstance){ -4, 5, 6, 1.0f, 0.75f });
    CHECK(ScatterSet_Dirty(s));
    CHECK_EQ_INT(Scatter_SaveDirty(), 1);
    CHECK(!ScatterSet_Dirty(s));
    Scatter_FreeAll();
    s = Scatter_Get(DIR, "scatter/forest.scatter");
    CHECK_EQ_INT(ScatterSet_Count(s), 2);
    CHECK(ScatterSet_Items(s)[1].x == -4 && ScatterSet_Items(s)[1].scale == 0.75f);
    CHECK(!ScatterSet_Dirty(s));
    put_text(DIR "/scatter/bad.scatter", "not a scatter file at all");        // damaged: empty, with a message
    CHECK_EQ_INT(ScatterSet_Count(Scatter_Get(DIR, "scatter/bad.scatter")), 0);
    ScatterSet *none = Scatter_Get(DIR, "scatter/none.scatter");         // a file that does not exist: empty
    CHECK_EQ_INT(ScatterSet_Count(none), 0);
    Scatter_FreeAll();
    remove_tree(DIR);
}

TEST(component_registered_and_lua_functions_by_entity) {
    Scatter_FreeAll();
    World *world = World_Create();
    Scene_Register(world);
    ComponentId id = World_FindComponent(world, "Scatter");
    CHECK(id != COMPONENT_NONE);
    Entity entity = Scene_Create(world, "Trees", ENTITY_NULL);
    CScatter *c = World_AddRaw(world, entity, id);
    Reflect_SetDefaults(&CScatterType, c);
    snprintf(c->data, sizeof c->data, "trees.scatter");
    Scatter_SetRoot(DIR);
    Scatter_Add(world, entity, (Vector3){ 1, 0, 1 }, 0, 1);
    Scatter_Add(world, entity, (Vector3){ 50, 0, 50 }, 0, 1);
    CHECK_EQ_INT(Scatter_Count(world, entity), 2);
    CHECK_EQ_INT(Scatter_Erase(world, entity, (Vector3){ 0, 0, 0 }, 5), 1);
    CHECK_EQ_INT(Scatter_Count(world, entity), 1);
    Scatter_Clear(world, entity);
    CHECK_EQ_INT(Scatter_Count(world, entity), 0);
    CHECK_EQ_INT(Scatter_Count(world, ENTITY_NULL), 0);
    World_Destroy(world);
    Scatter_FreeAll();
}

TEST(fill_skips_terrain_holes) {
    Scatter_FreeAll();
    Terrain *terrain = Terrain_Create(64, 1.0f);
    for (int z = 20; z < 40; z++)
        for (int x = 20; x < 40; x++) Terrain_SetHole(terrain, x, z, true);
    ScatterSet *s = Scatter_Get(DIR, "holes.scatter");
    ScatterRules r = rules(20, 9);
    int n = Scatter_FillRect(s, terrain, 0, 0, 64, 64, &r);
    CHECK(n > 100);
    for (int i = 0; i < n; i++) {
        const ScatterInstance *it = &ScatterSet_Items(s)[i];
        CHECK(!(it->x >= 20 && it->x < 40 && it->z >= 20 && it->z < 40));       // none over the hole
    }
    Terrain_Free(terrain);
    Scatter_FreeAll();
}

int main(void) {
    RUN(fill_is_repeatable_and_dense_enough);
    RUN(rules_slope_height_spacing_and_scale);
    RUN(erase_and_chunks);
    RUN(fill_skips_terrain_holes);
    RUN(file_round_trip);
    RUN(component_registered_and_lua_functions_by_entity);
    return TEST_RESULT();
}
