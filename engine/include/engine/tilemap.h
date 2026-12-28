#ifndef ENGINE_TILEMAP_H
#define ENGINE_TILEMAP_H
#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "engine/script_bind.h"
#include "engine/ecs.h"
#include "engine/reflect.h"

// Tile maps: a grid of pictures in an entity's XY plane, one layer to an entity (more
// layers are more entities). The TileMap component names a tile set (.tileset: the picture
// cut into tiles, which of them are solid, autotile groups) and a map file (.tilemap: the
// cells, in 32 x 32 chunks). Cell (x, y) covers x*cell .. (x+1)*cell to the right and
// y*cell .. (y+1)*cell up, in the entity's own space. Sprites_Draw draws tile maps with
// the sprites, by layer and order; within one layer and order, before the y-sorted ones.
//
// A tile is a number: 0 is the set's top left, then along the row. -1 is no tile.

typedef struct {
    char    tileset[128];        // .tileset, relative to the project
    char    map[128];            // .tilemap, relative to the project
    float   cell;                // world units to a cell
    Color   tint;
    int32_t layer, order;
} CTileMap;

extern EB_DATA const TypeInfo CTileMapType;

// ---------- Tile sets ----------
//   { "texture": "assets/tiles.png", "columns": 4, "rows": 5, "solid": [3, 7],
//     "autotiles": [ { "name": "path", "tiles": [16 tiles] } ] }
// An autotile group picks among 16 tiles by which of the four neighbours are in the group:
// index = 1 above + 2 right + 4 below + 8 left.

#define TILESET_TILES     4096
#define TILESET_AUTOTILES 16

typedef struct { char name[48]; int tiles[16]; } Autotile;
typedef struct {
    char     texture[128];
    int      columns, rows;
    bool     smooth;
    uint8_t  solid[TILESET_TILES / 8];
    Autotile autotiles[TILESET_AUTOTILES];
    int      autotile_count;
} TileSet;

bool TileSet_Load(TileSet *set, const char *path);
bool TileSet_Save(const TileSet *set, const char *path);
bool TileSet_Solid(const TileSet *set, int tile);
void TileSet_SetSolid(TileSet *set, int tile, bool solid);
int  TileSet_AutotileOf(const TileSet *set, int tile);    // the group a tile belongs to, -1 none

// ---------- Cells ----------

#define TILE_CHUNK 32
typedef struct { int x, y; uint16_t cells[TILE_CHUNK * TILE_CHUNK]; } TileChunk;   // tile + 1, 0 = empty
typedef struct TileData { TileChunk **chunks; int chunk_count, chunk_cap, last; bool changed; } TileData;   // changed: TileData_Set did something since it was loaded

int  TileData_Get(const TileData *data, int x, int y);              // -1: empty
bool TileData_Set(TileData *data, int x, int y, int tile);          // -1 clears; true if it changed
void TileData_Free(TileData *data);
bool TileData_Load(TileData *data, const char *path);               // a missing file is an empty map
bool TileData_Save(const TileData *data, const char *path);

// ---------- Loaded files ----------
// Sets and maps are loaded once and shared by everything that names them. A script's
// changes to a map stay in memory; a new game session loads the files again.

void      TileMaps_SetRoot(const char *project_root);
TileSet  *TileMaps_Set(const char *name);       // NULL: no name, or it cannot be read
TileData *TileMaps_Data(const char *name);      // NULL: no name
const char *TileMaps_FullPath(const char *name);
void      TileMaps_Clear(void);                 // forget everything loaded
// For a saved game: the loaded map number i (0 up) if it was changed since it was read, and its name; *more: there are others after it.
// TileMaps_Restore puts such a map's cells back; TileMaps_Reload has every changed map as its file has it again.
const TileData *TileMaps_Changed(int i, const char **name, bool *more);
void      TileMaps_Restore(const char *name, const TileChunk *chunks, int count);
void      TileMaps_Reload(void);

// The cell a world point is in, for a map placed by the entity's WorldTransform
bool TileMap_CellAt(const World *world, Entity entity, Vector3 point, int *x, int *y);

// ---------- From scripts ----------

EB_SCRIPT int     TileMap_Get(World *world, Entity entity, int x, int y);                 // -1: empty
EB_SCRIPT bool    TileMap_Set(World *world, Entity entity, int x, int y, int tile);       // -1 clears
EB_SCRIPT void    TileMap_Fill(World *world, Entity entity, int x, int y, int width, int height, int tile);
EB_SCRIPT Vector2 TileMap_Cell(World *world, Entity entity, Vector3 point);               // the cell a world point is in
EB_SCRIPT bool    TileMap_Solid(World *world, Entity entity, int x, int y);               // a solid tile is there

#endif
