// Shape math: closest points, contacts, overlap tests, raycasts and sweeps for spheres,
// capsules, oriented boxes and (terrain) triangles. No world, no allocation.
#include "physics/physics_internal.h"
#include <float.h>
#include <math.h>

#define EPS       1e-9f
#define SWEEP_TOL 1e-4f      // a sweep stops this close to contact (metres)

static inline Vector3 vadd(Vector3 a, Vector3 b)   { return (Vector3){ a.x + b.x, a.y + b.y, a.z + b.z }; }
static inline Vector3 vsub(Vector3 a, Vector3 b)   { return (Vector3){ a.x - b.x, a.y - b.y, a.z - b.z }; }
static inline Vector3 vmul(Vector3 a, float s)     { return (Vector3){ a.x * s, a.y * s, a.z * s }; }
static inline float   vdot(Vector3 a, Vector3 b)   { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline Vector3 vcross(Vector3 a, Vector3 b) { return Vector3CrossProduct(a, b); }
static inline float   vlen(Vector3 a)              { return sqrtf(vdot(a, a)); }
static inline float   clamp01(float x)             { return x < 0 ? 0 : x > 1 ? 1 : x; }
static inline float   vget(Vector3 v, int i)       { return i == 0 ? v.x : i == 1 ? v.y : v.z; }
static inline void    vset(Vector3 *v, int i, float x) { if (i == 0) v->x = x; else if (i == 1) v->y = x; else v->z = x; }

// ---------- Building shapes ----------

PhysicsShape PhysicsShape_Sphere(Vector3 c, float r) {
    return (PhysicsShape){ .type = PHYS_SHAPE_SPHERE, .a = c, .b = c, .radius = r, .rotation = { 0, 0, 0, 1 } };
}
PhysicsShape PhysicsShape_Capsule(Vector3 a, Vector3 b, float r) {
    return (PhysicsShape){ .type = PHYS_SHAPE_CAPSULE, .a = a, .b = b, .radius = r, .rotation = { 0, 0, 0, 1 } };
}
PhysicsShape PhysicsShape_Box(Vector3 c, Quaternion q, Vector3 he) {
    return (PhysicsShape){ .type = PHYS_SHAPE_BOX, .a = c, .b = c, .rotation = q, .half_extents = he };
}

PShape pshape_from_public(const PhysicsShape *s) {
    PShape p = { 0 };
    p.type = s->type;
    switch (s->type) {
    case PHYS_SHAPE_CAPSULE: p.a = s->a; p.b = s->b; p.r = s->radius; break;
    case PHYS_SHAPE_BOX: {
        Quaternion q = QuaternionNormalize(s->rotation);
        p.c = s->a;
        p.ax[0] = Vector3RotateByQuaternion((Vector3){ 1, 0, 0 }, q);
        p.ax[1] = Vector3RotateByQuaternion((Vector3){ 0, 1, 0 }, q);
        p.ax[2] = Vector3RotateByQuaternion((Vector3){ 0, 0, 1 }, q);
        p.he = s->half_extents;
        p.a = p.b = s->a;
        break;
    }
    default: p.type = PS_SPHERE; p.a = p.b = s->a; p.r = s->radius; break;
    }
    return p;
}

PShape pshape_triangle_wound(Vector3 a, Vector3 b, Vector3 c) {
    PShape p = { 0 };
    p.type = PS_TRIANGLE;
    Vector3 n = vcross(vsub(b, a), vsub(c, a));
    float l = vlen(n);
    p.a = a; p.b = b; p.c = c;
    p.n = l > EPS ? vmul(n, 1.0f / l) : (Vector3){ 0, 1, 0 };
    return p;
}

PShape pshape_triangle(Vector3 a, Vector3 b, Vector3 c) {
    PShape p = { 0 };
    p.type = PS_TRIANGLE;
    Vector3 n = vcross(vsub(b, a), vsub(c, a));
    if (n.y < 0) { Vector3 t = b; b = c; c = t; n = vmul(n, -1); }
    float l = vlen(n);
    p.a = a; p.b = b; p.c = c;
    p.n = l > EPS ? vmul(n, 1.0f / l) : (Vector3){ 0, 1, 0 };
    return p;
}

void pshape_bounds(const PShape *s, Vector3 *mn, Vector3 *mx) {
    switch (s->type) {
    case PS_BOX: {
        Vector3 e;
        e.x = fabsf(s->ax[0].x) * s->he.x + fabsf(s->ax[1].x) * s->he.y + fabsf(s->ax[2].x) * s->he.z;
        e.y = fabsf(s->ax[0].y) * s->he.x + fabsf(s->ax[1].y) * s->he.y + fabsf(s->ax[2].y) * s->he.z;
        e.z = fabsf(s->ax[0].z) * s->he.x + fabsf(s->ax[1].z) * s->he.y + fabsf(s->ax[2].z) * s->he.z;
        *mn = vsub(s->c, e); *mx = vadd(s->c, e);
        break;
    }
    case PS_TRIANGLE:
        *mn = Vector3Min(s->a, Vector3Min(s->b, s->c));
        *mx = Vector3Max(s->a, Vector3Max(s->b, s->c));
        break;
    default: {
        Vector3 r = { s->r, s->r, s->r };
        *mn = vsub(Vector3Min(s->a, s->b), r);
        *mx = vadd(Vector3Max(s->a, s->b), r);
        break;
    }
    }
}

BoundingBox PhysicsShape_Bounds(const PhysicsShape *s) {
    PShape p = pshape_from_public(s);
    BoundingBox b;
    pshape_bounds(&p, &b.min, &b.max);
    return b;
}

// ---------- Closest points ----------

static float point_segment(Vector3 p, Vector3 a, Vector3 b, Vector3 *q) {
    Vector3 d = vsub(b, a);
    float dd = vdot(d, d);
    float t = dd > EPS ? clamp01(vdot(vsub(p, a), d) / dd) : 0.0f;
    *q = vadd(a, vmul(d, t));
    return vlen(vsub(p, *q));
}

// Closest points of segments p1..q1 and p2..q2 (Ericson, Real-Time Collision Detection 5.1.9)
static float segment_segment(Vector3 p1, Vector3 q1, Vector3 p2, Vector3 q2, Vector3 *c1, Vector3 *c2) {
    Vector3 d1 = vsub(q1, p1), d2 = vsub(q2, p2), r = vsub(p1, p2);
    float a = vdot(d1, d1), e = vdot(d2, d2), f = vdot(d2, r);
    float s, t;
    if (a <= EPS && e <= EPS) { s = t = 0; }
    else if (a <= EPS) { s = 0; t = clamp01(f / e); }
    else {
        float c = vdot(d1, r);
        if (e <= EPS) { t = 0; s = clamp01(-c / a); }
        else {
            float b = vdot(d1, d2), denom = a * e - b * b;
            s = denom > 1e-7f * a * e ? clamp01((b * f - c * e) / denom) : 0.0f;
            t = (b * s + f) / e;
            if (t < 0) { t = 0; s = clamp01(-c / a); }
            else if (t > 1) { t = 1; s = clamp01((b - c) / a); }
        }
    }
    *c1 = vadd(p1, vmul(d1, s));
    *c2 = vadd(p2, vmul(d2, t));
    return vlen(vsub(*c1, *c2));
}

// Closest point on triangle abc to p (Ericson 5.1.5)
static Vector3 point_triangle(Vector3 p, Vector3 a, Vector3 b, Vector3 c) {
    Vector3 ab = vsub(b, a), ac = vsub(c, a), ap = vsub(p, a);
    float d1 = vdot(ab, ap), d2 = vdot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return a;
    Vector3 bp = vsub(p, b);
    float d3 = vdot(ab, bp), d4 = vdot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return b;
    float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return vadd(a, vmul(ab, d1 / (d1 - d3)));
    Vector3 cp = vsub(p, c);
    float d5 = vdot(ab, cp), d6 = vdot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return c;
    float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return vadd(a, vmul(ac, d2 / (d2 - d6)));
    float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0)
        return vadd(b, vmul(vsub(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6))));
    float denom = 1.0f / (va + vb + vc);
    return vadd(a, vadd(vmul(ab, vb * denom), vmul(ac, vc * denom)));
}

