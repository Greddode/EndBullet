// Contacts between bodies' shapes, as the solver wants them: a few points that together hold a
// face on a face (a "manifold"), each with the same normal. And moving a shape until it touches,
// for bodies fast enough to pass through a wall in one step.
//
// Boxes: the separating axis test finds the direction in which the two overlap least. When that
// is a face's, the other shape's nearest face is cut to the outline of it and the corners of what
// is left are the points; when it is an edge against an edge, the point is where they cross.
#include "physics/physics_internal.h"
#include <float.h>
#include <math.h>
#include <string.h>

#define POLY_MAX 12

static inline float   dot(Vector3 a, Vector3 b)            { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline Vector3 add(Vector3 a, Vector3 b)            { return (Vector3){ a.x + b.x, a.y + b.y, a.z + b.z }; }
static inline Vector3 sub(Vector3 a, Vector3 b)            { return (Vector3){ a.x - b.x, a.y - b.y, a.z - b.z }; }
static inline Vector3 mul(Vector3 a, float s)              { return (Vector3){ a.x * s, a.y * s, a.z * s }; }
static inline Vector3 madd(Vector3 a, Vector3 d, float s)  { return (Vector3){ a.x + d.x * s, a.y + d.y * s, a.z + d.z * s }; }
static inline float   half(const PShape *b, int i)         { return i == 0 ? b->he.x : i == 1 ? b->he.y : b->he.z; }

// How far a box reaches from its centre along l
static inline float box_reach(const PShape *b, Vector3 l) {
    return b->he.x * fabsf(dot(b->ax[0], l)) + b->he.y * fabsf(dot(b->ax[1], l)) + b->he.z * fabsf(dot(b->ax[2], l));
}

static inline float box_small(const PShape *b) { return fminf(b->he.x, fminf(b->he.y, b->he.z)); }

// ---------- Polygons ----------

typedef struct { Vector3 p[POLY_MAX]; int n; } Poly;

// Keeps the part of the polygon where dot(p, n) <= d
static void poly_clip(Poly *in, Vector3 n, float d) {
    Poly out;
    out.n = 0;
    for (int i = 0; i < in->n; i++) {
        Vector3 p = in->p[i], q = in->p[(i + 1) % in->n];
        float a = dot(p, n) - d, b = dot(q, n) - d;
        if (a <= 0 && out.n < POLY_MAX) out.p[out.n++] = p;
        if (((a < 0 && b > 0) || (a > 0 && b < 0)) && out.n < POLY_MAX) out.p[out.n++] = madd(p, sub(q, p), a / (a - b));
    }
    *in = out;
}

// The box's face that looks most along dir
static Poly box_face(const PShape *b, Vector3 dir) {
    int k = 0;
    float best = -1, sign = 1;
    for (int i = 0; i < 3; i++) {
        float d = dot(b->ax[i], dir);
        if (fabsf(d) > best + 1e-4f) { best = fabsf(d); k = i; sign = d < 0 ? -1.0f : 1.0f; }
    }
    int u = (k + 1) % 3, v = (k + 2) % 3;
    Vector3 c = madd(b->c, b->ax[k], sign * half(b, k)), eu = mul(b->ax[u], half(b, u)), ev = mul(b->ax[v], half(b, v));
    Poly r;
    r.n = 4;
    r.p[0] = add(add(c, eu), ev);
    r.p[1] = add(sub(c, eu), ev);
    r.p[2] = sub(sub(c, eu), ev);
    r.p[3] = sub(add(c, eu), ev);
    return r;
}

// The points of poly that lie under (or within margin of) box r's face number k on the side
// 'sign', cut to that face's outline. out_n: the normal to report.
static int clip_to_box_face(const PShape *r, int k, float sign, Poly poly, float margin, Vector3 out_n, bool face, ManifoldPoint *out) {
    int u = (k + 1) % 3, v = (k + 2) % 3;
    float cu = dot(r->c, r->ax[u]), cv = dot(r->c, r->ax[v]);
    poly_clip(&poly, r->ax[u], cu + half(r, u));
    poly_clip(&poly, mul(r->ax[u], -1), -cu + half(r, u));
    poly_clip(&poly, r->ax[v], cv + half(r, v));
    poly_clip(&poly, mul(r->ax[v], -1), -cv + half(r, v));
    Vector3 n = mul(r->ax[k], sign);
    float d = dot(r->c, n) + half(r, k);
    int c = 0;
    for (int i = 0; i < poly.n; i++) {
        float gap = dot(poly.p[i], n) - d;
        if (gap <= margin) out[c++] = (ManifoldPoint){ out_n, madd(poly.p[i], n, -0.5f * gap), -gap, face };
    }
    return c;
}

// ---------- Keeping the best points ----------

int manifold_reduce(ManifoldPoint *p, int count) {
    if (count <= 4) return count;
    int keep[4];
    int a = 0;
    for (int i = 1; i < count; i++) if (p[i].depth > p[a].depth + 1e-4f) a = i;
    int b = -1;
    float best = 1e-8f;
    for (int i = 0; i < count; i++) {
        Vector3 d = sub(p[i].p, p[a].p);
        float l = dot(d, d);
        if (l > best * 1.001f) { best = l; b = i; }
    }
    if (b < 0) { p[0] = p[a]; return 1; }
    // The ones farthest to either side of the line a..b
    Vector3 side = Vector3CrossProduct(p[a].n, sub(p[b].p, p[a].p));
    int c = -1, d = -1;
    float len = sqrtf(dot(side, side)), hi = 1e-4f * len, lo = -1e-4f * len;
    for (int i = 0; i < count; i++) {
        if (i == a || i == b) continue;
        float s = dot(sub(p[i].p, p[a].p), side);
        if (s > hi) { hi = s; c = i; }
        if (s < lo) { lo = s; d = i; }
    }
    int n = 0;
    keep[n++] = a;
    keep[n++] = b;
    if (c >= 0) keep[n++] = c;
    if (d >= 0) keep[n++] = d;
    ManifoldPoint r[4];
    for (int i = 0; i < n; i++) r[i] = p[keep[i]];
    memcpy(p, r, (size_t)n * sizeof *r);
    return n;
}

// ---------- Edges ----------

// Where the lines p + s*u and q + t*w come closest, held to |s| <= hs, |t| <= ht (unit u, w)
static void edge_points(Vector3 p, Vector3 u, float hs, Vector3 q, Vector3 w, float ht, Vector3 *a, Vector3 *b) {
    Vector3 r = sub(p, q);
    float uw = dot(u, w), ur = dot(u, r), wr = dot(w, r), den = 1 - uw * uw;
    float s = den > 1e-6f ? Clamp((uw * wr - ur) / den, -hs, hs) : 0;
    float t = Clamp(wr + s * uw, -ht, ht);
    s = Clamp(t * uw - ur, -hs, hs);
    *a = madd(p, u, s);
    *b = madd(q, w, t);
}

// The middle of the box's edge along axis k that lies farthest along dir
static Vector3 box_edge(const PShape *b, int k, Vector3 dir) {
    Vector3 p = b->c;
    for (int i = 0; i < 3; i++)
        if (i != k) p = madd(p, b->ax[i], dot(b->ax[i], dir) > 0 ? half(b, i) : -half(b, i));
    return p;
}

// ---------- Box and box ----------

static int box_box(const PShape *a, const PShape *b, float margin, ManifoldPoint *out) {
    Vector3 d = sub(a->c, b->c);
    float best[2] = { FLT_MAX, FLT_MAX }, sign[2] = { 1, 1 };
    int axis[2] = { 0, 0 };
    for (int w = 0; w < 2; w++) {                       // a's faces, b's faces
        const PShape *r = w ? b : a, *o = w ? a : b;
        for (int i = 0; i < 3; i++) {
            float s = dot(d, r->ax[i]), overlap = half(r, i) + box_reach(o, r->ax[i]) - fabsf(s);
            if (overlap < -margin) return 0;
            if (overlap < best[w]) { best[w] = overlap; axis[w] = i; sign[w] = s < 0 ? -1.0f : 1.0f; }
        }
    }
    float eb = FLT_MAX;
    Vector3 en = { 0 };
    int ei = 0, ej = 0;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            Vector3 l = Vector3CrossProduct(a->ax[i], b->ax[j]);
            float len = sqrtf(dot(l, l));
            if (len < 1e-3f) continue;                  // nearly parallel: the faces cover it
            l = mul(l, 1 / len);
            float s = dot(d, l);
            if (s < 0) { l = mul(l, -1); s = -s; }
            float overlap = box_reach(a, l) + box_reach(b, l) - s;
            if (overlap < -margin) return 0;
            if (overlap < eb) { eb = overlap; en = l; ei = i; ej = j; }
        }
    float small = fminf(box_small(a), box_small(b)), tol = fminf(0.01f, 0.05f * small);
    float face = fminf(best[0], best[1]);
    if (eb < face - tol - 0.05f * fabsf(face)) {        // an edge only when it is clearly better
        Vector3 pa, pb;
        edge_points(box_edge(a, ei, mul(en, -1)), a->ax[ei], half(a, ei), box_edge(b, ej, en), b->ax[ej], half(b, ej), &pa, &pb);
        out[0] = (ManifoldPoint){ en, mul(add(pa, pb), 0.5f), eb, false };
        return 1;
    }
    int w = best[0] < best[1] - tol ? 0 : 1;            // b's face unless a's is clearly better, so it does not flip
    const PShape *r = w ? b : a, *o = w ? a : b;
    int k = axis[w];
    Vector3 n = mul(r->ax[k], sign[w]);                 // pushes a out of b
    float rs = w ? sign[w] : -sign[w];                  // the reference face looks toward the other box
    ManifoldPoint pts[POLY_MAX];
    int c = clip_to_box_face(r, k, rs, box_face(o, mul(r->ax[k], -rs)), margin, n, w == 1, pts);
    c = manifold_reduce(pts, c);
    memcpy(out, pts, (size_t)c * sizeof *out);
    return c;
}

