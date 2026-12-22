// Editable meshes: shapes, files, baking, and the edit operations keep meshes closed and
// facing out.
#include "test.h"
#include "engine/editmesh.h"
#include "engine/scene.h"
#include "engine/physics.h"
#include "cJSON.h"
#include <raymath.h>
#include <stdlib.h>
#include <string.h>

static double volume(const EditMesh *mesh) {
    double v = 0;
    for (int f = 0; f < mesh->face_count; f++) {
        Vector3 a = mesh->verts[EditMesh_FaceVertex(mesh, f, 0)];
        for (int i = 1; i + 1 < mesh->faces[f].count; i++) {
            Vector3 b = mesh->verts[EditMesh_FaceVertex(mesh, f, i)], c = mesh->verts[EditMesh_FaceVertex(mesh, f, i + 1)];
            v += Vector3DotProduct(a, Vector3CrossProduct(b, c));
        }
    }
    return v / 6.0;
}

// Every directed edge once, and its reverse once: closed, consistently wound
static bool closed(const EditMesh *mesh) {
    for (int f = 0; f < mesh->face_count; f++)
        for (int i = 0; i < mesh->faces[f].count; i++) {
            int a = EditMesh_FaceVertex(mesh, f, i), b = EditMesh_FaceVertex(mesh, f, i + 1);
            int same = 0, rev = 0;
            for (int g = 0; g < mesh->face_count; g++)
                for (int k = 0; k < mesh->faces[g].count; k++) {
                    int x = EditMesh_FaceVertex(mesh, g, k), y = EditMesh_FaceVertex(mesh, g, k + 1);
                    if (x == a && y == b) same++;
                    if (x == b && y == a) rev++;
                }
            if (same != 1 || rev != 1) {
                printf("    edge %d-%d: %d same way, %d reversed (face %d)\n", a, b, same, rev, f);
                return false;
            }
        }
    return true;
}

static int face_with_normal(const EditMesh *mesh, Vector3 n) {
    for (int f = 0; f < mesh->face_count; f++) if (Vector3DotProduct(EditMesh_FaceNormal(mesh, f), n) > 0.99f) return f;
    return -1;
}

static int edge_at(const EditMesh *mesh, Vector3 a, Vector3 b) {
    EMEdge *e;
    int n = EditMesh_Edges(mesh, &e), found = -1;
    for (int i = 0; i < n && found < 0; i++) {
        Vector3 p = mesh->verts[e[i].a], q = mesh->verts[e[i].b];
        if ((Vector3Distance(p, a) < 1e-4f && Vector3Distance(q, b) < 1e-4f) || (Vector3Distance(p, b) < 1e-4f && Vector3Distance(q, a) < 1e-4f))
            found = i;
    }
    free(e);
    return found;
}

static EMEdge edge_between(const EditMesh *mesh, Vector3 a, Vector3 b) {
    EMEdge *e;
    int n = EditMesh_Edges(mesh, &e);
    (void)n;
    int i = edge_at(mesh, a, b);
    EMEdge r = i >= 0 ? e[i] : (EMEdge){ -1, -1 };
    free(e);
    return r;
}

