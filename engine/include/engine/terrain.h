#ifndef ENGINE_TERRAIN_H
#define ENGINE_TERRAIN_H
#include "engine/script_bind.h"
#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "engine/savefile.h"

// Heightmap terrain: a square grid of heights, for big open landscapes.
//
// The grid has (cells + 1) x (cells + 1) height samples, 'spacing' metres apart. The terrain
// starts at world (0, 0) and runs to (cells * spacing) along +X and +Z. Every sample also
// has four layer weights (the "splat map"), which blend up to eight ground looks: grass where
// layer 0 is strong, rock where layer 2 is, and so on.
//
// It is drawn in tiles of TERRAIN_TILE cells. Far tiles use fewer triangles (level of
// detail), and each tile has a short skirt hanging below its edges, so the seams between
// a near tile and a coarser far one never show gaps.
//
//   Terrain_Create        a flat terrain (every height 0, all layer 0)
//   Terrain_HeightAt      the ground height under a world point (smooth between samples)
//   Terrain_Raycast       where a ray first meets the ground (mouse picking, line of sight)
//   Terrain_ApplyBrush    raise, lower, smooth, flatten, roughen or paint a round area
//   Terrain_BeginEdit/EndEdit   wrap a brush stroke; EndEdit returns an undo record
//   Terrain_Save/Load     its own file (JSON + raw data), or a section inside any SaveFile
//
// Edits mark the tiles they touch; Terrain_Draw rebuilds those before drawing.
// Everything except Terrain_Draw (and the mesh work it does) runs without a window, so a
// server or a tool can load a terrain and ask it for heights.

#define TERRAIN_TILE       32     // cells per tile side
#define TERRAIN_FORMAT     2      // the JSON file's "format"; the old binary files count as 1 (migrate.h)
#define TERRAIN_LAYERS     8
#define TERRAIN_PATH_MAX   128   // a layer texture path
#define TERRAIN_SURFACE_MAX 32   // a layer's surface name
#define TERRAIN_MIN_CELLS  64
#define TERRAIN_MAX_CELLS  2048    // one map, or one region of a streamed world
#define TERRAIN_WORLD_FORMAT 3     // the JSON "format" of a streamed world's index
#define TERRAIN_MAX_REGIONS 64     // regions per side of a streamed world

typedef struct Terrain Terrain;          // opaque: the engine owns it

// ---------- Life ----------

// 'cells' is rounded up to a multiple of TERRAIN_TILE and kept within the limits above.
Terrain *Terrain_Create(int cells, float spacing);
void     Terrain_Free(Terrain *terrain);
Terrain *Terrain_Clone(const Terrain *terrain);       // heights, splat and layer settings (not meshes)

EB_SCRIPT int      Terrain_Cells(const Terrain *terrain);
EB_SCRIPT float    Terrain_Spacing(const Terrain *terrain);
EB_SCRIPT float    Terrain_Size(const Terrain *terrain);                 // metres per side
EB_SCRIPT Vector3  Terrain_Center(const Terrain *terrain);               // middle of the grid, on the ground

// ---------- Asking about the ground ----------

EB_SCRIPT float    Terrain_HeightAt(const Terrain *terrain, float x, float z);   // outside: the nearest edge
EB_SCRIPT Vector3  Terrain_NormalAt(const Terrain *terrain, float x, float z);   // the ground's up direction
EB_SCRIPT bool     Terrain_Contains(const Terrain *terrain, float x, float z);
// First point where the ray meets the ground within max_dist metres; false if none.
EB_SCRIPT bool     Terrain_Raycast(const Terrain *terrain, Ray ray, float max_dist, Vector3 *hit);

// ---------- Samples (for tools and generators) ----------

