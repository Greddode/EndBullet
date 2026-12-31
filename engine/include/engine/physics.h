#ifndef ENGINE_PHYSICS_H
#define ENGINE_PHYSICS_H
#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "engine/ecs.h"
#include "engine/terrain.h"
#include "engine/chunkmap.h"

// Physics: collision shapes on scene entities, queries against them and the terrain, a
// kinematic character controller, and simple rigid bodies.
//
// SHAPES. A Collider component gives an entity a sphere, a capsule or a box. Its size is in
// the entity's local space and follows its WorldTransform:
//   - the offset is a point in local space (so it is scaled and rotated with the entity);
//   - a box takes the full per-axis scale and the rotation: an oriented box (OBB). Shear
//     (a non-uniformly scaled parent with a rotated child) is dropped: the box keeps the
//     length of each scaled axis and squares the axes up;
//   - a sphere's radius is scaled by the largest of the three axis scales;
//   - a capsule runs along local Y: half_height (the straight part, without the caps) is
//     scaled by the Y scale, the radius by the larger of the X and Z scales.
//   - a mesh is the triangles of a model, put through the whole world matrix (exact).
// So a uniformly scaled collider is always exact, and a non-uniform one never shrinks.
//
// MESH colliders are always static (a RigidBody on the same entity is ignored) and take
// their triangles from the mesh source (Physics_SetMeshSource): the collider's 'mesh'
// model, or the entity's own Model when that is empty, placed as the entity's Model is
// drawn (the offset is not used). Their triangles are one-sided, like
// the terrain's: they push out of the side their winding faces (counter-clockwise seen from
// outside), so a closed mesh is solid. Every triangle is placed again on each Sync, so give
// a big model a simpler 'mesh' (a low-poly collision model) where it matters.
//
// A collider is STATIC unless its entity also has a RigidBody. Static colliders may still be
// moved by the game (a door, an NPC's capsule): Physics_Sync picks up the new place.
//
// THE PHYSICS WORLD reads the ECS. Physics_Sync copies every Collider's world shape into its
// own arrays and a bounding volume tree (rebuilt when colliders come or go, refitted when
// they only move), so call it once per frame after Scene_UpdateTransforms and before the
// queries (Physics_Step does it for you). Queries see that copy, not live components, and
// they never change the physics world: any number of threads may query at once (NPC
// characters in jobs, for example) as long as nothing calls Sync or Step meanwhile.
//
// THE TERRAIN is an implicit heightfield collider: queries read it through the terrain
// functions, made of the same two triangles per cell that Terrain_HeightAt uses. It is
// solid only over its own grid (0..size on X and Z); its triangles are one-sided (they push
// up), so a ray or a shape that starts below the ground moves out of it freely.
//
// LAYERS. A collider is on the layers in its 'layer' bits and a query (or a character, or a
// body) sees it when (layer & mask) != 0. The terrain is on Physics_SetTerrain's layer.
//
// UNITS are metres, seconds and kilograms; +Y is up.

typedef enum {
    PHYS_SHAPE_SPHERE,
    PHYS_SHAPE_CAPSULE,
    PHYS_SHAPE_BOX,
    PHYS_SHAPE_MESH,
    PHYS_SHAPE_COUNT
} PhysicsShapeType;

#define PHYS_LAYER_DEFAULT  1u
#define PHYS_LAYER_ALL      0xFFFFFFFFu

// ---------- Components ----------

// "Collider" in files and in the editor
typedef struct {
    int32_t  shape;          // PhysicsShapeType
    float    radius;         // sphere, capsule
    float    half_height;    // capsule: half the straight part, along local Y (caps not included)
    Vector3  half_extents;   // box
    Vector3  offset;         // the shape's centre, in the entity's local space
    bool     is_trigger;     // overlap queries only: rays, sweeps, characters and bodies pass through
    uint32_t layer;          // the layers it is on (bits)
    uint32_t mask;           // the layers it collides with (rigid bodies)
    char     mesh[128];      // mesh: the model to take triangles from ("" = the entity's Model)
} CCollider;

