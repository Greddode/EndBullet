// Block compression (blocks.h)
#include "assets/blocks.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

bool Blocks_Is(RenderFormat f) { return f >= RENDER_FORMAT_BC1; }

int Blocks_Levels(int w, int h) {
    int n = 1;
    while (w > 1 || h > 1) { w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1; n++; }
    return n;
}

static int block_bytes(RenderFormat f) { return f == RENDER_FORMAT_BC1 || f == RENDER_FORMAT_BC4 ? 8 : 16; }

size_t Blocks_LevelSize(RenderFormat f, int w, int h) {
    if (!Blocks_Is(f)) return (size_t)w * (size_t)h * 4;
    return (size_t)((w + 3) / 4) * (size_t)((h + 3) / 4) * (size_t)block_bytes(f);
}

size_t Blocks_ChainSize(RenderFormat f, int w, int h, int levels) {
    size_t n = 0;
    for (int i = 0; i < levels; i++) { n += Blocks_LevelSize(f, w, h); w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1; }
    return n;
}

// ---------- One channel (BC4; BC5 is two of them) ----------

static void ramp(int a, int b, int out[8]) {
    out[0] = a; out[1] = b;
    if (a > b) for (int i = 1; i < 7; i++) out[i + 1] = ((7 - i) * a + i * b + 3) / 7;
    else { for (int i = 1; i < 5; i++) out[i + 1] = ((5 - i) * a + i * b + 2) / 5; out[6] = 0; out[7] = 255; }
}

static int fit_channel(const unsigned char v[16], int a, int b, unsigned char pick[16]) {
    int r[8], err = 0;
    ramp(a, b, r);
    for (int i = 0; i < 16; i++) {
        int best = 1 << 30;
        for (int k = 0; k < 8; k++) { int d = v[i] - r[k]; if (d * d < best) { best = d * d; pick[i] = (unsigned char)k; } }
        err += best;
    }
    return err;
}

static void encode_channel(const unsigned char v[16], unsigned char *out) {
    int lo = 255, hi = 0;
    for (int i = 0; i < 16; i++) { if (v[i] < lo) lo = v[i]; if (v[i] > hi) hi = v[i]; }
    unsigned char pick[16] = { 0 };
    int a = hi, b = lo;
    if (hi > lo) {
        int err = fit_channel(v, hi, lo, pick);
        for (int round = 0; round < 2 && err; round++) {               // the two ends that suit the picks best
            float aa = 0, bb = 0, ab = 0, av = 0, bv = 0;
            for (int i = 0; i < 16; i++) {
                float t = pick[i] == 0 ? 0.0f : pick[i] == 1 ? 1.0f : (float)(pick[i] - 1) / 7.0f, s = 1 - t;
                aa += s * s; bb += t * t; ab += s * t; av += s * (float)v[i]; bv += t * (float)v[i];
            }
            float det = aa * bb - ab * ab;
            if (fabsf(det) < 1e-4f) break;
            int na = (int)lroundf((av * bb - bv * ab) / det), nb = (int)lroundf((bv * aa - av * ab) / det);
            na = na < 0 ? 0 : na > 255 ? 255 : na;
            nb = nb < 0 ? 0 : nb > 255 ? 255 : nb;
            if (na <= nb) break;
            unsigned char p2[16];
            int e2 = fit_channel(v, na, nb, p2);
            if (e2 >= err) break;
            err = e2; a = na; b = nb;
            memcpy(pick, p2, sizeof pick);
        }
    }
    out[0] = (unsigned char)a; out[1] = (unsigned char)b;
    uint64_t bits = 0;
    for (int i = 0; i < 16; i++) bits |= (uint64_t)pick[i] << (3 * i);
    for (int i = 0; i < 6; i++) out[2 + i] = (unsigned char)(bits >> (8 * i));
}

