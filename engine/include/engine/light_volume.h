#ifndef ENGINE_LIGHT_VOLUME_H
#define ENGINE_LIGHT_VOLUME_H
// Baked light: a LightVolume component is a box filled with a grid of points. Baking follows rays from every point through
// the scene and keeps the light that arrives there: the sky's where the sky can be seen, light that bounced off walls and
// ground and took their colour, what glows, and lamps marked 'baked'. Afterwards everything inside the box is lit by it, still
// or moving, models, terrain and water alike, at the same small cost however many lamps and bounces went into it.
//
// It takes the place of the sky's light (sky.h), the Directional light's ambient colour and a reflection probe's light on matte
// surfaces inside its box. The sun and lamps that are not 'baked' still light things themselves, with their own shadows; baking
// adds only what they bounce. Reflections still come from probes and the sky, and the sky's are dimmed where little of it is seen.
//
// What is baked: models that do not move (no Animator, RigidBody or ViewModel; hidden and see-through ones are left out) and
// the terrain. Scatter copies and voxel worlds are not in it. Bake again after changing the scene; until then the old light stays.
//
// Boxes may overlap: the smaller box wins, and 'blend' metres inside its walls it fades into what lies behind. The four
// nearest to the camera are used. Walls thinner than half of 'spacing' can let light through.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/scene_render.h"
#include <raylib.h>

typedef struct {
    Vector3 size;            // the box around the entity, metres (turned and scaled with it)
    float   spacing;         // metres between points
    float   blend;           // metres over which it fades in from the box's walls
    float   intensity;       // multiplies its light
    float   detail;          // metres between fine points on every surface inside (0: none): sharp shadows of baked lamps, dark corners
    int32_t bounces;         // 0: only what comes straight from the sky, glowing things and baked lamps
    int32_t rays;            // from each point: more is smoother and slower to bake
    char    data[128];       // the baked file (.light), "" = not baked yet
} CLightVolume;

extern EB_DATA const TypeInfo CLightVolumeType;

#define LIGHT_VOLUMES       4                // used at a time
#define LIGHT_VOLUME_POINTS 262144           // in one box; a finer spacing than that allows is made coarser
#define LIGHT_VOLUME_EXT    ".light"

#define LIGHT_VOLUME_TILES  65535            // of 8 x 8 fine points each; a finer detail than that allows is made coarser

// How many points a box gets each way (at least 2), and their number
int  LightVolume_Points(const CLightVolume *v, const Matrix *world, int out[3]);

// BAKING. Start copies what it needs from the scene (on the main thread, with the models on the GPU); Step works for about
// 'ms' milliseconds on every core and returns how far it is, 0..1; at 1 it is done. Finish writes the file: set the
// component's data to its path. Then free it, done or not. NULL when the entity has no LightVolume or there is no memory.
struct Terrain;
typedef struct LightBake LightBake;
LightBake *LightBake_Start(const World *world, ModelCache *c, struct Terrain *terrain, Entity volume);
float      LightBake_Step(LightBake *b, float ms);
bool       LightBake_Finish(LightBake *b, const char *full_path);
void       LightBake_Free(LightBake *b);
int        LightBake_Triangles(const LightBake *b);
#endif
