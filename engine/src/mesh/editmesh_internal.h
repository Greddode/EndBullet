#ifndef ENGINE_EDITMESH_INTERNAL_H
#define ENGINE_EDITMESH_INTERNAL_H
#include "engine/editmesh.h"
// Shared by the editmesh_*.c files
void EditMesh__FaceUVs(const EditMesh *mesh, int f, Vector2 *out);   // one per corner (count of them)
// A new vertex takes the colour of another (or a mix of two, t from a to b); nothing if the
// mesh has no vertex colours
void EditMesh__CopyVertexColor(EditMesh *mesh, int dst, int src);
void EditMesh__MixVertexColor(EditMesh *mesh, int dst, int a, int b, float t);
#endif
