#ifndef ENGINE_WIND_H
#define ENGINE_WIND_H
// Wind: a Wind component on any entity says how the air moves in the scene. Materials with `wind` above 0 (material.h) lean and
// sway with it, their shadows too, and so does Grass. A scene without the component has a light breeze. The first one counts.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/script_bind.h"
#include <raylib.h>

typedef struct {
    float direction;       // degrees around the vertical it blows towards: 0 is +z, 90 is +x
    float strength;        // 0 still, 0.5 a breeze, 1 windy, 2 a storm
    float gusts;           // 0..1: 0 blows evenly, 1 comes and goes
    float speed;           // how quickly things sway (1 as in nature)
} CWind;

extern EB_DATA const TypeInfo CWindType;

EB_SCRIPT Vector3 Wind_At(const World *world, Vector3 position);     // direction times strength now, gusts included: for smoke, flags and sails of the game's own
#endif