// Does p (on the triangle's plane or near it) project inside the triangle?
static bool projects_inside(Vector3 p, const PShape *t) {
    Vector3 n = t->n;
    return vdot(vcross(vsub(t->b, t->a), vsub(p, t->a)), n) >= -1e-6f &&
           vdot(vcross(vsub(t->c, t->b), vsub(p, t->b)), n) >= -1e-6f &&
           vdot(vcross(vsub(t->a, t->c), vsub(p, t->c)), n) >= -1e-6f;
}

static float segment_triangle(Vector3 a, Vector3 b, const PShape *t, Vector3 *ps, Vector3 *pt) {
    // Crossing the plane inside the triangle: distance 0
    float da = vdot(vsub(a, t->a), t->n), db = vdot(vsub(b, t->a), t->n);
    if ((da <= 0 && db >= 0) || (da >= 0 && db <= 0)) {
        if (da != db) {
            Vector3 x = vadd(a, vmul(vsub(b, a), da / (da - db)));
            if (projects_inside(x, t)) { *ps = *pt = x; return 0.0f; }
        }
    }
    // Otherwise the closest pair involves an end point or an edge
    float best = FLT_MAX;
    Vector3 q, c1, c2;
    q = point_triangle(a, t->a, t->b, t->c);
    float d = vlen(vsub(a, q));
    if (d < best) { best = d; *ps = a; *pt = q; }
    q = point_triangle(b, t->a, t->b, t->c);
    d = vlen(vsub(b, q));
    if (d < best) { best = d; *ps = b; *pt = q; }
    const Vector3 v[3] = { t->a, t->b, t->c };
    for (int i = 0; i < 3; i++) {
        d = segment_segment(a, b, v[i], v[(i + 1) % 3], &c1, &c2);
        if (d < best) { best = d; *ps = c1; *pt = c2; }
    }
    return best;
}

