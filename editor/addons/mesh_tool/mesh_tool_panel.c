// The Mesh Tool panel (shapes, modes, operations, OBJ) and the inspector's EditMeshRef
// drawer (mesh_tool.h)
#include "addons/mesh_tool/mesh_tool.h"
#include "ui/nk_config.h"
#include "ui/nk_panels.h"
#include <stdio.h>
#include <string.h>

#define ROW 24

static const struct nk_color GREY = { 150, 150, 150, 255 };

static bool button(struct nk_context *ctx, const char *label, bool enabled) {
    if (!enabled) nk_widget_disable_begin(ctx);
    bool hit = nk_button_label(ctx, label) && enabled;
    if (!enabled) nk_widget_disable_end(ctx);
    return hit;
}

static void heading(struct nk_context *ctx, const char *text) {
    nk_layout_row_dynamic(ctx, 6, 1);
    nk_spacing(ctx, 1);
    nk_layout_row_dynamic(ctx, 20, 1);
    nk_label(ctx, text, NK_TEXT_LEFT);
}

static void number(struct nk_context *ctx, const char *label, float *v, float lo, float hi, float step) {
    nk_layout_row_dynamic(ctx, ROW, 1);
    char name[48];
    snprintf(name, sizeof name, "#%s", label);
    nk_property_float(ctx, name, lo, v, hi, step, step * 0.2f);
}

static void create_section(struct nk_context *ctx) {
    heading(ctx, "New shape");
    int count = EditMesh_ShapeCount() < MT_MAX_SHAPES ? EditMesh_ShapeCount() : MT_MAX_SHAPES;
    const char *names[MT_MAX_SHAPES];
    for (int i = 0; i < count; i++) names[i] = EditMesh_ShapeAt(i)->name;
    nk_layout_row_dynamic(ctx, ROW, 2);
    mt.shape = nk_combo(ctx, names, count, mt.shape, ROW, nk_vec2(160, 260));
    bool can = mt_api->has_project() && !mt_api->playing();
    if (button(ctx, "Create", can)) MeshTool_CreateShape(mt.shape);
    const EditMeshShape *s = EditMesh_ShapeAt(mt.shape);
    for (int i = 0; s && i < EDITMESH_SHAPE_PARAMS && s->param_names[i]; i++) {
        float *p = &mt.params[mt.shape][i];
        if (s->whole[i]) {
            int v = (int)*p;
            char name[48];
            snprintf(name, sizeof name, "#%s", s->param_names[i]);
            nk_layout_row_dynamic(ctx, ROW, 1);
            nk_property_int(ctx, name, (int)s->min[i], &v, (int)s->max[i], 1, 0.2f);
            *p = (float)v;
        } else {
            number(ctx, s->param_names[i], p, s->min[i], s->max[i], 0.05f);
        }
    }
    static const char *colliders[] = { "No collider", "Box collider", "Mesh collider" };
    nk_layout_row_dynamic(ctx, ROW, 1);
    mt.collider = nk_combo(ctx, colliders, 3, mt.collider, ROW, nk_vec2(160, 100));

    heading(ctx, "Draw a shape");
    const char *t = mt_api->active_tool();
    bool drawing = t && strcmp(t, MT_POLY_ID) == 0;
    nk_layout_row_dynamic(ctx, 18, 1);
    if (drawing) {
        char text[96];
        snprintf(text, sizeof text, "%d points. Click the first point or press Enter to finish.", MeshTool_PolyCount());
        nk_label_colored(ctx, text, NK_TEXT_LEFT, GREY);
    } else {
        nk_label_colored(ctx, "Click points on the ground; it is raised to the height.", NK_TEXT_LEFT, GREY);
    }
    number(ctx, "Height (0: flat)", &mt.poly_height, 0, 1000, 0.1f);
    nk_layout_row_dynamic(ctx, ROW, 2);
    if (button(ctx, drawing ? "Finish" : "Draw shape", can && (!drawing || MeshTool_PolyCount() >= 3))) {
        if (drawing) MeshTool_PolyFinish(); else mt_api->activate_tool(MT_POLY_ID);
    }
    if (button(ctx, "Cancel", drawing)) mt_api->activate_tool(NULL);
}

