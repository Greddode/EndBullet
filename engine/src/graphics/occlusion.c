// Skipping what is hidden (occlusion.h)
#include "graphics/occlusion.h"
#include "engine/jobs.h"
#include "world/terrain_internal.h"
#include <math.h>
#include <raymath.h>
#include <stdlib.h>
#include <string.h>

#define WIDE 320
#define TALL 256                        // at most
#define TILE 8
#define BANDS (TALL / TILE)

typedef struct { float x[3], y[3], a, b, c; } Flat;       // on the picture, pixels; 1 / distance there is a x + b y + c
typedef struct { const Vector3 *at; int n; Matrix m; bool two_sided, mirrored; int first, kept; } Piece;

static struct {
    Matrix m;
    float  near;
    int    w, h;
    bool   ready;
    Piece *piece;
    int    piece_n, piece_cap, tri_n;
    Flat  *flat;
    int    flat_cap;
    float  px[TALL][WIDE], tile[TALL / TILE][WIDE / TILE];      // 1 / distance of the nearest thing; the least of a tile
} O;

bool Occlusion_Begin(Matrix view, Matrix projection, int width, int height) {
    O.ready = false;
    O.piece_n = O.tri_n = 0;
    if (projection.m11 > -0.5f || width < 1 || height < 1) return false;
    O.m = MatrixMultiply(view, projection);
    O.near = fmaxf(projection.m14 / (projection.m10 - 1), 0.01f);
    O.w = WIDE;
    O.h = (int)Clamp((float)WIDE * (float)height / (float)width / TILE + 0.5f, 4, TALL / TILE) * TILE;
    return true;
}

void Occlusion_Add(const Vector3 *corners, int triangles, Matrix world, bool two_sided) {
    if (triangles <= 0) return;
    if (O.piece_n == O.piece_cap) {
        const int cap = O.piece_cap ? O.piece_cap * 2 : 128;
        Piece *grown = realloc(O.piece, sizeof *grown * (size_t)cap);
        if (!grown) return;
        O.piece = grown; O.piece_cap = cap;
    }
    O.piece[O.piece_n++] = (Piece){ corners, triangles, MatrixMultiply(world, O.m), two_sided, MatrixDeterminant(world) < 0, O.tri_n * 2, 0 };     // (one cut by the near plane can become two)
    O.tri_n += triangles;
}

typedef struct { float x, y, w; } Corner;
static Corner put(const Matrix *m, Vector3 p) {
    return (Corner){ m->m0 * p.x + m->m4 * p.y + m->m8 * p.z + m->m12, m->m1 * p.x + m->m5 * p.y + m->m9 * p.z + m->m13, m->m3 * p.x + m->m7 * p.y + m->m11 * p.z + m->m15 };
}

static void flatten(void *data, int begin, int end, int thread) {
    (void)data; (void)thread;
    const float hw = (float)O.w * 0.5f, hh = (float)O.h * 0.5f;
    for (int i = begin; i < end; i++) {
        Piece *p = &O.piece[i];
        Flat *out = O.flat + p->first;
        for (int t = 0; t < p->n; t++) {
            Corner c[3], poly[4];
            int n = 0;
            for (int k = 0; k < 3; k++) c[k] = put(&p->m, p->at[t * 3 + k]);
            if ((c[0].x > c[0].w && c[1].x > c[1].w && c[2].x > c[2].w) || (c[0].x < -c[0].w && c[1].x < -c[1].w && c[2].x < -c[2].w) ||
                (c[0].y > c[0].w && c[1].y > c[1].w && c[2].y > c[2].w) || (c[0].y < -c[0].w && c[1].y < -c[1].w && c[2].y < -c[2].w)) continue;
            for (int k = 0; k < 3; k++) {                                       // what lies before the near plane is cut off
                const Corner a = c[k], b = c[(k + 1) % 3];
                if (a.w >= O.near) poly[n++] = a;
                if ((a.w >= O.near) != (b.w >= O.near)) {
                    const float u = (O.near - a.w) / (b.w - a.w);
                    poly[n++] = (Corner){ a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, O.near };
                }
            }
            for (int k = 0; k < n; k++) { poly[k].w = 1 / poly[k].w; poly[k].x = (poly[k].x * poly[k].w + 1) * hw; poly[k].y = (poly[k].y * poly[k].w + 1) * hh; }
            for (int k = 2; k < n; k++) {
                Corner a = poly[0], b = poly[k - 1], d = poly[k];
                float area = (b.x - a.x) * (d.y - a.y) - (b.y - a.y) * (d.x - a.x);
                if (area < 0 ? p->two_sided || p->mirrored : p->mirrored && !p->two_sided) { const Corner s = b; b = d; d = s; area = -area; }
                if (!(area > 1e-3f)) continue;
                Flat *f = &out[p->kept++];
                *f = (Flat){ { a.x, b.x, d.x }, { a.y, b.y, d.y }, 0, 0, 0 };
                f->a = ((b.w - a.w) * (d.y - a.y) - (d.w - a.w) * (b.y - a.y)) / area;
                f->b = ((d.w - a.w) * (b.x - a.x) - (b.w - a.w) * (d.x - a.x)) / area;
                f->c = a.w - f->a * a.x - f->b * a.y - (fabsf(f->a) + fabsf(f->b)) * 0.5f;        // (as far as it gets inside a pixel)
            }
        }
    }
}

