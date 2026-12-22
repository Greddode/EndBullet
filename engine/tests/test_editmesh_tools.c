// Editable meshes: vertex colours, booleans, sculpt brushes and the UV tools
#include "test.h"
#include "engine/editmesh.h"
#include "cJSON.h"
#include <raymath.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static double volume(const EditMesh *mesh) {
    double v = 0;
    for (int f = 0; f < mesh->face_count; f++) {
        int tris[3 * 256];
        int t = EditMesh_TriangulateFace(mesh, f, tris, 256);
        for (int k = 0; k < t; k++) {
            Vector3 a = mesh->verts[EditMesh_FaceVertex(mesh, f, tris[k * 3])];
            Vector3 b = mesh->verts[EditMesh_FaceVertex(mesh, f, tris[k * 3 + 1])];
            Vector3 c = mesh->verts[EditMesh_FaceVertex(mesh, f, tris[k * 3 + 2])];
            v += Vector3DotProduct(a, Vector3CrossProduct(b, c));
        }
    }
    return v / 6.0;
}

// Every directed edge once and its reverse once: joined up, no cracks
static bool closed(const EditMesh *mesh) {
    int bad = 0;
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
            if (same != 1 || rev != 1) bad++;
        }
    if (bad) printf("    %d edges not shared by exactly two faces\n", bad);
    return bad == 0;
}

static EditMesh *cube(float size) {
    float p[6] = { size, size, size, 0, 0, 0 };
    return EditMesh_MakeShape("cube", p);
}

TEST(vertex_colours) {
    EditMesh *mesh = cube(2);
    CHECK(!mesh->colors);
    CHECK(!EditMesh_HasVertexColors(mesh));
    Color red = { 250, 10, 10, 255 };
    CHECK(EditMesh_SetVertexColor(mesh, 0, red));
    CHECK(!EditMesh_SetVertexColor(mesh, 0, red));
    CHECK(EditMesh_HasVertexColors(mesh));
    CHECK(EditMesh_VertexColor(mesh, 1).g == 255);
    // the bake multiplies face and vertex colours
    int f0 = 0;
    EditMesh_SetFaceColor(mesh, &f0, 1, (Color){ 128, 128, 128, 255 });
    EMBaked b;
    CHECK(EditMesh_Bake(mesh, &b));
    int reddish = 0, grey = 0;
    for (int k = 0; k < b.part_count; k++)
        for (int i = 0; i < b.parts[k].vertex_count; i++) {
            const unsigned char *c = &b.parts[k].colors[i * 4];
            if (c[0] == 125 && c[1] == 5) reddish++;               // 128 * 250 / 255, 128 * 10 / 255
            if (c[0] == 128 && c[1] == 128) grey++;
            if (c[0] == 250 && c[1] == 10) reddish++;
        }
    CHECK(reddish >= 3);
    CHECK(grey >= 1);
    EditMesh_FreeBaked(&b);
    // files keep them
    cJSON *j = EditMesh_ToJSON(mesh);
    CHECK(cJSON_GetObjectItem(j, "colors") != NULL);
    EditMesh *back = EditMesh_FromJSON(j, NULL, 0);
    CHECK(back && EditMesh_Equal(mesh, back));
    CHECK(back && EditMesh_VertexColor(back, 0).r == 250);
    EditMesh_Free(back);
    cJSON_Delete(j);
    // copies, and operations that make vertices from others
    EditMesh *c = EditMesh_Copy(mesh);
    CHECK(c && EditMesh_Equal(mesh, c));
    EditMesh_Free(c);
    int all[6] = { 0, 1, 2, 3, 4, 5 };
    CHECK(EditMesh_SubdivideFaces(mesh, all, 6));
    int painted = 0;
    for (int v = 0; v < mesh->vert_count; v++) if (EditMesh_VertexColor(mesh, v).g < 255) painted++;
    CHECK(painted >= 4);                                        // the corner and the midpoints next to it
    EditMesh_ClearVertexColors(mesh);
    CHECK(!EditMesh_HasVertexColors(mesh));
    // a mesh without colours has no "colors" in its file
    j = EditMesh_ToJSON(mesh);
    CHECK(cJSON_GetObjectItem(j, "colors") == NULL);
    cJSON_Delete(j);
    EditMesh_Free(mesh);
}