EB_SCRIPT float    Terrain_GetSample(const Terrain *terrain, int ix, int iz);    // 0 outside the grid
EB_SCRIPT void     Terrain_SetSample(Terrain *terrain, int ix, int iz, float h);
// How much of each layer a sample has, 0..255. They always add up to 255.
typedef struct { uint8_t w[TERRAIN_LAYERS]; } TerrainWeights;
TerrainWeights Terrain_GetWeights(const Terrain *terrain, int ix, int iz);
void     Terrain_SetWeights(Terrain *terrain, int ix, int iz, TerrainWeights weights);   // rescaled to 255
EB_SCRIPT int      Terrain_GetWeight(const Terrain *terrain, int ix, int iz, int layer);
// The same for layers 0..3 alone, in r, g, b, a. SetSplat takes the others away.
EB_SCRIPT Color    Terrain_GetSplat(const Terrain *terrain, int ix, int iz);
void     Terrain_SetSplat(Terrain *terrain, int ix, int iz, Color weights);   // rescaled to 255

// ---------- What the ground is ----------
// Every layer has a surface name ("grass", "dirt", "rock", "sand" at first; yours to rename
// in the editor's Layer look): the one of the layer that is strongest under a point, for
// footsteps, foliage, AI and the like. "" over a hole or outside the terrain.
EB_SCRIPT const char *Terrain_SurfaceAt(const Terrain *terrain, float x, float z);
EB_SCRIPT int      Terrain_LayerAt(const Terrain *terrain, float x, float z);      // 0..7, -1 over a hole or outside
void     Terrain_SplatAt(const Terrain *terrain, float x, float z, float weights[TERRAIN_LAYERS]);   // smooth, adds up to 1
EB_SCRIPT const char *Terrain_LayerSurface(const Terrain *terrain, int layer);
void     Terrain_SetLayerSurface(Terrain *terrain, int layer, const char *name);

// ---------- Holes ----------
// A hole is a whole cell with no ground: nothing is drawn there, rays and physics pass
// through it, and stairs can lead down into a space below. HeightAt still answers with the height the
// ground would have (so a hole's edge can be matched); use IsHole to tell. Holes are saved
// with the terrain (a ".holes.raw" next to it, only when there are any) and are part of undo.
EB_SCRIPT bool     Terrain_IsHole(const Terrain *terrain, float x, float z);        // the cell under the point
bool     Terrain_GetHole(const Terrain *terrain, int ix, int iz);                  // cell ix, iz (0..cells-1)
EB_SCRIPT void     Terrain_SetHole(Terrain *terrain, int ix, int iz, bool hole);
EB_SCRIPT int      Terrain_HoleCount(const Terrain *terrain);

// Heights from a picture: black = min_h, white = max_h, stretched over the whole terrain.
void     Terrain_ImportHeights(Terrain *terrain, Image heightmap, float min_h, float max_h);
// The same from a file, at full precision: a PNG (8 or 16 bits a channel; 16 gives 65536 steps, so
// slopes stay smooth where 8 bits would show terraces), or a square ".r16"/".raw" (16-bit
// little-endian, what World Machine, Gaea and the like export). false (and logged) if unreadable.
bool     Terrain_ImportHeightFile(Terrain *terrain, const char *path, float min_h, float max_h);

// ---------- Brushes ----------

typedef enum {
    TERRAIN_BRUSH_RAISE,
    TERRAIN_BRUSH_LOWER,
    TERRAIN_BRUSH_SMOOTH,
    TERRAIN_BRUSH_FLATTEN,     // pulls toward target_height
    TERRAIN_BRUSH_NOISE,       // roughens with deterministic noise
    TERRAIN_BRUSH_PAINT,       // adds 'layer' to the splat map
    TERRAIN_BRUSH_HOLE,        // cuts holes: every cell whose centre is in the brush (hard edge)
    TERRAIN_BRUSH_FILL,        // closes holes again
    TERRAIN_BRUSH_LEVEL,       // a flat plateau: target_height inside the brush, blending out by falloff
    TERRAIN_BRUSH_COUNT
} TerrainBrushOp;