static inline Vector3 to_local(const PShape *bx, Vector3 p) {
    Vector3 d = vsub(p, bx->c);
    return (Vector3){ vdot(d, bx->ax[0]), vdot(d, bx->ax[1]), vdot(d, bx->ax[2]) };
}
static inline Vector3 to_world(const PShape *bx, Vector3 l) {
    return vadd(bx->c, vadd(vmul(bx->ax[0], l.x), vadd(vmul(bx->ax[1], l.y), vmul(bx->ax[2], l.z))));
}

// Segment (in box space) against [-he, he]: entry fraction, or -1 if it misses
static float segment_box_entry(Vector3 la, Vector3 lb, Vector3 he) {
    float t0 = 0, t1 = 1;
    for (int i = 0; i < 3; i++) {
        float a = vget(la, i), d = vget(lb, i) - a, h = vget(he, i);
        if (fabsf(d) < EPS) { if (a < -h || a > h) return -1; continue; }
        float u = (-h - a) / d, v = (h - a) / d;
        if (u > v) { float tmp = u; u = v; v = tmp; }
        if (u > t0) t0 = u;
        if (v < t1) t1 = v;
        if (t0 > t1) return -1;
    }
    return t0;
}

static float segment_box(Vector3 a, Vector3 b, const PShape *bx, Vector3 *ps, Vector3 *pt) {
    Vector3 la = to_local(bx, a), lb = to_local(bx, b), he = bx->he;
    float entry = segment_box_entry(la, lb, he);
    if (entry >= 0) {
        *ps = *pt = vadd(a, vmul(vsub(b, a), entry));
        return 0.0f;
    }
    float best = FLT_MAX;
    Vector3 bs = la, bt = la;
    // End points against the box
    for (int k = 0; k < 2; k++) {
        Vector3 p = k ? lb : la;
        Vector3 q = { Clamp(p.x, -he.x, he.x), Clamp(p.y, -he.y, he.y), Clamp(p.z, -he.z, he.z) };
        float d = vlen(vsub(p, q));
        if (d < best) { best = d; bs = p; bt = q; }
    }
    // The segment against the twelve edges
    for (int i = 0; i < 3; i++) {
        int j = (i + 1) % 3, k = (i + 2) % 3;
        for (int s = 0; s < 4; s++) {
            Vector3 e0 = { 0 }, e1;
            vset(&e0, j, (s & 1) ? vget(he, j) : -vget(he, j));
            vset(&e0, k, (s & 2) ? vget(he, k) : -vget(he, k));
            e1 = e0;
            vset(&e0, i, -vget(he, i));
            vset(&e1, i, vget(he, i));
            Vector3 c1, c2;
            float d = segment_segment(la, lb, e0, e1, &c1, &c2);
            if (d < best) { best = d; bs = c1; bt = c2; }
        }
    }
    *ps = to_world(bx, bs);
    *pt = to_world(bx, bt);
    return best;
}

