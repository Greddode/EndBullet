// Joints: fixed, ball, hinge, slider, rope and spring, between two rigid bodies or a body and
// the world. They are solved by the same sequential impulses as the contacts, in the same
// iterations (joints first, so contacts have the last word), with the impulse of the last step
// as the first guess (warm starting; it is kept in the Joint component). An error is closed
// by a soft constraint (a spring that is stiff and damped) instead of a plain correction speed,
// and a few iterations after the bodies have moved take that speed out again ("relax"): that
// is what keeps long chains from pumping energy in. Nothing here runs when the scene has no Joint.
//
// A joint's place comes from its own entity (see physics.h): on first sight it is turned into
// an anchor and a rotation in each body's space. Every step the world anchors are worked out
// from the bodies again, the two errors (apart, turned) are turned into a speed that closes
// them in a few steps (Baumgarte), and the rows below are solved against the velocities.
#include "physics/physics_internal.h"
#include "engine/scene.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define JOINT_HERTZ   60.0f   // how stiffly an error is pulled shut (the soft constraint's frequency),
                              // never above the step rate: stiffer than that blows up
#define JOINT_DAMPING 2.0f    // and how much that is damped      // fraction of an error closed per step
#define JOINT_RELAX   6       // relax iterations a step
#define LIMIT_REACH 0.5f      // limits are solved from this far (radians, metres) before they bite

typedef struct { float m[9]; } Mat3;      // row-major

struct PJoint {
    Entity     e;
    CJoint    *j;
    PBody     *a, *b;                     // NULL: fixed in place (the world, or a static entity)
    Vector3    pa, pb, ra, rb;            // anchors in the world, and from each body's centre
    Quaternion qa, qb;                    // the joint's frame as a and b see it
    Vector3    axis;                      // b's Y axis in the world (the reference)
    Vector3    t1, t2;                    // two directions across the axis
    Mat3       kp, ka;                    // inverse effective mass: point (3 rows), turning (3 rows)
    float      k_axis_lin, k_axis_ang;    // one row along the axis, linear and turning
    float      k_t[2];                    // hinge: turning across the axis; slider: moving across it
    float      k_len;                     // rope, spring: one row along the line
    Vector3    n;                         // rope, spring: from b's end toward a's
    float      len, angle, slide;         // measured: length, hinge angle, slide position
    float      max_len, rest;
    float      gamma, soft_bias, k_soft;  // spring
    Vector3    err_lin, err_ang;          // errors, in the world
    float      lat[2], twist[2];          // accumulated impulses across the axis
    bool       active;
};

// ---------- Small maths ----------

static Mat3 mat3_inverse(Mat3 a) {
    const float *m = a.m;
    float c0 = m[4] * m[8] - m[5] * m[7], c1 = m[5] * m[6] - m[3] * m[8], c2 = m[3] * m[7] - m[4] * m[6];
    float det = m[0] * c0 + m[1] * c1 + m[2] * c2;
    Mat3 r = { { 0 } };
    if (fabsf(det) < 1e-18f) return r;
    float d = 1 / det;
    r.m[0] = c0 * d;                          r.m[1] = (m[2] * m[7] - m[1] * m[8]) * d; r.m[2] = (m[1] * m[5] - m[2] * m[4]) * d;
    r.m[3] = c1 * d;                          r.m[4] = (m[0] * m[8] - m[2] * m[6]) * d; r.m[5] = (m[2] * m[3] - m[0] * m[5]) * d;
    r.m[6] = c2 * d;                          r.m[7] = (m[1] * m[6] - m[0] * m[7]) * d; r.m[8] = (m[0] * m[4] - m[1] * m[3]) * d;
    return r;
}

static Vector3 mat3_mul(Mat3 a, Vector3 v) {
    return (Vector3){ a.m[0] * v.x + a.m[1] * v.y + a.m[2] * v.z,
                      a.m[3] * v.x + a.m[4] * v.y + a.m[5] * v.z,
                      a.m[6] * v.x + a.m[7] * v.y + a.m[8] * v.z };
}

