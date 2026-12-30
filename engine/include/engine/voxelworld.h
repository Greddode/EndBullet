#ifndef ENGINE_VOXELWORLD_H
#define ENGINE_VOXELWORLD_H
#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "engine/script_bind.h"
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/voxel.h"
#include "engine/script.h"
#include "engine/chunkmap.h"

// VoxelWorld: a world of voxel chunks (voxel.h, chunkmap.h) as a scene component. It loads and
// meshes chunks around the camera as you move (in the editor's viewport and in a game alike),
// draws them with the scene, and is made by a generator you pick:
//
//   Flat    ground at one height
//   Noise   rolling hills: ground height plus layered noise
//   Sphere  a round world around the origin, with "up" pointing away from its centre (hills optional)
//   Custom  a generator your game's code registered by name (VoxelWorld_RegisterGenerator)
//
// Any shape can have water up to a sea level. A world with a Sphere generator also sets the
// voxel mesher's up direction (Voxel_SetUpFn), which is shared by every world in the scene.
//
// The ground is material 1 and the water material 2 (colours from the component). The entity's world
// transform places the world: move and turn the entity and the whole grid moves and turns (position and
// rotation only, no scale). Voxel numbers (SetVoxel) are in the grid's own space; the points and directions
// given to the other functions below are in the scene's space.

// A Custom world whose name is no registered generator calls a global Lua function of that name instead:
//     function my_world(x, y, z) return density, material end
// density is positive solid (about 1 per metre below the surface), material a number (1 is ground, 2 water).
// Lua is not thread-safe, so such a world is built on the main thread, a few chunks a frame (the
// 'background' field is ignored), and each point is a call: keep the function cheap.
typedef enum { VOXELGEN_FLAT, VOXELGEN_NOISE, VOXELGEN_SPHERE, VOXELGEN_CUSTOM, VOXELGEN_COUNT } VoxelGenerator;

#define VOXELWORLD_MAT_GROUND 1
#define VOXELWORLD_MAT_WATER  2

typedef struct {
    int32_t generator;        // VoxelGenerator
    int32_t seed;
    float   ground_height;    // Flat and Noise: metres. Sphere: the radius
    float   amplitude;        // Noise and Sphere: how high the hills rise and how deep the valleys go, metres
    float   wavelength;       // Noise and Sphere: metres between hills
    int32_t octaves;          // layers of detail in the hills (1 to 6)
    bool    water;
    float   sea_level;        // Flat and Noise: height. Sphere: distance from the centre
    int32_t view_chunks;      // how far chunks load, in chunks of 16 m
    int32_t depth_chunks;     // Flat and Noise: how many chunks down the world goes
    int32_t height_chunks;    // Flat and Noise: how many chunks up
    int32_t lod1;             // chunks from the camera where far terrain gets simpler (0: never)
    int32_t lod2;             // and simpler still
    bool    cave_light;       // caves and overhangs are dark: sky light spreads in from the open air
    bool    background;       // build chunks on worker threads (a Custom generator must be thread-safe then)
    Color   ground_top;       // grass: faces that look up
    Color   ground_side;
    Color   water_color;
    char    custom[48];       // Custom: the generator's name
    char    edits[96];        // a .voxels file in the project that keeps what was dug and built (empty: edits are not kept)
} CVoxelWorld;

extern const TypeInfo CVoxelWorldType;

// A generator for the Custom shape: density at a point (positive solid, about 1 per metre of depth)
// and the material there, like DensityFn in voxel.h. It may be called from worker threads.
void VoxelWorld_RegisterGenerator(const char *name, DensityFn fn, void *user);

// The density and material a world's settings make at a point: what the chunks are filled from.
float VoxelWorld_Density(const CVoxelWorld *world, float x, float y, float z, VoxelMaterial *material);