static void modes(struct nk_context *ctx, bool target) {
    static const char *labels[5] = { "Object", "Vertex", "Edge", "Face", "Sculpt" };
    nk_layout_row_dynamic(ctx, ROW, 5);
    for (int i = 0; i < 5; i++) {
        bool on = mt.mode == i;
        if (!target && i) nk_widget_disable_begin(ctx);
        if (nk_select_label(ctx, labels[i], NK_TEXT_CENTERED, on) != on && (target || !i)) MeshTool_SetMode(i);
        if (!target && i) nk_widget_disable_end(ctx);
    }
}

static void op_row(struct nk_context *ctx, const char *label, MeshOp op, bool enabled) {
    if (button(ctx, label, enabled)) MeshTool_Op(op);
}

static bool color_combo(struct nk_context *ctx, Color *col) {
    struct nk_color c = { col->r, col->g, col->b, 255 };
    bool changed = false;
    if (nk_combo_begin_color(ctx, c, NkDropSize(ctx, 240, 280))) {
        nk_layout_row_dynamic(ctx, 200, 1);
        struct nk_colorf cf = nk_color_cf(c);
        if (nk_color_pick(ctx, &cf, NK_RGB)) { struct nk_color n = nk_rgb_cf(cf); *col = (Color){ n.r, n.g, n.b, 255 }; changed = true; }
        nk_combo_end(ctx);
    }
    return changed;
}

static void boolean_section(struct nk_context *ctx) {
    heading(ctx, "Booleans");
    World *world = mt_api->world();
    Entity other = MeshTool_BooleanOther();
    nk_layout_row_dynamic(ctx, 18, 1);
    char text[160];
    if (other) {
        snprintf(text, sizeof text, "With %s (the other selected mesh)", Scene_Name(world, other));
        nk_label_colored(ctx, text, NK_TEXT_LEFT, GREY);
    } else {
        nk_label_colored(ctx, "Ctrl+click a second mesh entity in Scene to combine them.", NK_TEXT_LEFT, GREY);
    }
    bool can = other != ENTITY_NULL && !mt_api->playing();
    nk_layout_row_dynamic(ctx, ROW, 3);
    if (button(ctx, "Union", can)) MeshTool_Boolean(EDITMESH_UNION);
    if (button(ctx, "Subtract", can)) MeshTool_Boolean(EDITMESH_SUBTRACT);
    if (button(ctx, "Intersect", can)) MeshTool_Boolean(EDITMESH_INTERSECT);
    nk_layout_row_dynamic(ctx, ROW, 1);
    NkCheckbox(ctx, "Keep drawing the other mesh", &mt.bool_keep_other);
}