TEST(shapes_are_closed_and_face_out) {
    const char *solid[] = { "Cube", "Cylinder", "Cone", "Sphere", "Torus", "Stairs", "Arch", "Prism" };
    for (int i = 0; i < (int)(sizeof solid / sizeof solid[0]); i++) {
        EditMesh *mesh = EditMesh_MakeShape(solid[i], NULL);
        CHECK(mesh != NULL);
        if (!mesh) continue;
        char why[128];
        CHECK(EditMesh_Validate(mesh, why, sizeof why));
        if (!closed(mesh)) { printf("    %s is not closed\n", solid[i]); CHECK(false); }
        if (volume(mesh) <= 0) { printf("    %s volume %g\n", solid[i], volume(mesh)); CHECK(false); }
        BoundingBox b = EditMesh_Bounds(mesh);
        CHECK_NEAR(b.min.y, 0, 1e-4);                  // stands on the ground
        EditMesh_Free(mesh);
    }
    EditMesh *c = EditMesh_MakeShape("cube", (float[]){ 2, 3, 4 });
    CHECK_NEAR(volume(c), 24, 1e-4);
    CHECK_EQ_INT(c->face_count, 6);
    EditMesh_Free(c);
    EditMesh *p = EditMesh_MakeShape("Plane", (float[]){ 4, 2, 4, 2 });
    CHECK_EQ_INT(p->face_count, 8);
    for (int f = 0; f < p->face_count; f++) CHECK(EditMesh_FaceNormal(p, f).y > 0.99f);
    EditMesh_Free(p);
    CHECK(EditMesh_MakeShape("NoSuchShape", NULL) == NULL);
    EditMeshShape custom = { "Custom", { "Size" }, { 1 }, { 0 }, { 10 }, { 0 }, NULL };
    CHECK(!EditMesh_RegisterShape(&custom));          // no builder
}

TEST(bake_counts_and_normals) {
    EditMesh *mesh = EditMesh_MakeShape("Cylinder", (float[]){ 1, 2, 8, 1 });
    EMBaked b;
    CHECK(EditMesh_Bake(mesh, &b));
    int expect = 0;
    for (int f = 0; f < mesh->face_count; f++) expect += mesh->faces[f].count - 2;
    CHECK_EQ_INT(b.triangles, expect);
    CHECK_EQ_INT(b.part_count, 1);
    CHECK_EQ_INT(b.parts[0].vertex_count, expect * 3);
    for (int i = 0; i < b.parts[0].vertex_count; i++) {
        float *n = &b.parts[0].normals[i * 3];
        CHECK_NEAR(sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1, 1e-4);
    }
    EditMesh_FreeBaked(&b);
    // two material slots: two parts
    int top = face_with_normal(mesh, (Vector3){ 0, 1, 0 });
    CHECK(EditMesh_SetFaceMaterial(mesh, &top, 1, 1));
    CHECK_EQ_INT(EditMesh_MaterialCount(mesh), 2);
    CHECK(EditMesh_Bake(mesh, &b));
    CHECK_EQ_INT(b.part_count, 2);
    EditMesh_FreeBaked(&b);
    EditMesh_Free(mesh);
}

TEST(concave_faces_triangulate) {
    EditMesh *mesh = EditMesh_New();
    Vector3 l[6] = { { 0, 0, 0 }, { 2, 0, 0 }, { 2, 0, -1 }, { 1, 0, -1 }, { 1, 0, -2 }, { 0, 0, -2 } };   // an L, facing up
    int v[6];
    for (int i = 0; i < 6; i++) v[i] = EditMesh_AddVertex(mesh, l[i]);
    int f = EditMesh_AddFace(mesh, v, 6);
    CHECK(EditMesh_FaceNormal(mesh, f).y > 0.99f);
    int tris[12];
    CHECK_EQ_INT(EditMesh_TriangulateFace(mesh, f, tris, 4), 4);
    float area = 0;
    for (int t = 0; t < 4; t++) {
        Vector3 a = l[tris[t * 3]], b = l[tris[t * 3 + 1]], c = l[tris[t * 3 + 2]];
        Vector3 n = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a));
        CHECK(n.y > 0);                                    // same way as the face
        area += 0.5f * Vector3Length(n);
    }
    CHECK_NEAR(area, 3, 1e-4);
    EditMesh_Free(mesh);
}

