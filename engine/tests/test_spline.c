// Splines (spline.h) and the meshes built along them (splinemesh.h): the curve, following it,
// editing it, scripts, files, and every kind of mesh. Runs without a window.
#include "test.h"
#include "engine/spline.h"
#include "engine/splinemesh.h"
#include "engine/scene.h"
#include "engine/script.h"
#include "engine/physics.h"
#include "engine/terrain.h"
#include "engine/scene_render.h"
#include "cJSON.h"
#include <math.h>
#include <raymath.h>
#include <stdlib.h>
#include <string.h>

static CSpline make(const Vector3 *pts, int n, bool closed) {
    CSpline s;
    Reflect_SetDefaults(&CSplineType, &s);
    for (int i = 0; i < n; i++) SplineData_Insert(&s, i, pts[i]);
    s.closed = closed;
    return s;
}

static CSplineMesh mesh_of(SplineMeshKind kind) {
    CSplineMesh m;
    Reflect_SetDefaults(&CSplineMeshType, &m);
    m.kind = kind;
    return m;
}

// A straight run along -Z of 'len' metres through 3 points
static CSpline straight(float len) {
    Vector3 p[3] = { { 0, 0, 0 }, { 0, 0, -len / 2 }, { 0, 0, -len } };
    return make(p, 3, false);
}

TEST(registered_and_defaults) {
    World *world = World_Create();
    Scene_Register(world);
    CHECK(World_FindComponent(world, "Spline") != COMPONENT_NONE);
    CHECK(World_FindComponent(world, "SplineMesh") != COMPONENT_NONE);
    CHECK_EQ_INT(CSplineMeshType.field_count > 10, 1);
    World_Destroy(world);
}

TEST(curve_passes_through_its_points) {
    Vector3 p[4] = { { 0, 0, 0 }, { 10, 0, 0 }, { 10, 0, -10 }, { 0, 5, -10 } };
    CSpline s = make(p, 4, false);
    CHECK_EQ_INT(Spline_SegmentCount(&s), 3);
    for (int i = 0; i < 3; i++) {
        CHECK(Vector3Distance(Spline_Evaluate(&s, i, 0, NULL), p[i]) < 1e-4f);
        CHECK(Vector3Distance(Spline_Evaluate(&s, i, 1, NULL), p[i + 1]) < 1e-4f);
    }
    s.closed = true;
    CHECK_EQ_INT(Spline_SegmentCount(&s), 4);
    CHECK(Vector3Distance(Spline_Evaluate(&s, 3, 1, NULL), p[0]) < 1e-4f);     // the closing segment ends at the first point
}

TEST(automatic_handles_are_smooth_and_corners_are_not) {
    Vector3 p[3] = { { 0, 0, 0 }, { 10, 0, 0 }, { 10, 0, -10 } };
    CSpline s = make(p, 3, false);
    Vector3 a, b;
    Spline_Evaluate(&s, 0, 1, &a);
    Spline_Evaluate(&s, 1, 0, &b);
    CHECK(Vector3Length(Vector3Subtract(Vector3Normalize(a), Vector3Normalize(b))) < 1e-3f);   // same way in and out
    s.corner[1] = true;
    Spline_Evaluate(&s, 0, 1, &a);
    Spline_Evaluate(&s, 1, 0, &b);
    CHECK(Vector3DotProduct(Vector3Normalize(a), Vector3Normalize(b)) < 0.1f);                 // turns a right angle
    s.corner[1] = false;
    s.handles[1] = (Vector3){ 0, 3, 0 };                                                        // an own handle
    CHECK(Vector3Distance(Spline_Handle(&s, 1), (Vector3){ 0, 3, 0 }) < 1e-5f);
}

