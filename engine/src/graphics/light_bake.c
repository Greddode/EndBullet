// Baking a LightVolume (engine/light_volume.h): rays from every point of its grid through the scene's triangles.
//
// A round follows each point's rays to what they hit. That surface gives back the lamps' light it gets (a shadow ray each) and,
// from the second round on, the light the round before left in the grid around it; so each round adds a bounce.
#include "graphics/light_volume.h"
#include "engine/assets.h"
#include "engine/jobs.h"
#include "engine/lighting.h"
#include "engine/log.h"
#include "engine/material.h"
#include "engine/scene.h"
#include "engine/sky.h"
#include "engine/terrain.h"
#include "assets/material_cache.h"
#include "graphics/environment.h"
#include <raymath.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct { Vector3 lo; int first; Vector3 hi; int count; } Node;      // count 0: two children, at first and first + 1
typedef struct { int id, w, h; Color *px; } Map;
typedef struct { int type; Vector3 pos, dir, right, up, color; float range, inner, outer; bool baked; } Lamp;

struct LightBake {
    BakeScene scene;
    int      *order;                            // the triangles as the tree has them
    Node     *node;
    int       node_n;
    Map      *map;
    int       map_n;
    Lamp     *lamp;
    int       lamp_n;
    CLightVolume v;
    Vector3   pos, axis[3], half;
    int       n[3], points;
    float     offset;
    Vector3  *light, *before;                   // [points][6]: this round's, and the last one's
    Vector3  *lamps;                            // the same, straight from the baked lamps: added at the end
    uint8_t  *inside;                           // per point: it lies in something solid
    int       round, rounds, at;
    Vector3   flat;                             // the light from all around where there is no sky
    CSky      sky;
    bool      has_sky;
    int       sky_map;                          // in map, -1: none
    LightGrid grid;                             // what is written, from the last round on
    uint32_t *spot;                             // the fine light's tiles to try: cell * 6 + side
    uint8_t  *spot_px, *spot_used;              // their points (LightGrid's tile), and whether any lies on something
    int       spots, spot_at;
    bool      fine_ready, failed, written;
    Vector3   to_sun, sun;                      // for the sky's glow
};

// ---------- Growing the scene ----------

bool BakeScene_Add(BakeScene *s, BakeTriangle t) {
    if (s->tri_n == s->tri_cap) {
        int cap = s->tri_cap ? s->tri_cap * 2 : 4096;
        BakeTriangle *grown = cap <= 1 << 25 ? realloc(s->tri, sizeof *s->tri * (size_t)cap) : NULL;
        if (!grown) { s->failed = true; return false; }
        s->tri = grown; s->tri_cap = cap;
    }
    s->tri[s->tri_n++] = t;
    return true;
}

int BakeScene_Surface(BakeScene *s, BakeSurface m) {
    for (int i = s->surface_n - 1; i >= 0 && i > s->surface_n - 64; i--) {
        const BakeSurface *o = &s->surface[i];
        if (memcmp(o->color, m.color, sizeof m.color) == 0 && memcmp(o->emission, m.emission, sizeof m.emission) == 0 && o->cut == m.cut &&
            o->color_map == m.color_map && o->emission_map == m.emission_map && o->two_sided == m.two_sided) return i;
    }
    if (s->surface_n == s->surface_cap) {
        int cap = s->surface_cap ? s->surface_cap * 2 : 64;
        BakeSurface *grown = realloc(s->surface, sizeof *s->surface * (size_t)cap);
        if (!grown) { s->failed = true; return 0; }
        s->surface = grown; s->surface_cap = cap;
    }
    s->surface[s->surface_n] = m;
    return s->surface_n++;
}

// ---------- The tree ----------

static Vector3 low(Vector3 a, Vector3 b) { return (Vector3){ fminf(a.x, b.x), fminf(a.y, b.y), fminf(a.z, b.z) }; }
static Vector3 high(Vector3 a, Vector3 b) { return (Vector3){ fmaxf(a.x, b.x), fmaxf(a.y, b.y), fmaxf(a.z, b.z) }; }
static float along(Vector3 v, int axis) { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; }
static float area(Vector3 lo, Vector3 hi) { Vector3 d = Vector3Subtract(hi, lo); return d.x < 0 ? 0 : d.x * d.y + d.y * d.z + d.z * d.x; }
#define NOTHING_LO ((Vector3){ 1e30f, 1e30f, 1e30f })
#define NOTHING_HI ((Vector3){ -1e30f, -1e30f, -1e30f })
static Vector3 middle(const BakeTriangle *t) { return Vector3Scale(Vector3Add(t->p[0], Vector3Add(t->p[1], t->p[2])), 1.0f / 3.0f); }

#define BINS 12
static void split(LightBake *b, int at, int depth) {
    Node *n = &b->node[at];
    Vector3 lo = NOTHING_LO, hi = NOTHING_HI, clo = lo, chi = hi;
    for (int i = n->first; i < n->first + n->count; i++) {
        const BakeTriangle *t = &b->scene.tri[b->order[i]];
        for (int k = 0; k < 3; k++) { lo = low(lo, t->p[k]); hi = high(hi, t->p[k]); }
        Vector3 c = middle(t);
        clo = low(clo, c); chi = high(chi, c);
    }
    n->lo = lo; n->hi = hi;
    if (n->count <= 4 || depth > 60) return;
    int best_axis = -1, best_bin = 0;
    float best = area(lo, hi) * (float)n->count;
    for (int a = 0; a < 3; a++) {                        // where the cut leaves the least for rays to test
        float from = along(clo, a), wide = along(chi, a) - from;
        if (wide < 1e-6f) continue;
        struct { Vector3 lo, hi; int n; } bin[BINS];
        for (int i = 0; i < BINS; i++) { bin[i].lo = NOTHING_LO; bin[i].hi = NOTHING_HI; bin[i].n = 0; }
        for (int i = n->first; i < n->first + n->count; i++) {
            const BakeTriangle *t = &b->scene.tri[b->order[i]];
            int k = (int)((along(middle(t), a) - from) / wide * BINS);
            if (k > BINS - 1) k = BINS - 1;
            for (int j = 0; j < 3; j++) { bin[k].lo = low(bin[k].lo, t->p[j]); bin[k].hi = high(bin[k].hi, t->p[j]); }
            bin[k].n++;
        }
        float right[BINS];
        Vector3 l = NOTHING_LO, h = NOTHING_HI;
        int c = 0;
        for (int i = BINS - 1; i > 0; i--) { l = low(l, bin[i].lo); h = high(h, bin[i].hi); c += bin[i].n; right[i] = area(l, h) * (float)c; }
        l = NOTHING_LO; h = NOTHING_HI; c = 0;
        for (int i = 0; i < BINS - 1; i++) {
            l = low(l, bin[i].lo); h = high(h, bin[i].hi); c += bin[i].n;
            float cost = area(l, h) * (float)c + right[i + 1];
            if (c > 0 && c < n->count && cost < best) { best = cost; best_axis = a; best_bin = i; }
        }
    }
    if (best_axis < 0) return;
    float from = along(clo, best_axis), wide = along(chi, best_axis) - from;
    int i = n->first, j = n->first + n->count - 1;
    while (i <= j) {
        int k = (int)((along(middle(&b->scene.tri[b->order[i]]), best_axis) - from) / wide * BINS);
        if (k > BINS - 1) k = BINS - 1;
        if (k <= best_bin) i++;
        else { int t = b->order[i]; b->order[i] = b->order[j]; b->order[j--] = t; }
    }
    int left = i - n->first;
    if (left == 0 || left == n->count) return;
    int child = b->node_n;
    b->node_n += 2;
    b->node[child] = (Node){ .first = n->first, .count = left };
    b->node[child + 1] = (Node){ .first = i, .count = n->count - left };
    n->first = child;
    n->count = 0;
    split(b, child, depth + 1);
    split(b, child + 1, depth + 1);
}