static void decode_channel(const unsigned char *in, unsigned char px[16][4], int c) {
    int r[8];
    ramp(in[0], in[1], r);
    uint64_t bits = 0;
    for (int i = 0; i < 6; i++) bits |= (uint64_t)in[2 + i] << (8 * i);
    for (int i = 0; i < 16; i++) px[i][c] = (unsigned char)r[(bits >> (3 * i)) & 7];
}

// ---------- BC7, its mode 6: one line through the colours of the block, 16 steps, 7 bits and a shared low bit an end ----------

static const int weight4[16] = { 0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64 };

typedef struct { int q[2][4], p[2]; unsigned char pick[16]; int err; } Six;

static void fit_six(const unsigned char px[16][4], Six *s, int stop) {
    int e[2][4], r[16][4];
    float d[4], len = 0;
    for (int k = 0; k < 2; k++) for (int c = 0; c < 4; c++) e[k][c] = s->q[k][c] << 1 | s->p[k];
    for (int i = 0; i < 16; i++) for (int c = 0; c < 4; c++) r[i][c] = ((64 - weight4[i]) * e[0][c] + weight4[i] * e[1][c] + 32) >> 6;
    for (int c = 0; c < 4; c++) { d[c] = (float)(e[1][c] - e[0][c]); len += d[c] * d[c]; }
    float inv = len > 0 ? 15.0f / len : 0;
    s->err = 0;
    for (int i = 0; i < 16 && s->err < stop; i++) {
        float t = 0;
        for (int c = 0; c < 4; c++) t += ((float)px[i][c] - (float)e[0][c]) * d[c];
        int at = (int)(t * inv + 0.5f), best = 1 << 30;
        at = at < 0 ? 0 : at > 15 ? 15 : at;
        for (int k = at > 0 ? at - 1 : 0; k <= at + 1 && k < 16; k++) {
            int err = 0;
            for (int c = 0; c < 4; c++) { int x = px[i][c] - r[k][c]; err += x * x; }
            if (err < best) { best = err; s->pick[i] = (unsigned char)k; }
        }
        s->err += best;
    }
}

// The best rounding of two ends: each with either low bit (solid blocks keep an alpha of exactly 255)
static void round_ends(const unsigned char px[16][4], float ends[2][4], bool solid, Six *best) {
    for (int bits = solid ? 3 : 0; bits < 4; bits++) {
        Six s;
        for (int k = 0; k < 2; k++) {
            s.p[k] = bits >> k & 1;
            for (int c = 0; c < 4; c++) {
                int q = (int)floorf((ends[k][c] - (float)s.p[k]) * 0.5f + 0.5f);
                s.q[k][c] = q < 0 ? 0 : q > 127 ? 127 : q;
            }
            if (solid) s.q[k][3] = 127;
        }
        fit_six(px, &s, best->err);
        if (s.err < best->err) *best = s;
    }
}

static void put_bits(unsigned char *out, int *at, unsigned v, int n) {
    for (int i = 0; i < n; i++, ++*at) if (v >> i & 1) out[*at >> 3] |= (unsigned char)(1 << (*at & 7));
}

