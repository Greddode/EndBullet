#ifndef ENGINE_FBX_MODEL_H
#define ENGINE_FBX_MODEL_H
// FBX files (through ufbx) as raylib models: private to the engine (vfs.c, scene_render.c).
// Units become meters and axes Y-up, like glTF. Each node's mesh is baked into its place in
// the file (one raylib mesh per mesh instance and material), with normals and UVs; each
// material gets its diffuse/base color and texture (embedded, or found next to the file).
//
// SKINNED meshes (raylib 6) also get their bones and up to four bone weights per vertex, and
// FbxModel_LoadAnimations turns each animation stack into a raylib clip: every bone's pose in
// model space, sampled 60 times a second (raylib 6's frame rate). Poses are skinned on the CPU
// (the mesh keeps animVertices / animNormals), so any shader draws them.
#include <raylib.h>
#include <stdbool.h>
#include <stddef.h>

// Reads 'path' through the VFS. A model with no meshes (meshCount 0) when it cannot.
Model FbxModel_Load(const char *path);
// The file's animation stacks as clips for the model FbxModel_Load made from it (same bones,
// same order). NULL (count 0) when it has none or no skinned mesh.
ModelAnimation *FbxModel_LoadAnimations(const char *path, int *count);
#define FBX_FRAME_TIME (1.0f / 60.0f)
int   FbxModel_MaterialNames(const char *path, char (*out)[64], int max);     // as ObjModel_MaterialNames
// The bounds of every mesh in the file, with no GPU work. False if it is not a valid FBX.
bool  FbxModel_Bounds(const unsigned char *data, size_t size, BoundingBox *out);
#endif
