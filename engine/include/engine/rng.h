#ifndef ENGINE_RNG_H
#define ENGINE_RNG_H
#include <stdbool.h>
#include <stdint.h>

// A seeded random number generator (PCG32). The same seed gives the same numbers on every
// machine and every build, so dungeons, loot and fights can be replayed and saved. A game may
// keep several streams (one for level layout, one for combat) so that using one does not shift
// the other. Save a stream with Random_GetState and bring it back with Random_SetState.
typedef struct { uint64_t state, inc; } Random;

void     Random_Seed(Random *r, uint64_t seed);
void     Random_SeedStream(Random *r, uint64_t seed, uint64_t stream);   // stream picks one of 2^63 sequences
uint32_t Random_U32(Random *r);
float    Random_Float(Random *r);                          // 0 <= x < 1
float    Random_FloatRange(Random *r, float lo, float hi); // lo <= x < hi
int      Random_Int(Random *r, int lo, int hi);            // lo <= x <= hi, without modulo bias (lo > hi are swapped)
bool     Random_Chance(Random *r, float p);                // true with probability p (0..1)
// n dice of 'sides' sides plus a bonus: Random_Roll(r, 2, 6, 1) is 2d6+1
int      Random_Roll(Random *r, int n, int sides, int bonus);
void     Random_GetState(const Random *r, uint64_t out[2]);
void     Random_SetState(Random *r, const uint64_t in[2]);

#endif