static void encode_bc7(const unsigned char px[16][4], unsigned char *out) {
    float mean[4] = { 0 }, cov[4][4] = { { 0 } }, axis[4] = { 1, 1, 1, 1 }, ends[2][4];
    bool solid = true;
    for (int i = 0; i < 16; i++) { solid = solid && px[i][3] == 255; for (int c = 0; c < 4; c++) mean[c] += px[i][c] / 16.0f; }
    for (int i = 0; i < 16; i++)
        for (int a = 0; a < 4; a++) for (int b = 0; b < 4; b++) cov[a][b] += ((float)px[i][a] - mean[a]) * ((float)px[i][b] - mean[b]);
    for (int c = 1, k = 0; c < 4; c++) if (cov[c][c] > cov[k][k]) { k = c; memcpy(axis, cov[k], sizeof axis); } else if (c == 1) memcpy(axis, cov[k], sizeof axis);
    for (int round = 0; round < 6; round++) {                          // the direction they spread most in
        float n[4] = { 0 }, m = 0;
        for (int a = 0; a < 4; a++) { for (int b = 0; b < 4; b++) n[a] += cov[a][b] * axis[b]; if (fabsf(n[a]) > m) m = fabsf(n[a]); }
        if (m < 1e-6f) break;
        for (int a = 0; a < 4; a++) axis[a] = n[a] / m;
    }
    float len = 0, lo = 0, hi = 0;
    for (int c = 0; c < 4; c++) len += axis[c] * axis[c];
    if (len > 1e-6f)
        for (int i = 0; i < 16; i++) {
            float t = 0;
            for (int c = 0; c < 4; c++) t += ((float)px[i][c] - mean[c]) * axis[c];
            t /= len;
            if (t < lo) lo = t;
            if (t > hi) hi = t;
        }
    for (int c = 0; c < 4; c++) { ends[0][c] = mean[c] + axis[c] * lo; ends[1][c] = mean[c] + axis[c] * hi; }
    Six best = { .err = 1 << 30 };
    round_ends(px, ends, solid, &best);
    for (int round = 0; round < 2 && best.err > 0; round++) {           // the ends that suit the picks best
        float aa = 0, bb = 0, ab = 0, av[4] = { 0 }, bv[4] = { 0 };
        for (int i = 0; i < 16; i++) {
            float t = (float)weight4[best.pick[i]] / 64.0f, s = 1 - t;
            aa += s * s; bb += t * t; ab += s * t;
            for (int c = 0; c < 4; c++) { av[c] += s * px[i][c]; bv[c] += t * px[i][c]; }
        }
        float det = aa * bb - ab * ab;
        if (fabsf(det) < 1e-4f) break;
        for (int c = 0; c < 4; c++) { ends[0][c] = (av[c] * bb - bv[c] * ab) / det; ends[1][c] = (bv[c] * aa - av[c] * ab) / det; }
        int was = best.err;
        round_ends(px, ends, solid, &best);
        if (best.err >= was) break;
    }
    if (best.pick[0] >= 8) {                                             // the first pixel's top bit is not stored: it must be 0
        for (int c = 0; c < 4; c++) { int t = best.q[0][c]; best.q[0][c] = best.q[1][c]; best.q[1][c] = t; }
        int t = best.p[0]; best.p[0] = best.p[1]; best.p[1] = t;
        for (int i = 0; i < 16; i++) best.pick[i] = (unsigned char)(15 - best.pick[i]);
    }
    memset(out, 0, 16);
    int at = 0;
    put_bits(out, &at, 1u << 6, 7);
    for (int c = 0; c < 4; c++) { put_bits(out, &at, (unsigned)best.q[0][c], 7); put_bits(out, &at, (unsigned)best.q[1][c], 7); }
    put_bits(out, &at, (unsigned)best.p[0], 1);
    put_bits(out, &at, (unsigned)best.p[1], 1);
    for (int i = 0; i < 16; i++) put_bits(out, &at, best.pick[i], i ? 4 : 3);
}

static unsigned get_bits(const unsigned char *in, int *at, int n) {
    unsigned v = 0;
    for (int i = 0; i < n; i++, ++*at) v |= (unsigned)(in[*at >> 3] >> (*at & 7) & 1) << i;
    return v;
}

static bool decode_bc7(const unsigned char *in, unsigned char px[16][4]) {
    int at = 0, e[2][4], p[2];
    if (get_bits(in, &at, 7) != 1u << 6) return false;
    for (int c = 0; c < 4; c++) { e[0][c] = (int)get_bits(in, &at, 7) << 1; e[1][c] = (int)get_bits(in, &at, 7) << 1; }
    p[0] = (int)get_bits(in, &at, 1); p[1] = (int)get_bits(in, &at, 1);
    for (int i = 0; i < 16; i++) {
        int w = weight4[get_bits(in, &at, i ? 4 : 3)];
        for (int c = 0; c < 4; c++) px[i][c] = (unsigned char)(((64 - w) * (e[0][c] | p[0]) + w * (e[1][c] | p[1]) + 32) >> 6);
    }
    return true;
}

