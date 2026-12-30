#ifndef ENGINE_LIGHT_VOLUME_INTERNAL_H
#define ENGINE_LIGHT_VOLUME_INTERNAL_H
// A baked box in memory: for each point, the light on a matte surface facing +X, -X, +Y, -Y, +Z and -Z (of the world),
// four bytes each: red, green, blue and a power of two they are multiplied by (0: the point lies inside something; 160 and up: it does too, and has its neighbours' light, for the power less 64).
#include "engine/light_volume.h"
#include <stdint.h>

typedef struct {
    int      n[3];           // points each way; x is the quickest, then z, then y
    float    offset;         // metres a surface is looked up in front of itself
    uint8_t *texel;          // [6][ny][nz][nx][4], the direction the slowest
} LightGrid;

typedef struct {
    Entity entity;
    const CLightVolume *v;
    const LightGrid *grid;
    unsigned stamp;          // changes when the file is read again
    Vector3 pos, axis[3], half;
} LightBox;

// The boxes in use: those with a file, nearest four to eye, smallest first
int  LightVolume_Gather(const World *world, ModelCache *c, Vector3 eye, LightBox out[LIGHT_VOLUMES]);
bool LightVolume_Any(const World *world);       // something is baked: 'baked' lamps need not be drawn as well
void LightVolume_Unload(void);
Vector3 LightVolume_Decode(const uint8_t t[4]);
void    LightVolume_Encode(Vector3 c, uint8_t t[4]);
bool LightGrid_Save(const LightGrid *g, const char *full);

// What a bake sees of the scene's models (scene_render.c)
typedef struct { float color[4], emission[3], cut; int color_map, emission_map; bool two_sided; } BakeSurface;   // maps: a texture id, 0 none
typedef struct { Vector3 p[3]; float uv[3][2]; Color tint; int surface; } BakeTriangle;
typedef struct { BakeTriangle *tri; int tri_n, tri_cap; BakeSurface *surface; int surface_n, surface_cap; bool failed; } BakeScene;
void Scene_BakeModels(const World *world, ModelCache *c, BoundingBox reach, BakeScene *out);
bool BakeScene_Add(BakeScene *s, BakeTriangle t);
int  BakeScene_Surface(BakeScene *s, BakeSurface m);        // its index
#endif
