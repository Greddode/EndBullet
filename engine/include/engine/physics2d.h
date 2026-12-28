#ifndef ENGINE_PHYSICS2D_H
#define ENGINE_PHYSICS2D_H
#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "engine/script_bind.h"
#include "engine/ecs.h"
#include "engine/reflect.h"

// 2D physics in the XY plane, small on purpose: boxes and circles that move and are
// stopped, not a rigid body simulation (nothing turns, pushes or bounces off a slope's
// angle). It is separate from the 3D physics (physics.h).
//
// A Collider2D is solid, or a trigger. Solid tiles of tile maps (tilemap.h) are solid too,
// on layer 1. A Collider2D with no Body2D stays where it is put. A Body2D moves it:
//   Dynamic    gravity and its velocity move it, solid things stop it
//   Kinematic  its velocity moves it through everything; a script moves it against solids
//              with Physics2D.MoveAndSlide (a character)
// Rotation is ignored; scale sizes the shape. A mover is stopped by what its mask lists
// (by layer bit). Entity scripts hear on_collision(self, other) when a solid starts to be
// touched and on_trigger_enter / on_trigger_exit for triggers.

typedef enum { BODY2D_DYNAMIC, BODY2D_KINEMATIC } Body2DType;
typedef enum { COLLIDER2D_BOX, COLLIDER2D_CIRCLE } Collider2DShape;

typedef struct {
    int32_t type;                  // Body2DType
    Vector2 velocity;              // world units a second
    float   gravity_scale;         // Dynamic only
    bool    on_floor, on_wall, on_ceiling;       // what the last move ran into (not saved)
} CBody2D;

typedef struct {
    int32_t  shape;                // Collider2DShape
    Vector2  size;                 // box: width, height
    float    radius;               // circle
    Vector2  offset;               // from the entity to the shape's centre
    bool     is_trigger;
    uint32_t layer, mask;          // bits
} CCollider2D;

extern EB_DATA const TypeInfo CBody2DType, CCollider2DType;

typedef enum { PHYSICS2D_COLLISION, PHYSICS2D_ENTER, PHYSICS2D_EXIT } Physics2DEvent;
typedef void (*Physics2DEventFn)(Entity self, Entity other, Physics2DEvent event, void *user);

// Moves the Dynamic and Kinematic bodies on by dt, then reports what began and ended
// (each pair to both sides). The game runtime calls this; fn may change the world.
void Physics2D_Step(World *world, float dt, Physics2DEventFn fn, void *user);
void Physics2D_Reset(void);                            // a new session: forget who touches whom
// Who touches whom, taken away with a level that is parked (NULL: nobody) and put back with it, so nothing begins anew. Set frees it.
typedef struct Physics2DTouches Physics2DTouches;
Physics2DTouches *Physics2D_TakeTouches(void);
void Physics2D_SetTouches(Physics2DTouches *touches);
void Physics2D_FreeTouches(Physics2DTouches *touches);
// For a saved game: the pairs (those set aside, or the running ones with NULL), and pairs set aside made from such a list
typedef struct { Entity a, b; bool trigger; } Physics2DPair;
int  Physics2D_ListTouches(const Physics2DTouches *touches, const Physics2DPair **list);
Physics2DTouches *Physics2D_MakeTouches(const Physics2DPair *list, int count);

EB_SCRIPT void    Physics2D_SetGravity(Vector2 gravity);               // world units / s / s; default 0, -20
// Moves an entity with a Collider2D by velocity * dt, sliding along what stops it, and returns
// the velocity that is left (0 on an axis that was blocked). Sets the Body2D's on_floor...
EB_SCRIPT Vector2 Physics2D_MoveAndSlide(World *world, Entity entity, Vector2 velocity, float dt);
EB_SCRIPT bool    Physics2D_OnFloor(const World *world, Entity entity);
EB_SCRIPT bool    Physics2D_OnWall(const World *world, Entity entity);
EB_SCRIPT bool    Physics2D_OnCeiling(const World *world, Entity entity);
// The first solid thing from 'from' to 'to' (nil: nothing, or a tile: see RaycastPoint).
EB_SCRIPT Entity  Physics2D_Raycast(World *world, Vector2 from, Vector2 to);
EB_SCRIPT Vector2 Physics2D_RaycastPoint(World *world, Vector2 from, Vector2 to);   // where the ray stops: 'to' if nothing
EB_SCRIPT Entity  Physics2D_OverlapBox(World *world, Vector2 centre, Vector2 size);   // a solid thing in the box
EB_SCRIPT Entity  Physics2D_OverlapCircle(World *world, Vector2 centre, float radius);

#endif