static void mat3_set_col(Mat3 *a, int c, Vector3 v) { a->m[c] += v.x; a->m[3 + c] += v.y; a->m[6 + c] += v.z; }

static bool moves(const PBody *b) { return b && b->dynamic; }

static Vector3 vel_at(const PBody *b, Vector3 r) { return b ? point_velocity(b, r) : (Vector3){ 0 }; }
static Vector3 spin(const PBody *b) { return b ? b->w : (Vector3){ 0 }; }

// Relative velocity of a's anchor against b's, and the relative spin
static Vector3 rel_lin(const PJoint *p) { return Vector3Subtract(vel_at(p->a, p->ra), vel_at(p->b, p->rb)); }
static Vector3 rel_ang(const PJoint *p) { return Vector3Subtract(spin(p->a), spin(p->b)); }

// Impulse j at the anchor: pushes a, pulls b
static void push_lin(const PJoint *p, Vector3 j) {
    if (moves(p->a)) {
        p->a->v = Vector3Add(p->a->v, Vector3Scale(j, p->a->inv_mass));
        p->a->w = Vector3Add(p->a->w, inv_inertia_mul(p->a, Vector3CrossProduct(p->ra, j)));
    }
    if (moves(p->b)) {
        p->b->v = Vector3Subtract(p->b->v, Vector3Scale(j, p->b->inv_mass));
        p->b->w = Vector3Subtract(p->b->w, inv_inertia_mul(p->b, Vector3CrossProduct(p->rb, j)));
    }
}

static void push_ang(const PJoint *p, Vector3 l) {
    if (moves(p->a)) p->a->w = Vector3Add(p->a->w, inv_inertia_mul(p->a, l));
    if (moves(p->b)) p->b->w = Vector3Subtract(p->b->w, inv_inertia_mul(p->b, l));
}

static float ang_mass_inv(const PJoint *p, Vector3 d) {      // d . (Ia^-1 + Ib^-1) d
    float k = 0;
    if (moves(p->a)) k += Vector3DotProduct(d, inv_inertia_mul(p->a, d));
    if (moves(p->b)) k += Vector3DotProduct(d, inv_inertia_mul(p->b, d));
    return k;
}

static float lin_mass_inv(const PJoint *p, Vector3 d) {      // 1 / effective mass along d
    float m = effective_mass(p->a, p->b, p->ra, p->rb, d);
    return m > 0 ? 1 / m : 0;
}

static Mat3 point_k(const PJoint *p) {
    Mat3 k = { { 0 } };
    for (int c = 0; c < 3; c++) {
        Vector3 e = { c == 0 ? 1.0f : 0.0f, c == 1 ? 1.0f : 0.0f, c == 2 ? 1.0f : 0.0f }, col = { 0 };
        if (moves(p->a)) {
            col = Vector3Add(col, Vector3Scale(e, p->a->inv_mass));
            col = Vector3Add(col, Vector3CrossProduct(inv_inertia_mul(p->a, Vector3CrossProduct(p->ra, e)), p->ra));
        }
        if (moves(p->b)) {
            col = Vector3Add(col, Vector3Scale(e, p->b->inv_mass));
            col = Vector3Add(col, Vector3CrossProduct(inv_inertia_mul(p->b, Vector3CrossProduct(p->rb, e)), p->rb));
        }
        mat3_set_col(&k, c, col);
    }
    return k;
}

static Mat3 ang_k(const PJoint *p) {
    Mat3 k = { { 0 } };
    for (int c = 0; c < 3; c++) {
        Vector3 e = { c == 0 ? 1.0f : 0.0f, c == 1 ? 1.0f : 0.0f, c == 2 ? 1.0f : 0.0f }, col = { 0 };
        if (moves(p->a)) col = Vector3Add(col, inv_inertia_mul(p->a, e));
        if (moves(p->b)) col = Vector3Add(col, inv_inertia_mul(p->b, e));
        mat3_set_col(&k, c, col);
    }
    return k;
}

