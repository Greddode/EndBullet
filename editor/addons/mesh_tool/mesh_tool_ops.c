// The mesh tool's operations on the selection, and OBJ in and out (mesh_tool.h)
#include "addons/mesh_tool/mesh_tool.h"
#include "engine/assets.h"
#include "engine/savefile.h"
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void MeshTool_SelectAll(void) {
    OpenMesh *o = MeshTool_Target();
    if (!o) return;
    const EditMesh *mesh = o->mesh;
    MeshTool_ClearSelection();
    if (mt.mode == MT_VERTEX) for (int i = 0; i < mesh->vert_count && mt.nv < MT_MAX_SEL; i++) mt.verts[mt.nv++] = i;
    else if (mt.mode == MT_FACE) for (int i = 0; i < mesh->face_count && mt.nf < MT_MAX_SEL; i++) mt.faces[mt.nf++] = i;
    else if (mt.mode == MT_EDGE) {
        EMEdge *e;
        int n = EditMesh_Edges(mesh, &e);
        for (int i = 0; i < n && mt.ne < MT_MAX_SEL; i++) mt.edges[mt.ne++] = e[i];
        free(e);
    }
}

// Faces holding a selected edge
static int faces_of_edges(const EditMesh *mesh, int **out) {
    *out = malloc(((size_t)mesh->face_count + 1) * sizeof **out);
    if (!*out) return 0;
    int n = 0;
    for (int f = 0; f < mesh->face_count; f++) {
        bool hit = false;
        for (int c = 0; c < mesh->faces[f].count && !hit; c++) {
            EMEdge e = EMEdge_Make(EditMesh_FaceVertex(mesh, f, c), EditMesh_FaceVertex(mesh, f, c + 1));
            for (int i = 0; i < mt.ne && !hit; i++) if (mt.edges[i].a == e.a && mt.edges[i].b == e.b) hit = true;
        }
        if (hit) (*out)[n++] = f;
    }
    return n;
}

// The edges of the selected faces, each once
static int edges_of_faces(const EditMesh *mesh, EMEdge **out) {
    int cap = 0;
    for (int i = 0; i < mt.nf; i++) cap += mesh->faces[mt.faces[i]].count;
    *out = malloc(((size_t)cap + 1) * sizeof **out);
    if (!*out) return 0;
    int n = 0;
    for (int i = 0; i < mt.nf; i++)
        for (int c = 0; c < mesh->faces[mt.faces[i]].count; c++) {
            EMEdge e = EMEdge_Make(EditMesh_FaceVertex(mesh, mt.faces[i], c), EditMesh_FaceVertex(mesh, mt.faces[i], c + 1));
            bool dup = false;
            for (int k = 0; k < n && !dup; k++) dup = (*out)[k].a == e.a && (*out)[k].b == e.b;
            if (!dup) (*out)[n++] = e;
        }
    return n;
}

static const char *const op_names[] = { "Delete", "Extrude", "Inset", "Bevel", "Subdivide", "Flip normals", "Detach",
                                        "Weld", "Connect", "Bridge", "Set material", "Smooth", "Flat shading",
                                        "Set UVs", "Reset UVs", "Set colour", "Clear colour",
                                        "Paint vertices", "Clear vertex colours" };

