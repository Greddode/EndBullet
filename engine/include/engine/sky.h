#ifndef ENGINE_SKY_H
#define ENGINE_SKY_H
// The sky: a Sky component on any entity (the first found is used) fills the background
// with a colour or a panorama picture (equirectangular, 2:1, like most free sky images).
// Its colour is also the distance fog's colour. Without one, the background is the
// clear colour. Scene_Lighting (scene_render.h) draws it, before everything else.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include <raylib.h>

typedef enum { SKY_COLOR, SKY_PICTURE } SkyMode;

typedef struct {
    int32_t mode;            // SkyMode
    Color   color;           // the sky (Color) and the fog (both)
    char    texture[128];    // the panorama (Picture)
    Color   tint;            // multiplies the panorama
    float   rotation;        // degrees about the up axis
} CSky;

extern EB_DATA const TypeInfo CSkyType;

// The sky in w (NULL if none)
const CSky *Sky_Find(const World *world);
// Draws w's sky around eye with the current view and projection, without depth, and sets
// the fog colour; does nothing without a Sky. root: the folder its texture path is
// relative to (the project), or NULL.
void Sky_Draw(const World *world, const char *root, Vector3 eye);
#endif