// ---------- Entities to bodies ----------

typedef struct { Entity e; int body; } Slot;

static int slot_of(Entity e, int mask) { return (int)((e * 2654435761u) >> 7) & mask; }

static bool grow(void **ptr, int *cap, int need, size_t size) {
    if (need <= *cap) return true;
    int c = *cap ? *cap : 16;
    while (c < need) c *= 2;
    void *n = realloc(*ptr, (size_t)c * size);
    if (!n) return false;
    *ptr = n;
    *cap = c;
    return true;
}

void joints_free(PhysicsWorld *physics) {
    free(physics->joints);
    free(physics->pairs);
    physics->joints = NULL;
    physics->pairs = NULL;
    physics->joint_count = physics->joint_cap = physics->pair_count = physics->pair_cap = 0;
}

static int cmp_u64(const void *x, const void *y) {
    uint64_t a = *(const uint64_t *)x, b = *(const uint64_t *)y;
    return a < b ? -1 : a > b;
}

static uint64_t pair_key(Entity a, Entity b) {
    return a < b ? ((uint64_t)a << 32) | b : ((uint64_t)b << 32) | a;
}

bool joints_no_collide(const PhysicsWorld *physics, Entity a, Entity b) {
    uint64_t key = pair_key(a, b);
    return bsearch(&key, physics->pairs, (size_t)physics->pair_count, sizeof key, cmp_u64) != NULL;
}

// What a joint's side is: a body, or something that stays where it is (matrix m)
typedef struct { PBody *body; Matrix m; bool alive; } Side;

static Side find_side(const PhysicsWorld *physics, Entity e, const Slot *slots, int mask) {
    Side s = { NULL, MatrixIdentity(), true };
    if (!e) return s;
    if (!World_IsAlive(physics->world, e)) { s.alive = false; return s; }
    for (int i = slot_of(e, mask); slots[i].e; i = (i + 1) & mask)
        if (slots[i].e == e) { s.body = &physics->bodies[slots[i].body]; return s; }
    s.m = entity_matrix(physics, e);
    return s;
}

static Quaternion side_rotation(const Side *s) { return s->body ? s->body->q : matrix_rotation(s->m); }

// The joint entity's pose, turned into the sides' own spaces
static void capture(PhysicsWorld *physics, CJoint *j, Entity je, const Side *a, const Side *b) {
    Matrix jm = entity_matrix(physics, je);
    Vector3 pos = { jm.m12, jm.m13, jm.m14 };
    Quaternion rot = matrix_rotation(jm);
    const Side *sides[2] = { a, b };
    Vector3 *local[2] = { &j->local_a, &j->local_b };
    Quaternion *frame[2] = { &j->frame_a, &j->frame_b };
    for (int i = 0; i < 2; i++) {
        const Side *s = sides[i];
        if (s->body) *local[i] = Vector3RotateByQuaternion(Vector3Subtract(pos, s->body->x), QuaternionInvert(s->body->q));
        else *local[i] = Vector3Transform(pos, MatrixInvert(s->m));
        *frame[i] = QuaternionNormalize(QuaternionMultiply(QuaternionInvert(side_rotation(s)), rot));
    }
    j->lin = j->ang = (Vector3){ 0 };
    j->limit_lo = j->limit_hi = j->motor_impulse = 0;
    j->ready = true;
    j->seen_a = j->a;
    j->seen_b = j->b;
    j->length0 = 0;                 // worked out in prepare, once the anchors are known
}

static Vector3 side_anchor(const Side *s, Vector3 local) {
    return s->body ? Vector3Add(s->body->x, Vector3RotateByQuaternion(local, s->body->q)) : Vector3Transform(local, s->m);
}

// ---------- Gathering ----------