TEST(measured_line) {
    CSpline s = straight(20);
    SplineLine l;
    CHECK(SplineLine_Build(&l, &s, 0.25f));
    CHECK_NEAR(l.length, 20, 0.01);
    Vector3 pos, dir;
    SplineLine_At(&l, 5, &pos, &dir);
    CHECK_NEAR(pos.z, -5, 0.05);
    CHECK_NEAR(dir.z, -1, 1e-3);
    SplineLine_At(&l, -3, &pos, NULL);                      // clamped
    CHECK_NEAR(pos.z, 0, 1e-4);
    SplineLine_At(&l, 99, &pos, NULL);
    CHECK_NEAR(pos.z, -20, 1e-3);
    Vector3 at;
    float d = SplineLine_Closest(&l, (Vector3){ 3, 0, -8 }, &at);
    CHECK_NEAR(d, 8, 0.05);
    CHECK_NEAR(at.x, 0, 1e-3);
    CHECK_NEAR(l.at_point[1], 10, 0.05);
    SplineLine_Free(&l);

    Vector3 sq[4] = { { 0, 0, 0 }, { 10, 0, 0 }, { 10, 0, 10 }, { 0, 0, 10 } };
    CSpline c = make(sq, 4, true);
    for (int i = 0; i < 4; i++) c.corner[i] = true;
    CHECK(SplineLine_Build(&l, &c, 0.25f));
    CHECK_NEAR(l.length, 40, 0.05);
    CHECK(l.closed);
    SplineLine_At(&l, 41, &pos, NULL);                      // wraps: a metre past the start
    CHECK(Vector3Distance(pos, (Vector3){ 1, 0, 0 }) < 0.05f);
    SplineLine_Free(&l);
}

TEST(editing) {
    Vector3 p[3] = { { 0, 0, 0 }, { 10, 0, 0 }, { 20, 0, 0 } };
    CSpline s = make(p, 3, false);
    CHECK(SplineData_Insert(&s, 1, (Vector3){ 5, 0, 0 }));
    CHECK_EQ_INT(s.count, 4);
    CHECK_NEAR(s.points[1].x, 5, 1e-6);
    CHECK_NEAR(s.points[2].x, 10, 1e-6);
    CHECK(SplineData_Remove(&s, 1));
    CHECK_EQ_INT(s.count, 3);
    CHECK_NEAR(s.points[1].x, 10, 1e-6);
    CHECK(!SplineData_Remove(&s, 7));
    int at = SplineData_InsertNear(&s, (Vector3){ 15, 2, 1 });
    CHECK_EQ_INT(at, 2);                                    // between the 2nd and 3rd point
    CHECK_NEAR(s.points[2].x, 15, 0.2);
    SplineData_Reverse(&s);
    CHECK_NEAR(s.points[0].x, 20, 1e-6);
    CHECK_NEAR(s.points[s.count - 1].x, 0, 1e-6);
    CSpline full = make(p, 3, false);
    for (int i = 3; i < SPLINE_MAX_POINTS; i++) CHECK(SplineData_Insert(&full, i, (Vector3){ (float)i, 0, 0 }));
    CHECK(!SplineData_Insert(&full, 0, (Vector3){ 0 }));    // full
}

TEST(saved_short_and_loaded) {
    World *world = World_Create();
    SceneIds ids = Scene_Register(world);
    (void)ids;
    Entity e = Scene_Create(world, "wall", ENTITY_NULL);
    ComponentId sid = World_FindComponent(world, "Spline");
    CSpline *s = World_AddRaw(world, e, sid);
    Reflect_SetDefaults(&CSplineType, s);
    SplineData_Insert(s, 0, (Vector3){ 1, 2, 3 });
    SplineData_Insert(s, 1, (Vector3){ 4, 5, 6 });
    s->handles[1] = (Vector3){ 0, 0, 2 };
    s->corner[0] = true;
    cJSON *json = Scene_ToJSON(world, NULL, 0);
    char *text = Scene_Text(json);
    CHECK(text && strlen(text) < 2500);                      // 64-point arrays are written only as far as they are used
    CHECK(strstr(text, "\"count\": 2") != NULL || strstr(text, "\"count\":2") != NULL);
    World *back = World_Create();
    Scene_Register(back);
    CHECK_EQ_INT(Scene_FromJSON(back, json, ENTITY_NULL, NULL, 0), 1);
    ComponentId bid = World_FindComponent(back, "Spline");
    CHECK_EQ_INT(World_ComponentCount(back, bid), 1);
    for (Query q = World_Query(back, &bid, 1); Query_Next(&q);) {
        const CSpline *r = q.data[0];
        CHECK_EQ_INT(r->count, 2);
        CHECK_NEAR(r->points[1].z, 6, 1e-6);
        CHECK_NEAR(r->handles[1].z, 2, 1e-6);
        CHECK(r->corner[0] && !r->corner[1]);
        CHECK_NEAR(r->points[5].x, 0, 1e-9);
    }
    cJSON_free(text);
    cJSON_Delete(json);
    World_Destroy(back);
    World_Destroy(world);
}