float core_closest(Vector3 a, Vector3 b, const PShape *t, Vector3 *ps, Vector3 *pt) {
    switch (t->type) {
    case PS_SPHERE: {
        *pt = t->a;
        return point_segment(t->a, a, b, ps);
    }
    case PS_CAPSULE:  return segment_segment(a, b, t->a, t->b, ps, pt);
    case PS_BOX:      return segment_box(a, b, t, ps, pt);
    case PS_TRIANGLE: return segment_triangle(a, b, t, ps, pt);
    }
    *ps = a; *pt = t->a;
    return vlen(vsub(a, t->a));
}

// ---------- Contacts ----------

// Cores cross a box: the separating axis that needs the least push (segment a..b out of bx)
static float segment_box_push(Vector3 a, Vector3 b, const PShape *bx, Vector3 *normal) {
    Vector3 axes[6];
    int n = 0;
    Vector3 d = vsub(b, a);
    for (int i = 0; i < 3; i++) axes[n++] = bx->ax[i];
    for (int i = 0; i < 3; i++) {
        Vector3 c = vcross(d, bx->ax[i]);
        float l = vlen(c);
        if (l > 1e-5f * (vlen(d) + 1e-6f)) axes[n++] = vmul(c, 1.0f / l);
    }
    float best = FLT_MAX;
    Vector3 mid = vmul(vadd(a, b), 0.5f);
    *normal = (Vector3){ 0, 1, 0 };
    for (int i = 0; i < n; i++) {
        Vector3 L = axes[i];
        float pc = vdot(bx->c, L);
        float eb = bx->he.x * fabsf(vdot(bx->ax[0], L)) + bx->he.y * fabsf(vdot(bx->ax[1], L)) + bx->he.z * fabsf(vdot(bx->ax[2], L));
        float sa = vdot(a, L), sb = vdot(b, L);
        float smin = fminf(sa, sb), smax = fmaxf(sa, sb);
        float up = (pc + eb) - smin;      // push along +L until the segment clears
        float down = smax - (pc - eb);    // push along -L
        // Prefer the side the segment's middle is on when both are close
        bool pos = vdot(mid, L) >= pc ? up <= down + 1e-6f : up < down - 1e-6f;
        float push = pos ? up : down;
        if (push < best) { best = push; *normal = pos ? L : vmul(L, -1); }
    }
    return best;
}