TEST(booleans_of_cubes) {
    EditMesh *a = cube(2), *b = cube(2);                        // 2 m cubes, y 0..2
    Matrix move = MatrixTranslate(1, 1, 1);                     // overlap: 1 x 1 x 1
    CHECK_NEAR(volume(a), 8.0, 1e-4);
    EditMesh *u = EditMesh_Boolean(a, b, move, EDITMESH_UNION);
    EditMesh *s = EditMesh_Boolean(a, b, move, EDITMESH_SUBTRACT);
    EditMesh *i = EditMesh_Boolean(a, b, move, EDITMESH_INTERSECT);
    CHECK(u && s && i);
    if (u && s && i) {
        CHECK_NEAR(volume(u), 15.0, 1e-3);
        CHECK_NEAR(volume(s), 7.0, 1e-3);
        CHECK_NEAR(volume(i), 1.0, 1e-3);
        CHECK(closed(u));
        CHECK(closed(s));
        CHECK(closed(i));
        char why[128];
        CHECK(EditMesh_Validate(u, why, sizeof why));
        CHECK(EditMesh_Validate(s, why, sizeof why));
        // pieces of one face are joined: the intersection is a cube again
        CHECK_EQ_INT(i->face_count, 6);
        BoundingBox bb = EditMesh_Bounds(i);
        CHECK_NEAR(bb.min.x, 0, 1e-4); CHECK_NEAR(bb.max.y, 2, 1e-4); CHECK_NEAR(bb.min.y, 1, 1e-4);
        CHECK(u->face_count < 40);
    }
    EditMesh_Free(u); EditMesh_Free(s); EditMesh_Free(i);
    // apart: union keeps both, intersect is empty, subtract changes nothing
    Matrix far = MatrixTranslate(10, 0, 0);
    u = EditMesh_Boolean(a, b, far, EDITMESH_UNION);
    i = EditMesh_Boolean(a, b, far, EDITMESH_INTERSECT);
    s = EditMesh_Boolean(a, b, far, EDITMESH_SUBTRACT);
    CHECK(u && i && s);
    if (u && i && s) {
        CHECK_NEAR(volume(u), 16.0, 1e-3);
        CHECK_EQ_INT(i->face_count, 0);
        CHECK_NEAR(volume(s), 8.0, 1e-3);
    }
    EditMesh_Free(u); EditMesh_Free(s); EditMesh_Free(i);
    // a hole right through (b taller than a, thinner): 8 - 0.5 * 0.5 * 2
    Matrix thin = MatrixMultiply(MatrixScale(0.25f, 2, 0.25f), MatrixTranslate(0, -1, 0));
    s = EditMesh_Boolean(a, b, thin, EDITMESH_SUBTRACT);
    CHECK(s != NULL);
    if (s) CHECK_NEAR(volume(s), 8.0 - 0.25 * 2, 1e-3);
    EditMesh_Free(s);
    // faces keep their settings: the cut faces of a subtract come from b
    int top = 5;
    EditMesh_SetFaceMaterial(b, &top, 1, 0);
    for (int f = 0; f < b->face_count; f++) { int one = f; EditMesh_SetFaceMaterial(b, &one, 1, 2); }
    s = EditMesh_Boolean(a, b, move, EDITMESH_SUBTRACT);
    int from_b = 0;
    for (int f = 0; s && f < s->face_count; f++) if (s->faces[f].material == 2) from_b++;
    CHECK(from_b >= 3);                                         // the notch's three inner sides
    EditMesh_Free(s);
    EditMesh_Free(a);
    EditMesh_Free(b);
}

