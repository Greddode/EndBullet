// The kinematic character controller: collide and slide, steps, slopes and ground snapping.
#include "physics/physics_internal.h"
#include <math.h>

#define SLIDES       4        // collisions handled per move
#define DEPEN_ITERS  4
#define PROBE        0.05f    // extra distance looked down for ground

PhysicsCharacter PhysicsCharacter_Default(Vector3 feet) {
    PhysicsCharacter c = { 0 };
    c.radius = 0.35f;
    c.height = 1.8f;
    c.step_height = 0.35f;
    c.max_slope = 0.8f;
    c.skin = 0.02f;
    c.mask = PHYS_LAYER_ALL;
    c.self = ENTITY_NULL;
    c.position = feet;
    c.ground_normal = (Vector3){ 0, 1, 0 };
    return c;
}

static PShape capsule_at(const PhysicsCharacter *c, Vector3 feet, float height) {
    float r = c->radius;
    float top = fmaxf(height - r, r);
    PShape s = { 0 };
    s.type = PS_CAPSULE;
    s.r = r;
    s.a = (Vector3){ feet.x, feet.y + r, feet.z };
    s.b = (Vector3){ feet.x, feet.y + top, feet.z };
    return s;
}

PhysicsShape PhysicsCharacter_Shape(const PhysicsCharacter *c) {
    PShape s = capsule_at(c, c->position, c->height);
    return PhysicsShape_Capsule(s.a, s.b, s.r);
}

typedef struct {
    const PhysicsWorld *p;
    PhysicsCharacter   *c;
    PhysicsFilter       f;
    float               walk_cos;    // cos(max_slope)
} Mover;

static bool walkable(const Mover *m, Vector3 n) { return n.y >= m->walk_cos; }

// Pushes the capsule out of anything it has sunk into
static Vector3 depenetrate(const Mover *m, Vector3 feet) {
    for (int it = 0; it < DEPEN_ITERS; it++) {
        PShape s = capsule_at(m->c, feet, m->c->height);
        PContact cs[16];
        int n = query_contacts(m->p, &s, &m->f, 0.0f, cs, 16);
        if (n > 16) n = 16;
        Vector3 push = { 0 };
        bool any = false;
        for (int i = 0; i < n; i++) {
            if (cs[i].c.depth <= 1e-5f) continue;
            Vector3 d = Vector3Scale(cs[i].c.normal, cs[i].c.depth + m->c->skin * 0.5f);
            // Take the largest push along each axis, so two contacts the same way do not add up
            if (fabsf(d.x) > fabsf(push.x)) push.x = d.x;
            if (fabsf(d.y) > fabsf(push.y)) push.y = d.y;
            if (fabsf(d.z) > fabsf(push.z)) push.z = d.z;
            any = true;
        }
        if (!any) break;
        feet = Vector3Add(feet, push);
    }
    return feet;
}

// Moves the feet by motion, sliding along what it hits. horizontal: steep surfaces act as
// upright walls (so it cannot climb them). Records ground, ceiling and side hits.
static Vector3 slide(Mover *m, Vector3 feet, Vector3 motion, bool horizontal, uint32_t *flags,
                     PSweepHit *ground) {
    Vector3 first = motion;
    for (int i = 0; i < SLIDES; i++) {
        float len = Vector3Length(motion);
        if (len < 1e-6f) break;
        PShape s = capsule_at(m->c, feet, m->c->height);
        PSweepHit h;
        if (!query_sweep(m->p, &s, motion, &m->f, &h)) {
            feet = Vector3Add(feet, motion);
            break;
        }
        float go = fmaxf(h.h.distance - m->c->skin, 0.0f);
        Vector3 dir = Vector3Scale(motion, 1.0f / len);
        feet = Vector3Add(feet, Vector3Scale(dir, go));
        Vector3 n = h.h.normal;
        if (walkable(m, n)) {
            *flags |= PHYS_CHAR_BELOW;
            if (ground) *ground = h;
        } else if (n.y < -0.3f) {
            *flags |= PHYS_CHAR_ABOVE;
        } else {
            *flags |= PHYS_CHAR_SIDES;
        }
        if (horizontal && !walkable(m, n)) {      // a wall: slide along it, never up it
            n.y = 0;
            float l = Vector3Length(n);
            n = l > 1e-6f ? Vector3Scale(n, 1.0f / l) : Vector3Negate(dir);
        }
        Vector3 rest = Vector3Scale(dir, len - go);
        rest = Vector3Subtract(rest, Vector3Scale(n, Vector3DotProduct(rest, n)));
        if (Vector3DotProduct(rest, first) <= 0) break;     // would turn back: stop (corners)
        motion = rest;
    }
    return feet;
}

static float xz_dist2(Vector3 a, Vector3 b) {
    float dx = a.x - b.x, dz = a.z - b.z;
    return dx * dx + dz * dz;
}

// Looks straight down for walkable ground within dist; returns how far down it is
static bool find_ground(Mover *m, Vector3 feet, float dist, PSweepHit *hit) {
    PShape s = capsule_at(m->c, feet, m->c->height);
    if (!query_sweep(m->p, &s, (Vector3){ 0, -dist, 0 }, &m->f, hit)) return false;
    // Standing over an edge or a corner counts when one of the faces there is walkable
    Vector3 up, low;
    pshape_surface_normals(&hit->shape, hit->h.point, hit->h.normal, &up, &low);
    if (!walkable(m, up)) return false;
    hit->h.normal = up;
    return true;
}

