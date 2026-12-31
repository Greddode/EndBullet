// Rigid bodies: gathering them from the ECS, finding their contacts, solving, moving, sleeping,
// and writing the result back to the Transforms.
//
// A STEP goes like this:
//   1. Contacts. Each moving body looks in both trees and at the ground for what it touches or may
//      reach this step (physics_contact.c has the shape tests). A body that is asleep and gets hit
//      wakes up, with everything it fell asleep with, and is part of the same step.
//   2. Groups. Bodies that touch or are joined make a group ("island"). Groups do not affect
//      each other, so they are solved on different threads, and each comes out the same
//      whichever thread it ran on.
//   3. Small steps. A group is moved in SUBSTEPS small steps: speeds from gravity, one round over
//      joints and contacts, move, and one more round without the speed that pushes overlaps
//      apart, so that this never adds energy. The impulse of every contact is kept and is the
//      first guess of the next step (it is found again by its place on the body), which is what
//      makes stacks stand still.
//   4. Fast bodies. One that moved far for its size is swept from where it was, and stops at the
//      first thing in its way. The next step finds the contact and deals with the hit.
//   5. Sleep. A group whose bodies have all been still for a while falls asleep as one.
#include "physics/physics_internal.h"
#include "engine/scene.h"
#include "engine/network.h"
#include "engine/jobs.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SUBSTEPS       4
#define MARGIN         0.02f    // contacts are found this far apart, and as far as a body moves in a step
#define SLOP           0.005f   // depth left alone, so resting contacts do not come and go
#define CONTACT_HERTZ  60.0f    // how stiffly an overlap is pushed apart (a damped spring): softer than
                                // this and a tall stack bends until it falls
#define CONTACT_DAMPING 20.0f   // and how much that is damped: high, so it does not bounce
#define PUSH_SPEED     4.0f     // m/s: the fastest an overlap is pushed apart (deep ones: faster)
#define BOUNCE_MIN     1.0f     // m/s: slower impacts do not bounce
#define FAST           0.5f     // a body is swept when it moves more than this part of its inner radius
#define SINK           0.2f     // the part of it that a sweep leaves out, so sliding is not a hit
#define SLEEP_SPEED2   0.01f    // (m/s)^2 and (rad/s)^2 under which a body counts as still
#define SLEEP_AFTER    0.5f     // seconds still before it sleeps
#define SLEEP_DEEP     3.0f     // the same for a group with an overlap deeper than DEEP, which is being pushed apart
#define DEEP           0.04f
#define ROLLING        0.01f    // how much balls and capsules resist rolling (friction, of their radius)

// A contact as it was found
typedef struct {
    int     a, b;               // bodies; b = -1 for a still collider or the ground
    Entity  other;              // what a touches (ENTITY_NULL: the ground)
    ManifoldPoint m;
    float   mu, bounce;
    float   lead;               // m/s: how fast something the game moves comes at a, when it did not say
} Found;

// One contact in the solver: speeds along n, t1 and t2 at the point, and the impulses so far
typedef struct {
    int     a, b;
    Entity  other;
    Vector3 n, t1, t2;
    Vector3 an, a1, a2, bn, b1, b2;         // arm x direction, for a and for b
    Vector3 ian, ia1, ia2, ibn, ib1, ib2;   // the same through the inverse inertia
    float   ima, imb;                       // inverse masses (0: does not move)
    float   mn, m1, m2;                     // effective masses
    float   jn, j1, j2, most;               // impulses; the largest normal one
    float   gap, mu, bounce, vn0, push, lead;
    float   roll, mroll;                    // round shapes: resistance to rolling, 0 = none
    Vector3 la;                             // the point in a's own axes, to find it again
} Row;

// What is kept of a contact for the next step
typedef struct {
    Entity  other;
    Vector3 la;
    float   jn;
    Vector3 jt;
} Held;

// What one thread found: contacts (each body's together) and the sleeping bodies to wake
typedef struct {
    Found *c;
    int    count, cap;
    int   *wake;
    int    wake_count, wake_cap;
} Gathered;

typedef struct { int body, body_n, row, row_n, joint, joint_n; float still; } Island;   // ranges

typedef struct {
    Row      *rows;             // by island, then by body (so results never depend on threads)
    int       row_count, row_cap;
    Held     *held;             // the last step's, in the order of its rows
    int       held_cap;
    Held     *asleep;           // those of bodies that sleep
    int       asleep_count, asleep_cap, asleep_live;
    Gathered *threads;          // one per job thread
    int       thread_count;
    int      *first, *n, *who;  // per body: where its contacts start in threads[who], how many
    int      *at;               // per body: where its rows start
    int      *parent, *order;   // union-find; bodies by island
    int       body_cap;
    int      *joint_order;
    int       joint_cap;
    Island   *islands;
    int       island_count, island_cap;
    float    *toi;              // fast bodies: how far they got
    uint32_t  step;
    float     last_h;
} Solver;

void bodies_free(PhysicsWorld *physics) {
    joints_free(physics);
    free(physics->bodies);
    free(physics->waking);
    physics->bodies = NULL;
    physics->waking = NULL;
    physics->body_count = physics->body_cap = physics->waking_count = physics->waking_cap = 0;
    Solver *s = physics->solver;
    if (s) {
        free(s->rows); free(s->held); free(s->asleep);
        for (int i = 0; i < s->thread_count; i++) { free(s->threads[i].c); free(s->threads[i].wake); }
        free(s->threads);
        free(s->first); free(s->n); free(s->who); free(s->at); free(s->parent); free(s->order);
        free(s->joint_order); free(s->islands); free(s->toi);
    }
    free(s);
    physics->solver = NULL;
}

// ---------- Gathering ----------

Matrix entity_matrix(const PhysicsWorld *physics, Entity entity) {
    CWorldTransform *wt = World_GetRaw(physics->world, entity, physics->world_id);
    if (wt) return wt->matrix;
    CTransform *t = World_GetRaw(physics->world, entity, physics->transform_id);
    return t ? Scene_LocalMatrix(t) : MatrixIdentity();
}

// The rotation in a matrix with scale (and shear) taken out, the same way world_shape does
Quaternion matrix_rotation(Matrix m) {
    Vector3 x = { m.m0, m.m1, m.m2 }, y = { m.m4, m.m5, m.m6 };
    float xl = Vector3Length(x);
    x = xl > 1e-12f ? Vector3Scale(x, 1.0f / xl) : (Vector3){ 1, 0, 0 };
    y = Vector3Subtract(y, Vector3Scale(x, Vector3DotProduct(y, x)));
    float yl = Vector3Length(y);
    y = yl > 1e-12f ? Vector3Scale(y, 1.0f / yl) : Vector3Normalize(Vector3Perpendicular(x));
    Vector3 z = Vector3CrossProduct(x, y);
    Matrix r = MatrixIdentity();
    r.m0 = x.x; r.m1 = x.y; r.m2 = x.z;
    r.m4 = y.x; r.m5 = y.y; r.m6 = y.z;
    r.m8 = z.x; r.m9 = z.y; r.m10 = z.z;
    return QuaternionNormalize(QuaternionFromMatrix(r));
}