typedef struct { int tri; float t, u, v; } Hit;

static Color texel(const Map *m, float u, float v) {
    int x = (int)((u - floorf(u)) * (float)m->w), y = (int)((v - floorf(v)) * (float)m->h);
    return m->px[(y < m->h ? y : m->h - 1) * m->w + (x < m->w ? x : m->w - 1)];
}

static void uv_at(const BakeTriangle *t, float u, float v, float *s, float *r) {
    float w = 1 - u - v;
    *s = t->uv[0][0] * w + t->uv[1][0] * u + t->uv[2][0] * v;
    *r = t->uv[0][1] * w + t->uv[1][1] * u + t->uv[2][1] * v;
}

static bool cut_away(const LightBake *b, const BakeTriangle *t, float u, float v) {
    const BakeSurface *m = &b->scene.surface[t->surface];
    if (m->cut < 0.1f || m->color_map < 0) return false;
    float s, r;
    uv_at(t, u, v, &s, &r);
    return texel(&b->map[m->color_map], s, r).a / 255.0f * m->color[3] < m->cut;
}

static float box_at(const Node *n, Vector3 o, Vector3 inv, float far) {
    float x0 = (n->lo.x - o.x) * inv.x, x1 = (n->hi.x - o.x) * inv.x, y0 = (n->lo.y - o.y) * inv.y, y1 = (n->hi.y - o.y) * inv.y;
    float z0 = (n->lo.z - o.z) * inv.z, z1 = (n->hi.z - o.z) * inv.z;
    float in = fmaxf(fmaxf(fminf(x0, x1), fminf(y0, y1)), fmaxf(fminf(z0, z1), 0)), out = fminf(fminf(fmaxf(x0, x1), fmaxf(y0, y1)), fminf(fmaxf(z0, z1), far));
    return in <= out ? in : 1e30f;
}

// The first thing along the ray, or (any) whether there is one before h->t
static bool trace(const LightBake *b, Vector3 o, Vector3 d, Hit *h, bool any) {
    if (!b->node_n) return false;
    Vector3 inv = { 1 / (fabsf(d.x) > 1e-12f ? d.x : 1e-12f), 1 / (fabsf(d.y) > 1e-12f ? d.y : 1e-12f), 1 / (fabsf(d.z) > 1e-12f ? d.z : 1e-12f) };
    int stack[64], top = 0;
    bool found = false;
    stack[top++] = 0;
    while (top) {
        const Node *n = &b->node[stack[--top]];
        if (box_at(n, o, inv, h->t) >= 1e30f) continue;
        if (!n->count) {
            float l = box_at(&b->node[n->first], o, inv, h->t), r = box_at(&b->node[n->first + 1], o, inv, h->t);
            int near = l <= r ? 0 : 1;
            if ((near ? l : r) < 1e30f) stack[top++] = n->first + 1 - near;
            if ((near ? r : l) < 1e30f) stack[top++] = n->first + near;
            continue;
        }
        for (int i = n->first; i < n->first + n->count; i++) {
            const BakeTriangle *t = &b->scene.tri[b->order[i]];
            Vector3 e1 = Vector3Subtract(t->p[1], t->p[0]), e2 = Vector3Subtract(t->p[2], t->p[0]), p = Vector3CrossProduct(d, e2);
            float det = Vector3DotProduct(e1, p);
            if (fabsf(det) < 1e-14f) continue;
            Vector3 s = Vector3Subtract(o, t->p[0]), q = Vector3CrossProduct(s, e1);
            float u = Vector3DotProduct(s, p) / det, v = Vector3DotProduct(d, q) / det, at = Vector3DotProduct(e2, q) / det;
            if (u < 0 || v < 0 || u + v > 1 || at <= 0 || at >= h->t || cut_away(b, t, u, v)) continue;
            *h = (Hit){ b->order[i], at, u, v };
            found = true;
            if (any) return true;
        }
    }
    return found;
}

// ---------- Light ----------

static Vector3 rgb(Color c, float k) { return (Vector3){ c.r / 255.0f * k, c.g / 255.0f * k, c.b / 255.0f * k }; }
static Vector3 mix(Vector3 a, Vector3 b, float k) { return Vector3Add(a, Vector3Scale(Vector3Subtract(b, a), k)); }

// The sky as the sky shader has it (environment.c), without the sun's disc
static Vector3 sky_at(const LightBake *b, Vector3 d) {
    const CSky *s = &b->sky;
    if (!b->has_sky) return b->flat;
    if (b->sky_map >= 0) {
        float a = atan2f(d.x, -d.z) - s->rotation * DEG2RAD;
        return Vector3Scale(Vector3Multiply(rgb(texel(&b->map[b->sky_map], a / (2 * PI) + 0.5f, fminf(acosf(Clamp(d.y, -1, 1)) / PI, 0.9999f)), 1), rgb(s->tint, 1)), s->light);
    }
    Vector3 c = rgb(s->color, 1);
    if (s->mode == SKY_REALISTIC) {
        const Vector3 up = { d.x, fmaxf(d.y, 0.02f), d.z };
        c = Air_Color(Vector3Normalize(up), b->to_sun, s->haze);
        const float grey = (c.x + c.y + c.z) / 3;                                       // clouds are lit by all of it
        c = mix(c, Vector3Scale(rgb(s->cloud_color, 1), grey), Clamp(s->clouds, 0, 1) * 0.8f);
    }
    if (s->mode == SKY_GRADIENT) {
        c = mix(c, rgb(s->top, 1), sqrtf(Clamp(d.y, 0, 1)));
        float g = fmaxf(Vector3DotProduct(d, b->to_sun), 0);
        c = Vector3Add(c, Vector3Scale(b->sun, 0.25f * powf(g, 24) + 0.5f * powf(g, 400)));
    }
    return Vector3Scale(mix(c, rgb(s->ground, 1), Clamp(-d.y * 6, 0, 1)), s->light);
}

