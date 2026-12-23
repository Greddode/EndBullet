// Rigid bodies: gathering them from the ECS, contacts, a sequential impulse solver,
// integration, sleeping and writing the result back to the Transforms.
//
// Contacts come from the shape tests in physics_shapes.c, which handle a round shape against
// anything. A box body stands in as its eight corners (points), against everything, plus the
// other side's corners when that is a box too; so a box resting on a face, an edge or a
// corner is right, and a box sliding edge-on across another box's edge is the one case it
// can miss. Bodies are kept simple: no persistent contacts. Joints are in physics_joint.c.
#include "physics/physics_internal.h"
#include "engine/scene.h"
#include "engine/network.h"
#include "engine/jobs.h"
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define ITERATIONS     10
#define MARGIN         0.02f    // contacts found this far apart (speculative: stops fast approaches)
#define SLOP           0.005f   // depth left alone, so resting contacts do not jitter
#define BAUMGARTE      0.2f     // fraction of the depth corrected per step
#define BOUNCE_MIN     1.0f     // m/s: slower impacts do not bounce
#define SLEEP_SPEED2   0.01f    // (m/s)^2 and (rad/s)^2 under which a body counts as still
#define SLEEP_AFTER    0.5f     // seconds still before it sleeps
#define MAX_PER_PAIR   16

typedef struct {
    int     a, b;               // bodies; b = -1 for a static collider or the terrain
    Entity  other;              // what a touches (ENTITY_NULL: the terrain)
    Vector3 n;                  // pushes a out of b
    Vector3 ra, rb, t1, t2;
    float   depth, mu, target;
    float   mn, mt1, mt2;
    float   jn, jt1, jt2;
} Contact;

typedef struct {
    Contact *c;
    int      count, cap;
} ContactList;

// What one thread gathered: contacts (each body's together, bodies in rising order) and the
// sleeping bodies to wake, applied after the parallel part
typedef struct {
    ContactList list;
    int        *wake;
    int         wake_count, wake_cap;
} Gathered;

typedef struct {
    Contact  *c;                // every contact, in body order (so results never depend on threads)
    int       count, cap;
    Gathered *threads;          // one per job thread
    int       thread_count;
    int      *first, *n, *who;  // per body: where its contacts start in threads[who], how many
    int       body_cap;
} Solver;

