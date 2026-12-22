#ifndef ENGINE_EDITMESH_H
#define ENGINE_EDITMESH_H
#include <stdbool.h>
#include <stddef.h>
#include <raylib.h>
#include "engine/ecs.h"
#include "engine/reflect.h"

// Editable meshes: polygon meshes made and changed in the editor (the mesh tool), kept in
// .emesh files and drawn like any model.
//
// AN EDITMESH is plain data: vertex positions, and faces that are polygons of 3 or more
// corners. A corner names a vertex (and carries a UV for faces with their own UVs). Vertices
// may carry a colour (vertex painting), multiplied with their faces' colours when baked. Each face
// has a material slot, a smoothing group (0: flat; faces of the same group share normals
// where they meet) and UV settings. Faces wind counter-clockwise seen from the front.
// Vertices shared by faces are what keeps the mesh joined: two faces that name the same
// vertex move together.
//
// BAKING turns it into triangles to draw (EditMesh_Bake): each polygon is triangulated in
// its own plane (ear clipping, so concave outlines work), with flat or smoothed normals and
// UVs (projected along the face's main axis, 1 UV unit a metre, then its UV settings; or its
// corners' own UVs). One triangle list per material slot.
//
// THE FILE (.emesh) is JSON:
//     { "format": 1, "vertices": [x, y, z, ...],
//       "faces": [ { "v": [0, 1, 2, 3], "mat": 0, "smooth": 0,
//                    "uv": [scale_u, scale_v, offset_u, offset_v, rotation_degrees],
//                    "uvs": [u, v, ...] (only with own UVs),
//                    "color": [r, g, b, a] (only if not white) }, ... ],
//       "colors": [r, g, b, a, ...] (one per vertex; only once a vertex is painted) }
//
// AS A MODEL: a .emesh path works anywhere a model file does (CModel.path, ModelCache,
// mesh colliders, thumbnails): ModelCache bakes it when it loads it. An editor can hand the
// cache a mesh that is being edited (EditMesh_SetLive), so the view follows each change
// before the file is written.
//
// THE COMPONENT EditMeshRef marks an entity whose model is an editable mesh; the
// EditMesh_Sync system keeps its Model (and, if asked, its Collider) following it.

#define EDITMESH_FORMAT 1
#define EDITMESH_EXT    ".emesh"

typedef struct {
    int   start, count;       // its corners: corners[start .. start + count - 1]
    int   material;           // material slot, 0 ..
    int   smooth;             // smoothing group; 0 = flat
    float uv[5];              // scale u, scale v, offset u, offset v, rotation (degrees)
    bool  own_uvs;            // the corners' uv, instead of a projection
    Color color;              // baked into the vertex colours (white: none)
} EMFace;

typedef struct { int vertex; Vector2 uv; } EMCorner;

typedef struct EditMesh {
    Vector3  *verts;   int vert_count,   vert_cap;
    Color    *colors;  int color_cap;    // per vertex, or NULL (all white): see EditMesh_SetVertexColor
    EMFace   *faces;   int face_count,   face_cap;
    EMCorner *corners; int corner_count, corner_cap;
    unsigned  version;        // goes up on every change made through these functions
} EditMesh;

// An edge as its two vertices (a < b once normalised by EMEdge_Make)
typedef struct { int a, b; } EMEdge;
static inline EMEdge EMEdge_Make(int a, int b) { return a < b ? (EMEdge){ a, b } : (EMEdge){ b, a }; }

// ---------- Data ----------

