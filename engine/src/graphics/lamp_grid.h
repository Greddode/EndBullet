#ifndef ENGINE_LAMP_GRID_H
#define ENGINE_LAMP_GRID_H
// Which lamps reach which place, so that a pixel looks only at the few near it (lighting.c).
//
// Four boxes of cells lie around the eye, each three times as large as the one inside it. A cell has the list of the lamps
// that reach into it. A place belongs to the smallest box it is in; what lies outside the largest belongs to its nearest cell.
//
// Everything is in one table of 4-number texels, LAMP_WIDTH to a row, that the shaders read:
//     LAMP_CELLS cells     column and row of the first texel of its list, how many lamps are in it
//     count * LAMP_TEXELS  the lamps, filled in by the caller
//     the lists            four lamp numbers to a texel
// The numbers must survive as 16-bit floats: whole ones up to 2048.
#include <raylib.h>

#define LAMP_WIDTH  768
#define LAMP_ROWS   96                  // the most a table takes
#define LAMP_LEVELS 4
#define LAMP_NX     16                  // cells of a box (the shader in lighting.c has the same numbers)
#define LAMP_NY     8
#define LAMP_NZ     16
#define LAMP_CELLS  (LAMP_LEVELS * LAMP_NX * LAMP_NY * LAMP_NZ)
#define LAMP_TEXELS 6

typedef struct { Vector3 at; float reach; } LampReach;               // a sphere round everything the lamp lights
typedef struct { float level[LAMP_LEVELS][4]; int rows; } LampGrid;  // each box's lowest corner and the size of its cells; rows in use

// Writes the cells and the lists into table (LAMP_ROWS * LAMP_WIDTH * 4 floats). count: at most LIGHT_MAX
void LampGrid_Build(const LampReach *lamps, int count, Vector3 eye, float *table, LampGrid *grid);
int  LampGrid_Cell(const LampGrid *grid, Vector3 p);                 // as the shader finds it
#endif