// ---------- Box and triangle ----------

// The least the box has to move along l (either way) to clear the triangle; *sign says which way
static float tri_overlap(const PShape *bx, const PShape *t, Vector3 l, float *sign) {
    float a = dot(t->a, l), b = dot(t->b, l), c = dot(t->c, l), m = dot(bx->c, l), r = box_reach(bx, l);
    float up = fmaxf(a, fmaxf(b, c)) - (m - r), down = (m + r) - fminf(a, fminf(b, c));
    *sign = up <= down ? 1.0f : -1.0f;
    return fminf(up, down);
}

static int box_triangle(const PShape *a, const PShape *t, float margin, bool ground, ManifoldPoint *out) {
    float centre = dot(sub(a->c, t->a), t->n);
    float flat = box_reach(a, t->n) - centre;
    if (flat < -margin || (centre < 0 && !ground)) return 0;
    const Vector3 v[3] = { t->a, t->b, t->c };
    float best = FLT_MAX, bsign = 1, eb = FLT_MAX;
    int axis = -1, ei = -1, ej = 0;
    Vector3 en = { 0 };
    for (int i = 0; i < 3; i++) {
        float s, o = tri_overlap(a, t, a->ax[i], &s);
        if (o < -margin) return 0;
        if (o < best && s * dot(a->ax[i], t->n) > -0.05f) { best = o; axis = i; bsign = s; }     // never out of the back
    }
    for (int j = 0; j < 3; j++) {
        Vector3 e = sub(v[(j + 1) % 3], v[j]);
        float el = sqrtf(dot(e, e));
        if (el < 1e-6f) continue;
        e = mul(e, 1 / el);
        for (int i = 0; i < 3; i++) {
            Vector3 l = Vector3CrossProduct(a->ax[i], e);
            float len = sqrtf(dot(l, l)), s;
            if (len < 1e-3f) continue;
            l = mul(l, 1 / len);
            float o = tri_overlap(a, t, l, &s);
            if (o < -margin) return 0;
            if (o < eb && s * dot(l, t->n) > -0.05f) { eb = o; en = mul(l, s); ei = i; ej = j; }
        }
    }
    float tol = fminf(0.015f, 0.25f * box_small(a));
    ManifoldPoint pts[POLY_MAX];
    if (centre < 0 || flat <= fminf(best, eb) + tol) {  // on (or sunk into) the triangle's own face
        Poly p = box_face(a, mul(t->n, -1));
        for (int j = 0; j < 3; j++) {
            Vector3 out_dir = Vector3Normalize(Vector3CrossProduct(sub(v[(j + 1) % 3], v[j]), t->n));
            poly_clip(&p, out_dir, dot(v[j], out_dir));
        }
        int c = 0;
        for (int i = 0; i < p.n; i++) {
            float gap = dot(sub(p.p[i], t->a), t->n);
            if (gap <= margin) pts[c++] = (ManifoldPoint){ t->n, madd(p.p[i], t->n, -0.5f * gap), -gap, true };
        }
        c = manifold_reduce(pts, c);
        memcpy(out, pts, (size_t)c * sizeof *out);
        return c;
    }
    if (axis < 0 && ei < 0) return 0;
    if (axis < 0 || eb < best - fminf(0.01f, 0.05f * box_small(a)) - 0.05f * fabsf(best)) {      // edge against edge
        Vector3 mid = mul(add(v[ej], v[(ej + 1) % 3]), 0.5f), e = sub(v[(ej + 1) % 3], v[ej]), pa, pb;
        float el = sqrtf(dot(e, e));
        edge_points(box_edge(a, ei, mul(en, -1)), a->ax[ei], half(a, ei), mid, mul(e, 1 / el), el * 0.5f, &pa, &pb);
        out[0] = (ManifoldPoint){ en, mul(add(pa, pb), 0.5f), eb, false };
        return 1;
    }
    Poly p = { { v[0], v[1], v[2] }, 3 };               // a corner or an edge of the triangle in the box's face
    int c = clip_to_box_face(a, axis, -bsign, p, margin, mul(a->ax[axis], bsign), false, pts);
    c = manifold_reduce(pts, c);
    memcpy(out, pts, (size_t)c * sizeof *out);
    return c;
}

