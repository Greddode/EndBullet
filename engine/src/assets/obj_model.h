#ifndef ENGINE_OBJ_MODEL_H
#define ENGINE_OBJ_MODEL_H
// Wavefront OBJ files as raylib models, read by the engine itself (raylib 6.2's own OBJ
// loader corrupts the heap on some files, and could not read from packs). Private to the
// engine (vfs.c).
//
// Reads v / vt / vn / f (polygons as fans, negative indices), usemtl and mtllib; the .mtl
// gives each material its Kd color, d / Tr opacity and map_Kd texture (paths relative to the
// .mtl). One mesh per material used, unindexed (so no 65535-vertex limit), flat normals where
// the file has none. Every file is read through the VFS, so packed models work too.
#include <raylib.h>

// A model with no meshes (meshCount 0) when the file cannot be read or has no faces.
Model ObjModel_Load(const char *path);
// The names of its materials, in the order of the model's materials (0 is a default: ""). Returns how many there are
int   ObjModel_MaterialNames(const char *path, char (*out)[64], int max);

#endif
