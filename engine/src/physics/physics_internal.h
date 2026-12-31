#ifndef ENGINE_PHYSICS_INTERNAL_H
#define ENGINE_PHYSICS_INTERNAL_H
// Shared by physics*.c only.
#include "engine/physics.h"
#include <raymath.h>
#include <stddef.h>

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

// ---------- Bounding volume trees ----------

#define BVH_INNER (-1)

typedef struct {
    Vector3 mn, mx;
    int     first;       // leaf: first item; inner: left child (right = first + 1)
    int     count;       // leaf: how many items (0: they have all left); inner: BVH_INNER
} BvhNode;

typedef struct {
    BvhNode *nodes;
    int      node_count, node_cap;
    int     *items;      // collider indices, leaves point into this
    int      item_count, item_cap;
    int      depth, refits;
} Bvh;

enum { TREE_SETTLED = 1, TREE_LOOSE = 2, TREE_ALL = 3 };     // see physics.c

// ---------- The world ----------

typedef struct {
    Entity   e;          // ENTITY_NULL: a free place
    PShape   shape;
    Vector3  mn, mx;     // bounds
    uint32_t layer, mask;
    bool     trigger, has_body;
    uint8_t  tree;       // TREE_SETTLED, TREE_LOOSE, or 0 (in neither yet)
    int      leaf;       // its node there
    int      body;       // index into bodies, or -1
    uint32_t moved_at;   // the sync that last found it somewhere else (0: never)
    Vector3  moved;      // and how far it had gone
} PCollider;

enum { GROUND_TERRAIN, GROUND_VOXELS, GROUNDS };

// What is remembered about an entity with a Collider from sync to sync. While nothing about it
// changes, its colliders keep their place in cols and nothing is worked out again: a 200 000
// triangle level costs nothing while it stands still.
typedef struct {
    Entity          e;
    int             first, count;   // its colliders in cols (a mesh has one for each triangle)
    uint32_t        seen, rb_tick;  // the last sync that found it; that found its body
    CRigidBody     *rb;
    bool            known, mesh, body;
    Matrix          m;
    unsigned char   key[offsetof(CCollider, mesh)];
    const Vector3  *tris;
    Vector3         probe[2];       // the first and last vertex (catches a reloaded model)
    // A body's contacts of the last step it was awake for, and its sleep
    int             held_first, held_count;
    uint32_t        held_step;      // the step they are from; 0: they are in the sleepers' store
    uint32_t        island;         // the group it fell asleep with, 0 = awake
    Vector3         rest_x;         // where that was
    Quaternion      rest_q;
    // The ground it sleeps on (physics_ground.c)
    struct {
        uint32_t    sum;            // its triangles
        uint32_t    stamp;          // how new it was then
        bool        known;          // it was looked at
    } ground[GROUNDS];
    Vector3         ground_mn, ground_mx;   // where
} PSlot;

typedef struct PBody {
    Entity      e;
    int         col, slot;
    CRigidBody *rb;
    bool        dynamic;        // simulated this step (mass > 0 and awake)
    bool        waits;          // over ground that is not loaded: holds still
    bool        fast;           // moves far for its size this step: swept
    float       inv_mass;
    Vector3     inv_inertia;    // in body axes
    float       iw[6];          // the same in the world: xx, yy, zz, xy, xz, yz
    Vector3     x;              // centre of mass, world
    Quaternion  q;
    Vector3     off;            // centre of mass from the entity's origin, in body axes
    Vector3     v, w;
    Vector3     x0;             // where the step began
    Quaternion  q0;
    Vector3     dx, turn;       // moved and turned (as a small rotation) so far this step
    float       inner;          // the largest ball that fits inside, radius
    float       reach;          // how far contacts are looked for around it this step
    Vector3     mn, mx;         // the box they are looked for in
    int         round;          // the pass of this step that gathered its contacts
    int         island;         // its group this step (an index), -1 = none
} PBody;

typedef struct PJoint PJoint;    // physics_joint.c

struct PhysicsWorld {
    World        *world;
    ComponentId   collider_id, body_id, transform_id, world_id, hierarchy_id, model_id;
    PhysicsMeshFn mesh_fn;
    void         *mesh_user;
    const Terrain *terrain;
    uint32_t      terrain_layer;
    const ChunkMap *voxels;     // Physics_SetVoxels
    uint32_t      voxel_layer;

    PCollider    *cols;               // may have free places
    int           col_count, col_cap, col_live;
    int          *free_cols;          // free places that held a single collider
    int           free_count, free_cap;
    PSlot        *slots;              // one per entity with a Collider
    int           slot_count, slot_cap;
    int          *lookup;             // entity index to its slot + 1
    int           lookup_cap;
    uint32_t      tick;               // syncs so far
    Bvh           settled, loose;
    int           settled_count;      // colliders still in the settled tree
    int          *arrived;            // colliders in neither tree yet
    int           arrived_count, arrived_cap;
    bool          loose_changed, loose_moved;
    int           rebuilds, refits;
    BoundingBox  *disturbed;          // where something still changed: wakes who sleeps there
    int           disturbed_count, disturbed_cap;
    // The ground when sleepers were last checked against it (physics_ground.c)
    uint32_t      ground_stamp[GROUNDS];
    Matrix        ground_xf;          // where the voxel grid was
    bool          ground_other;       // Physics_SetTerrain or SetVoxels gave another one since
    bool          ground_missed;      // some sleeper's ground is not remembered yet