// ---------- Any pair ----------

static bool is_face(const PShape *b, Vector3 n) {
    if (b->type == PS_TRIANGLE) return dot(n, b->n) > 0.9999f;
    if (b->type == PS_BOX)
        for (int i = 0; i < 3; i++) if (fabsf(dot(n, b->ax[i])) > 0.9999f) return true;
    return false;
}

static bool round_point(const PShape *s, const PShape *t, float margin, bool ground, ManifoldPoint *out) {
    PhysicsContact c;
    if (t->type == PS_TRIANGLE && !ground && dot(sub(mul(add(s->a, s->b), 0.5f), t->a), t->n) < 0) return false;
    if (!pshape_contact(s, t, margin, &c)) return false;
    *out = (ManifoldPoint){ c.normal, c.point, c.depth, is_face(t, c.normal) };
    return true;
}

// A round shape: where it is closest, and for a capsule its two ends too, so that one lying on
// its side is held at both
static int round_any(const PShape *s, const PShape *t, float margin, bool ground, ManifoldPoint *out) {
    int n = 0;
    if (round_point(s, t, margin, ground, &out[n])) n++;
    if (!n || s->type != PS_CAPSULE || t->type == PS_SPHERE) return n;
    ManifoldPoint near = out[0];
    float r2 = s->r * s->r;
    ManifoldPoint e[2];
    bool has[2];
    for (int k = 0; k < 2; k++) {
        PShape end = *s;
        end.type = PS_SPHERE;
        end.a = end.b = k ? s->b : s->a;
        has[k] = round_point(&end, t, margin, ground, &e[k]) && dot(e[k].n, near.n) > 0.95f;
    }
    if (has[0] && has[1] && dot(sub(e[0].p, e[1].p), sub(e[0].p, e[1].p)) > 0.01f * r2) {
        out[0] = e[0];
        out[1] = e[1];
        return 2;
    }
    for (int k = 0; k < 2; k++) {
        Vector3 d = sub(e[k].p, near.p);
        if (has[k] && dot(d, d) > 0.01f * r2) out[n++] = e[k];
    }
    return n;
}

