#ifndef ENGINE_MESH_WELD_H
#define ENGINE_MESH_WELD_H
// Turns meshes that have a vertex of their own for every triangle corner (as FBX files are read) into indexed ones: corners that
// are the same in every way share a vertex, which is a fraction of the memory and of the work for the GPU. A mesh that still has
// more vertices than a 16-bit index can name is cut into several with the same material. Meshes with indices are left as they are.
// Private to the engine.
#include <raylib.h>
#include <stdbool.h>

#define MESH_WELD_MAX 65535            // vertices in one piece

// The pieces of one mesh (CPU arrays only, not uploaded), or NULL when it is indexed already or can't be welded. The caller owns
// the pieces and the array (MemFree), and still owns the mesh.
Mesh *MeshWeld_Split(const Mesh *mesh, int max_vertices, int *count);
// Every mesh of a loaded model, uploaded again where it changed
void  MeshWeld_Model(Model *m);

#endif
