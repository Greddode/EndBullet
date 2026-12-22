#ifndef MESH_TOOL_H
#define MESH_TOOL_H
// The mesh tool add-on's shared state (mesh_tool.c)
#include "addons/addon_api.h"
#include "engine/editmesh.h"

#define MT_TOOL_ID    "mesh_tool.edit"
#define MT_PANEL_ID   "mesh_tool"
#define MT_POLY_ID    "mesh_tool.poly"
#define MT_UV_PANEL_ID "mesh_tool.uv"
#define MT_MAX_OPEN   64
#define MT_MAX_SEL    4096
#define MT_MAX_SHAPES 32

enum { MT_OBJECT, MT_VERTEX, MT_EDGE, MT_FACE, MT_SCULPT };
typedef enum {
    MT_OP_DELETE, MT_OP_EXTRUDE, MT_OP_INSET, MT_OP_BEVEL, MT_OP_SUBDIVIDE, MT_OP_FLIP, MT_OP_DETACH,
    MT_OP_WELD, MT_OP_CONNECT, MT_OP_BRIDGE, MT_OP_MATERIAL, MT_OP_SMOOTH, MT_OP_FLAT, MT_OP_UV, MT_OP_UV_RESET, MT_OP_COLOR, MT_OP_COLOR_RESET,
    MT_OP_VCOLOR, MT_OP_VCOLOR_CLEAR,
} MeshOp;

typedef struct {
    char      ref[128];         // as the EditMeshRef names it (a path or "guid:...")
    char      full[1024];       // the file
    EditMesh *mesh;
    bool      dirty;            // changed since saved
    unsigned  saved;
} OpenMesh;

typedef struct {
    int    mode;                // MT_OBJECT .. MT_FACE
    Entity target;              // the selected entity, if it has an EditMeshRef
    int    verts[MT_MAX_SEL], nv;
    EMEdge edges[MT_MAX_SEL];  int ne;
    int    faces[MT_MAX_SEL], nf;
    OpenMesh open[MT_MAX_OPEN];
    int    open_count;
    // settings (the panel)
    int    shape;
    float  params[MT_MAX_SHAPES][EDITMESH_SHAPE_PARAMS];
    int    collider;            // EditMeshCollider for new meshes
    float  extrude, inset, bevel, weld, snap, edge_offset;
    int    material, smooth;
    Color  color;               // for faces (baked into vertex colours)
    float  uv[5];               // UV settings for faces: scale u v, offset u v, rotation
    char   import_path[256];
    bool   cutting;             // the cut tool is on (in vertex, edge or face mode)
    int    cut_last;            // the cut's last vertex, -1 at the start
    float  poly_height;         // shapes drawn from points (0: flat)
    // sculpt mode: the brush
    int    brush;               // EditMeshBrushMode
    float  brush_radius;        // metres (in the world)
    float  brush_strength;      // 0..1
    float  brush_hardness;      // 0..1
    Color  brush_color;         // Paint
    // booleans
    bool   bool_keep_other;     // leave the other mesh drawn (else its model is taken off)
} MeshTool;

extern MeshTool mt;
extern const EditorAPI *mt_api;

void MeshTool_Log(int level, const char *fmt, ...);
OpenMesh *MeshTool_Open(const char *ref);       // loads it the first time
OpenMesh *MeshTool_Target(void);                // the selected entity's mesh, or NULL
const CEditMeshRef *MeshTool_RefOf(Entity entity);
ComponentId MeshTool_RefId(void);
Matrix MeshTool_TargetMatrix(void);
void MeshTool_Changed(OpenMesh *o);             // the view follows; unsaved
void MeshTool_Record(OpenMesh *o, EditMesh *before, const char *label);   // one undo step (before: owned)
void MeshTool_ClearSelection(void);
int  MeshTool_SelectedVerts(int **out);         // malloc'd
void MeshTool_SelectAll(void);
void MeshTool_SetMode(int mode);
bool MeshTool_Op(MeshOp op);                    // on the selection; one undo step
void MeshTool_CreateShape(int shape);
Entity MeshTool_CreateEntity(EditMesh *mesh, const char *name, Vector3 at);   // m: owned
bool MeshTool_ExportOBJ(void);
bool MeshTool_ImportOBJ(const char *rel);
bool MeshTool_MakeEditable(Entity entity);           // a Model's .obj becomes an editable mesh

// mesh_tool_view.c
void MeshTool_ViewFrame(const AddonView *v);
void MeshTool_ViewDraw(const AddonView *v);
void MeshTool_ViewReset(void);
void MeshTool_SetCutting(bool on);
// mesh_tool_sculpt.c: sculpt mode in the view
void MeshTool_SculptFrame(const AddonView *v, OpenMesh *o, Matrix M);
void MeshTool_SculptDraw(const AddonView *v, OpenMesh *o, Matrix M);
void MeshTool_SculptReset(void);           // ends a stroke (recorded)
bool MeshTool_SculptStroking(void);
void MeshTool_BrushResize(float factor);
const char *MeshTool_BrushName(int mode);
// mesh_tool_ops.c: booleans with the other selected mesh entity
Entity MeshTool_BooleanOther(void);        // ENTITY_NULL if there is none
bool   MeshTool_Boolean(EditMeshBoolean op);
// mesh_tool_uv.c: the UV Editor panel (the selected faces' UVs)
void MeshTool_UVPanel(struct nk_context *ctx, void *user);
void MeshTool_UVReset(void);
// mesh_tool_poly.c: drawing a shape from points on the ground
extern const AddonTool MeshTool_PolyTool;
bool MeshTool_PolyFinish(void);                 // makes the shape (3 points or more)
void MeshTool_PolyCancel(void);
int  MeshTool_PolyCount(void);
// mesh_tool_panel.c
void MeshTool_Panel(struct nk_context *ctx, void *user);
bool MeshTool_RefDrawer(struct nk_context *ctx, Entity entity, void *data);
#endif