void bodies_free(PhysicsWorld *physics) {
    joints_free(physics);
    free(physics->bodies);
    physics->bodies = NULL;
    physics->body_count = physics->body_cap = 0;
    Solver *s = physics->solver;
    if (s) {
        free(s->c);
        for (int i = 0; i < s->thread_count; i++) { free(s->threads[i].list.c); free(s->threads[i].wake); }
        free(s->threads);
        free(s->first); free(s->n); free(s->who);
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

void bodies_gather(PhysicsWorld *physics) {
    physics->body_count = 0;
    if (physics->col_count > physics->body_cap) {
        int cap = physics->body_cap ? physics->body_cap : 16;
        while (cap < physics->col_count) cap *= 2;
        PBody *n = realloc(physics->bodies, (size_t)cap * sizeof *n);
        if (!n) return;
        physics->bodies = n;
        physics->body_cap = cap;
    }
    ComponentId network = World_FindComponent(physics->world, "NetworkEntity");
    for (int i = 0; i < physics->col_count; i++) {
        PCollider *c = &physics->cols[i];
        if (c->shape.type == PS_TRIANGLE) continue;          // mesh colliders are static
        CRigidBody *rb = World_GetRaw(physics->world, c->e, physics->body_id);
        if (!rb) continue;
        PBody *b = &physics->bodies[physics->body_count];
        c->body = physics->body_count++;
        Matrix m = entity_matrix(physics, c->e);
        b->e = c->e;
        b->col = i;
        b->rb = rb;
        b->q = matrix_rotation(m);
        b->x = shape_centre(&c->shape);
        Vector3 origin = { m.m12, m.m13, m.m14 };
        b->off = Vector3RotateByQuaternion(Vector3Subtract(b->x, origin), QuaternionInvert(b->q));
        // One that another player's machine moves (network.h) is only put where that machine says
        const CNetworkEntity *shared = network == COMPONENT_NONE ? NULL : World_GetRaw(physics->world, c->e, network);
        bool remote = shared && shared->remote;
        float mass = remote ? 0 : rb->mass;
        b->v = remote ? (Vector3){ 0 } : rb->velocity;
        b->w = remote ? (Vector3){ 0 } : rb->angular_velocity;
        b->dynamic = mass > 0 && !rb->sleeping;
        b->inv_mass = mass > 0 ? 1 / mass : 0;
        b->inv_inertia = mass > 0 ? shape_inv_inertia(&c->shape, mass) : (Vector3){ 0 };
    }
}

// ---------- Contacts ----------

Vector3 inv_inertia_mul(const PBody *b, Vector3 v) {
    Vector3 l = Vector3RotateByQuaternion(v, QuaternionInvert(b->q));
    l = (Vector3){ l.x * b->inv_inertia.x, l.y * b->inv_inertia.y, l.z * b->inv_inertia.z };
    return Vector3RotateByQuaternion(l, b->q);
}

static bool grow_contacts(ContactList *s) {
    if (s->count < s->cap) return true;
    int cap = s->cap ? s->cap * 2 : 256;
    Contact *n = realloc(s->c, (size_t)cap * sizeof *n);
    if (!n) return false;
    s->c = n;
    s->cap = cap;
    return true;
}

static void box_corners(const PShape *bx, PShape out[8]) {
    for (int i = 0; i < 8; i++) {
        Vector3 p = bx->c;
        p = Vector3Add(p, Vector3Scale(bx->ax[0], (i & 1) ? bx->he.x : -bx->he.x));
        p = Vector3Add(p, Vector3Scale(bx->ax[1], (i & 2) ? bx->he.y : -bx->he.y));
        p = Vector3Add(p, Vector3Scale(bx->ax[2], (i & 4) ? bx->he.z : -bx->he.z));
        out[i] = (PShape){ .type = PS_SPHERE, .a = p, .b = p };
    }
}

static float box_radius(const PShape *b, Vector3 l) {
    return b->he.x * fabsf(Vector3DotProduct(b->ax[0], l)) + b->he.y * fabsf(Vector3DotProduct(b->ax[1], l)) +
           b->he.z * fabsf(Vector3DotProduct(b->ax[2], l));
}

static bool in_box(const PShape *b, Vector3 p, float grow) {
    Vector3 d = Vector3Subtract(p, b->c);
    return fabsf(Vector3DotProduct(d, b->ax[0])) <= b->he.x + grow &&
           fabsf(Vector3DotProduct(d, b->ax[1])) <= b->he.y + grow &&
           fabsf(Vector3DotProduct(d, b->ax[2])) <= b->he.z + grow;
}

// Box against box: the normal from the separating axis test (faces preferred over edge
// pairs), then the corners of each box that are at or past the other's face.
static int box_box(const PShape *a, const PShape *b, float margin, PhysicsContact *out, int max) {
    Vector3 axes[15];
    int na = 0;
    for (int i = 0; i < 3; i++) axes[na++] = a->ax[i];
    for (int i = 0; i < 3; i++) axes[na++] = b->ax[i];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            Vector3 x = Vector3CrossProduct(a->ax[i], b->ax[j]);
            float l = Vector3Length(x);
            if (l > 1e-3f) axes[na++] = Vector3Scale(x, 1 / l);
        }
    Vector3 d = Vector3Subtract(a->c, b->c), n = { 0, 1, 0 };
    float best = FLT_MAX;
    for (int i = 0; i < na; i++) {
        Vector3 l = axes[i];
        float s = Vector3DotProduct(d, l);
        if (s < 0) { l = Vector3Negate(l); s = -s; }
        float overlap = box_radius(a, l) + box_radius(b, l) - s;
        if (overlap < -margin) return 0;                          // separated on this axis
        float score = i < 6 ? overlap : overlap * 1.05f + 0.01f;   // edges only when clearly better
        if (score < best) { best = score; n = l; }
    }
    float depth = box_radius(a, n) + box_radius(b, n) - Vector3DotProduct(d, n);
    float hb = Vector3DotProduct(b->c, n) + box_radius(b, n);     // b's face toward a
    float ha = Vector3DotProduct(a->c, n) - box_radius(a, n);     // a's face toward b
    PShape k[8];
    int count = 0;
    box_corners(a, k);
    for (int i = 0; i < 8 && count < max; i++) {
        float pen = hb - Vector3DotProduct(k[i].a, n);
        if (pen > -margin && in_box(b, k[i].a, margin + 0.01f))
            out[count++] = (PhysicsContact){ .point = k[i].a, .normal = n, .depth = pen };
    }
    box_corners(b, k);
    for (int i = 0; i < 8 && count < max; i++) {
        float pen = Vector3DotProduct(k[i].a, n) - ha;
        if (pen > -margin && in_box(a, k[i].a, margin + 0.01f))
            out[count++] = (PhysicsContact){ .point = k[i].a, .normal = n, .depth = pen };
    }
    if (count == 0 && max > 0) {                                  // edge across edge
        Vector3 mid = Vector3Scale(Vector3Add(a->c, b->c), 0.5f);
        mid = Vector3Add(mid, Vector3Scale(n, hb - Vector3DotProduct(mid, n)));
        out[count++] = (PhysicsContact){ .point = mid, .normal = n, .depth = depth };
    }
    return count;
}

// Contacts pushing shape a out of shape b (any types; b may be a triangle). Returns how many.
static int pair_contacts(const PShape *a, const PShape *b, float margin, PhysicsContact *out, int max) {
    int n = 0;
    PhysicsContact c;
    if (pshape_is_round(a)) {
        if (pshape_contact(a, b, margin, &c)) out[n++] = c;
        return n;
    }
    if (pshape_is_round(b)) {                // flip: push b out of the box, then reverse
        if (pshape_contact(b, a, margin, &c)) {
            c.normal = Vector3Negate(c.normal);
            out[n++] = c;
        }
        return n;
    }
    if (b->type == PS_BOX) return box_box(a, b, margin, out, max);
    PShape k[8];                             // a box on a triangle: its corners
    box_corners(a, k);
    for (int i = 0; i < 8 && n < max; i++)
        if (pshape_contact(&k[i], b, margin, &c)) { c.point = k[i].a; out[n++] = c; }
    return n;
}

typedef struct {
    PhysicsWorld *p;
    Gathered     *s;
    int           bi;
    float         margin;    // MARGIN plus how far the body can move this step
    float         dt;
} GatherCtx;

static void add_contacts(GatherCtx *g, const PShape *other, int other_body, float other_friction,
                         float other_restitution, Entity other_e) {
    PhysicsContact pc[MAX_PER_PAIR];
    PBody *a = &g->p->bodies[g->bi];
    float margin = g->margin;
    if (other_body >= 0) margin += Vector3Length(g->p->bodies[other_body].v) * g->dt;
    int n = pair_contacts(&g->p->cols[a->col].shape, other, margin, pc, MAX_PER_PAIR);
    for (int i = 0; i < n; i++) {
        if (!grow_contacts(&g->s->list)) return;
        Contact *c = &g->s->list.c[g->s->list.count++];
        memset(c, 0, sizeof *c);
        c->a = g->bi;
        c->b = other_body;
        c->other = other_e;
        c->n = pc[i].normal;
        c->depth = pc[i].depth;
        c->ra = Vector3Subtract(pc[i].point, a->x);
        c->rb = other_body >= 0 ? Vector3Subtract(pc[i].point, g->p->bodies[other_body].x) : (Vector3){ 0 };
        c->mu = sqrtf(fmaxf(a->rb->friction, 0) * fmaxf(other_friction, 0));
        c->target = fmaxf(a->rb->restitution, other_restitution);     // restitution, until prepared
    }
}

static bool grow_wake(Gathered *t) {
    int cap = t->wake_cap ? t->wake_cap * 2 : 16;
    int *n = realloc(t->wake, (size_t)cap * sizeof *n);
    if (!n) return false;
    t->wake = n;
    t->wake_cap = cap;
    return true;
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
        add_contacts(g, &oc->shape, -1, 0.6f, 0.0f, oc->e);
        return true;
    }
    PBody *o = &physics->bodies[oc->body];
    if (!(ac->layer & oc->mask)) return true;
    if (o->dynamic && oc->body < g->bi) return true;      // that pair was done from the other side
    if (o->inv_mass > 0 && o->rb->sleeping) {
        // A moving body wakes a sleeping one (after the parallel part); it joins in next step
        Gathered *t = g->s;
        if (a->rb->sleep_time == 0 && (t->wake_count < t->wake_cap || grow_wake(t))) t->wake[t->wake_count++] = oc->body;
        add_contacts(g, &oc->shape, -1, o->rb->friction, o->rb->restitution, oc->e);
        return true;
    }
    add_contacts(g, &oc->shape, oc->body, o->rb->friction, o->rb->restitution, oc->e);
    return true;
}