// "RigidBody" in files and in the editor. Needs a Collider on the same entity. The body's
// centre of mass is the collider's centre. Bodies are best kept as scene roots: a body under
// a parent is moved in world space and its local transform worked out from the parent's.
typedef struct {
    float   mass;              // kg; 0 or less = kinematic (moved by the game, pushes others)
    Vector3 velocity;          // m/s
    Vector3 angular_velocity;  // rad/s, world space
    float   restitution;       // bounciness 0..1
    float   friction;          // 0..1 (combined with the other side's by geometric mean)
    float   gravity_scale;
    float   linear_damping;    // fraction of velocity lost per second
    float   angular_damping;
    bool    sleeping;          // at rest, with all it touches: not simulated until something touches one of them
    float   sleep_time;        // seconds spent nearly still
} CRigidBody;

// ---------- Joints ----------

// A JOINT ties two rigid bodies together, or one body to the world. It is an entity of its
// own with a Joint component: 'a' and 'b' say what it joins (an entity with a RigidBody; one
// without a RigidBody, such as a doorframe, or none at all, is fixed in place) and the joint
// entity's own position and rotation say where. Its LOCAL Y AXIS is the hinge or the slide
// direction. The place is taken from the entity's pose when the physics first sees the joint
// (and again when 'a' or 'b' is changed), so put the entity where the hinge is and make it a
// child of 'a' if it should be saved and moved with it.
//
//   Fixed   welds the two together.
//   Ball    shares a point: free to turn any way (shoulders, a hanging lamp).
//   Hinge   shares a point and turns about the axis only (doors, wheels). Limits and a motor.
//   Slider  moves along the axis only, and cannot turn (drawers, lifts, pistons). Limits and a motor.
//   Rope    keeps the two ends no further apart than distance_max (and no closer than
//           distance_min). min = max is a rigid rod. The far end is 'anchor_b' in b's space.
//   Spring  pulls the two ends toward rest_length with a soft spring (frequency, damping_ratio).
//
// Joints are solved together with the contacts, with their forces kept from step to step.
// Stacks of many bodies on one joint chain, and bodies hundreds of times heavier than what
// holds them, stretch a little: hold a heavy body with several ropes, or give light links
// more mass. A body that is asleep wakes when what it is joined to moves.
typedef enum {
    PHYS_JOINT_FIXED,
    PHYS_JOINT_BALL,
    PHYS_JOINT_HINGE,
    PHYS_JOINT_SLIDER,
    PHYS_JOINT_ROPE,
    PHYS_JOINT_SPRING,
    PHYS_JOINT_COUNT
} PhysicsJointType;

// "Joint" in files and in the editor
typedef struct {
    int32_t  type;             // PhysicsJointType
    Entity   a, b;             // what it joins; none = the world. Both may be bodies
    bool     collide_connected;   // false: a and b do not collide with each other
    // Hinge and Slider
    bool     limit;            // keep the angle / the distance between min and max
    float    angle_min, angle_max;        // hinge, radians within -180..180 degrees: 0 is the rest pose
    float    distance_min, distance_max;  // slider: metres along the axis from the rest pose.
                                          // rope: the length range (max 0 = how far apart they start)
    bool     motor;            // hinge and slider: drive toward motor_speed
    float    motor_speed;      // rad/s (hinge) or m/s (slider), a relative to b
    float    motor_force;      // the most it pushes with: N*m (hinge) or N (slider)
    // Rope and Spring
    Vector3  anchor_b;         // the far end, in b's space (the world when b is none)
    float    rest_length;      // spring: its length at rest (0 = how far apart they start)
    float    frequency;        // spring: stiffness as oscillations per second (about 0.5 soft .. 5 stiff)
    float    damping_ratio;    // spring: 0 bounces on, 1 settles without overshoot
    // Breaking
    float    break_force;      // N: the joint breaks when it holds more than this (0 = never)
    float    break_torque;     // N*m: the same for the turning force (0 = never)
    bool     broken;           // a broken joint does nothing; clear it to mend it
    // Worked out while it runs
    float    force, torque;    // how hard it held in the last step
    bool     ready;
    Entity   seen_a, seen_b;   // what 'ready' was worked out for
    Vector3  local_a, local_b; // the anchor in a's and b's space (from the centre of mass)
    Quaternion frame_a, frame_b;   // the joint's rotation in a's and b's space
    float    length0;          // rope, spring: the distance at the start
    Vector3  lin, ang;         // forces kept for the next step (world space)
    float    limit_lo, limit_hi, motor_impulse;
} CJoint;