// A one-sided triangle: what is behind it (and over it) is pushed up through it
static bool triangle_contact(const PShape *s, const PShape *t, float margin, PhysicsContact *c) {
    Vector3 ps, pt;
    float d = segment_triangle(s->a, s->b, t, &ps, &pt);
    float sa = vdot(vsub(s->a, t->a), t->n), sb = vdot(vsub(s->b, t->a), t->n);
    if (d > 1e-6f) {
        Vector3 n = vmul(vsub(ps, pt), 1.0f / d);
        if (vdot(n, t->n) >= -1e-4f) {
            float depth = s->r - d;
            if (depth < -margin) return false;
            c->normal = n; c->depth = depth; c->point = pt;
            return true;
        }
        if (!projects_inside(ps, t)) return false;     // behind a neighbour, not this one
    }
    Vector3 deep = sa < sb ? s->a : s->b;
    float smin = fminf(sa, sb);
    c->normal = t->n;
    c->depth = s->r - smin;
    c->point = vsub(deep, vmul(t->n, smin));
    return c->depth >= -margin;
}

bool pshape_contact(const PShape *s, const PShape *t, float margin, PhysicsContact *c) {
    if (t->type == PS_TRIANGLE) return triangle_contact(s, t, margin, c);
    Vector3 ps, pt;
    float d = core_closest(s->a, s->b, t, &ps, &pt);
    float rt = pshape_is_round(t) ? t->r : 0.0f;
    if (d > 1e-6f) {
        float depth = s->r + rt - d;
        if (depth < -margin) return false;
        Vector3 n = vmul(vsub(ps, pt), 1.0f / d);
        c->normal = n; c->depth = depth; c->point = vadd(pt, vmul(n, rt));
        return true;
    }
    // The cores cross
    if (t->type == PS_BOX) {
        Vector3 n;
        float push = segment_box_push(s->a, s->b, t, &n);
        c->normal = n; c->depth = push + s->r; c->point = pt;
        return true;
    }
    // Two crossing segments, or a point on a segment: any direction across them will do
    Vector3 n = { 0, 0, 0 };
    if (t->type == PS_CAPSULE) n = vcross(vsub(s->b, s->a), vsub(t->b, t->a));
    if (vlen(n) < 1e-6f) {
        Vector3 cs = vmul(vadd(s->a, s->b), 0.5f), ct = vmul(vadd(t->a, t->b), 0.5f);
        n = vsub(cs, ct);
        if (t->type == PS_CAPSULE) { Vector3 ax = vsub(t->b, t->a); n = vsub(n, vmul(ax, vdot(n, ax) / fmaxf(vdot(ax, ax), EPS))); }
    } else if (vdot(n, vsub(vmul(vadd(s->a, s->b), 0.5f), vmul(vadd(t->a, t->b), 0.5f))) < 0) {
        n = vmul(n, -1);
    }
    float l = vlen(n);
    c->normal = l > 1e-6f ? vmul(n, 1.0f / l) : (Vector3){ 0, 1, 0 };
    c->depth = s->r + rt;
    c->point = vadd(pt, vmul(c->normal, rt));
    return true;
}

// ---------- Overlap tests ----------

static void tri_interval(const PShape *t, Vector3 L, float *mn, float *mx) {
    float a = vdot(t->a, L), b = vdot(t->b, L), c = vdot(t->c, L);
    *mn = fminf(a, fminf(b, c)); *mx = fmaxf(a, fmaxf(b, c));
}
static float box_radius(const PShape *b, Vector3 L) {
    return b->he.x * fabsf(vdot(b->ax[0], L)) + b->he.y * fabsf(vdot(b->ax[1], L)) + b->he.z * fabsf(vdot(b->ax[2], L));
}

static bool box_box(const PShape *A, const PShape *B) {
    Vector3 T = vsub(B->c, A->c);
    Vector3 axes[15];
    int n = 0;
    for (int i = 0; i < 3; i++) axes[n++] = A->ax[i];
    for (int i = 0; i < 3; i++) axes[n++] = B->ax[i];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) axes[n++] = vcross(A->ax[i], B->ax[j]);
    for (int i = 0; i < n; i++) {
        Vector3 L = axes[i];
        if (vdot(L, L) < 1e-10f) continue;          // parallel edges: the face axes cover it
        if (fabsf(vdot(T, L)) > box_radius(A, L) + box_radius(B, L) + 1e-6f) return false;
    }
    return true;
}

