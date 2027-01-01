#ifndef ENGINE_ASSETS_H
#define ENGINE_ASSETS_H
#include <stdbool.h>
#include <stdint.h>

// The asset database: every file under a project's assets/ folder, each with a stable GUID.
//
// META FILES. Each asset "assets/rock.glb" has a "assets/rock.glb.meta" next to it (JSON):
//     { "guid": "3f2a...32 hex digits", "type": "model", "settings": { } }
// The GUID never changes, so scenes and game data can name an asset by "guid:<32 hex>"
// (an asset reference) and keep working when the file is renamed or moved. "settings" is
// for importer options; it is kept as written and a change to it reimports the asset.
// Commit meta files with their assets.
//
// RENAMES. AssetDatabase_Move moves a file with its meta. A file renamed by other tools (without
// its meta) is recognized on the next scan: a file with no meta whose contents match the
// last known contents of a meta whose file is gone takes over that meta and its GUID.
//
// IMPORTING reads each asset to check it and to learn what is in it:
//   model    .gltf .glb (cgltf): meshes, vertices, materials, animations..., and the
//            buffers and images it names (its dependencies; a change to one reimports it).
//            .obj (read directly: vertices, faces, objects, and its .mtl files and their
//            textures as dependencies), .fbx (ufbx: like glTF, with textures as
//            dependencies). .iqm .vox .m3d are typed "model" with no deeper import.
//   texture  .png .jpg .jpeg .tga .bmp .gif .psd .hdr .pic .pnm (stb_image): size, channels,
//            alpha.
//   audio    .wav .ogg .mp3 .flac .qoa (raylib's decoders): rate, channels, length.
//   other files are typed "data" and only tracked.
// A file that fails to import keeps its GUID; its error is logged and kept (AssetInfo.error).
//
// THE IMPORT CACHE, <project>/.ebcache/assets.json (never exported, safe to delete), keeps
// each asset's import result with its size, time and content hash, so opening a project
// only re-reads files that changed.
//
// CHANGES. AssetDatabase_Poll rescans: new files get a meta and are imported, changed files (and
// models whose dependencies changed) are reimported, deleted files are dropped. The editor
// calls it about once a second.
//
// SHIPPED GAMES. Export writes "asset_index.json" (GUID -> path and type) into the pack and
// leaves the meta files out. AssetDatabase_Open on a folder whose asset_index.json is in a mounted
// pack reads that index and does no scanning or importing.

#define ASSET_GUID_LEN   32                 // hex digits
#define ASSET_REF_PREFIX "guid:"
#define ASSET_INDEX_FILE "asset_index.json"
#define ASSET_CACHE_DIR  ".ebcache"

typedef enum { ASSET_DATA, ASSET_MODEL, ASSET_TEXTURE, ASSET_AUDIO } AssetType;

typedef struct {
    char        guid[ASSET_GUID_LEN + 1];
    const char *path;                       // relative to the project, '/' separated
    AssetType   type;
    bool        imported;                   // false: failed (error says why) or runtime index
    const char *error;                      // "" when fine; when imported, the files it needs that are missing
    // What the import found (zero when not imported):
    int   width, height, channels;          // texture
    bool  has_alpha, hdr;
    int   meshes, primitives, materials, images, animations, skins, nodes;   // model
    long long vertices, triangles;
    int   sample_rate, sample_size;         // audio (channels above)
    long long frames;
    float seconds;
    int          dep_count;                 // model: files it reads (relative to the project)
    const char **deps;
} AssetInfo;

typedef enum { ASSET_ADDED, ASSET_CHANGED, ASSET_MOVED, ASSET_REMOVED } AssetEvent;
typedef void (*AssetChangeFn)(AssetEvent ev, const AssetInfo *a, void *user);

typedef struct AssetDatabase AssetDatabase;

// Opens (scanning and importing as needed) the assets of the project folder 'root'.
// NULL only when out of memory.
AssetDatabase    *AssetDatabase_Open(const char *root);
// The same on a thread of its own, for a loading screen: OpenAsync starts it; OpenProgress says how far it is (0 to 1)
// and returns true when it has finished; OpenFinish waits if it has not and returns the database. Use no other
// assets.h function meanwhile.
typedef struct AssetOpen AssetOpen;
AssetOpen        *AssetDatabase_OpenAsync(const char *root);
bool              AssetDatabase_OpenProgress(const AssetOpen *open, float *fraction);
AssetDatabase    *AssetDatabase_OpenFinish(AssetOpen *open);
void        AssetDatabase_Close(AssetDatabase *database);           // writes the cache
bool        AssetDatabase_IsRuntime(const AssetDatabase *database); // read from a packed asset_index.json
const char *AssetDatabase_Root(const AssetDatabase *database);

// Rescans. Returns how many assets were added, changed, moved or removed. Each one is also
// reported to the change callback, if set.
int         AssetDatabase_Poll(AssetDatabase *database);
void        AssetDatabase_SetCallback(AssetDatabase *database, AssetChangeFn fn, void *user);

int              AssetDatabase_Count(const AssetDatabase *database);
const AssetInfo *AssetDatabase_At(const AssetDatabase *database, int i);
const AssetInfo *AssetDatabase_FindGuid(const AssetDatabase *database, const char *guid);   // also takes "guid:..."
const AssetInfo *AssetDatabase_FindPath(const AssetDatabase *database, const char *path);   // relative or absolute

// Renames or moves an asset (relative paths, under assets/), its meta going with it.
bool        AssetDatabase_Move(AssetDatabase *database, const char *from, const char *to);
// Imports again whatever the cache says, e.g. after editing a meta's settings by hand.
bool        AssetDatabase_Reimport(AssetDatabase *database, const char *path);
// How many files were imported (not taken from the cache) since the database was opened.
int         AssetDatabase_ImportCount(const AssetDatabase *database);

// The asset index for a pack, as JSON text (free with free()).
char       *AssetDatabase_IndexJSON(const AssetDatabase *database);

const char *Asset_TypeName(AssetType t);
bool        Asset_IsRef(const char *s);           // "guid:" + 32 hex digits
// "guid:<guid>" for a path the database knows, else the path itself. Static buffer.
const char *AssetDatabase_RefFor(const AssetDatabase *database, const char *path);

// ---------- Resolving references ----------
// Code that loads files by name (ModelCache, game code) passes each name through
// Assets_Resolve: an asset reference becomes the asset's current path (relative to root),
// anything else comes back unchanged. NULL for a reference to an unknown asset.
// It uses the current database: the one set with Assets_SetCurrent (the editor sets its
// own), or else one it opens itself for 'root' the first time a reference is resolved.
const char *Assets_Resolve(const char *root, const char *name);
void        Assets_SetCurrent(AssetDatabase *database);       // not owned; NULL to clear
AssetDatabase    *Assets_Current(void);
void        Assets_Shutdown(void);                // closes a database Assets_Resolve opened
// Why 'name' (an asset reference or a path relative to root) cannot be loaded: "no asset has
// this GUID (deleted, or its .meta file was lost)" or "no such file". NULL when it can, and
// for "".
const char *Assets_Problem(const char *root, const char *name);

#endif