static bool gather_tri(const PShape *tri, void *user) {
    add_contacts(user, tri, -1, 0.6f, 0.0f, ENTITY_NULL);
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

static void apply(PBody *a, PBody *b, Vector3 ra, Vector3 rb, Vector3 j) {
    if (a->dynamic) {
        a->v = Vector3Add(a->v, Vector3Scale(j, a->inv_mass));
        a->w = Vector3Add(a->w, inv_inertia_mul(a, Vector3CrossProduct(ra, j)));
    }
    if (b && b->dynamic) {
        b->v = Vector3Subtract(b->v, Vector3Scale(j, b->inv_mass));
        b->w = Vector3Subtract(b->w, inv_inertia_mul(b, Vector3CrossProduct(rb, j)));
    }
}

static Vector3 relative_velocity(const PBody *a, const PBody *b, const Contact *c) {
    Vector3 v = point_velocity(a, c->ra);
    return b ? Vector3Subtract(v, point_velocity(b, c->rb)) : v;
}

static void prepare(PhysicsWorld *physics, Solver *s, float dt) {
    for (int i = 0; i < s->count; i++) {
        Contact *c = &s->c[i];
        PBody *a = &physics->bodies[c->a], *b = c->b >= 0 ? &physics->bodies[c->b] : NULL;
        c->t1 = Vector3Normalize(Vector3Perpendicular(c->n));
        c->t2 = Vector3CrossProduct(c->n, c->t1);
        c->mn = effective_mass(a, b, c->ra, c->rb, c->n);
        c->mt1 = effective_mass(a, b, c->ra, c->rb, c->t1);
        c->mt2 = effective_mass(a, b, c->ra, c->rb, c->t2);
        float restitution = c->target;
        float vn = Vector3DotProduct(relative_velocity(a, b, c), c->n);
        // The normal speed to reach: push out of overlap, allow closing a gap, bounce
        float target = c->depth > SLOP ? BAUMGARTE * (c->depth - SLOP) / dt
                     : c->depth < 0    ? c->depth / dt : 0;
        if (vn < -BOUNCE_MIN) target = fmaxf(target, -restitution * vn);
        c->target = target;
    }
}

static void solve(PhysicsWorld *physics, Solver *s, float dt) {
    int iterations = physics->joint_count ? JOINT_ITERATIONS : ITERATIONS;
    for (int it = 0; it < iterations; it++) {
        joints_solve(physics, dt);
        for (int i = 0; i < s->count; i++) {
            Contact *c = &s->c[i];
            PBody *a = &physics->bodies[c->a], *b = c->b >= 0 ? &physics->bodies[c->b] : NULL;
            // Normal
            float vn = Vector3DotProduct(relative_velocity(a, b, c), c->n);
            float jn = c->mn * (c->target - vn);
            float old = c->jn;
            c->jn = fmaxf(old + jn, 0);
            apply(a, b, c->ra, c->rb, Vector3Scale(c->n, c->jn - old));
            // Friction, held within the friction cone of the normal impulse so far
            float lim = c->mu * c->jn;
            Vector3 vr = relative_velocity(a, b, c);
            float o1 = c->jt1, o2 = c->jt2;
            c->jt1 = Clamp(o1 - c->mt1 * Vector3DotProduct(vr, c->t1), -lim, lim);
            c->jt2 = Clamp(o2 - c->mt2 * Vector3DotProduct(vr, c->t2), -lim, lim);
            apply(a, b, c->ra, c->rb, Vector3Add(Vector3Scale(c->t1, c->jt1 - o1), Vector3Scale(c->t2, c->jt2 - o2)));
        }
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

#define GATHER_BATCH 16          // bodies per job: below this many it all runs on one thread

typedef struct { PhysicsWorld *p; Solver *s; float dt; } GatherJob;

// Contacts of moving bodies [begin, end), with the step's motion in their bounds. Reads the
// world and writes only this thread's Gathered, so batches run on any thread.
static void gather_bodies(void *data, int begin, int end, int thread) {
    GatherJob *j = data;
    PhysicsWorld *physics = j->p;
    Gathered *t = &j->s->threads[thread];
    for (int i = begin; i < end; i++) {
        PBody *b = &physics->bodies[i];
        const PCollider *c = &physics->cols[b->col];
        j->s->first[i] = t->list.count;
        j->s->who[i] = thread;
        if (b->dynamic && !c->trigger) {
            Vector3 m = Vector3Scale(b->v, j->dt), g = { 2 * MARGIN, 2 * MARGIN, 2 * MARGIN };
            Vector3 mn = Vector3Subtract(Vector3Min(c->mn, Vector3Add(c->mn, m)), g);
            Vector3 mx = Vector3Add(Vector3Max(c->mx, Vector3Add(c->mx, m)), g);
            GatherCtx gc = { physics, t, i, MARGIN + Vector3Length(b->v) * j->dt, j->dt };
            bvh_query(physics, mn, mx, gather_visit, &gc);
            if (physics->terrain && (physics->terrain_layer & c->mask)) terrain_triangles(physics->terrain, mn, mx, gather_tri, &gc);
            if (physics->voxels && (physics->voxel_layer & c->mask)) voxel_triangles(physics->voxels, mn, mx, gather_tri, &gc);
        }
        j->s->n[i] = t->list.count - j->s->first[i];
    }
}

// Every moving body's contacts, gathered in parallel, then put in body order
static bool gather_all(PhysicsWorld *physics, Solver *s, float dt) {
    int threads = Jobs_ThreadCount();
    if (s->thread_count < threads) {
        Gathered *n = realloc(s->threads, (size_t)threads * sizeof *n);
        if (!n) return false;
        memset(n + s->thread_count, 0, (size_t)(threads - s->thread_count) * sizeof *n);
        s->threads = n;
        s->thread_count = threads;
    }
    if (s->body_cap < physics->body_count) {
        int cap = physics->body_count + 64;
        int *f = realloc(s->first, (size_t)cap * sizeof *f);
        if (f) s->first = f;
        int *n = realloc(s->n, (size_t)cap * sizeof *n);
        if (n) s->n = n;
        int *w = realloc(s->who, (size_t)cap * sizeof *w);
        if (w) s->who = w;
        if (!f || !n || !w) return false;
        s->body_cap = cap;
    }
    for (int i = 0; i < s->thread_count; i++) { s->threads[i].list.count = 0; s->threads[i].wake_count = 0; }
    GatherJob job = { physics, s, dt };
    Jobs_ParallelFor(physics->body_count, GATHER_BATCH, gather_bodies, &job);

    int total = 0;
    for (int i = 0; i < physics->body_count; i++) total += s->n[i];
    if (total > s->cap) {
        Contact *c = realloc(s->c, (size_t)total * sizeof *c);
        if (!c) return false;
        s->c = c;
        s->cap = total;
    }
    s->count = 0;
    for (int i = 0; i < physics->body_count; i++) {
        if (!s->n[i]) continue;
        memcpy(&s->c[s->count], &s->threads[s->who[i]].list.c[s->first[i]], (size_t)s->n[i] * sizeof(Contact));
        s->count += s->n[i];
    }
    for (int t = 0; t < s->thread_count; t++)
        for (int k = 0; k < s->threads[t].wake_count; k++) {
            CRigidBody *rb = physics->bodies[s->threads[t].wake[k]].rb;
            rb->sleeping = false;
            rb->sleep_time = 0;
        }
    return true;
}

// A body over streamed terrain that is not loaded stays where it is until the ground arrives
static bool body_waits(const PhysicsWorld *physics, const PBody *b) {
    return ground_pending(physics, b->x);
}

void Physics_Simulate(PhysicsWorld *physics, float dt) {
    if (dt <= 0) return;
    Physics_Sync(physics);
    if (!physics->solver) physics->solver = calloc(1, sizeof(Solver));
    Solver *s = physics->solver;
    if (!s) return;
    s->count = 0;
    joints_gather(physics);

    // Forces
    for (int i = 0; i < physics->body_count; i++) {
        PBody *b = &physics->bodies[i];
        if (!b->dynamic) continue;
        if (body_waits(physics, b)) { b->v = b->w = (Vector3){ 0 }; continue; }
        b->v = Vector3Add(b->v, Vector3Scale(physics->gravity, b->rb->gravity_scale * dt));
        b->v = Vector3Scale(b->v, 1 / (1 + fmaxf(b->rb->linear_damping, 0) * dt));
        b->w = Vector3Scale(b->w, 1 / (1 + fmaxf(b->rb->angular_damping, 0) * dt));
    }

    if (!gather_all(physics, s, dt)) return;
    physics->last_contacts = s->count;

    prepare(physics, s, dt);
    joints_prepare(physics, dt);
    solve(physics, s, dt);

    // Integrate (the joints then take the correction speed out again), sleep, write back
    for (int i = 0; i < physics->body_count; i++) {
        PBody *b = &physics->bodies[i];
        if (!b->dynamic || body_waits(physics, b)) continue;
        b->x = Vector3Add(b->x, Vector3Scale(b->v, dt));
        Quaternion wq = { b->w.x, b->w.y, b->w.z, 0 };
        Quaternion dq = QuaternionMultiply(wq, b->q);
        b->q = QuaternionNormalize((Quaternion){ b->q.x + 0.5f * dt * dq.x, b->q.y + 0.5f * dt * dq.y,
                                                 b->q.z + 0.5f * dt * dq.z, b->q.w + 0.5f * dt * dq.w });
    }
    joints_relax(physics, dt);
    joints_finish(physics, dt);
    for (int i = 0; i < physics->body_count; i++) {
        PBody *b = &physics->bodies[i];
        if (!b->dynamic || body_waits(physics, b)) continue;
        CRigidBody *rb = b->rb;
        if (Vector3LengthSqr(b->v) < SLEEP_SPEED2 && Vector3LengthSqr(b->w) < SLEEP_SPEED2) {
            rb->sleep_time += dt;
            if (rb->sleep_time >= SLEEP_AFTER) {
                rb->sleeping = true;
                b->v = b->w = (Vector3){ 0 };
            }
        } else {
            rb->sleep_time = 0;
        }
        rb->velocity = b->v;
        rb->angular_velocity = b->w;
        write_back(physics, b);
    }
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
    for (int i = 0; s && i < s->count; i++) {
        const Contact *c = &s->c[i];
        if (c->depth < -0.01f || c->a < 0 || c->a >= physics->body_count) continue;   // only near, not touching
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