TEST(files_round_trip) {
    EditMesh *mesh = EditMesh_MakeShape("Stairs", NULL);
    int f0 = 0;
    EditMesh_SetFaceSmooth(mesh, &f0, 1, 2);
    mesh->faces[1].uv[0] = 2;
    cJSON *j = EditMesh_ToJSON(mesh);
    EditMesh *back = EditMesh_FromJSON(j, NULL, 0);
    CHECK(back && EditMesh_Equal(mesh, back));
    cJSON_Delete(j);
    EditMesh_Free(back);
    CHECK(EditMesh_Save(mesh, "test_editmesh.emesh"));
    back = EditMesh_Load("test_editmesh.emesh");
    CHECK(back && EditMesh_Equal(mesh, back));
    EditMesh_Free(back);
    BoundingBox b;
    CHECK(EditMesh_FileBounds("test_editmesh.emesh", &b));
    CHECK_NEAR(b.max.y, 2, 1e-4);
    remove("test_editmesh.emesh");
    // OBJ: the same polygons back
    CHECK(EditMesh_ExportOBJ(mesh, "test_editmesh.obj"));
    back = EditMesh_ImportOBJ("test_editmesh.obj");
    CHECK(back != NULL);
    if (back) {
        CHECK_EQ_INT(back->vert_count, mesh->vert_count);
        CHECK_EQ_INT(back->face_count, mesh->face_count);
        CHECK(closed(back));
        CHECK_NEAR(volume(back), volume(mesh), 1e-3);
    }
    EditMesh_Free(back);
    remove("test_editmesh.obj");
    // broken data is refused
    cJSON *bad = cJSON_Parse("{\"vertices\":[0,0,0,1,0,0],\"faces\":[{\"v\":[0,1,5]}]}");
    char why[128];
    CHECK(EditMesh_FromJSON(bad, why, sizeof why) == NULL);
    CHECK(why[0] != '\0');
    cJSON_Delete(bad);
    EditMesh_Free(mesh);
}

TEST(extrude_and_inset) {
    EditMesh *mesh = EditMesh_MakeShape("Cube", NULL);
    int top = face_with_normal(mesh, (Vector3){ 0, 1, 0 });
    CHECK(EditMesh_ExtrudeFaces(mesh, &top, 1, 0.5f));
    CHECK_EQ_INT(mesh->face_count, 10);
    CHECK(closed(mesh));
    CHECK_NEAR(volume(mesh), 1.5, 1e-4);
    CHECK_NEAR(EditMesh_Bounds(mesh).max.y, 1.5, 1e-4);
    top = face_with_normal(mesh, (Vector3){ 0, 1, 0 });
    CHECK(EditMesh_InsetFaces(mesh, &top, 1, 0.25f));
    CHECK_EQ_INT(mesh->face_count, 14);
    CHECK(closed(mesh));
    CHECK_NEAR(volume(mesh), 1.5, 1e-4);                  // flat: nothing moved out
    EditMesh_Free(mesh);
    // two faces side by side extrude as one region (no wall between them)
    EditMesh *p = EditMesh_MakeShape("Plane", (float[]){ 2, 1, 2, 1 });
    int both[2] = { 0, 1 };
    CHECK(EditMesh_ExtrudeFaces(p, both, 2, 1));
    CHECK_EQ_INT(p->face_count, 2 + 6);
    EditMesh_Free(p);
}

