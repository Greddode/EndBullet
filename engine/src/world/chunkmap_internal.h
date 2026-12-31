#ifndef ENGINE_CHUNKMAP_INTERNAL_H
#define ENGINE_CHUNKMAP_INTERNAL_H
// Shared by chunkmap.c and chunkmap_undo.c; the last one is voxel.c's, for physics.
#include "engine/chunkmap.h"

// The voxel's edit, if it has one
bool ChunkMap_EditOf_(ChunkMap *chunk_map, int x, int y, int z, float *density, VoxelMaterial *mat);
// Drops the voxel's edit: loaded chunks get the generator's value back
void ChunkMap_ClearVoxel_(ChunkMap *chunk_map, int x, int y, int z);
// While recording: keeps the voxel's state before its first change (chunkmap_undo.c)
void ChunkMap_Note_(ChunkMap *chunk_map, int x, int y, int z);

// The newest Chunk.ground there is: the same as before, and no chunk's ground changed
unsigned Chunk_LastGround(void);

#endif
