// The mesh tool: the editor's built-in add-on for making and editing meshes in the scene
// (editable meshes, engine/editmesh.h). It reaches the editor only through the add-on API
// (addons/addon_api.h), as any add-on would.
//
// Create a shape (Cube, Stairs, Arch ...) from the Mesh Tool panel or the view's right-click
// menu: a new .emesh file in assets/meshes and an entity with an EditMeshRef that draws it.
// With that entity selected, Vertex, Edge or Face mode (1, 2, 3 over the view) selects parts
// of it: click, Shift+click to add or remove, drag a box. The handles (W move, E rotate,
// R scale; hold Ctrl to snap) change the selection; the panel's buttons extrude, inset,
// bevel, subdivide, weld, bridge, connect, detach, flip and delete. Escape goes back to
// selecting entities. Every change is one undo step; the meshes are written when the
// project is saved.
//
//   mesh_tool.c       the add-on, its data, commands and actions
//   mesh_tool_view.c  selecting and the handles in the 3D view
//   mesh_tool_panel.c the Mesh Tool panel and the inspector's EditMeshRef drawer
#include "addons/mesh_tool/mesh_tool.h"
#include "ui/nk_palette.h"
#include "engine/assets.h"
#include "engine/log.h"
#include "engine/savefile.h"
#include <stdarg.h>
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

MeshTool mt;
const EditorAPI *mt_api;

// ---------- Open meshes ----------

