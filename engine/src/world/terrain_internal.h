#ifndef WORLD_TERRAIN_INTERNAL_H
#define WORLD_TERRAIN_INTERNAL_H
// Private to terrain.c (one map) and terrain_stream.c (a world made of regions): the Terrain
// struct, and what the two files share. Not part of the public API.
#include "engine/terrain.h"
#include "engine/render.h"
#include "engine/bytes.h"
#include "cJSON.h"
#include <stdbool.h>
#include <stdint.h>

#define LODS          4                       // steps of 1, 2, 4, 8 samples
#define UNDO_BLOCK 16            // samples per undo block side

// One block's samples, before and after an edit. Blocks on the far edges are cut short (w, d).
typedef struct {
    int   x0, z0, w, d;
    float before_h[UNDO_BLOCK * UNDO_BLOCK], after_h[UNDO_BLOCK * UNDO_BLOCK];
    TerrainWeights before_s[UNDO_BLOCK * UNDO_BLOCK], after_s[UNDO_BLOCK * UNDO_BLOCK];
    uint8_t before_k[UNDO_BLOCK * UNDO_BLOCK], after_k[UNDO_BLOCK * UNDO_BLOCK];     // hole flags
} UndoBlock;

// An undo record of one map is a list of blocks. One of a world is a list of those, one per
// region the edit touched.
struct TerrainUndo {
    UndoBlock *block;         // only the blocks whose samples changed
    int        count;
    struct TerrainUndo **part;      // a world's: one record per region (block is NULL)
    int       *part_region;         // region index of each part
    int        parts;
};

typedef struct {
    Mesh  mesh[LODS];         // a level of detail is built when it is first wanted
    uint8_t have;             // bit l: mesh[l] exists and matches the heights
    bool  built;              // false: the heights changed; the meshes are out of date
    int8_t lod;               // the level last wanted + 1 (0 none), kept to stop flickering at a border
    float min_y, max_y;       // height range of the tile (for picking its LOD)
} Tile;

#define TERRAIN_FIRST_LAYER ((TerrainWeights){ { 255 } })
bool    terrain_uses_more(const TerrainWeights *w, size_t count);          // is there any of layers 4 up?

typedef struct StreamWorld StreamWorld;

struct Terrain {
    int      cells, n;        // n = samples per side = cells + 1
    float    spacing;
    float   *h;               // n * n heights
    TerrainWeights *splat;    // n * n layer weights
    uint8_t *hole;            // n * n: 1 = the cell whose corner this sample is has no ground (cells x, z < cells)
    int      hole_cells;      // how many are set
    float    min_h, max_h;    // never shrinks while editing: a safe box for raycasts
    unsigned version;         // another number whenever heights or holes changed, and no two terrains share one
    bool     dirty;           // edited since it was loaded or saved

    int      tiles;           // tiles per side
    Tile    *tile;

    Texture2D layer_tex[TERRAIN_LAYERS];
    char      layer_path[TERRAIN_LAYERS][TERRAIN_PATH_MAX];   // "" = plain white
    Color     layer_tint[TERRAIN_LAYERS];
    bool      tints_changed;                      // Terrain_SetLayerTint was used
    float     layer_tiling[TERRAIN_LAYERS];
    char      layer_surface[TERRAIN_LAYERS][TERRAIN_SURFACE_MAX];   // what the layer is, for footsteps and the like

    TerrainGround ground;
    uint64_t  ground_pictures;                    // which pictures the layers were last drawn with (ground_layers.c)

    // Editing: the samples are kept in blocks of UNDO_BLOCK x UNDO_BLOCK. The first write
    // to a block during an edit saves what the block held before it.
    bool     editing;
    int      blocks;          // blocks per side
    int     *slot;            // blocks * blocks: index in saved, -1 = untouched
    UndoBlock *saved;
    int      saved_count, saved_cap;

    // A region of a streamed world: where it sits, and who to ask about the samples beyond its edge
    float    origin_x, origin_z;        // world position of sample (0, 0)
    int      region_x, region_z;
    const StreamWorld *owner;           // NULL: a map of its own
    bool     evict_lods;                // keep only the level of detail in use (streamed regions)
    int      unload_at;                 // terrain_unload_some: where it stopped

    struct TerrainOverlays *overlays;    // overlays and decals (terrain_overlay.c); NULL until used

    // A streamed world: no samples of its own, only regions (cells = the whole world)
    StreamWorld *sw;
};

// terrain.c, for the streaming code
unsigned terrain_next_version(void);
unsigned terrain_last_version(void);             // the newest version any terrain has: the same as before, and no ground changed
// The newest version among what is in this rectangle (world x and z) and one sample beyond. False: some of it is not loaded.
bool     terrain_stamp(const Terrain *terrain, float x0, float z0, float x1, float z1, unsigned *stamp);
float   terrain_h(const Terrain *terrain, int ix, int iz);                    // clamped; beyond a region's edge: the neighbour's sample
void    terrain_mark_rect(Terrain *terrain, int x0, int z0, int x1, int z1);  // meshes using these samples are out of date (clamped, no dirty flag)
bool    terrain_write_file(const char *path, const void *data, size_t len);   // via "<path>.tmp" and a rename
void    terrain_path_dir(const char *path, char *out, size_t cap);
void    terrain_path_stem(const char *path, char *out, size_t cap);
bool    terrain_json_layers(Terrain *terrain, const cJSON *layers, const char *path);
cJSON  *terrain_layers_json(const Terrain *terrain);                                         // a cJSON array (caller owns)
void    terrain_ground_json(const Terrain *terrain, cJSON *doc);        // "ground" into a terrain's or world's file, and from it
void    terrain_json_ground(Terrain *terrain, const cJSON *doc);
void    terrain_copy_layers(Terrain *dst, const Terrain *src);
void    terrain_unload_meshes(Terrain *terrain);
int     terrain_unload_some(Terrain *terrain, int max_tiles);     // frees the meshes of up to that many tiles; returns how many tiles still have some
Terrain *terrain_new_shell(int cells, float spacing);              // no samples: a streamed world wraps its regions in one