void joints_gather(PhysicsWorld *physics) {
    physics->joint_count = 0;
    physics->pair_count = 0;
    if (!physics->joint_id) return;
    World *world = physics->world;
    if (World_ComponentCount(world, physics->joint_id) == 0) return;

    int mask = 16;
    while (mask < physics->body_count * 2) mask *= 2;
    Slot *slots = calloc((size_t)mask, sizeof *slots);
    if (!slots) return;
    mask--;
    for (int i = 0; i < physics->body_count; i++) {
        int k = slot_of(physics->bodies[i].e, mask);
        while (slots[k].e) k = (k + 1) & mask;
        slots[k] = (Slot){ physics->bodies[i].e, i };
    }

    ComponentId ids[1] = { physics->joint_id };
    for (Query q = World_Query(world, ids, 1); Query_Next(&q);) {
        CJoint *j = q.data[0];
        if (!j->a && !j->b) continue;
        Side a = find_side(physics, j->a, slots, mask), b = find_side(physics, j->b, slots, mask);
        if (!a.alive || !b.alive) continue;
        if (j->broken) {                    // whatever hung on it falls; mended, it takes its place again
            Side *both[2] = { &a, &b };
            for (int k = 0; k < 2 && j->ready; k++)
                if (both[k]->body && both[k]->body->inv_mass > 0) {
                    both[k]->body->rb->sleeping = false;
                    both[k]->body->rb->sleep_time = 0;
                    both[k]->body->dynamic = true;
                }
            j->ready = false;
            continue;
        }
        if (!j->ready || j->seen_a != j->a || j->seen_b != j->b) capture(physics, j, q.entity, &a, &b);
        if (!j->collide_connected && j->a && j->b && grow((void **)&physics->pairs, &physics->pair_cap, physics->pair_count + 1, sizeof(uint64_t)))
            physics->pairs[physics->pair_count++] = pair_key(j->a, j->b);
        if (!grow((void **)&physics->joints, &physics->joint_cap, physics->joint_count + 1, sizeof(PJoint))) break;
        PJoint *p = &physics->joints[physics->joint_count++];
        memset(p, 0, sizeof *p);
        p->e = q.entity;
        p->j = j;
        p->a = a.body;
        p->b = b.body;
        // Anchors and frames now, so a sleeping body can be woken by what its partner does
        Vector3 la = j->local_a, lb = j->local_b;
        if (j->type == PHYS_JOINT_ROPE || j->type == PHYS_JOINT_SPRING)
            lb = b.body ? Vector3Subtract(j->anchor_b, b.body->off) : j->anchor_b;
        p->pa = side_anchor(&a, la);
        p->pb = side_anchor(&b, lb);
        p->ra = a.body ? Vector3Subtract(p->pa, a.body->x) : (Vector3){ 0 };
        p->rb = b.body ? Vector3Subtract(p->pb, b.body->x) : (Vector3){ 0 };
        p->qa = QuaternionMultiply(side_rotation(&a), j->frame_a);
        p->qb = QuaternionMultiply(side_rotation(&b), j->frame_b);
    }
    free(slots);
    if (physics->pair_count > 1) qsort(physics->pairs, (size_t)physics->pair_count, sizeof(uint64_t), cmp_u64);

    // Joined bodies sleep and wake together: one that is awake wakes the other; a
    // kinematic partner that has moved away from its anchor does too
    for (int i = 0; i < physics->joint_count; i++) {
        PJoint *p = &physics->joints[i];
        PBody *x = p->a, *y = p->b;
        bool awake = (x && x->dynamic) || (y && y->dynamic);
        if (!awake && x && y && (x->inv_mass == 0 || y->inv_mass == 0) && p->j->type != PHYS_JOINT_SPRING &&
            p->j->type != PHYS_JOINT_ROPE && Vector3Distance(p->pa, p->pb) > 0.002f)
            awake = true;
        if (!awake) continue;
        PBody *both[2] = { x, y };
        for (int k = 0; k < 2; k++) {
            PBody *o = both[k];
            if (o && !o->dynamic && o->inv_mass > 0 && o->rb->sleeping) {
                o->rb->sleeping = false;
                o->rb->sleep_time = 0;
                o->dynamic = true;
            }
        }
    }
}