void MeshTool_Log(int level, const char *fmt, ...) {
    char text[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    mt_api->log(level, text);
}

static const char *resolved(const char *ref) {
    const char *r = Asset_IsRef(ref) ? Assets_Resolve(mt_api->project_root(), ref) : ref;
    return r ? r : ref;
}

OpenMesh *MeshTool_Open(const char *ref) {
    if (!ref || !ref[0] || !mt_api->has_project()) return NULL;
    for (int i = 0; i < mt.open_count; i++) if (strcmp(mt.open[i].ref, ref) == 0) return &mt.open[i];
    if (mt.open_count >= MT_MAX_OPEN) { MeshTool_Log(1, "Mesh tool: too many meshes open; save the project"); return NULL; }
    char full[1024];
    snprintf(full, sizeof full, "%s", mt_api->project_path(resolved(ref)));
    EditMesh *mesh = EditMesh_Load(full);
    if (!mesh) return NULL;
    OpenMesh *o = &mt.open[mt.open_count++];
    memset(o, 0, sizeof *o);
    snprintf(o->ref, sizeof o->ref, "%s", ref);
    snprintf(o->full, sizeof o->full, "%s", full);
    o->mesh = mesh;
    o->saved = mesh->version;
    return o;
}

// The model drawn from it follows: the cache bakes the live copy
void MeshTool_Changed(OpenMesh *o) {
    if (!o) return;
    EditMesh_SetLive(o->full, o->mesh);
    if (mt_api->models()) ModelCache_Refresh(mt_api->models(), o->ref);
    o->dirty = true;
    mt_api->mark_dirty();
}

static void close_all(void) {
    MeshTool_SculptReset();
    MeshTool_UVReset();
    for (int i = 0; i < mt.open_count; i++) EditMesh_Free(mt.open[i].mesh);
    mt.open_count = 0;
    EditMesh_ClearAllLive();
    MeshTool_ClearSelection();
    mt.target = ENTITY_NULL;
}

// ---------- The edited entity ----------

ComponentId MeshTool_RefId(void) {
    World *world = mt_api->world();
    return world ? World_FindComponent(world, "EditMeshRef") : COMPONENT_NONE;
}

const CEditMeshRef *MeshTool_RefOf(Entity entity) {
    World *world = mt_api->world();
    ComponentId id = MeshTool_RefId();
    return world && entity && id != COMPONENT_NONE ? World_GetRaw(world, entity, id) : NULL;
}

OpenMesh *MeshTool_Target(void) {
    const CEditMeshRef *r = MeshTool_RefOf(mt.target);
    return r ? MeshTool_Open(r->mesh) : NULL;
}

Matrix MeshTool_TargetMatrix(void) {
    World *world = mt_api->world();
    return world && mt.target ? Scene_WorldMatrix(world, mt.target) : MatrixIdentity();
}

void MeshTool_ClearSelection(void) { mt.nv = mt.ne = mt.nf = 0; }

// The selection's vertices, each once (sorted): verts, edges' ends, faces' corners
int MeshTool_SelectedVerts(int **out) {
    OpenMesh *o = MeshTool_Target();
    *out = NULL;
    if (!o) return 0;
    const EditMesh *mesh = o->mesh;
    int cap = mt.nv + mt.ne * 2, n = 0;
    for (int i = 0; i < mt.nf; i++) if (mt.faces[i] < mesh->face_count) cap += mesh->faces[mt.faces[i]].count;
    int *v = malloc(((size_t)cap + 1) * sizeof *v);
    if (!v) return 0;
    for (int i = 0; i < mt.nv; i++) if (mt.verts[i] < mesh->vert_count) v[n++] = mt.verts[i];
    for (int i = 0; i < mt.ne; i++) { v[n++] = mt.edges[i].a; v[n++] = mt.edges[i].b; }
    for (int i = 0; i < mt.nf; i++) {
        if (mt.faces[i] >= mesh->face_count) continue;
        for (int c = 0; c < mesh->faces[mt.faces[i]].count; c++) v[n++] = EditMesh_FaceVertex(mesh, mt.faces[i], c);
    }
    // sort and drop repeats
    for (int i = 1; i < n; i++) { int x = v[i], j = i - 1; while (j >= 0 && v[j] > x) { v[j + 1] = v[j]; j--; } v[j + 1] = x; }
    int w = 0;
    for (int i = 0; i < n; i++) if (w == 0 || v[w - 1] != v[i]) v[w++] = v[i];
    *out = v;
    return w;
}

// ---------- Undo ----------

typedef struct { char ref[128]; EditMesh *before, *after; } MeshEdit;

static void put(const MeshEdit *e, const EditMesh *mesh) {
    OpenMesh *o = MeshTool_Open(e->ref);
    if (!o) return;
    EditMesh_Assign(o->mesh, mesh);
    MeshTool_ClearSelection();
    MeshTool_Changed(o);
}
static bool edit_redo(void *d) { MeshEdit *e = d; put(e, e->after); return true; }
static void edit_undo(void *d) { MeshEdit *e = d; put(e, e->before); }
static void edit_free(void *d) { MeshEdit *e = d; EditMesh_Free(e->before); EditMesh_Free(e->after); }
static long long edit_bytes(const void *d) { const MeshEdit *e = d; return (long long)(EditMesh_Bytes(e->before) + EditMesh_Bytes(e->after)); }
static const CommandType mesh_edit_cmd = { "Mesh edit", NULL, edit_redo, edit_undo, NULL, edit_free, edit_bytes };

// Records the change from before (a copy, now owned) to the mesh as it is
void MeshTool_Record(OpenMesh *o, EditMesh *before, const char *label) {
    if (!o || !before) { EditMesh_Free(before); return; }
    if (EditMesh_Equal(before, o->mesh)) { EditMesh_Free(before); return; }
    MeshEdit e = { "", before, EditMesh_Copy(o->mesh) };
    snprintf(e.ref, sizeof e.ref, "%s", o->ref);
    mt_api->begin(label);
    mt_api->command_record(&mesh_edit_cmd, &e, sizeof e, false);
    mt_api->end();
    MeshTool_Changed(o);
}

// ---------- Creating ----------

// assets/meshes/<Name><n>.emesh, the first that is free
static void new_mesh_path(const char *name, char *out, size_t size) {
    SaveFile_MakeFolder(mt_api->project_path("assets/meshes"));
    for (int n = 1; n < 100000; n++) {
        snprintf(out, size, "assets/meshes/%.48s%d" EDITMESH_EXT, name, n);
        struct stat st;
        if (stat(mt_api->project_path(out), &st) != 0) return;
    }
}

Entity MeshTool_CreateEntity(EditMesh *mesh, const char *name, Vector3 at) {
    World *world = mt_api->world();
    if (!world || !mesh || mt_api->playing()) { EditMesh_Free(mesh); return ENTITY_NULL; }
    char rel[128];
    new_mesh_path(name, rel, sizeof rel);
    if (!EditMesh_Save(mesh, mt_api->project_path(rel))) { EditMesh_Free(mesh); return ENTITY_NULL; }
    EditMesh_Free(mesh);
    char label[96];
    snprintf(label, sizeof label, "Create %s", name);
    mt_api->begin(label);
    Entity entity = mt_api->create_entity(name, ENTITY_NULL, at);
    if (entity) {
        ComponentId ref_id = MeshTool_RefId(), model_id = mt_api->scene_ids().model;
        mt_api->add_component(entity, ref_id);
        CEditMeshRef *r = World_GetRaw(world, entity, ref_id);
        if (r) {
            CEditMeshRef before = *r;
            snprintf(r->mesh, sizeof r->mesh, "%s", rel);
            r->collider = mt.collider;
            mt_api->record_values(entity, ref_id, &before, r, sizeof *r);
        }
        mt_api->add_component(entity, model_id);
        CModel *mc = World_GetRaw(world, entity, model_id);
        if (mc) {
            CModel before = *mc;
            snprintf(mc->path, sizeof mc->path, "%s", rel);
            mt_api->record_values(entity, model_id, &before, mc, sizeof *mc);
        }
        mt_api->select(entity);
    }
    mt_api->end();
    MeshTool_Log(0, "Mesh tool: made %s", rel);
    return entity;
}

void MeshTool_CreateShape(int shape) {
    const EditMeshShape *s = EditMesh_ShapeAt(shape);
    if (!s || !mt_api->has_project()) return;
    EditMesh *mesh = EditMesh_MakeShape(s->name, mt.params[shape]);
    MeshTool_CreateEntity(mesh, s->name, mt_api->place_point());
}

// ---------- Actions ----------

static bool editing(void) { return mt_api->has_project() && !mt_api->playing(); }
static bool have_target(void) { return editing() && MeshTool_RefOf(mt_api->selection_primary()) != NULL; }
static bool tool_on(void) { const char *t = mt_api->active_tool(); return editing() && t && strcmp(t, MT_TOOL_ID) == 0; }
static bool has_selection(void) { return tool_on() && (mt.nv || mt.ne || mt.nf); }
static bool poly_on(void) { const char *t = mt_api->active_tool(); return editing() && t && strcmp(t, MT_POLY_ID) == 0; }

void MeshTool_SetMode(int mode) {
    if (mode == MT_OBJECT) { mt_api->activate_tool(NULL); return; }
    if (mt.mode != mode) { MeshTool_ClearSelection(); MeshTool_SetCutting(false); MeshTool_SculptReset(); }
    mt.mode = mode;
    mt_api->activate_tool(MT_TOOL_ID);
    mt_api->show_panel(MT_PANEL_ID);
}

static void mode_object(void) { if (mt.cutting) MeshTool_SetCutting(false); else MeshTool_SetMode(MT_OBJECT); }
static void mode_vertex(void) { MeshTool_SetMode(MT_VERTEX); }
static void mode_edge(void) { MeshTool_SetMode(MT_EDGE); }
static void mode_face(void) { MeshTool_SetMode(MT_FACE); }
static void mode_sculpt(void) { MeshTool_SetMode(MT_SCULPT); }
static void brush_bigger(void) { MeshTool_BrushResize(1.25f); }
static void brush_smaller(void) { MeshTool_BrushResize(0.8f); }
static void open_uv(void) { mt_api->show_panel(MT_UV_PANEL_ID); }
static bool sculpting(void) { return tool_on() && mt.mode == MT_SCULPT; }
static void open_tool(void) { MeshTool_SetMode(mt.mode == MT_OBJECT ? MT_FACE : mt.mode); }
static void do_delete(void) { MeshTool_Op(MT_OP_DELETE); }
static void do_extrude(void) { MeshTool_Op(MT_OP_EXTRUDE); }
static void do_inset(void) { MeshTool_Op(MT_OP_INSET); }
static void do_bevel(void) { MeshTool_Op(MT_OP_BEVEL); }
static void do_all(void) { MeshTool_SelectAll(); }
static void do_cut(void) { MeshTool_SetCutting(!mt.cutting); }
static void poly_start(void) { mt_api->activate_tool(MT_POLY_ID); }
static void poly_finish(void) { MeshTool_PolyFinish(); }
static void poly_cancel(void) { mt_api->activate_tool(NULL); }

#define SHAPE_ACTION(n) static void create_##n(void) { MeshTool_CreateShape(n); }
SHAPE_ACTION(0) SHAPE_ACTION(1) SHAPE_ACTION(2) SHAPE_ACTION(3) SHAPE_ACTION(4) SHAPE_ACTION(5) SHAPE_ACTION(6) SHAPE_ACTION(7) SHAPE_ACTION(8)
static void (*const create_fns[])(void) = { create_0, create_1, create_2, create_3, create_4, create_5, create_6, create_7, create_8 };

#define NOKEY { 0, 0 }
static const Action actions[] = {
    { "mesh.tool",        "Mesh tool",              open_tool,    have_target, { NOKEY, NOKEY }, NULL },
    { "mesh.mode_vertex", "Mesh: vertex mode",      mode_vertex,  have_target, { { KEY_ONE, 0 }, NOKEY }, "viewport" },
    { "mesh.mode_edge",   "Mesh: edge mode",        mode_edge,    have_target, { { KEY_TWO, 0 }, NOKEY }, "viewport" },
    { "mesh.mode_face",   "Mesh: face mode",        mode_face,    have_target, { { KEY_THREE, 0 }, NOKEY }, "viewport" },
    { "mesh.mode_sculpt", "Mesh: sculpt mode",      mode_sculpt,  have_target, { { KEY_FOUR, 0 }, NOKEY }, "viewport" },
    { "mesh.brush_bigger", "Mesh: bigger brush",    brush_bigger, sculpting,   { { KEY_RIGHT_BRACKET, 0 }, NOKEY }, "viewport" },
    { "mesh.brush_smaller", "Mesh: smaller brush",  brush_smaller, sculpting,  { { KEY_LEFT_BRACKET, 0 }, NOKEY }, "viewport" },
    { "mesh.uv_editor",   "UV editor",              open_uv,      editing,     { NOKEY, NOKEY }, NULL },
    { "mesh.mode_object", "Mesh: back to objects",  mode_object,  tool_on,     { { KEY_ESCAPE, 0 }, NOKEY }, "viewport" },
    { "mesh.delete",      "Mesh: delete selection", do_delete,    has_selection, { { KEY_DELETE, 0 }, NOKEY }, "viewport" },
    { "mesh.extrude",     "Mesh: extrude",          do_extrude,   has_selection, { { KEY_E, ACTION_CTRL }, NOKEY }, "viewport" },
    { "mesh.inset",       "Mesh: inset faces",      do_inset,     has_selection, { { KEY_I, ACTION_CTRL }, NOKEY }, "viewport" },
    { "mesh.bevel",       "Mesh: bevel edges",      do_bevel,     has_selection, { { KEY_B, ACTION_CTRL }, NOKEY }, "viewport" },
    { "mesh.select_all",  "Mesh: select all",       do_all,       tool_on,     { { KEY_A, ACTION_CTRL }, NOKEY }, "viewport" },
    { "mesh.cut",         "Mesh: cut tool",         do_cut,       tool_on,     { { KEY_K, 0 }, NOKEY }, "viewport" },
    { "mesh.draw_shape",  "Draw mesh shape",        poly_start,   editing,     { NOKEY, NOKEY }, NULL },
    { "mesh.draw_finish", "Mesh: finish the shape", poly_finish,  poly_on,     { { KEY_ENTER, 0 }, NOKEY }, "viewport" },
    { "mesh.draw_cancel", "Mesh: cancel the shape", poly_cancel,  poly_on,     { { KEY_ESCAPE, 0 }, NOKEY }, "viewport" },
};

// ---------- The add-on ----------

static void frame(float dt) {
    (void)dt;
    World *world = mt_api->world();
    if (!world) return;
    EditMesh_Sync(world, mt_api->models());              // EditMeshRef entities draw their mesh
    Entity sel = mt_api->selection_primary();
    if (sel != mt.target) { mt.target = sel; MeshTool_ClearSelection(); }
    if (tool_on() && !MeshTool_RefOf(sel)) mt_api->activate_tool(NULL);   // nothing to edit
}

static bool save(void) {
    for (int i = 0; i < mt.open_count; i++) {
        OpenMesh *o = &mt.open[i];
        if (!o->dirty) continue;
        if (!EditMesh_Save(o->mesh, o->full)) return false;
        o->dirty = false;
        o->saved = o->mesh->version;
    }
    return true;
}

static void activate(void) { if (mt.mode == MT_OBJECT) mt.mode = MT_FACE; }
static void deactivate(void) { MeshTool_SculptReset(); mt.mode = MT_OBJECT; MeshTool_ClearSelection(); MeshTool_SetCutting(false); MeshTool_ViewReset(); }

static const AddonTool tool = {
    MT_TOOL_ID, "Mesh tool",
    "Click: select   Shift: add   Drag: box   W E R: move turn scale (Ctrl: snap)   K: cut   4: sculpt   Esc: objects",
    activate, deactivate, MeshTool_ViewFrame, MeshTool_ViewDraw,
};

static bool init(const EditorAPI *api) {
    if (api->version != EB_ADDON_API_VERSION || api->size < sizeof(EditorAPI)) return false;
    mt_api = api;
    memset(&mt, 0, sizeof mt);
    mt.extrude = 0.5f; mt.inset = 0.1f; mt.bevel = 0.1f; mt.weld = 0.01f; mt.snap = 0.25f;
    mt.edge_offset = 1.0f; mt.poly_height = 2.0f; mt.cut_last = -1;
    mt.uv[0] = mt.uv[1] = 1;
    mt.color = Pal_Raylib(Pal()->orange);
    mt.brush = EDITMESH_BRUSH_RAISE; mt.brush_radius = 0.5f; mt.brush_strength = 0.5f; mt.brush_hardness = 0.3f;
    mt.brush_color = Pal_Raylib(Pal()->red);
    for (int s = 0; s < EditMesh_ShapeCount() && s < MT_MAX_SHAPES; s++)
        memcpy(mt.params[s], EditMesh_ShapeAt(s)->defaults, sizeof mt.params[s]);
    for (size_t i = 0; i < sizeof actions / sizeof actions[0]; i++) api->add_action(&actions[i]);
    static char ids[MT_MAX_SHAPES][32], labels[MT_MAX_SHAPES][48];
    for (int s = 0; s < EditMesh_ShapeCount() && s < (int)(sizeof create_fns / sizeof create_fns[0]); s++) {
        snprintf(ids[s], sizeof ids[s], "mesh.create_%d", s);
        snprintf(labels[s], sizeof labels[s], "Create %s mesh", EditMesh_ShapeAt(s)->name);
        Action a = { ids[s], labels[s], create_fns[s], editing, { NOKEY, NOKEY }, NULL };
        api->add_action(&a);
        api->add_menu_item("Create", labels[s], ids[s]);
        api->add_menu_item("Tools", labels[s], ids[s]);
    }
    api->add_menu_item("Create", "Draw mesh shape", "mesh.draw_shape");
    api->add_menu_item("Tools", "Draw mesh shape", "mesh.draw_shape");
    api->add_menu_item("Tools", "Mesh tool (edit the selected mesh)", "mesh.tool");
    api->add_menu_item("Tools", "UV editor", "mesh.uv_editor");
    api->add_tool(&tool);
    api->add_tool(&MeshTool_PolyTool);
    api->add_panel(MT_PANEL_ID, "Mesh Tool", MeshTool_Panel, NULL);
    api->add_panel(MT_UV_PANEL_ID, "UV Editor", MeshTool_UVPanel, NULL);
    api->add_component_drawer("EditMeshRef", MeshTool_RefDrawer);
    return true;
}

static void shutdown(void) { MeshTool_SculptReset(); MeshTool_UVReset(); close_all(); }
static void project_opened(void) { close_all(); }
static void project_closed(void) { close_all(); }

static const AddonInfo info = {
    .id = "mesh_tool", .name = "Mesh Tool", .version = "1.0",
    .description = "Make and edit meshes in the scene: shapes, extrude, inset, bevel, booleans, sculpt, UVs, OBJ",
    .api_version = EB_ADDON_API_VERSION,
    .init = init, .shutdown = shutdown, .project_opened = project_opened, .project_closed = project_closed,
    .save = save, .frame = frame,
};

const AddonInfo *MeshTool_Addon(void) { return &info; }
