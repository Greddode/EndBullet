#ifndef ENGINE_VOXELWORLD_H
#define ENGINE_VOXELWORLD_H
#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/voxel.h"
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
// The ground is material 1 and the water material 2 (colours from the component). The entity's
// Transform is not used yet: the world's origin is the scene's origin.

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
    bool    background;       // build chunks on worker threads (a Custom generator must be thread-safe then)
    Color   ground_top;       // grass: faces that look up
    Color   ground_side;
    Color   water_color;
    char    custom[48];       // Custom: the generator's name
} CVoxelWorld;

extern const TypeInfo CVoxelWorldType;

// A generator for the Custom shape: density at a point (positive solid, about 1 per metre of depth)
// and the material there, like DensityFn in voxel.h. It may be called from worker threads.
void VoxelWorld_RegisterGenerator(const char *name, DensityFn fn, void *user);

// The density and material a world's settings make at a point: what the chunks are filled from.
float VoxelWorld_Density(const CVoxelWorld *world, float x, float y, float z, VoxelMaterial *material);

// Draws every VoxelWorld in the scene (inside the 3D pass, where Scene_Draw runs). Loads and meshes
// chunks around the current view first. Called by Scene_Draw.
void VoxelWorlds_Draw(const World *world);
// Frees the chunks of every world (a scene being closed, the program ending).
void VoxelWorlds_FreeAll(void);

// The chunk map behind a world's entity (for code that reads and edits voxels), or NULL before it
// has drawn once.
ChunkMap *VoxelWorld_Map(Entity entity);

#endif
