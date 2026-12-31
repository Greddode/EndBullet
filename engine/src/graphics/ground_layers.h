#ifndef ENGINE_GROUND_LAYERS_H
#define ENGINE_GROUND_LAYERS_H
// The pictures of a terrain's layers, all of one size in two images the ground's shader reads (terrain.c):
//   image[0]: colour, and height in alpha       image[1]: normal x and y, roughness, occlusion
// A layer names a picture or a material (.mat). They are made on MatCache's threads and kept in <project>/.ebcache/textures; an
// exported game's pack holds them as ground/<key>_a.dds and _b.dds. Private to the engine.
#include "engine/render.h"
#include "engine/terrain.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct { RenderImage image[2]; int slice[TERRAIN_LAYERS]; } GroundImages;      // slice: where a layer is in them + 1, 0: it has no pictures

void         GroundLayers_SetRoot(const char *root);         // the project the paths are in
GroundImages GroundLayers_Of(const Terrain *terrain);        // until new ones are made: what the terrain had before
void         GroundLayers_Clear(void);
// For an export: makes what these layers need, and gives each file with its name in the pack. False when add said so
bool         GroundLayers_Export(const char *root, const char *const path[TERRAIN_LAYERS], bool (*add)(void *data, const char *name, const char *file), void *data);
#endif