int shape_manifold(const PShape *a, const PShape *b, float margin, bool ground, ManifoldPoint out[MANIFOLD_MAX]) {
    if (pshape_is_round(a)) {
        if (a->type == PS_SPHERE && b->type == PS_CAPSULE) return round_point(a, b, margin, ground, out);
        return round_any(a, b, margin, ground, out);
    }
    if (b->type == PS_TRIANGLE) return box_triangle(a, b, margin, ground, out);
    if (b->type == PS_BOX) return box_box(a, b, margin, out);
    int n = round_any(b, a, margin, false, out);        // the round one out of the box, then the other way round
    for (int i = 0; i < n; i++) { out[i].n = mul(out[i].n, -1); out[i].face = false; }
    return n;
}

// ---------- Moving until it touches ----------

// The time in which [amn, amx] moving at speed v overlaps [bmn, bmx], kept to [*in, *out]
static bool slab(float amn, float amx, float v, float bmn, float bmx, float *in, float *out, bool *entered) {
    *entered = false;
    if (fabsf(v) < 1e-9f) return amx > bmn && amn < bmx;
    float t0 = (v > 0 ? bmn - amx : bmx - amn) / v, t1 = (v > 0 ? bmx - amn : bmn - amx) / v;
    if (t0 > *in) { *in = t0; *entered = true; }
    if (t1 < *out) *out = t1;
    return *in < *out;
}

