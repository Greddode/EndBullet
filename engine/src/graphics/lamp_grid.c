// Which lamps reach which place (lamp_grid.h)
#include "graphics/lamp_grid.h"
#include "engine/lighting.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

#define CELLS_1 (LAMP_NX * LAMP_NY * LAMP_NZ)
#define PAIRS   ((LAMP_ROWS * LAMP_WIDTH - LAMP_CELLS - LIGHT_MAX * LAMP_TEXELS - LAMP_CELLS) * 4)      // (a list may leave part of its last texel empty)

static const int N[3] = { LAMP_NX, LAMP_NY, LAMP_NZ };
static uint32_t pairs[PAIRS];           // cell << 12 | lamp

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// How far v is from the cell i's stretch; the outer cells of the largest box go on for ever
static float gap(float v, int i, int n, float size, bool last) {
    float lo = (float)i * size, hi = lo + size;
    if (last && i == 0 && v < hi) return 0;
    if (last && i == n - 1 && v > lo) return 0;
    return v < lo ? lo - v : v > hi ? v - hi : 0;
}

// The pairs of cells and lamps with cells of this size; -1: too many
static int bin(const LampReach *lamps, int count, const LampGrid *g) {
    int n = 0;
    for (int l = 0; l < LAMP_LEVELS; l++) {
        const float *o = g->level[l];
        float size = o[3];
        bool last = l == LAMP_LEVELS - 1;
        for (int k = 0; k < count; k++) {
            float r = lamps[k].reach + 0.01f + size * 1e-3f;
            float p[3] = { lamps[k].at.x - o[0], lamps[k].at.y - o[1], lamps[k].at.z - o[2] };
            int lo[3], hi[3];
            bool out = false;
            for (int a = 0; a < 3; a++) {
                float from = floorf((p[a] - r) / size), to = floorf((p[a] + r) / size);
                if (!last && (to < 0 || from >= (float)N[a])) out = true;
                lo[a] = (int)fminf(fmaxf(from, 0), (float)(N[a] - 1));
                hi[a] = (int)fminf(fmaxf(to, 0), (float)(N[a] - 1));
            }
            if (out) continue;
            for (int y = lo[1]; y <= hi[1]; y++) {
                float dy = gap(p[1], y, N[1], size, last);
                for (int z = lo[2]; z <= hi[2]; z++) {
                    float dz = gap(p[2], z, N[2], size, last);
                    for (int x = lo[0]; x <= hi[0]; x++) {
                        float dx = gap(p[0], x, N[0], size, last);
                        if (dx * dx + dy * dy + dz * dz > r * r) continue;
                        if (n == PAIRS) return -1;
                        pairs[n++] = (uint32_t)(l * CELLS_1 + y * LAMP_NX * LAMP_NZ + z * LAMP_NX + x) << 12 | (uint32_t)k;
                    }
                }
            }
        }
    }
    return n;
}

void LampGrid_Build(const LampReach *lamps, int count, Vector3 eye, float *table, LampGrid *g) {
    static int many[LAMP_CELLS], at[LAMP_CELLS];
    count = clampi(count, 0, LIGHT_MAX);
    float e[3] = { eye.x, eye.y, eye.z };
    int n = -1;
    for (float base = 4; n < 0; base *= 2) {                // (hundreds of lamps that reach far: larger cells, so fewer lists)
        float size = base;
        for (int l = 0; l < LAMP_LEVELS; l++, size *= 3) {  // the boxes move in whole cells: the table stays the same for small steps
            for (int a = 0; a < 3; a++) g->level[l][a] = (floorf(e[a] / size + 0.5f) - (float)(N[a] / 2)) * size;
            g->level[l][3] = size;
        }
        n = bin(lamps, count, g);
        if (n < 0 && base > 1e6f) n = 0;                    // (cannot be: by then a lamp is in a few cells only)
    }
    memset(many, 0, sizeof many);
    for (int i = 0; i < n; i++) many[pairs[i] >> 12]++;
    int next = LAMP_CELLS + count * LAMP_TEXELS;
    for (int c = 0; c < LAMP_CELLS; c++) {
        memcpy(table + c * 4, (float[4]){ (float)(next % LAMP_WIDTH), (float)(next / LAMP_WIDTH), (float)many[c], 0 }, 16);
        at[c] = next * 4;
        next += (many[c] + 3) / 4;
    }
    g->rows = (next + LAMP_WIDTH - 1) / LAMP_WIDTH;
    size_t lists = (size_t)(LAMP_CELLS + count * LAMP_TEXELS) * 4;
    memset(table + lists, 0, ((size_t)g->rows * LAMP_WIDTH * 4 - lists) * sizeof *table);
    for (int i = 0; i < n; i++) table[at[pairs[i] >> 12]++] = (float)(pairs[i] & 0xFFF);
}

int LampGrid_Cell(const LampGrid *g, Vector3 p) {
    float v[3] = { p.x, p.y, p.z };
    for (int l = 0; l < LAMP_LEVELS; l++) {
        float c[3];
        bool in = true;
        for (int a = 0; a < 3; a++) {
            c[a] = floorf((v[a] - g->level[l][a]) / g->level[l][3]);
            if (l == LAMP_LEVELS - 1) c[a] = fminf(fmaxf(c[a], 0), (float)(N[a] - 1));
            if (c[a] < 0 || c[a] >= (float)N[a]) in = false;
        }
        if (in) return l * CELLS_1 + (int)c[1] * LAMP_NX * LAMP_NZ + (int)c[2] * LAMP_NX + (int)c[0];
    }
    return 0;
}
