#ifndef ENGINE_DECAL_H
#define ENGINE_DECAL_H
// Decals: a material laid over whatever is there. A Decal component is a box; the solid surfaces inside it (models, terrain,
// voxel worlds) are painted with the material's colour, bumps, roughness and glow, under the scene's lights: posters, blood, cracks,
// tyre tracks, bullet holes, puddles.
//
// It is laid on along the box's own down (-Y): with no rotation, onto the ground; the picture's top is the box's -Z. The albedo
// map's alpha is its outline. Surfaces that lean more than 'angle' away from the box's up are left out, so a decal on the floor does
// not smear down a wall.
//
// Decals do not go on see-through things, water, animated models, and models with Model.no_decals. The rest of a frame's picture needs
// the scene's depth for them, so a scene with a Decal is drawn through the post-processing images (postfx.h), like one with a
// PostFx. Reflection probes do not show them; screen reflections do. Terrain has a cheaper kind for flat marks (terrain.h).
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/script_bind.h"
#include <raylib.h>

typedef struct {
    char    material[128];       // a .mat; "" = a plain colour. Its own shader, relief, clear coat and detail maps are not used
    Color   color;               // times the material's
    Vector3 size;                // metres: width, how deep it reaches, height (turned and scaled with the entity)
    float   opacity;             // 0..1
    float   angle;               // degrees a surface may lean away
    float   draw_distance;       // metres (0: always drawn); it fades out over the last fifth
    int32_t order;               // higher is laid over lower
    float   seconds;             // > 0: it goes away this long after it appeared, entity and all (in the running game)
    float   fade;                // seconds it takes to fade out at the end of that
    float   age;                 // seconds so far
} CDecal;

extern EB_DATA const TypeInfo CDecalType;

// A new entity with a Decal lying on a surface: at a point, on a surface facing 'normal' (a raycast gives both), 'size' metres
// across, turned 'turn' degrees, gone after 'seconds' (0: stays).
EB_SCRIPT Entity Decal_Place(World *world, const char *material, Vector3 at, Vector3 normal, float size, float turn, float seconds);
void Decals_Update(World *world, float dt);      // ages the ones with a time and removes them (the runtime calls it)
int  Decals_Drawn(void);                         // in the last frame
#endif