// What a lamp would give at p with nothing in the way: its colour there (black: nothing), the way to it and how far it is. As eb_lit has it (lighting.c)
static Vector3 lamp_open(const Lamp *l, Vector3 p, Vector3 n, Vector3 *to, float *far) {
    const Vector3 none = { 0 };
    float f = 1, dist = 1e30f;
    if (l->type == LIGHT_DIRECTIONAL) *to = Vector3Negate(l->dir);
    else {
        Vector3 at = l->pos;
        if (l->type == LIGHT_AREA) {
            float side = Vector3DotProduct(Vector3Subtract(p, at), l->dir);
            if (side <= 0) return none;
            Vector3 q = Vector3Subtract(Vector3Subtract(p, Vector3Scale(l->dir, side)), at);
            at = Vector3Add(at, Vector3Scale(l->right, Clamp(Vector3DotProduct(q, l->right) / fmaxf(Vector3LengthSqr(l->right), 1e-6f), -1, 1)));
            at = Vector3Add(at, Vector3Scale(l->up, Clamp(Vector3DotProduct(q, l->up) / fmaxf(Vector3LengthSqr(l->up), 1e-6f), -1, 1)));
            f = Clamp(side / fmaxf(Vector3Distance(p, at), 1e-3f), 0, 1);
        }
        Vector3 way = Vector3Subtract(at, p);
        dist = Vector3Length(way);
        if (dist >= l->range) return none;
        *to = Vector3Scale(way, 1 / fmaxf(dist, 1e-4f));
        float x = dist / l->range, w = Clamp(1 - x * x * x * x, 0, 1);
        f *= w * w / (dist * dist + 1);
        if (l->type == LIGHT_SPOT) {
            float k = Clamp((-Vector3DotProduct(*to, l->dir) - l->outer) / fmaxf(l->inner - l->outer, 1e-3f), 0, 1);
            f *= k * k * (3 - 2 * k);
        }
    }
    if (f <= 0 || Vector3DotProduct(n, *to) <= 0) return none;
    *far = dist;
    return Vector3Scale(l->color, f);
}

static Vector3 lamp_at(const LightBake *b, const Lamp *l, Vector3 p, Vector3 n, Vector3 *to) {
    float dist;
    const Vector3 c = lamp_open(l, p, n, to, &dist);
    if (c.x + c.y + c.z <= 0) return c;
    Hit h = { .t = dist * 0.999f - 0.01f };
    return trace(b, p, *to, &h, true) ? (Vector3){ 0 } : c;
}

// The last round's light on a matte surface at p facing n: as eb_grid reads it (environment.h)
static Vector3 grid_at(const LightBake *b, Vector3 p, Vector3 n) {
    Vector3 l = Vector3Subtract(Vector3Add(p, Vector3Scale(n, b->offset)), b->pos), sum = { 0 };
    float half[3] = { b->half.x, b->half.y, b->half.z }, f[3], total = 0;
    int c[3];
    for (int a = 0; a < 3; a++) {
        float g = Clamp((Vector3DotProduct(l, b->axis[a]) + half[a]) / fmaxf(2 * half[a], 1e-5f), 0, 1) * (float)(b->n[a] - 1);
        c[a] = (int)g < b->n[a] - 2 ? (int)g : b->n[a] - 2;
        f[a] = g - (float)c[a];
    }
    int dir[3] = { n.x < 0 ? 1 : 0, n.y < 0 ? 3 : 2, n.z < 0 ? 5 : 4 };
    for (int k = 0; k < 8; k++) {
        int x = c[0] + (k & 1), y = c[1] + (k >> 1 & 1), z = c[2] + (k >> 2), at = (y * b->n[2] + z) * b->n[0] + x;
        float w = (k & 1 ? f[0] : 1 - f[0]) * (k & 2 ? f[1] : 1 - f[1]) * (k & 4 ? f[2] : 1 - f[2]);
        if (b->inside[at] || w <= 0) continue;
        const Vector3 *six = &b->before[at * 6];
        sum = Vector3Add(sum, Vector3Scale(Vector3Add(Vector3Scale(six[dir[0]], n.x * n.x), Vector3Add(Vector3Scale(six[dir[1]], n.y * n.y), Vector3Scale(six[dir[2]], n.z * n.z))), w));
        total += w;
    }
    return total > 1e-3f ? Vector3Scale(sum, 1 / total) : sum;
}

// What comes back along a ray, and whether it met the back of something
static Vector3 look(const LightBake *b, Vector3 o, Vector3 d, bool *back) {
    Hit h = { .t = 1e30f };
    *back = false;
    if (!trace(b, o, d, &h, false)) return sky_at(b, d);
    const BakeTriangle *t = &b->scene.tri[h.tri];
    const BakeSurface *m = &b->scene.surface[t->surface];
    Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(t->p[1], t->p[0]), Vector3Subtract(t->p[2], t->p[0])));
    if (Vector3DotProduct(n, d) > 0) {
        if (!m->two_sided) { *back = true; return (Vector3){ 0 }; }
        n = Vector3Negate(n);
    }
    float u, v;
    uv_at(t, h.u, h.v, &u, &v);
    Vector3 albedo = Vector3Multiply((Vector3){ m->color[0], m->color[1], m->color[2] }, rgb(t->tint, 1)), glow = { m->emission[0], m->emission[1], m->emission[2] };
    if (m->color_map >= 0) albedo = Vector3Multiply(albedo, rgb(texel(&b->map[m->color_map], u, v), 1));
    if (m->emission_map >= 0) glow = Vector3Multiply(glow, rgb(texel(&b->map[m->emission_map], u, v), 1));
    if (b->v.bounces == 0) return glow;
    Vector3 p = Vector3Add(Vector3Add(o, Vector3Scale(d, h.t)), Vector3Scale(n, 1e-3f + h.t * 1e-4f)), light = { 0 };
    for (int i = 0; i < b->lamp_n; i++) {
        Vector3 to, c = lamp_at(b, &b->lamp[i], p, n, &to);
        if (c.x + c.y + c.z > 0) light = Vector3Add(light, Vector3Scale(c, Vector3DotProduct(n, to)));
    }
    if (b->round > 0) light = Vector3Add(light, grid_at(b, p, n));
    return Vector3Add(glow, Vector3Multiply(albedo, light));
}

static const Vector3 SIX[6] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };

static void do_points(void *data, int begin, int end, int thread) {
    (void)thread;
    LightBake *b = data;
    int rays = b->v.rays;
    for (int i = b->at + begin; i < b->at + end; i++) {
        int c[3] = { i % b->n[0], i / b->n[0] / b->n[2], i / b->n[0] % b->n[2] };
        float half[3] = { b->half.x, b->half.y, b->half.z };
        Vector3 p = b->pos, sum[6] = { 0 };
        for (int a = 0; a < 3; a++) p = Vector3Add(p, Vector3Scale(b->axis[a], ((float)c[a] / (float)(b->n[a] - 1) * 2 - 1) * half[a]));
        float weight[6] = { 0 };
        uint32_t seed = (uint32_t)i * 2654435761u;                                     // the same rays every round, turned from point to point
        float turn = (float)(seed >> 16) / 65536.0f, tilt = (float)(seed & 0xffff) / 65536.0f;
        int backs = 0;
        for (int r = 0; r < rays; r++) {
            float y = 1 - 2 * ((float)r + tilt) / (float)rays, s = sqrtf(fmaxf(1 - y * y, 0)), a = ((float)r * 0.61803399f + turn) * 2 * PI;
            Vector3 d = { cosf(a) * s, y, sinf(a) * s };
            bool back;
            Vector3 l = look(b, p, d, &back);
            backs += back;
            for (int k = 0; k < 6; k++) {
                float w = Vector3DotProduct(d, SIX[k]);
                if (w > 0) { sum[k] = Vector3Add(sum[k], Vector3Scale(l, w)); weight[k] += w; }
            }
        }
        for (int k = 0; k < 6; k++) b->light[i * 6 + k] = Vector3Scale(sum[k], 1 / fmaxf(weight[k], 1e-6f));
        if (b->round == 0) b->inside[i] = backs * 4 > rays;
        for (int j = 0; j < b->lamp_n && b->round == 0; j++) {
            if (!b->lamp[j].baked) continue;
            for (int k = 0; k < 6; k++) {
                Vector3 to, l = lamp_at(b, &b->lamp[j], p, SIX[k], &to);
                if (l.x + l.y + l.z > 0) b->lamps[i * 6 + k] = Vector3Add(b->lamps[i * 6 + k], Vector3Scale(l, Vector3DotProduct(SIX[k], to)));
            }
        }
    }
}