TEST(scripts_follow_a_curve_in_the_world) {
    World *world = World_Create();
    Scene_Register(world);
    Entity e = Scene_Create(world, "road", ENTITY_NULL);
    CTransform *t = World_GetRaw(world, e, World_FindComponent(world, "Transform"));
    t->position = (Vector3){ 100, 0, 0 };
    t->scale = (Vector3){ 2, 2, 2 };
    CSpline *s = World_AddRaw(world, e, World_FindComponent(world, "Spline"));
    Reflect_SetDefaults(&CSplineType, s);
    SplineData_Insert(s, 0, (Vector3){ 0, 0, 0 });
    SplineData_Insert(s, 1, (Vector3){ 0, 0, -10 });
    Scene_UpdateTransforms(world);
    CHECK_EQ_INT(Spline_PointCount(world, e), 2);
    CHECK_NEAR(Spline_Length(world, e), 20, 0.05);          // twice as long: it is scaled
    Vector3 pos, dir;
    CHECK(Spline_PointAt(world, e, 5, &pos, &dir));
    CHECK_NEAR(pos.x, 100, 1e-3);
    CHECK_NEAR(pos.z, -5, 0.05);
    CHECK_NEAR(dir.z, -1, 1e-3);
    float d;
    CHECK(Spline_Closest(world, e, (Vector3){ 103, 0, -12 }, &d, &pos));
    CHECK_NEAR(d, 12, 0.1);
    CHECK(Spline_AddPoint(world, e, (Vector3){ 100, 0, -40 }));
    CHECK_EQ_INT(Spline_PointCount(world, e), 3);
    CHECK_NEAR(s->points[2].z, -20, 1e-4);                  // kept in the entity's own space
    CHECK(Spline_SetPoint(world, e, 2, (Vector3){ 110, 0, -10 }));
    CHECK_NEAR(Spline_Point(world, e, 2).x, 110, 1e-3);
    CHECK(Spline_Length(world, e) > 40);
    CHECK(!Spline_PointAt(world, ENTITY_NULL, 0, &pos, &dir));

    ScriptVMOptions o = { 16u << 20, 5000000 };
    ScriptVM *vm = ScriptVM_Create(world, &o);
    CHECK(ScriptVM_RunString(vm,
        "local e = world:spawn('r')\n"
        "world:add(e, 'Spline', {})\n"
        "Spline.AddPoint(e, vector3(0, 0, 0))\n"
        "Spline.AddPoint(e, vector3(0, 0, -30))\n"
        "assert(Spline.PointCount(e) == 2)\n"
        "assert(math.abs(Spline.Length(e) - 30) < 0.1)\n"
        "local ok, pos, dir = Spline.PointAt(e, 15)\n"
        "assert(ok and math.abs(pos.z + 15) < 0.1 and math.abs(dir.z + 1) < 0.01)\n"
        "local ok2, along, at = Spline.Closest(e, vector3(4, 0, -9))\n"
        "assert(ok2 and math.abs(along - 9) < 0.1)", "spline"));
    ScriptVM_Destroy(vm);
    World_Destroy(world);
}

// ---------- Meshes ----------

static int tri_count(const SplineGeo *g) { return g->triangle_count; }

// How many triangles face the way their own normals say (a mesh with flipped winding gets none)
static void winding(const SplineGeo *g, int *agree, int *total) {
    *agree = *total = 0;
    for (int p = 0; p < g->part_count; p++) {
        const SplineGeoPart *part = &g->parts[p];
        for (int t = 0; t < part->vertex_count / 3; t++) {
            const float *v = part->positions + 9 * t, *n = part->normals + 9 * t;
            Vector3 a = { v[0], v[1], v[2] }, b = { v[3], v[4], v[5] }, c = { v[6], v[7], v[8] };
            Vector3 face = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a));
            if (Vector3Length(face) < 1e-9f) continue;
            Vector3 avg = { n[0] + n[3] + n[6], n[1] + n[4] + n[7], n[2] + n[5] + n[8] };
            (*total)++;
            if (Vector3DotProduct(face, avg) > 0) (*agree)++;
        }
    }
}

static float ground_slope(float x, float z, void *user) { (void)z; (void)user; return 0.1f * x; }