TEST(bevel_edges) {
    EditMesh *mesh = EditMesh_MakeShape("Cube", NULL);
    EMEdge e = edge_between(mesh, (Vector3){ -0.5f, 1, -0.5f }, (Vector3){ 0.5f, 1, -0.5f });
    CHECK(e.a >= 0);
    CHECK(EditMesh_BevelEdges(mesh, &e, 1, 0.1f));
    CHECK_EQ_INT(mesh->face_count, 7);
    CHECK(closed(mesh));
    CHECK_NEAR(volume(mesh), 1 - 0.5 * 0.1 * 0.1, 1e-4);
    EditMesh_Free(mesh);

    // the three edges at a corner: a corner face too
    mesh = EditMesh_MakeShape("Cube", NULL);
    Vector3 c = { 0.5f, 1, 0.5f };
    EMEdge three[3] = { edge_between(mesh, c, (Vector3){ -0.5f, 1, 0.5f }), edge_between(mesh, c, (Vector3){ 0.5f, 0, 0.5f }),
                        edge_between(mesh, c, (Vector3){ 0.5f, 1, -0.5f }) };
    CHECK(EditMesh_BevelEdges(mesh, three, 3, 0.1f));
    CHECK_EQ_INT(mesh->face_count, 6 + 3 + 1);
    CHECK(closed(mesh));
    EditMesh_Free(mesh);

    // every edge
    mesh = EditMesh_MakeShape("Cube", NULL);
    EMEdge *all;
    int n = EditMesh_Edges(mesh, &all);
    CHECK_EQ_INT(n, 12);
    CHECK(EditMesh_BevelEdges(mesh, all, n, 0.1f));
    free(all);
    CHECK_EQ_INT(mesh->face_count, 6 + 12 + 8);
    CHECK(closed(mesh));
    CHECK(volume(mesh) < 1 && volume(mesh) > 0.9);
    EditMesh_Free(mesh);

    // two edges meeting at a corner
    mesh = EditMesh_MakeShape("Cube", NULL);
    EMEdge two[2] = { three[0], three[1] };
    EditMesh *fresh = EditMesh_MakeShape("Cube", NULL);
    two[0] = edge_between(fresh, c, (Vector3){ -0.5f, 1, 0.5f });
    two[1] = edge_between(fresh, c, (Vector3){ 0.5f, 0, 0.5f });
    CHECK(EditMesh_BevelEdges(mesh, two, 2, 0.1f));
    CHECK(closed(mesh));
    EditMesh_Free(fresh);
    EditMesh_Free(mesh);
}

TEST(subdivide_weld_connect) {
    EditMesh *mesh = EditMesh_MakeShape("Cube", NULL);
    int top = face_with_normal(mesh, (Vector3){ 0, 1, 0 });
    CHECK(EditMesh_SubdivideFaces(mesh, &top, 1));
    CHECK_EQ_INT(mesh->face_count, 9);
    CHECK(closed(mesh));                                  // the sides got the midpoints too
    CHECK_NEAR(volume(mesh), 1, 1e-4);
    EditMesh_Free(mesh);

    mesh = EditMesh_MakeShape("Cube", NULL);
    int f = face_with_normal(mesh, (Vector3){ 1, 0, 0 });
    int diag[2] = { EditMesh_FaceVertex(mesh, f, 0), EditMesh_FaceVertex(mesh, f, 2) };
    CHECK(EditMesh_ConnectVertices(mesh, diag, 2));
    CHECK_EQ_INT(mesh->face_count, 7);
    CHECK(closed(mesh));
    EditMesh_Free(mesh);

    mesh = EditMesh_MakeShape("Cube", NULL);
    EMEdge two[2] = { edge_between(mesh, (Vector3){ -0.5f, 1, -0.5f }, (Vector3){ 0.5f, 1, -0.5f }),
                      edge_between(mesh, (Vector3){ -0.5f, 1, 0.5f }, (Vector3){ 0.5f, 1, 0.5f }) };
    CHECK(EditMesh_ConnectEdges(mesh, two, 2));
    CHECK_EQ_INT(mesh->face_count, 7);
    CHECK(closed(mesh));
    EditMesh_Free(mesh);

    // two cubes touching: weld joins their shared corners
    mesh = EditMesh_MakeShape("Cube", NULL);
    EditMesh *other = EditMesh_MakeShape("Cube", NULL);
    EditMesh_Append(mesh, other, MatrixTranslate(1, 0, 0));
    CHECK_EQ_INT(mesh->vert_count, 16);
    CHECK_EQ_INT(EditMesh_Weld(mesh, NULL, 0, 1e-4f), 4);
    CHECK_EQ_INT(mesh->vert_count, 12);
    EditMesh_Free(other);
    EditMesh_Free(mesh);
}

