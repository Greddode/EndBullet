#ifndef ENGINE_CHUNKMAP_H
#define ENGINE_CHUNKMAP_H
#include <stdint.h>
#include "engine/voxel.h"

#define CHUNKMAP_MAX          4096       // chunks loaded at once, unless ChunkMap_SetLimit says otherwise
#define CHUNKMAP_EDITS_START  65536      // first size of the edit table (slots; a power of two)
#define CHUNKMAP_EDITS_LIMIT  (1 << 22)  // the table never grows past this (about 3 million edits)

// One changed voxel. The edit map keeps only the LATEST value per voxel,
// so the result never depends on the order edits arrived in.
typedef struct {
    int32_t       x, y, z;
    float         density;
    VoxelMaterial material;
    bool          used;      // false = empty table slot
} VoxelEdit;

typedef struct {
    Chunk     **slots;       // the loaded chunks, slots[0..count-1]
    int         count;
    int         slot_cap;
    Chunk     **lookup;      // loaded chunks by coordinates (hash table, NULL = empty)
    int         lookup_cap;  // a power of two, at least twice 'count'
    int         limit;       // most chunks loaded at once (ChunkMap_SetLimit)
    struct ChunkJobs *jobs;  // background work in flight (ChunkMap_SetBackground), else NULL
    Chunk      *last;                      // the chunk found last time: asked for again and again
    DensityFn   fn;
    ChunkFillFn fill;                      // optional fast path for whole chunks (NULL = use fn)
    void       *user;
    int         radius;      // load radius sideways, in chunks
    int         vradius;     // load radius up and down, in chunks
    int         min_cy, max_cy;   // the world's vertical extent, in chunks (inclusive)
    int         ball_radius; // its radius, in chunks
    int         lod_from[3]; // chunk distances where lod 1, 2 and 3 start (0: not used), ChunkMap_SetLod
    bool        ball;        // load in a ball (ChunkMap_SetBall) instead of a short cylinder
    int        *ball_order;  // offsets (dx, dy, dz triples) inside the ball, nearest first
    int         ball_count;  // how many offsets
    VoxelEdit  *edits;       // hash table of every voxel the players changed
    int         edit_count;
    int         edit_cap;    // slots in the table (doubles when 75% full)
    int         drawn;       // chunks drawn by the last ChunkMap_Draw (the rest were out of view)
    Matrix      xf, inv;     // where the grid is (ChunkMap_SetTransform): grid space to world, and back
    bool        moved;       // xf is not the identity
    bool        cave_light;  // ChunkMap_SetCaveLight
    bool        no_mesh;     // ChunkMap_SetMeshing(false)
    struct VoxelRecording *recording;   // between ChunkMap_BeginEdit and EndEdit, else NULL
} ChunkMap;

// Chunks load in a short cylinder around the player: 'radius' chunks sideways, 'vradius' up
// and down, never outside min_cy..max_cy. 'fill' may be NULL.
void   ChunkMap_Init(ChunkMap *chunk_map, DensityFn fn, ChunkFillFn fill, void *user,
                     int radius, int vradius, int min_cy, int max_cy);