TEST(ribbon) {
    CSpline s = straight(20);
    CSplineMesh m = mesh_of(SPLINE_MESH_RIBBON);
    m.width = 6;
    SplineGeo g;
    CHECK(SplineGeo_Build(&s, &m, NULL, &g));
    CHECK_EQ_INT(g.part_count, 1);
    CHECK(tri_count(&g) >= 40);
    CHECK_NEAR(g.bounds.min.x, -3, 1e-3);
    CHECK_NEAR(g.bounds.max.x, 3, 1e-3);
    CHECK_NEAR(g.bounds.min.y, 0, 1e-3);
    CHECK_NEAR(g.bounds.max.y, 0, 1e-3);
    CHECK_NEAR(g.bounds.min.z, -20, 1e-2);
    int agree, total;
    winding(&g, &agree, &total);
    CHECK(total > 0 && agree == total);                      // every triangle faces up
    CHECK_NEAR(g.parts[0].normals[1], 1, 1e-4);
    float vmax = 0;                                          // v runs along the curve: metres / uv_length
    for (int i = 0; i < g.parts[0].vertex_count; i++) vmax = fmaxf(vmax, g.parts[0].uvs[2 * i + 1]);
    CHECK_NEAR(vmax, 20 / m.uv_length, 0.01);
    SplineGeo_Free(&g);
}

TEST(ribbon_rides_the_ground) {
    Vector3 p[2] = { { 0, 50, 0 }, { 30, 50, 0 } };         // the curve itself is high up: the ground decides
    CSpline s = make(p, 2, false);
    CSplineMesh m = mesh_of(SPLINE_MESH_RIBBON);
    m.width = 4; m.drape = true; m.lift = 0.1f;
    SplineBuildContext ctx = { .to_world = MatrixIdentity(), .height = ground_slope };
    SplineGeo g;
    CHECK(SplineGeo_Build(&s, &m, &ctx, &g));
    float worst = 0;
    for (int i = 0; i < g.parts[0].vertex_count; i++) {
        const float *v = g.parts[0].positions + 3 * i;
        worst = fmaxf(worst, fabsf(v[1] - (0.1f * v[0] + 0.1f)));
    }
    CHECK(worst < 1e-3f);
    const float *n = g.parts[0].normals;                     // tilted with the slope: leaning back from +X
    CHECK(n[1] > 0.9f && n[0] < -0.05f);
    SplineGeo_Free(&g);
}

TEST(box_wall_with_caps) {
    CSpline s = straight(10);
    CSplineMesh m = mesh_of(SPLINE_MESH_BOX);
    m.width = 1; m.height = 3;
    SplineGeo g;
    CHECK(SplineGeo_Build(&s, &m, NULL, &g));
    CHECK_NEAR(g.bounds.min.y, 0, 1e-4);
    CHECK_NEAR(g.bounds.max.y, 3, 1e-4);
    CHECK_NEAR(g.bounds.max.x, 0.5, 1e-4);
    int agree, total;
    winding(&g, &agree, &total);
    CHECK(total > 0 && agree == total);
    int with_caps = tri_count(&g);
    SplineGeo_Free(&g);
    m.caps = false;
    CHECK(SplineGeo_Build(&s, &m, NULL, &g));
    CHECK_EQ_INT(with_caps - tri_count(&g), 8);              // a cap is 4 triangles
    SplineGeo_Free(&g);
}

TEST(pipe_is_round_and_closed_loops_have_no_ends) {
    CSpline s = straight(10);
    CSplineMesh m = mesh_of(SPLINE_MESH_PIPE);
    m.width = 2; m.sides = 16; m.offset = 0;
    SplineGeo g;
    CHECK(SplineGeo_Build(&s, &m, NULL, &g));
    float worst = 0;
    for (int i = 0; i < g.parts[0].vertex_count; i++) {
        const float *v = g.parts[0].positions + 3 * i;
        if (fabsf(v[2] + 5) > 4.9f) continue;                // not at the end caps' fans' centres
        worst = fmaxf(worst, fabsf(hypotf(v[0], v[1] - 1) - 1));
    }
    CHECK(worst < 1e-3f);                                    // every vertex is a radius from the pipe's axis
    int agree, total;
    winding(&g, &agree, &total);
    CHECK(total > 0 && agree == total);
    SplineGeo_Free(&g);

    Vector3 sq[4] = { { 0, 0, 0 }, { 10, 0, 0 }, { 10, 0, 10 }, { 0, 0, 10 } };
    CSpline c = make(sq, 4, true);
    SplineGeo ring_a, ring_b;
    m.caps = true;
    CHECK(SplineGeo_Build(&c, &m, NULL, &ring_a));
    m.caps = false;
    CHECK(SplineGeo_Build(&c, &m, NULL, &ring_b));
    CHECK_EQ_INT(tri_count(&ring_a), tri_count(&ring_b));    // a loop has nothing to cap
    SplineGeo_Free(&ring_a);
    SplineGeo_Free(&ring_b);
}