// ---------- Fine light on the surfaces ----------
// Where a tile's points lie on something, the light there is worked out with rays of its own; what is kept is how much more or less it is
// than the grid says, so that the grid's light still turns with bumps and fades over at the box's walls.

#define RING (LIGHT_TILE + 2)                   // with the points around a tile, so that neighbours blur alike

static float part(Vector3 v, int a) { return a == 0 ? v.x : a == 1 ? v.y : v.z; }

// The finished grid's light, as the shaders read it (eb_grid)
static Vector3 finished_at(const LightBake *b, Vector3 p, Vector3 n) {
    const LightGrid *g = &b->grid;
    const Vector3 l = Vector3Subtract(Vector3Add(p, Vector3Scale(n, g->offset)), b->pos);
    const float ns[3] = { n.x, n.y, n.z };
    float f[3], all = 0;
    int c[3];
    for (int a = 0; a < 3; a++) {
        const float half = part(b->half, a), at = Clamp((Vector3DotProduct(l, b->axis[a]) + half) / fmaxf(2 * half, 1e-5f), 0, 1) * (float)(g->n[a] - 1);
        c[a] = (int)at < g->n[a] - 2 ? (int)at : g->n[a] - 2;
        f[a] = at - (float)c[a];
    }
    Vector3 sum = { 0 };
    for (int k = 0; k < 8; k++) {
        const int at = ((c[1] + (k >> 1 & 1)) * g->n[2] + c[2] + (k >> 2)) * g->n[0] + c[0] + (k & 1);
        const float w = (k & 1 ? f[0] : 1 - f[0]) * (k & 2 ? f[1] : 1 - f[1]) * (k & 4 ? f[2] : 1 - f[2]);
        for (int a = 0; a < 3; a++) {
            const uint8_t *t = g->texel + ((size_t)(a * 2 + (ns[a] < 0)) * (size_t)b->points + (size_t)at) * 4;
            if (!t[3]) continue;
            const float v = w * ns[a] * ns[a] * (t[3] >= 160 ? 0.02f : 1);
            sum = Vector3Add(sum, Vector3Scale(LightVolume_Decode(t), v));
            all += v;
        }
    }
    return all > 1e-6f ? Vector3Scale(sum, 1 / all) : sum;
}

typedef struct { bool on; float depth; Vector3 p, n, around, lamps; } Point;

static uint32_t scramble(uint32_t h) { h ^= h >> 16; h *= 0x45d9f3bu; h ^= h >> 16; h *= 0x45d9f3bu; return h ^ h >> 16; }

// The surface a tile's point (u, v) lies on
static bool find_surface(const LightBake *b, const int c[3], int axis, bool down, int u, int v, Point *out) {
    const float cell = b->grid.cell;
    float q[3] = { (float)c[0], (float)c[1], (float)c[2] };
    q[axis == 0 ? 2 : 0] += (float)u / (LIGHT_TILE - 1);
    q[axis == 1 ? 2 : 1] += (float)v / (LIGHT_TILE - 1);
    q[axis] += down ? -LIGHT_MARGIN : 1 + LIGHT_MARGIN;
    Vector3 o = b->pos;
    for (int a = 0; a < 3; a++) o = Vector3Add(o, Vector3Scale(b->axis[a], q[a] * cell - part(b->half, a)));
    const Vector3 up = down ? Vector3Negate(b->axis[axis]) : b->axis[axis], d = Vector3Negate(up);
    const float most = (1 + 2 * LIGHT_MARGIN) * cell;
    float gone = 0;
    bool found = false;
    for (int tries = 0; tries < 12; tries++) {
        Hit h = { .t = most - gone };
        if (!trace(b, Vector3Add(o, Vector3Scale(d, gone)), d, &h, false)) break;
        gone += h.t;
        const BakeTriangle *t = &b->scene.tri[h.tri];
        Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(t->p[1], t->p[0]), Vector3Subtract(t->p[2], t->p[0])));
        if (b->scene.surface[t->surface].two_sided && Vector3DotProduct(n, up) < 0) n = Vector3Negate(n);
        const float deep = gone / cell - LIGHT_MARGIN;                                  // from the cell's near wall
        if (Vector3DotProduct(n, up) > 0.25f) {
            const bool in = deep > -0.01f && deep < 1.01f;
            if (in || !found) *out = (Point){ .on = true, .depth = down ? deep : 1 - deep, .p = Vector3Add(o, Vector3Scale(d, gone)), .n = n };
            found = true;
            if (in) break;
        }
        gone += cell * 1e-3f;
        if (gone >= most) break;
    }
    return found;
}

static float fraction(float x) { return x - floorf(x); }

// turn, tilt: 0..1, how its rays are turned against those of the points beside it
static void light_point(const LightBake *b, Point *s, float turn, float tilt) {
    const Vector3 n = s->n, side = fabsf(n.y) < 0.9f ? (Vector3){ 0, 1, 0 } : (Vector3){ 1, 0, 0 };
    const Vector3 x = Vector3Normalize(Vector3CrossProduct(side, n)), y = Vector3CrossProduct(n, x), p = Vector3Add(s->p, Vector3Scale(n, 1e-3f + b->grid.cell * 1e-3f));
    const int rays = b->v.rays / 4 < 32 ? 32 : b->v.rays / 4;
    int backs = 0;
    for (int i = 0; i < rays; i++) {
        const float r2 = ((float)i + tilt) / (float)rays, r = sqrtf(r2), a = ((float)i * 0.61803399f + turn) * 2 * PI;
        const Vector3 d = Vector3Add(Vector3Scale(n, sqrtf(fmaxf(1 - r2, 0))), Vector3Add(Vector3Scale(x, cosf(a) * r), Vector3Scale(y, sinf(a) * r)));
        bool back;
        s->around = Vector3Add(s->around, look(b, p, d, &back));
        backs += back;
    }
    s->around = Vector3Scale(s->around, 1.0f / (float)rays);
    if (backs * 4 > rays) { s->on = false; return; }                                     // it lies in something
    const float step = b->grid.cell / (LIGHT_TILE - 1);
    for (int j = 0; j < b->lamp_n; j++) {
        const Lamp *l = &b->lamp[j];
        if (!l->baked) continue;
        Vector3 to;
        float dist;
        const Vector3 c = lamp_open(l, p, n, &to, &dist);
        if (c.x + c.y + c.z <= 0) continue;
        const int all = l->type == LIGHT_AREA ? 32 : 12;                                 // how much of the lamp is seen from around the point
        int seen = 0;
        for (int i = 0; i < all; i++) {
            const float r = sqrtf(((float)i + 0.5f) / (float)all), a = ((float)i * 0.61803399f + turn) * 2 * PI, e = (float)((i * 7 + 3) % all) / (float)all * 2 - 1;
            Vector3 from = Vector3Add(p, Vector3Add(Vector3Scale(x, cosf(a) * r * step * 0.6f), Vector3Scale(y, sinf(a) * r * step * 0.6f))), at = l->pos;
            if (l->type == LIGHT_AREA) at = Vector3Add(at, Vector3Add(Vector3Scale(l->right, cosf(a * 3) * r), Vector3Scale(l->up, e)));
            else at = Vector3Add(at, Vector3Scale((Vector3){ cosf(a * 3) * r, e, sinf(a * 3) * r }, 0.03f));       // a bulb
            Vector3 way = Vector3Subtract(at, from);
            const float len = Vector3Length(way);
            Hit h = { .t = len * 0.999f - 0.01f };
            seen += !trace(b, from, Vector3Scale(way, 1 / fmaxf(len, 1e-4f)), &h, true);
        }
        s->lamps = Vector3Add(s->lamps, Vector3Scale(c, Vector3DotProduct(n, to) * (float)seen / (float)all));
    }
}