static void sculpt_section(struct nk_context *ctx, const EditMesh *mesh) {
    heading(ctx, "Brush");
    nk_layout_row_dynamic(ctx, 18, 1);
    nk_label_colored(ctx, "Hold the left button on the mesh. Ctrl: the opposite, Shift: smooth, [ ]: size.", NK_TEXT_LEFT, GREY);
    const char *names[EDITMESH_BRUSH_COUNT];
    for (int i = 0; i < EDITMESH_BRUSH_COUNT; i++) names[i] = MeshTool_BrushName(i);
    nk_layout_row_dynamic(ctx, ROW, 3);
    for (int i = 0; i < EDITMESH_BRUSH_COUNT; i++) {
        bool on = mt.brush == i;
        if (nk_select_label(ctx, names[i], NK_TEXT_CENTERED, on) != on) mt.brush = i;
    }
    number(ctx, "Radius (m)", &mt.brush_radius, 0.01f, 1000, 0.05f);
    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_property_float(ctx, "#Strength", 0.01f, &mt.brush_strength, 1, 0.05f, 0.005f);
    nk_property_float(ctx, "#Hardness", 0, &mt.brush_hardness, 1, 0.05f, 0.005f);
    if (mt.brush == EDITMESH_BRUSH_PAINT) {
        nk_layout_row_dynamic(ctx, ROW, 2);
        nk_label(ctx, "Paint colour", NK_TEXT_LEFT);
        color_combo(ctx, &mt.brush_color);
    }
    nk_layout_row_dynamic(ctx, 18, 1);
    char text[96];
    snprintf(text, sizeof text, "Brushes move vertices: %d now. Subdivide faces for more detail.", mesh->vert_count);
    nk_label_colored(ctx, text, NK_TEXT_LEFT, GREY);
    nk_layout_row_dynamic(ctx, ROW, 2);
    if (button(ctx, "Subdivide all", true)) {
        int save = mt.mode;
        mt.mode = MT_FACE;
        MeshTool_SelectAll();
        MeshTool_Op(MT_OP_SUBDIVIDE);
        MeshTool_ClearSelection();
        mt.mode = save;
    }
    if (button(ctx, "Clear paint", EditMesh_HasVertexColors(mesh))) MeshTool_Op(MT_OP_VCOLOR_CLEAR);
}