extern EB_DATA const TypeInfo CColliderType, CRigidBodyType, CJointType;

typedef struct { ComponentId collider, rigid_body, joint; } PhysicsIds;

// Registers Collider, RigidBody and Joint (and the scene core types) in a world.
PhysicsIds Physics_Register(World *world);

// ---------- Query shapes ----------

// A shape in world space, for queries and the shape tests below.
//   sphere:  centre a, radius
//   capsule: segment a..b, radius
//   box:     centre a, rotation, half_extents
typedef struct {
    PhysicsShapeType type;
    Vector3    a, b;
    float      radius;
    Quaternion rotation;
    Vector3    half_extents;
} PhysicsShape;

PhysicsShape PhysicsShape_Sphere(Vector3 centre, float radius);
PhysicsShape PhysicsShape_Capsule(Vector3 a, Vector3 b, float radius);
PhysicsShape PhysicsShape_Box(Vector3 centre, Quaternion rotation, Vector3 half_extents);
BoundingBox  PhysicsShape_Bounds(const PhysicsShape *s);
// A (non-mesh) collider's shape in world space, for an entity with world matrix 'world',
// as the physics world sees it. A Mesh collider gives a zero-radius sphere at its offset.
PhysicsShape Physics_ColliderShape(const CCollider *c, Matrix world);

typedef struct {
    Entity  entity;      // ENTITY_NULL when the terrain was hit
    bool    terrain;
    Vector3 point;       // on the surface that was hit
    Vector3 normal;      // out of that surface, toward the query
    float   distance;    // raycast: along the ray; sweep: how far the shape moved before touching
    float   fraction;    // sweep: distance / motion length (0..1)
} PhysicsHit;

typedef struct {
    Entity  entity;      // ENTITY_NULL for the terrain
    bool    terrain;
    Vector3 point;       // on the other surface
    Vector3 normal;      // pushes the query shape out
    float   depth;       // how far it is in
} PhysicsContact;

// The math on its own, without a world (melee hit tests, tools, tests). Any pair of types.
bool  PhysicsShape_Overlap(const PhysicsShape *a, const PhysicsShape *b);
// a must be a sphere or a capsule. True if they touch or overlap; c->normal pushes a out of b.
bool  PhysicsShape_Contact(const PhysicsShape *a, const PhysicsShape *b, PhysicsContact *c);
// Surface distance between a (sphere or capsule) and b; 0 if they overlap.
float PhysicsShape_Distance(const PhysicsShape *a, const PhysicsShape *b);
// First point where the ray enters the shape within max_dist (dir need not be unit length).
// A ray starting inside the shape does not hit it.
bool  PhysicsShape_Raycast(const PhysicsShape *s, Vector3 origin, Vector3 dir, float max_dist, PhysicsHit *hit);
// Moves a (sphere or capsule) by 'motion' until it touches b. A shape already overlapping b
// hits at once (fraction 0) unless the motion takes it away.
bool  PhysicsShape_Sweep(const PhysicsShape *a, Vector3 motion, const PhysicsShape *b, PhysicsHit *hit);

// ---------- The physics world ----------

typedef struct PhysicsWorld PhysicsWorld;     // opaque

// What a query sees. NULL = every layer, triggers left out, terrain included.
enum {
    PHYS_QUERY_TRIGGERS   = 1 << 0,   // include trigger colliders
    PHYS_QUERY_NO_TERRAIN = 1 << 1,
    PHYS_QUERY_NO_STATIC  = 1 << 2,   // only colliders with a RigidBody
    PHYS_QUERY_NO_BODIES  = 1 << 3,   // only colliders without one
};
typedef struct {
    uint32_t mask;       // layers to test
    Entity   ignore;     // one entity to leave out (the asker), or ENTITY_NULL
    uint32_t flags;      // PHYS_QUERY_*
} PhysicsFilter;

#define PHYS_FILTER_DEFAULT ((PhysicsFilter){ PHYS_LAYER_ALL, ENTITY_NULL, 0 })