static uint8_t ratio(float fine, float grid, float nudge) {
    return (uint8_t)Clamp(sqrtf((fmaxf(fine, 0) + LIGHT_FLOOR) / (fmaxf(grid, 0) + LIGHT_FLOOR) * 0.25f) * 255 + nudge, 0, 255);
}

static void do_tiles(void *data, int begin, int end, int thread) {
    (void)thread;
    LightBake *b = data;
    const int *n = b->grid.cells;
    for (int i = b->spot_at + begin; i < b->spot_at + end; i++) {
        const int side = (int)(b->spot[i] % 6), axis = side / 2, at = (int)(b->spot[i] / 6), c[3] = { at % n[0], at / n[0] / n[2], at / n[0] % n[2] };
        Point s[RING * RING];
        memset(s, 0, sizeof s);
        for (int k = 0; k < RING * RING; k++) {
            const int u = k % RING - 1, v = k / RING - 1;
            if (!find_surface(b, c, axis, side & 1, u, v, &s[k])) continue;
            const int gu = c[axis == 0 ? 2 : 0] * (LIGHT_TILE - 1) + u, gv = c[axis == 1 ? 2 : 1] * (LIGHT_TILE - 1) + v;
            // Spread evenly over the points close by (so that blurring them takes the noise out), and the same for the tiles that share it
            light_point(b, &s[k], fraction((float)(gu & 4095) * 0.7548777f + (float)(gv & 4095) * 0.5698403f), fraction((float)(gu & 4095) * 0.4142136f + (float)(gv & 4095) * 0.7320508f));
        }
        uint8_t *px = b->spot_px + (size_t)i * LIGHT_TILE * LIGHT_TILE * 4;
        bool on[LIGHT_TILE * LIGHT_TILE];
        for (int k = 0; k < LIGHT_TILE * LIGHT_TILE; k++) {
            const int x = k % LIGHT_TILE + 1, y = k / LIGHT_TILE + 1;
            const Point *m = &s[y * RING + x];
            on[k] = m->on;
            if (!m->on) continue;
            b->spot_used[i] = 1;
            Vector3 sum = { 0 };
            float all = 0;
            for (int j = 0; j < 9; j++) {                                               // the light from around is blurred a little: it is made of few rays
                const Point *o = &s[(y + j / 3 - 1) * RING + x + j % 3 - 1];
                if (!o->on || Vector3DotProduct(o->n, m->n) < 0.9f || fabsf(Vector3DotProduct(Vector3Subtract(o->p, m->p), m->n)) > b->grid.cell * 0.1f) continue;
                const float w = (j % 3 == 1 ? 2.0f : 1.0f) * (j / 3 == 1 ? 2.0f : 1.0f);
                sum = Vector3Add(sum, Vector3Scale(o->around, w));
                all += w;
            }
            const Vector3 fine = Vector3Add(Vector3Scale(sum, 1 / all), m->lamps), grid = finished_at(b, m->p, m->n);
            const float nudge = (float)(scramble((uint32_t)i * 64u + (uint32_t)k) & 255) / 256.0f;                              // (so that slow changes have no steps)
            px[k * 4] = ratio(fine.x, grid.x, nudge); px[k * 4 + 1] = ratio(fine.y, grid.y, nudge); px[k * 4 + 2] = ratio(fine.z, grid.z, nudge);
            px[k * 4 + 3] = (uint8_t)Clamp((m->depth + LIGHT_MARGIN) / (1 + 2 * LIGHT_MARGIN) * 255 + 0.5f, 1, 255);
        }
        for (int ring = 0; ring < LIGHT_TILE && b->spot_used[i]; ring++) {              // points off the surface, or in something, get their neighbours' light
            bool was[LIGHT_TILE * LIGHT_TILE], missing = false;
            memcpy(was, on, sizeof was);
            for (int k = 0; k < LIGHT_TILE * LIGHT_TILE; k++) {
                if (was[k]) continue;
                int sum[4] = { 0 }, all = 0;
                for (int j = 0; j < 9; j++) {
                    const int x = k % LIGHT_TILE + j % 3 - 1, y = k / LIGHT_TILE + j / 3 - 1, o = y * LIGHT_TILE + x;
                    if (x < 0 || y < 0 || x >= LIGHT_TILE || y >= LIGHT_TILE || !was[o]) continue;
                    for (int e = 0; e < 4; e++) sum[e] += px[o * 4 + e];
                    all++;
                }
                if (!all) { missing = true; continue; }
                for (int e = 0; e < 4; e++) px[k * 4 + e] = (uint8_t)(sum[e] / all);
                on[k] = true;
            }
            if (!missing) break;
        }
    }
}