typedef struct {
    TerrainBrushOp op;
    Vector2 center;            // world x, z
    float   radius;            // metres
    float   strength;          // raise/lower: metres per second at the centre; others: 0..~10
    float   falloff;           // 0 = hard edge, 1 = fades all the way from the centre
    float   target_height;     // FLATTEN
    int     layer;             // PAINT: 0..TERRAIN_LAYERS-1
} TerrainBrush;

// One frame of brushing; dt scales the strength, so a held brush works the same at any FPS.
void     Terrain_ApplyBrush(Terrain *terrain, const TerrainBrush *b, float dt);
// How strongly a brush reaches a point 'dist' metres from its centre (0..1).
float    Terrain_BrushWeight(const TerrainBrush *b, float dist);

// Changing the ground while the game runs, with plain arguments (Lua: Terrain.Raise(x, z, 4, -1.5) for a crater). What is seen, walked
// on and collided with follows at once; the navigation mesh does when it is baked again (Navigation.bake()). Each reaches 'radius'
// metres from (x, z). A saved game keeps the changes (docs/parking-levels.md); the terrain's file never changes.
EB_SCRIPT void Terrain_Raise(Terrain *terrain, float x, float z, float radius, float metres);        // a smooth hill, or a crater when metres is below 0
EB_SCRIPT void Terrain_Flatten(Terrain *terrain, float x, float z, float radius, float height);      // level ground at that height, easing out over its outer third
EB_SCRIPT void Terrain_Paint(Terrain *terrain, float x, float z, float radius, int layer, float amount);   // amount 0..1: how much of the layer (0..7) is added
EB_SCRIPT void Terrain_CutHole(Terrain *terrain, float x, float z, float radius, bool open);         // false closes the holes there

// ---------- Roads and paths ----------

// A road along a polyline of world points (their y is the road's height where 'level' is on):
// the ground under it is levelled to that line, blending back into the land over 'shoulder'
// metres on each side, and the layer is painted on the road itself (width wide, with a soft edge
// one cell wide). Corners are straight, so a curve needs many points (the editor takes them from a Spline's curve). One call = one edit
// (wrap it in Terrain_BeginEdit/EndEdit for undo).
typedef struct {
    float width;               // metres, the surface
    float shoulder;            // metres each side that blend the ground into the road (0 = a cut edge)
    int   layer;               // painted layer, or -1 to leave the paint alone
    bool  level;               // also shape the ground (else only paint)
} TerrainRoad;
void     Terrain_ApplyRoad(Terrain *terrain, const Vector3 *points, int count, const TerrainRoad *road);

// ---------- Undo ----------

// Everything changed between BeginEdit and EndEdit becomes one undo record: a delta that
// keeps, for each 16 x 16 block of samples that changed, its samples before and after.
// BeginEdit copies nothing; a block is saved the first time an edit writes to it.
// EndEdit returns NULL if nothing changed (writes that put back the same values count as none).
typedef struct TerrainUndo TerrainUndo;

void         Terrain_BeginEdit(Terrain *terrain);
TerrainUndo *Terrain_EndEdit(Terrain *terrain);
void         Terrain_Undo(Terrain *terrain, const TerrainUndo *u);   // back to before the edit
void         Terrain_Redo(Terrain *terrain, const TerrainUndo *u);   // forward to after it
int          Terrain_UndoBytes(const TerrainUndo *u);          // memory it holds
int          Terrain_UndoBlocks(const TerrainUndo *u);         // changed blocks it keeps
void         Terrain_FreeUndo(TerrainUndo *u);

// ---------- Look ----------

