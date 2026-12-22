#ifndef ENGINE_VFS_H
#define ENGINE_VFS_H
#include <stdbool.h>
#include <stddef.h>
#include <raylib.h>

// Reading game files from mounted packs (pack.h) first, then from disk.
//
// Paths are ordinary disk paths (absolute, or relative to the working folder): the same
// code reads a project folder during development and a shipped game's pack, with no
// "if packed" anywhere. Writing always goes to disk (saves, settings, logs).
//
// raylib's own loaders read through two callbacks (SetLoadFileDataCallback and
// SetLoadFileTextCallback). VirtualFiles_InstallRaylibCallbacks points them here, so LoadModel,
// LoadTexture, LoadImage, LoadFileData, LoadFileText, LoadShader, LoadFont, LoadSound and
// LoadWave read packed files too, including the files a model names: a .gltf's .bin
// buffers and textures, found next to it in the same pack. Pack_Mount installs them.
// raylib has one slot per callback: a game that sets its own replaces these.
//
// What raylib opens WITHOUT the callbacks cannot read a pack:
//   - an .obj's .mtl file and the textures it names (tinyobj opens them itself):
//     VirtualFiles_LoadModel handles that (ModelCache uses it);
//   - streamed music (LoadMusicStream): read it with VirtualFiles_ReadFile and use
//     LoadMusicStreamFromMemory, keeping the bytes until UnloadMusicStream;
//   - FileExists / DirectoryExists / GetFileModTime: use VirtualFiles_Exists / VirtualFiles_ModTime.

// The whole file plus a terminating zero (not counted in *size; size may be NULL), or NULL
// if it is in no mounted pack and not on disk. Free with VirtualFiles_Free.
unsigned char *VirtualFiles_ReadFile(const char *path, size_t *size);
char          *VirtualFiles_ReadText(const char *path);     // the same bytes, as a C string
void           VirtualFiles_Free(void *data);

bool           VirtualFiles_Exists(const char *path);       // a file in a mounted pack or on disk
bool           VirtualFiles_IsPacked(const char *path);     // it would be read from a pack
long           VirtualFiles_ModTime(const char *path);      // as GetFileModTime; a packed file has its pack's
long long      VirtualFiles_FileSize(const char *path);     // -1 if it does not exist

// A JSON file, as text or in the binary form (bjson.h), whichever it is. NULL if missing
// or not valid (logged). Free with cJSON_Delete.
struct cJSON  *VirtualFiles_LoadJSON(const char *path);

// LoadModel that also loads .fbx files (fbx_model.c, through ufbx) and reads a packed .obj's .mtl and textures (by copying those few files
// to a temporary folder for raylib's OBJ loader and deleting them again). For any other
// file it is LoadModel.
Model          VirtualFiles_LoadModel(const char *path);
// The animation clips in a model file (FBX through ufbx, the rest through raylib). NULL when none.
ModelAnimation *VirtualFiles_LoadModelAnimations(const char *path, int *count);

void           VirtualFiles_InstallRaylibCallbacks(void);   // harmless to call more than once
void           VirtualFiles_RemoveRaylibCallbacks(void);    // raylib reads straight from disk again

#endif
