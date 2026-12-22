#ifndef EDITOR_TILE_PAINT_H
#define EDITOR_TILE_PAINT_H
// Painting tile maps in the 2D view (tile_paint.c)
#include <raylib.h>
#include <stdbool.h>

bool TilePaint_Active(void);                 // painting is on and a tile map is selected
void TilePaint_Frame(bool hovered);          // instead of picking, while active
void TilePaint_Draw3D(void);                 // the cell under the mouse
void TilePaint_Stop(void);
bool TilePaint_CanStart(void);               // a tile map is selected
void TilePaint_Start(void);                  // the panel, and painting on
void TilePaint_CloseAll(void);               // the project closes
void TilePaint_NewMap(Vector3 at);           // a new entity with an empty map
void TilePaint_NewSet(const char *image);    // a .tileset beside an image

#endif
