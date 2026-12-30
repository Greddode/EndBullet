#ifndef ENGINE_LIGHTING_H
#define ENGINE_LIGHTING_H
// Lights: a Light component on any entity. Models (with their materials, material.h) and
// terrains are lit by every Light in the scene.
//
//   Directional  the sun: parallel light along the entity's forward (-Z); also sets the
//                scene's ambient light. One is used (the first found).
//   Point        from the entity's position in every direction, fading out at 'range'.
//   Spot         a cone along the entity's forward, 'spot_angle' degrees wide.
//   Area         a glowing rectangle (area_size metres) facing the entity's forward:
//                softer light than a point, for windows, panels and screens.
//
// The nearest LIGHT_MAX (1024) point, spot and area lights to the camera are used each frame. A pixel only pays for
// those whose range reaches its surroundings, so a street or a cave can have hundreds: what counts is how many overlap.
// Keep ranges as short as they look right.
// Without a Directional light the scene keeps the default sun (Terrain_SetLighting).
// Shadows (shadows.h) come from the Directional light.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include <raylib.h>
#include <stdbool.h>

#define LIGHT_MAX 1024

typedef enum { LIGHT_DIRECTIONAL, LIGHT_POINT, LIGHT_SPOT, LIGHT_AREA } LightType;
typedef enum { SHADOWS_OFF, SHADOWS_HARD, SHADOWS_SOFT } LightShadows;
typedef enum { SHADOWS_REALTIME, SHADOWS_BAKED } LightShadowMode;

typedef struct {
    int32_t type;            // LightType
    Color   color;
    float   intensity;
    float   range;           // metres (point, spot, area)
    float   spot_angle;      // degrees, the cone's full width (spot)
    float   spot_softness;   // 0..1: how much of the cone's edge fades (spot)
    Vector2 area_size;       // metres (area)
    Color   ambient;         // the light everything gets from the sky (directional)
    float   ambient_intensity;
    int32_t shadows;         // LightShadows (directional)
    int32_t shadow_mode;     // LightShadowMode (directional)
    float   shadow_strength; // 0..1
    float   shadow_distance; // metres from the camera that realtime shadows cover
    int32_t shadow_cascades; // 1..3: realtime shadows in this many maps, nearer ones covering less ground and so sharper (a depth pass each)
    bool    cast_shadows;    // point and spot lights: things block their light (costs a depth pass per cube face; the
                             // nearest few lights that ask get them; see LOCAL_SHADOW_TILES)
    bool    baked;           // point, spot and area lights: part of the baked light (light_volume.h). Once the scene has any, the
                             // light itself is not drawn any more, so any number of them costs nothing
    float   flare;           // point, spot and area lights: a lens flare this strong, when the PostFx has Flares on
} CLight;

extern EB_DATA const TypeInfo CLightType;

// A new light's intensity for its type: 1 for the sun, brighter for the local lights
float Light_DefaultIntensity(LightType type);

// The scene's lights for this frame: gathered from w's Light components, nearest to eye
// first. Scene_Lighting (scene_render.h) calls it; call it yourself only to light things
// drawn without a scene.
void Lighting_Collect(const World *world, Vector3 eye);
// The directional light in use (false: the default sun). dir is the way the light travels.
bool Lighting_Sun(Vector3 *dir, const CLight **light, Entity *entity);
// Point and spot lights with cast_shadows share an atlas of LOCAL_SHADOW_TILES square maps: a spot light takes one tile, a
// point light six (a cube), the nearest lights first; the rest stay unshadowed.
#define LOCAL_SHADOW_TILES 16
int  Lighting_Count(void);       // point, spot and area lights in use (at most LIGHT_MAX)
int  Lighting_Total(void);       // those in the scene: more than Lighting_Count when some are too far to matter
#endif