// Which cells have something facing which side. How many there are; list may be NULL
static int find_tiles(const LightBake *b, const int n[3], float cell, uint8_t *mark) {
    int found = 0;
    for (int i = 0; i < b->scene.tri_n; i++) {
        const BakeTriangle *t = &b->scene.tri[i];
        const bool both = b->scene.surface[t->surface].two_sided;
        float p[3][3], lo[3], hi[3], m[3];
        const Vector3 nw = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(t->p[1], t->p[0]), Vector3Subtract(t->p[2], t->p[0])));
        int from[3], to[3];
        bool out = false;
        for (int a = 0; a < 3; a++) {
            for (int k = 0; k < 3; k++) p[k][a] = (Vector3DotProduct(Vector3Subtract(t->p[k], b->pos), b->axis[a]) + part(b->half, a)) / cell;
            lo[a] = fminf(p[0][a], fminf(p[1][a], p[2][a])) - 0.01f;
            hi[a] = fmaxf(p[0][a], fmaxf(p[1][a], p[2][a])) + 0.01f;
            m[a] = Vector3DotProduct(nw, b->axis[a]);
            if (hi[a] < 0 || lo[a] > (float)n[a]) { out = true; break; }
            from[a] = (int)fmaxf(lo[a], 0);
            to[a] = (int)fminf(hi[a], (float)(n[a] - 1));
        }
        if (out) continue;
        const float reach = (fabsf(m[0]) + fabsf(m[1]) + fabsf(m[2])) * 0.51f;
        for (int y = from[1]; y <= to[1]; y++) for (int z = from[2]; z <= to[2]; z++) for (int x = from[0]; x <= to[0]; x++) {
            if (fabsf(m[0] * ((float)x + 0.5f - p[0][0]) + m[1] * ((float)y + 0.5f - p[0][1]) + m[2] * ((float)z + 0.5f - p[0][2])) > reach) continue;
            uint8_t *k = &mark[(y * n[2] + z) * n[0] + x];
            for (int s = 0; s < 6; s++) {
                const float f = s & 1 ? -m[s / 2] : m[s / 2];
                if ((f > 0.25f || (both && f < -0.25f)) && !(*k >> s & 1)) { *k |= (uint8_t)(1 << s); found++; }
            }
        }
    }
    return found;
}

static bool begin_fine(LightBake *b) {
    LightGrid *g = &b->grid;
    for (float step = fmaxf(b->v.detail, 0.005f);; step *= 1.15f) {
        const float cell = step * (LIGHT_TILE - 1);
        double all = 1;
        int n[3];
        for (int a = 0; a < 3; a++) { n[a] = (int)Clamp(ceilf(part(b->half, a) * 2 / cell - 0.001f), 1, 1e6f); all *= n[a]; }
        if (all > 600000 || n[0] > 2048 || n[1] > 2048 || n[2] > 2048) continue;
        uint8_t *mark = calloc((size_t)all, 1);
        if (!mark) return false;
        const int found = find_tiles(b, n, cell, mark);
        if (found > LIGHT_VOLUME_TILES) { free(mark); continue; }
        if (step > b->v.detail * 1.01f) Log_Info("LightVolume: a detail of %.3g m is too fine for so large a box; it is baked with %.3g", (double)b->v.detail, (double)step);
        memcpy(g->cells, n, sizeof n);
        g->cell = cell;
        b->spot = malloc(sizeof *b->spot * (size_t)(found + 1));
        b->spot_px = calloc((size_t)found + 1, LIGHT_TILE * LIGHT_TILE * 4);
        b->spot_used = calloc((size_t)found + 1, 1);
        const bool ok = b->spot && b->spot_px && b->spot_used;
        for (int i = 0; ok && i < (int)all; i++) for (int s = 0; s < 6; s++) if (mark[i] >> s & 1) b->spot[b->spots++] = (uint32_t)(i * 6 + s);
        free(mark);
        return ok;
    }
}

static bool end_fine(LightBake *b) {
    LightGrid *g = &b->grid;
    const size_t all = (size_t)g->cells[0] * (size_t)g->cells[1] * (size_t)g->cells[2];
    if (!b->spots) return true;
    g->index = calloc(all * 6, sizeof *g->index);
    if (!g->index) return false;
    g->tile = b->spot_px;
    b->spot_px = NULL;
    const size_t size = LIGHT_TILE * LIGHT_TILE * 4;
    for (int i = 0; i < b->spots; i++) {
        if (!b->spot_used[i]) continue;
        memmove(g->tile + (size_t)g->tiles * size, g->tile + (size_t)i * size, size);
        g->index[((size_t)(b->spot[i] % 6 / 2) * all + b->spot[i] / 6) * 2 + b->spot[i] % 6 % 2] = (uint16_t)++g->tiles;
    }
    return true;
}

// ---------- Taking the scene ----------

static int map_of(LightBake *b, int id) {
    if (id <= 0 || (unsigned)id == Render_WhiteImage().id) return -1;
    for (int i = 0; i < b->map_n; i++) if (b->map[i].id == id) return b->map[i].px ? i : -1;
    Map *grown = realloc(b->map, sizeof *b->map * (size_t)(b->map_n + 1));
    if (!grown) return -1;
    b->map = grown;
    Map *m = &b->map[b->map_n++];
    *m = (Map){ .id = id };
    RenderImageInfo info = Render_ImageInfo((RenderImage){ (unsigned)id });
    unsigned char *px = MatCache_Pixels((unsigned)id, &info.width, &info.height);
    if (!px && (info = Render_ImageInfo((RenderImage){ (unsigned)id })).width > 0 && info.height > 0) px = Render_ReadImage((RenderImage){ (unsigned)id });
    if (!px) return -1;
    m->w = info.width < 256 ? info.width : 256;                                        // averaged down: a ray has no use for more
    m->h = info.height < 256 ? info.height : 256;
    m->px = malloc((size_t)m->w * (size_t)m->h * sizeof(Color));
    for (int y = 0; m->px && y < m->h; y++)
        for (int x = 0; x < m->w; x++) {
            int x0 = x * info.width / m->w, x1 = (x + 1) * info.width / m->w, y0 = y * info.height / m->h, y1 = (y + 1) * info.height / m->h, s[4] = { 0 }, n = 0;
            for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++, n++) for (int k = 0; k < 4; k++) s[k] += px[(j * info.width + i) * 4 + k];
            m->px[y * m->w + x] = (Color){ (unsigned char)(s[0] / n), (unsigned char)(s[1] / n), (unsigned char)(s[2] / n), (unsigned char)(s[3] / n) };
        }
    free(px);
    return m->px ? b->map_n - 1 : -1;
}

static Vector3 mean(const Map *m) {
    double s[3] = { 0 };
    for (int i = 0; i < m->w * m->h; i++) { s[0] += m->px[i].r; s[1] += m->px[i].g; s[2] += m->px[i].b; }
    double k = 1.0 / (255.0 * m->w * m->h);
    return (Vector3){ (float)(s[0] * k), (float)(s[1] * k), (float)(s[2] * k) };
}

// A layer's colour picture, and the colour it is multiplied with
static unsigned layer_picture(const char *root, const Terrain *t, int i, Vector3 *color) {
    const char *path = Terrain_LayerTexture(t, i);
    *color = rgb(Terrain_LayerTint(t, i), 1);
    const char *file = Asset_IsRef(path) ? Assets_Resolve(root, path) : path;
    if (!file || !IsFileExtension(file, MATERIAL_EXT)) return MatCache_Surface(root, path, TEX_COLOR).id;
    const LoadedMaterial *lm = MatCache_Material(root, path);
    if (lm) *color = Vector3Multiply(*color, rgb(lm->m.albedo, 1));
    return lm ? lm->albedo.id : 0;
}