static bool box_triangle(const PShape *B, const PShape *t) {
    Vector3 axes[13];
    int n = 0;
    axes[n++] = t->n;
    for (int i = 0; i < 3; i++) axes[n++] = B->ax[i];
    const Vector3 e[3] = { vsub(t->b, t->a), vsub(t->c, t->b), vsub(t->a, t->c) };
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) axes[n++] = vcross(B->ax[i], e[j]);
    for (int i = 0; i < n; i++) {
        Vector3 L = axes[i];
        if (vdot(L, L) < 1e-10f) continue;
        float tmn, tmx, c = vdot(B->c, L), r = box_radius(B, L);
        tri_interval(t, L, &tmn, &tmx);
        if (tmn > c + r + 1e-6f || tmx < c - r - 1e-6f) return false;
    }
    return true;
}

bool pshape_overlap(const PShape *a, const PShape *b) {
    if (!pshape_is_round(a) && pshape_is_round(b)) { const PShape *t = a; a = b; b = t; }
    if (pshape_is_round(a)) {
        Vector3 ps, pt;
        float d = core_closest(a->a, a->b, b, &ps, &pt);
        return d <= a->r + (pshape_is_round(b) ? b->r : 0.0f);
    }
    if (a->type == PS_BOX && b->type == PS_BOX) return box_box(a, b);
    if (a->type == PS_BOX && b->type == PS_TRIANGLE) return box_triangle(a, b);
    if (a->type == PS_TRIANGLE && b->type == PS_BOX) return box_triangle(b, a);
    return false;
}

// ---------- Raycasts ----------

// Entering hit with a sphere (origin outside it)
static bool ray_sphere(Vector3 o, Vector3 d, Vector3 c, float r, float *t) {
    Vector3 m = vsub(o, c);
    float b = vdot(m, d), cc = vdot(m, m) - r * r;
    if (cc > 0 && b > 0) return false;
    float disc = b * b - cc;
    if (disc < 0) return false;
    float x = -b - sqrtf(disc);
    if (x < 0) return false;
    *t = x;
    return true;
}

