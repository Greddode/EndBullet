#ifndef ENGINE_PACK_H
#define ENGINE_PACK_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Pack files: one read-only archive holding a shipped game's data (scenes, terrain, models,
// textures...) under the same relative paths they had in the project folder.
//
// FILE FORMAT (version 1, every number little-endian):
//
//   header, 40 bytes
//     0   "EBPK"
//     4   u32 version (1)
//     8   u32 flags (0)
//     12  u32 file count
//     16  u64 offset of the table of contents
//     24  u64 size of the table of contents
//     32  u32 CRC-32 of the table of contents
//     36  u32 CRC-32 of header bytes 0..35
//   file data, one block per file, back to back
//   table of contents, one entry per file, sorted by path:
//     u16 path length, the path (UTF-8, '/' between folders, relative: "scenes/main.scene")
//     u8  method (0 = stored, 1 = deflate), u8 0
//     u64 offset of its data, u64 stored size, u64 real size
//     u32 CRC-32 of the real bytes, u32 CRC-32 of the stored bytes
//
// Opening checks the header, the table and every entry's bounds, so a damaged or cut-short
// pack is refused as a whole. Reading a file checks its stored bytes before inflating them
// and its real bytes after, so damage inside a file is caught too (that read fails).
//
// Compression is raylib's CompressData/DecompressData (DEFLATE). It is kept per file only
// when it saves at least 5%. DecompressData sets aside a large scratch buffer on every
// call, so files that are already compressed (.png, .jpg, .ogg...) are best stored as they
// are (the exporter does that), and a compressed file may be at most PACK_MAX_DEFLATE bytes.
//
// MOUNTING. A mounted pack shows its files under a folder on disk (its mount folder): with
// "game.pak" mounted at "/opt/game", the pack's "scenes/main.scene" is read for
// "/opt/game/scenes/main.scene" (or for "scenes/main.scene" while the working folder is
// /opt/game). Every read through vfs.h, and every raylib load (LoadModel, LoadTexture,
// LoadFileText, LoadSound...: see VirtualFiles_InstallRaylibCallbacks), looks in the mounted packs
// first, newest mount first, then on disk. So a later "patch.pak" overrides "game.pak",
// and anything not in a pack still loads from disk.
//
// Mount and unmount from the main thread while nothing is loading; reading from several
// threads at once is fine (each read opens the pack file itself).

#define PACK_VERSION      1
#define PACK_PATH_MAX     1024                 // longest path inside a pack
#define PACK_MAX_DEFLATE  (48u << 20)          // biggest file that is ever compressed

typedef struct Pack Pack;                    // an open pack (read only)
typedef struct PackWriter PackWriter;        // a pack being written

// ---------- Writing ----------

// Writes to "<path>.tmp"; Finish puts it in place of 'path' only once it is complete, so a
// failed or interrupted export never leaves a half-written pack behind.
PackWriter *PackWriter_Begin(const char *path);
// 'pack_path' is relative ("assets/rock.glb"); backslashes become '/'. Fails on a bad or
// repeated path. compress: try DEFLATE (kept only if it is worth it).
bool        PackWriter_AddData(PackWriter *w, const char *pack_path, const void *data, size_t size, bool compress);
bool        PackWriter_AddFile(PackWriter *w, const char *pack_path, const char *disk_path, bool compress);
bool        PackWriter_Finish(PackWriter *w);    // writes the table, renames; frees w either way
void        PackWriter_Abort(PackWriter *w);     // deletes the .tmp file; frees w
const char *PackWriter_Error(const PackWriter *w);  // why the last call failed ("" if none)

// ---------- Reading one pack ----------

Pack       *Pack_Open(const char *path);         // NULL (logged) if missing, not a pack or damaged
void        Pack_Close(Pack *p);
int         Pack_Count(const Pack *p);
// Entry i (0..count-1, sorted by path): its path, and its sizes (either pointer may be NULL).
const char *Pack_EntryPath(const Pack *p, int i);
void        Pack_EntrySize(const Pack *p, int i, uint64_t *size, uint64_t *stored);
int         Pack_Find(const Pack *p, const char *pack_path);   // entry index, -1 if absent
// The entry's bytes plus a terminating zero (not counted in *size), or NULL if it cannot be
// read or is damaged. Free with Pack_Free.
unsigned char *Pack_Read(const Pack *p, int i, size_t *size);
void        Pack_Free(void *data);              // raylib's MemFree: also fine for UnloadFileData

// ---------- Mounting ----------

// mount_folder NULL = the folder the pack is in. Relative folders are taken from the
// working folder now. Installs the raylib callbacks (vfs.h). False if it cannot be opened.
bool        Pack_Mount(const char *pak_path, const char *mount_folder);
bool        Pack_Unmount(const char *pak_path);
void        Pack_UnmountAll(void);
int         Pack_MountedCount(void);
// Mounts every *.pak in the program's folder there, in name order (so later names
// override earlier ones). Returns how many were mounted. A shipped game calls this first.
int         Pack_MountNextToProgram(void);

// The mounted packs' view of a path on disk (absolute or relative to the working folder):
// whether a mounted pack holds it, and reading it (as Pack_Read). Normally used through vfs.h.
bool           Pack_MountedHas(const char *path, uint64_t *size);
unsigned char *Pack_MountedRead(const char *path, size_t *size);
long           Pack_MountedTime(const char *path);   // the pack file's time; 0 if not packed

// CRC-32 (the zlib/PNG one), for anything that wants to check its bytes.
uint32_t    Pack_Crc32(uint32_t crc, const void *data, size_t size);

#endif