bool MeshTool_Op(MeshOp op) {
    OpenMesh *o = MeshTool_Target();
    if (!o || mt_api->playing()) return false;
    EditMesh *mesh = o->mesh;
    EditMesh *before = EditMesh_Copy(mesh);
    if (!before) return false;
    bool keep_faces = false, ok = false;
    switch (op) {
    case MT_OP_DELETE:
        if (mt.mode == MT_FACE) ok = EditMesh_DeleteFaces(mesh, mt.faces, mt.nf);
        else if (mt.mode == MT_VERTEX) ok = EditMesh_DeleteVertices(mesh, mt.verts, mt.nv);
        else if (mt.mode == MT_EDGE) { int *f, n = faces_of_edges(mesh, &f); ok = EditMesh_DeleteFaces(mesh, f, n); free(f); }
        break;
    case MT_OP_EXTRUDE:
        if (mt.mode == MT_FACE) { ok = EditMesh_ExtrudeFaces(mesh, mt.faces, mt.nf, mt.extrude); keep_faces = true; }
        else if (mt.mode == MT_EDGE) {
            for (int i = 0; i < mt.ne; i++) {            // each open edge grows outward in its face's plane
                int f[1];
                if (EditMesh_EdgeFaces(mesh, mt.edges[i], f, 1) != 1) continue;
                Vector3 mid = Vector3Scale(Vector3Add(mesh->verts[mt.edges[i].a], mesh->verts[mt.edges[i].b]), 0.5f);
                Vector3 out = Vector3Subtract(mid, EditMesh_FaceCenter(mesh, f[0]));
                Vector3 n = EditMesh_FaceNormal(mesh, f[0]);
                out = Vector3Subtract(out, Vector3Scale(n, Vector3DotProduct(out, n)));
                if (Vector3LengthSqr(out) < 1e-12f) continue;
                if (EditMesh_ExtrudeEdges(mesh, &mt.edges[i], 1, Vector3Scale(Vector3Normalize(out), mt.edge_offset))) ok = true;
            }
        }
        break;
    case MT_OP_INSET:
        if (mt.mode == MT_FACE) { ok = EditMesh_InsetFaces(mesh, mt.faces, mt.nf, mt.inset); keep_faces = true; }
        break;
    case MT_OP_BEVEL:
        if (mt.mode == MT_EDGE) ok = EditMesh_BevelEdges(mesh, mt.edges, mt.ne, mt.bevel);
        else if (mt.mode == MT_FACE) { EMEdge *e; int n = edges_of_faces(mesh, &e); ok = EditMesh_BevelEdges(mesh, e, n, mt.bevel); free(e); }
        break;
    case MT_OP_SUBDIVIDE:
        if (mt.mode == MT_FACE) ok = EditMesh_SubdivideFaces(mesh, mt.faces, mt.nf);
        break;
    case MT_OP_FLIP:
        if (mt.mode == MT_FACE) { ok = EditMesh_FlipFaces(mesh, mt.faces, mt.nf); keep_faces = true; }
        break;
    case MT_OP_DETACH:
        if (mt.mode == MT_FACE) { ok = EditMesh_DetachFaces(mesh, mt.faces, mt.nf); keep_faces = true; }
        break;
    case MT_OP_WELD: {
        int *v, n = MeshTool_SelectedVerts(&v);
        ok = EditMesh_Weld(mesh, n ? v : NULL, n, mt.weld) > 0;
        free(v);
        break;
    }
    case MT_OP_CONNECT:
        if (mt.mode == MT_VERTEX) ok = EditMesh_ConnectVertices(mesh, mt.verts, mt.nv);
        else if (mt.mode == MT_EDGE) ok = EditMesh_ConnectEdges(mesh, mt.edges, mt.ne);
        break;
    case MT_OP_BRIDGE:
        if (mt.mode == MT_EDGE && mt.ne == 2) ok = EditMesh_Bridge(mesh, mt.edges[0], mt.edges[1]);
        else MeshTool_Log(1, "Mesh tool: Bridge joins two edges: select two (open) edges");
        break;
    case MT_OP_MATERIAL:
        if (mt.mode == MT_FACE) { ok = EditMesh_SetFaceMaterial(mesh, mt.faces, mt.nf, mt.material); keep_faces = true; }
        break;
    case MT_OP_SMOOTH:
    case MT_OP_FLAT:
        if (mt.mode == MT_FACE) { ok = EditMesh_SetFaceSmooth(mesh, mt.faces, mt.nf, op == MT_OP_SMOOTH ? (mt.smooth > 0 ? mt.smooth : 1) : 0); keep_faces = true; }
        break;
    case MT_OP_COLOR:
    case MT_OP_COLOR_RESET:
        if (mt.mode == MT_FACE) { ok = EditMesh_SetFaceColor(mesh, mt.faces, mt.nf, op == MT_OP_COLOR ? mt.color : WHITE); keep_faces = true; }
        break;
    case MT_OP_VCOLOR: {
        int *v, n = MeshTool_SelectedVerts(&v);
        ok = EditMesh_SetVertexColors(mesh, v, n, mt.color);
        free(v);
        keep_faces = true;
        if (mt.mode == MT_VERTEX) { int w = 0; for (int i = 0; i < mt.nv; i++) if (mt.verts[i] < mesh->vert_count) mt.verts[w++] = mt.verts[i]; mt.nv = w; }
        break;
    }
    case MT_OP_VCOLOR_CLEAR: ok = EditMesh_HasVertexColors(mesh); EditMesh_ClearVertexColors(mesh); keep_faces = true; break;
    case MT_OP_UV:
    case MT_OP_UV_RESET:
        if (mt.mode == MT_FACE) { ok = EditMesh_SetFaceUV(mesh, mt.faces, mt.nf, op == MT_OP_UV ? mt.uv : NULL); keep_faces = true; }
        break;
    }
    if (!keep_faces) MeshTool_ClearSelection();
    else if (op == MT_OP_VCOLOR || op == MT_OP_VCOLOR_CLEAR) { /* the selection stays as it is */ }
    else { mt.nv = mt.ne = 0; int w = 0; for (int i = 0; i < mt.nf; i++) if (mt.faces[i] < mesh->face_count) mt.faces[w++] = mt.faces[i]; mt.nf = w; }
    if (!ok) { EditMesh_Free(before); return false; }
    char label[48];
    snprintf(label, sizeof label, "Mesh: %s", op_names[op]);
    MeshTool_Record(o, before, label);
    return true;
}