TEST(delete_flip_detach_bridge) {
    EditMesh *mesh = EditMesh_MakeShape("Cube", NULL);
    int top = face_with_normal(mesh, (Vector3){ 0, 1, 0 });
    CHECK(EditMesh_DeleteFaces(mesh, &top, 1));
    CHECK_EQ_INT(mesh->face_count, 5);
    CHECK_EQ_INT(mesh->vert_count, 8);
    // bridge two opposite open edges of the hole: a face across it
    EMEdge a = edge_between(mesh, (Vector3){ -0.5f, 1, -0.5f }, (Vector3){ 0.5f, 1, -0.5f });
    EMEdge b = edge_between(mesh, (Vector3){ -0.5f, 1, 0.5f }, (Vector3){ 0.5f, 1, 0.5f });
    CHECK(EditMesh_Bridge(mesh, a, b));
    CHECK_EQ_INT(mesh->face_count, 6);
    CHECK(closed(mesh));
    CHECK_NEAR(volume(mesh), 1, 1e-4);
    int all[6] = { 0, 1, 2, 3, 4, 5 };
    CHECK(EditMesh_FlipFaces(mesh, all, 6));
    CHECK_NEAR(volume(mesh), -1, 1e-4);
    EditMesh_FlipFaces(mesh, all, 6);
    int f = face_with_normal(mesh, (Vector3){ 1, 0, 0 });
    CHECK(EditMesh_DetachFaces(mesh, &f, 1));
    CHECK_EQ_INT(mesh->vert_count, 12);
    int v0 = 0;
    CHECK(EditMesh_DeleteVertices(mesh, &v0, 1));
    char why[128];
    CHECK(EditMesh_Validate(mesh, why, sizeof why));
    EditMesh_Free(mesh);
    // extrude an open edge of a plane: a strip
    EditMesh *p = EditMesh_MakeShape("Plane", (float[]){ 1, 1, 1, 1 });
    EMEdge e = edge_between(p, (Vector3){ 0.5f, 0, -0.5f }, (Vector3){ 0.5f, 0, 0.5f });
    CHECK(EditMesh_ExtrudeEdges(p, &e, 1, (Vector3){ 1, 0, 0 }));
    CHECK_EQ_INT(p->face_count, 2);
    CHECK(EditMesh_FaceNormal(p, 1).y > 0.99f);         // facing the same way as the first
    EditMesh_Free(p);
}

TEST(transform_and_rays) {
    EditMesh *mesh = EditMesh_MakeShape("Cube", NULL);
    int top = face_with_normal(mesh, (Vector3){ 0, 1, 0 });
    int *verts, n = EditMesh_FacesVertices(mesh, &top, 1, &verts);
    CHECK_EQ_INT(n, 4);
    EditMesh_MoveVertices(mesh, verts, n, (Vector3){ 0, 1, 0 });
    CHECK_NEAR(volume(mesh), 2, 1e-4);
    EditMesh_TransformVertices(mesh, verts, n, (Vector3){ 0, 2, 0 }, MatrixScale(2, 1, 2));
    CHECK_NEAR(EditMesh_Bounds(mesh).max.x, 1, 1e-4);
    free(verts);
    float d;
    int hit = EditMesh_RayFace(mesh, (Ray){ { 0, 10, 0 }, { 0, -1, 0 } }, &d);
    CHECK(hit == top);
    CHECK_NEAR(d, 8, 1e-4);
    CHECK_EQ_INT(EditMesh_RayFace(mesh, (Ray){ { 5, 10, 0 }, { 0, -1, 0 } }, NULL), -1);
    EditMesh *copy = EditMesh_Copy(mesh);
    CHECK(EditMesh_Equal(mesh, copy));
    copy->verts[0].x += 1;
    CHECK(!EditMesh_Equal(mesh, copy));
    EditMesh_Free(copy);
    EditMesh_Free(mesh);
}

#include "engine/scene_render.h"

