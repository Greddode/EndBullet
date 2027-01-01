// Random numbers: a small PCG32 generator of our own, seeded by SetRandomSeed and by the clock
// when no seed was set.
#include "raylib.h"
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

static uint64_t g_state;
static uint64_t g_inc = 1442695040888963407ULL | 1;
static int g_seeded;

static uint32_t next32(void)
{
    if (!g_seeded) SetRandomSeed((unsigned int)time(NULL) ^ (unsigned int)clock());
    uint64_t old = g_state;
    g_state = old * 6364136223846793005ULL + g_inc;
    uint32_t xs = (uint32_t)(((old >> 18u) ^ old) >> 27u);
    uint32_t rot = (uint32_t)(old >> 59u);
    return (xs >> rot) | (xs << ((-rot) & 31));
}

void SetRandomSeed(unsigned int seed)
{
    g_seeded = 1;
    g_state = 0;
    next32();
    g_state += seed;
    next32();
}

// Uniform value in [0, n) without modulo bias (n > 0).
static uint32_t below(uint32_t n)
{
    uint32_t threshold = (uint32_t)(0u - n) % n;
    for (;;) {
        uint32_t r = next32();
        if (r >= threshold) return r % n;
    }
}

int GetRandomValue(int min, int max)
{
    if (min > max) { int t = min; min = max; max = t; }
    uint64_t span = (uint64_t)((int64_t)max - (int64_t)min) + 1;
    if (span > 0xFFFFFFFFu) return (int)((int64_t)min + (int64_t)next32());
    return (int)((int64_t)min + (int64_t)below((uint32_t)span));
}

int *LoadRandomSequence(unsigned int count, int min, int max)
{
    if (count == 0) return NULL;
    if (min > max) { int t = min; min = max; max = t; }
    uint64_t span = (uint64_t)((int64_t)max - (int64_t)min) + 1;
    if (count > span) return NULL;
    int *out = (int *)malloc(count * sizeof(int));
    if (!out) return NULL;
    // Floyd's algorithm with a membership check by linear scan on small counts,
    // a partial shuffle of the whole range otherwise.
    if (span <= (1u << 22)) {
        int *all = (int *)malloc((size_t)span * sizeof(int));
        if (!all) { free(out); return NULL; }
        for (uint64_t i = 0; i < span; i++) all[i] = min + (int)i;
        for (unsigned int i = 0; i < count; i++) {
            uint32_t j = i + below((uint32_t)(span - i));
            int t = all[i]; all[i] = all[j]; all[j] = t;
            out[i] = all[i];
        }
        free(all);
    } else {
        for (unsigned int i = 0; i < count; i++) {
            int v; int dup;
            do {
                v = GetRandomValue(min, max); dup = 0;
                for (unsigned int k = 0; k < i; k++) if (out[k] == v) { dup = 1; break; }
            } while (dup);
            out[i] = v;
        }
    }
    return out;
}

void UnloadRandomSequence(int *sequence) { free(sequence); }