static void edit_section(struct nk_context *ctx, OpenMesh *o) {
    const EditMesh *mesh = o->mesh;
    char text[160];
    nk_layout_row_dynamic(ctx, 18, 1);
    snprintf(text, sizeof text, "%s: %d vertices, %d faces%s", o->ref, mesh->vert_count, mesh->face_count, o->dirty ? " (unsaved)" : "");
    nk_label_colored(ctx, text, NK_TEXT_LEFT, GREY);
    if (mt.mode == MT_OBJECT) {
        nk_label_colored(ctx, "Pick Vertex, Edge or Face (1 2 3 over the view) to edit, or Sculpt (4).", NK_TEXT_LEFT, GREY);
        boolean_section(ctx);
        return;
    }
    if (mt.mode == MT_SCULPT) { sculpt_section(ctx, mesh); return; }
    int sel = mt.mode == MT_VERTEX ? mt.nv : mt.mode == MT_EDGE ? mt.ne : mt.nf;
    snprintf(text, sizeof text, "%d %s selected", sel, mt.mode == MT_VERTEX ? "vertices" : mt.mode == MT_EDGE ? "edges" : "faces");
    nk_label_colored(ctx, text, NK_TEXT_LEFT, GREY);
    nk_layout_row_dynamic(ctx, ROW, 3);
    if (nk_button_label(ctx, "Select all")) MeshTool_SelectAll();
    if (nk_button_label(ctx, "Clear")) MeshTool_ClearSelection();
    if (nk_select_label(ctx, "Cut (K)", NK_TEXT_CENTERED, mt.cutting) != mt.cutting) MeshTool_SetCutting(!mt.cutting);
    if (mt.cutting) {
        nk_layout_row_dynamic(ctx, 18, 1);
        nk_label_colored(ctx, "Cut: click points on edges; each joins the last across a face.", NK_TEXT_LEFT, GREY);
        nk_label_colored(ctx, "Ctrl snaps along the edge. K or Esc ends the cut.", NK_TEXT_LEFT, GREY);
    }
    bool any = sel > 0;
    if (mt.mode == MT_FACE) {
        heading(ctx, "Faces");
        number(ctx, "Extrude distance", &mt.extrude, -100, 100, 0.05f);
        number(ctx, "Inset amount", &mt.inset, 0.001f, 100, 0.01f);
        number(ctx, "Bevel amount", &mt.bevel, 0.001f, 100, 0.01f);
        nk_layout_row_dynamic(ctx, ROW, 3);
        op_row(ctx, "Extrude", MT_OP_EXTRUDE, any);
        op_row(ctx, "Inset", MT_OP_INSET, any);
        op_row(ctx, "Bevel edges", MT_OP_BEVEL, any);
        op_row(ctx, "Subdivide", MT_OP_SUBDIVIDE, any);
        op_row(ctx, "Detach", MT_OP_DETACH, any);
        op_row(ctx, "Flip", MT_OP_FLIP, any);
        nk_layout_row_dynamic(ctx, ROW, 2);
        op_row(ctx, "Delete", MT_OP_DELETE, any);
        op_row(ctx, "Weld vertices", MT_OP_WELD, true);
        heading(ctx, "Surface");
        nk_layout_row_dynamic(ctx, 18, 1);
        nk_label_colored(ctx, "Slot materials: select the .emesh in Files.", NK_TEXT_LEFT, GREY);
        nk_layout_row_dynamic(ctx, ROW, 2);
        nk_property_int(ctx, "#Material slot", 0, &mt.material, 31, 1, 0.2f);
        op_row(ctx, "Set slot", MT_OP_MATERIAL, any);
        nk_property_int(ctx, "#Smooth group", 1, &mt.smooth, 99, 1, 0.2f);
        nk_layout_row_dynamic(ctx, ROW, 2);
        op_row(ctx, "Smooth", MT_OP_SMOOTH, any);
        op_row(ctx, "Flat", MT_OP_FLAT, any);
        heading(ctx, "Colour");
        nk_layout_row_dynamic(ctx, ROW, 3);
        color_combo(ctx, &mt.color);
        op_row(ctx, "Set colour", MT_OP_COLOR, any);
        op_row(ctx, "Clear", MT_OP_COLOR_RESET, any);
        heading(ctx, "UVs (projected, 1 unit a metre)");
        nk_layout_row_dynamic(ctx, ROW, 2);
        nk_property_float(ctx, "#Scale U", -1000, &mt.uv[0], 1000, 0.1f, 0.01f);
        nk_property_float(ctx, "#Scale V", -1000, &mt.uv[1], 1000, 0.1f, 0.01f);
        nk_property_float(ctx, "#Offset U", -1000, &mt.uv[2], 1000, 0.05f, 0.01f);
        nk_property_float(ctx, "#Offset V", -1000, &mt.uv[3], 1000, 0.05f, 0.01f);
        nk_layout_row_dynamic(ctx, ROW, 1);
        nk_property_float(ctx, "#Rotation", -360, &mt.uv[4], 360, 15, 0.5f);
        nk_layout_row_dynamic(ctx, ROW, 3);
        if (button(ctx, "From face", any && mt.faces[0] < mesh->face_count)) memcpy(mt.uv, mesh->faces[mt.faces[0]].uv, sizeof mt.uv);
        op_row(ctx, "Set UVs", MT_OP_UV, any);
        op_row(ctx, "Reset", MT_OP_UV_RESET, any);
        nk_layout_row_dynamic(ctx, ROW, 1);
        if (nk_button_label(ctx, "UV editor (draw and move each corner's UVs)")) mt_api->show_panel(MT_UV_PANEL_ID);
    } else if (mt.mode == MT_EDGE) {
        heading(ctx, "Edges");
        number(ctx, "Bevel amount", &mt.bevel, 0.001f, 100, 0.01f);
        number(ctx, "Extrude open edge", &mt.edge_offset, -100, 100, 0.05f);
        nk_layout_row_dynamic(ctx, ROW, 3);
        op_row(ctx, "Bevel", MT_OP_BEVEL, any);
        op_row(ctx, "Extrude", MT_OP_EXTRUDE, any);
        op_row(ctx, "Connect", MT_OP_CONNECT, sel >= 2);
        op_row(ctx, "Bridge", MT_OP_BRIDGE, sel == 2);
        op_row(ctx, "Delete faces", MT_OP_DELETE, any);
        op_row(ctx, "Weld", MT_OP_WELD, true);
    } else {
        heading(ctx, "Vertices");
        number(ctx, "Weld distance", &mt.weld, 0.0001f, 100, 0.005f);
        nk_layout_row_dynamic(ctx, ROW, 3);
        op_row(ctx, "Weld", MT_OP_WELD, true);
        op_row(ctx, "Connect", MT_OP_CONNECT, sel >= 2);
        op_row(ctx, "Delete", MT_OP_DELETE, any);
        heading(ctx, "Vertex colour");
        nk_layout_row_dynamic(ctx, ROW, 3);
        color_combo(ctx, &mt.color);
        op_row(ctx, "Paint", MT_OP_VCOLOR, any);
        op_row(ctx, "Clear all", MT_OP_VCOLOR_CLEAR, EditMesh_HasVertexColors(mesh));
    }
    heading(ctx, "Handles");
    nk_layout_row_dynamic(ctx, 18, 1);
    nk_label_colored(ctx, "W move, E rotate, R scale; hold Ctrl to snap", NK_TEXT_LEFT, GREY);
    number(ctx, "Snap step (m)", &mt.snap, 0.001f, 100, 0.05f);
}