static Vector3 shape_inv_inertia(const PShape *s, float mass) {
    float ix, iy, iz;
    if (s->type == PS_BOX) {
        float x = 2 * s->he.x, y = 2 * s->he.y, z = 2 * s->he.z;
        ix = mass / 12 * (y * y + z * z);
        iy = mass / 12 * (x * x + z * z);
        iz = mass / 12 * (x * x + y * y);
    } else if (s->type == PS_CAPSULE) {      // as a cylinder of the full length, along Y
        float r = s->r, l = Vector3Distance(s->a, s->b) + 2 * r;
        iy = 0.5f * mass * r * r;
        ix = iz = mass / 12 * (3 * r * r + l * l);
    } else {
        ix = iy = iz = 0.4f * mass * s->r * s->r;
    }
    return (Vector3){ ix > 1e-9f ? 1 / ix : 0, iy > 1e-9f ? 1 / iy : 0, iz > 1e-9f ? 1 / iz : 0 };
}

static Vector3 shape_centre(const PShape *s) {
    return s->type == PS_BOX ? s->c : Vector3Scale(Vector3Add(s->a, s->b), 0.5f);
}

// The inverse inertia in the world's axes, for how the body is turned now
static void world_inertia(PBody *b) {
    Vector3 x = Vector3RotateByQuaternion((Vector3){ 1, 0, 0 }, b->q), y = Vector3RotateByQuaternion((Vector3){ 0, 1, 0 }, b->q),
            z = Vector3RotateByQuaternion((Vector3){ 0, 0, 1 }, b->q), i = b->inv_inertia;
    b->iw[0] = i.x * x.x * x.x + i.y * y.x * y.x + i.z * z.x * z.x;
    b->iw[1] = i.x * x.y * x.y + i.y * y.y * y.y + i.z * z.y * z.y;
    b->iw[2] = i.x * x.z * x.z + i.y * y.z * y.z + i.z * z.z * z.z;
    b->iw[3] = i.x * x.x * x.y + i.y * y.x * y.y + i.z * z.x * z.y;
    b->iw[4] = i.x * x.x * x.z + i.y * y.x * y.z + i.z * z.x * z.z;
    b->iw[5] = i.x * x.y * x.z + i.y * y.y * y.z + i.z * z.y * z.z;
}

static float shape_inner(const PShape *s) {
    return s->type == PS_BOX ? fminf(s->he.x, fminf(s->he.y, s->he.z)) : s->r;
}

void bodies_gather(PhysicsWorld *physics) {
    World *world = physics->world;
    physics->body_count = physics->asleep = 0;
    int total = (int)World_ComponentCount(world, physics->body_id);
    if (!phys_grow((void **)&physics->bodies, &physics->body_cap, total, sizeof(PBody))) return;
    ComponentId network = World_FindComponent(world, "NetworkEntity");
    for (Query q = World_Query(world, &physics->body_id, 1); Query_Next(&q);) {
        PSlot *s = slot_find(physics, q.entity);
        if (!s || s->mesh || s->count != 1) continue;         // no collider; mesh colliders are scenery
        CRigidBody *rb = q.data[0];
        PCollider *c = &physics->cols[s->first];
        PBody *b = &physics->bodies[physics->body_count];
        memset(b, 0, sizeof *b);
        c->body = physics->body_count++;
        Matrix m = s->m;
        b->e = c->e;
        b->col = s->first;
        b->slot = (int)(s - physics->slots);
        b->rb = rb;
        b->q = matrix_rotation(m);
        b->x = shape_centre(&c->shape);
        Vector3 origin = { m.m12, m.m13, m.m14 };
        b->off = Vector3RotateByQuaternion(Vector3Subtract(b->x, origin), QuaternionInvert(b->q));
        // One that another player's machine moves (network.h) is only put where that machine says
        const CNetworkEntity *shared = network == COMPONENT_NONE ? NULL : World_GetRaw(world, c->e, network);
        bool remote = shared && shared->remote;
        float mass = remote ? 0 : rb->mass;
        b->v = remote ? (Vector3){ 0 } : rb->velocity;
        b->w = remote ? (Vector3){ 0 } : rb->angular_velocity;
        b->dynamic = mass > 0 && !rb->sleeping;
        b->inv_mass = mass > 0 ? 1 / mass : 0;
        b->inv_inertia = mass > 0 ? shape_inv_inertia(&c->shape, mass) : (Vector3){ 0 };
        b->inner = shape_inner(&c->shape);
        // Woken by the game, or put somewhere else while it slept
        if (s->island && (!rb->sleeping || Vector3DistanceSqr(b->x, s->rest_x) > 1e-6f ||
                          fabsf(b->q.x * s->rest_q.x + b->q.y * s->rest_q.y + b->q.z * s->rest_q.z + b->q.w * s->rest_q.w) < 0.99999f))
            body_wake(physics, b);
        bool known = s->ground[0].known || s->ground[1].known;
        if (known && (!rb->sleeping || Vector3DistanceSqr(b->x, s->rest_x) > 1e-6f)) { ground_forget(s); known = false; }
        if (rb->sleeping && !known) physics->ground_missed = true;
        physics->asleep += rb->sleeping;
    }
}

// ---------- Waking ----------

void wake_island(PhysicsWorld *physics, uint32_t island) {
    if (phys_grow((void **)&physics->waking, &physics->waking_cap, physics->waking_count + 1, sizeof(uint32_t)))
        physics->waking[physics->waking_count++] = island;
}

void body_wake(PhysicsWorld *physics, PBody *b) {
    PSlot *s = &physics->slots[b->slot];
    b->rb->sleeping = false;
    b->rb->sleep_time = 0;
    b->dynamic = b->inv_mass > 0;
    if (s->island) wake_island(physics, s->island);
    s->island = 0;
    ground_forget(s);
}

static int cmp_u32(const void *x, const void *y) {
    uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y;
    return a < b ? -1 : a > b;
}

int bodies_wake_islands(PhysicsWorld *physics) {
    if (physics->waking_count == 0) return 0;
    int n = physics->waking_count, woke = 0;
    qsort(physics->waking, (size_t)n, sizeof(uint32_t), cmp_u32);
    for (int i = 0; i < physics->body_count; i++) {
        PBody *b = &physics->bodies[i];
        PSlot *s = &physics->slots[b->slot];
        if (!s->island || !bsearch(&s->island, physics->waking, (size_t)n, sizeof(uint32_t), cmp_u32)) continue;
        s->island = 0;                      // (its group is being woken already)
        body_wake(physics, b);
        woke++;
    }
    physics->waking_count = 0;
    return woke;
}