bool pshape_raycast(const PShape *s, Vector3 o, Vector3 d, float max_dist, float *t_out, Vector3 *normal) {
    float t = FLT_MAX;
    Vector3 n = { 0, 1, 0 };
    switch (s->type) {
    case PS_SPHERE:
        if (vdot(vsub(o, s->a), vsub(o, s->a)) <= s->r * s->r) return false;
        if (!ray_sphere(o, d, s->a, s->r, &t)) return false;
        n = vmul(vsub(vadd(o, vmul(d, t)), s->a), 1.0f / s->r);
        break;
    case PS_CAPSULE: {
        Vector3 q;
        if (point_segment(o, s->a, s->b, &q) <= s->r) return false;
        float x;
        Vector3 center = s->a;
        if (ray_sphere(o, d, s->a, s->r, &x) && x < t) { t = x; center = s->a; }
        if (ray_sphere(o, d, s->b, s->r, &x) && x < t) { t = x; center = s->b; }
        Vector3 ax = vsub(s->b, s->a);
        float len = vlen(ax);
        if (len > EPS) {
            Vector3 u = vmul(ax, 1.0f / len), m = vsub(o, s->a);
            Vector3 dp = vsub(d, vmul(u, vdot(d, u))), mp = vsub(m, vmul(u, vdot(m, u)));
            float A = vdot(dp, dp), B = 2 * vdot(mp, dp), C = vdot(mp, mp) - s->r * s->r;
            float disc = B * B - 4 * A * C;
            if (A > EPS && disc >= 0) {
                x = (-B - sqrtf(disc)) / (2 * A);
                float along = vdot(vadd(m, vmul(d, x)), u);
                if (x >= 0 && along >= 0 && along <= len && x < t) { t = x; center = vadd(s->a, vmul(u, along)); }
            }
        }
        if (t == FLT_MAX) return false;
        n = Vector3Normalize(vsub(vadd(o, vmul(d, t)), center));
        break;
    }
    case PS_BOX: {
        Vector3 lo = to_local(s, o);
        Vector3 ld = { vdot(d, s->ax[0]), vdot(d, s->ax[1]), vdot(d, s->ax[2]) };
        float t0 = -FLT_MAX, t1 = FLT_MAX;
        int axis = -1;
        bool inside = true;
        for (int i = 0; i < 3; i++) {
            float a = vget(lo, i), dd = vget(ld, i), h = vget(s->he, i);
            if (a < -h || a > h) inside = false;
            if (fabsf(dd) < EPS) { if (a < -h || a > h) return false; continue; }
            float u = (-h - a) / dd, v = (h - a) / dd;
            if (u > v) { float tmp = u; u = v; v = tmp; }
            if (u > t0) { t0 = u; axis = i; }
            if (v < t1) t1 = v;
            if (t0 > t1) return false;
        }
        if (inside || axis < 0 || t0 < 0) return false;
        t = t0;
        n = vget(ld, axis) > 0 ? vmul(s->ax[axis], -1) : s->ax[axis];
        break;
    }
    case PS_TRIANGLE: {
        if (vdot(d, s->n) >= 0) return false;              // one-sided
        Vector3 e1 = vsub(s->b, s->a), e2 = vsub(s->c, s->a), pv = vcross(d, e2);
        float det = vdot(e1, pv);
        if (fabsf(det) < 1e-12f) return false;
        float inv = 1.0f / det;
        Vector3 tv = vsub(o, s->a);
        float u = vdot(tv, pv) * inv;
        if (u < 0 || u > 1) return false;
        Vector3 qv = vcross(tv, e1);
        float v = vdot(d, qv) * inv;
        if (v < 0 || u + v > 1) return false;
        t = vdot(e2, qv) * inv;
        if (t < 0) return false;
        n = s->n;
        break;
    }
    default: return false;
    }
    if (t > max_dist) return false;
    *t_out = t;
    if (normal) *normal = n;
    return true;
}

// ---------- Sweeps ----------

// Conservative advancement: move to the plane that separates the closest points, measure
// again, repeat. For convex shapes under translation it never steps past the first touch.
bool pshape_sweep(const PShape *s, Vector3 motion, const PShape *t, float *fraction, Vector3 *normal, Vector3 *point) {
    if (vdot(motion, motion) < 1e-18f) return false;
    if (t->type == PS_TRIANGLE) {
        if (vdot(motion, t->n) >= 0) return false;        // one-sided: only moving into its front
        float sa = vdot(vsub(s->a, t->a), t->n), sb = vdot(vsub(s->b, t->a), t->n);
        if (fmaxf(sa, sb) < 0) return false;                // starts behind it
    }
    float rt = pshape_is_round(t) ? t->r : 0.0f, R = s->r + rt;
    float f = 0;
    for (int iter = 0; iter < 48; iter++) {
        Vector3 a = vadd(s->a, vmul(motion, f)), b = vadd(s->b, vmul(motion, f));
        Vector3 ps, pt, n, surface;
        float d = core_closest(a, b, t, &ps, &pt);
        float gap;
        if (d > 1e-6f) {
            n = vmul(vsub(ps, pt), 1.0f / d);
            gap = d - R;
            surface = vadd(pt, vmul(n, rt));
            if (t->type == PS_TRIANGLE && vdot(n, t->n) < 0 && gap > 0) {
                // Beside a triangle from behind (a steep neighbour's back): it cannot touch this face
                if (iter == 0) return false;
            }
        } else {
            PShape moved = *s;
            moved.a = a; moved.b = b;
            PhysicsContact c;
            if (!pshape_contact(&moved, t, 1e30f, &c)) return false;
            n = c.normal;
            gap = -c.depth;
            surface = c.point;
        }
        float vn = -vdot(motion, n);
        if (gap <= SWEEP_TOL) {
            if (vn <= 0) return false;                      // touching, but moving apart or along
            *fraction = f; *normal = n; *point = surface;
            return true;
        }
        if (vn <= 1e-12f) return false;                     // the gap can only grow
        f += gap / vn;
        if (f > 1) return false;
    }
    Vector3 ps, pt;
    Vector3 a = vadd(s->a, vmul(motion, f)), b = vadd(s->b, vmul(motion, f));
    float d = core_closest(a, b, t, &ps, &pt);
    Vector3 n = d > 1e-6f ? vmul(vsub(ps, pt), 1.0f / d) : vmul(Vector3Normalize(motion), -1);
    *fraction = f; *normal = n; *point = vadd(pt, vmul(n, rt));
    return true;
}