PhysicsWorld *Physics_Create(World *world);            // registers the components in w
void          Physics_Destroy(PhysicsWorld *physics);
World        *Physics_World(const PhysicsWorld *physics);
// The terrain to collide with (NULL = none). It is read live, so brush edits count at once.
void          Physics_SetTerrain(PhysicsWorld *physics, const Terrain *terrain, uint32_t layer);
const Terrain *Physics_Terrain(const PhysicsWorld *physics);
// Voxel ground to collide with (NULL = none): the triangles of a ChunkMap's chunks, which a VoxelWorld
// (voxelworld.h) or a game's own map keeps up to date as chunks load and change. Seen on 'layer' like the
// terrain, and counted as terrain in hits (PhysicsHit.terrain). Only loaded chunks collide. A body in an
// unloaded chunk next to a loaded one waits there, as it does over streaming terrain.
void          Physics_SetVoxels(PhysicsWorld *physics, const ChunkMap *voxels, uint32_t layer);
const ChunkMap *Physics_Voxels(const PhysicsWorld *physics);
// Is there voxel ground within reach of a point, looking the way dir points (a ray that starts a
// little behind the point)? Used to tell what a moving voxel grid should carry along.
bool Physics_VoxelSupport(const PhysicsWorld *physics, Vector3 point, Vector3 dir, float reach);

// Where Mesh colliders get their triangles: fn fills *tris with 3 * *count vertices (the
// model's own space) for a model path and returns false when it has none. The array must
// stay valid until the next call for that path. ModelCache_PhysicsMesh (scene_render.h)
// is one, with the ModelCache as 'user'. Without a source, Mesh colliders are left out.
typedef bool (*PhysicsMeshFn)(const char *path, const Vector3 **tris, int *count, void *user);
void          Physics_SetMeshSource(PhysicsWorld *physics, PhysicsMeshFn fn, void *user);

// Re-reads every Collider (and RigidBody) from the ECS. Needs current WorldTransforms
// (an entity with no WorldTransform uses its Transform as a world transform).
void          Physics_Sync(PhysicsWorld *physics);

typedef struct {
    int colliders, bodies, awake_bodies;
    int settled;                  // still colliders in the tree that is not touched while they stay put
    int bvh_nodes, bvh_depth;
    int rebuilds, refits;         // of the collider trees, since Physics_Create
    int contacts;                 // body contacts in the last step
    int joints;                   // joints that were solved in the last step
} PhysicsStats;
PhysicsStats  Physics_GetStats(const PhysicsWorld *physics);

// ---------- Queries ----------

// Nearest hit along the ray within max_dist (dir need not be unit length).
bool Physics_Raycast(const PhysicsWorld *physics, Vector3 origin, Vector3 dir, float max_dist,
                     const PhysicsFilter *f, PhysicsHit *hit);
// The entities whose colliders overlap the shape: writes up to max of them to out (may be
// NULL) and returns how many there are in all. The terrain is not listed (see below).
int  Physics_Overlap(const PhysicsWorld *physics, const PhysicsShape *s, const PhysicsFilter *f,
                     Entity *out, int max);
// True if the shape touches the terrain or its centre is below the ground.
bool Physics_OverlapTerrain(const PhysicsWorld *physics, const PhysicsShape *s);
// Moves a sphere or capsule by 'motion'; the first thing it would touch. Continuous: a fast
// shape cannot pass through a thin one.
bool Physics_Sweep(const PhysicsWorld *physics, const PhysicsShape *s, Vector3 motion,
                   const PhysicsFilter *f, PhysicsHit *hit);
// Everything a sphere or capsule is touching or in, with how to push it out. Up to max
// written; returns how many there are in all.
int  Physics_Contacts(const PhysicsWorld *physics, const PhysicsShape *s, const PhysicsFilter *f,
                      PhysicsContact *out, int max);

// ---------- Character controller ----------

// A kinematic capsule for the player and NPCs: it moves where it is told unless something
// is in the way, slides along walls, walks up slopes up to max_slope and onto steps up to
// step_height, and keeps to the ground when walking down slopes and stairs. It is not a
// body: it pushes nothing and is pushed by nothing (give its entity a Collider and put it
// in 'self' if others should collide with it).
//
//     PhysicsCharacter ch = PhysicsCharacter_Default((Vector3){ x, y, z });
//     each frame:  ch.vertical_speed = jump ? 5 : ch.vertical_speed;
//                  PhysicsCharacter_Update(phys, &ch, walk_velocity, 9.81f, dt);
//                  // or work out gravity yourself and call PhysicsCharacter_Move
//
// It keeps a small gap ('skin') between itself and everything it touches, so its feet are
// that far above the ground.
enum {
    PHYS_CHAR_SIDES = 1 << 0,    // touched something on the way across
    PHYS_CHAR_ABOVE = 1 << 1,    // hit a ceiling
    PHYS_CHAR_BELOW = 1 << 2,    // stands on walkable ground
};