// ---------- Finding contacts ----------

Vector3 inv_inertia_mul(const PBody *b, Vector3 v) {
    const float *m = b->iw;
    return (Vector3){ m[0] * v.x + m[3] * v.y + m[4] * v.z, m[3] * v.x + m[1] * v.y + m[5] * v.z,
                      m[4] * v.x + m[5] * v.y + m[2] * v.z };
}

// What a body touches of one still shape. Kept until all of them are known, to tell a real wall
// from the side of a floor tile or a triangle that is hidden behind its neighbour.
#define PATCH_MAX 64
typedef struct {
    int    first, count;
    bool   face, triangle, gone;
    PShape shape;
} Patch;

typedef struct {
    PhysicsWorld *p;
    Gathered     *t;
    int           bi;
    float         dt;
    Patch         patch[PATCH_MAX];
    int           patches;
} GatherCtx;

static int add_contacts(GatherCtx *g, const PShape *other, int other_body, bool ground, float friction, float bounce, Entity other_e, Vector3 speed) {
    PhysicsWorld *physics = g->p;
    Gathered *t = g->t;
    PBody *a = &physics->bodies[g->bi];
    ManifoldPoint m[MANIFOLD_MAX];
    float margin = a->reach + (other_body >= 0 ? fmaxf(physics->bodies[other_body].reach - MARGIN, 0) : 0);
    int n = shape_manifold(&physics->cols[a->col].shape, other, margin, ground, m);
    if (n == 0 || !phys_grow((void **)&t->c, &t->cap, t->count + n, sizeof(Found))) return 0;
    if (other_body < 0 && g->patches < PATCH_MAX)
        g->patch[g->patches++] = (Patch){ t->count, n, m[0].face, other->type == PS_TRIANGLE, false, *other };
    float mu = sqrtf(fmaxf(a->rb->friction, 0) * fmaxf(friction, 0)), e = fmaxf(a->rb->restitution, bounce);
    for (int i = 0; i < n; i++) t->c[t->count++] = (Found){ g->bi, other_body, other_e, m[i], mu, e, fmaxf(Vector3DotProduct(m[i].n, speed), 0) };
    return n;
}

// A door or a lift that the game moves without giving it a velocity: how fast it seems to go, so
// that it pushes what is in its way instead of sinking into it. A jump is not a speed.
static Vector3 seen_speed(const PhysicsWorld *physics, const PCollider *c, float dt) {
    if (c->moved_at != physics->tick || Vector3LengthSqr(c->moved) > 0.25f * 0.25f) return (Vector3){ 0 };
    return Vector3Scale(c->moved, 1 / dt);
}

static bool gather_visit(const PhysicsWorld *cp, int ci, void *user) {
    GatherCtx *g = user;
    PhysicsWorld *physics = g->p;
    (void)cp;
    PBody *a = &physics->bodies[g->bi];
    const PCollider *ac = &physics->cols[a->col], *oc = &physics->cols[ci];
    if (ci == a->col || oc->trigger || !(oc->layer & ac->mask)) return true;
    if (physics->pair_count && joints_no_collide(physics, ac->e, oc->e)) return true;     // joined: they do not collide
    if (oc->body < 0) {
        add_contacts(g, &oc->shape, -1, false, 0.6f, 0.0f, oc->e, seen_speed(physics, oc, g->dt));
        return true;
    }
    PBody *o = &physics->bodies[oc->body];
    if (!(ac->layer & oc->mask)) return true;
    // Two moving bodies: one of them takes the pair, the same one every step
    if (o->dynamic && (o->round != a->round ? o->round < a->round : o->e < a->e) && boxes_touch(o->mn, o->mx, ac->mn, ac->mx)) return true;
    bool led = o->inv_mass <= 0 && Vector3LengthSqr(o->v) == 0 && Vector3LengthSqr(o->w) == 0;
    int n = add_contacts(g, &oc->shape, oc->body, false, o->rb->friction, o->rb->restitution, oc->e,
                         led ? seen_speed(physics, oc, g->dt) : (Vector3){ 0 });
    if (n && o->rb->sleeping && o->inv_mass > 0 && a->rb->sleep_time == 0 &&       // a moving body wakes it
        phys_grow((void **)&g->t->wake, &g->t->wake_cap, g->t->wake_count + 1, sizeof(int)))
        g->t->wake[g->t->wake_count++] = oc->body;
    return true;
}

static bool gather_tri(const PShape *tri, void *user) {
    add_contacts(user, tri, -1, true, 0.6f, 0.0f, ENTITY_NULL, (Vector3){ 0 });
    return true;
}

// Is p on the face of s that looks along n?
static bool on_face(const PShape *s, Vector3 n, Vector3 p, float tol) {
    if (s->type == PS_BOX) {
        Vector3 d = Vector3Subtract(p, s->c);
        const float he[3] = { s->he.x, s->he.y, s->he.z };
        for (int i = 0; i < 3; i++) {
            float x = Vector3DotProduct(d, s->ax[i]);
            if (fabsf(x) > he[i] + tol) return false;
            if (fabsf(Vector3DotProduct(n, s->ax[i])) > 0.999f && fabsf(fabsf(x) - he[i]) > tol) return false;
        }
        return true;
    }
    if (s->type != PS_TRIANGLE || fabsf(Vector3DotProduct(Vector3Subtract(p, s->a), s->n)) > tol) return false;
    const Vector3 v[3] = { s->a, s->b, s->c };
    for (int i = 0; i < 3; i++) {
        Vector3 in = Vector3CrossProduct(s->n, Vector3Subtract(v[(i + 1) % 3], v[i]));
        if (Vector3DotProduct(Vector3Subtract(p, v[i]), in) < -tol * Vector3Length(in)) return false;
    }
    return true;
}

