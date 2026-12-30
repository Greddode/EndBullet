#ifndef ENGINE_MATERIAL_CACHE_H
#define ENGINE_MATERIAL_CACHE_H
// Materials (material.h) and textures loaded for drawing, once per file, shared by every
// model cache. Paths are relative to root, or asset references. Files that change on disk
// are loaded again by MatCache_ReloadChanged.
#include "engine/material.h"
#include <raylib.h>

typedef struct {
    SurfaceMaterial m;
    Texture2D albedo, rough, normal, metallic, occlusion, emission, height, detail, detail_normal;    // id 0: none. A packed map is rough, metallic and occlusion at once
    Texture2D map[4];             // the material's map0..3 (for its own shader)
} LoadedMaterial;

const LoadedMaterial *MatCache_Material(const char *root, const char *path);   // NULL for "" or a missing file
Texture2D             MatCache_Texture(const char *root, const char *path);    // id 0 if missing
void                  MatCache_ReloadChanged(void);
void                  MatCache_Clear(void);                                     // unloads everything
#endif
