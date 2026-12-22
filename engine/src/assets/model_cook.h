#ifndef ENGINE_MODEL_COOK_H
#define ENGINE_MODEL_COOK_H
// Cooked models: a model already turned into raylib's form (meshes, materials with their
// texture pixels, skeleton, animation clips) and written as one binary file, so loading it
// is reading arrays instead of parsing FBX / glTF / OBJ and decoding PNGs. Private to the
// engine (scene_render.c, export.c).
//
// WHERE. In a project: <project>/.ebcache/cooked/<hash of the model's path>.ebm, made by
// ModelCache the first time it loads the model from its source file, and used while the
// stamp still matches. In an exported pack: next to the model, as "<model path>.ebm".
// Textures are separate files beside the .ebm (<hash of the pixels>.ebt, raw RGBA), so
// models sharing an image share one file.
//
// THE STAMP is a hash of the format version, the source file's size and time, and each
// dependency's (from the asset database: .bin buffers, .mtl files, textures), so editing
// any of them cooks the model again. The file is raw little-endian structs, for the machine
// that wrote it: a pack is made for one platform.
#include <raylib.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "engine/assets.h"

#define MODEL_COOK_EXT     ".ebm"
#define MODEL_COOK_TEX_EXT ".ebt"     // a texture: <hash of its pixels>.ebt next to the .ebm files

// The cooked file's place in a project for a model path relative to it.
void     ModelCook_CachePath(const char *root, const char *rel, char *out, size_t size);
// The stamp for that model now (db may be NULL: then no dependencies count).
uint64_t ModelCook_Stamp(const char *root, const char *rel, const AssetDatabase *database);

// Writes the model and its clips (clips may be NULL). Reads textures back from the GPU.
bool     ModelCook_Write(const char *path, uint64_t stamp, const Model *m, const ModelAnimation *clips, int clip_count);
// Loads a cooked file whose stamp is 'stamp' (0: any). False (nothing loaded) when it is
// missing, stale or damaged. *clips is NULL when it has none (free with UnloadModelAnimations).
bool     ModelCook_Read(const char *path, uint64_t stamp, Model *out, ModelAnimation **clips, int *clip_count);
// The texture files a cooked model uses (full paths, next to it), up to max. For export.
int      ModelCook_Textures(const char *path, char (*out)[1100], int max);
// The file's stamp without loading it (0 if missing or not a cooked model).
uint64_t ModelCook_FileStamp(const char *path);

#endif