typedef struct {
    // Settings
    float    radius;           // 0.35
    float    height;           // 1.8: feet to the top of the head (at least 2 * radius)
    float    step_height;      // 0.35: highest step it walks onto
    float    max_slope;        // radians (0.8 = about 46 degrees): steeper ground is a wall
    float    skin;             // 0.02: gap kept from surfaces
    uint32_t mask;             // the layers it collides with
    Entity   self;             // its own entity, left out of its queries (or ENTITY_NULL)
    // State
    Vector3  position;         // the feet: bottom of the capsule
    Vector3  velocity;         // what the last move actually did, per second
    float    vertical_speed;   // m/s, up positive (PhysicsCharacter_Update)
    bool     grounded;
    Vector3  ground_normal;    // of the surface under it, when grounded
    Entity   ground_entity;    // what it stands on (ENTITY_NULL on the terrain)
    bool     on_terrain;
    uint32_t flags;            // PHYS_CHAR_* from the last move
} PhysicsCharacter;

PhysicsCharacter PhysicsCharacter_Default(Vector3 feet);
// The capsule at its current position
PhysicsShape     PhysicsCharacter_Shape(const PhysicsCharacter *c);
// Moves by 'displacement' (gravity included, as the caller wants it). dt only sets velocity.
// Returns the PHYS_CHAR_* flags.
uint32_t PhysicsCharacter_Move(const PhysicsWorld *physics, PhysicsCharacter *c, Vector3 displacement, float dt);
// The usual frame: horizontal walk_velocity (its y is ignored) plus vertical_speed, which
// gravity (m/s^2, positive = down) pulls on while airborne. Landing or a ceiling stops it.
uint32_t PhysicsCharacter_Update(const PhysicsWorld *physics, PhysicsCharacter *c, Vector3 walk_velocity,
                                 float gravity, float dt);
// Would the character fit standing at 'feet' (with height 'height')? For standing up from
// a crouch or checking a spawn point.
bool     PhysicsCharacter_Fits(const PhysicsWorld *physics, const PhysicsCharacter *c, Vector3 feet, float height);

// ---------- Rigid bodies ----------

// Simulates every RigidBody for one step of dt: gravity, contacts with static colliders, the
// terrain and each other, then writes their Transforms (and WorldTransforms). Syncs first.
//   - Bodies that touch or are joined fall asleep together once all are still, and wake together:
//     when hit, when something still beside them moves or goes, or when the game moves one.
//     They also wake when terrain or voxel ground under them changes, whoever changed it. Where
//     ground is unloaded they sleep on, and wake if it is another when it is back.
//   - A body that moves far for its size in one step is swept, so it cannot pass through a wall.
//   - A collider the game moves (a door, a lift) pushes bodies ahead of it. To carry them
//     sideways too, give it a RigidBody with mass 0 and set its velocity.
void Physics_Simulate(PhysicsWorld *physics, float dt);
// Fixed timestep: runs as many Physics_Simulate steps of 'step' as frame time has built up
// (at most max_steps; the rest is dropped so a slow frame cannot snowball). Returns how many
// ran. 'step' 1/60 is a good start.
int  Physics_Step(PhysicsWorld *physics, float frame_dt, float step, int max_steps);
void Physics_SetGravity(PhysicsWorld *physics, Vector3 g);    // default (0, -9.81, 0)
Vector3 Physics_Gravity(const PhysicsWorld *physics);

// What the bodies touched in the last simulation step: each pair once (b is ENTITY_NULL
// with terrain = true for the ground). Writes up to max; returns how many there are.
typedef struct { Entity a, b; bool terrain; } PhysicsTouch;
int  Physics_Touches(const PhysicsWorld *physics, PhysicsTouch *out, int max);
void Physics_WakeBody(PhysicsWorld *physics, Entity entity);

#endif
