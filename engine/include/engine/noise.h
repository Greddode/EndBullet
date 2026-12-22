#ifndef ENGINE_NOISE_H
#define ENGINE_NOISE_H
#include "engine/script_bind.h"
#include <stdint.h>

// Deterministic noise: the same inputs and seed give the same answer on every machine.
EB_SCRIPT void     Noise_SetSeed(uint32_t seed);   // a different seed gives a different world
EB_SCRIPT uint32_t Noise_Seed(void);
EB_SCRIPT float    Noise_Value3(float x, float y, float z);              // range -1..1
EB_SCRIPT float    Noise_Fractal3(float x, float y, float z, int octaves);   // layered, range -1..1
#endif