TEST(booleans_of_round_shapes) {
    EditMesh *a = cube(2);
    EditMesh *sp = EditMesh_MakeShape("sphere", NULL);
    CHECK(sp != NULL);
    if (!sp) { EditMesh_Free(a); return; }
    double vs = volume(sp);
    BoundingBox sb = EditMesh_Bounds(sp);
    // the sphere well inside the cube: subtract leaves a hollow, intersect the sphere
    Vector3 mid = Vector3Scale(Vector3Add(sb.min, sb.max), 0.5f);
    float r = (sb.max.x - sb.min.x) * 0.5f;
    float k = 0.8f / r;                                         // 0.8 m radius
    Matrix inside = MatrixMultiply(MatrixMultiply(MatrixTranslate(-mid.x, -mid.y, -mid.z), MatrixScale(k, k, k)), MatrixTranslate(0, 1, 0));
    double vk = vs * k * k * k;
    EditMesh *s = EditMesh_Boolean(a, sp, inside, EDITMESH_SUBTRACT);
    EditMesh *i = EditMesh_Boolean(a, sp, inside, EDITMESH_INTERSECT);
    EditMesh *u = EditMesh_Boolean(a, sp, inside, EDITMESH_UNION);
    CHECK(s && i && u);
    if (s && i && u) {
        CHECK_NEAR(volume(s), 8.0 - vk, 1e-3);
        CHECK_NEAR(volume(i), vk, 1e-3);
        CHECK_NEAR(volume(u), 8.0, 1e-3);
        CHECK(closed(s));
    }
    EditMesh_Free(s); EditMesh_Free(i); EditMesh_Free(u);
    // half out of the top face: volumes add up
    Matrix half = MatrixMultiply(MatrixMultiply(MatrixTranslate(-mid.x, -mid.y, -mid.z), MatrixScale(k, k, k)), MatrixTranslate(0, 2, 0));
    s = EditMesh_Boolean(a, sp, half, EDITMESH_SUBTRACT);
    i = EditMesh_Boolean(a, sp, half, EDITMESH_INTERSECT);
    u = EditMesh_Boolean(a, sp, half, EDITMESH_UNION);
    CHECK(s && i && u);
    if (s && i && u) {
        CHECK_NEAR(volume(s) + volume(i), 8.0, 1e-3);
        CHECK_NEAR(volume(u) + volume(i), 8.0 + vk, 1e-3);
        CHECK(volume(i) > vk * 0.3 && volume(i) < vk * 0.7);
        CHECK(closed(s));
        CHECK(closed(u));
        CHECK(closed(i));
    }
    EditMesh_Free(s); EditMesh_Free(i); EditMesh_Free(u);
    // a mirrored b still counts as a solid
    Matrix mirror = MatrixMultiply(MatrixScale(-1, 1, 1), MatrixTranslate(1, 1, 1));
    EditMesh *b = cube(2);
    i = EditMesh_Boolean(a, b, mirror, EDITMESH_INTERSECT);
    CHECK(i && fabs(volume(i) - 1.0) < 1e-3);
    EditMesh_Free(i);
    EditMesh_Free(b);
    EditMesh_Free(sp);
    EditMesh_Free(a);
}

TEST(sculpt_brushes) {
    float p[6] = { 4, 4, 16, 16, 0, 0 };
    EditMesh *mesh = EditMesh_MakeShape("plane", p);
    CHECK(mesh != NULL);
    if (!mesh) return;
    int centre = -1;
    for (int v = 0; v < mesh->vert_count; v++) if (Vector3Length(mesh->verts[v]) < 1e-4f) centre = v;
    CHECK(centre >= 0);
    EditMeshBrush b = { EDITMESH_BRUSH_RAISE, { 0, 0, 0 }, { 0, 1, 0 }, 1.0f, 0.2f, 0.5f, { 0 } };
    int n = EditMesh_Brush(mesh, &b);
    CHECK(n > 4);
    CHECK_NEAR(mesh->verts[centre].y, 0.2, 1e-4);                 // full strength at the centre
    float far_y = 0;
    for (int v = 0; v < mesh->vert_count; v++) if (Vector3Length((Vector3){ mesh->verts[v].x, 0, mesh->verts[v].z }) > 1.01f) far_y = fmaxf(far_y, fabsf(mesh->verts[v].y));
    CHECK(far_y == 0);                                          // nothing outside the radius
    b.mode = EDITMESH_BRUSH_LOWER;
    EditMesh_Brush(mesh, &b);
    CHECK_NEAR(mesh->verts[centre].y, 0.0, 1e-4);
    // smooth pulls a spike back toward its neighbours
    mesh->verts[centre].y = 1;
    b.mode = EDITMESH_BRUSH_SMOOTH; b.strength = 1; b.radius = 0.1f; b.hardness = 1; b.center = mesh->verts[centre];
    EditMesh_Brush(mesh, &b);
    CHECK(mesh->verts[centre].y < 0.05f);
    // flatten toward the plane y = 0.5
    for (int v = 0; v < mesh->vert_count; v++) mesh->verts[v].y = 0;
    b.mode = EDITMESH_BRUSH_FLATTEN; b.center = (Vector3){ 0, 0.5f, 0 }; b.radius = 2; b.strength = 1;
    EditMesh_Brush(mesh, &b);
    CHECK_NEAR(mesh->verts[centre].y, 0.5, 1e-4);
    // pinch moves along the surface only
    b.mode = EDITMESH_BRUSH_PINCH; b.center = (Vector3){ 0, 0, 0 }; b.radius = 1; b.strength = 1; b.hardness = 0;
    float before = mesh->verts[centre + 1].x;
    EditMesh_Brush(mesh, &b);
    CHECK(fabsf(mesh->verts[centre + 1].x) <= fabsf(before));
    CHECK_NEAR(mesh->verts[centre].y, 0.5, 1e-4);
    // paint
    b.mode = EDITMESH_BRUSH_PAINT; b.color = (Color){ 0, 0, 255, 255 }; b.strength = 1; b.hardness = 1; b.center = mesh->verts[centre];
    CHECK(EditMesh_Brush(mesh, &b) > 0);
    CHECK(EditMesh_VertexColor(mesh, centre).b == 255 && EditMesh_VertexColor(mesh, centre).r == 0);
    CHECK(EditMesh_BrushFalloff(0.5f, 1, 0.5f) == 1);
    CHECK(EditMesh_BrushFalloff(1.0f, 1, 0.5f) == 0);
    CHECK(EditMesh_BrushFalloff(0.75f, 1, 0.5f) > 0.4f && EditMesh_BrushFalloff(0.75f, 1, 0.5f) < 0.6f);
    EditMesh_Free(mesh);
}

