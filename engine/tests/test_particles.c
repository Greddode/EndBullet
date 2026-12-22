// Particles: spawn rate, burst, the cap, death, prewarm, and emitters going with their component.
#include "test.h"
#include "engine/particles.h"
#include "engine/scene.h"

static Entity emitter(World *world, CParticles **out) {
    Entity entity = Scene_Create(world, "P", ENTITY_NULL);
    CParticles *p = World_AddRaw(world, entity, World_FindComponent(world, "Particles"));
    Reflect_SetDefaults(&CParticlesType, p);
    Scene_UpdateTransforms(world);
    *out = p;
    return entity;
}

TEST(rate_and_life) {
    World *world = World_Create();
    Scene_Register(world);
    CParticles *p;
    Entity entity = emitter(world, &p);
    p->rate = 10; p->life_min = p->life_max = 1.0f; p->burst = 0;
    for (int i = 0; i < 5; i++) Particles_Update(world, 0.1f);         // half a second at 10 a second
    CHECK_EQ_INT(Particles_Alive(world, entity), 5);
    for (int i = 0; i < 20; i++) Particles_Update(world, 0.1f);        // steady: ten born, ten die each second
    CHECK(Particles_Alive(world, entity) >= 9 && Particles_Alive(world, entity) <= 11);
    p->emitting = false;
    for (int i = 0; i < 12; i++) Particles_Update(world, 0.1f);
    CHECK_EQ_INT(Particles_Alive(world, entity), 0);
    World_Destroy(world);
    Particles_Clear();
}

TEST(burst_cap_and_removal) {
    World *world = World_Create();
    Scene_Register(world);
    CParticles *p;
    Entity entity = emitter(world, &p);
    p->rate = 0; p->burst = 50; p->max = 20; p->life_min = p->life_max = 5;
    Particles_Update(world, 0.1f);
    CHECK_EQ_INT(Particles_Alive(world, entity), 20);                       // the burst is capped
    Particles_Restart(world, entity);
    p->max = 100;
    Particles_Update(world, 0.1f);
    CHECK_EQ_INT(Particles_Alive(world, entity), 50);
    World_Remove(world, entity, World_FindComponent(world, "Particles"));
    Particles_Update(world, 0.1f);
    CHECK_EQ_INT(Particles_Alive(world, entity), 0);                        // the emitter went with it
    World_Destroy(world);
    Particles_Clear();
}

TEST(prewarm_fog) {
    World *world = World_Create();
    Scene_Register(world);
    CParticles *p;
    Entity entity = emitter(world, &p);
    *p = Particles_FogPreset();
    Particles_Update(world, 0.016f);
    CHECK(Particles_Alive(world, entity) > 50);                             // already full of puffs
    World_Destroy(world);
    Particles_Clear();
}

int main(void) {
    RUN(rate_and_life);
    RUN(burst_cap_and_removal);
    RUN(prewarm_fog);
    return TEST_RESULT();
}