TEST(component_sync) {
    // a mesh file 2 m wide and high, read for its bounds without a GPU
    EditMesh *box = EditMesh_MakeShape("Cube", (float[]){ 2, 2, 2 });
    CHECK(EditMesh_Save(box, "test_sync_box.emesh"));
    EditMesh_Free(box);
    ModelCache *cache = ModelCache_Create(".", false);
    World *world = World_Create();
    SceneIds ids = Scene_Register(world);
    ComponentId ref_id = World_FindComponent(world, "EditMeshRef");
    CHECK(ref_id != COMPONENT_NONE);
    Entity entity = Scene_Create(world, "Box", ENTITY_NULL);
    CEditMeshRef *r = World_AddRaw(world, entity, ref_id);
    strcpy(r->mesh, "test_sync_box.emesh");
    r->collider = EDITMESH_COLLIDER_BOX;
    CHECK_EQ_INT(EditMesh_Sync(world, cache), 1);
    const CModel *m = World_GetRaw(world, entity, ids.model);
    CHECK(m && strcmp(m->path, "test_sync_box.emesh") == 0);
    CHECK(m && m->tint.a == 255);
    const CCollider *c = World_GetRaw(world, entity, World_FindComponent(world, "Collider"));
    CHECK(c && c->shape == PHYS_SHAPE_BOX);
    CHECK(c && fabsf(c->half_extents.y - 1) < 1e-5f && fabsf(c->offset.y - 1) < 1e-5f);
    CHECK_EQ_INT(EditMesh_Sync(world, cache), 0);    // nothing more to do
    strcpy(((CEditMeshRef *)World_GetRaw(world, entity, ref_id))->mesh, "assets/meshes/other.emesh");
    CHECK_EQ_INT(EditMesh_Sync(world, cache), 1);
    CHECK(strcmp(((CModel *)World_GetRaw(world, entity, ids.model))->path, "assets/meshes/other.emesh") == 0);
    // saved and loaded with the scene
    cJSON *j = Scene_ToJSON(world, NULL, 0);
    World *w2 = World_Create();
    Scene_Register(w2);
    Scene_FromJSON(w2, j, ENTITY_NULL, NULL, 0);
    CHECK_EQ_INT(World_ComponentCount(w2, World_FindComponent(w2, "EditMeshRef")), 1);
    cJSON_Delete(j);
    World_Destroy(w2);
    World_Destroy(world);
    ModelCache_Destroy(cache);
    remove("test_sync_box.emesh");
}

TEST(live_meshes) {
    EditMesh *mesh = EditMesh_MakeShape("Cube", NULL);
    CHECK(EditMesh_Live("/p/assets/a.emesh") == NULL);
    EditMesh_SetLive("/p/assets/a.emesh", mesh);
    CHECK(EditMesh_Live("/p//assets\\a.emesh") != NULL);        // the same path, spelled differently
    BoundingBox b;
    CHECK(EditMesh_FileBounds("/p/assets/a.emesh", &b));       // the live copy: no file needed
    CHECK_NEAR(b.max.y, 1, 1e-5);
    EditMesh_SetLive("/p/assets/a.emesh", NULL);
    CHECK(EditMesh_Live("/p/assets/a.emesh") == NULL);
    EditMesh_ClearAllLive();
    EditMesh_Free(mesh);
}

