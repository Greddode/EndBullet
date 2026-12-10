// Particles: spawn rate, burst, the cap, death, prewarm, and emitters going with their component.
#include "test.h"
#include "engine/particles.h"
#include "engine/scene.h"

static Entity emitter(World *w, CParticles **out) {
    Entity e = Scene_Create(w, "P", ENTITY_NULL);
    CParticles *p = World_AddRaw(w, e, World_FindComponent(w, "Particles"));
    Reflect_SetDefaults(&CParticlesType, p);
    Scene_UpdateTransforms(w);
    *out = p;
    return e;
}

TEST(rate_and_life) {
    World *w = World_Create();
    Scene_Register(w);
    CParticles *p;
    Entity e = emitter(w, &p);
    p->rate = 10; p->life_min = p->life_max = 1.0f; p->burst = 0;
    for (int i = 0; i < 5; i++) Particles_Update(w, 0.1f);         // half a second at 10 a second
    CHECK_EQ_INT(Particles_Alive(w, e), 5);
    for (int i = 0; i < 20; i++) Particles_Update(w, 0.1f);        // steady: ten born, ten die each second
    CHECK(Particles_Alive(w, e) >= 9 && Particles_Alive(w, e) <= 11);
    p->emitting = false;
    for (int i = 0; i < 12; i++) Particles_Update(w, 0.1f);
    CHECK_EQ_INT(Particles_Alive(w, e), 0);
    World_Destroy(w);
    Particles_Clear();
}

TEST(burst_cap_and_removal) {
    World *w = World_Create();
    Scene_Register(w);
    CParticles *p;
    Entity e = emitter(w, &p);
    p->rate = 0; p->burst = 50; p->max = 20; p->life_min = p->life_max = 5;
    Particles_Update(w, 0.1f);
    CHECK_EQ_INT(Particles_Alive(w, e), 20);                       // the burst is capped
    Particles_Restart(w, e);
    p->max = 100;
    Particles_Update(w, 0.1f);
    CHECK_EQ_INT(Particles_Alive(w, e), 50);
    World_Remove(w, e, World_FindComponent(w, "Particles"));
    Particles_Update(w, 0.1f);
    CHECK_EQ_INT(Particles_Alive(w, e), 0);                        // the emitter went with it
    World_Destroy(w);
    Particles_Clear();
}

TEST(prewarm_fog) {
    World *w = World_Create();
    Scene_Register(w);
    CParticles *p;
    Entity e = emitter(w, &p);
    *p = Particles_FogPreset();
    Particles_Update(w, 0.016f);
    CHECK(Particles_Alive(w, e) > 50);                             // already full of puffs
    World_Destroy(w);
    Particles_Clear();
}

int main(void) {
    RUN(rate_and_life);
    RUN(burst_cap_and_removal);
    RUN(prewarm_fog);
    return TEST_RESULT();
}
