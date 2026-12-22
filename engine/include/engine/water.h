#ifndef ENGINE_WATER_H
#define ENGINE_WATER_H
// Water: a Water component on an entity is a flat sheet of water at that entity's height,
// centred on it, 'size' metres across (x, z). It is see-through and lit by the scene's lights.
// Swimming, wading and splashes are the game's to decide; these questions tell where the water is.
// Several sheets can overlap (a lake and a pond); the highest one wins.
// The sheet has no bottom: its depth at a point is how far the point is below the surface.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/script_bind.h"
#include <raylib.h>

typedef struct {
    Vector2 size;       // metres, x and z; the sheet is centred on the entity
    Color   color;      // the water's tint
    float   opacity;    // 0..1 how much of the ground below is hidden
} CWater;

extern EB_DATA const TypeInfo CWaterType;

#define WATER_NONE (-1.0e9f)   // LevelAt where there is no water

// The surface height of the highest water over (x, z), or WATER_NONE.
// Needs Scene_UpdateTransforms (it reads WorldTransform).
EB_SCRIPT float Water_LevelAt(const World *world, float x, float z);
// Whether the point is below the surface of some water (inside its sheet).
EB_SCRIPT bool  Water_Contains(const World *world, Vector3 p);
// How far below the surface the point is (0 when it is not in water).
EB_SCRIPT float Water_Depth(const World *world, Vector3 p);

#endif