TEST(outlines_and_cuts) {
    // an L outline, drawn clockwise seen from above, and the same one the other way round
    Vector2 L[6] = { { 0, 0 }, { 0, 2 }, { 1, 2 }, { 1, 1 }, { 2, 1 }, { 2, 0 } }, R[6];
    for (int i = 0; i < 6; i++) R[i] = L[5 - i];
    for (int pass = 0; pass < 2; pass++) {
        EditMesh *mesh = EditMesh_FromOutline(pass ? R : L, 6, 3);
        CHECK(mesh != NULL);
        if (!mesh) continue;
        CHECK_EQ_INT(mesh->vert_count, 12);
        CHECK_EQ_INT(mesh->face_count, 8);
        CHECK(closed(mesh));
        CHECK(fabs(volume(mesh) - 9.0) < 1e-3);                 // 3 m2 times 3 m high, facing out
        BoundingBox b = EditMesh_Bounds(mesh);
        CHECK(fabsf(b.min.y) < 1e-5f && fabsf(b.max.y - 3) < 1e-5f);
        CHECK(face_with_normal(mesh, (Vector3){ 0, 1, 0 }) >= 0);
        EditMesh_Free(mesh);
    }
    EditMesh *flat = EditMesh_FromOutline(R, 6, 0);
    CHECK(flat && flat->face_count == 1 && EditMesh_FaceNormal(flat, 0).y > 0.99f);
    EditMesh_Free(flat);
    CHECK(EditMesh_FromOutline(L, 2, 1) == NULL);

    // a cut across the top of a cube: split two opposite edges, then connect them
    float p[6] = { 2, 2, 2, 0, 0, 0 };
    EditMesh *c = EditMesh_MakeShape("cube", p);
    EMEdge a = edge_between(c, (Vector3){ -1, 2, -1 }, (Vector3){ 1, 2, -1 });
    EMEdge b = edge_between(c, (Vector3){ -1, 2, 1 }, (Vector3){ 1, 2, 1 });
    int faces = c->face_count, verts = c->vert_count;
    int va = EditMesh_SplitEdge(c, a, 0.25f), vb = EditMesh_SplitEdge(c, b, 0.5f);
    CHECK(va == verts && vb == verts + 1);
    CHECK(closed(c));
    CHECK_EQ_INT(c->face_count, faces);
    int pair[2] = { va, vb };
    CHECK(EditMesh_ConnectVertices(c, pair, 2));
    CHECK_EQ_INT(c->face_count, faces + 1);
    CHECK(closed(c));
    CHECK(fabs(volume(c) - 8.0) < 1e-3);
    EMEdge none = { 0, 0 };
    CHECK(EditMesh_SplitEdge(c, none, 0.5f) == -1);
    EditMesh_Free(c);
}

TEST(face_uv_settings) {
    float p[6] = { 1, 1, 1, 0, 0, 0 };
    EditMesh *mesh = EditMesh_MakeShape("cube", p);
    int top = face_with_normal(mesh, (Vector3){ 0, 1, 0 });
    EMBaked a, b;
    CHECK(EditMesh_Bake(mesh, &a));
    float uv[5] = { 2, 2, 0.5f, 0, 0 };
    CHECK(EditMesh_SetFaceUV(mesh, &top, 1, uv));
    CHECK(!EditMesh_SetFaceUV(mesh, &top, 1, uv));             // no change the second time
    CHECK(EditMesh_Bake(mesh, &b));
    // the top face's UVs are now twice as big and moved by half a unit in u
    float span_a = 0, span_b = 0;
    for (int k = 0; k < a.part_count; k++) {
        const EMBakedPart *pa = &a.parts[k], *pb = &b.parts[k];
        for (int i = 0; i < pa->vertex_count; i++) {
            if (pa->normals[i * 3 + 1] < 0.99f) continue;
            span_a = fmaxf(span_a, fabsf(pa->uvs[i * 2]));
            span_b = fmaxf(span_b, fabsf(pb->uvs[i * 2] - 0.5f));
        }
    }
    CHECK(span_a > 0 && fabsf(span_b - span_a * 2) < 1e-4f);
    // saved and loaded
    cJSON *j = EditMesh_ToJSON(mesh);
    EditMesh *back = EditMesh_FromJSON(j, NULL, 0);
    CHECK(back && EditMesh_Equal(mesh, back));
    CHECK(EditMesh_SetFaceUV(mesh, &top, 1, NULL));
    CHECK(back && !EditMesh_Equal(mesh, back));
    EditMesh_Free(back);
    cJSON_Delete(j);
    EditMesh_FreeBaked(&a);
    EditMesh_FreeBaked(&b);
    EditMesh_Free(mesh);
}