// A 2 x 1 x 0.2 block (a wall piece) running along X from 0 to 2
static float blk_pos[36 * 3], blk_nrm[36 * 3], blk_uv[36 * 2];
static SplinePiecePart blk_part;
static SplinePiece blk_piece;

static void make_block(float len) {
    static const float c[8][3] = { { 0, 0, -.1f }, { 1, 0, -.1f }, { 1, 1, -.1f }, { 0, 1, -.1f }, { 0, 0, .1f }, { 1, 0, .1f }, { 1, 1, .1f }, { 0, 1, .1f } };
    static const int faces[6][4] = { { 4, 5, 6, 7 }, { 1, 0, 3, 2 }, { 5, 1, 2, 6 }, { 0, 4, 7, 3 }, { 7, 6, 2, 3 }, { 0, 1, 5, 4 } };
    static const float fn[6][3] = { { 0, 0, 1 }, { 0, 0, -1 }, { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 } };
    int k = 0;
    for (int f = 0; f < 6; f++) {
        const int q[6] = { 0, 1, 2, 0, 2, 3 };
        for (int i = 0; i < 6; i++, k++) {
            const float *p = c[faces[f][q[i]]];
            blk_pos[3 * k] = p[0] * len; blk_pos[3 * k + 1] = p[1]; blk_pos[3 * k + 2] = p[2];
            memcpy(&blk_nrm[3 * k], fn[f], sizeof fn[f]);
            blk_uv[2 * k] = p[0]; blk_uv[2 * k + 1] = p[1];
        }
    }
    blk_part = (SplinePiecePart){ 0, 36, blk_pos, blk_nrm, blk_uv, NULL, 0 };
    blk_piece = (SplinePiece){ &blk_part, 1 };
}

TEST(bend_follows_the_curve) {
    make_block(2);
    CSpline s = straight(10);
    CSplineMesh m = mesh_of(SPLINE_MESH_BEND);
    SplineBuildContext ctx = { .piece = &blk_piece, .to_world = MatrixIdentity() };
    SplineGeo g;
    CHECK(SplineGeo_Build(&s, &m, &ctx, &g));
    CHECK_NEAR(g.bounds.min.z, -10, 0.02);                   // 5 copies end to end fill the curve
    CHECK_NEAR(g.bounds.max.z, 0, 0.02);
    CHECK_NEAR(g.bounds.max.y, 1, 1e-3);
    CHECK_NEAR(g.bounds.max.x, 0.1, 1e-3);
    int agree, total;
    winding(&g, &agree, &total);
    CHECK(total > 0 && agree == total);
    SplineGeo_Free(&g);

    Vector3 arc[3] = { { 0, 0, 0 }, { 10, 0, -10 }, { 20, 0, 0 } };   // an arch seen from above: the wall bends round it
    CSpline c = make(arc, 3, false);
    CHECK(SplineGeo_Build(&c, &m, &ctx, &g));
    float far = 0;
    for (int i = 0; i < g.parts[0].vertex_count; i++) {
        const float *v = g.parts[0].positions + 3 * i;
        far = fmaxf(far, fabsf(v[2]));
    }
    CHECK(far > 5);                                          // it went round the bend, not straight along X
    CHECK(g.bounds.max.x > 19 && g.bounds.max.x < 20.5f);
    SplineGeo_Free(&g);
}