static void take_ground(LightBake *b, const char *root, const Terrain *t, BoundingBox reach) {
    Vector3 c = Terrain_Center(t), layer[TERRAIN_LAYERS];
    float half = Terrain_Size(t) * 0.5f, step = Terrain_Spacing(t);
    for (int i = 0; i < TERRAIN_LAYERS; i++) layer_picture(root, t, i, &layer[i]);
    MatCache_Wait();
    for (int i = 0; i < TERRAIN_LAYERS; i++) {
        int m = map_of(b, (int)layer_picture(root, t, i, &layer[i]));
        if (m >= 0) layer[i] = Vector3Multiply(layer[i], mean(&b->map[m]));
    }
    float x0 = fmaxf(c.x - half, reach.min.x), x1 = fminf(c.x + half, reach.max.x), z0 = fmaxf(c.z - half, reach.min.z), z1 = fminf(c.z + half, reach.max.z);
    x0 = c.x - half + floorf((x0 - c.x + half) / step) * step;
    z0 = c.z - half + floorf((z0 - c.z + half) / step) * step;
    while ((x1 - x0) / step * ((z1 - z0) / step) > 1e6f) step *= 2;
    int s = BakeScene_Surface(&b->scene, (BakeSurface){ .color = { 1, 1, 1, 1 }, .color_map = -1, .emission_map = -1 });
    for (float x = x0; x < x1 - step * 0.01f; x += step)
        for (float z = z0; z < z1 - step * 0.01f; z += step) {
            float mx = x + step * 0.5f, mz = z + step * 0.5f, w[TERRAIN_LAYERS];
            if (!Terrain_Contains(t, mx, mz) || Terrain_IsHole(t, mx, mz)) continue;
            Terrain_SplatAt(t, mx, mz, w);
            Vector3 k = { 0 }, p[4];
            for (int i = 0; i < TERRAIN_LAYERS; i++) k = Vector3Add(k, Vector3Scale(layer[i], w[i]));
            for (int i = 0; i < 4; i++) { p[i] = (Vector3){ x + (i & 1 ? step : 0), 0, z + (i & 2 ? step : 0) }; p[i].y = Terrain_HeightAt(t, p[i].x, p[i].z); }
            BakeTriangle a = { .p = { p[0], p[2], p[1] }, .surface = s, .tint = { (unsigned char)Clamp(k.x * 255, 0, 255), (unsigned char)Clamp(k.y * 255, 0, 255), (unsigned char)Clamp(k.z * 255, 0, 255), 255 } }, d = a;
            d.p[0] = p[1]; d.p[1] = p[2]; d.p[2] = p[3];
            BakeScene_Add(&b->scene, a);
            BakeScene_Add(&b->scene, d);
        }
}

static bool take_lamps(LightBake *b, const World *world) {
    ComponentId ids[] = { World_FindComponent(world, "Light"), World_FindComponent(world, "WorldTransform") };
    int cap = 0;
    Vector3 sun, ambient;
    Terrain_GetLighting(NULL, NULL, &ambient);
    b->flat = ambient;
    bool has_sun = false;
    if (ids[0] != COMPONENT_NONE && ids[1] != COMPONENT_NONE)
        for (Query q = World_Query((World *)world, ids, 2); Query_Next(&q);) {
            const CLight *l = q.data[0];
            Matrix m = ((const CWorldTransform *)q.data[1])->matrix;
            if (l->type == LIGHT_DIRECTIONAL && has_sun) continue;
            Lamp a = { .type = l->type, .pos = { m.m12, m.m13, m.m14 }, .dir = Vector3Normalize((Vector3){ -m.m8, -m.m9, -m.m10 }), .color = rgb(l->color, l->intensity),
                       .right = Vector3Scale(Vector3Normalize((Vector3){ m.m0, m.m1, m.m2 }), l->area_size.x * 0.5f), .up = Vector3Scale(Vector3Normalize((Vector3){ m.m4, m.m5, m.m6 }), l->area_size.y * 0.5f),
                       .range = fmaxf(l->range, 0.1f), .baked = l->baked && l->type != LIGHT_DIRECTIONAL,
                       .outer = cosf(fminf(l->spot_angle, 179) * 0.5f * DEG2RAD), .inner = cosf(fminf(l->spot_angle, 179) * 0.5f * (1 - Clamp(l->spot_softness, 0, 1)) * DEG2RAD) };
            if (l->type == LIGHT_DIRECTIONAL) {
                has_sun = true;
                b->flat = rgb(l->ambient, l->ambient_intensity);
                b->to_sun = Vector3Negate(a.dir);
                if (b->has_sky && b->sky.mode == SKY_REALISTIC && b->sky.color_sun) a.color = Vector3Multiply(a.color, Air_Sun(b->to_sun, b->sky.haze));
                b->sun = Vector3Scale(rgb(l->color, 1), b->sky.sun_glow * Clamp((b->to_sun.y + 0.1f) / 0.15f, 0, 1));
            }
            if (l->intensity <= 0) continue;
            if (b->lamp_n == cap) {
                Lamp *grown = realloc(b->lamp, sizeof *b->lamp * (size_t)(cap = cap ? cap * 2 : 32));
                if (!grown) return false;
                b->lamp = grown;
            }
            b->lamp[b->lamp_n++] = a;
        }
    if (!has_sun) {                                                                    // the default one
        Vector3 dir;
        Terrain_GetLighting(&dir, &sun, NULL);
        Lamp *grown = realloc(b->lamp, sizeof *b->lamp * (size_t)(b->lamp_n + 1));
        if (!grown) return false;
        b->lamp = grown;
        b->lamp[b->lamp_n++] = (Lamp){ .type = LIGHT_DIRECTIONAL, .dir = Vector3Normalize(dir), .color = sun };
    }
    return true;
}

