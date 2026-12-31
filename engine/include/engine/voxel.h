#ifndef ENGINE_VOXEL_H
#define ENGINE_VOXEL_H
#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>

#define CHUNK_N 16                 // cells per side
#define CHUNK_S (CHUNK_N + 1)      // sample points per side (one sample = one 1 m voxel)

// Density range. Air is deliberately stronger than solid: with marching cubes on a
// 1 m grid, equal strengths make a 1x2 tunnel diamond-shaped and too tight to walk in.
// 0.6 is the smallest solid cap that fits a 0.6 m wide, 1.8 m tall player.
#define VOXEL_AIR   (-1.0f)
#define VOXEL_SOLID ( 0.6f)

// Every density that enters a chunk goes through this, so all paths agree
static inline float Voxel_ClampDensity(float d) {
    if (d < VOXEL_AIR)   return VOXEL_AIR;
    if (d > VOXEL_SOLID) return VOXEL_SOLID;
    return d;
}

// Material ID per sample. The engine only knows numbers; the game names them.
// 16 bits: room for modded blocks. The engine's per-material tables hold VOXEL_MAT_MAX
// entries; a number at or past that is treated as "unregistered" (magenta, smooth, solid).
typedef uint16_t VoxelMaterial;
#define VOXEL_MAT_MAX 4096


// How a material is drawn and collided with. Smooth voxels (terrain) are meshed with
// marching cubes. Cube voxels (logs, planks, ...) are drawn as exact 1 m boxes.
// The game registers a shape per material; unregistered materials are smooth.
typedef enum { VOXEL_SHAPE_SMOOTH = 0, VOXEL_SHAPE_CUBE = 1 } VoxelShape;

// Collision: a point inside a solid cube voxel's 1 m box has this density.
#define VOXEL_CUBE_DENSITY 1.0f

// Meshing: where a cube stands, the surface mesher sees this value instead, which counts as
// air. Cubes are drawn separately, as exact boxes, so they never blend into the terrain.
// It is exactly -VOXEL_SOLID so that terrain beside a cube ends halfway between the two
// samples, which is the cube's face: no gap, no overlap. Collision blends with it too.
#define VOXEL_CUBE_FIELD (-VOXEL_SOLID)

void Voxel_SetShape(VoxelMaterial id, VoxelShape shape);
bool Voxel_IsCube(VoxelMaterial id);

// Liquids (water): a voxel whose density is AIR but whose material is a liquid. It is not
// solid (you walk and dig through it) and is drawn as a separate see-through mesh: faces only
// where liquid meets open air. The material's colours are used, alpha included.
// A liquid sample's density, from -1 to 0, is how full it is: -1 (VOXEL_AIR, the default) is brim full,
// smaller amounts lower the surface. A game that gives a gradual fill (a planet's ocean, say, filled by
// how far the sample is below sea level) gets a smooth surface; with all -1 the surface is stepped.
void Voxel_SetLiquid(VoxelMaterial id, bool liquid);
bool Voxel_IsLiquid(VoxelMaterial id);

// Game supplies this: returns density (positive = solid, negative = air).
// If material is not NULL, also writes the material at this point.
typedef float (*DensityFn)(float x, float y, float z, void *user, VoxelMaterial *material);

// Optional, faster: the game fills a whole chunk at once. (ox, oy, oz) is the world position
// of sample [0][0][0]; write CHUNK_S^3 values, index x + CHUNK_S * (y + CHUNK_S * z).
// Lets the game work out per-column things (hill height, soil depth) once per column
// instead of once per sample. It must give exactly what the DensityFn gives.
typedef void (*ChunkFillFn)(int ox, int oy, int oz, float *density, VoxelMaterial *material, void *user);

typedef struct {
    int           cx, cy, cz;                                  // chunk coordinates
    float         density [CHUNK_S * CHUNK_S * CHUNK_S];       // the simulation data
    VoxelMaterial material[CHUNK_S * CHUNK_S * CHUNK_S];       // what each sample is made of
    Model         model;                                       // the render data
    bool          has_model;
    Model         liquid;                                      // see-through liquid surfaces
    bool          has_liquid;
    bool          dirty;    // density changed, mesh is out of date
    bool          edited;   // a voxel was set (informational; edits are replayed on load)
    unsigned char sky[CHUNK_S * CHUNK_S * CHUNK_S];   // light from the sky, 0 to 15, per sample (ChunkMap_SetCaveLight)
    bool          sky_valid;                          // sky has been worked out: meshes use it
    bool          light_dirty;                        // density or a neighbour changed: sky is out of date
    float        *col;      // the ground's triangles in world space (9 floats each) for physics; NULL = none
    int           col_tris;
    unsigned      ground;   // another number whenever col was worked out, and no two chunks share one; 0: not yet
    int           lod;      // 0: meshed from every sample; 1, 2, 3: from every 2nd, 4th, 8th (far away; ChunkMap_SetLod)
} Chunk;

