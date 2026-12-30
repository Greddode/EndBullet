#ifndef ENGINE_GRASS_INTERNAL_H
#define ENGINE_GRASS_INTERNAL_H
#include "engine/frustum.h"
#include "engine/grass.h"
#include "engine/scene_render.h"
#include "engine/terrain.h"

// Draws every Grass component (Scene_Draw does); returns the draw calls
int   Grass_Draw(const World *w, ModelCache *c, const Terrain *ground, const Frustum *view, Vector3 eye);
void  Grass_Clear(void);
// Copies of a model at these places, a batch at a time (in scene_render.c)
void  Scene_DrawCopies(ModelCache *c, const char *model, const char *material, const Matrix *places, int count);
// The tufts of one cell, for tests: x, y, z, size (0..1) and the ground's slope x, z each. Returns how many; out holds max of them
#define GRASS_CELL 8.0f
typedef struct { float x, y, z, size, slope_x, slope_z; } GrassTuft;
int   Grass_Grow(const CGrass *g, const Terrain *ground, Vector3 middle, int cell_x, int cell_z, GrassTuft *out, int max);
const char *grass_vs_source(void);
char       *grass_fs_source(void);               // free it
#endif