EditMesh *EditMesh_New(void);
void      EditMesh_Free(EditMesh *mesh);
EditMesh *EditMesh_Copy(const EditMesh *mesh);
void      EditMesh_Clear(EditMesh *mesh);
void      EditMesh_Assign(EditMesh *dst, const EditMesh *src);    // dst becomes a copy of src
bool      EditMesh_Equal(const EditMesh *a, const EditMesh *b);   // same vertices, faces, settings
size_t    EditMesh_Bytes(const EditMesh *mesh);                      // memory it holds (roughly)
int       EditMesh_AddVertex(EditMesh *mesh, Vector3 p);             // its index, -1 if out of memory
// A face over n vertex indices (n >= 3); its index, -1 if refused. Settings: material 0, flat,
// default UVs.
int       EditMesh_AddFace(EditMesh *mesh, const int *verts, int n);
// Vertex colours (painting): white until set. The first colour set gives the mesh a colour
// for every vertex; vertices added later start white (or take the colour of the vertex they
// come from, in the operations below).
Color     EditMesh_VertexColor(const EditMesh *mesh, int v);
bool      EditMesh_HasVertexColors(const EditMesh *mesh);            // any vertex not white
bool      EditMesh_SetVertexColor(EditMesh *mesh, int v, Color c);   // false if unchanged
bool      EditMesh_SetVertexColors(EditMesh *mesh, const int *verts, int n, Color c);
void      EditMesh_ClearVertexColors(EditMesh *mesh);                // all white again
// The face's corner i (wraps: i may be negative or >= count)
static inline int EditMesh_FaceVertex(const EditMesh *mesh, int f, int i) {
    const EMFace *fc = &mesh->faces[f];
    i %= fc->count; if (i < 0) i += fc->count;
    return mesh->corners[fc->start + i].vertex;
}
Vector3   EditMesh_FaceNormal(const EditMesh *mesh, int f);          // unit (Newell's method); 0 if degenerate
Vector3   EditMesh_FaceCenter(const EditMesh *mesh, int f);
BoundingBox EditMesh_Bounds(const EditMesh *mesh);
// Packs the corners and drops vertices no face uses (indices change: returns false if out of memory)
bool      EditMesh_Compact(EditMesh *mesh);
// Checks indices and counts; false (and a reason) if the data is broken
bool      EditMesh_Validate(const EditMesh *mesh, char *why, size_t size);
// Every edge once (a < b), sorted; returns the count, *out malloc'd (free it)
int       EditMesh_Edges(const EditMesh *mesh, EMEdge **out);
// The faces using an edge (in either direction): up to max of them into out; returns how many there are
int       EditMesh_EdgeFaces(const EditMesh *mesh, EMEdge e, int *out, int max);

// ---------- Files ----------

struct cJSON;
struct cJSON *EditMesh_ToJSON(const EditMesh *mesh);
EditMesh *EditMesh_FromJSON(const struct cJSON *j, char *why, size_t size);   // NULL if not a mesh
bool      EditMesh_Save(const EditMesh *mesh, const char *path);
EditMesh *EditMesh_Load(const char *path);            // through the VFS (packs too); NULL (logged) if unreadable
// OBJ: positions, faces (UVs and normals in the file are not kept: faces get projected UVs);
// usemtl names become material slots in order of appearance.
bool      EditMesh_ExportOBJ(const EditMesh *mesh, const char *path);   // baked triangles' normals and UVs, polygons kept
EditMesh *EditMesh_ImportOBJ(const char *path);
EditMesh *EditMesh_FromOBJText(const char *text);

// ---------- Baking ----------

typedef struct {
    int      material;        // slot
    int      vertex_count;    // 3 a triangle, not indexed
    float   *positions;       // xyz each
    float   *normals;         // xyz each
    float   *uvs;             // uv each
    unsigned char *colors;    // rgba each (the faces' colours times the vertices')
} EMBakedPart;

typedef struct { EMBakedPart *parts; int part_count; int triangles; } EMBaked;

bool      EditMesh_Bake(const EditMesh *mesh, EMBaked *out);       // false if out of memory (out empty)
void      EditMesh_FreeBaked(EMBaked *b);
// Triangulates face f: writes up to max triangles (3 corner positions in 0..count-1 each) to
// tris and returns how many (count - 2 for a simple polygon)
int       EditMesh_TriangulateFace(const EditMesh *mesh, int f, int *tris, int max);
int       EditMesh_MaterialCount(const EditMesh *mesh);            // highest slot + 1 (at least 1)
// A model of the baked mesh (one raylib mesh and material per slot), uploaded to the GPU
Model     EditMesh_ToModel(const EditMesh *mesh);

// The ray's first hit on a face: its index (-1: none), the distance and point
int       EditMesh_RayFace(const EditMesh *mesh, Ray local_ray, float *dist);

// Meshes being edited, by the full path the cache would read (see above): the cache bakes
// this copy instead of the file. NULL clears it. The mesh is copied.
void      EditMesh_SetLive(const char *full_path, const EditMesh *mesh);
void      EditMesh_ClearAllLive(void);
const EditMesh *EditMesh_Live(const char *full_path);       // NULL if none
// The model loader ModelCache uses for .emesh files (live copy first, else the file)
bool      EditMesh_LoadModel(const char *full_path, Model *out);
bool      EditMesh_FileBounds(const char *full_path, BoundingBox *out);   // no GPU needed

// ---------- Shapes ----------
// A shape is a function that fills a mesh from up to EDITMESH_SHAPE_PARAMS numbers. Built in:
// Cube, Plane, Cylinder, Cone, Sphere, Torus, Stairs, Arch, Prism. More can be registered
// (an editor add-on, say); the strings and the function must stay valid.

#define EDITMESH_SHAPE_PARAMS 6
typedef struct {
    const char *name;
    const char *param_names[EDITMESH_SHAPE_PARAMS];          // NULL ends the list
    float       defaults[EDITMESH_SHAPE_PARAMS], min[EDITMESH_SHAPE_PARAMS], max[EDITMESH_SHAPE_PARAMS];
    bool        whole[EDITMESH_SHAPE_PARAMS];                // a count: rounded
    void      (*build)(EditMesh *m, const float *params);    // m starts empty
} EditMeshShape;