// The target's mesh as an OBJ next to it: assets/meshes/<name>.obj
bool MeshTool_ExportOBJ(void) {
    OpenMesh *o = MeshTool_Target();
    if (!o) return false;
    char path[1100];
    snprintf(path, sizeof path, "%s", o->full);
    char *dot = strrchr(path, '.');
    if (dot) strcpy(dot, ".obj");
    bool ok = EditMesh_ExportOBJ(o->mesh, path);
    MeshTool_Log(ok ? 0 : 2, ok ? "Mesh tool: wrote %s" : "Mesh tool: could not write %s", path);
    return ok;
}

bool MeshTool_ImportOBJ(const char *rel) {
    if (!rel || !rel[0]) return false;
    const char *r = Asset_IsRef(rel) ? Assets_Resolve(mt_api->project_root(), rel) : rel;
    EditMesh *mesh = EditMesh_ImportOBJ(mt_api->project_path(r ? r : rel));
    if (!mesh) return false;
    char name[128];
    const char *base = strrchr(rel, '/');
    snprintf(name, sizeof name, "%s", base ? base + 1 : rel);
    char *dot = strrchr(name, '.');
    if (dot) *dot = '\0';
    return MeshTool_CreateEntity(mesh, name[0] ? name : "Mesh", mt_api->place_point()) != ENTITY_NULL;
}

// An entity drawing an .obj model gets an editable copy of it in its place (one undo step)
bool MeshTool_MakeEditable(Entity entity) {
    World *world = mt_api->world();
    SceneIds ids = mt_api->scene_ids();
    CModel *mc = world ? World_GetRaw(world, entity, ids.model) : NULL;
    if (!mc || !mc->path[0] || MeshTool_RefOf(entity)) return false;
    const char *r = Asset_IsRef(mc->path) ? Assets_Resolve(mt_api->project_root(), mc->path) : mc->path;
    if (!r || IsFileExtension(r, EDITMESH_EXT)) return false;
    EditMesh *mesh = NULL;
    if (IsFileExtension(r, ".obj")) mesh = EditMesh_ImportOBJ(mt_api->project_path(r));   // keeps its polygons and slots
    else {                                                    // any other model: its triangles, joined up
        const Vector3 *tris = NULL;
        int count = ModelCache_Triangles(mt_api->models(), mc->path, &tris);
        mesh = count > 0 ? EditMesh_FromTriangles(tris, count, 0.0005f) : NULL;
        if (mesh) MeshTool_Log(0, "Mesh tool: %s made editable from its triangles (its UVs and slots are projected again)", r);
    }
    if (!mesh) { MeshTool_Log(1, "Mesh tool: could not read the shape of %s", r); return false; }
    char rel[128], name[48];
    const char *base = strrchr(r, '/');
    snprintf(name, sizeof name, "%.40s", base ? base + 1 : r);
    char *dot = strrchr(name, '.');
    if (dot) *dot = '\0';
    SaveFile_MakeFolder(mt_api->project_path("assets/meshes"));
    snprintf(rel, sizeof rel, "assets/meshes/%s" EDITMESH_EXT, name);
    for (int n = 2; FileExists(mt_api->project_path(rel)) && n < 10000; n++) snprintf(rel, sizeof rel, "assets/meshes/%s%d" EDITMESH_EXT, name, n % 10000);
    bool saved = EditMesh_Save(mesh, mt_api->project_path(rel));
    EditMesh_Free(mesh);
    if (!saved) return false;
    ComponentId ref_id = MeshTool_RefId();
    mt_api->begin("Make mesh editable");
    mt_api->add_component(entity, ref_id);
    CEditMeshRef *ref = World_GetRaw(world, entity, ref_id);
    if (ref) {
        CEditMeshRef before = *ref;
        snprintf(ref->mesh, sizeof ref->mesh, "%s", rel);
        mt_api->record_values(entity, ref_id, &before, ref, sizeof *ref);
    }
    mc = World_GetRaw(world, entity, ids.model);
    if (mc) {
        CModel before = *mc;
        snprintf(mc->path, sizeof mc->path, "%s", rel);
        mt_api->record_values(entity, ids.model, &before, mc, sizeof *mc);
    }
    mt_api->end();
    MeshTool_Log(0, "Mesh tool: %s is now editable (%s)", Scene_Name(world, entity), rel);
    return true;
}