// ---------- Preparing ----------

static void frame_axes(PJoint *p) {
    p->axis = Vector3RotateByQuaternion((Vector3){ 0, 1, 0 }, p->qb);
    p->t1 = Vector3Normalize(Vector3Perpendicular(p->axis));
    p->t2 = Vector3CrossProduct(p->axis, p->t1);
}

// The turn needed to bring a's frame to b's, as axis * angle (small angles)
static Vector3 frame_error(const PJoint *p) {
    Quaternion e = QuaternionMultiply(p->qb, QuaternionInvert(p->qa));
    if (e.w < 0) { e.x = -e.x; e.y = -e.y; e.z = -e.z; e.w = -e.w; }
    return (Vector3){ 2 * e.x, 2 * e.y, 2 * e.z };
}

static float hinge_angle(const PJoint *p) {
    Quaternion r = QuaternionMultiply(QuaternionInvert(p->qb), p->qa);
    if (r.w < 0) { r.x = -r.x; r.y = -r.y; r.z = -r.z; r.w = -r.w; }
    return 2 * atan2f(r.y, r.w);
}

// Takes the part of a stored world impulse that lies along t1 and t2
static void split(Vector3 v, Vector3 t1, Vector3 t2, float out[2]) {
    out[0] = Vector3DotProduct(v, t1);
    out[1] = Vector3DotProduct(v, t2);
}

void joints_prepare(PhysicsWorld *physics, float dt) {
    for (int i = 0; i < physics->joint_count; i++) {
        PJoint *p = &physics->joints[i];
        CJoint *j = p->j;
        p->active = moves(p->a) || moves(p->b);
        if (!p->active) continue;
        // A body waiting for terrain to load holds still: so does what it is joined to
        if ((p->a && physics->terrain && !Terrain_IsLoadedAt(physics->terrain, p->a->x.x, p->a->x.z)) ||
            (p->b && physics->terrain && !Terrain_IsLoadedAt(physics->terrain, p->b->x.x, p->b->x.z))) {
            p->active = false;
            continue;
        }
        frame_axes(p);
        Vector3 d = Vector3Subtract(p->pb, p->pa);      // from a's anchor to b's
        p->err_lin = d;
        switch (j->type) {
        case PHYS_JOINT_FIXED:
            p->kp = mat3_inverse(point_k(p));
            p->ka = mat3_inverse(ang_k(p));
            p->err_ang = frame_error(p);
            push_lin(p, j->lin);
            push_ang(p, j->ang);
            break;
        case PHYS_JOINT_BALL:
            p->kp = mat3_inverse(point_k(p));
            push_lin(p, j->lin);
            break;
        case PHYS_JOINT_HINGE: {
            p->kp = mat3_inverse(point_k(p));
            p->err_ang = Vector3CrossProduct(Vector3RotateByQuaternion((Vector3){ 0, 1, 0 }, p->qa), p->axis);
            p->k_t[0] = ang_mass_inv(p, p->t1);
            p->k_t[1] = ang_mass_inv(p, p->t2);
            p->k_axis_ang = ang_mass_inv(p, p->axis);
            p->angle = hinge_angle(p);
            split(j->ang, p->t1, p->t2, p->twist);
            push_lin(p, j->lin);
            push_ang(p, Vector3Add(Vector3Scale(p->t1, p->twist[0]), Vector3Scale(p->t2, p->twist[1])));
            push_ang(p, Vector3Scale(p->axis, j->motor_impulse + j->limit_lo + j->limit_hi));
            break;
        }
        case PHYS_JOINT_SLIDER: {
            p->ka = mat3_inverse(ang_k(p));
            p->err_ang = frame_error(p);
            p->k_t[0] = lin_mass_inv(p, p->t1);
            p->k_t[1] = lin_mass_inv(p, p->t2);
            p->k_axis_lin = lin_mass_inv(p, p->axis);
            p->slide = -Vector3DotProduct(d, p->axis);        // a's anchor along b's axis
            split(j->lin, p->t1, p->t2, p->lat);
            push_lin(p, Vector3Add(Vector3Scale(p->t1, p->lat[0]), Vector3Scale(p->t2, p->lat[1])));
            push_lin(p, Vector3Scale(p->axis, j->motor_impulse + j->limit_lo + j->limit_hi));
            push_ang(p, j->ang);
            break;
        }
        case PHYS_JOINT_ROPE:
        case PHYS_JOINT_SPRING: {
            float len = Vector3Length(d);
            p->len = len;
            p->n = len > 1e-5f ? Vector3Scale(d, -1 / len) : (Vector3){ 1, 0, 0 };    // from b's end toward a's
            if (j->length0 <= 0) j->length0 = fmaxf(len, 1e-3f);
            p->k_len = lin_mass_inv(p, p->n);
            if (j->type == PHYS_JOINT_SPRING) {
                p->rest = j->rest_length > 0 ? j->rest_length : j->length0;
                float m = p->k_len > 0 ? 1 / p->k_len : 0;
                float omega = 2 * PI * fmaxf(j->frequency, 0.01f);
                float c = 2 * m * fmaxf(j->damping_ratio, 0) * omega, k = m * omega * omega;
                float g = dt * (c + dt * k);
                p->gamma = g > 0 ? 1 / g : 0;
                p->soft_bias = dt * k * p->gamma;
                p->k_soft = 1 / (p->k_len + p->gamma);
                push_lin(p, Vector3Scale(p->n, j->lin.x));
            } else {
                p->max_len = j->distance_max > 0 ? j->distance_max : j->length0;
                push_lin(p, Vector3Scale(p->n, j->limit_lo + j->limit_hi));
            }
            break;
        }
        default: p->active = false;
        }
    }
}

