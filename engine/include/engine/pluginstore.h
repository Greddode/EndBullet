#ifndef ENGINE_PLUGINSTORE_H
#define ENGINE_PLUGINSTORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "engine/project.h"

// THE PLUGIN STORE. Plugins that are not part of the main download (the JavaScript and Python runtimes, the engine's
// source for games with C code, add-ons) are packages hosted online and installed on request, once, for every project.
//
// A PACKAGE is a .tar.gz with a plugin.json at its top and the plugin's files beside it, for one platform:
//     EndBullet-plugin-<id>-<version>-<platform>.tar.gz        platform: linux-x86_64, windows-x64
//     plugin.json   { "id": "javascript", "name": "JavaScript", "version": "0.6.0", "kind": "runtime", ... }
// THE LIST (store.json, a release file of the engine) names every plugin, its versions' packages and checksums:
//     { "format": 1, "plugins": [ { "id", "name", "kind", "category", "description", "version", "engine": "0.6",
//         "needs": ["id", ...], "packages": { "linux-x86_64": { "url", "sha256", "size" }, "windows-x64": { ... } } } ] }
// A url without "://" is relative to the list's own address. Every download is checked against its SHA-256 by
// tools/get-plugin.(sh|ps1), which also unpacks it into <folder>/<id>/ and only then replaces the old copy.
// Nothing goes online until someone opens the store or asks for a plugin.
//
// INSTALLED plugins live in PluginStore_Folder(): <data>/endbullet/plugins/<id>/plugin.json and their files. They
// work offline and for every project. The store runs in a window of its own (a second ebeditor process: "ebeditor
// --store"), and tells the editor that something changed by the folder's contents: PluginStore_Changes().

typedef struct {
    char id[48], name[64], kind[16], category[32], version[24], engine[16];
    char description[400], needs[160];
    char url[600], sha256[72];          // this platform's package ("" url: none for this platform)
    uint64_t size;                      // bytes of the package
} StorePlugin;

typedef enum { STORE_IDLE, STORE_WORKING, STORE_DONE, STORE_FAILED } StoreState;

const char *PluginStore_Platform(void);                 // "linux-x86_64" or "windows-x64"
const char *PluginStore_Folder(void);                   // where installed plugins are ("" if the person has no home folder)
const char *PluginStore_ListAddress(void);              // where the list is fetched from (EB_STORE_LIST overrides it)
const char *PluginStore_ListFile(void);                 // the copy kept from the last fetch
// The plugins of a list, for this platform; entries whose "engine" does not match this version's major.minor are left out.
// Returns how many were written to out (at most max); -1: not a list.
int  PluginStore_ParseList(const char *json, const char *list_address, StorePlugin *out, int max);
int  PluginStore_Load(StorePlugin *out, int max);       // the kept copy of the list: 0 if there is none yet
bool PluginStore_Installed(const char *id, char *version, size_t size);     // version of the installed copy
const char *PluginStore_FindFile(const char *id, const char *file);         // path of a file of an installed plugin, or ""
bool PluginStore_Remove(const char *id);
int  PluginStore_Changes(void);                         // counts up when something was installed or removed (checks the folder)
// Starts a download in the background: the list (id NULL), or a plugin's package (checked and unpacked by the script).
// Where the script is: tools/ next to the editor (EB_STORE_SCRIPTS overrides it). False: it could not be started.
bool PluginStore_Fetch(const StorePlugin *plugin);
StoreState PluginStore_State(const char *id, char *message, size_t size);   // id NULL: the list's

// Which script runtime plugins this project needs and does not have: "javascript" for .js scripts, "python" for .py.
// (The editor adds "engine-source" for a project with its own C code: it knows where the source may also be.)
// Ids into ids[i] (48 bytes each), at most max; returns how many.
int  PluginStore_Missing(const Project *project, char ids[][48], int max);
// Installs a package file that was downloaded by hand (an offline computer): the id comes from the file name
// (EndBullet-plugin-<id>-<version>-<platform>.tar.gz), and the same checks as for a download apply except the checksum, which
// only a list can give: the state says "not checked against the store list". False: not a package file, or it could not start.
bool PluginStore_InstallFile(const char *package_path);
// Whether version a is newer than b (numbers separated by dots; anything else compares as text).
bool PluginStore_Newer(const char *a, const char *b);
// How old the kept list is in hours (-1: there is none)
int  PluginStore_ListAgeHours(void);
#endif