// Looks over what body bi touches of still things. Contacts with a side that is hidden (all its
// points lie on the face of something else it rests on) are dropped: without this, things catch
// on the seams of a tiled floor. Then the triangles of flat ground are taken together, so a box
// lies on four points however fine the ground is.
static void tidy_patches(GatherCtx *g, int first) {
    Gathered *t = g->t;
    Found *c = t->c;
    float tol = fminf(0.01f, 0.2f * g->p->bodies[g->bi].inner);
    bool any = false;
    for (int i = 0; i < g->patches; i++) {
        Patch *x = &g->patch[i];
        for (int k = 0; k < g->patches && !x->gone; k++) {
            const Patch *f = &g->patch[k];
            if (k == i || !f->face || f->gone) continue;
            Vector3 n = c[f->first].m.n;
            if (Vector3DotProduct(c[x->first].m.n, n) > 0.9999f) continue;
            bool hidden = true;
            for (int j = 0; j < x->count && hidden; j++) hidden = on_face(&f->shape, n, c[x->first + j].m.p, tol);
            if (hidden) x->gone = any = true;
        }
    }
    for (int i = 0; i < g->patches; i++) {
        Patch *x = &g->patch[i];
        if (x->gone || !x->triangle || !x->face) continue;
        ManifoldPoint m[PATCH_MAX * 4];
        int n = 0;
        for (int k = i; k < g->patches; k++) {
            Patch *y = &g->patch[k];
            if (y->gone || !y->triangle || !y->face || c[y->first].other != c[x->first].other ||
                Vector3DotProduct(c[y->first].m.n, c[x->first].m.n) < 0.9999f) continue;
            for (int j = 0; j < y->count && n < PATCH_MAX * 4; j++) m[n++] = c[y->first + j].m;
            if (k != i) y->gone = any = true;
        }
        if (n == x->count) continue;
        n = manifold_reduce(m, n);
        if (n > x->count) {                      // more than its own place holds: at the end instead
            if (!phys_grow((void **)&t->c, &t->cap, t->count + n, sizeof(Found))) return;
            c = t->c;
            for (int j = 0; j < n; j++) { c[t->count + j] = c[x->first]; }
            for (int j = x->first; j < x->first + x->count; j++) c[j].a = -1;
            x->first = t->count;
            t->count += n;
            any = true;
        } else {
            for (int j = n; j < x->count; j++) c[x->first + j].a = -1;
            any |= n < x->count;
        }
        for (int j = 0; j < n; j++) c[x->first + j].m = m[j];
        x->count = n;
    }
    if (!any) return;
    for (int i = 0; i < g->patches; i++)
        if (g->patch[i].gone) for (int j = 0; j < g->patch[i].count; j++) c[g->patch[i].first + j].a = -1;
    int k = first;
    for (int i = first; i < t->count; i++) if (c[i].a >= 0) c[k++] = c[i];
    t->count = k;
}

#define GATHER_BATCH 16          // bodies per job: below this many it all runs on one thread

typedef struct { PhysicsWorld *p; Solver *s; float dt; int round; } StepJob;

// The contacts of the moving bodies [begin, end) of this round. Reads the world and writes only
// this thread's Gathered, so batches run on any thread.
static void gather_bodies(void *data, int begin, int end, int thread) {
    StepJob *j = data;
    PhysicsWorld *physics = j->p;
    Gathered *t = &j->s->threads[thread];
    GatherCtx g;
    g.p = physics;
    g.t = t;
    g.dt = j->dt;
    for (int i = begin; i < end; i++) {
        PBody *b = &physics->bodies[i];
        if (b->round != j->round) continue;
        const PCollider *c = &physics->cols[b->col];
        int first = t->count;
        if (!c->trigger) {
            g.bi = i;
            g.patches = 0;
            bvh_query(physics, TREE_ALL, b->mn, b->mx, gather_visit, &g);
            if (physics->terrain && (physics->terrain_layer & c->mask)) terrain_triangles(physics->terrain, b->mn, b->mx, gather_tri, &g);
            if (physics->voxels && (physics->voxel_layer & c->mask)) voxel_triangles(physics->voxels, b->mn, b->mx, gather_tri, &g);
            if (g.patches > 1) tidy_patches(&g, first);
        }
        j->s->first[i] = first;
        j->s->who[i] = thread;
        j->s->n[i] = t->count - first;
    }
}

// Where a body looks for contacts this step
static void ready_body(PhysicsWorld *physics, PBody *b, float dt) {
    const PCollider *c = &physics->cols[b->col];
    if (b->dynamic && ground_pending(physics, b->x)) {       // stays where it is until the ground arrives
        b->waits = true;
        b->dynamic = false;
        b->v = b->w = (Vector3){ 0 };
    }
    float move = Vector3Length(b->v) * dt;
    b->fast = b->dynamic && move > FAST * b->inner;
    b->reach = MARGIN + fminf(move, FAST * b->inner);
    Vector3 e = { b->reach + MARGIN, b->reach + MARGIN, b->reach + MARGIN };
    b->mn = Vector3Subtract(c->mn, e);
    b->mx = Vector3Add(c->mx, e);
    b->x0 = b->x;
    b->q0 = b->q;
    if (b->inv_mass > 0) world_inertia(b);
}

static bool make_room(Solver *s, int bodies) {
    int threads = Jobs_ThreadCount();
    if (s->thread_count < threads) {
        Gathered *n = realloc(s->threads, (size_t)threads * sizeof *n);
        if (!n) return false;
        memset(n + s->thread_count, 0, (size_t)(threads - s->thread_count) * sizeof *n);
        s->threads = n;
        s->thread_count = threads;
    }
    if (s->body_cap >= bodies) return true;
    int cap = bodies + bodies / 2 + 64;
    int **list[6] = { &s->first, &s->n, &s->who, &s->at, &s->parent, &s->order };
    for (int i = 0; i < 6; i++) {
        int *n = realloc(*list[i], (size_t)cap * sizeof *n);
        if (!n) return false;
        *list[i] = n;
    }
    float *toi = realloc(s->toi, (size_t)cap * sizeof *toi);
    if (!toi) return false;
    s->toi = toi;
    s->body_cap = cap;
    return true;
}

// Every moving body's contacts. Bodies that a moving one hits wake up and are done in a next round.
static void gather_all(PhysicsWorld *physics, Solver *s, float dt) {
    for (int i = 0; i < s->thread_count; i++) s->threads[i].count = 0;
    for (int i = 0; i < physics->body_count; i++) { s->n[i] = 0; ready_body(physics, &physics->bodies[i], dt); }
    for (int round = 1;; round++) {
        int todo = 0;
        for (int i = 0; i < physics->body_count; i++) {
            PBody *b = &physics->bodies[i];
            if (b->dynamic && b->round == 0) { b->round = round; todo++; }
        }
        if (!todo) return;
        for (int i = 0; i < s->thread_count; i++) s->threads[i].wake_count = 0;
        StepJob job = { physics, s, dt, round };
        Jobs_ParallelFor(physics->body_count, GATHER_BATCH, gather_bodies, &job);
        for (int t = 0; t < s->thread_count; t++)
            for (int k = 0; k < s->threads[t].wake_count; k++) {
                PBody *b = &physics->bodies[s->threads[t].wake[k]];
                if (b->rb->sleeping) body_wake(physics, b);
            }
        bodies_wake_islands(physics);
        for (int i = 0; i < physics->body_count; i++) {
            PBody *b = &physics->bodies[i];
            if (b->dynamic && b->round == 0) ready_body(physics, b, dt);
        }
    }
}

