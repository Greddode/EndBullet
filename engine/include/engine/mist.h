#ifndef ENGINE_MIST_H
#define ENGINE_MIST_H
// Volumetric fog: air that light shows in. The sun makes shafts between trees and through windows, a spot light has a cone, a
// street lamp a glow, and shadows fall through it.
//
// A PostFx with Mist on (postfx.h) fills the scene with it: how dense, lying low over the ground or everywhere, even or in
// patches that drift. A MistVolume is a box that has more of it: a swamp, a smoky room, steam. With a density below 0 it takes
// some away: a house without mist in a misty street. It needs a PostFx with Mist on, whose own density may be 0.
//
// It is worked out from the picture, up to mist_distance metres from the camera; the PostFx's fog is for what lies further away.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include <raylib.h>

typedef struct {
    Vector3 size;            // the box around the entity, metres (turned and scaled with it)
    float   density;         // added to the mist's there: 0.1 hides what is 20 metres off; below 0 takes away
    Color   color;
    float   blend;           // metres over which it begins, inside the box's sides
} CMistVolume;
extern EB_DATA const TypeInfo CMistVolumeType;

#define MIST_VOLUMES 8       // used at a time: the nearest to the camera
#endif
