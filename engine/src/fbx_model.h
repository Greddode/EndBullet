#ifndef ENGINE_FBX_MODEL_H
#define ENGINE_FBX_MODEL_H
// FBX files (through ufbx) as raylib models: private to the engine (vfs.c, scene_render.c).
// Units become meters and axes Y-up, like glTF. Each node's mesh is baked into its place in
// the file (one raylib mesh per mesh instance and material), with normals and UVs; each
// material gets its diffuse/base color and texture (embedded, or found next to the file).
#include <raylib.h>
#include <stdbool.h>
#include <stddef.h>

// Reads 'path' through the VFS. A model with no meshes (meshCount 0) when it cannot.
Model FbxModel_Load(const char *path);
// The bounds of every mesh in the file, with no GPU work. False if it is not a valid FBX.
bool  FbxModel_Bounds(const unsigned char *data, size_t size, BoundingBox *out);
#endif