TEST(bend_cuts_long_polygons_only_where_the_curve_turns) {
    make_block(8);                                           // a piece made of a few long polygons
    CSplineMesh m = mesh_of(SPLINE_MESH_BEND);
    SplineBuildContext ctx = { .piece = &blk_piece, .to_world = MatrixIdentity() };
    CSpline line = straight(24);
    SplineGeo flat, bent;
    CHECK(SplineGeo_Build(&line, &m, &ctx, &flat));
    CHECK_EQ_INT(tri_count(&flat), 3 * 12);                  // 3 copies, kept as they were modelled
    Vector3 arc[3] = { { 0, 0, 0 }, { 10, 0, -10 }, { 20, 0, 0 } };
    CSpline c = make(arc, 3, false);
    CHECK(SplineGeo_Build(&c, &m, &ctx, &bent));
    CHECK(tri_count(&bent) > 6 * 12);                        // cut so it can follow the turn
    SplineGeo finer;
    m.step = 0.3f;
    CHECK(SplineGeo_Build(&c, &m, &ctx, &finer));
    CHECK(tri_count(&finer) >= tri_count(&bent));            // 'step' is an upper limit on a cut
    SplineGeo_Free(&flat);
    SplineGeo_Free(&bent);
    SplineGeo_Free(&finer);
}

TEST(repeat_and_point_pieces) {
    make_block(1);
    CSpline s = straight(10);
    CSplineMesh m = mesh_of(SPLINE_MESH_REPEAT);
    m.spacing = 2;
    SplineBuildContext ctx = { .piece = &blk_piece, .to_world = MatrixIdentity() };
    SplineGeo g;
    CHECK(SplineGeo_Build(&s, &m, &ctx, &g));
    CHECK_EQ_INT(tri_count(&g), 12 * 6);                     // 5 gaps: 6 posts of 12 triangles
    CHECK_NEAR(g.bounds.min.z, -11, 0.02);                  // the block's length runs along the curve (-Z), starting at each post
    SplineGeo_Free(&g);

    m.kind = SPLINE_MESH_BOX;                                // towers at the 3 points as well
    m.point_scale = 2;
    ctx.point_piece = &blk_piece;
    CHECK(SplineGeo_Build(&s, &m, &ctx, &g));
    CSplineMesh plain = m;
    SplineGeo none;
    SplineBuildContext no_points = { .to_world = MatrixIdentity() };
    CHECK(SplineGeo_Build(&s, &plain, &no_points, &none));
    CHECK_EQ_INT(tri_count(&g) - tri_count(&none), 3 * 12);
    SplineGeo_Free(&g);
    SplineGeo_Free(&none);

    CSpline one = make(&(Vector3){ 1, 2, 3 }, 1, false);    // a single point: only its piece
    CHECK(SplineGeo_Build(&one, &m, &ctx, &g));
    CHECK_EQ_INT(tri_count(&g), 12);
    SplineGeo_Free(&g);
}

TEST(nothing_to_build_is_not_an_error) {
    CSpline empty = make(NULL, 0, false);
    CSplineMesh m = mesh_of(SPLINE_MESH_BOX);
    SplineGeo g;
    CHECK(SplineGeo_Build(&empty, &m, NULL, &g));
    CHECK_EQ_INT(g.part_count, 0);
    SplineGeo_Free(&g);
    CSpline s = straight(10);
    m.kind = SPLINE_MESH_BEND;                               // no piece given
    CHECK(SplineGeo_Build(&s, &m, NULL, &g));
    CHECK_EQ_INT(g.part_count, 0);
    SplineGeo_Free(&g);
}

TEST(settings_hash) {
    CSplineMesh a = mesh_of(SPLINE_MESH_BOX), b = a;
    b.built = 12345;
    CHECK_EQ_INT(SplineMesh_Hash(&a), SplineMesh_Hash(&b));  // 'built' is not a setting
    b.width = 9;
    CHECK(SplineMesh_Hash(&a) != SplineMesh_Hash(&b));
    CSpline s = straight(5), t = s;
    CHECK_EQ_INT(Spline_Hash(&s), Spline_Hash(&t));
    t.points[1].x += 0.5f;
    CHECK(Spline_Hash(&s) != Spline_Hash(&t));
}

