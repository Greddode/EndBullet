#ifndef ENGINE_GRASS_H
#define ENGINE_GRASS_H
// Grass: a Grass component covers the ground around the camera with blades, or with copies of a small model (flowers, ferns, stones),
// where a layer of the terrain is painted. Nothing is placed by hand and nothing is saved: paint the ground and it grows. It bends in
// the scene's Wind (wind.h). It takes shadows but casts none, and nothing collides with it.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/script_bind.h"
#include <raylib.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int32_t layer;              // the terrain layer it grows on; -1: everywhere
    float   density;            // tufts to a square metre (16 blades each), or copies of the model
    float   distance;           // metres it is drawn to; it thins out on the way
    Vector2 height;             // metres, from the shortest to the tallest (for a model: its size, times)
    float   blade_width;        // metres
    Color   color_a, color_b;   // each tuft has a colour between these, in patches
    float   wind;               // 0..1 how far it leans
    float   max_slope;          // degrees: none on steeper ground
    Vector2 area;               // metres around the entity; (0, 0): the whole terrain. Without a terrain it stands at the entity's height
    char    model[128];         // "": blades
    char    material[128];      // for the model ("": its own)
    int32_t seed;
} CGrass;

extern EB_DATA const TypeInfo CGrassType;

int Grass_Tufts(void);           // drawn in the last frame, for tests and tuning
#endif