// Drawing: a pass is begin, regions and meshes, end
typedef struct {
    RenderDraw  d;
    RenderState saved;
    bool        own;
    bool        cull;             // skip what is outside the view (only for the terrain's own pass)
    float       plane[4][4];      // left, right, bottom, top of the view: a point is inside when a*x + b*y + c*z + d >= 0
} TerrainPass;
// terrain_overlay.c: what the terrain's shader is given each frame
typedef struct {
    RenderImage image[2], decal_image;
    float       rect[8];            // per overlay: x, z, 1 / size_x, 1 / size_z
    float       on[4];              // overlay 0, overlay 1, decal count, 0
    const float *decal_a, *decal_b, *decal_c;   // TERRAIN_MAX_DECALS vec4 each
} TerrainOverlayDraw;
void    terrain_overlay_free(Terrain *terrain);
bool    terrain_overlay_prepare(Terrain *terrain, TerrainOverlayDraw *out);   // uploads what changed; false: nothing to draw
void    terrain_pass_begin(TerrainPass *p, const Terrain *layers, Vector3 eye, RenderShader with);
void    terrain_pass_end(TerrainPass *p);
// Geomorphing: the height change that moves a vertex (sample ix, iz) of a tile at 'step' onto the next coarser level's surface
float   terrain_morph_dy(const Terrain *terrain, int bx, int bz, int ix, int iz, int step);
void    terrain_pass_mesh(TerrainPass *p, const Mesh *m, float morph);   // morph 0..1: how far toward the next coarser level (geomorphing)
bool    terrain_pass_sees(const TerrainPass *p, Vector3 mn, Vector3 mx);     // a box may be in view
// Draws a region's tiles. Builds at most *budget meshes (< 0: no limit); returns how many tiles could
// not be drawn because the budget ran out.
int     terrain_pass_region(TerrainPass *p, Terrain *r, Vector3 eye, int *budget);
void    terrain_import_part(Terrain *terrain, const float *p, int w, int h, float min_h, float max_h, int ox, int oz, int total);
void    terrain_put_weights(Mesh *m, int v, TerrainWeights c);
void    terrain_reset_drawn(void);
void    terrain_ensure_shader(void);
char   *terrain_fs_source(const char *surface_code);      // the fragment shader's text (free it); NULL code: the standard look
const char *terrain_vs_source(void);
RenderShader terrain_shader(void);


// terrain_changes.c: bytes that grow
typedef struct { uint8_t *bytes; size_t size, cap; bool failed; } TerrainBytes;
void    terrain_put(TerrainBytes *out, const void *data, size_t size);
// terrain_overlay.c: the overlays and decals as bytes, for a saved game
bool    terrain_overlay_write(const Terrain *terrain, TerrainBytes *out);     // false: there are none
bool    terrain_overlay_read(Terrain *terrain, ByteReader *in);

// terrain_stream.c, called by the public functions in terrain.c when t->sw is set
void    ts_free(Terrain *terrain);
Terrain *ts_clone(const Terrain *terrain);
float   ts_height_at(const Terrain *terrain, float x, float z);
float   ts_sample(const Terrain *terrain, int ix, int iz);
void    ts_set_sample(Terrain *terrain, int ix, int iz, float h);
TerrainWeights ts_splat(const Terrain *terrain, int ix, int iz);
void    ts_set_splat(Terrain *terrain, int ix, int iz, TerrainWeights c);
bool    ts_get_hole(const Terrain *terrain, int ix, int iz);
bool    ts_is_hole(const Terrain *terrain, float x, float z);
void    ts_set_hole(Terrain *terrain, int ix, int iz, bool hole);
int     ts_hole_count(const Terrain *terrain);
void    ts_splat_at(const Terrain *terrain, float x, float z, float w[TERRAIN_LAYERS]);
void    ts_brush(Terrain *terrain, const TerrainBrush *b, float dt);
void    ts_road(Terrain *terrain, const Vector3 *pts, int n, const TerrainRoad *road);
void    ts_begin_edit(Terrain *terrain);
TerrainUndo *ts_end_edit(Terrain *terrain);
void    ts_undo(Terrain *terrain, const TerrainUndo *u, bool after);
void    ts_import(Terrain *terrain, const float *p, int w, int h, float min_h, float max_h);
void    ts_draw(Terrain *terrain, Vector3 eye, RenderShader with);
bool    ts_save(const Terrain *terrain, const char *path);
bool    ts_dirty(const Terrain *terrain);
float   ts_neighbour_h(const Terrain *r, int ix, int iz);      // a region's sample beyond its own grid
#define TERRAIN_REGION_PATH_MAX 1600
const Terrain *ts_changed_region(const Terrain *terrain, int i, char *path, size_t cap);     // region i if it has unsaved changes, and its file ("": it has none)
Terrain *ts_region_loaded(Terrain *terrain, int i);            // reads it now if need be; NULL if it cannot be read
void    ts_region_changed(Terrain *terrain, int i);            // its samples were written directly
Terrain *ts_load_index(cJSON *doc, const char *path);          // takes the document over; NULL on failure

#endif