TEST(without_a_gpu_nothing_is_generated) {
    World *world = World_Create();
    Scene_Register(world);
    Entity e = Scene_Create(world, "wall", ENTITY_NULL);
    CSpline *s = World_AddRaw(world, e, World_FindComponent(world, "Spline"));
    Reflect_SetDefaults(&CSplineType, s);
    SplineData_Insert(s, 0, (Vector3){ 0, 0, 0 });
    SplineData_Insert(s, 1, (Vector3){ 0, 0, -9 });
    CSplineMesh *m = World_AddRaw(world, e, World_FindComponent(world, "SplineMesh"));
    Reflect_SetDefaults(&CSplineMeshType, m);
    ModelCache *cache = ModelCache_Create("", false);
    CHECK_EQ_INT(SplineMeshes_Update(world, cache, NULL), 0);          // a cache with no GPU: left alone
    CHECK(!ModelCache_SetGenerated(cache, "gen:test", NULL));
    CHECK(ModelCache_Get(cache, "gen:test") == NULL);                  // and asking for one logs no missing file
    char path[64];
    SplineMesh_PathOf(world, e, path, sizeof path);
    CHECK(strncmp(path, "gen:spline/", 11) == 0);
    ModelCache_Destroy(cache);
    World_Destroy(world);
}

// ---- Physics against generated meshes: the triangles SplineGeo builds are what a Mesh collider reads
static Vector3 *phys_tris[2];
static int phys_count[2];
static bool geo_source(const char *path, const Vector3 **tris, int *count, void *user) {
    (void)user;
    int i = strcmp(path, "gen:wall") == 0 ? 0 : strcmp(path, "gen:road") == 0 ? 1 : -1;
    if (i < 0 || !phys_tris[i]) return false;
    *tris = phys_tris[i];
    *count = phys_count[i];
    return true;
}
static void keep_tris(int slot, const SplineGeo *g) {
    int n = 0;
    for (int i = 0; i < g->part_count; i++) n += g->parts[i].vertex_count;
    phys_tris[slot] = malloc(sizeof(Vector3) * (size_t)n);
    int k = 0;
    for (int i = 0; i < g->part_count; i++)
        for (int v = 0; v < g->parts[i].vertex_count; v++)
            phys_tris[slot][k++] = (Vector3){ g->parts[i].positions[v * 3], g->parts[i].positions[v * 3 + 1], g->parts[i].positions[v * 3 + 2] };
    phys_count[slot] = n / 3;
}

TEST(physics_sees_curved_wall_and_road) {
    Vector3 wp[3] = { { -10, 0, 0 }, { 0, 0, -6 }, { 10, 0, 0 } };      // an arch bulging to -Z
    CSpline ws = make(wp, 3, false);
    CSplineMesh wm = mesh_of(SPLINE_MESH_BOX);
    wm.width = 1; wm.height = 4; wm.caps = true;
    SplineBuildContext ctx = { .to_world = MatrixIdentity() };
    SplineGeo wg = { 0 };
    CHECK(SplineGeo_Build(&ws, &wm, &ctx, &wg));
    keep_tris(0, &wg);
    CHECK(phys_count[0] > 0);
    Vector3 rp[3] = { { -10, 0, 20 }, { 0, 0, 20 }, { 10, 0, 20 } };
    CSpline rs = make(rp, 3, false);
    CSplineMesh rm = mesh_of(SPLINE_MESH_RIBBON);
    rm.width = 4;
    SplineGeo rg = { 0 };
    CHECK(SplineGeo_Build(&rs, &rm, &ctx, &rg));
    keep_tris(1, &rg);

    World *world = World_Create();
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    Physics_SetMeshSource(physics, geo_source, NULL);
    const char *names[2] = { "gen:wall", "gen:road" };
    Entity es[2];
    for (int i = 0; i < 2; i++) {
        es[i] = Scene_Create(world, "g", ENTITY_NULL);
        CCollider *c = World_AddRaw(world, es[i], ids.collider);
        *c = (CCollider){ .shape = PHYS_SHAPE_MESH, .layer = 1, .mask = PHYS_LAYER_ALL };
        strcpy(c->mesh, names[i]);
    }
    Entity ball = Scene_Create(world, "ball", ENTITY_NULL);
    CTransform *bt = World_Get(world, ball, CTransform, World_FindComponent(world, "Transform"));
    bt->position = (Vector3){ 0, 3, 20 };
    CCollider *bc = World_AddRaw(world, ball, ids.collider);
    *bc = (CCollider){ .shape = PHYS_SHAPE_SPHERE, .radius = 0.5f, .layer = 1, .mask = PHYS_LAYER_ALL };
    CRigidBody *rb = World_AddRaw(world, ball, ids.rigid_body);
    *rb = (CRigidBody){ .mass = 1, .friction = 0.6f, .gravity_scale = 1, .linear_damping = 0.05f, .angular_damping = 0.1f };
    Scene_UpdateTransforms(world);
    Physics_Sync(physics);
    PhysicsHit h;
    // a ray from the middle of the arch (inside the bend) towards -Z hits the wall's inner face, a bit before z=-6
    CHECK(Physics_Raycast(physics, (Vector3){ 0, 2, 0 }, (Vector3){ 0, 0, -1 }, 50, NULL, &h));
    CHECK(h.entity == es[0]);
    CHECK(h.point.z < -4.9f && h.point.z > -6.1f);
    // a ray along the wall's tip at x=-10 (it ends there) goes through the gap beside it
    CHECK(!Physics_Raycast(physics, (Vector3){ 0, 2, 0 }, (Vector3){ 0, 0, 1 }, 50, NULL, &h) || h.entity != es[0]);
    // the ball lands on the road ribbon and stays on it
    for (int i = 0; i < 240; i++) Physics_Simulate(physics, 1.0f / 60);
    CTransform *bt2 = World_Get(world, ball, CTransform, World_FindComponent(world, "Transform"));
    CHECK_NEAR(bt2->position.y, 0.5f, 0.1);
    CHECK_NEAR(bt2->position.z, 20, 1.0);
    Physics_Destroy(physics);
    World_Destroy(world);
    SplineGeo_Free(&wg);
    SplineGeo_Free(&rg);
    free(phys_tris[0]); free(phys_tris[1]);
}