static bool cast_axis(const PShape *a, Vector3 motion, const PShape *b, Vector3 l, float *in, float *out, Vector3 *n) {
    float len = dot(l, l);
    if (len < 1e-8f) return true;
    l = mul(l, 1 / sqrtf(len));
    float c = dot(a->c, l), r = box_reach(a, l), mn, mx, v = dot(motion, l);
    if (b->type == PS_BOX) {
        float bc = dot(b->c, l), br = box_reach(b, l);
        mn = bc - br; mx = bc + br;
    } else {
        float x = dot(b->a, l), y = dot(b->b, l), z = dot(b->c, l);
        mn = fminf(x, fminf(y, z)); mx = fmaxf(x, fmaxf(y, z));
    }
    bool entered;
    if (!slab(c - r, c + r, v, mn, mx, in, out, &entered)) return false;
    if (entered) *n = v > 0 ? mul(l, -1) : l;
    return true;
}

// Boxes move in a straight line, so each separating axis gives the time in which they overlap on
// it: they touch when the last one starts, if none has ended by then
static bool cast_box(const PShape *a, Vector3 motion, const PShape *b, float *fraction, Vector3 *n) {
    float in = -FLT_MAX, out = FLT_MAX;
    if (b->type == PS_TRIANGLE) {
        if (dot(motion, b->n) >= 0 || dot(sub(a->c, b->a), b->n) < 0) return false;     // one-sided
        if (!cast_axis(a, motion, b, b->n, &in, &out, n)) return false;
    }
    for (int i = 0; i < 3; i++) if (!cast_axis(a, motion, b, a->ax[i], &in, &out, n)) return false;
    if (b->type == PS_BOX) {
        for (int i = 0; i < 3; i++) if (!cast_axis(a, motion, b, b->ax[i], &in, &out, n)) return false;
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) if (!cast_axis(a, motion, b, Vector3CrossProduct(a->ax[i], b->ax[j]), &in, &out, n)) return false;
    } else {
        const Vector3 e[3] = { sub(b->b, b->a), sub(b->c, b->b), sub(b->a, b->c) };
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) if (!cast_axis(a, motion, b, Vector3CrossProduct(a->ax[i], e[j]), &in, &out, n)) return false;
    }
    if (in < 0 || in > 1) return false;                 // in it from the start, or too far away
    *fraction = in;
    return true;
}

bool shape_cast(const PShape *a, Vector3 motion, const PShape *b, float give, float *fraction) {
    // A shape a little smaller is moved, so that sliding along a floor is not a hit
    PShape s = *a;
    float f, shrunk;
    Vector3 n = { 0, 1, 0 }, p;
    if (pshape_is_round(a)) {
        s.r = fmaxf(a->r - give, 0);
        shrunk = a->r - s.r;
        PhysicsContact c;
        if (pshape_contact(&s, b, 0, &c) && c.depth > 1e-4f) return false;       // in it from the start
        if (!pshape_sweep(&s, motion, b, &f, &n, &p)) return false;
    } else {
        s.he = (Vector3){ fmaxf(a->he.x - give, 0), fmaxf(a->he.y - give, 0), fmaxf(a->he.z - give, 0) };
        if (pshape_is_round(b)) {                       // the round one, moving the other way
            PhysicsContact c;
            if (pshape_contact(b, &s, 0, &c) && c.depth > 1e-4f) return false;
            if (!pshape_sweep(b, mul(motion, -1), &s, &f, &n, &p)) return false;
            n = mul(n, -1);
        } else if (!cast_box(&s, motion, b, &f, &n)) return false;
        shrunk = box_reach(a, n) - box_reach(&s, n);
    }
    float into = -dot(motion, n);                       // back to where the whole shape touches
    if (into > 1e-9f) f -= shrunk / into;
    *fraction = Clamp(f, 0, 1);
    return true;
}
