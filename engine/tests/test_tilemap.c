// Tile maps: cells, files and the script functions
#include "test.h"
#include "engine/scene.h"
#include "engine/tilemap.h"
#include <stdio.h>
#include <string.h>

TEST(cells_keep_what_is_set_on_both_sides_of_zero) {
    TileData d = { 0 };
    CHECK(TileData_Get(&d, 5, 5) == -1);
    CHECK(TileData_Set(&d, 0, 0, 0) && TileData_Set(&d, -1, -1, 3) && TileData_Set(&d, 40, -33, 7));
    CHECK(!TileData_Set(&d, 0, 0, 0));                            // no change
    CHECK(TileData_Get(&d, 0, 0) == 0 && TileData_Get(&d, -1, -1) == 3 && TileData_Get(&d, 40, -33) == 7);
    CHECK(TileData_Set(&d, 0, 0, -1) && TileData_Get(&d, 0, 0) == -1);
    const char *path = "test_tilemap.tilemap";
    CHECK(TileData_Save(&d, path));
    TileData back = { 0 };
    CHECK(TileData_Load(&back, path));
    CHECK(back.chunk_count == 2 && TileData_Get(&back, -1, -1) == 3 && TileData_Get(&back, 40, -33) == 7);
    TileData_Free(&d);
    TileData_Free(&back);
    remove(path);
}

TEST(a_tile_set_saves_solids_and_autotiles) {
    static TileSet set, back;
    set = (TileSet){ .texture = "t.png", .columns = 4, .rows = 4, .autotile_count = 1 };
    TileSet_SetSolid(&set, 5, true);
    snprintf(set.autotiles[0].name, sizeof set.autotiles[0].name, "path");
    for (int i = 0; i < 16; i++) set.autotiles[0].tiles[i] = i;
    CHECK(TileSet_Save(&set, "test_tilemap.tileset"));
    CHECK(TileSet_Load(&back, "test_tilemap.tileset"));
    CHECK(TileSet_Solid(&back, 5) && !TileSet_Solid(&back, 4));
    CHECK(TileSet_AutotileOf(&back, 9) == 0 && TileSet_AutotileOf(&back, 99) == -1);
}

TEST(the_entity_functions_use_the_map_and_the_transform) {
    TileMaps_Clear();
    World *w = World_Create();
    SceneIds ids = Scene_Register(w);
    Entity e = Scene_Create(w, "ground", ENTITY_NULL);
    CTileMap *m = World_AddRaw(w, e, World_FindComponent(w, "TileMap"));
    snprintf(m->tileset, sizeof m->tileset, "test_tilemap.tileset");
    snprintf(m->map, sizeof m->map, "test_none.tilemap");
    m->cell = 2;
    ((CTransform *)World_GetRaw(w, e, ids.transform))->position = (Vector3){ 10, 0, 0 };
    Scene_UpdateTransforms(w);
    Vector2 cell = TileMap_Cell(w, e, (Vector3){ 9, 3, 0 });
    CHECK((int)cell.x == -1 && (int)cell.y == 1);
    TileMap_Fill(w, e, 0, 0, 3, 2, 5);
    CHECK(TileMap_Get(w, e, 2, 1) == 5 && TileMap_Get(w, e, 3, 1) == -1);
    CHECK(TileMap_Solid(w, e, 0, 0) && !TileMap_Solid(w, e, 9, 9));
    World_Destroy(w);
    TileMaps_Clear();
    remove("test_tilemap.tileset");
}

int main(void) {
    RUN(cells_keep_what_is_set_on_both_sides_of_zero);
    RUN(a_tile_set_saves_solids_and_autotiles);
    RUN(the_entity_functions_use_the_map_and_the_transform);
    return TEST_RESULT();
}