TEST(uv_tools) {
    EditMesh *mesh = cube(2);
    int top = -1;
    for (int f = 0; f < mesh->face_count; f++) if (EditMesh_FaceNormal(mesh, f).y > 0.9f) top = f;
    CHECK(top >= 0);
    Vector2 before = EditMesh_CornerUV(mesh, top, 0);
    CHECK(EditMesh_MakeOwnUVs(mesh, &top, 1));
    CHECK(mesh->faces[top].own_uvs);
    Vector2 now = EditMesh_CornerUV(mesh, top, 0);
    CHECK_NEAR(before.x, now.x, 1e-5); CHECK_NEAR(before.y, now.y, 1e-5);   // looks the same
    CHECK(!EditMesh_MakeOwnUVs(mesh, &top, 1));
    CHECK(EditMesh_FitUVs(mesh, &top, 1));
    for (int c = 0; c < 4; c++) {
        Vector2 u = EditMesh_CornerUV(mesh, top, c);
        CHECK(u.x > -1e-5f && u.x < 1 + 1e-5f && u.y > -1e-5f && u.y < 1 + 1e-5f);
    }
    // rotate a quarter turn round the middle: the corners trade places
    Vector2 c0 = EditMesh_CornerUV(mesh, top, 0);
    CHECK(EditMesh_TransformUVs(mesh, &top, 1, (Vector2){ 0.5f, 0.5f }, 90, (Vector2){ 1, 1 }, (Vector2){ 0, 0 }));
    Vector2 r0 = EditMesh_CornerUV(mesh, top, 0);
    CHECK_NEAR(r0.x, 0.5f - (c0.y - 0.5f), 1e-4);
    CHECK_NEAR(r0.y, 0.5f + (c0.x - 0.5f), 1e-4);
    CHECK(EditMesh_SetCornerUV(mesh, top, 1, (Vector2){ 3, 4 }));
    CHECK(EditMesh_CornerUV(mesh, top, 1).x == 3);
    // own UVs are saved and baked
    cJSON *j = EditMesh_ToJSON(mesh);
    EditMesh *back = EditMesh_FromJSON(j, NULL, 0);
    CHECK(back && EditMesh_Equal(mesh, back));
    EditMesh_Free(back);
    cJSON_Delete(j);
    // unwrapping the whole cube
    int all[6] = { 0, 1, 2, 3, 4, 5 };
    CHECK(EditMesh_UnwrapFaces(mesh, all, 6, EDITMESH_UNWRAP_BOX));
    for (int f = 0; f < 6; f++) {
        CHECK(mesh->faces[f].own_uvs);
        for (int c = 0; c < 4; c++) {
            Vector2 u = EditMesh_CornerUV(mesh, f, c);
            CHECK(u.x > -1e-5f && u.x < 1 + 1e-5f && u.y > -1e-5f && u.y < 1 + 1e-5f);
        }
    }
    int two[2] = { 0, 1 };
    CHECK(EditMesh_UnwrapFaces(mesh, two, 2, EDITMESH_UNWRAP_PLANAR));
    // back to the projection
    CHECK(EditMesh_SetFaceUV(mesh, &top, 1, NULL));
    CHECK(!mesh->faces[top].own_uvs);
    EditMesh_Free(mesh);
}

int main(void) {
    RUN(vertex_colours);
    RUN(booleans_of_cubes);
    RUN(booleans_of_round_shapes);
    RUN(sculpt_brushes);
    RUN(uv_tools);
    return TEST_RESULT();
}
