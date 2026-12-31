// Bodies asleep on terrain or voxel ground wake when that ground changes: dug, raised, a hole cut or
// closed, an edit undone, the ground swapped for another or moved.
//
// When a body falls asleep, the ground's triangles around it are summed up in one number. The
// ground gives every change a new stamp, so nothing is looked at while it stays as it is; when it
// did change, only bodies over a changed piece (a region, a chunk) sum theirs up again, and only
// those that get another number wake. It makes no difference who changed the ground, or how.
//
// Ground that is unloaded is not gone: whoever sleeps there sleeps on, and is looked at when it is
// back. (Awake, it would only hold still, see ground_pending.)
#include "physics/physics_internal.h"
#include "world/terrain_internal.h"
#include "world/chunkmap_internal.h"
#include <math.h>
#include <string.h>
#include <raymath.h>

#define AROUND 0.05f      // how far around a body its ground counts

typedef struct { uint32_t sum; } Sum;

// The triangles may come in another order (chunks are looked up one by one): each is mixed by itself, then added
static bool sum_tri(const PShape *t, void *user) {
    float f[9] = { t->a.x, t->a.y, t->a.z, t->b.x, t->b.y, t->b.z, t->c.x, t->c.y, t->c.z };
    uint32_t h = 2166136261u;
    for (int i = 0; i < 9; i++) {
        uint32_t u;
        float v = f[i] + 0.0f;                          // (-0 and 0 are the same place)
        memcpy(&u, &v, sizeof u);
        h = (h ^ u) * 16777619u;
        h ^= h >> 15;
    }
    ((Sum *)user)->sum += h | 1u;
    return true;
}

// One of the two grounds, as a body with this mask finds it in the box: the newest stamp (0: none), and
// whether all of it is loaded
static bool ground_stamp(const PhysicsWorld *physics, int which, uint32_t mask, Vector3 mn, Vector3 mx, uint32_t *stamp) {
    unsigned s = 0;
    bool loaded = true;
    if (which == GROUND_TERRAIN && physics->terrain && (physics->terrain_layer & mask)) loaded = terrain_stamp(physics->terrain, mn.x, mn.z, mx.x, mx.z, &s);
    if (which == GROUND_VOXELS && physics->voxels && (physics->voxel_layer & mask)) loaded = voxel_stamp(physics->voxels, mn, mx, &s);
    *stamp = s;
    return loaded;
}

static uint32_t ground_sum(const PhysicsWorld *physics, int which, uint32_t mask, Vector3 mn, Vector3 mx) {
    Sum s = { 0 };
    if (which == GROUND_TERRAIN && physics->terrain && (physics->terrain_layer & mask)) terrain_triangles(physics->terrain, mn, mx, sum_tri, &s);
    if (which == GROUND_VOXELS && physics->voxels && (physics->voxel_layer & mask)) voxel_triangles(physics->voxels, mn, mx, sum_tri, &s);
    return s.sum;
}

static void remember(const PhysicsWorld *physics, PSlot *s, int which, uint32_t mask) {
    ground_stamp(physics, which, mask, s->ground_mn, s->ground_mx, &s->ground[which].stamp);
    s->ground[which].sum = ground_sum(physics, which, mask, s->ground_mn, s->ground_mx);
    s->ground[which].known = true;
}

static void set_place(const PhysicsWorld *physics, PSlot *s, const PBody *b) {
    const PCollider *c = &physics->cols[b->col];
    Vector3 around = { AROUND, AROUND, AROUND };
    s->ground_mn = Vector3Subtract(c->mn, around);
    s->ground_mx = Vector3Add(c->mx, around);
    s->rest_x = b->x;
}

// (At the edge of what is loaded, the rest counts as a change once it is there)
void ground_remember(PhysicsWorld *physics, const PBody *b) {
    PSlot *s = &physics->slots[b->slot];
    set_place(physics, s, b);
    for (int k = 0; k < GROUNDS; k++) remember(physics, s, k, physics->cols[b->col].mask);
}

void ground_forget(PSlot *s) {
    for (int k = 0; k < GROUNDS; k++) s->ground[k].known = false;
}

void ground_wake(PhysicsWorld *physics) {
    if (physics->asleep == 0) return;                   // (whoever falls asleep later remembers what is there then)
    const ChunkMap *map = physics->voxels;
    uint32_t now[GROUNDS] = { [GROUND_TERRAIN] = terrain_last_version(), [GROUND_VOXELS] = Chunk_LastGround() };
    bool all = physics->ground_other || (map && memcmp(&map->xf, &physics->ground_xf, sizeof map->xf) != 0);
    if (!all && !physics->ground_missed && memcmp(now, physics->ground_stamp, sizeof now) == 0) return;
    if (map) physics->ground_xf = map->xf;
    memcpy(physics->ground_stamp, now, sizeof now);
    physics->ground_other = physics->ground_missed = false;
    for (int i = 0; i < physics->body_count; i++) {
        PBody *b = &physics->bodies[i];
        if (!b->rb->sleeping || b->inv_mass <= 0) continue;
        PSlot *s = &physics->slots[b->slot];
        uint32_t mask = physics->cols[b->col].mask;
        bool wake = false;
        if (!s->ground[0].known && !s->ground[1].known) set_place(physics, s, b);
        for (int k = 0; k < GROUNDS && !wake; k++) {
            uint32_t stamp;
            bool loaded = ground_stamp(physics, k, mask, s->ground_mn, s->ground_mx, &stamp);
            if (!s->ground[k].known) {                  // put to sleep by the game, or loaded asleep
                if (loaded) remember(physics, s, k, mask);
                else physics->ground_missed = true;
            } else if (!loaded) {
                if (all) s->ground[k].stamp = 0;        // to be looked at when it is back
            } else if (all || stamp != s->ground[k].stamp) {
                wake = ground_sum(physics, k, mask, s->ground_mn, s->ground_mx) != s->ground[k].sum;
                s->ground[k].stamp = stamp;
            }
        }
        if (wake) body_wake(physics, b);
    }
}
