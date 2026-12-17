#include "engine/rng.h"

#define MULT 6364136223846793005ULL

uint32_t Rng_U32(Rng *r) {
    uint64_t old = r->state;
    r->state = old * MULT + (r->inc | 1);
    uint32_t xorshifted = (uint32_t)(((old >> 18u) ^ old) >> 27u);
    uint32_t rot = (uint32_t)(old >> 59u);
    return (xorshifted >> rot) | (xorshifted << ((32u - rot) & 31u));
}

void Rng_SeedStream(Rng *r, uint64_t seed, uint64_t stream) {
    r->state = 0;
    r->inc = (stream << 1u) | 1u;
    Rng_U32(r);
    r->state += seed;
    Rng_U32(r);
}

void Rng_Seed(Rng *r, uint64_t seed) { Rng_SeedStream(r, seed, 54); }

float Rng_Float(Rng *r) { return (float)(Rng_U32(r) >> 8) * (1.0f / 16777216.0f); }

float Rng_FloatRange(Rng *r, float lo, float hi) { return lo + (hi - lo) * Rng_Float(r); }

int Rng_Int(Rng *r, int lo, int hi) {
    if (lo > hi) { int t = lo; lo = hi; hi = t; }
    uint32_t span = (uint32_t)((int64_t)hi - (int64_t)lo + 1);
    if (span == 0) return (int)Rng_U32(r);                 // the whole int range
    uint32_t limit = (0u - span) % span;                    // reject the biased low values
    uint32_t x;
    do x = Rng_U32(r); while (x < limit);
    return (int)((int64_t)lo + (int64_t)(x % span));
}

bool Rng_Chance(Rng *r, float p) { return p >= 1.0f || (p > 0.0f && Rng_Float(r) < p); }

int Rng_Roll(Rng *r, int n, int sides, int bonus) {
    int sum = bonus;
    for (int i = 0; i < n && sides > 0; i++) sum += Rng_Int(r, 1, sides);
    return sum;
}

void Rng_GetState(const Rng *r, uint64_t out[2]) { out[0] = r->state; out[1] = r->inc; }
void Rng_SetState(Rng *r, const uint64_t in[2]) { r->state = in[0]; r->inc = in[1] | 1u; }
