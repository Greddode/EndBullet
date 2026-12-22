#ifndef EDITOR_ADDON_LOADER_H
#define EDITOR_ADDON_LOADER_H
// Native add-ons on disk (addon_api.h): reading a folder's addon.json, and loading the
// library it names. Knows nothing of the rest of the editor, so it can be tested on its own.
#include "addons/addon_api.h"
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char id[64], name[96], version[32], description[160];
    char folder[512];             // the add-on's folder
    char library[512];            // the full path of its library ("" if addon.json names none)
    char script[512];             // the full path of its Lua script ("" if addon.json names none): a Lua add-on
} AddonManifest;

// Reads <folder>/addon.json. False (and why) if it is missing or has no id.
bool AddonLoader_ReadManifest(const char *folder, AddonManifest *out, char *why, size_t why_size);
// Every add-on folder under root (root/<folder>/addon.json): up to max into out; returns how many
int  AddonLoader_Find(const char *root, AddonManifest *out, int max);
// Loads the library and asks it for its AddonInfo; checks the API version and that the id
// matches the manifest's. NULL (and why) on failure; *handle gets the library to close.
const AddonInfo *AddonLoader_Load(const AddonManifest *m, void **handle, char *why, size_t why_size);
void AddonLoader_Unload(void *handle);
const char *AddonLoader_LibrarySuffix(void);      // ".so" or ".dll"
#endif