// ---------- Solving ----------

// How an error is closed: bias_rate is the speed per unit of error; the impulse is scaled by
// mass_scale and the impulse held so far is reduced by impulse_scale (Catto's soft constraint).
typedef struct { float bias_rate, mass_scale, impulse_scale; } Soft;

static Soft make_soft(float hertz, float damping, float dt) {
    float omega = 2 * PI * hertz, a1 = 2 * damping + dt * omega, a2 = dt * omega * a1, a3 = 1 / (1 + a2);
    return (Soft){ omega / a1, a2 * a3, a3 };
}

// Three rows at once (a point, or a full turn): brings the relative speed to err * bias_rate
static void block(PJoint *p, Mat3 kinv, Vector3 err, Vector3 *acc, bool turning, Soft sf) {
    Vector3 cdot = turning ? rel_ang(p) : rel_lin(p);
    Vector3 want = Vector3Subtract(Vector3Scale(err, sf.bias_rate), cdot);
    Vector3 dl = Vector3Subtract(Vector3Scale(mat3_mul(kinv, want), sf.mass_scale), Vector3Scale(*acc, sf.impulse_scale));
    *acc = Vector3Add(*acc, dl);
    if (turning) push_ang(p, dl); else push_lin(p, dl);
}

// One row along dir (inverse mass k); err is the error along it
static void row(PJoint *p, Vector3 dir, float k, float err, float *acc, bool turning, Soft sf) {
    if (k <= 0) return;
    float rate = Vector3DotProduct(turning ? rel_ang(p) : rel_lin(p), dir);
    float dl = sf.mass_scale * (sf.bias_rate * err - rate) / k - sf.impulse_scale * *acc;
    *acc += dl;
    if (turning) push_ang(p, Vector3Scale(dir, dl)); else push_lin(p, Vector3Scale(dir, dl));
}

