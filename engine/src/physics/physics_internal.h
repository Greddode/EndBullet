#ifndef ENGINE_PHYSICS_INTERNAL_H
#define ENGINE_PHYSICS_INTERNAL_H
// Shared by physics*.c only.
#include "engine/physics.h"
#include <raymath.h>

// ---------- World-space shapes ----------

// Every shape is a "core" (a point, a segment, a box or a triangle) grown by a radius:
//   sphere   = point a + r          capsule  = segment a..b + r
//   box      = centre c, unit axes ax[], half sizes he (r = 0)
//   triangle = a, b, c (front face: n = unit (b-a) x (c-a)), one-sided (terrain)
enum { PS_SPHERE = PHYS_SHAPE_SPHERE, PS_CAPSULE = PHYS_SHAPE_CAPSULE, PS_BOX = PHYS_SHAPE_BOX, PS_TRIANGLE };

typedef struct {
    int     type;
    float   r;
    Vector3 a, b, c;      // sphere: a (= b); capsule: a, b; box: c = centre; triangle: a, b, c
    Vector3 ax[3], he;    // box
    Vector3 n;            // triangle normal
} PShape;

PShape  pshape_from_public(const PhysicsShape *s);
PShape  pshape_triangle(Vector3 a, Vector3 b, Vector3 c);   // reorders so the normal faces up (y >= 0)
PShape  pshape_triangle_wound(Vector3 a, Vector3 b, Vector3 c);   // keeps the winding (mesh colliders)
void    pshape_bounds(const PShape *s, Vector3 *mn, Vector3 *mx);
static inline bool pshape_is_round(const PShape *s) { return s->type == PS_SPHERE || s->type == PS_CAPSULE; }

// Closest points between the core segment a..b (a round shape's core) and t's core.
// Returns the core distance (0 when they cross). *ps on the segment, *pt on t.
float   core_closest(Vector3 a, Vector3 b, const PShape *t, Vector3 *ps, Vector3 *pt);

// Contact of a round shape s with t: normal pushes s out of t, depth > 0 when overlapping
// (depth >= -margin counts as touching). Triangles are one-sided.
bool    pshape_contact(const PShape *s, const PShape *t, float margin, PhysicsContact *c);
bool    pshape_overlap(const PShape *a, const PShape *b);
bool    pshape_raycast(const PShape *s, Vector3 o, Vector3 dir_unit, float max_dist, float *t, Vector3 *normal);
// Moves round shape s by motion until it touches t (fraction in [0,1]). Initial overlap: a
// hit at 0 unless the motion separates them.
bool    pshape_sweep(const PShape *s, Vector3 motion, const PShape *t, float *fraction, Vector3 *normal, Vector3 *point);

// The surface normals at a point on (or next to) t: the most upward and the least upward
// of the faces it lies on. A box edge has two faces, a corner three; round shapes and
// triangles have one.
void    pshape_surface_normals(const PShape *t, Vector3 point, Vector3 contact_normal, Vector3 *up_most, Vector3 *low_most);

// ---------- Bounding volume tree ----------

typedef struct {
    Vector3 mn, mx;
    int     first;       // leaf: first item; inner: left child (right = first + 1)
    int     count;       // > 0: leaf
} BvhNode;

typedef struct {
    BvhNode *nodes;
    int      node_count, node_cap;
    int     *items;      // collider indices, leaves point into this
    int      item_cap;
    int      depth;
} Bvh;

// ---------- The world ----------

typedef struct {
    Entity   e;
    PShape   shape;
    Vector3  mn, mx;     // bounds
    uint32_t layer, mask;
    bool     trigger;
    int      body;       // index into bodies, or -1
} PCollider;

typedef struct PBody {
    Entity      e;
    int         col;
    CRigidBody *rb;
    bool        dynamic;        // simulated this step (mass > 0 and awake)
    float       inv_mass;
    Vector3     inv_inertia;    // in body axes
    Vector3     x;              // centre of mass, world
    Quaternion  q;
    Vector3     off;            // centre of mass from the entity's origin, in body axes
    Vector3     v, w;
} PBody;


typedef struct PJoint PJoint;    // physics_joint.c

// What one Mesh collider put into cols last time. A mesh that is unchanged (same entity,
// same world matrix, same triangles, same place in cols) keeps its slots and is not
// transformed again: a 200 000 triangle level costs nothing while it stands still.
typedef struct {
    Entity          e;
    Matrix          m;
    const Vector3  *tris;
    int             count, first;
    Vector3         probe[2];       // the first and last vertex (catches a reloaded model)
    uint32_t        layer, mask;
    bool            trigger;
} MeshSlot;

struct PhysicsWorld {
    World        *world;
    ComponentId   collider_id, body_id, transform_id, world_id, hierarchy_id, model_id;
    PhysicsMeshFn mesh_fn;
    void         *mesh_user;
    const Terrain *terrain;
    uint32_t      terrain_layer;
    const ChunkMap *voxels;     // Physics_SetVoxels
    uint32_t      voxel_layer;

