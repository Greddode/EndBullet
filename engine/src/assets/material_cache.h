#ifndef ENGINE_MATERIAL_CACHE_H
#define ENGINE_MATERIAL_CACHE_H
// Materials (material.h) and textures loaded for drawing, once per file, shared by every
// model cache. Paths are relative to root, or asset references. Files that change on disk
// are loaded again by MatCache_ReloadChanged.
#include "engine/material.h"
#include "engine/render.h"
#include "assets/texture_cook.h"
#include <raylib.h>

typedef struct {
    SurfaceMaterial m;
    Texture2D albedo, rough, normal, metallic, occlusion, emission, height, detail, detail_normal;    // id 0: none. A packed map is rough, metallic and occlusion at once
    Texture2D map[4];             // the material's map0..3 (for its own shader)
} LoadedMaterial;

const LoadedMaterial *MatCache_Material(const char *root, const char *path);   // NULL for "" or a missing file
// A picture for one kind of map (use: TEX_..., texture_cook.h), compressed. A large one that was not made ready yet is made on
// other threads: until then the image is one plain pixel, and the same id then shows the picture. id 0 if missing
Texture2D             MatCache_Surface(const char *root, const char *path, int use);
void                  MatCache_Frame(void);              // once a frame: shows what got ready, follows the quality settings
bool                  MatCache_Busy(void);               // some are still being made
unsigned              MatCache_Ready(void);              // how many were, so far
void                  MatCache_Wait(void);               // until all are, and shows them
int                   MatCache_Left(void);
// Makes a picture ready from RGBA8 pixels (malloc'd: taken) on another thread, keeps it at path and shows it in image
void                  MatCache_Compress(unsigned char *rgba, int w, int h, int use, const char *path, RenderImage image);
// Other work on the same threads, counted with the pictures: work(data, stop) runs on one, then done(data, ok) here, in a later
// MatCache_Frame. done with ok false: it was not run, only to be freed
void                  MatCache_Run(void (*work)(void *data, atomic_bool *stop), void (*done)(void *data, bool ok), void *data);
void                  MatCache_Sampling(RenderImage image);          // filtered as the quality settings say
// Streaming: what is drawn says how many pixels across a picture shows (its largest size on the screen, times how often it repeats).
// Pictures are then kept as sharp as that needs and no sharper (Quality texture_streaming, texture_budget). Any frame, any number of times
void                  MatCache_Want(unsigned image, float pixels);
unsigned              MatCache_Settled(void);          // counts the times pictures became sharper and no more were on the way (what is made from them may be made again)
void                  MatCache_StreamStats(size_t *bytes, int *pictures);   // what streamed pictures take on the card, and how many there are
unsigned char        *MatCache_Pixels(unsigned id, int *w, int *h);  // a small RGBA8 version of a surface's picture (free it), or NULL
// What a material's maps are read as
enum { MATMAP_ALBEDO, MATMAP_ROUGH, MATMAP_NORMAL, MATMAP_METALLIC, MATMAP_OCCLUSION, MATMAP_EMISSION, MATMAP_HEIGHT, MATMAP_DETAIL, MATMAP_DETAIL_NORMAL, MATMAP_USER, MATMAPS = MATMAP_USER + 4 };
const char           *MatCache_MapOf(const SurfaceMaterial *m, int map, int *use);     // its path ("": none) and TEX_... use
Texture2D             MatCache_Texture(const char *root, const char *path);    // id 0 if missing
void                  MatCache_ReloadChanged(void);
void                  MatCache_Clear(void);                                     // unloads everything
#endif
