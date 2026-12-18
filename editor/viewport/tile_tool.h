#ifndef EDITOR_TILE_TOOL_H
#define EDITOR_TILE_TOOL_H
// The tile tool: paints a game's Grid (engine/lua/grid.lua) in the viewport. A tile is an entity with a
// ContentRef (kind "tile") and a GridCell, as the game's Grid.set makes. The palette is the tile definitions
// in the project's content files (project.json "content"). Painting is undoable (scene_cmd.h).
#include <raylib.h>
#include <stdbool.h>

typedef enum { TILE_PAINT, TILE_ERASE, TILE_RECT, TILE_SELECT, TILE_PIECE } TileMode;

#define TILE_PALETTE_MAX 128
typedef struct {
    char id[48];
    char name[48];
    char prefab[192];
    bool solid;
} TilePaletteEntry;

typedef struct {
    int   mode;                 // TileMode
    int   selected;             // index into the palette
    int   rot;                  // quarter turns about Y
    int   floor;                // which floor is painted on
    float cell, floor_height;   // metres; kept in project.json
    bool  show_grid;
    bool  sel_valid;            // TILE_SELECT: the cells chosen to save as a piece (on 'floor')
    int   sel_x1, sel_y1, sel_x2, sel_y2;
    int   piece;                // TILE_PIECE: index into the piece list
} TileToolSettings;

void  TileTool_Init(void);
void  TileTool_Activate(void);                      // picks the tool and shows its panel
void  TileTool_Reload(void);                        // reads the palette from the content files, and the grid settings
void  TileTool_Frame(float dt);                     // painting in the viewport
void  TileTool_Draw3D(void);                        // the cursor cell, the tiles' cells (inside BeginMode3D)
TileToolSettings *TileTool_Settings(void);
int   TileTool_PaletteCount(void);
const TilePaletteEntry *TileTool_Palette(int i);
void  TileTool_SettingsChanged(void);               // writes cell sizes to project.json
void  TileTool_ResetStroke(void);
const char *TileTool_Hint(void);

// Pieces (tile_pieces.c): hand-made rooms saved as .piece files (engine/lua/pieces.lua reads them)
void  TileTool_ReloadPieces(void);                  // the project's "pieces" list
int   TileTool_PieceCount(void);
const char *TileTool_PieceName(int i);
bool  TileTool_SavePiece(const char *name);         // the selection becomes data/pieces/<name>.piece (listed in project.json)
bool  TileTool_StampPiece(int piece, int x, int y); // puts it down with its top-left at cell x, y, turned set.rot, as one undo step
void  TileTool_PieceSize(int piece, int *w, int *h);   // as turned by set.rot

// Used by tile_pieces.c
bool  TileTool_PlaceTile(const char *id, int x, int y, int floor, int rot);   // false: unknown tile or nothing changed
bool  TileTool_TileAt(int x, int y, int floor, char *id, int id_size, int *rot, bool *solid);

// The pure parts, for tests: the cell under a point on the plane, and its centre
void  TileTool_CellOf(float cell, float origin_x, float origin_z, float x, float z, int *cx, int *cy);
#endif