    PCollider    *cols;
    int           col_count, col_cap;
    Entity       *prev_entities;      // the order last built, to tell a rebuild from a refit
    int           prev_count, prev_cap;
    Bvh           bvh;
    MeshSlot     *mesh_prev, *mesh_cur;     // swapped on every sync
    int           mesh_prev_n, mesh_cur_n, mesh_prev_cap, mesh_cur_cap;
    int           moves_since_build;
    int           rebuilds, refits;

    PBody        *bodies;
    ComponentId   joint_id;
    PJoint       *joints;              // this step's joints (physics_joint.c)
    int           joint_count, joint_cap;
    uint64_t     *pairs;              // sorted entity pairs that do not collide (joined, collide_connected off)
    int           pair_count, pair_cap;
    int           body_count, body_cap;
    Vector3       gravity;
    float         accumulator;
    int           last_contacts;
    void         *solver;             // physics_body.c scratch
};

// Calls fn for each collider whose bounds overlap [mn, mx]; fn returns false to stop.
typedef bool (*BvhVisit)(const PhysicsWorld *p, int col, void *user);
void bvh_query(const PhysicsWorld *physics, Vector3 mn, Vector3 mx, BvhVisit fn, void *user);
// Visits leaves along a ray, nearest first; fn returns the new max distance (<= the one it got).
typedef float (*BvhRayVisit)(const PhysicsWorld *p, int col, void *user);
void bvh_raycast(const PhysicsWorld *physics, Vector3 o, Vector3 dir_unit, float max_dist, BvhRayVisit fn, void *user);

bool filter_accepts(const PhysicsWorld *physics, const PhysicsFilter *f, const PCollider *c);

// Terrain triangles under a box (x, z) range, the ones not wholly above it; fn returns false to stop.
typedef bool (*TriVisit)(const PShape *tri, void *user);
void terrain_triangles(const Terrain *terrain, Vector3 mn, Vector3 mx, TriVisit fn, void *user);
// The same for a ChunkMap's ground (physics_voxels.c)
void voxel_triangles(const ChunkMap *map, Vector3 mn, Vector3 mx, TriVisit fn, void *user);
bool voxel_raycast(const ChunkMap *map, Vector3 o, Vector3 dir_unit, float max_dist, float *dist, Vector3 *normal);
bool voxel_pending(const ChunkMap *map, Vector3 p);
// Is ground not loaded yet at this point (terrain or voxels)? A body there holds still.
static inline bool ground_pending(const PhysicsWorld *physics, Vector3 p) {
    return (physics->terrain && !Terrain_IsLoadedAt(physics->terrain, p.x, p.z)) || voxel_pending(physics->voxels, p);
}
bool terrain_raycast(const Terrain *terrain, Vector3 o, Vector3 dir_unit, float max_dist, float *dist, Vector3 *normal);

// Contacts of a round shape with everything (physics_query.c), as internal records
typedef struct {
    PhysicsContact c;
    PShape         shape;  // what it touched
} PContact;
int  query_contacts(const PhysicsWorld *physics, const PShape *s, const PhysicsFilter *f, float margin, PContact *out, int max);
// Sweep with the shape touched, for the character controller
typedef struct {
    PhysicsHit h;
    PShape     shape;
} PSweepHit;
bool query_sweep(const PhysicsWorld *physics, const PShape *s, Vector3 motion, const PhysicsFilter *f, PSweepHit *hit);

// Shared by physics_body.c and physics_joint.c
Matrix     entity_matrix(const PhysicsWorld *physics, Entity entity);
Quaternion matrix_rotation(Matrix m);
Vector3    inv_inertia_mul(const PBody *b, Vector3 v);
Vector3    point_velocity(const PBody *b, Vector3 r);
float      effective_mass(const PBody *a, const PBody *b, Vector3 ra, Vector3 rb, Vector3 d);

// Joints (physics_joint.c). Called by the step in this order: gather, prepare, solve (each
// iteration), relax (after the bodies moved), finish.
#define JOINT_ITERATIONS 24     // contact and joint iterations in a step that has joints
void joints_free(PhysicsWorld *physics);
void joints_gather(PhysicsWorld *physics);
void joints_prepare(PhysicsWorld *physics, float dt);
void joints_solve(PhysicsWorld *physics, float dt);
void joints_relax(PhysicsWorld *physics, float dt);
void joints_finish(PhysicsWorld *physics, float dt);
bool joints_no_collide(const PhysicsWorld *physics, Entity a, Entity b);

void bodies_free(PhysicsWorld *physics);
void bodies_gather(PhysicsWorld *physics);    // after colliders: links bodies to their colliders

#endif
