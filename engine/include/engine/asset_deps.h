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
#include <stddef.h>

typedef struct AssetDependencies AssetDependencies;

AssetDependencies *AssetDependencies_Build(const char *root, const AssetDatabase *database);   // db may be NULL
void       AssetDependencies_Free(AssetDependencies *d);
int        AssetDependencies_EdgeCount(const AssetDependencies *d);

// The files 'path' uses / the files that use 'path'. Fills up to 'max' paths (valid until
// the graph is freed) and returns how many there are in all. 'path' is relative or a
// "guid:..." reference.
int        AssetDependencies_Uses(const AssetDependencies *d, const char *path, const char **out, int max);
int        AssetDependencies_UsedBy(const AssetDependencies *d, const char *path, const char **out, int max);

// ---------- Moving files ----------
// GUID references survive a move by themselves; paths do not. After a file or folder moved
// from 'from' to 'to' (project-relative), these put the new place into what named the old.

// The path 'path' names after the move: true (and the new path in out) when it is 'from'
// or lies under the folder 'from'.
bool       AssetDependencies_MovedPath(const char *path, const char *from, const char *to, char *out, size_t size);
// The text with each quoted string that names a moved path replaced (escaped as it was not:
// paths are plain). NULL when nothing changed; else free() it. *count: strings replaced.
char      *AssetDependencies_ReplaceInText(const char *text, const char *from, const char *to, int *count);
// Rewrites every text file of the graph that uses 'from' or anything under it (the graph
// must be built before the move; a user that moved too is found at its new place). Calls
// on_file (may be NULL) for each file changed and returns how many changed.
int        AssetDependencies_Retarget(const AssetDependencies *d, const char *root, const char *from, const char *to,
                              void (*on_file)(const char *rel, void *user), void *user);
#endif