void MeshTool_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    if (!mt_api->has_project()) { nk_layout_row_dynamic(ctx, 20, 1); nk_label(ctx, "No project open.", NK_TEXT_LEFT); return; }
    OpenMesh *o = MeshTool_Target();
    modes(ctx, o != NULL);
    if (o) edit_section(ctx, o);
    else {
        nk_layout_row_dynamic(ctx, 18, 1);
        nk_label_colored(ctx, "Select a mesh entity to edit it, or make one:", NK_TEXT_LEFT, GREY);
    }
    create_section(ctx);
    heading(ctx, "OBJ");
    nk_layout_row_dynamic(ctx, ROW, 2);
    if (button(ctx, "Export selected as OBJ", o != NULL)) MeshTool_ExportOBJ();
    Entity entity = mt_api->selection_primary();
    World *world = mt_api->world();
    const CModel *mc = world && entity ? World_GetRaw(world, entity, mt_api->scene_ids().model) : NULL;
    if (button(ctx, "Make model editable", mc && mc->path[0] && !o)) MeshTool_MakeEditable(entity);
    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, mt.import_path, (int)sizeof mt.import_path, nk_filter_default);
    nk_layout_row_dynamic(ctx, ROW, 1);
    if (button(ctx, "Import OBJ as new mesh", mt.import_path[0] != '\0')) MeshTool_ImportOBJ(mt.import_path);
    nk_layout_row_dynamic(ctx, 18, 1);
    nk_label_colored(ctx, "(a project path, such as assets/models/rock.obj)", NK_TEXT_LEFT, GREY);
}

bool MeshTool_RefDrawer(struct nk_context *ctx, Entity entity, void *data) {
    const CEditMeshRef *r = data;
    OpenMesh *o = r && r->mesh[0] ? MeshTool_Open(r->mesh) : NULL;
    nk_layout_row_dynamic(ctx, 18, 1);
    if (!o) { nk_label_colored(ctx, r && r->mesh[0] ? "Cannot read the mesh (see the log)" : "No mesh", NK_TEXT_LEFT, GREY); return false; }
    char text[96];
    snprintf(text, sizeof text, "%d vertices, %d faces, %d material slots", o->mesh->vert_count, o->mesh->face_count, EditMesh_MaterialCount(o->mesh));
    nk_label_colored(ctx, text, NK_TEXT_LEFT, GREY);
    nk_layout_row_dynamic(ctx, ROW, 1);
    if (button(ctx, "Edit mesh (Mesh Tool)", !mt_api->playing())) {
        mt_api->select(entity);
        mt.target = entity;
        MeshTool_SetMode(mt.mode == MT_OBJECT ? MT_FACE : mt.mode);
    }
    return false;
}