// Over streamed terrain that is not in memory yet there is nothing to stand on or collide with: the
// character waits where it is, instead of falling through the world.
static bool ground_unknown(const PhysicsWorld *physics, Vector3 feet) {
    return physics->terrain && !Terrain_IsLoadedAt(physics->terrain, feet.x, feet.z);
}

uint32_t PhysicsCharacter_Move(const PhysicsWorld *physics, PhysicsCharacter *c, Vector3 d, float dt) {
    if (ground_unknown(physics, c->position)) {
        c->velocity = (Vector3){ 0 };
        c->flags = 0;
        return 0;
    }
    Mover m = { physics, c, { c->mask, c->self, 0 }, cosf(c->max_slope) };
    uint32_t flags = 0;
    bool was_grounded = c->grounded;
    Vector3 start = c->position;
    Vector3 feet = depenetrate(&m, c->position);
    start = feet;                  // being pushed out of something is not the character's own speed
    PSweepHit ground = { 0 };
    bool have_ground = false;

    if (d.y > 0) feet = slide(&m, feet, (Vector3){ 0, d.y, 0 }, false, &flags, NULL);

    Vector3 h = { d.x, 0, d.z };
    if (Vector3LengthSqr(h) > 1e-12f) {
        uint32_t f_plain = 0;
        Vector3 plain = slide(&m, feet, h, true, &f_plain, NULL);
        Vector3 best = plain;
        uint32_t best_flags = f_plain;
        // Blocked on the ground: try stepping up, across and back down
        if (was_grounded && c->step_height > 0 && (f_plain & PHYS_CHAR_SIDES)) {
            uint32_t f_step = 0;
            Vector3 up = slide(&m, feet, (Vector3){ 0, c->step_height, 0 }, false, &f_step, NULL);
            float rise = up.y - feet.y;
            Vector3 across = slide(&m, up, h, true, &f_step, NULL);
            PSweepHit g;
            if (xz_dist2(across, feet) > xz_dist2(plain, feet) + 1e-8f &&
                find_ground(&m, across, rise + c->skin + PROBE, &g)) {
                across.y -= fmaxf(g.h.distance - c->skin, 0.0f);
                best = across;
                best_flags = (f_step & ~PHYS_CHAR_ABOVE) | PHYS_CHAR_BELOW;
                ground = g;
                have_ground = true;
            }
        }
        feet = best;
        flags |= best_flags & ~PHYS_CHAR_BELOW;
        if (best_flags & PHYS_CHAR_BELOW) flags |= PHYS_CHAR_BELOW;
    }

    if (d.y < 0) {
        uint32_t fv = 0;
        PSweepHit g = { 0 };
        feet = slide(&m, feet, (Vector3){ 0, d.y, 0 }, false, &fv, &g);
        flags |= fv;
        if (fv & PHYS_CHAR_BELOW) { ground = g; have_ground = true; }
    }

    // Stay on the ground: look for it just below, and further when walking down slopes and stairs
    if (d.y <= 0) {
        PSweepHit g;
        float reach = c->skin + PROBE + (was_grounded ? c->step_height : 0.0f);
        if (find_ground(&m, feet, reach, &g)) {
            feet.y -= fmaxf(g.h.distance - c->skin, 0.0f);
            ground = g;
            have_ground = true;
            flags |= PHYS_CHAR_BELOW;
        }
    }

    c->grounded = have_ground && (flags & PHYS_CHAR_BELOW) && d.y <= 0;
    if (c->grounded) {
        c->ground_normal = ground.h.normal;
        c->ground_entity = ground.h.entity;
        c->on_terrain = ground.h.terrain;
    } else {
        c->ground_normal = (Vector3){ 0, 1, 0 };
        c->ground_entity = ENTITY_NULL;
        c->on_terrain = false;
        flags &= ~PHYS_CHAR_BELOW;
    }
    c->position = feet;
    c->velocity = dt > 0 ? Vector3Scale(Vector3Subtract(feet, start), 1.0f / dt) : (Vector3){ 0 };
    c->flags = flags;
    return flags;
}

uint32_t PhysicsCharacter_Update(const PhysicsWorld *physics, PhysicsCharacter *c, Vector3 walk_velocity,
                                 float gravity, float dt) {
    if (ground_unknown(physics, c->position)) { c->vertical_speed = 0; return PhysicsCharacter_Move(physics, c, (Vector3){ 0 }, dt); }
    if (c->grounded && c->vertical_speed < 0) c->vertical_speed = 0;
    if (!c->grounded || c->vertical_speed > 0) c->vertical_speed -= gravity * dt;
    Vector3 d = { walk_velocity.x * dt, c->vertical_speed * dt, walk_velocity.z * dt };
    uint32_t f = PhysicsCharacter_Move(physics, c, d, dt);
    if (c->grounded && c->vertical_speed < 0) c->vertical_speed = 0;
    if ((f & PHYS_CHAR_ABOVE) && c->vertical_speed > 0) c->vertical_speed = 0;
    return f;
}

bool PhysicsCharacter_Fits(const PhysicsWorld *physics, const PhysicsCharacter *c, Vector3 feet, float height) {
    PhysicsFilter f = { c->mask, c->self, 0 };
    PShape s = capsule_at(c, feet, height);
    PContact cs[8];
    int n = query_contacts(physics, &s, &f, 0.0f, cs, 8);
    for (int i = 0; i < n && i < 8; i++)
        if (cs[i].c.depth > 1e-4f) return false;
    return n <= 8;
}