// ---------- Surface normals ----------

void pshape_surface_normals(const PShape *t, Vector3 point, Vector3 cn, Vector3 *up_most, Vector3 *low_most) {
    *up_most = *low_most = cn;
    if (t->type == PS_TRIANGLE) { *up_most = *low_most = t->n; return; }
    if (t->type != PS_BOX) return;
    Vector3 l = to_local(t, point);
    float eps = 1e-3f + 1e-3f * fmaxf(t->he.x, fmaxf(t->he.y, t->he.z));
    bool any = false;
    for (int i = 0; i < 3; i++) {
        float v = vget(l, i), h = vget(t->he, i);
        if (fabsf(v) < h - eps) continue;
        Vector3 n = v > 0 ? t->ax[i] : vmul(t->ax[i], -1);
        if (!any) { *up_most = *low_most = n; any = true; continue; }
        if (n.y > up_most->y) *up_most = n;
        if (n.y < low_most->y) *low_most = n;
    }
}

// ---------- Public wrappers ----------

bool PhysicsShape_Overlap(const PhysicsShape *a, const PhysicsShape *b) {
    PShape pa = pshape_from_public(a), pb = pshape_from_public(b);
    return pshape_overlap(&pa, &pb);
}

bool PhysicsShape_Contact(const PhysicsShape *a, const PhysicsShape *b, PhysicsContact *c) {
    PShape pa = pshape_from_public(a), pb = pshape_from_public(b);
    if (!pshape_is_round(&pa)) return false;
    PhysicsContact tmp = { 0 };
    if (!pshape_contact(&pa, &pb, 0.0f, &tmp)) return false;
    if (c) *c = tmp;
    return true;
}

float PhysicsShape_Distance(const PhysicsShape *a, const PhysicsShape *b) {
    PShape pa = pshape_from_public(a), pb = pshape_from_public(b);
    if (!pshape_is_round(&pa)) return 0.0f;
    Vector3 ps, pt;
    float d = core_closest(pa.a, pa.b, &pb, &ps, &pt) - pa.r - (pshape_is_round(&pb) ? pb.r : 0.0f);
    return d > 0 ? d : 0.0f;
}

bool PhysicsShape_Raycast(const PhysicsShape *s, Vector3 o, Vector3 dir, float max_dist, PhysicsHit *hit) {
    float l = vlen(dir);
    if (l < EPS) return false;
    Vector3 d = vmul(dir, 1.0f / l);
    PShape ps = pshape_from_public(s);
    float t;
    Vector3 n;
    if (!pshape_raycast(&ps, o, d, max_dist, &t, &n)) return false;
    if (hit) *hit = (PhysicsHit){ .point = vadd(o, vmul(d, t)), .normal = n, .distance = t, .fraction = max_dist > 0 ? t / max_dist : 0 };
    return true;
}

bool PhysicsShape_Sweep(const PhysicsShape *a, Vector3 motion, const PhysicsShape *b, PhysicsHit *hit) {
    PShape pa = pshape_from_public(a), pb = pshape_from_public(b);
    if (!pshape_is_round(&pa)) return false;
    float f;
    Vector3 n, p;
    if (!pshape_sweep(&pa, motion, &pb, &f, &n, &p)) return false;
    if (hit) *hit = (PhysicsHit){ .point = p, .normal = n, .distance = f * vlen(motion), .fraction = f };
    return true;
}