int  EditMesh_ShapeCount(void);
const EditMeshShape *EditMesh_ShapeAt(int i);
const EditMeshShape *EditMesh_FindShape(const char *name);    // case ignored
bool EditMesh_RegisterShape(const EditMeshShape *s);          // false if the name is taken or the table is full
// A new mesh of that shape, or NULL. params: one number for each of its named parameters (NULL: its defaults)
EditMesh *EditMesh_MakeShape(const char *name, const float *params);
// A solid from an outline drawn on the ground: pts are (x, z), in either winding order, raised
// from y = 0 to height (height 0: one face, facing up). NULL if fewer than 3 points.
EditMesh *EditMesh_FromOutline(const Vector2 *pts, int n, float height);

// ---------- Operations ----------
// Each changes m in place and returns false if it changed nothing. Lists are indices; out
// arrays (may be NULL) receive what the operation made, up to their max, with the count
// returned through *out_n.

void EditMesh_MoveVertices(EditMesh *mesh, const int *verts, int n, Vector3 delta);
// p -> pivot + M * (p - pivot), with M the 3x3 part of the matrix
void EditMesh_TransformVertices(EditMesh *mesh, const int *verts, int n, Vector3 pivot, Matrix mat);
bool EditMesh_DeleteFaces(EditMesh *mesh, const int *faces, int n);            // and vertices left unused
bool EditMesh_DeleteVertices(EditMesh *mesh, const int *verts, int n);         // and the faces using them
bool EditMesh_FlipFaces(EditMesh *mesh, const int *faces, int n);
// Region extrude: the faces move out by distance along their vertices' averaged normals and
// new side faces join them to where they were. Faces keep their indices.
bool EditMesh_ExtrudeFaces(EditMesh *mesh, const int *faces, int n, float distance);
// Each face shrinks inside itself by amount (metres) and a ring of faces fills the gap
bool EditMesh_InsetFaces(EditMesh *mesh, const int *faces, int n, float amount);
// Chamfers edges shared by two faces: each becomes a face amount wide (corners filled)
bool EditMesh_BevelEdges(EditMesh *mesh, const EMEdge *edges, int n, float amount);
// Extrudes open edges (edges with one face) by an offset: a new strip of faces
bool EditMesh_ExtrudeEdges(EditMesh *mesh, const EMEdge *edges, int n, Vector3 offset);
// Each face becomes quads round its centre (edge midpoints shared with its neighbours)
bool EditMesh_SubdivideFaces(EditMesh *mesh, const int *faces, int n);
// Vertices closer than distance become one (verts NULL: all of them)
int  EditMesh_Weld(EditMesh *mesh, const int *verts, int n, float distance);   // vertices removed
// A face between two edges (open edges, as when two holes face each other)
bool EditMesh_Bridge(EditMesh *mesh, EMEdge a, EMEdge b);
// Splits faces with a new edge between two of their vertices (pairs: verts[0..1], or each
// face holding two of the vertices)
bool EditMesh_ConnectVertices(EditMesh *mesh, const int *verts, int n);
// Splits edges at their midpoints, and faces holding two or more of those midpoints between them
bool EditMesh_ConnectEdges(EditMesh *mesh, const EMEdge *edges, int n);
// A mesh from a triangle soup (count triangles, 3 points each), as a model gives it: points
// closer than weld (on a grid of that size) become one vertex, and pairs of triangles that are
// flat together and make a convex quad become one face. NULL if no triangle is left.
EditMesh *EditMesh_FromTriangles(const Vector3 *tris, int count, float weld);
// A new vertex on edge e, at t (0 = e.a, 1 = e.b), put into every face with that edge. Returns it,
// or -1 if no face has the edge. Vertex numbers stay as they were.
int  EditMesh_SplitEdge(EditMesh *mesh, EMEdge e, float t);
// The faces get vertices of their own (no longer joined to the rest)
bool EditMesh_DetachFaces(EditMesh *mesh, const int *faces, int n);
bool EditMesh_SetFaceMaterial(EditMesh *mesh, const int *faces, int n, int material);
bool EditMesh_SetFaceSmooth(EditMesh *mesh, const int *faces, int n, int group);
// The faces' UV settings (scale u, scale v, offset u, offset v, rotation in degrees; NULL: the
// default 1 1 0 0 0). Faces with their own corner UVs go back to the projection.
bool EditMesh_SetFaceUV(EditMesh *mesh, const int *faces, int n, const float *uv);
bool EditMesh_SetFaceColor(EditMesh *mesh, const int *faces, int n, Color color);
// ---------- Sculpting and painting ----------
// A round brush in the mesh's own space, applied once (an editor applies it each frame of a
// stroke, with strength scaled by the frame time). Each vertex within radius of the centre
// changes by the strength times the falloff (1 inside hardness * radius, easing to 0 at the
// radius).
//   Raise, Lower   along the vertex's normal, by strength metres
//   Smooth         toward the middle of its neighbours, strength 0..1 of the way
//   Flatten        toward the plane through the centre with the brush's normal, 0..1
//   Pinch          toward the centre along that plane, 0..1
//   Paint          its vertex colour toward the brush's colour, 0..1
// The mesh keeps its faces: subdivide first for finer detail. Returns the vertices changed.
typedef enum {
    EDITMESH_BRUSH_RAISE, EDITMESH_BRUSH_LOWER, EDITMESH_BRUSH_SMOOTH, EDITMESH_BRUSH_FLATTEN,
    EDITMESH_BRUSH_PINCH, EDITMESH_BRUSH_PAINT, EDITMESH_BRUSH_COUNT
} EditMeshBrushMode;
typedef struct {
    int     mode;             // EditMeshBrushMode
    Vector3 center, normal;   // where it touches and the surface's normal there
    float   radius, strength, hardness;
    Color   color;            // Paint
} EditMeshBrush;
int     EditMesh_Brush(EditMesh *mesh, const EditMeshBrush *b);
float   EditMesh_BrushFalloff(float dist, float radius, float hardness);   // 0..1
Vector3 *EditMesh_VertexNormals(const EditMesh *mesh);       // unit, one per vertex; malloc'd

