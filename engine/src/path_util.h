#ifndef ENGINE_PATH_UTIL_H
#define ENGINE_PATH_UTIL_H
// Path helpers shared by pack.c, vfs.c and export.c (private to the engine).
#include <stdbool.h>
#include <stddef.h>

#define PATH_UTIL_MAX 1024

// An absolute path with '/' between folders, no "." or ".." parts, no repeated or trailing
// slash ("/", "C:/" and "//server" style beginnings kept). Relative paths are taken from
// the working folder. False if it does not fit.
bool        Path_Normalize(const char *in, char *out, size_t cap);
// A relative path as stored inside a pack: '/' between folders, no "." parts. False for
// "..", absolute paths, drive letters and empty paths.
bool        Path_PackName(const char *in, char *out, size_t cap);
// 'full' with the folder 'dir' taken off its front ("" for dir itself); NULL if it is not
// inside dir. Both normalized.
const char *Path_Under(const char *full, const char *dir);
// The folder a path is in ("." when it has none).
void        Path_Parent(const char *path, char *out, size_t cap);
// strcmp, but ignoring ASCII case on Windows, whose file names do.
int         Path_Compare(const char *a, const char *b);
int         Path_CompareN(const char *a, const char *b, size_t n);

#endif
