#include "engine/rng.h"

#define MULT 6364136223846793005ULL

uint32_t Random_U32(Random *r) {
    uint64_t old = r->state;
    r->state = old * MULT + (r->inc | 1);
    uint32_t xorshifted = (uint32_t)(((old >> 18u) ^ old) >> 27u);
    uint32_t rot = (uint32_t)(old >> 59u);
    return (xorshifted >> rot) | (xorshifted << ((32u - rot) & 31u));
}

void Random_SeedStream(Random *r, uint64_t seed, uint64_t stream) {
    r->state = 0;
    r->inc = (stream << 1u) | 1u;
    Random_U32(r);
    r->state += seed;
    Random_U32(r);
}

void Random_Seed(Random *r, uint64_t seed) { Random_SeedStream(r, seed, 54); }

float Random_Float(Random *r) { return (float)(Random_U32(r) >> 8) * (1.0f / 16777216.0f); }

float Random_FloatRange(Random *r, float lo, float hi) { return lo + (hi - lo) * Random_Float(r); }

int Random_Int(Random *r, int lo, int hi) {
    if (lo > hi) { int t = lo; lo = hi; hi = t; }
    uint32_t span = (uint32_t)((int64_t)hi - (int64_t)lo + 1);
    if (span == 0) return (int)Random_U32(r);                 // the whole int range
    uint32_t limit = (0u - span) % span;                    // reject the biased low values
    uint32_t x;
    do x = Random_U32(r); while (x < limit);
    return (int)((int64_t)lo + (int64_t)(x % span));
}

bool Random_Chance(Random *r, float p) { return p >= 1.0f || (p > 0.0f && Random_Float(r) < p); }

int Random_Roll(Random *r, int n, int sides, int bonus) {
    int sum = bonus;
    for (int i = 0; i < n && sides > 0; i++) sum += Random_Int(r, 1, sides);
    return sum;
}

void Random_GetState(const Random *r, uint64_t out[2]) { out[0] = r->state; out[1] = r->inc; }
void Random_SetState(Random *r, const uint64_t in[2]) { r->state = in[0]; r->inc = in[1] | 1u; }