    PBody        *bodies;
    ComponentId   joint_id;
    PJoint       *joints;              // this step's joints (physics_joint.c)
    int           joint_count, joint_cap;
    uint64_t     *pairs;              // sorted entity pairs that do not collide (joined, collide_connected off)
    int           pair_count, pair_cap;
    int           body_count, body_cap;
    int           asleep;             // bodies asleep at the last sync
    uint32_t      last_island;        // the last number given to a sleeping group
    uint32_t     *waking;             // groups to wake
    int           waking_count, waking_cap;
    Vector3       gravity;
    float         accumulator;
    int           last_contacts;
    void         *solver;             // physics_body.c scratch
};

PSlot *slot_find(const PhysicsWorld *physics, Entity e);
bool   phys_grow(void **ptr, int *cap, int need, size_t elem);

// Calls fn for each collider in these trees whose bounds overlap [mn, mx]; fn returns false to stop.
typedef bool (*BvhVisit)(const PhysicsWorld *p, int col, void *user);
void bvh_query(const PhysicsWorld *physics, unsigned trees, Vector3 mn, Vector3 mx, BvhVisit fn, void *user);
// Visits leaves along a ray, nearest first; fn returns the new max distance (<= the one it got).
typedef float (*BvhRayVisit)(const PhysicsWorld *p, int col, void *user);
void bvh_raycast(const PhysicsWorld *physics, unsigned trees, Vector3 o, Vector3 dir_unit, float max_dist, BvhRayVisit fn, void *user);
static inline bool boxes_touch(Vector3 amn, Vector3 amx, Vector3 bmn, Vector3 bmx) {
    return amn.x <= bmx.x && amx.x >= bmn.x && amn.y <= bmx.y && amx.y >= bmn.y && amn.z <= bmx.z && amx.z >= bmn.z;
}

bool     filter_accepts(const PhysicsWorld *physics, const PhysicsFilter *f, const PCollider *c);
unsigned filter_trees(const PhysicsFilter *f);     // the trees that can hold what it accepts

// Terrain triangles under a box (x, z) range, the ones not wholly above it; fn returns false to stop.
typedef bool (*TriVisit)(const PShape *tri, void *user);
void terrain_triangles(const Terrain *terrain, Vector3 mn, Vector3 mx, TriVisit fn, void *user);
// The same for a ChunkMap's ground (physics_voxels.c)
void voxel_triangles(const ChunkMap *map, Vector3 mn, Vector3 mx, TriVisit fn, void *user);
bool voxel_raycast(const ChunkMap *map, Vector3 o, Vector3 dir_unit, float max_dist, float *dist, Vector3 *normal);
bool voxel_pending(const ChunkMap *map, Vector3 p);
bool voxel_stamp(const ChunkMap *map, Vector3 mn, Vector3 mx, unsigned *stamp);    // the newest Chunk.ground in the box; false: not all of it is loaded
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

// Joints (physics_joint.c). gather finds them; then, for the joints of one group of bodies
// (order[0 .. n)), each small step prepares, solves and relaxes; finish is for all of them.
void joints_free(PhysicsWorld *physics);
void joints_gather(PhysicsWorld *physics);
void joints_bodies(const PhysicsWorld *physics, int joint, PBody **a, PBody **b);
void joints_prepare(PhysicsWorld *physics, const int *order, int n, float h);
void joints_solve(PhysicsWorld *physics, const int *order, int n, float h);
void joints_relax(PhysicsWorld *physics, const int *order, int n, float h);
void joints_finish(PhysicsWorld *physics, float h);
bool joints_no_collide(const PhysicsWorld *physics, Entity a, Entity b);

// Contacts between a body's shape and another (physics_contact.c)
#define MANIFOLD_MAX 8
typedef struct {
    Vector3 n;           // pushes a out of b
    Vector3 p;
    float   depth;       // negative: a gap
    bool    face;        // n is the normal of a face of b (not of an edge or a corner)
} ManifoldPoint;
// ground: b is a terrain or voxel triangle, solid below, so what has sunk in is lifted out
int  shape_manifold(const PShape *a, const PShape *b, float margin, bool ground, ManifoldPoint out[MANIFOLD_MAX]);
// Keeps the (up to 4) points that hold best: the deepest and the ones spread out farthest
int  manifold_reduce(ManifoldPoint *p, int count);
// Moves a by motion; how far it gets (0..1) before it touches b by more than 'give' (a length it
// may sink in). False: it does not touch, or it was in deeper from the start.
bool shape_cast(const PShape *a, Vector3 motion, const PShape *b, float give, float *fraction);

void bodies_free(PhysicsWorld *physics);
void bodies_gather(PhysicsWorld *physics);    // after colliders: links bodies to their colliders
void body_wake(PhysicsWorld *physics, PBody *b);      // and, once bodies_wake_islands runs, its group
void wake_island(PhysicsWorld *physics, uint32_t island);
int  bodies_wake_islands(PhysicsWorld *physics);      // returns how many woke

// Sleeping bodies and the ground under them (physics_ground.c)
void ground_remember(PhysicsWorld *physics, const PBody *b);    // it falls asleep here
void ground_forget(PSlot *s);
void ground_wake(PhysicsWorld *physics);                        // wakes those whose ground changed

#endif
