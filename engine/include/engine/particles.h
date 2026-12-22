#ifndef ENGINE_PARTICLES_H
#define ENGINE_PARTICLES_H
// Particles: a Particles component on any entity makes it an emitter (smoke, sparks, dust,
// fog, rain). Each particle is a camera-facing quad that moves, grows, turns and changes
// colour over its life.
//
// Particles_Update moves them and spawns new ones; Particles_Draw draws them after the
// scene's solid things (between BeginMode3D and EndMode3D, with the same camera). The
// particles themselves are not part of the component: they live here, one emitter per
// entity, and go when the entity or its component does.
//
// Fog: Particles_FogPreset gives a box of big, slow, faint puffs.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include <raylib.h>
#include <stdbool.h>

#define PARTICLES_MAX 4096           // per emitter

typedef enum { PARTICLE_SHAPE_POINT, PARTICLE_SHAPE_SPHERE, PARTICLE_SHAPE_BOX } ParticleShape;
typedef enum { PARTICLE_BLEND_ALPHA, PARTICLE_BLEND_ADDITIVE } ParticleBlend;

typedef struct {
    bool    emitting;
    float   rate;            // particles per second
    int32_t max;             // alive at once (up to PARTICLES_MAX)
    int32_t burst;           // spawned at once when the emitter starts
    float   duration;        // seconds it emits for (0: for ever)
    bool    loop;            // start again when the duration is over
    bool    prewarm;         // start as if it had been running a while
    bool    world_space;     // particles stay where they were born when the entity moves
    int32_t shape;           // ParticleShape: where they are born
    Vector3 shape_size;      // box: width, height, depth; sphere: x is the radius
    Vector3 direction;       // the way they move, in the entity's space
    float   speed;           // metres per second
    float   spread;          // degrees off the direction, at random
    float   gravity;         // 1 = falls like a stone, negative rises
    float   drag;            // how fast they slow down
    float   life_min, life_max;      // seconds
    float   size_start, size_end;    // metres
    float   spin;            // degrees per second, at random up to this either way
    Color   color_start, color_end;
    float   fade_in, fade_out;       // parts of the life (0..1) to fade in and out over
    char    texture[128];    // a picture (empty: a soft round dot)
    int32_t blend;           // ParticleBlend
    bool    lit;             // darker when the scene's sun and sky are darker
    bool    fogged;          // the scene's distance fog covers them like everything else
} CParticles;

extern EB_DATA const TypeInfo CParticlesType;

CParticles Particles_FogPreset(void);

void Particles_Update(World *world, float dt);
// textures: the folder texture paths are relative to (the project), or NULL
void Particles_Draw(const World *world, Camera3D cam, const char *root);
void Particles_Restart(const World *world, Entity entity);   // clears it and starts from the beginning
int  Particles_Alive(const World *world, Entity entity);     // particles alive now
void Particles_Clear(void);                         // every emitter (another scene)
void Particles_Unload(void);                        // and the GPU texture, at shutdown
#endif
