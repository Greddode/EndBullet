#ifndef ENGINE_ASSET_DEPS_H
#define ENGINE_ASSET_DEPS_H
// Which project files use which: the answer to "what uses this asset".
//
// Building reads the project's text files that name other files (.scene .prefab .json .lua)
// for quoted strings. A string is a use when it is an asset reference ("guid:...", resolved
// through the asset database) or the project-relative path of a file that exists. Models
// also use the files their import found (AssetInfo.deps). A reference to a GUID the database
// does not know is kept as the "guid:..." text itself: a missing asset.
//
// Folders whose names start with '.', and build*, dist and extern at the top, are skipped.
// Paths are relative to the project, '/' separated. The graph is a snapshot: build it again
// after files change.
#include "engine/assets.h"

typedef struct AssetDeps AssetDeps;

AssetDeps *AssetDeps_Build(const char *root, const AssetDB *db);   // db may be NULL
void       AssetDeps_Free(AssetDeps *d);
int        AssetDeps_EdgeCount(const AssetDeps *d);

// The files 'path' uses / the files that use 'path'. Fills up to 'max' paths (valid until
// the graph is freed) and returns how many there are in all. 'path' is relative or a
// "guid:..." reference.
int        AssetDeps_Uses(const AssetDeps *d, const char *path, const char **out, int max);
int        AssetDeps_UsedBy(const AssetDeps *d, const char *path, const char **out, int max);
#endif
