#ifndef ENGINE_SPLINEMESH_H
#define ENGINE_SPLINEMESH_H
#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "engine/spline.h"

// Things built along a spline (spline.h): walls, fences, roads, rivers, rails, pipes, towers.
//
// THE COMPONENT "SplineMesh" goes on an entity that has a Spline. It builds ONE mesh from the
// curve, in the entity's own space, and gives the entity a Model that draws it (and, if asked,
// a Collider that uses it). The mesh is made again whenever the curve or the settings change,
// so moving a point in the editor, or from a script, moves the wall.
//
// KINDS
//   Ribbon  a flat strip 'width' wide: roads, paths, rivers, rails. With 'drape' it follows the
//           ground (the terrain's height), lifted by 'lift'.
//   Box     a bar 'width' wide and 'height' tall, standing on the curve: a plain wall, a curb.
//   Pipe    a round tube, 'width' across, with 'sides' sides: pipes, cables, rails.
//   Bend    your own model, repeated end to end and BENT to follow the curve: stone wall
//           pieces, fence panels, bridges. Each copy is stretched a little so the copies fit the
//           curve exactly. The model runs along its X axis (or Z: 'axis'), Y up. A copy only bends
//           where it has corners: a piece made of a few long polygons is cut into shorter ones as
//           it is built ('step' says how short), so it follows tight curves.
//   Repeat  your own model placed again and again at 'spacing' metres, turned to follow the
//           curve and not bent: fence posts, lamps, trees, pillars.
//
// POINT PIECE. Whatever the kind, 'point_piece' (a model) is also put at every point of the
// curve, turned to face along it: towers on a wall's corners, posts at a fence's turns.
//
// MATERIALS. Ribbon, Box and Pipe have one material slot: give the entity's Model a material
// (a .mat) in the usual way. Their texture coordinates: u across and v along the curve; 'uv_length'
// metres of curve per repeat of the texture (a Ribbon's u runs 0 to 1 across its width; a Box's and
// a Pipe's u is in metres too, or round the tube once). Bend and Repeat keep the model's own
// materials and texture coordinates.
//
// The mesh is a generated model (scene_render.h: paths starting "gen:"): the Model's path is
// worked out from the entity's scene id and is not meant to be edited. Splines and their
// meshes are made by SplineMeshes_Update, which the editor and games run every frame.
#define SPLINE_PIECE_PATH 128

typedef enum {
    SPLINE_MESH_RIBBON, SPLINE_MESH_BOX, SPLINE_MESH_PIPE, SPLINE_MESH_BEND, SPLINE_MESH_REPEAT, SPLINE_MESH_KIND_COUNT
} SplineMeshKind;
typedef enum { SPLINE_AXIS_X, SPLINE_AXIS_Z } SplineAxis;
typedef enum { SPLINE_COLLIDER_NONE, SPLINE_COLLIDER_MESH } SplineCollider;

// "SplineMesh" in files and in the editor
typedef struct {
    int32_t kind;                       // SplineMeshKind
    // Ribbon, Box, Pipe
    float   width;                      // metres across (a Pipe's diameter)
    float   height;                     // a Box's height
    int32_t sides;                      // a Pipe's sides
    float   offset;                     // lifts the whole shape (metres)
    float   uv_length;                  // metres of curve per texture repeat
    bool    caps;                       // close the ends of a Box or Pipe
    bool    drape;                      // follow the terrain's height
    float   lift;                       // metres above the ground when draped
    // Bend, Repeat
    char    piece[SPLINE_PIECE_PATH];   // the model
    int32_t axis;                       // SplineAxis: the model's length
    float   piece_scale;                // the model's size (its length too, for Repeat)
    float   spacing;                    // Repeat: metres between copies (0: the model's length)
    float   step;                       // metres between cross-sections; in a Bend, the longest polygon left along the curve
    // All
    char    point_piece[SPLINE_PIECE_PATH];   // a model at every point
    float   point_scale;
    bool    upright;                    // stays standing straight up on slopes (else it tilts with the curve)
    int32_t collider;                   // SplineCollider
    uint32_t built;                     // worked out: what the current mesh was made from
} CSplineMesh;

extern EB_DATA const TypeInfo CSplineMeshType;

// ---------- Building (no window needed) ----------

// A model's triangles, to build from. Triangles are 3 vertices each (indices, when given, are
// 3 a triangle). normals and uvs may be NULL.
typedef struct {
    int material;
    int vertex_count;
    const float *positions, *normals, *uvs;
    const unsigned short *indices;
    int triangle_count;
} SplinePiecePart;
typedef struct { const SplinePiecePart *parts; int part_count; } SplinePiece;

// What came out: one triangle list (3 vertices a triangle, not indexed) a material slot
typedef struct { int material; int vertex_count; float *positions, *normals, *uvs; } SplineGeoPart;
typedef struct { SplineGeoPart *parts; int part_count; int triangle_count; BoundingBox bounds; } SplineGeo;

typedef struct {
    const SplinePiece *piece, *point_piece;                  // may be NULL
    Matrix to_world;                                         // the entity's world matrix (for 'drape')
    float (*height)(float x, float z, void *user);           // the ground, for 'drape' (NULL: flat at 0)
    void  *user;
} SplineBuildContext;

// Builds the mesh for a curve (both in the entity's space). False if out of memory; a curve too
// short to build anything gives an empty result (part_count 0).
bool SplineGeo_Build(const CSpline *spline, const CSplineMesh *mesh, const SplineBuildContext *ctx, SplineGeo *out);
void SplineGeo_Free(SplineGeo *geo);
uint32_t SplineMesh_Hash(const CSplineMesh *mesh);           // of the settings (not 'built')

// ---------- The system ----------

struct ModelCache;
struct Terrain;
// Each entity with a Spline and a SplineMesh whose mesh is out of date (the curve or the settings
// changed, a model it uses was reloaded, the ground under a draped one changed) gets it built and
// given to the model cache; it also gets a Model naming it and, if asked, a Collider. Returns how
// many meshes it built. terrain may be NULL. Does nothing on a cache with no GPU.
int SplineMeshes_Update(World *world, struct ModelCache *models, const struct Terrain *terrain);
// The model path an entity's mesh is drawn from ("gen:spline/<scene id>")
void SplineMesh_PathOf(const World *world, Entity entity, char *out, size_t size);

#endif
