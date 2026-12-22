#ifndef EDITOR_ADDON_PACK_H
#define EDITOR_ADDON_PACK_H
// Add-on packages: a folder with an addon.json packed into one .ebaddon file to hand to
// someone else, and unpacked into a project's addons folder. Knows nothing of the rest of the
// editor, so it can be tested on its own.
//
// The file is plain: "EBADDON1\n", then for each file a line "<size> <path>\n" and the bytes,
// then "end\n". Paths are relative with forward slashes. Installing refuses a path that leaves
// the add-on's folder (.., absolute, drive letters, backslashes) and a package without a valid
// addon.json, so an unpacked package can only ever write inside <addons>/<id>/.
#include <stdbool.h>
#include <stddef.h>

#define ADDON_PACK_EXT        ".ebaddon"
#define ADDON_PACK_MAX_FILES  512
#define ADDON_PACK_MAX_BYTES  (256 * 1024 * 1024)

// Packs every file under folder (it must hold an addon.json). False and why on failure.
bool AddonPack_Create(const char *folder, const char *out_file, char *why, size_t why_size);
// Unpacks into <addons_root>/<id>/ (id from the package's addon.json, copied to id_out, 64 bytes).
// An add-on already there is refused unless replace is set, in which case it is deleted first.
bool AddonPack_Install(const char *file, const char *addons_root, bool replace, char *id_out, char *why, size_t why_size);

// Every file under folder, as paths relative to it with forward slashes, sorted. Returns the
// count (up to max); each path fits in 256 bytes.
int  AddonPack_ListFiles(const char *folder, char (*out)[256], int max);
// Deletes a folder and everything under it
bool AddonPack_RemoveTree(const char *folder);
#endif