// ---------- Groups ----------

static int root(int *parent, int i) {
    while (parent[i] != i) { parent[i] = parent[parent[i]]; i = parent[i]; }
    return i;
}

static void unite(int *parent, int a, int b) {
    a = root(parent, a);
    b = root(parent, b);
    if (a < b) parent[b] = a; else parent[a] = b;
}

static bool make_islands(PhysicsWorld *physics, Solver *s) {
    int n = physics->body_count, *parent = s->parent;
    for (int i = 0; i < n; i++) parent[i] = i;
    int rows = 0;
    for (int i = 0; i < n; i++) {
        const Found *c = s->n[i] ? &s->threads[s->who[i]].c[s->first[i]] : NULL;
        for (int k = 0; k < s->n[i]; k++) if (c[k].b >= 0 && physics->bodies[c[k].b].dynamic) unite(parent, i, c[k].b);
        rows += s->n[i];
    }
    for (int i = 0; i < physics->joint_count; i++) {
        PBody *a, *b;
        joints_bodies(physics, i, &a, &b);
        if (a && b && a->dynamic && b->dynamic) unite(parent, (int)(a - physics->bodies), (int)(b - physics->bodies));
    }
    s->island_count = 0;
    s->row_count = 0;
    if (!phys_grow((void **)&s->rows, &s->row_cap, rows, sizeof(Row)) ||
        !phys_grow((void **)&s->joint_order, &s->joint_cap, physics->joint_count, sizeof(int)) ||
        !phys_grow((void **)&s->islands, &s->island_cap, n, sizeof(Island))) return false;
    // A root is the lowest body of its group, so it comes first
    for (int i = 0; i < n; i++) {
        PBody *b = &physics->bodies[i];
        b->island = -1;
        if (!b->dynamic) continue;
        int r = root(parent, i);
        if (r == i) { b->island = s->island_count++; s->islands[b->island] = (Island){ 0 }; }
        else b->island = physics->bodies[r].island;
        s->islands[b->island].body_n++;
        s->islands[b->island].row_n += s->n[i];
    }
    int *joint_island = s->joint_order;                      // first the island of each, then the order
    for (int i = 0; i < physics->joint_count; i++) {
        PBody *a, *b;
        joints_bodies(physics, i, &a, &b);
        int k = a && a->dynamic ? a->island : b && b->dynamic ? b->island : -1;
        joint_island[i] = k;
        if (k >= 0) s->islands[k].joint_n++;
    }
    int body = 0, row = 0, joint = 0;
    for (int i = 0; i < s->island_count; i++) {
        Island *d = &s->islands[i];
        d->body = body; d->row = row; d->joint = joint;
        body += d->body_n; row += d->row_n; joint += d->joint_n;
        d->body_n = d->row_n = d->joint_n = 0;               // counted again below
    }
    for (int i = 0; i < n; i++) {
        if (physics->bodies[i].island < 0) continue;
        Island *d = &s->islands[physics->bodies[i].island];
        s->order[d->body + d->body_n++] = i;
        s->at[i] = d->row + d->row_n;
        d->row_n += s->n[i];
    }
    if (joint > 0) {
        int *order = malloc((size_t)joint * sizeof *order);
        if (!order) return false;
        for (int i = 0; i < physics->joint_count; i++) {
            if (joint_island[i] < 0) continue;
            Island *d = &s->islands[joint_island[i]];
            order[d->joint + d->joint_n++] = i;
        }
        memcpy(s->joint_order, order, (size_t)joint * sizeof *order);
        free(order);
    }
    s->row_count = rows;
    return true;
}

// ---------- Solver ----------

Vector3 point_velocity(const PBody *b, Vector3 r) {
    return Vector3Add(b->v, Vector3CrossProduct(b->w, r));
}

float effective_mass(const PBody *a, const PBody *b, Vector3 ra, Vector3 rb, Vector3 d) {
    float k = 0;
    if (a && a->dynamic) {
        Vector3 rn = Vector3CrossProduct(ra, d);
        k += a->inv_mass + Vector3DotProduct(rn, inv_inertia_mul(a, rn));
    }
    if (b && b->dynamic) {
        Vector3 rn = Vector3CrossProduct(rb, d);
        k += b->inv_mass + Vector3DotProduct(rn, inv_inertia_mul(b, rn));
    }
    return k > 1e-12f ? 1 / k : 0;
}

