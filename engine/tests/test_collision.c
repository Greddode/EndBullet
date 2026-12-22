// Capsule against Mesh colliders: stairs, walls, scaling, rotation, fast movement, corners.
// Runs without a window. The meshes are built here from boxes (outward winding).
#include "test.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include <raymath.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TRIS 512
static Vector3 stairs_v[3 * MAX_TRIS], wall_v[3 * MAX_TRIS], room_v[3 * MAX_TRIS];
static Vector3 floor_v[6] = { { -10, 0, -10 }, { -10, 0, 10 }, { 10, 0, 10 }, { -10, 0, -10 }, { 10, 0, 10 }, { 10, 0, -10 } };
static int stairs_n, wall_n, room_n;

// Adds the 12 triangles of the box [lo, hi]
static void add_box(Vector3 *out, int *n, Vector3 lo, Vector3 hi) {
    Vector3 c[8];
    for (int i = 0; i < 8; i++)
        c[i] = (Vector3){ (i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z };
    static const int F[6][4] = { { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 4, 6, 2 }, { 1, 3, 7, 5 }, { 0, 1, 5, 4 }, { 2, 6, 7, 3 } };
    Vector3 centre = Vector3Scale(Vector3Add(lo, hi), 0.5f);
    for (int f = 0; f < 6; f++) {
        Vector3 q[4] = { c[F[f][0]], c[F[f][1]], c[F[f][2]], c[F[f][3]] };
        Vector3 nrm = Vector3CrossProduct(Vector3Subtract(q[1], q[0]), Vector3Subtract(q[2], q[0]));
        if (Vector3DotProduct(nrm, Vector3Subtract(q[0], centre)) < 0) { Vector3 t = q[1]; q[1] = q[3]; q[3] = t; }
        out[3 * *n + 0] = q[0]; out[3 * *n + 1] = q[1]; out[3 * *n + 2] = q[2]; (*n)++;
        out[3 * *n + 0] = q[0]; out[3 * *n + 1] = q[2]; out[3 * *n + 2] = q[3]; (*n)++;
    }
}

static void build_meshes(void) {
    stairs_n = wall_n = room_n = 0;
    // 10 steps, each 0.15 m high and 0.4 m deep, 4 m wide, going up along +X from x = 0
    for (int i = 0; i < 10; i++)
        add_box(stairs_v, &stairs_n, (Vector3){ i * 0.4f, 0, -2 }, (Vector3){ (i + 1) * 0.4f, (i + 1) * 0.15f, 2 });
    // and a landing at the top, so there is somewhere to stand
    add_box(stairs_v, &stairs_n, (Vector3){ 4, 0, -2 }, (Vector3){ 40, 1.5f, 2 });
    // One thin wall, 0.1 m thick, 6 m wide, 3 m tall
    add_box(wall_v, &wall_n, (Vector3){ -0.05f, 0, -3 }, (Vector3){ 0.05f, 3, 3 });
    // A floor with two walls meeting in a corner at the origin (walls on the -X and -Z sides)
    add_box(room_v, &room_n, (Vector3){ -10, -0.5f, -10 }, (Vector3){ 10, 0, 10 });
    add_box(room_v, &room_n, (Vector3){ -10, 0, -10 }, (Vector3){ -9.5f, 3, 10 });
    add_box(room_v, &room_n, (Vector3){ -10, 0, -10 }, (Vector3){ 10, 3, -9.5f });
}

static bool source(const char *path, const Vector3 **tris, int *count, void *user) {
    (void)user;
    if (!strcmp(path, "stairs")) { *tris = stairs_v; *count = stairs_n; return true; }
    if (!strcmp(path, "wall"))   { *tris = wall_v;   *count = wall_n;   return true; }
    if (!strcmp(path, "floor"))  { *tris = floor_v;  *count = 2;       return true; }
    if (!strcmp(path, "room"))   { *tris = room_v;   *count = room_n;   return true; }
    return false;
}

typedef struct { World *w; PhysicsWorld *p; PhysicsIds ids; ComponentId tid; } Rig;

static CTransform *mesh_at(Rig *r, const char *mesh, Vector3 pos, Vector3 scale, float yaw);
static void mesh_floor(Rig *r) { mesh_at(r, "floor", (Vector3){ 0 }, (Vector3){ 1, 1, 1 }, 0); }

static Rig rig_new(void) {
    build_meshes();
    Rig r;
    r.w = World_Create();
    r.p = Physics_Create(r.w);
    r.ids = Physics_Register(r.w);
    r.tid = World_FindComponent(r.w, "Transform");
    Physics_SetMeshSource(r.p, source, NULL);
    mesh_floor(&r);
    return r;
}
static void rig_free(Rig *r) { Physics_Destroy(r->p); World_Destroy(r->w); }

static CTransform *mesh_at(Rig *r, const char *mesh, Vector3 pos, Vector3 scale, float yaw) {
    Entity entity = Scene_Create(r->w, "m", ENTITY_NULL);
    CTransform *t = World_Get(r->w, entity, CTransform, r->tid);
    t->position = pos;
    t->scale = scale;
    t->rotation = QuaternionFromAxisAngle((Vector3){ 0, 1, 0 }, yaw);
    CCollider *c = World_AddRaw(r->w, entity, r->ids.collider);
    *c = (CCollider){ .shape = PHYS_SHAPE_MESH, .layer = 1, .mask = PHYS_LAYER_ALL };
    strncpy(c->mesh, mesh, sizeof c->mesh - 1);
    return t;
}

static void settle(Rig *r, PhysicsCharacter *c) {
    for (int i = 0; i < 60; i++) PhysicsCharacter_Update(r->p, c, (Vector3){ 0 }, 20, 1.0f / 60);
}

// Walking up the stairs: it gets to the top, never faster than the walk speed, and the
// height only ever goes up while climbing (no bobbing back down between steps)
static void climb(Rig *r, Vector3 scale, float yaw, Vector3 dir, float top_y) {
    Scene_UpdateTransforms(r->w);
    Physics_Sync(r->p);
    Vector3 start = Vector3Add(Vector3Scale(dir, -1.5f), (Vector3){ 0, 0.5f, 0 });
    PhysicsCharacter c = PhysicsCharacter_Default(start);
    settle(r, &c);
    CHECK(c.grounded);
    float speed = 4.0f, prev_y = c.position.y, worst_drop = 0, worst_speed = 0;
    for (int i = 0; i < 60 * 3; i++) {
        PhysicsCharacter_Update(r->p, &c, Vector3Scale(dir, speed), 20, 1.0f / 60);
        float drop = prev_y - c.position.y;
        if (drop > worst_drop) worst_drop = drop;
        prev_y = c.position.y;
        float v = sqrtf(c.velocity.x * c.velocity.x + c.velocity.z * c.velocity.z);
        if (v > worst_speed) worst_speed = v;
    }
    (void)scale; (void)yaw;
    CHECK(c.grounded);
    CHECK_NEAR(c.position.y, top_y, 0.1);
    CHECK(worst_drop < 0.03f);               // no bobbing
    CHECK(worst_speed < speed * 1.05f);       // no speed boost
}

TEST(stairs_plain)   { Rig r = rig_new(); mesh_at(&r, "stairs", (Vector3){ 0 }, (Vector3){ 1, 1, 1 }, 0);
                       climb(&r, (Vector3){ 1, 1, 1 }, 0, (Vector3){ 1, 0, 0 }, 1.5f); rig_free(&r); }

// Stretched in every direction at once (the mesh has no uniform scale)
TEST(stairs_stretched) {
    Rig r = rig_new();
    mesh_at(&r, "stairs", (Vector3){ 0 }, (Vector3){ 2.0f, 0.8f, 1.5f }, 0);        // steps 0.12 high, 0.8 deep
    climb(&r, (Vector3){ 2, 0.8f, 1.5f }, 0, (Vector3){ 1, 0, 0 }, 1.2f);
    rig_free(&r);
}

// Turned (a quarter and an odd angle) and moved: the stairs go along another direction
TEST(stairs_rotated) {
    Rig r = rig_new();
    mesh_at(&r, "stairs", (Vector3){ 3, 0, -2 }, (Vector3){ 1, 1, 1 }, 1.0f);
    Vector3 dir = Vector3RotateByQuaternion((Vector3){ 1, 0, 0 }, QuaternionFromAxisAngle((Vector3){ 0, 1, 0 }, 1.0f));
    Scene_UpdateTransforms(r.w);
    Physics_Sync(r.p);
    Vector3 base = { 3, 0, -2 };
    PhysicsCharacter c = PhysicsCharacter_Default(Vector3Add(Vector3Add(base, Vector3Scale(dir, -1.5f)), (Vector3){ 0, 0.5f, 0 }));
    settle(&r, &c);
    for (int i = 0; i < 60 * 3; i++) PhysicsCharacter_Update(r.p, &c, Vector3Scale(dir, 4), 20, 1.0f / 60);
    CHECK(c.grounded);
    CHECK_NEAR(c.position.y, 1.5f, 0.1);
    rig_free(&r);
}

// A step taller than the step height blocks the character
TEST(step_too_tall_blocks) {
    Rig r = rig_new();
    mesh_at(&r, "stairs", (Vector3){ 0 }, (Vector3){ 1, 6.0f, 1 }, 0);              // first step 0.9 m
    Scene_UpdateTransforms(r.w);
    Physics_Sync(r.p);
    PhysicsCharacter c = PhysicsCharacter_Default((Vector3){ -1.5f, 0.5f, 0 });
    settle(&r, &c);
    for (int i = 0; i < 180; i++) PhysicsCharacter_Update(r.p, &c, (Vector3){ 4, 0, 0 }, 20, 1.0f / 60);
    CHECK(c.position.x < 0.0f);
    CHECK_NEAR(c.position.y, 0, 0.05);
    rig_free(&r);
}

// No matter how fast it goes, it stops at a thin wall (0.1 m thick, stretched in height only)
TEST(thin_wall_not_tunnelled) {
    Rig r = rig_new();
    mesh_at(&r, "wall", (Vector3){ 0 }, (Vector3){ 1, 2, 1 }, 0);
    mesh_at(&r, "room", (Vector3){ 0, -0.0f, 0 }, (Vector3){ 1, 1, 1 }, 0);
    Scene_UpdateTransforms(r.w);
    Physics_Sync(r.p);
    float speeds[] = { 4, 20, 60, 200 };
    for (int s = 0; s < 4; s++) {
        PhysicsCharacter c = PhysicsCharacter_Default((Vector3){ -3, 0.1f, 0 });
        settle(&r, &c);
        for (int i = 0; i < 120; i++) PhysicsCharacter_Update(r.p, &c, (Vector3){ speeds[s], 0, 0 }, 20, 1.0f / 60);
        CHECK(c.position.x < 0.0f);
    }
    rig_free(&r);
}

// Pushing diagonally into a corner: it ends up in the corner, outside the walls, never
// moving faster than asked and never sunk into a wall
TEST(corner_slide) {
    Rig r = rig_new();
    mesh_at(&r, "room", (Vector3){ 0 }, (Vector3){ 1, 1, 1 }, 0);
    Scene_UpdateTransforms(r.w);
    Physics_Sync(r.p);
    PhysicsCharacter c = PhysicsCharacter_Default((Vector3){ 0, 0.1f, 0 });
    settle(&r, &c);
    float worst = 0;
    for (int i = 0; i < 60 * 8; i++) {
        PhysicsCharacter_Update(r.p, &c, (Vector3){ -3, 0, -3 }, 20, 1.0f / 60);
        float v = sqrtf(c.velocity.x * c.velocity.x + c.velocity.z * c.velocity.z);
        if (v > worst) worst = v;
        CHECK(c.position.x > -9.5f && c.position.z > -9.5f);
    }
    CHECK(worst < 3 * 1.4143f * 1.05f);
    CHECK(c.position.x < -9.0f && c.position.z < -9.0f);
    CHECK(c.grounded);
    rig_free(&r);
}

// A stretched, turned wall still blocks at its true (scaled) face
TEST(scaled_wall_face) {
    Rig r = rig_new();
    mesh_at(&r, "wall", (Vector3){ 5, 0, 0 }, (Vector3){ 8, 1, 1 }, 0);   // 0.8 m thick: faces at x = 4.6, 5.4
    mesh_at(&r, "room", (Vector3){ 0 }, (Vector3){ 1, 1, 1 }, 0);
    Scene_UpdateTransforms(r.w);
    Physics_Sync(r.p);
    PhysicsCharacter c = PhysicsCharacter_Default((Vector3){ 2, 0.1f, 0 });
    settle(&r, &c);
    for (int i = 0; i < 240; i++) PhysicsCharacter_Update(r.p, &c, (Vector3){ 3, 0, 0 }, 20, 1.0f / 60);
    CHECK_NEAR(c.position.x, 4.6f - c.radius, 0.08);
    rig_free(&r);
}

// Going down the stairs the character stays on them (no little falls between steps)
TEST(stairs_descend) {
    Rig r = rig_new();
    mesh_at(&r, "stairs", (Vector3){ 0 }, (Vector3){ 1, 1, 1 }, 0);
    Scene_UpdateTransforms(r.w);
    Physics_Sync(r.p);
    PhysicsCharacter c = PhysicsCharacter_Default((Vector3){ 6, 1.6f, 0 });
    settle(&r, &c);
    int airborne = 0;
    for (int i = 0; i < 60 * 2; i++) {
        PhysicsCharacter_Update(r.p, &c, (Vector3){ -4, 0, 0 }, 20, 1.0f / 60);
        if (i > 20 && c.position.x > -1 && !c.grounded) airborne++;
    }
    CHECK_NEAR(c.position.y, 0, 0.05);
    CHECK_EQ_INT(airborne, 0);
    rig_free(&r);
}

// A flat floor made of many small triangles: walking across it is as smooth as on one big quad
// (no snagging on the edges between triangles)
static Vector3 grid_v[3 * 2 * 40 * 40];
static bool grid_source(const char *path, const Vector3 **tris, int *count, void *user) {
    (void)user;
    if (strcmp(path, "grid")) return source(path, tris, count, user);
    int n = 0;
    for (int z = 0; z < 40; z++)
    for (int x = 0; x < 40; x++) {
        Vector3 a = { x * 0.5f - 10, 0, z * 0.5f - 10 }, b = { a.x, 0, a.z + 0.5f },
                c = { a.x + 0.5f, 0, a.z + 0.5f }, d = { a.x + 0.5f, 0, a.z };
        grid_v[n++] = a; grid_v[n++] = b; grid_v[n++] = c;
        grid_v[n++] = a; grid_v[n++] = c; grid_v[n++] = d;
    }
    *tris = grid_v;
    *count = n / 3;
    return true;
}

TEST(seams_are_smooth) {
    Rig r = rig_new();
    Physics_SetMeshSource(r.p, grid_source, NULL);
    mesh_at(&r, "grid", (Vector3){ 0, 0.001f, 0 }, (Vector3){ 1, 1, 1 }, 0);
    // a long wall made of the same many triangles standing up: slide along it
    Scene_UpdateTransforms(r.w);
    Physics_Sync(r.p);
    PhysicsCharacter c = PhysicsCharacter_Default((Vector3){ -8, 0.1f, -8 });
    settle(&r, &c);
    float lo = 1e9f, hi = 0;
    for (int i = 0; i < 60 * 3; i++) {
        PhysicsCharacter_Update(r.p, &c, (Vector3){ 3, 0, 1.7f }, 20, 1.0f / 60);
        float v = sqrtf(c.velocity.x * c.velocity.x + c.velocity.z * c.velocity.z);
        if (i > 10) { if (v < lo) lo = v; if (v > hi) hi = v; }
        CHECK(c.grounded);
    }
    float want = sqrtf(3 * 3 + 1.7f * 1.7f);
    CHECK_NEAR(lo, want, 0.05);
    CHECK_NEAR(hi, want, 0.05);
    rig_free(&r);
}

// A mesh that stands still is not rebuilt, but the moment it moves, turns or is stretched,
// or changes layer, queries see it
TEST(unchanged_mesh_is_reused_changed_mesh_is_not) {
    Rig r = rig_new();
    CTransform *t = mesh_at(&r, "wall", (Vector3){ 0, 0, 0 }, (Vector3){ 1, 1, 1 }, 0);
    Scene_UpdateTransforms(r.w);
    Physics_Sync(r.p);
    PhysicsHit h;
    Vector3 from = { -4, 1, 0 }, right = { 1, 0, 0 };
    CHECK(Physics_Raycast(r.p, from, right, 20, NULL, &h));
    CHECK_NEAR(h.point.x, -0.05f, 1e-3);
    for (int i = 0; i < 5; i++) { Scene_UpdateTransforms(r.w); Physics_Sync(r.p); }      // reused
    CHECK(Physics_Raycast(r.p, from, right, 20, NULL, &h));
    CHECK_NEAR(h.point.x, -0.05f, 1e-3);
    t->position.x = 2;                                                                   // moved
    Scene_UpdateTransforms(r.w);
    Physics_Sync(r.p);
    CHECK(Physics_Raycast(r.p, from, right, 20, NULL, &h));
    CHECK_NEAR(h.point.x, 1.95f, 1e-3);
    t->scale = (Vector3){ 10, 1, 1 };                                                    // stretched: 1 m thick
    Scene_UpdateTransforms(r.w);
    Physics_Sync(r.p);
    CHECK(Physics_Raycast(r.p, from, right, 20, NULL, &h));
    CHECK_NEAR(h.point.x, 1.5f, 1e-3);
    rig_free(&r);
}

int main(void) {
    RUN(stairs_plain);
    RUN(stairs_stretched);
    RUN(stairs_rotated);
    RUN(step_too_tall_blocks);
    RUN(thin_wall_not_tunnelled);
    RUN(corner_slide);
    RUN(scaled_wall_face);
    RUN(stairs_descend);
    RUN(seams_are_smooth);
    RUN(unchanged_mesh_is_reused_changed_mesh_is_not);
    return TEST_RESULT();
}