// A limit: c = how far inside the range the value is (negative: past it); rate = its speed.
// lower: the impulse is >= 0 and pushes the value up; upper: <= 0 and pushes it down.
// A limit is speculative: a value with room left may approach it, but not pass it within
// this step. Returns the change of the impulse.
static float limit_row(float c, float rate, float k, float dt, bool lower, float *acc, Soft sf) {
    if (k <= 0) return 0;
    float past = c > 0 ? 0 : sf.bias_rate * c;      // the correction speed when past the limit
    float target = lower ? (c > 0 ? -c / dt : -past) : (c > 0 ? c / dt : past);
    float scale = c > 0 ? 1 : sf.mass_scale, keep = c > 0 ? 0 : sf.impulse_scale;
    float d = scale * (target - rate) / k - keep * *acc;
    float old = *acc;
    *acc = lower ? fmaxf(old + d, 0) : fminf(old + d, 0);
    return *acc - old;
}

static void solve_one(PJoint *p, float dt, Soft sf, bool relax) {
    CJoint *j = p->j;
    switch (j->type) {
    case PHYS_JOINT_FIXED:
        block(p, p->ka, p->err_ang, &j->ang, true, sf);
        block(p, p->kp, p->err_lin, &j->lin, false, sf);
        break;
    case PHYS_JOINT_BALL:
        block(p, p->kp, p->err_lin, &j->lin, false, sf);
        break;
    case PHYS_JOINT_HINGE: {
        if (j->motor && p->k_axis_ang > 0) {
            float rate = Vector3DotProduct(rel_ang(p), p->axis);
            float dm = (j->motor_speed - rate) / p->k_axis_ang, max = fmaxf(j->motor_force, 0) * dt;
            float old = j->motor_impulse;
            j->motor_impulse = Clamp(old + dm, -max, max);
            push_ang(p, Vector3Scale(p->axis, j->motor_impulse - old));
        }
        if (j->limit) {
            float rate = Vector3DotProduct(rel_ang(p), p->axis);
            if (p->angle - j->angle_min < LIMIT_REACH) {
                float dl = limit_row(p->angle - j->angle_min, rate, p->k_axis_ang, dt, true, &j->limit_lo, sf);
                push_ang(p, Vector3Scale(p->axis, dl));
                rate += dl * p->k_axis_ang;
            }
            if (j->angle_max - p->angle < LIMIT_REACH) {
                float du = limit_row(j->angle_max - p->angle, rate, p->k_axis_ang, dt, false, &j->limit_hi, sf);
                push_ang(p, Vector3Scale(p->axis, du));
            }
        }
        Vector3 ts[2] = { p->t1, p->t2 };
        for (int r = 0; r < 2; r++) row(p, ts[r], p->k_t[r], Vector3DotProduct(p->err_ang, ts[r]), &p->twist[r], true, sf);
        block(p, p->kp, p->err_lin, &j->lin, false, sf);
        break;
    }
    case PHYS_JOINT_SLIDER: {
        block(p, p->ka, p->err_ang, &j->ang, true, sf);
        if (j->motor && p->k_axis_lin > 0) {
            float rate = Vector3DotProduct(rel_lin(p), p->axis);
            float dm = (j->motor_speed - rate) / p->k_axis_lin, max = fmaxf(j->motor_force, 0) * dt;
            float old = j->motor_impulse;
            j->motor_impulse = Clamp(old + dm, -max, max);
            push_lin(p, Vector3Scale(p->axis, j->motor_impulse - old));
        }
        if (j->limit) {
            float rate = Vector3DotProduct(rel_lin(p), p->axis);
            if (p->slide - j->distance_min < LIMIT_REACH) {
                float dl = limit_row(p->slide - j->distance_min, rate, p->k_axis_lin, dt, true, &j->limit_lo, sf);
                push_lin(p, Vector3Scale(p->axis, dl));
                rate += dl * p->k_axis_lin;
            }
            if (j->distance_max - p->slide < LIMIT_REACH) {
                float du = limit_row(j->distance_max - p->slide, rate, p->k_axis_lin, dt, false, &j->limit_hi, sf);
                push_lin(p, Vector3Scale(p->axis, du));
            }
        }
        Vector3 ts[2] = { p->t1, p->t2 };
        for (int r = 0; r < 2; r++) row(p, ts[r], p->k_t[r], Vector3DotProduct(p->err_lin, ts[r]), &p->lat[r], false, sf);
        break;
    }
    case PHYS_JOINT_ROPE: {
        float rate = Vector3DotProduct(rel_lin(p), p->n);
        if (j->distance_min > 0 && p->len - j->distance_min < LIMIT_REACH) {
            float dl = limit_row(p->len - j->distance_min, rate, p->k_len, dt, true, &j->limit_lo, sf);
            push_lin(p, Vector3Scale(p->n, dl));
            rate += dl * p->k_len;
        }
        float du = limit_row(p->max_len - p->len, rate, p->k_len, dt, false, &j->limit_hi, sf);
        push_lin(p, Vector3Scale(p->n, du));
        break;
    }
    case PHYS_JOINT_SPRING: {
        if (relax) break;                           // already soft
        float rate = Vector3DotProduct(rel_lin(p), p->n);
        float c = p->len - p->rest;
        float dl = -p->k_soft * (rate + p->soft_bias * c + p->gamma * j->lin.x);
        j->lin.x += dl;
        push_lin(p, Vector3Scale(p->n, dl));
        break;
    }
    default: break;
    }
}

