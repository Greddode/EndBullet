#ifndef ENGINE_EXTRA_PASS_H
#define ENGINE_EXTRA_PASS_H
// An ExtraPass on an entity with a Model draws that model once more, in another colour or material: an outline around what is
// picked, a silhouette that shows through walls, frost or a shield over the surface. No code needed; for drawing of your own see
// hooks.h.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include <raylib.h>

typedef enum {
    EXTRA_PASS_OUTLINE,          // a rim of 'width' around it (sharp-edged models show gaps at their corners: smooth normals look best)
    EXTRA_PASS_HIDDEN,           // only where something solid is in front of it
    EXTRA_PASS_OVER,             // over its surface, 'width' above it
    EXTRA_PASS_ALWAYS            // over everything
} ExtraPassMode;

typedef struct {
    bool    enabled;
    int32_t mode;                // ExtraPassMode
    Color   color;               // flat, unlit; times the material's when there is one
    char    material[128];       // a .mat to draw with; "" = the colour alone
    float   width;               // metres
} CExtraPass;

extern EB_DATA const TypeInfo CExtraPassType;
#endif