TEST(road_levels_uneven_ground_along_a_curve) {
    Terrain *t = Terrain_Create(96, 1.0f);
    Terrain_Raise(t, 20, 20, 12, 6);                       // hills and a crater around the route
    Terrain_Raise(t, 45, 30, 10, -4);
    Terrain_Raise(t, 30, 45, 9, 5);
    Vector3 p[4] = { { 8, 2, 10 }, { 30, 3, 25 }, { 50, 4, 45 }, { 70, 2, 70 } };
    CSpline s = make(p, 4, false);
    SplineLine line;
    CHECK(SplineLine_Build(&line, &s, 0.5f));
    TerrainRoad r = { 4, 3, 1, true };
    Terrain_BeginEdit(t);
    Terrain_ApplyRoad(t, line.pos, line.n, &r);
    TerrainUndo *u = Terrain_EndEdit(t);
    CHECK(u != NULL);
    float worst = 0;
    for (int i = 0; i < line.n; i += 3) {
        float d = fabsf(Terrain_HeightAt(t, line.pos[i].x, line.pos[i].z) - line.pos[i].y);
        if (d > worst) worst = d;
    }
    CHECK(worst < 0.2f);                                   // the surface follows the curve's heights
    // across the road (right of the direction) the ground is level over the width, then eases into the hills
    int mid = line.n / 2;
    Vector3 right, up;
    Spline_Frame(line.dir[mid], &right, &up);
    float c = Terrain_HeightAt(t, line.pos[mid].x, line.pos[mid].z);
    float side = Terrain_HeightAt(t, line.pos[mid].x + right.x * 1.5f, line.pos[mid].z + right.z * 1.5f);
    CHECK(fabsf(c - side) < 0.35f);
    SplineLine_Free(&line);
    Terrain_FreeUndo(u);
    Terrain_Free(t);
}

int main(void) {
    RUN(registered_and_defaults);
    RUN(curve_passes_through_its_points);
    RUN(automatic_handles_are_smooth_and_corners_are_not);
    RUN(measured_line);
    RUN(editing);
    RUN(saved_short_and_loaded);
    RUN(scripts_follow_a_curve_in_the_world);
    RUN(ribbon);
    RUN(ribbon_rides_the_ground);
    RUN(box_wall_with_caps);
    RUN(pipe_is_round_and_closed_loops_have_no_ends);
    RUN(bend_follows_the_curve);
    RUN(bend_cuts_long_polygons_only_where_the_curve_turns);
    RUN(repeat_and_point_pieces);
    RUN(nothing_to_build_is_not_an_error);
    RUN(settings_hash);
    RUN(without_a_gpu_nothing_is_generated);
    RUN(physics_sees_curved_wall_and_road);
    RUN(road_levels_uneven_ground_along_a_curve);
    return TEST_RESULT();
}