// ---------- BC1's colours (BC3 has them too) ----------

static void decode_colours(const unsigned char *in, unsigned char px[16][4], bool holes) {
    int c0 = in[0] | in[1] << 8, c1 = in[2] | in[3] << 8, r[4][4];
    const int five[2] = { c0, c1 };
    for (int k = 0; k < 2; k++) {
        int R = five[k] >> 11, G = five[k] >> 5 & 63, B = five[k] & 31;
        r[k][0] = R << 3 | R >> 2; r[k][1] = G << 2 | G >> 4; r[k][2] = B << 3 | B >> 2; r[k][3] = 255;
    }
    bool four = c0 > c1 || !holes;
    for (int c = 0; c < 4; c++) {
        r[2][c] = four ? (2 * r[0][c] + r[1][c]) / 3 : (r[0][c] + r[1][c]) / 2;
        r[3][c] = four ? (r[0][c] + 2 * r[1][c]) / 3 : 0;
    }
    for (int i = 0; i < 16; i++) {
        const int *from = r[in[4 + i / 4] >> (2 * (i % 4)) & 3];
        for (int c = 0; c < (holes ? 4 : 3); c++) px[i][c] = (unsigned char)from[c];
    }
}

// ---------- Pictures ----------

void Blocks_Encode(RenderFormat f, const unsigned char *rgba, int w, int h, unsigned char *out) {
    for (int by = 0; by < h; by += 4)
        for (int bx = 0; bx < w; bx += 4, out += block_bytes(f)) {
            unsigned char px[16][4], v[16];
            for (int i = 0; i < 16; i++) {
                int x = bx + i % 4 < w ? bx + i % 4 : w - 1, y = by + i / 4 < h ? by + i / 4 : h - 1;
                memcpy(px[i], rgba + ((size_t)y * (size_t)w + (size_t)x) * 4, 4);
            }
            if (f == RENDER_FORMAT_BC7) { encode_bc7((const unsigned char (*)[4])px, out); continue; }
            for (int c = 0; c < (f == RENDER_FORMAT_BC5 ? 2 : 1); c++) {
                for (int i = 0; i < 16; i++) v[i] = px[i][c];
                encode_channel(v, out + c * 8);
            }
        }
}

bool Blocks_Decode(RenderFormat f, const unsigned char *in, int w, int h, unsigned char *rgba) {
    if (!Blocks_Is(f)) { memcpy(rgba, in, (size_t)w * (size_t)h * 4); return true; }
    for (int by = 0; by < h; by += 4)
        for (int bx = 0; bx < w; bx += 4, in += block_bytes(f)) {
            unsigned char px[16][4];
            for (int i = 0; i < 16; i++) { px[i][0] = px[i][1] = px[i][2] = 0; px[i][3] = 255; }
            switch (f) {
            case RENDER_FORMAT_BC1: decode_colours(in, px, true); break;
            case RENDER_FORMAT_BC3: decode_colours(in + 8, px, false); decode_channel(in, px, 3); break;
            case RENDER_FORMAT_BC4: decode_channel(in, px, 0); break;
            case RENDER_FORMAT_BC5: decode_channel(in, px, 0); decode_channel(in + 8, px, 1); break;
            default: if (!decode_bc7(in, px)) return false;
            }
            for (int i = 0; i < 16; i++)
                if (bx + i % 4 < w && by + i / 4 < h) memcpy(rgba + ((size_t)(by + i / 4) * (size_t)w + (size_t)(bx + i % 4)) * 4, px[i], 4);
        }
    return true;
}
