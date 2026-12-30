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
    float   opacity;    // 0..1 how much of the ground below is hidden; only where clarity is 0
    float   clarity;    // metres one sees into it: 1 a muddy river, 5 a lake, 25 a clear sea. 0: a plain calm sheet
    // The rest needs clarity
    Color   deep_color; // what comes back from its depth
    float   ripples;    // 0..3: small waves
    float   waves;      // metres from the lowest to the highest, about: they lift the surface
    float   wave_length;// metres from one of the largest to the next. They run the way the Wind blows
    Vector2 flow;       // metres a second, x and z: a river
    float   foam;       // 0..1: at the shore and on high waves
    float   caustics;   // 0..2: the moving lines of sunlight on the ground below
} CWater;

extern EB_DATA const TypeInfo CWaterType;

#define WATER_NONE (-1.0e9f)   // LevelAt where there is no water

// The surface height of the highest water over (x, z), or WATER_NONE.
// Needs Scene_UpdateTransforms (it reads WorldTransform).
EB_SCRIPT float Water_LevelAt(const World *world, float x, float z);
// Whether the point is below the surface of some water (inside its sheet).
EB_SCRIPT bool  Water_Contains(const World *world, Vector3 p);
// The height of the surface with its waves at this moment (LevelAt is without them), or WATER_NONE: for things that float.
EB_SCRIPT float Water_WaveAt(const World *world, float x, float z);
// How far below the surface the point is (0 when it is not in water).
EB_SCRIPT float Water_Depth(const World *world, Vector3 p);

// The five waves a sheet is made of at time t: each direction times 2 pi / length (x, z), height, and where it is in its cycle
void Water_Waves(const CWater *w, double t, float out[20]);
// The clear water (clarity above 0) this point is in, or NULL. depth: metres below the surface
const CWater *Water_Around(const World *world, Vector3 p, float *depth);

#endif
