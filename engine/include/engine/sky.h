#ifndef ENGINE_SKY_H
#define ENGINE_SKY_H
// The sky: a Sky component on any entity (the first found is used) fills the background
// with a colour, a panorama picture (equirectangular, 2:1, like most free sky images) or a
// gradient from the horizon to the top, with the sun (the Directional light) in it.
// Its colour is also the distance fog's colour. Without one, the background is the
// clear colour. Scene_Lighting (scene_render.h) draws it, before everything else.
//
// With 'light' above 0 the sky also lights the scene, in place of the Directional light's
// flat ambient colour: each surface gets the light of the part of the sky (or ground) it
// faces, and shiny ones reflect it. Rooms and caves need a ReflectionProbe
// (reflection_probe.h), or the sky lights them too.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include <raylib.h>

typedef enum { SKY_COLOR, SKY_PICTURE, SKY_GRADIENT } SkyMode;

typedef struct CSky {
    int32_t mode;            // SkyMode
    Color   color;           // the sky (Color), its horizon (Gradient), and the fog (all)
    char    texture[128];    // the panorama (Picture)
    Color   tint;            // multiplies the panorama
    float   rotation;        // degrees about the up axis
    Color   top;             // straight up (Gradient)
    Color   ground;          // below the horizon (Gradient; the others: only as light from below)
    float   sun_size;        // degrees across, 0 = no disc (Gradient)
    float   sun_glow;        // the brightness around the sun (Gradient)
    float   light;           // how much the sky lights the scene; 0 = not at all, the Directional light's ambient does
    float   reflections;     // how strong the sky's reflections are (1: a mirror shows it as it is); only with 'light' above 0
} CSky;

extern EB_DATA const TypeInfo CSkyType;

// The sky in w (NULL if none)
const CSky *Sky_Find(const World *world);
// Draws w's sky around eye with the current view and projection, without depth, and sets
// the fog colour; does nothing without a Sky. root: the folder its texture path is
// relative to (the project), or NULL.
void Sky_Draw(const World *world, const char *root, Vector3 eye);
#endif