// ---- For scripts and game code: read and change the voxels of a world's entity ----
// They work on the chunks that are loaded (the ones around the camera); a point in a chunk that is
// not loaded reads as what the generator would make there. Edits are kept by the world, also for chunks
// that are not loaded, and replayed when one loads. A world is rebuilt (edits lost) when its component changes.

// Density at a point (positive solid, negative air; about 1 per metre below a surface) and its material.
EB_SCRIPT float VoxelWorld_GetDensity(const World *world, Entity entity, float x, float y, float z);
EB_SCRIPT int   VoxelWorld_GetMaterial(const World *world, Entity entity, float x, float y, float z);
// true when the point is inside solid ground
EB_SCRIPT bool  VoxelWorld_IsSolid(const World *world, Entity entity, float x, float y, float z);
// Sets one voxel (whole metres) to a density and material. false only if the world's edit list is full.
EB_SCRIPT bool  VoxelWorld_SetVoxel(const World *world, Entity entity, int x, int y, int z, float density, int material);
// A round brush: dig removes ground within radius metres of the point; build adds the material there.
// Both return how many voxels changed.
EB_SCRIPT int   VoxelWorld_Dig(const World *world, Entity entity, float x, float y, float z, float radius);
EB_SCRIPT int   VoxelWorld_Build(const World *world, Entity entity, float x, float y, float z, float radius, int material);
// The first ground along a ray: true with the point where it enters in 'hit'.
EB_SCRIPT bool  VoxelWorld_Raycast(const World *world, Entity entity, Vector3 origin, Vector3 direction, float max_distance, Vector3 *hit);

// Starts, rebuilds and stops the running worlds to match the scene and loads chunks around 'eye'. Draw does
// this each frame; a server (no window) calls it itself. Needs no GPU.
void VoxelWorlds_Update(const World *world, Vector3 eye);

// The physics world that collides with the first running VoxelWorld's ground (Physics_SetVoxels). The
// game runtime sets it; NULL to stop. Voxel ground collides only where chunks are loaded.
struct PhysicsWorld;
void VoxelWorlds_SetPhysics(struct PhysicsWorld *physics);

// The Lua state that Custom worlds find their generator function in. The game runtime sets it; NULL to stop.
void VoxelWorlds_SetScripts(ScriptVM *vm);

// ---- Kept edits ----
// A world with an 'edits' file loads it when it starts, so dug and built voxels come back with the
// scene. Save writes every edit the world holds to that file (false if there is none to write to).
// Editing the component rebuilds the world but keeps its edits.
EB_SCRIPT bool VoxelWorld_SaveEdits(const World *world, Entity entity);
// The folder 'edits' paths are relative to (a project's root). The scene drawing sets it.
void VoxelWorlds_SetRoot(const char *root);

// Draws every VoxelWorld in the scene (inside the 3D pass, where Scene_Draw runs). Loads and meshes
// chunks around the current view first. Called by Scene_Draw.
void VoxelWorlds_Draw(const World *world);          // both of these:
void VoxelWorlds_DrawSolids(const World *world);    // the ground
void VoxelWorlds_DrawLiquids(const World *world);   // see-through: after everything solid
// Once a frame before the physics step: follows each world's entity and carries what stands on the
// world (bodies and characters on its ground) along when it moves or turns.
void VoxelWorlds_Carry(World *world, struct PhysicsWorld *physics);
// What was dug and built in a world, running or parked, as bytes for a saved game (NULL: nothing; free() it). KeepEdits hands them
// to the world of that entity, which takes them when it starts; ForgetEdits drops what no world has taken.
unsigned char *VoxelWorld_EditBytes(Entity entity, int *size);
void VoxelWorld_KeepEdits(Entity entity, const void *bytes, int size);
void VoxelWorlds_ForgetEdits(void);
// Frees the chunks of every world (a scene being closed, the program ending).
void VoxelWorlds_FreeAll(void);

// The chunk map behind a world's entity (for code that reads and edits voxels), or NULL before it
// has drawn once.
ChunkMap *VoxelWorld_Map(Entity entity);

#endif