// A layer's look: a texture repeated every 1/tiling metres, times a tint. With no texture
// (id 0) the layer is a plain colour. The terrain does not own the texture: unload it
// yourself after Terrain_Free.
void     Terrain_SetLayer(Terrain *terrain, int layer, Texture2D tex, Color tint, float tiling);
EB_SCRIPT Color Terrain_LayerTint(const Terrain *terrain, int layer);            // layer 0..7
float    Terrain_LayerTiling(const Terrain *terrain, int layer);
EB_SCRIPT void Terrain_SetLayerTint(Terrain *terrain, int layer, Color tint);    // at once and without cost: grass that turns yellow in autumn
bool     Terrain_TintsChanged(const Terrain *terrain);     // by Terrain_SetLayerTint, since it was made or loaded
void     Terrain_SetLayerTiling(Terrain *terrain, int layer, float tiling);
// A layer's texture file (relative to the project, or an asset reference; "" = none). It is
// saved with the terrain; Scene_Lighting loads it and hands it to Terrain_SetLayer.
// It may be a material (.mat) instead: its colour, normal, roughness, occlusion and height maps are then used, and its colour.
const char *Terrain_LayerTexture(const Terrain *terrain, int layer);
void     Terrain_SetLayerTexture(Terrain *terrain, int layer, const char *path);

// How the layers meet and lie. All 0: plainly mixed, and seen from above.
typedef struct {
    float blend;               // 0..1: where two layers meet, the higher parts of one stand out of the other (stones out of sand), by the height maps or the brightness of the pictures
    float cliffs;              // 0..1: steep ground takes its pictures from the side too, so they are not stretched down a cliff
    float variation;           // 0..1: hides that the pictures repeat
} TerrainGround;
#define TERRAIN_GROUND_NEW ((TerrainGround){ 0.5f, 1.0f, 0.5f })        // what the editor gives new terrains
TerrainGround Terrain_Ground(const Terrain *terrain);
void     Terrain_SetGround(Terrain *terrain, TerrainGround ground);

// Sun direction (the way the light travels), sun and ambient colours, and distance fog
// (density 0 = none). Shared by every terrain.
void     Terrain_SetLighting(Vector3 sun_dir, Color sun, Color ambient);
// The same light, as 0..1 colors (Scene_Draw lights models with it).
void     Terrain_GetLighting(Vector3 *sun_dir, Vector3 *sun, Vector3 *ambient);
void     Terrain_SetFog(Color color, float density);
void     Terrain_GetFog(Vector3 *color, float *density);   // 0..1 colour
void     Terrain_SetFogStart(float metres);                // the distance before the fog begins (0: at the eye)
float    Terrain_FogStart(void);

// ---------- Overlays and decals ----------

// Things drawn on the ground in the terrain's own shader, so they follow every hill with no z-fighting,
// light and fog like the ground, and cost nothing per frame while nothing changes. All of it works without
// a window (the picture is made on the first draw).
//
// An OVERLAY is a grid of numbers (mana, danger, who owns what, a heat map) laid over a rectangle of the
// world and shown through a colour ramp. There are TERRAIN_OVERLAYS of them (0 and 1), drawn in order.
//   Terrain_SetOverlay      the world rectangle (x, z, size_x, size_z) and the grid's size (up to 4096 x 4096); all values 0
//   Terrain_SetOverlayRamp  value 'lo' is the first colour, 'hi' the last, the rest blend between (alpha too: a
//                           clear first colour leaves the ground alone); a value outside is the nearest end, NaN is clear
//   Terrain_UpdateOverlay   rows of w values into the rectangle (x, y) of the grid; only that part is converted again, and the
//                           picture is sent to the GPU once at the next draw (4 MB at 1024 x 1024), so a big overlay can be
//                           refreshed a slice a frame
//   Terrain_OverlayAt       the value at a world point (nearest cell), NaN outside
// width 0 removes an overlay.
#define TERRAIN_OVERLAYS 2
EB_SCRIPT bool Terrain_SetOverlay(Terrain *terrain, int slot, int width, int height, float x, float z, float size_x, float size_z);   // width 0 removes it
void  Terrain_SetOverlayRamp(Terrain *terrain, int slot, const Color *colors, int count, float lo, float hi);
void  Terrain_UpdateOverlay(Terrain *terrain, int slot, int x, int y, int w, int h, const float *values);
EB_SCRIPT float Terrain_OverlayAt(const Terrain *terrain, int slot, float x, float z);   // NaN outside