LightBake *LightBake_Start(const World *world, ModelCache *c, Terrain *terrain, Entity volume) {
    ComponentId vid = world ? World_FindComponent(world, CLightVolumeType.name) : COMPONENT_NONE, wid = world ? World_FindComponent(world, "WorldTransform") : COMPONENT_NONE;
    const CLightVolume *v = vid != COMPONENT_NONE ? World_GetRaw((World *)world, volume, vid) : NULL;
    const CWorldTransform *wt = wid != COMPONENT_NONE ? World_GetRaw((World *)world, volume, wid) : NULL;
    if (!v || !wt || !c || !ModelCache_Gpu(c)) return NULL;
    LightBake *b = calloc(1, sizeof *b);
    if (!b) return NULL;
    b->v = *v;
    b->v.rays = v->rays < 16 ? 16 : v->rays > 16384 ? 16384 : v->rays;
    b->rounds = v->bounces < 1 ? 1 : v->bounces > 16 ? 16 : v->bounces;
    Matrix m = wt->matrix;
    b->pos = (Vector3){ m.m12, m.m13, m.m14 };
    Vector3 axis[3] = { { m.m0, m.m1, m.m2 }, { m.m4, m.m5, m.m6 }, { m.m8, m.m9, m.m10 } };
    b->half = (Vector3){ fabsf(v->size.x) * Vector3Length(axis[0]) * 0.5f, fabsf(v->size.y) * Vector3Length(axis[1]) * 0.5f, fabsf(v->size.z) * Vector3Length(axis[2]) * 0.5f };
    for (int i = 0; i < 3; i++) b->axis[i] = Vector3Normalize(axis[i]);
    b->points = LightVolume_Points(v, &m, b->n);
    float gap = fmaxf(b->half.x * 2 / (float)(b->n[0] - 1), fmaxf(b->half.y * 2 / (float)(b->n[1] - 1), b->half.z * 2 / (float)(b->n[2] - 1)));
    b->offset = gap * 0.35f;

    float r = Vector3Length(b->half), far = r * 2 + 50;                                 // what stands outside the box throws shadows and light into it
    BoundingBox reach = { { b->pos.x - far, b->pos.y - far, b->pos.z - far }, { b->pos.x + far, b->pos.y + far, b->pos.z + far } };
    char root[1024];
    ModelCache_FullPath(c, ".", root, sizeof root);
    size_t len = strlen(root);
    if (len >= 2 && strcmp(root + len - 2, "/.") == 0) root[len - 2] = '\0';
    Scene_BakeModels(world, c, reach, &b->scene);
    MatCache_Wait();                                                                    // (their pictures may still be on the way)
    for (int i = 0; i < b->scene.surface_n; i++) {
        b->scene.surface[i].color_map = map_of(b, b->scene.surface[i].color_map);
        b->scene.surface[i].emission_map = map_of(b, b->scene.surface[i].emission_map);
    }
    if (terrain) take_ground(b, root, terrain, reach);
    const CSky *sky = Sky_Find(world);
    b->sky_map = -1;
    if (sky && sky->light > 0) {
        b->sky = *sky;
        b->has_sky = true;
        if (sky->mode == SKY_PICTURE && sky->texture[0]) b->sky_map = map_of(b, (int)MatCache_Texture(root, sky->texture).id);
    }
    int n = b->scene.tri_n;
    b->order = malloc(sizeof *b->order * (size_t)(n + 1));
    b->node = malloc(sizeof *b->node * ((size_t)n * 2 + 2));
    b->light = calloc((size_t)b->points * 6, sizeof *b->light);
    b->before = calloc((size_t)b->points * 6, sizeof *b->before);
    b->lamps = calloc((size_t)b->points * 6, sizeof *b->lamps);
    b->inside = calloc((size_t)b->points, 1);
    if (!take_lamps(b, world) || b->scene.failed || !b->order || !b->node || !b->light || !b->before || !b->lamps || !b->inside) {
        Log_Error("LightVolume: not enough memory to bake");
        LightBake_Free(b);
        return NULL;
    }
    if (n) {
        for (int i = 0; i < n; i++) b->order[i] = i;
        b->node[0] = (Node){ .count = n };
        b->node_n = 1;
        split(b, 0, 0);
    }
    return b;
}

int LightBake_Triangles(const LightBake *b) { return b ? b->scene.tri_n : 0; }

// Points inside something get the light of those beside them, to fall back on where a surface has no other point near (in
// corners, between things that nearly touch): inside is then 2, and they count for next to nothing beside a real one
static void fill(LightBake *b, Vector3 *light) {
    for (int ring = 0; ring < 3; ring++) {
        for (int i = 0; i < b->points; i++) {
            if (b->inside[i] != 1) continue;
            int c[3] = { i % b->n[0], i / b->n[0] / b->n[2], i / b->n[0] % b->n[2] }, n = 0;
            Vector3 sum[6] = { 0 };
            for (int k = 0; k < 27; k++) {
                int x = c[0] + k % 3 - 1, y = c[1] + k / 3 % 3 - 1, z = c[2] + k / 9 - 1;
                if (x < 0 || y < 0 || z < 0 || x >= b->n[0] || y >= b->n[1] || z >= b->n[2]) continue;
                int at = (y * b->n[2] + z) * b->n[0] + x;
                if (b->inside[at] == 1 || b->inside[at] == 3) continue;
                for (int j = 0; j < 6; j++) sum[j] = Vector3Add(sum[j], light[at * 6 + j]);
                n++;
            }
            if (!n) continue;
            for (int j = 0; j < 6; j++) light[i * 6 + j] = Vector3Scale(sum[j], 1.0f / (float)n);
            b->inside[i] = 3;                                                           // (not yet for others of this ring)
        }
        for (int i = 0; i < b->points; i++) if (b->inside[i] == 3) b->inside[i] = 2;
    }
}

static bool finish_grid(LightBake *b) {
    LightGrid *g = &b->grid;
    g->texel = malloc((size_t)b->points * 24);
    if (!g->texel) return false;
    memcpy(g->n, b->n, sizeof b->n);
    g->offset = b->offset;
    Vector3 *all = b->light;                                                           // (the last round's own light, 'before', is still wanted)
    for (int i = 0; i < b->points * 6; i++) all[i] = Vector3Add(b->before[i], b->lamps[i]);
    fill(b, all);
    for (int k = 0; k < 6; k++)
        for (int i = 0; i < b->points; i++) {
            uint8_t *t = g->texel + ((size_t)k * (size_t)b->points + (size_t)i) * 4;
            if (b->inside[i] == 1) { memset(t, 0, 4); continue; }
            LightVolume_Encode(all[i * 6 + k], t);
            if (b->inside[i]) t[3] = (uint8_t)(t[3] < 96 ? 160 : t[3] + 64);
        }
    return true;
}

float LightBake_Step(LightBake *b, float ms) {
    if (!b) return 1;
    const double until = GetTime() + ms / 1000.0;
    const int threads = Jobs_ThreadCount();
    while (b->round < b->rounds) {
        int part_ = threads * 4, n = b->points - b->at < part_ ? b->points - b->at : part_;
        Jobs_ParallelFor(n, 1, do_points, b);
        b->at += n;
        if (b->at == b->points) {
            Vector3 *t = b->before; b->before = b->light; b->light = t;                // (what is done lies in 'before')
            b->at = 0;
            b->round++;
        }
        if (GetTime() >= until) break;
    }
    if (b->round == b->rounds && !b->fine_ready) {
        b->fine_ready = true;
        if (!finish_grid(b) || (b->v.detail > 0 && !begin_fine(b))) { b->failed = true; b->spots = 0; }
    }
    while (b->round == b->rounds && b->spot_at < b->spots && GetTime() < until) {
        const int n = b->spots - b->spot_at < threads * 2 ? b->spots - b->spot_at : threads * 2;
        Jobs_ParallelFor(n, 1, do_tiles, b);
        b->spot_at += n;
    }
    const float half = b->v.detail > 0 ? 0.5f : 1;
    if (b->round < b->rounds) return ((float)b->round + (float)b->at / (float)b->points) / (float)b->rounds * half;
    return b->spot_at < b->spots ? half + (1 - half) * (float)b->spot_at / (float)b->spots : 1;
}

bool LightBake_Finish(LightBake *b, const char *full_path) {
    if (!b || !b->fine_ready || b->spot_at < b->spots || b->written) return false;
    b->written = true;
    if (b->failed || !end_fine(b)) { Log_Error("LightVolume: not enough memory to bake"); return false; }
    const bool ok = LightGrid_Save(&b->grid, full_path);
    if (!ok) Log_Error("LightVolume: cannot write %s", full_path);
    return ok;
}

void LightBake_Free(LightBake *b) {
    if (!b) return;
    for (int i = 0; i < b->map_n; i++) free(b->map[i].px);
    free(b->map); free(b->lamp); free(b->scene.tri); free(b->scene.surface); free(b->order); free(b->node);
    free(b->light); free(b->before); free(b->lamps); free(b->inside);
    LightGrid_Free(&b->grid);
    free(b->spot); free(b->spot_px); free(b->spot_used);
    free(b);
}