static void draw_band(void *data, int begin, int end, int thread) {
    (void)data; (void)thread;
    const int low = begin * TILE, high = end * TILE - 1;
    for (int y = low; y <= high; y++) memset(O.px[y], 0, sizeof O.px[y]);
    for (int i = 0; i < O.piece_n; i++)
        for (const Flat *f = O.flat + O.piece[i].first, *stop = f + O.piece[i].kept; f < stop; f++) {
            const float top = fminf(f->y[0], fminf(f->y[1], f->y[2])), bottom = fmaxf(f->y[0], fmaxf(f->y[1], f->y[2]));
            if (bottom < (float)low || top > (float)(high + 1)) continue;
            const int y0 = (int)fmaxf(ceilf(top - 0.5f), (float)low), y1 = (int)fminf(floorf(bottom - 0.5f), (float)high);
            for (int y = y0; y <= y1; y++) {                                     // from where the row enters it to where it leaves
                const float at = (float)y + 0.5f;
                float x0 = 1e9f, x1 = -1e9f;
                for (int k = 0; k < 3; k++) {
                    const int j = (k + 1) % 3;
                    if ((f->y[k] <= at) == (f->y[j] <= at)) continue;
                    const float x = f->x[k] + (f->x[j] - f->x[k]) * (at - f->y[k]) / (f->y[j] - f->y[k]);
                    x0 = fminf(x0, x); x1 = fmaxf(x1, x);
                }
                if (x1 < 0 || x0 > (float)O.w) continue;
                const int from = (int)fmaxf(ceilf(x0 - 0.5f), 0), to = (int)fminf(floorf(x1 - 0.5f), (float)(O.w - 1));
                float v = f->a * ((float)from + 0.5f) + f->b * at + f->c;
                float *row = O.px[y];
                for (int x = from; x <= to; x++, v += f->a) if (v > row[x]) row[x] = v;
            }
        }
    for (int ty = begin; ty < end; ty++)
        for (int tx = 0; tx < WIDE / TILE; tx++) {
            float least = 1e9f;
            for (int y = 0; y < TILE; y++) for (int x = 0; x < TILE; x++) least = fminf(least, O.px[ty * TILE + y][tx * TILE + x]);
            O.tile[ty][tx] = least;
        }
}

void Occlusion_Finish(void) {
    if (!O.tri_n) return;
    if (O.tri_n * 2 > O.flat_cap) {
        Flat *grown = realloc(O.flat, sizeof *grown * (size_t)O.tri_n * 2);
        if (!grown) return;
        O.flat = grown; O.flat_cap = O.tri_n * 2;
    }
    Jobs_ParallelFor(O.piece_n, 4, flatten, NULL);
    Jobs_ParallelFor(O.h / TILE, 2, draw_band, NULL);
    O.ready = true;
}

int Occlusion_Triangles(void) { return O.ready ? O.tri_n : 0; }