TEST(face_colours) {
    float p[6] = { 1, 1, 1, 0, 0, 0 };
    EditMesh *mesh = EditMesh_MakeShape("cube", p);
    int top = face_with_normal(mesh, (Vector3){ 0, 1, 0 });
    CHECK(mesh->faces[top].color.r == 255 && mesh->faces[top].color.a == 255);   // white to start
    Color red = { 200, 20, 10, 255 };
    CHECK(EditMesh_SetFaceColor(mesh, &top, 1, red));
    CHECK(!EditMesh_SetFaceColor(mesh, &top, 1, red));
    EMBaked b;
    CHECK(EditMesh_Bake(mesh, &b));
    int reds = 0, whites = 0;
    for (int k = 0; k < b.part_count; k++)
        for (int i = 0; i < b.parts[k].vertex_count; i++) {
            const unsigned char *c = &b.parts[k].colors[i * 4];
            if (c[0] == 200 && c[1] == 20 && c[2] == 10) reds++;
            else if (c[0] == 255 && c[1] == 255 && c[2] == 255) whites++;
        }
    CHECK_EQ_INT(reds, 6);                                   // the top: two triangles
    CHECK_EQ_INT(whites, 30);
    EditMesh_FreeBaked(&b);
    // extruding the top: the new faces keep its colour
    CHECK(EditMesh_ExtrudeFaces(mesh, &top, 1, 0.5f));
    int coloured = 0;
    for (int f = 0; f < mesh->face_count; f++) if (mesh->faces[f].color.r == 200) coloured++;
    CHECK_EQ_INT(coloured, 5);
    cJSON *j = EditMesh_ToJSON(mesh);
    EditMesh *back = EditMesh_FromJSON(j, NULL, 0);
    CHECK(back && EditMesh_Equal(mesh, back));
    EditMesh_Free(back);
    cJSON_Delete(j);
    EditMesh_Free(mesh);
}

TEST(from_triangles) {
    // a cube as a model gives it: 12 triangles, 36 points, no sharing
    float p[6] = { 2, 2, 2, 0, 0, 0 };
    EditMesh *c = EditMesh_MakeShape("cube", p);
    EMBaked b;
    CHECK(EditMesh_Bake(c, &b));
    Vector3 tris[36];
    int n = 0;
    for (int k = 0; k < b.part_count; k++)
        for (int i = 0; i < b.parts[k].vertex_count && n < 36; i++, n++)
            tris[n] = (Vector3){ b.parts[k].positions[i * 3], b.parts[k].positions[i * 3 + 1], b.parts[k].positions[i * 3 + 2] };
    EditMesh_FreeBaked(&b);
    CHECK_EQ_INT(n, 36);
    EditMesh *mesh = EditMesh_FromTriangles(tris, 12, 0.001f);
    CHECK(mesh != NULL);
    if (mesh) {
        CHECK_EQ_INT(mesh->vert_count, 8);
        CHECK_EQ_INT(mesh->face_count, 6);                        // back to quads
        CHECK(closed(mesh));
        CHECK(fabs(volume(mesh) - 8.0) < 1e-3);
    }
    EditMesh_Free(mesh);
    EditMesh_Free(c);
    Vector3 flat[3] = { { 0, 0, 0 }, { 1, 0, 0 }, { 2, 0, 0 } };   // nothing but a line
    CHECK(EditMesh_FromTriangles(flat, 1, 0.001f) == NULL);
}

int main(void) {
    RUN(shapes_are_closed_and_face_out);
    RUN(bake_counts_and_normals);
    RUN(concave_faces_triangulate);
    RUN(files_round_trip);
    RUN(extrude_and_inset);
    RUN(bevel_edges);
    RUN(subdivide_weld_connect);
    RUN(delete_flip_detach_bridge);
    RUN(transform_and_rays);
    RUN(component_sync);
    RUN(live_meshes);
    RUN(outlines_and_cuts);
    RUN(face_uv_settings);
    RUN(face_colours);
    RUN(from_triangles);
    return TEST_RESULT();
}