// A DECAL is a shape or a picture projected straight down onto the ground: a selection ring, a border line, a
// target mark. The list is replaced as a whole (up to TERRAIN_MAX_DECALS; the rest are ignored), so set it each
// frame from what is selected; drawing them costs one pass of a loop per decal.
//   center, size   world x / z, and the half width and half length (a circle's radius when both are equal)
//   angle          radians, turning it about its centre
//   shape          DISC, RING (thickness: the share of the radius it takes, 0..1), SQUARE, FRAME (a square's
//                  outline, the same thickness) or IMAGE (the picture from Terrain_SetDecalImage, tinted by color)
#define TERRAIN_MAX_DECALS 64
typedef enum { TERRAIN_DECAL_DISC, TERRAIN_DECAL_RING, TERRAIN_DECAL_SQUARE, TERRAIN_DECAL_FRAME, TERRAIN_DECAL_IMAGE } TerrainDecalShape;
typedef struct { Vector2 center, size; float angle; int shape; Color color; float thickness; } TerrainDecal;
void  Terrain_SetDecals(Terrain *terrain, const TerrainDecal *decals, int count);
int   Terrain_DecalCount(const Terrain *terrain);
void  Terrain_SetDecalImage(Terrain *terrain, Texture2D image);     // not owned: unload it after Terrain_Free

// The same for scripts, with plain arguments (Lua: Terrain.SetOverlayColors(0, low, mid, high, 0, 100) ...)
EB_SCRIPT void Terrain_SetOverlayColors(Terrain *terrain, int slot, Color low, Color mid, Color high, float lo, float hi);   // a three-colour ramp
EB_SCRIPT void Terrain_FillOverlay(Terrain *terrain, int slot, float value);                       // every cell
EB_SCRIPT void Terrain_PaintOverlay(Terrain *terrain, int slot, float x, float z, float radius, float value);   // the cells whose centre is within radius
// Decal number 'index' (0 up; at most one past the last set); Terrain.ClearDecals() removes them all. shape: 0 disc, 1 ring, 2 square, 3 frame, 4 image
EB_SCRIPT void Terrain_SetDecal(Terrain *terrain, int index, Vector2 center, Vector2 size, float angle, int shape, Color color, float thickness);
EB_SCRIPT void Terrain_ClearDecals(Terrain *terrain);

// ---------- Drawing ----------

// Draw inside BeginMode3D. 'eye' picks each tile's level of detail.
void     Terrain_Draw(Terrain *terrain, Vector3 eye);
void     Terrain_SetWireframe(bool on);
int      Terrain_TilesDrawn(void);          // by the last Terrain_Draw
// A shader of your own for the ground's surface (.glsl, or .hlsl on Direct3D 11; the Terrain component's "surface" calls this every frame,
// so a game rarely does). file: the project path without ".glsl". The file holds one GLSL function the standard
// terrain shader calls for every pixel, after the layers are blended and before the lights:
//     void terrain_surface(inout vec3 albedo, inout vec3 N, inout float rough, vec3 P, vec4 splat, vec2 uv)
// albedo: the blended colour; N: the normal; rough: roughness (0.9); P: the world position; splat: the four layer weights.
// Also declared for you: uniform vec4 userParam0..3, uniform sampler2D userMap0..3, uniform float userTime.
// "" (or a file that does not build) = the standard look. The file is read again when it changes.
void     Terrain_SetSurfaceShader(const char *root, const char *file, const float params[16], const unsigned maps[4]);
void     Terrain_UnloadShared(void);        // the shader; call before CloseWindow

