#ifndef ENGINE_CHARACTER_H
#define ENGINE_CHARACTER_H
#include <stdbool.h>
#include <raylib.h>
#include "engine/ecs.h"

struct PhysicsWorld;

// Characters as components: a CharacterController walks its entity over the physics world
// (the capsule of physics.h: slopes, steps, ground check, jumping, gravity), and a
// FollowCamera puts a camera entity behind it (third person) or in its head (first person).
// The game runtime updates both after physics each frame (game_runtime.h).
//
// The entity's Transform position is the character's FEET. Give it a Capsule Collider too
// if rigid bodies should bump into it (the controller leaves its own entity out of its
// queries). Both entities should be scene roots.
//
// CONTROL. With player_input on, it reads WASD / arrow keys (relative to the FollowCamera
// that follows it), Shift to run and Space to jump. Otherwise set its move / run / jump from
// Lua or the game each frame:
//     local cc = self.world:get(self.entity, "CharacterController")
//     cc.move = vector3(0, 0, -1)   -- direction on the ground, length up to 1
//     cc.jump = true             -- jumps if grounded; cleared after each update
// and read grounded, velocity and vertical_speed back. A FollowCamera turns with the mouse
// while the right button is held (or always, when the cursor is hidden); its yaw and pitch
// can be set from Lua too.

typedef struct {
    float   radius, height, step_height, max_slope;    // the capsule; max_slope in radians
    float   walk_speed, run_speed, jump_speed;         // m/s
    float   acceleration;                              // m/s^2 towards the wanted speed (0: at once)
    float   gravity_scale;                             // times the physics world's gravity
    bool    player_input;                              // keyboard control (see above)
    bool    face_move;                                 // turn to face the way it walks
    // Control (not saved)
    Vector3 move;
    bool    run, jump;
    // State (not saved)
    Vector3 velocity;
    float   vertical_speed;
    bool    grounded;
} CCharacter;                                          // "CharacterController"

typedef enum { FOLLOW_THIRD_PERSON, FOLLOW_FIRST_PERSON, FOLLOW_MODE_COUNT } FollowMode;

typedef struct {
    Entity  target;          // the character it follows
    int32_t mode;            // FollowMode
    float   distance;        // third person: metres behind
    float   height;          // eyes / pivot above the target's feet
    float   sensitivity;     // radians per pixel of mouse movement
    bool    collide;         // third person: comes closer instead of going through walls
    float   yaw, pitch;      // where it looks (not saved; starts behind the target)
    bool    started;         // (not saved)
    bool    started_y;
    float   eye_y;           // the smoothed height of the pivot, so steps do not make the picture jerk (not saved)
} CFollowCamera;                                       // "FollowCamera"

extern EB_DATA const TypeInfo CCharacterType, CFollowCameraType;

typedef struct { ComponentId character, follow_camera; } CharacterIds;
CharacterIds Character_Register(World *world);             // harmless if already there

// Moves every CharacterController (after Physics_Step), then places every FollowCamera.
// Transforms must be up to date; WorldTransforms are left for Scene_UpdateTransforms.
void Character_Update(World *world, struct PhysicsWorld *physics, float dt);
void FollowCamera_Update(World *world, const struct PhysicsWorld *physics, float dt);

#endif