bool Occlusion_Hides(BoundingBox b) {
    if (!O.ready || b.min.x > b.max.x) return false;
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f, near = 0;
    for (int k = 0; k < 8; k++) {
        const Corner c = put(&O.m, (Vector3){ k & 1 ? b.max.x : b.min.x, k & 2 ? b.max.y : b.min.y, k & 4 ? b.max.z : b.min.z });
        if (c.w < O.near) return false;
        const float w = 1 / c.w, x = (c.x * w + 1) * 0.5f * (float)O.w, y = (c.y * w + 1) * 0.5f * (float)O.h;
        x0 = fminf(x0, x); x1 = fmaxf(x1, x); y0 = fminf(y0, y); y1 = fmaxf(y1, y);
        near = fmaxf(near, w);
    }
    near *= 1.002f;
    // One pixel more all round: an edge may lie anywhere in its pixel
    const int l = (int)Clamp(floorf(x0) - 1, 0, (float)(O.w - 1)), r = (int)Clamp(floorf(x1) + 1, 0, (float)(O.w - 1));
    const int t = (int)Clamp(floorf(y0) - 1, 0, (float)(O.h - 1)), u = (int)Clamp(floorf(y1) + 1, 0, (float)(O.h - 1));
    for (int ty = t / TILE; ty <= u / TILE; ty++)
        for (int tx = l / TILE; tx <= r / TILE; tx++) {
            if (O.tile[ty][tx] > near) continue;
            const int xa = tx * TILE > l ? tx * TILE : l, xb = tx * TILE + TILE - 1 < r ? tx * TILE + TILE - 1 : r;
            const int ya = ty * TILE > t ? ty * TILE : t, yb = ty * TILE + TILE - 1 < u ? ty * TILE + TILE - 1 : u;
            for (int y = ya; y <= yb; y++) for (int x = xa; x <= xb; x++) if (O.px[y][x] <= near) return false;
        }
    return true;
}

void Occlusion_End(void) { O.ready = false; }

// ---------- Hills ----------
// A coarse net that lies under the ground everywhere: each corner has the least height of the four blocks of samples around it.

#define NET 96
static struct { unsigned version; float low[NET][NET]; Vector3 *tri; int n; } G;

static void lowest(void *data, int begin, int end, int thread) {
    (void)thread;
    const Terrain *t = data;
    for (int z = begin; z < end; z++)
        for (int x = 0; x < NET; x++) {
            const int x0 = x * t->cells / NET, x1 = (x + 1) * t->cells / NET + 1, z0 = z * t->cells / NET, z1 = (z + 1) * t->cells / NET + 1;
            float low = 1e9f;
            bool hole = false;
            for (int j = z0; j <= z1 && j < t->n; j++) for (int i = x0; i <= x1 && i < t->n; i++) {
                low = fminf(low, t->h[(size_t)j * (size_t)t->n + (size_t)i]);
                hole = hole || (t->hole_cells && t->hole && t->hole[(size_t)j * (size_t)t->n + (size_t)i]);
            }
            G.low[z][x] = hole ? -1e9f : low;
        }
}

void Occlusion_AddGround(const Terrain *t, Vector3 eye) {
    if (!t || t->sw || !t->h || t->cells < NET || eye.y < Terrain_HeightAt(t, eye.x, eye.z)) return;      // (from below, the ground is not drawn; a streamed world has pieces missing)
    if (!G.tri && !(G.tri = malloc(sizeof(Vector3) * NET * NET * 6))) return;
    if (G.version != t->version) {
        G.version = t->version;
        G.n = 0;
        Jobs_ParallelFor(NET, 4, lowest, (void *)t);
        for (int z = 0; z < NET; z++)
            for (int x = 0; x < NET; x++) {
                Vector3 p[4];
                bool open = false;
                for (int k = 0; k < 4; k++) {
                    const int cx = x + (k & 1), cz = z + (k >> 1);
                    float low = 1e9f;
                    for (int e = 0; e < 4; e++) {
                        const int bx = cx - (e & 1), bz = cz - (e >> 1);
                        if (bx >= 0 && bz >= 0 && bx < NET && bz < NET) low = fminf(low, G.low[bz][bx]);
                    }
                    open = open || low < -1e8f;
                    p[k] = (Vector3){ t->origin_x + (float)(cx * t->cells / NET) * t->spacing, low - 0.02f, t->origin_z + (float)(cz * t->cells / NET) * t->spacing };
                }
                if (open) continue;
                memcpy(G.tri + G.n, (Vector3[6]){ p[0], p[2], p[1], p[1], p[2], p[3] }, sizeof(Vector3) * 6);
                G.n += 6;
            }
    }
    Occlusion_Add(G.tri, G.n / 3, MatrixIdentity(), false);
}

void Occlusion_Unload(void) {
    free(O.piece); free(O.flat); free(G.tri);
    memset(&O, 0, sizeof O);
    memset(&G, 0, sizeof G);
}