// Colours used when meshing. 'top' is used on flat, upward-facing surfaces.
// Unregistered materials draw magenta so mistakes are obvious.
void Voxel_SetMaterial(VoxelMaterial id, Color side, Color top);

// Light over the whole terrain (day and night). Every chunk is drawn multiplied by this colour.
void  Voxel_SetLight(Color light);
Color Voxel_Light(void);

// ---------- Textures ----------
// Chunks are drawn with one shader that projects atlas tiles onto each triangle along the
// world axis it faces most: marching cubes makes arbitrary triangles with no texture
// coordinates, so the texture comes from where a point is in the world instead. One texture
// lookup per pixel, so it stays cheap on weak integrated graphics.
//
//   Voxel_InitRenderer  once, after the window opens (it compiles the shader)
//   Voxel_SetAtlas      the texture holding every tile (see engine/atlas.h)
//   Voxel_SetTiles      which tile a material shows on its sides and on top; -1 = plain colour
//   Voxel_SetFog        colour, and the distances where fog starts and where it is complete
//   Voxel_SetFogExp     exponential fog by density, as a PostFx sets it
//   Voxel_SetCamera     every frame, before drawing: where the eye is (for the fog)
//
// Without a renderer or an atlas, chunks draw in plain material colours as before.
bool Voxel_InitRenderer(void);
void Voxel_ShutdownRenderer(void);
void Voxel_SetAtlas(Texture2D atlas, int tile_px, int cols);
void Voxel_SetTiles(VoxelMaterial id, int side_tile, int top_tile);
void Voxel_SetFog(Color color, float start, float end);
// Exponential fog (what a PostFx's fog does to terrain and models), on top of the linear one:
// density 0 switches it off. It uses the colour given here.
void Voxel_SetFogExp(Color color, float density, float start);
void Voxel_SetCamera(Vector3 eye);
void Voxel_SetTexturesEnabled(bool on);  // off: plain colours (cheaper); takes effect at once
bool Voxel_TexturesEnabled(void);

// Which way is "up" at a world position (a unit vector). Meshing asks once per chunk, at its
// centre: ground that faces up gets a material's 'top' colour and tile, and the baked light comes
// mostly from above. NULL (the default) means +y everywhere; a game with a round world gives its
// own. Set it before chunks are meshed, and back to NULL before the game's code is unloaded.
typedef Vector3 (*VoxelUpFn)(Vector3 position);
void Voxel_SetUpFn(VoxelUpFn fn);
Vector3 Voxel_UpAt(Vector3 position);       // which way is up at a point (+y without an up function)

void Chunk_Init(Chunk *c, int cx, int cy, int cz);
void Chunk_Fill(Chunk *c, DensityFn fn, void *user);
void Chunk_FillWith(Chunk *c, ChunkFillFn fill, void *user);
void Chunk_Remesh(Chunk *c);
// Remeshing in two halves, so the slow half can run on a worker thread: Chunk_BuildMesh makes the
// vertices (reads the chunk and nothing else, so it may run on any thread while nothing changes
// the chunk; the up function, if any, is called from that thread too), Chunk_ApplyMesh sends them
// to the graphics card (main thread; takes the mesh, and a NULL mesh clears the chunk's drawing).
// Chunk_BuildMesh returns NULL when the chunk has nothing to draw. Call Voxel_PrepareMeshing once
// on the main thread before the first Chunk_BuildMesh on another.
typedef struct ChunkMesh ChunkMesh;
void       Voxel_PrepareMeshing(void);
ChunkMesh *Chunk_BuildMesh(const Chunk *c);
void       Chunk_ApplyMesh(Chunk *c, ChunkMesh *mesh);
// The same without a graphics card: keeps only the ground's triangles (for physics) and frees the mesh.
void       Chunk_ApplyCollision(Chunk *c, ChunkMesh *mesh);
void       Chunk_RemeshCollision(Chunk *c);
void       ChunkMesh_Free(ChunkMesh *mesh);
// The same inside a grid that is moved and turned: 'parent' takes the chunk's own space to the world.
void Chunk_DrawIn(const Chunk *c, Matrix parent);
void Chunk_DrawLiquidIn(const Chunk *c, Matrix parent);
void Chunk_Draw(const Chunk *c);
void Chunk_DrawLiquid(const Chunk *c);   // after everything solid; see ChunkMap_DrawLiquids
void Chunk_Free(Chunk *c);

// Set one voxel (integer world coordinates). Returns true if it lies in this chunk
// and something changed. Border voxels are shared by neighbouring chunks.
bool Chunk_SetVoxel(Chunk *c, int wx, int wy, int wz, float density, VoxelMaterial mat);
// Read one voxel. Returns false if it is outside this chunk.
bool Chunk_GetVoxel(const Chunk *c, int wx, int wy, int wz, float *density, VoxelMaterial *mat);
// Nearest stored density at a world point. Returns false if outside this chunk.
bool Chunk_Sample(const Chunk *c, float wx, float wy, float wz, float *out);

#endif
