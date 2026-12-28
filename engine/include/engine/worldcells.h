#ifndef ENGINE_WORLDCELLS_H
#define ENGINE_WORLDCELLS_H
#include <stdbool.h>
#include <stdint.h>
#include "engine/script_bind.h"
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/physics.h"

// World cells: a big world kept as many small scene files, with only the ones near the viewer loaded.
//
// A WorldCells component names a folder and a cell size. The world is cut into a square grid of that
// size; the file for the cell at column x and row z is
//
//     <folder>/c<x>_<z>.scene          for example  world/cells/c-1_3.scene
//
// (x = floor(position / size)). A cell file is an ordinary scene file: open it in the editor and edit it
// like any other scene. Entities sit at their real world positions inside it. A cell with no file is an
// empty cell.
//
// While the game runs, cells within 'load_radius' cells of the focus (the entity named in 'follow', else the
// main camera) are loaded and cells further than 'keep_radius' are unloaded:
//   - the file is read and parsed on a worker thread, so moving fast does not stall the frame;
//   - the entities are made on the main thread, one cell a frame (a cell of 5,000 entities takes about 30 ms,
//     so keep dense areas in smaller cells: add a second WorldCells with a smaller size for them);
//   - each loaded cell has a root entity ("Cell x,z"); its entities are its children;
//   - a top-level entity that moves into another loaded cell is handed over to it, so it stays while it is near.
//
// Only what changed is saved. When a cell unloads, its entities are compared with the file, and the
// difference (entities removed, added or changed) is kept in memory. The file is never written. WorldCells_State
// gives all differences as text, which the game's save keeps (Save.game does this by itself); loading
// a save brings them back and the cells come up as they were.
//
// An entity is saved by its id (scene.h), so cells can be edited after saves exist: what the player did not touch
// follows the file. Things in a cell file may refer to each other, but not to entities in other cells.
//
// 2D games use axis "XY": the grid is over the x and y of positions.

typedef enum { WORLDCELLS_XZ, WORLDCELLS_XY, WORLDCELLS_AXIS_COUNT } WorldCellsAxis;

typedef struct {
    char    folder[96];       // project folder with the c<x>_<z>.scene files
    float   cell_size;        // metres (or units) along one side of a cell
    int32_t load_radius;      // cells loaded around the focus: 1 loads 3 x 3
    int32_t keep_radius;      // cells further than this unload (at least load_radius)
    int32_t axis;             // WorldCellsAxis
    char    follow[48];       // name of the entity to load around; empty: the main camera
    bool    keep_changes;     // remember what changed in a cell when it unloads
    float   budget_ms;        // most time a frame spends on keeping and unloading cells (making a cell's entities is one step)
} CWorldCells;

extern const TypeInfo CWorldCellsType;

// Called every frame while a game runs (game_runtime.c). 'root' is the project folder ("" if none).
void WorldCells_Update(World *world, const char *root, float dt);
// The game stopped: forget every cell and every remembered change.
void WorldCells_Reset(void);
// The level is being left: the changes of the cells that are loaded are kept (and the cells forgotten).
void WorldCells_LevelLeave(World *world);
// The level is being parked: its cells are set aside as they are (their entities are the caller's to park). What changed in them
// is noted too, for a game saved meanwhile. LevelReturn puts them back and ParkedFree forgets them (either may be given NULL).
typedef struct WorldCellsPark WorldCellsPark;
WorldCellsPark *WorldCells_LevelPark(World *world);
void WorldCells_LevelReturn(WorldCellsPark *park);
void WorldCells_ParkedFree(WorldCellsPark *park);
// Whether this is the root entity of a loaded cell (park: of the parked level's cells, NULL: of the running one's)
bool WorldCells_IsRoot(const WorldCellsPark *park, Entity entity);

// Loads every cell around the focus now, without waiting for the worker threads: for a start, or after a jump
// across the map. The game does it by itself at the start of a level.
EB_SCRIPT void WorldCells_LoadNow(World *world);
// Are all the cells that cover this point loaded? (a and b are x and z, or x and y in an XY world). True when
// the scene has no WorldCells.
EB_SCRIPT bool WorldCells_IsLoaded(const World *world, float a, float b);
// How many cells are loaded, and how many are still being read or made.
EB_SCRIPT int  WorldCells_Loaded(const World *world);
EB_SCRIPT int  WorldCells_Pending(const World *world);
// The root entity of the cell at a point (ENTITY_NULL if it is not loaded): put things there to keep them with the cell.
EB_SCRIPT Entity WorldCells_RootAt(const World *world, float a, float b);

// Everything that changed in every cell, as text (empty when nothing did). Loaded cells are compared now.
// The text is valid until the next call.
EB_SCRIPT const char *WorldCells_State(World *world);
// Puts the changes back (as WorldCells_State gave them): cells that are loaded are made again with them.
EB_SCRIPT bool WorldCells_Restore(World *world, const char *state);
// Forgets what changed in the cells, for a new game.
EB_SCRIPT void WorldCells_Forget(void);

// Cuts a scene file into cells: each top-level entity (with everything under it) goes into the cell its
// position is in (entities for the whole scene, such as the camera and lights, are left out; see WorldCells_CutScene). Writes <folder>/c<x>_<z>.scene for every cell that gets something, and returns how many (-1 on
// an error). Paths are in the project. axis: 0 for x and z, 1 for x and y.
EB_SCRIPT int  WorldCells_Split(const char *scene, const char *folder, float cell_size, int axis);

// Things that belong to the whole scene stay out of the cells when a scene is cut: entities with a WorldCells, Camera,
// Camera2D, Light, Sky, PostFx, PostEffect, Terrain, VoxelWorld or AudioListener (and what is under them).
// Cuts a live scene the same way (the editor's button). With 'remove' the entities that went into cells are
// destroyed afterwards. Returns the number of files written, -1 on an error.
int  WorldCells_CutScene(World *world, const char *folder, float cell_size, int axis, bool remove);
// How many entities each cell of a scene would get: fn(x, z, count) once per top-level entity (a cell can come up many times)
typedef void (*WorldCellsCensusFn)(int x, int z, int count, void *user);
void WorldCells_Census(const World *world, float cell_size, int axis, WorldCellsCensusFn fn, void *user);

// Navigation per cell: a cell's baked mesh is the file c<x>_<z>.navmesh next to its scene. It is read with the cell and
// becomes one of the navigation tiles (navmesh.h) while the cell is loaded, so agents can walk across cells. This bakes
// every loaded cell (XZ worlds) from the physics world, with the settings of the first NavSurface (only its cell size, agent size, slopes,
// layers and height range are used: the box is the cell), writes the files and uses the new meshes at once. A cell that already
// has a file is skipped unless 'overwrite'. Returns the number baked. Bake while the cells around the area are loaded, so
// colliders at the edges are there. Slow for big cells: use a cell size of 1 m or more for the mesh.
int  WorldCells_BakeNav(World *world, PhysicsWorld *physics, bool overwrite);

// Settings of the project's folder for the functions that read files (set by the game runtime and the tools)
void WorldCells_SetRoot(const char *root);

#endif