static inline float   dot(Vector3 a, Vector3 b)           { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline Vector3 madd(Vector3 a, Vector3 d, float s) { return (Vector3){ a.x + d.x * s, a.y + d.y * s, a.z + d.z * s }; }

static const PBody nobody = { .q = { 0, 0, 0, 1 }, .q0 = { 0, 0, 0, 1 } };      // what does not move

static float arm(const PBody *b, bool moves, Vector3 r, Vector3 d, Vector3 *rd, Vector3 *ird) {
    *rd = Vector3CrossProduct(r, d);
    *ird = moves ? inv_inertia_mul(b, *rd) : (Vector3){ 0 };
    return dot(*rd, *ird);
}

// The contacts of bodies [begin, end) as solver rows, with the impulses they had last step
static void prepare_rows(void *data, int begin, int end, int thread) {
    (void)thread;
    StepJob *j = data;
    PhysicsWorld *physics = j->p;
    Solver *s = j->s;
    float h = j->dt / SUBSTEPS, rescale = s->last_h > 0 ? h / s->last_h : 1;
    for (int i = begin; i < end; i++) {
        if (!s->n[i] || physics->bodies[i].island < 0) continue;
        const PBody *a = &physics->bodies[i];
        const PSlot *slot = &physics->slots[a->slot];
        const Held *old = NULL;
        int olds = 0;
        if (slot->held_count > 0 && (slot->held_step == 0 || slot->held_step == s->step - 1)) {
            old = (slot->held_step == 0 ? s->asleep : s->held) + slot->held_first;
            olds = slot->held_count < 64 ? slot->held_count : 64;
        }
        uint64_t used = 0;
        float near = fminf(0.05f, 0.25f * a->inner);
        const Found *found = &s->threads[s->who[i]].c[s->first[i]];
        for (int k = 0; k < s->n[i]; k++) {
            const Found *f = &found[k];
            Row *c = &s->rows[s->at[i] + k];
            const PBody *b = f->b >= 0 ? &physics->bodies[f->b] : &nobody;
            c->a = i;
            c->b = f->b;
            c->other = f->other;
            c->n = f->m.n;
            c->t1 = Vector3Normalize(Vector3Perpendicular(c->n));
            c->t2 = Vector3CrossProduct(c->n, c->t1);
            Vector3 ra = Vector3Subtract(f->m.p, a->x), rb = f->b >= 0 ? Vector3Subtract(f->m.p, b->x) : (Vector3){ 0 };
            c->ima = a->inv_mass;
            c->imb = b->dynamic ? b->inv_mass : 0;
            float im = c->ima + c->imb;
            float kn = im + arm(a, true, ra, c->n, &c->an, &c->ian) + arm(b, b->dynamic, rb, c->n, &c->bn, &c->ibn);
            float k1 = im + arm(a, true, ra, c->t1, &c->a1, &c->ia1) + arm(b, b->dynamic, rb, c->t1, &c->b1, &c->ib1);
            float k2 = im + arm(a, true, ra, c->t2, &c->a2, &c->ia2) + arm(b, b->dynamic, rb, c->t2, &c->b2, &c->ib2);
            c->mn = kn > 1e-12f ? 1 / kn : 0;
            c->m1 = k1 > 1e-12f ? 1 / k1 : 0;
            c->m2 = k2 > 1e-12f ? 1 / k2 : 0;
            c->gap = -f->m.depth;
            c->mu = f->mu;
            c->bounce = f->bounce;
            c->roll = c->mroll = 0;
            const PShape *sa = &physics->cols[a->col].shape, *sb = f->b >= 0 ? &physics->cols[b->col].shape : NULL;
            float round = fmaxf(pshape_is_round(sa) ? sa->r : 0, sb && pshape_is_round(sb) ? sb->r : 0);
            if (round > 0) {
                const float *ia = a->iw, *ib = b->iw;
                float turn = ia[0] + ia[1] + ia[2] + (b->dynamic ? ib[0] + ib[1] + ib[2] : 0);
                c->roll = ROLLING * round;
                c->mroll = turn > 1e-12f ? 1 / turn : 0;             // (at most the true one, so it cannot overshoot)
            }
            c->push = fmaxf(PUSH_SPEED, 10 * f->m.depth);
            c->lead = f->lead;
            c->vn0 = dot(c->n, a->v) + dot(c->an, a->w) - dot(c->n, b->v) - dot(c->bn, b->w) - c->lead;
            c->la = Vector3RotateByQuaternion(ra, QuaternionInvert(a->q));
            c->jn = c->j1 = c->j2 = c->most = 0;
            int best = -1;
            float bd = near * near;
            for (int o = 0; o < olds; o++) {
                if (old[o].other != c->other || (used >> o & 1)) continue;
                float d = Vector3DistanceSqr(old[o].la, c->la);
                if (d < bd) { bd = d; best = o; }
            }
            if (best >= 0) {
                used |= (uint64_t)1 << best;
                c->jn = old[best].jn * rescale;
                c->j1 = dot(old[best].jt, c->t1) * rescale;
                c->j2 = dot(old[best].jt, c->t2) * rescale;
            }
        }
    }
}

// Impulses x, y, z along n, t1, t2
static inline void push(PBody *a, PBody *b, const Row *c, float x, float y, float z) {
    Vector3 j = { c->n.x * x + c->t1.x * y + c->t2.x * z, c->n.y * x + c->t1.y * y + c->t2.y * z, c->n.z * x + c->t1.z * y + c->t2.z * z };
    a->v = madd(a->v, j, c->ima);
    a->w = madd(madd(madd(a->w, c->ian, x), c->ia1, y), c->ia2, z);
    if (c->imb > 0) {
        b->v = madd(b->v, j, -c->imb);
        b->w = madd(madd(madd(b->w, c->ibn, -x), c->ib1, -y), c->ib2, -z);
    }
}

typedef struct { float rate, mass, impulse; } Soft;      // Catto's soft constraint, as in physics_joint.c

static Soft soft(float hertz, float damping, float h) {
    float omega = 2 * PI * hertz, a1 = 2 * damping + h * omega, a2 = h * omega * a1, a3 = 1 / (1 + a2);
    return (Soft){ omega / a1, a2 * a3, a3 };
}

// One round over contacts. time: how far into the step the bodies are. relax: overlaps are not
// pushed apart, which takes the speed out again that doing so gave the bodies.
static void solve_rows(PhysicsWorld *physics, Row *rows, int count, float h, float time, bool relax) {
    Soft sf = soft(fminf(CONTACT_HERTZ, 0.25f / h), CONTACT_DAMPING, h);
    PBody none = nobody;
    for (int i = 0; i < count; i++) {
        Row *c = &rows[i];
        PBody *a = &physics->bodies[c->a], *b = c->b >= 0 ? &physics->bodies[c->b] : &none;
        // How far apart they are by now
        float gap = c->gap + dot(c->n, a->dx) + dot(c->an, a->turn);
        if (c->imb > 0) gap -= dot(c->n, b->dx) + dot(c->bn, b->turn);
        else gap -= (c->lead + (c->b >= 0 ? dot(c->n, b->v) + dot(c->bn, b->w) : 0)) * time;   // moved by the game
        float bias = 0, mass = 1, keep = 0;
        if (gap > 0) bias = gap / h;                         // may close the gap, but no more
        else if (!relax) {
            bias = fmaxf(sf.rate * fminf(gap + SLOP, 0), -c->push);
            mass = sf.mass;
            keep = sf.impulse;
        }
        // Friction, held within what the normal impulse allows. The normal has the last word.
        if (c->jn > 0 || c->j1 != 0 || c->j2 != 0) {
            Vector3 dv = Vector3Subtract(a->v, b->v);
            float lim = c->mu * c->jn;
            float n1 = c->j1 - c->m1 * (dot(c->t1, dv) + dot(c->a1, a->w) - dot(c->b1, b->w));
            float n2 = c->j2 - c->m2 * (dot(c->t2, dv) + dot(c->a2, a->w) - dot(c->b2, b->w));
            float len = sqrtf(n1 * n1 + n2 * n2);
            if (len > lim) { float k = lim / len; n1 *= k; n2 *= k; }
            float y = n1 - c->j1, z = n2 - c->j2;
            c->j1 = n1;
            c->j2 = n2;
            push(a, b, c, 0, y, z);
        }
        float vn = dot(c->n, Vector3Subtract(a->v, b->v)) + dot(c->an, a->w) - dot(c->bn, b->w) - c->lead, old = c->jn;
        c->jn = fmaxf(old - c->mn * mass * (vn + bias) - keep * old, 0);
        if (c->jn > c->most) c->most = c->jn;
        if (c->jn != old) push(a, b, c, c->jn - old, 0, 0);
        if (relax && c->roll > 0) {
            Vector3 l = Vector3Scale(Vector3Subtract(b->w, a->w), c->mroll);
            float most = c->roll * c->jn, size = Vector3Length(l);
            if (size > most) l = Vector3Scale(l, most / size);
            a->w = Vector3Add(a->w, inv_inertia_mul(a, l));
            if (c->imb > 0) b->w = Vector3Subtract(b->w, inv_inertia_mul(b, l));
        }
    }
}

static void move_body(PBody *b, float h) {
    b->x = madd(b->x, b->v, h);
    b->dx = madd(b->dx, b->v, h);
    b->turn = madd(b->turn, b->w, h);
    Quaternion wq = { b->w.x, b->w.y, b->w.z, 0 };
    Quaternion dq = QuaternionMultiply(wq, b->q);
    b->q = QuaternionNormalize((Quaternion){ b->q.x + 0.5f * h * dq.x, b->q.y + 0.5f * h * dq.y,
                                             b->q.z + 0.5f * h * dq.z, b->q.w + 0.5f * h * dq.w });
}

static void solve_island(PhysicsWorld *physics, Solver *s, Island *d, float dt) {
    float h = dt / SUBSTEPS;
    Row *rows = &s->rows[d->row];
    const int *order = &s->order[d->body], *joints = &s->joint_order[d->joint];
    PBody none = nobody;
    for (int step = 0; step < SUBSTEPS; step++) {
        for (int i = 0; i < d->body_n; i++) {
            PBody *b = &physics->bodies[order[i]];
            b->v = Vector3Add(b->v, Vector3Scale(physics->gravity, b->rb->gravity_scale * h));
            b->v = Vector3Scale(b->v, 1 / (1 + fmaxf(b->rb->linear_damping, 0) * h));
            b->w = Vector3Scale(b->w, 1 / (1 + fmaxf(b->rb->angular_damping, 0) * h));
        }
        for (int i = 0; i < d->row_n; i++) {
            Row *c = &rows[i];
            if (c->jn > 0 || c->j1 != 0 || c->j2 != 0) push(&physics->bodies[c->a], c->b >= 0 ? &physics->bodies[c->b] : &none, c, c->jn, c->j1, c->j2);
        }
        if (d->joint_n) {
            joints_prepare(physics, joints, d->joint_n, h);
            joints_solve(physics, joints, d->joint_n, h);
        }
        solve_rows(physics, rows, d->row_n, h, step * h, false);
        for (int i = 0; i < d->body_n; i++) move_body(&physics->bodies[order[i]], h);
        if (d->joint_n) joints_relax(physics, joints, d->joint_n, h);
        solve_rows(physics, rows, d->row_n, h, (step + 1) * h, true);
    }
    // Bounce off what was hit
    for (int i = 0; i < d->row_n; i++) {
        Row *c = &rows[i];
        if (c->bounce <= 0 || c->vn0 > -BOUNCE_MIN || c->most <= 0) continue;
        PBody *a = &physics->bodies[c->a], *b = c->b >= 0 ? &physics->bodies[c->b] : &none;
        float vn = dot(c->n, Vector3Subtract(a->v, b->v)) + dot(c->an, a->w) - dot(c->bn, b->w) - c->lead;
        float old = c->jn;
        c->jn = fmaxf(old - c->mn * (vn + c->bounce * c->vn0), 0);
        push(a, b, c, c->jn - old, 0, 0);
    }
    // How long all of it has been still
    d->still = FLT_MAX;
    for (int i = 0; i < d->body_n; i++) {
        PBody *b = &physics->bodies[order[i]];
        CRigidBody *rb = b->rb;
        if (Vector3LengthSqr(b->v) < SLEEP_SPEED2 && Vector3LengthSqr(b->w) < SLEEP_SPEED2) rb->sleep_time += dt;
        else rb->sleep_time = 0;
        d->still = fminf(d->still, rb->sleep_time);
    }
    for (int i = 0; i < d->row_n && d->still < SLEEP_DEEP; i++)
        if (rows[i].gap < -DEEP) { d->still = 0; break; }
}

static void solve_islands(void *data, int begin, int end, int thread) {
    (void)thread;
    StepJob *j = data;
    for (int i = begin; i < end; i++) solve_island(j->p, j->s, &j->s->islands[i], j->dt);
}

// ---------- Fast bodies ----------

typedef struct { PhysicsWorld *p; const PBody *b; Vector3 motion; float dt, best; } SweepCtx;

static void sweep_shape(SweepCtx *x, const PShape *t, Vector3 motion) {
    float f;
    if (shape_cast(&x->p->cols[x->b->col].shape, motion, t, SINK * x->b->inner, &f) && f < x->best) x->best = f;
}

static bool sweep_visit(const PhysicsWorld *physics, int ci, void *user) {
    SweepCtx *x = user;
    const PCollider *ac = &physics->cols[x->b->col], *oc = &physics->cols[ci];
    if (ci == x->b->col || oc->trigger || !(oc->layer & ac->mask)) return true;
    if (physics->pair_count && joints_no_collide(physics, ac->e, oc->e)) return true;
    Vector3 motion = x->motion;
    if (oc->body >= 0) {
        const PBody *o = &physics->bodies[oc->body];
        if (!(ac->layer & oc->mask)) return true;
        motion = Vector3Subtract(motion, o->dynamic ? Vector3Subtract(o->x, o->x0) : Vector3Scale(o->v, x->dt));
    }
    sweep_shape(x, &oc->shape, motion);
    return true;
}

static bool sweep_tri(const PShape *tri, void *user) {
    SweepCtx *x = user;
    sweep_shape(x, tri, x->motion);
    return true;
}

static void sweep_bodies(void *data, int begin, int end, int thread) {
    (void)thread;
    StepJob *j = data;
    PhysicsWorld *physics = j->p;
    for (int i = begin; i < end; i++) {
        const PBody *b = &physics->bodies[i];
        const PCollider *c = &physics->cols[b->col];
        j->s->toi[i] = 1;
        if (!b->dynamic || !b->fast || c->trigger) continue;
        SweepCtx x = { physics, b, Vector3Subtract(b->x, b->x0), j->dt, 1 };
        Vector3 mn = Vector3Min(c->mn, Vector3Add(c->mn, x.motion)), mx = Vector3Max(c->mx, Vector3Add(c->mx, x.motion));
        bvh_query(physics, TREE_ALL, mn, mx, sweep_visit, &x);
        if (physics->terrain && (physics->terrain_layer & c->mask)) terrain_triangles(physics->terrain, mn, mx, sweep_tri, &x);
        if (physics->voxels && (physics->voxel_layer & c->mask)) voxel_triangles(physics->voxels, mn, mx, sweep_tri, &x);
        j->s->toi[i] = x.best;
    }
}

// ---------- Writing back ----------

static void write_back(PhysicsWorld *physics, PBody *b) {
    World *world = physics->world;
    CTransform *t = World_GetRaw(world, b->e, physics->transform_id);
    if (!t) return;
    Vector3 origin = Vector3Subtract(b->x, Vector3RotateByQuaternion(b->off, b->q));
    Entity parent = physics->hierarchy_id ? Scene_Parent(world, b->e) : ENTITY_NULL;
    Matrix pm = MatrixIdentity();
    if (parent) {
        pm = entity_matrix(physics, parent);
        t->position = Vector3Transform(origin, MatrixInvert(pm));
        t->rotation = QuaternionNormalize(QuaternionMultiply(QuaternionInvert(matrix_rotation(pm)), b->q));
    } else {
        t->position = origin;
        t->rotation = b->q;
    }
    CWorldTransform *wt = World_GetRaw(world, b->e, physics->world_id);
    if (wt) wt->matrix = parent ? MatrixMultiply(Scene_LocalMatrix(t), pm) : Scene_LocalMatrix(t);
}

// ---------- Stepping ----------

// Keeps this step's impulses for the next one, and those of bodies that went to sleep until they wake
static void keep_impulses(PhysicsWorld *physics, Solver *s) {
    if (!phys_grow((void **)&s->held, &s->held_cap, s->row_count, sizeof(Held))) { s->step++; return; }
    for (int i = 0; i < s->row_count; i++) {
        const Row *c = &s->rows[i];
        s->held[i] = (Held){ c->other, c->la, c->jn, madd(Vector3Scale(c->t1, c->j1), c->t2, c->j2) };
    }
    if (s->asleep_count > 2 * s->asleep_live + 1024) {       // much of it is from bodies that woke since
        int live = 0;
        for (int i = 0; i < physics->slot_count; i++) if (physics->slots[i].held_step == 0) live += physics->slots[i].held_count;
        Held *n = malloc((size_t)(live + 1) * sizeof *n);
        if (n) {
            int k = 0;
            for (int i = 0; i < physics->slot_count; i++) {
                PSlot *sl = &physics->slots[i];
                if (sl->held_step != 0 || sl->held_count == 0) continue;
                memcpy(n + k, s->asleep + sl->held_first, (size_t)sl->held_count * sizeof *n);
                sl->held_first = k;
                k += sl->held_count;
            }
            free(s->asleep);
            s->asleep = n;
            s->asleep_count = s->asleep_live = k;
            s->asleep_cap = live + 1;
        }
    }
    for (int i = 0; i < physics->body_count; i++) {
        const PBody *b = &physics->bodies[i];
        if (!b->dynamic) continue;
        PSlot *sl = &physics->slots[b->slot];
        sl->held_first = s->at[i];
        sl->held_count = s->n[i];
        sl->held_step = s->step;
        if (!b->rb->sleeping) continue;
        sl->held_step = 0;
        sl->held_count = 0;
        if (s->n[i] == 0 || !phys_grow((void **)&s->asleep, &s->asleep_cap, s->asleep_count + s->n[i], sizeof(Held))) continue;
        memcpy(s->asleep + s->asleep_count, s->held + s->at[i], (size_t)s->n[i] * sizeof(Held));
        sl->held_first = s->asleep_count;
        sl->held_count = s->n[i];
        s->asleep_count += s->n[i];
    }
}

void Physics_Simulate(PhysicsWorld *physics, float dt) {
    if (dt <= 0) return;
    Physics_Sync(physics);
    if (!physics->solver) physics->solver = calloc(1, sizeof(Solver));
    Solver *s = physics->solver;
    if (!s) return;
    s->row_count = 0;
    s->step++;
    if (!make_room(s, physics->body_count)) return;
    joints_gather(physics);
    bodies_wake_islands(physics);                // (what a joint pulled awake)

    gather_all(physics, s, dt);
    if (!make_islands(physics, s)) return;
    physics->last_contacts = s->row_count;
    StepJob job = { physics, s, dt, 0 };
    Jobs_ParallelFor(physics->body_count, 64, prepare_rows, &job);
    Jobs_ParallelFor(s->island_count, 1, solve_islands, &job);
    joints_finish(physics, dt / SUBSTEPS);
    s->last_h = dt / SUBSTEPS;

    Jobs_ParallelFor(physics->body_count, 64, sweep_bodies, &job);
    for (int i = 0; i < s->island_count; i++) {
        const Island *d = &s->islands[i];
        bool sleep = d->still >= SLEEP_AFTER;
        if (sleep && ++physics->last_island == 0) physics->last_island = 1;
        for (int k = 0; k < d->body_n; k++) {
            int bi = s->order[d->body + k];
            PBody *b = &physics->bodies[bi];
            if (s->toi[bi] < 1) {                            // stopped on the way
                b->x = Vector3Lerp(b->x0, b->x, s->toi[bi]);
                b->q = QuaternionNlerp(b->q0, b->q, s->toi[bi]);
            }
            if (sleep) {
                PSlot *slot = &physics->slots[b->slot];
                b->rb->sleeping = true;
                b->v = b->w = (Vector3){ 0 };
                slot->island = physics->last_island;
                slot->rest_q = b->q;
                ground_remember(physics, b);          // (and rest_x)
            }
            b->rb->velocity = b->v;
            b->rb->angular_velocity = b->w;
            write_back(physics, b);
        }
    }
    keep_impulses(physics, s);
}

int Physics_Step(PhysicsWorld *physics, float frame_dt, float step, int max_steps) {
    if (step <= 0) return 0;
    physics->accumulator += fmaxf(frame_dt, 0);
    int n = 0;
    while (physics->accumulator >= step && n < max_steps) {
        Physics_Simulate(physics, step);
        physics->accumulator -= step;
        n++;
    }
    if (physics->accumulator >= step) physics->accumulator = fmodf(physics->accumulator, step);
    if (n == 0) Physics_Sync(physics);          // queries still see this frame's colliders
    return n;
}

void Physics_SetGravity(PhysicsWorld *physics, Vector3 g) { physics->gravity = g; }
Vector3 Physics_Gravity(const PhysicsWorld *physics) { return physics->gravity; }

void Physics_WakeBody(PhysicsWorld *physics, Entity entity) {
    CRigidBody *rb = World_GetRaw(physics->world, entity, physics->body_id);
    if (rb) { rb->sleeping = false; rb->sleep_time = 0; }
}

int Physics_Touches(const PhysicsWorld *physics, PhysicsTouch *out, int max) {
    const Solver *s = physics->solver;
    int n = 0;
    for (int i = 0; s && i < s->row_count; i++) {
        const Row *c = &s->rows[i];
        if ((c->gap > 0.01f && c->most <= 0) || c->a >= physics->body_count) continue;   // only near, not touching
        PhysicsTouch t = { physics->bodies[c->a].e, c->other, c->other == ENTITY_NULL };
        bool seen = false;
        for (int k = 0; k < n && k < max && !seen; k++)
            seen = (out[k].a == t.a && out[k].b == t.b) || (out[k].a == t.b && out[k].b == t.a);
        if (seen) continue;
        if (n < max) out[n] = t;
        n++;
    }
    return n;
}