// ---------- Streaming: terrain bigger than memory ----------
//
// A streamed world is a Terrain too (every function above works on it, across region borders
// included), but its ground is a square grid of regions, each its own file. Only the ones
// around a point (the camera or the player) stay in memory.
//
//   regions x regions        a grid of equal squares; 16 x 16 regions of 512 m at 1 m spacing is 8 x 8 km
//   region file              "<name>.regions/r<x>_<z>.terrain": an ordinary terrain file of region_cells cells
//   index file               "<name>.terrain": JSON, "format" 3 (see below); a region without a file is flat
//   shared edges             neighbouring regions both hold the samples on their border, and edits keep them equal
//   window                   (2 * radius + 1)^2 regions around the focus stay loaded: 3 x 3 by default
//   far mesh                 a coarse mesh of the whole world (every 16 m) is drawn wherever the detailed
//                            terrain is not (yet), so the horizon is always there and fades into the fog
//
// Loading runs on the job system (Jobs_Init), a few regions at a time, and the meshes are built a few
// tiles a frame, so nothing hitches. Without Jobs_Init the loads run on the calling thread.
// Colliders exist only for loaded regions: over ground that is not loaded, a query finds nothing,
// and a character or body stands still instead of falling (see Physics).
//
//   Terrain_CreateWorld   a new, flat, empty world (no files until it is saved)
//   Terrain_MakeWorld     an old single map as one or more regions of a world
//   Terrain_Stream        move the loaded window to a point, start loads, drop far regions
//   Terrain_Draw          also streams, around its 'eye', unless Terrain_Stream was called by the game
//
// The index file:
//   { "format": 3, "kind": "world", "regions": 16, "region_cells": 512, "spacing": 1,
//     "layers": [ ... as in a map ... ], "region_dir": "main.regions", "far": "main.far",
//     "far_step": 16, "present": [ 0, 1, 17, ... ] }        regions that have a file (z * regions + x)
//   far: raw, little-endian: heights (float32) then splat (rgba8) of (far_cells + 1)^2 samples.
// Saving a world to another path (autosave) writes only the changed regions and a "base_regions"
// folder where the others are found.

typedef enum {
    TERRAIN_REGION_EMPTY,      // no file: flat ground
    TERRAIN_REGION_ON_DISK,    // has a file, not in memory
    TERRAIN_REGION_LOADING,
    TERRAIN_REGION_LOADED,
    TERRAIN_REGION_DIRTY,      // in memory, changed since it was saved
    TERRAIN_REGION_FAILED,     // its file would not read: left alone, never overwritten
} TerrainRegionState;

// What a query does over a region that is not loaded: nothing (no ground there), or load it now.
typedef enum { TERRAIN_QUERY_SKIP, TERRAIN_QUERY_LOAD } TerrainQueryMode;

typedef struct {
    int    loaded, loading, dirty;       // regions in memory, being read, changed and unsaved
    size_t bytes;                        // memory held by the loaded regions and the far data
    int    tiles_pending;                // tile meshes still to build (last Terrain_Draw)
} TerrainStreamInfo;

Terrain *Terrain_CreateWorld(int regions, int region_cells, float spacing);
// A copy of 'map' placed at region (at_x, at_z) of a new world. Its edge samples repeat past the map's
// edge, to fill the regions it covers. The new world is in memory and every region it holds is unsaved.
Terrain *Terrain_MakeWorld(const Terrain *map, int regions, int region_cells, int at_x, int at_z);

bool     Terrain_IsStreamed(const Terrain *terrain);
bool     Terrain_IsDirty(const Terrain *terrain);      // edited since it was loaded or saved (a world: any region)