// ---------- Booleans ----------

// The other selected entity with an editable mesh (the primary one is the target)
Entity MeshTool_BooleanOther(void) {
    Entity primary = mt_api->selection_primary();
    if (!MeshTool_RefOf(primary)) return ENTITY_NULL;
    for (int i = 0; i < mt_api->selection_count(); i++) {
        Entity entity = mt_api->selection_get(i);
        if (entity != primary && MeshTool_RefOf(entity)) return entity;
    }
    return ENTITY_NULL;
}

// The target's mesh becomes target (op) other; the other's model is taken off unless kept.
// One undo step.
bool MeshTool_Boolean(EditMeshBoolean op) {
    World *world = mt_api->world();
    Entity a = mt_api->selection_primary(), b = MeshTool_BooleanOther();
    if (!world || !b || mt_api->playing()) return false;
    const CEditMeshRef *ra = MeshTool_RefOf(a), *rb = MeshTool_RefOf(b);
    OpenMesh *oa = ra ? MeshTool_Open(ra->mesh) : NULL, *ob = rb ? MeshTool_Open(rb->mesh) : NULL;
    if (!oa || !ob) return false;
    if (oa == ob) { MeshTool_Log(1, "Mesh tool: both entities draw the same mesh (%s)", oa->ref); return false; }
    Matrix ma = Scene_WorldMatrix(world, a), mb = Scene_WorldMatrix(world, b);
    Matrix b_to_a = MatrixMultiply(mb, MatrixInvert(ma));          // raymath: apply mb first, then into a
    EditMesh *r = EditMesh_Boolean(oa->mesh, ob->mesh, b_to_a, op);
    static const char *const names[3] = { "union", "subtract", "intersect" };
    if (!r) { MeshTool_Log(2, "Mesh tool: the %s ran out of memory", names[op]); return false; }
    if (r->face_count == 0) {
        MeshTool_Log(1, "Mesh tool: the %s leaves nothing (do the meshes overlap?)", names[op]);
        EditMesh_Free(r);
        return false;
    }
    char label[48];
    snprintf(label, sizeof label, "Mesh: %s", names[op]);
    mt_api->begin(label);
    EditMesh *before = EditMesh_Copy(oa->mesh);
    EditMesh_Assign(oa->mesh, r);
    EditMesh_Free(r);
    MeshTool_ClearSelection();
    MeshTool_Record(oa, before, label);
    if (!mt.bool_keep_other) {
        SceneIds ids = mt_api->scene_ids();
        mt_api->remove_component(b, MeshTool_RefId());
        if (World_Has(world, b, ids.model)) mt_api->remove_component(b, ids.model);
        ComponentId col = World_FindComponent(world, "Collider");
        if (col != COMPONENT_NONE && World_Has(world, b, col)) mt_api->remove_component(b, col);
    }
    mt_api->end();
    mt_api->select(a);
    MeshTool_Log(0, "Mesh tool: %s of %s and %s: %d faces%s", names[op], Scene_Name(world, a), Scene_Name(world, b), oa->mesh->face_count,
                 mt.bool_keep_other ? "" : " (the other entity no longer draws its mesh)");
    return true;
}
