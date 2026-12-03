#ifndef ENGINE_ASSET_IMPORT_H
#define ENGINE_ASSET_IMPORT_H
#include "engine/assets.h"
#include <stddef.h>

// The importers behind assets.c: one per asset type. Each reads a file already in memory.
#define ASSET_IMPORTER_VERSION 2           // bump to reimport everything

AssetType AssetImport_TypeOf(const char *path);

// Fills the import fields of 'out' (not guid/path/type). 'full' is the file on disk (a model
// reads its buffers next to it), 'root' the project folder for dependency paths. Dependency
// strings are malloc'd into out->deps (an array, also malloc'd). Returns false with
// 'err' set when the file is not a valid asset of its type; true with 'err' naming the
// missing files when it is valid but some file it needs is not there (else err is "").
bool AssetImport_Run(AssetType type, const char *full, const char *root,
                     const unsigned char *data, size_t size, AssetInfo *out, char *err, size_t errsize);

#endif