// Settings. radius: regions each way kept loaded (default 1); installs: regions put in place per
// Terrain_Stream call (default 1, so a frame never takes more); tile_builds: tile meshes built per
// Terrain_Draw (default 8); far: draw the far mesh (default on).
void     Terrain_StreamSettings(Terrain *terrain, int radius, int installs, int tile_builds, bool far);
void     Terrain_SetQueryMode(Terrain *terrain, TerrainQueryMode mode);
// Moves the window to (x, z): starts loading the regions it needs, puts finished ones in place and
// frees unchanged ones that are out of it. Call it every frame with the player. Once called, Terrain_Draw leaves
// the window to you.
void     Terrain_Stream(Terrain *terrain, float x, float z);
// Blocks until every region the window needs is in place (a loading screen, a test).
void     Terrain_StreamWait(Terrain *terrain);
// Loads a region now, on this thread. false if it cannot be read.
bool     Terrain_LoadRegion(Terrain *terrain, int rx, int rz);
bool     Terrain_UnloadRegion(Terrain *terrain, int rx, int rz);       // false if changed and unsaved, or not loaded
EB_SCRIPT bool Terrain_IsLoadedAt(const Terrain *terrain, float x, float z);     // true if the ground under the point is in memory (a map: always)
EB_SCRIPT int  Terrain_Regions(const Terrain *terrain);                          // per side; 1 for a map
EB_SCRIPT int  Terrain_RegionCells(const Terrain *terrain);                      // cells per region side; a map: its cells
void     Terrain_RegionAt(const Terrain *terrain, float x, float z, int *rx, int *rz);   // the region holding a point (clamped)
TerrainRegionState Terrain_RegionState(const Terrain *terrain, int rx, int rz);
Terrain *Terrain_Region(Terrain *terrain, int rx, int rz);                     // a loaded region's own map (for tools); NULL if not loaded
TerrainStreamInfo Terrain_StreamInfo(const Terrain *terrain);

// ---------- Saving ----------

// Inside any SaveFile: sections "TRRN" (heights), "TSPL" (splat map) and "TLAY" (layer
// tints and tiling).
bool     Terrain_Write(const Terrain *terrain, SaveFile *sf);
Terrain *Terrain_Read(const SaveFile *sf);                  // NULL if missing or damaged

// Its own file: Terrain_Save writes 'path' (e.g. "terrain/main.terrain") as a JSON
// description, and the two big arrays as raw files next to it, named after the file without
// its extension:
//
//   {
//     "format": 2,
//     "cells": 512,                       samples per side = cells + 1
//     "spacing": 1,                       metres between samples
//     "layers": [ { "tint": [96, 140, 70, 255], "tiling": 0.25 }, ... ],   layers 0..3
//     "heights": "main.heights.raw",      file name, in the same folder as the JSON
//     "heights_type": "f32le",
//     "splat": "main.splat.raw",
//     "splat_type": "rgba8"
//   }
//
//   heights: (cells+1)^2 little-endian float32 heights, row by row (index = iz * n + ix).
//   splat:   (cells+1)^2 samples of 4 bytes, layer 0..3 weights, same order.
//
// The raw files are written first and the JSON last, each through "<file>.tmp" and a rename.
// Terrain_Load reads that JSON form (checking every size against the files), and also the
// older binary form (a SaveFile holding the sections above), so old .terrain files still
// open; the next Terrain_Save turns them into JSON.
bool     Terrain_Save(const Terrain *terrain, const char *path);

// Changes: what is not as in the terrain's file, for a saved game: the blocks of samples that differ from the file (of a world, in its
// changed regions), overlays and decals. NULL if there is nothing. The bytes are the caller's to free. Load them into the same terrain
// after reading it from its file. false: damaged, or the terrain has another size now.
unsigned char *Terrain_SaveChanges(const Terrain *terrain, const char *path, size_t *size);
bool     Terrain_LoadChanges(Terrain *terrain, const void *bytes, size_t size);
Terrain *Terrain_Load(const char *path);                    // NULL if missing or damaged

#endif
