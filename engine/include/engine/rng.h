#ifndef ENGINE_RNG_H
#define ENGINE_RNG_H
#include <stdbool.h>
#include <stdint.h>

// A seeded random number generator (PCG32). The same seed gives the same numbers on every
// machine and every build, so dungeons, loot and fights can be replayed and saved. A game may
// keep several streams (one for level layout, one for combat) so that using one does not shift
// the other. Save a stream with Rng_GetState and bring it back with Rng_SetState.
typedef struct { uint64_t state, inc; } Rng;

void     Rng_Seed(Rng *r, uint64_t seed);
void     Rng_SeedStream(Rng *r, uint64_t seed, uint64_t stream);   // stream picks one of 2^63 sequences
uint32_t Rng_U32(Rng *r);
float    Rng_Float(Rng *r);                          // 0 <= x < 1
float    Rng_FloatRange(Rng *r, float lo, float hi); // lo <= x < hi
int      Rng_Int(Rng *r, int lo, int hi);            // lo <= x <= hi, without modulo bias (lo > hi are swapped)
bool     Rng_Chance(Rng *r, float p);                // true with probability p (0..1)
// n dice of 'sides' sides plus a bonus: Rng_Roll(r, 2, 6, 1) is 2d6+1
int      Rng_Roll(Rng *r, int n, int sides, int bonus);
void     Rng_GetState(const Rng *r, uint64_t out[2]);
void     Rng_SetState(Rng *r, const uint64_t in[2]);

#endif