// ---------- UVs ----------
// A face either projects its UVs (its UV settings, above) or has its own UV at each corner.
// These give faces their own UVs (from what they show now) and change them; SetFaceUV goes
// back to the projection.
typedef enum { EDITMESH_UNWRAP_PLANAR, EDITMESH_UNWRAP_BOX } EditMeshUnwrap;
bool    EditMesh_MakeOwnUVs(EditMesh *mesh, const int *faces, int n);        // false if all had them
// Planar: all the faces along their average normal; Box: each along its main axis. Then fitted
// into 0..1 (as FitUVs).
bool    EditMesh_UnwrapFaces(EditMesh *mesh, const int *faces, int n, EditMeshUnwrap mode);
// Moves and scales the faces' UVs together into 0..1, keeping their shape
bool    EditMesh_FitUVs(EditMesh *mesh, const int *faces, int n);
// uv -> pivot + rotate(degrees) * (scale * (uv - pivot)) + offset, for each corner of the faces
bool    EditMesh_TransformUVs(EditMesh *mesh, const int *faces, int n, Vector2 pivot, float degrees, Vector2 scale, Vector2 offset);
bool    EditMesh_SetCornerUV(EditMesh *mesh, int f, int corner, Vector2 uv);
Vector2 EditMesh_CornerUV(const EditMesh *mesh, int f, int corner);          // what it shows, either way

// ---------- Booleans ----------
// A new mesh: the solid a, combined with the solid b (its vertices put through b_to_a, which
// takes b into a's space). Both should be closed and face out. Faces keep their material,
// smoothing, UVs and colour; vertex colours are mixed where faces are cut. NULL if out of
// memory. Faces that meet share their vertices (the result is joined up, as a modelled mesh is).
typedef enum { EDITMESH_UNION, EDITMESH_SUBTRACT, EDITMESH_INTERSECT } EditMeshBoolean;
EditMesh *EditMesh_Boolean(const EditMesh *a, const EditMesh *b, Matrix b_to_a, EditMeshBoolean op);

// Appends src (its vertices and faces) to m, its vertices put through mat
void EditMesh_Append(EditMesh *mesh, const EditMesh *src, Matrix mat);
// Vertices of the faces, each once (sorted); returns how many, *out malloc'd
int  EditMesh_FacesVertices(const EditMesh *mesh, const int *faces, int n, int **out);

// ---------- The component ----------

typedef enum { EDITMESH_COLLIDER_NONE, EDITMESH_COLLIDER_BOX, EDITMESH_COLLIDER_MESH } EditMeshCollider;
// mesh: the .emesh (path or "guid:..."). collider: EditMesh_Sync gives the entity a Collider of
// that shape (Box fits the mesh's bounds) when it has none; None leaves colliders alone.
typedef struct { char mesh[128]; int32_t collider; } CEditMeshRef;
extern EB_DATA const TypeInfo CEditMeshRefType;

// The system: each entity with an EditMeshRef gets a Model naming its mesh (added when
// missing, its path updated when it differs) and the Collider asked for. A box collider fits
// the mesh's bounds from models (NULL: a 1 m box). Returns how many entities it changed.
// The editor runs it each frame, and so does a game (GameRuntime_PreUpdate).
struct ModelCache;
int  EditMesh_Sync(World *world, struct ModelCache *models);

#endif