// Load in a ball instead: every chunk within 'radius' chunks of the player in all three
// directions, nearest first (vradius is ignored; min_cy..max_cy still limits the height).
// For worlds where "down" is not always -y, such as a round planet. A radius of 0 or less
// goes back to the cylinder. Mind CHUNKMAP_MAX: a ball of radius 6 is about 900 chunks.
void   ChunkMap_SetBall(ChunkMap *chunk_map, int radius);
// The most chunks loaded at once. Every loaded chunk holds about 30 KB of voxel data, so 4096 (the
// default, CHUNKMAP_MAX) is about 120 MB. Chunks past the limit simply wait to load.
// Far chunks are meshed from fewer samples, so they cost fewer triangles: lod 1 (every 2nd sample)
// from 'lod1' chunks away, lod 2 (every 4th) from 'lod2', lod 3 (every 8th) from 'lod3'; 0 leaves a
// level out. A skirt along each coarse chunk's edge hides the cracks to a finer neighbour. Cube
// blocks are not drawn from lod 1 on. The chunks' voxel data stays full size, so this saves drawing
// time, not memory. Changes take effect as chunks are remeshed.
void   ChunkMap_SetLod(ChunkMap *chunk_map, int lod1, int lod2, int lod3);
void   ChunkMap_SetLimit(ChunkMap *chunk_map, int chunks);
// Fill and mesh chunks on the job system's worker threads (jobs.h) instead of in ChunkMap_Update, so
// a walk across a world does not stall the frame. Chunks then appear a frame or more after they load.
// The map's DensityFn or ChunkFillFn (and the up function, if any) are called from worker threads, so
// they must not touch anything that changes while the game runs. Without Jobs_Init the work runs
// at once on the calling thread, as before. Switch it on right after ChunkMap_Init.
// Light inside caves: sky light, 0 to 15 per sample, comes down from above without fading and spreads
// sideways and down, a step darker for each voxel into the dark, so what no sky reaches (a cave, an
// overhang, a tunnel) is dark, and a cave mouth fades. It is worked out when a chunk loads or changes
// and baked into the mesh. Sky comes in through the side of a chunk that up (Voxel_SetUpFn) is mostly
// along, so on a planet it is outwards; near where two sides meet the light is approximate.
void   ChunkMap_SetCaveLight(ChunkMap *chunk_map, bool on);
// Meshing off: chunks are filled, edited and still turned into triangles for physics, but nothing is
// sent to the graphics card, so no GPU is needed (a server, a test). Nothing is drawn.
void   ChunkMap_SetMeshing(ChunkMap *chunk_map, bool on);
void   ChunkMap_SetBackground(ChunkMap *chunk_map, bool on);
int    ChunkMap_PendingJobs(const ChunkMap *chunk_map);    // chunks still being filled or meshed in the background
void   ChunkMap_Update(ChunkMap *chunk_map, float px, float py, float pz);   // call once per frame
Chunk *ChunkMap_Get(ChunkMap *chunk_map, int cx, int cy, int cz);
// A grid that is moved and turned: 'grid_to_world' takes the grid's own space (where chunks and voxel
// numbers live) to the world. Chunks load around the camera as seen from the grid, draw in place, and
// ChunkMap_Draw takes the camera in WORLD space. Rigid motions only (position and rotation): a scale is
// not supported. The identity (the default) costs nothing.
void   ChunkMap_SetTransform(ChunkMap *chunk_map, Matrix grid_to_world);
Vector3 ChunkMap_ToGrid(const ChunkMap *chunk_map, Vector3 world_point);
Vector3 ChunkMap_ToWorld(const ChunkMap *chunk_map, Vector3 grid_point);
Vector3 ChunkMap_DirToGrid(const ChunkMap *chunk_map, Vector3 world_direction);
Vector3 ChunkMap_DirToWorld(const ChunkMap *chunk_map, Vector3 grid_direction);
// Like ChunkMap_Get, but changes nothing (no cache), so several threads may call it at once.
const Chunk *ChunkMap_Find(const ChunkMap *chunk_map, int cx, int cy, int cz);
bool   ChunkMap_Sample(ChunkMap *chunk_map, float x, float y, float z, float *out);
// Draw the chunks the camera can see (inside BeginMode3D). Also tells the voxel shader where
// the eye is, for fog. 'drawn' says how many were drawn last time.
void   ChunkMap_Draw(ChunkMap *chunk_map, Camera3D cam);
void   ChunkMap_DrawLiquids(const ChunkMap *chunk_map, Camera3D cam);   // last in the 3D pass: see-through, no depth writes
void   ChunkMap_Free(ChunkMap *chunk_map);

// Set one voxel. Recorded in the edit map (so unloaded chunks get it when they load)
// and applied to every loaded chunk that contains it. False only if the map is full.
bool   ChunkMap_SetVoxel(ChunkMap *chunk_map, int x, int y, int z, float density, VoxelMaterial mat);
// Read one voxel anywhere, loaded or not: edit map, then loaded chunk, then the generator.
void   ChunkMap_GetVoxel(ChunkMap *chunk_map, int x, int y, int z, float *density, VoxelMaterial *mat);

// Walk the edit map (for late-join sync and saving)
int    ChunkMap_EditCount(const ChunkMap *chunk_map);
int    ChunkMap_EditCapacity(const ChunkMap *chunk_map);
bool   ChunkMap_EditAt(const ChunkMap *chunk_map, int slot, VoxelEdit *out);   // false = empty slot

// ---------- Undo (chunkmap_undo.c) ----------
// Every voxel changed between BeginEdit and EndEdit becomes one undo record: for each voxel,
// only its state before and after (a delta, not a copy of chunks). A voxel that had no edit
// before goes back to the generator's value on undo, and leaves the edit map. EndEdit returns
// NULL if nothing changed. Undo and Redo are not recorded.
typedef struct VoxelUndo VoxelUndo;

void       ChunkMap_BeginEdit(ChunkMap *chunk_map);
VoxelUndo *ChunkMap_EndEdit(ChunkMap *chunk_map);
void       ChunkMap_Undo(ChunkMap *chunk_map, const VoxelUndo *u);   // back to before the edit
void       ChunkMap_Redo(ChunkMap *chunk_map, const VoxelUndo *u);   // forward to after it
int        VoxelUndo_Count(const VoxelUndo *u);              // voxels it holds
long long  VoxelUndo_Bytes(const VoxelUndo *u);              // memory it holds
void       VoxelUndo_Free(VoxelUndo *u);

#endif