void joints_solve(PhysicsWorld *physics, float dt) {
    Soft sf = make_soft(fminf(JOINT_HERTZ, 1 / dt), JOINT_DAMPING, dt);
    for (int i = 0; i < physics->joint_count; i++)
        if (physics->joints[i].active) solve_one(&physics->joints[i], dt, sf, false);
}

// After the bodies have moved: the same rows with no correction speed, which takes out the
// speed that closing the errors put into them
void joints_relax(PhysicsWorld *physics, float dt) {
    Soft sf = { 0, 1, 0 };
    for (int it = 0; it < JOINT_RELAX; it++)
        for (int i = 0; i < physics->joint_count; i++)
            if (physics->joints[i].active) solve_one(&physics->joints[i], dt, sf, true);
}

// ---------- After the solve ----------

void joints_finish(PhysicsWorld *physics, float dt) {
    for (int i = 0; i < physics->joint_count; i++) {
        PJoint *p = &physics->joints[i];
        CJoint *j = p->j;
        if (!p->active) continue;
        float lin = 0, ang = 0;
        switch (j->type) {
        case PHYS_JOINT_FIXED:  lin = Vector3Length(j->lin); ang = Vector3Length(j->ang); break;
        case PHYS_JOINT_BALL:   lin = Vector3Length(j->lin); break;
        case PHYS_JOINT_HINGE:
            j->ang = Vector3Add(Vector3Scale(p->t1, p->twist[0]), Vector3Scale(p->t2, p->twist[1]));
            lin = Vector3Length(j->lin);
            ang = Vector3Length(j->ang) + fabsf(j->limit_lo + j->limit_hi);
            break;
        case PHYS_JOINT_SLIDER:
            j->lin = Vector3Add(Vector3Scale(p->t1, p->lat[0]), Vector3Scale(p->t2, p->lat[1]));
            lin = Vector3Length(j->lin) + fabsf(j->limit_lo + j->limit_hi);
            ang = Vector3Length(j->ang);
            break;
        case PHYS_JOINT_ROPE:   lin = fabsf(j->limit_lo + j->limit_hi); break;
        case PHYS_JOINT_SPRING: lin = fabsf(j->lin.x); break;
        default: break;
        }
        j->force = lin / dt;
        j->torque = ang / dt;
        if ((j->break_force > 0 && j->force > j->break_force) || (j->break_torque > 0 && j->torque > j->break_torque)) {
            j->broken = true;
            j->lin = j->ang = (Vector3){ 0 };
            j->limit_lo = j->limit_hi = j->motor_impulse = 0;
        }
    }
}
