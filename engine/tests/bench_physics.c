// How steady and how fast rigid bodies are: stacks, piles, big levels, fast bodies, thin walls.
//   bench_physics [--threads N] [--only steady|bullets|piles|levels]
// Runs without a window. Each line says what was measured; times are per step of 1/60 s.
#include "engine/physics.h"
#include "engine/jobs.h"
#include "engine/scene.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DT (1.0f / 60)

typedef struct { World *w; PhysicsWorld *p; PhysicsIds ids; ComponentId tid; } Sim;

static double now_ms(void) {
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1000 + (double)t.tv_nsec / 1e6;
}

static Sim sim(void) {
    Sim s;
    s.w = World_Create();
    s.p = Physics_Create(s.w);
    s.ids = Physics_Register(s.w);
    s.tid = World_FindComponent(s.w, "Transform");
    return s;
}
static void done(Sim *s) { Physics_Destroy(s->p); World_Destroy(s->w); }

static CTransform *at(Sim *s, Entity e) { return World_Get(s->w, e, CTransform, s->tid); }
static CRigidBody *body(Sim *s, Entity e) { return World_Get(s->w, e, CRigidBody, s->ids.rigid_body); }

static Entity put(Sim *s, int shape, Vector3 pos, Vector3 size, float mass) {
    Entity e = Scene_Create(s->w, "e", ENTITY_NULL);
    at(s, e)->position = pos;
    CCollider *c = World_AddRaw(s->w, e, s->ids.collider);
    c->shape = shape;
    c->half_extents = size;
    c->radius = size.x;
    c->half_height = size.y;
    if (mass > 0) {
        CRigidBody *rb = World_AddRaw(s->w, e, s->ids.rigid_body);
        rb->mass = mass;
    }
    return e;
}
static Entity floor_box(Sim *s) { return put(s, PHYS_SHAPE_BOX, (Vector3){ 0, -0.5f, 0 }, (Vector3){ 200, 0.5f, 200 }, 0); }
static void step(Sim *s, int n) { for (int i = 0; i < n; i++) Physics_Simulate(s->p, DT); }

// How far bodies end up from where they started, and when all of them slept
static void settle(Sim *s, const char *name, Entity *e, const Vector3 *start, int n, int steps) {
    int slept = -1;
    for (int i = 0; i < steps; i++) {
        Physics_Simulate(s->p, DT);
        bool all = true;
        for (int k = 0; k < n && all; k++) all = body(s, e[k])->sleeping;
        if (all) { slept = i; break; }
    }
    float side = 0, drop = 0;
    for (int k = 0; k < n; k++) {
        Vector3 d = Vector3Subtract(at(s, e[k])->position, start[k]);
        side = fmaxf(side, sqrtf(d.x * d.x + d.z * d.z));
        drop = fmaxf(drop, fabsf(d.y));
    }
    char t[32];
    if (slept < 0) snprintf(t, sizeof t, "never in %.0f s", steps * DT);
    else snprintf(t, sizeof t, "after %.1f s", slept * DT);
    printf("%-34s slid %7.3f m, sank %6.3f m, asleep %s\n", name, side, drop, t);
}

static void stack(int n, float top_mass) {
    Sim s = sim();
    floor_box(&s);
    Entity e[64];
    Vector3 p[64];
    for (int i = 0; i < n; i++) {
        p[i] = (Vector3){ 0, 0.5f + (float)i, 0 };
        e[i] = put(&s, PHYS_SHAPE_BOX, p[i], (Vector3){ 0.5f, 0.5f, 0.5f }, i == n - 1 ? top_mass : 1);
    }
    Scene_UpdateTransforms(s.w);
    char name[64];
    snprintf(name, sizeof name, top_mass > 1 ? "stack of %d, %.0fx heavier on top" : "stack of %d boxes", n, top_mass);
    settle(&s, name, e, p, n, 1200);
    done(&s);
}

static void pyramid(int base) {
    Sim s = sim();
    floor_box(&s);
    static Entity e[1024];
    static Vector3 p[1024];
    int n = 0;
    for (int r = 0; r < base; r++)
        for (int i = 0; i < base - r; i++) {
            p[n] = (Vector3){ (float)i * 1.05f + (float)r * 0.525f, 0.5f + (float)r, 0 };
            e[n] = put(&s, PHYS_SHAPE_BOX, p[n], (Vector3){ 0.5f, 0.5f, 0.5f }, 1);
            n++;
        }
    Scene_UpdateTransforms(s.w);
    char name[64];
    snprintf(name, sizeof name, "pyramid of %d boxes", n);
    settle(&s, name, e, p, n, 1200);
    done(&s);
}

static void pile(int n, bool boxes) {
    Sim s = sim();
    floor_box(&s);
    Entity *e = malloc((size_t)n * sizeof *e);
    for (int i = 0; i < n; i++) {
        Vector3 p = { (float)(i % 10) * 1.1f + (float)(i % 7) * 0.02f, 1 + (float)(i / 100) * 1.2f, (float)(i / 10 % 10) * 1.1f + (float)(i % 3) * 0.03f };
        e[i] = put(&s, boxes ? PHYS_SHAPE_BOX : i % 3, p, (Vector3){ 0.45f, 0.45f, 0.45f }, 1);
    }
    Scene_UpdateTransforms(s.w);
    double sum = 0, worst = 0;
    int slept = -1;
    for (int i = 0; i < 600; i++) {
        double t = now_ms();
        Physics_Simulate(s.p, DT);
        t = now_ms() - t;
        if (i >= 60 && i < 360) sum += t;
        if (i > 0 && t > worst) worst = t;
        if (slept < 0 && Physics_GetStats(s.p).awake_bodies == 0) slept = i;
    }
    int under = 0;
    for (int i = 0; i < n; i++) under += at(&s, e[i])->position.y < 0;
    char t[32];
    if (slept < 0) snprintf(t, sizeof t, "%d awake after 10 s", Physics_GetStats(s.p).awake_bodies);
    else snprintf(t, sizeof t, "asleep after %.1f s", slept * DT);
    printf("pile of %4d %-9s %12s %6.2f ms average, %6.2f worst, %s, %d fell through\n", n, boxes ? "boxes" : "mixed", "", sum / 300, worst, t, under);
    free(e);
    done(&s);
}

// A wall of one quad on each side, 'thick' apart
static Vector3 wall_tris[12];
static bool wall_mesh(const char *path, const Vector3 **tris, int *count, void *user) {
    (void)path;
    float t = *(float *)user * 0.5f, h = 3;
    Vector3 q[8] = { { t, -h, -h }, { t, h, -h }, { t, h, h }, { t, -h, h }, { -t, -h, -h }, { -t, -h, h }, { -t, h, h }, { -t, h, -h } };
    int k = 0;
    for (int f = 0; f < 2; f++) {
        const int o[6] = { 0, 1, 2, 0, 2, 3 };
        for (int i = 0; i < 6; i++) wall_tris[k++] = q[f * 4 + o[i]];
    }
    *tris = wall_tris;
    *count = 4;
    return true;
}

static void bullets(bool mesh, float thick, float speed, int shape) {
    static const char *names[] = { "balls", "capsules", "boxes" };
    int through = 0, n = 64;
    for (int i = 0; i < n; i++) {
        Sim s = sim();
        Physics_SetGravity(s.p, (Vector3){ 0 });
        Entity w = put(&s, mesh ? PHYS_SHAPE_MESH : PHYS_SHAPE_BOX, (Vector3){ 0 }, (Vector3){ thick / 2, 3, 3 }, 0);
        if (mesh) { strcpy(World_Get(s.w, w, CCollider, s.ids.collider)->mesh, "wall"); Physics_SetMeshSource(s.p, wall_mesh, &thick); }
        Entity b = put(&s, shape, (Vector3){ -3 - speed * DT * (float)i / (float)n, 0.1f, 0.2f }, (Vector3){ 0.1f, 0.1f, 0.1f }, 1);
        at(&s, b)->rotation = QuaternionFromEuler((float)i, (float)i * 0.7f, 0);
        body(&s, b)->velocity = (Vector3){ speed, 0, 0 };
        Scene_UpdateTransforms(s.w);
        step(&s, 60);
        through += at(&s, b)->position.x > 0;
        done(&s);
    }
    printf("%-8s at %3.0f m/s, %4.2f m %s wall: %2d of %d went through\n", names[shape], speed, thick, mesh ? "mesh" : "box ", through, n);
}

// Slides a box or a ball over a floor of tiles: it should keep its line and lose speed only to friction
static void tiles(int shape) {
    Sim s = sim();
    for (int x = 0; x < 40; x++) for (int z = -2; z <= 2; z++) put(&s, PHYS_SHAPE_BOX, (Vector3){ (float)x, -0.5f, (float)z }, (Vector3){ 0.5f, 0.5f, 0.5f }, 0);
    Entity b = put(&s, shape, (Vector3){ 0, 0.3f, 0.13f }, (Vector3){ 0.3f, 0.3f, 0.3f }, 1);
    body(&s, b)->friction = 0;
    body(&s, b)->velocity = (Vector3){ 8, 0, 0 };
    Scene_UpdateTransforms(s.w);
    float high = 0, side = 0;
    for (int i = 0; i < 240; i++) {
        step(&s, 1);
        Vector3 p = at(&s, b)->position;
        if (p.x > 38) break;
        high = fmaxf(high, p.y - 0.3f);
        side = fmaxf(side, fabsf(p.z - 0.13f));
    }
    printf("%-34s hopped %.3f m, went %.3f m sideways, speed 8.0 -> %.2f\n", shape == PHYS_SHAPE_BOX ? "box sliding over tiles" : "ball sliding over tiles",
           high, side, body(&s, b)->velocity.x);
    done(&s);
}

// n still colliders, a few bodies; one still thing moves, one body comes and goes
static void level(int n, int bodies) {
    Sim s = sim();
    floor_box(&s);
    int side = (int)sqrtf((float)n);
    for (int i = 0; i < n; i++)
        put(&s, PHYS_SHAPE_BOX, (Vector3){ (float)(i % side) * 3 - (float)side, 0.5f, (float)(i / side) * 3 - (float)side }, (Vector3){ 0.5f, 0.5f, 0.5f }, 0);
    Entity door = put(&s, PHYS_SHAPE_BOX, (Vector3){ 1, 3, 1 }, (Vector3){ 1, 1, 0.1f }, 0);
    for (int i = 0; i < bodies; i++) put(&s, i % 3, (Vector3){ (float)(i % 20) * 1.5f, 4 + (float)(i / 20), 2 }, (Vector3){ 0.3f, 0.3f, 0.3f }, 1);
    Scene_UpdateTransforms(s.w);
    step(&s, 60);
    double t = now_ms();
    step(&s, 60);
    double plain = (now_ms() - t) / 60;
    double move = 0, spawn = 0;
    for (int i = 0; i < 60; i++) {
        at(&s, door)->position.y += 0.01f;
        Scene_UpdateTransforms(s.w);
        t = now_ms(); step(&s, 1); move += (now_ms() - t) / 60;
    }
    for (int i = 0; i < 60; i++) {
        Entity e = put(&s, PHYS_SHAPE_SPHERE, (Vector3){ 0, 8, 0 }, (Vector3){ 0.1f, 0.1f, 0.1f }, 1);
        Scene_UpdateTransforms(s.w);
        t = now_ms(); step(&s, 1); spawn += (now_ms() - t) / 60;
        Scene_DestroyTree(s.w, e);
    }
    t = now_ms();
    int hits = 0;
    for (int i = 0; i < 20000; i++) {
        PhysicsHit h;
        hits += Physics_Raycast(s.p, (Vector3){ (float)(i % 100), 2, (float)(i / 200) }, (Vector3){ 1, -0.05f, 0.3f }, 60, NULL, &h);
    }
    double rays = (now_ms() - t) / 20;
    printf("%6d still, %4d bodies: %6.2f ms a step, %6.2f with a door moving, %6.2f spawning one a step, %5.2f us a ray (%d hit)\n",
           n, bodies, plain, move, spawn, rays, hits);
    done(&s);
}

// Bodies dropped on hills
static void hills(int n) {
    Sim s = sim();
    Terrain *t = Terrain_Create(64, 1);
    for (int z = 0; z <= 64; z++)
        for (int x = 0; x <= 64; x++) Terrain_SetSample(t, x, z, 3 + 1.5f * sinf((float)x * 0.35f) * cosf((float)z * 0.3f) + 0.15f * (float)((x * 7 + z * 13) % 5));
    Physics_SetTerrain(s.p, t, PHYS_LAYER_DEFAULT);
    Entity *e = malloc((size_t)n * sizeof *e);
    for (int i = 0; i < n; i++)
        e[i] = put(&s, i % 3, (Vector3){ 8 + (float)(i % 20) * 2.4f, 8 + (float)(i / 400), 8 + (float)(i / 20 % 20) * 2.4f }, (Vector3){ 0.4f, 0.4f, 0.4f }, 1);
    Scene_UpdateTransforms(s.w);
    double t0 = now_ms();
    step(&s, 900);
    double ms = (now_ms() - t0) / 900;
    int under = 0;
    float speed = 0;
    for (int i = 0; i < n; i++) {
        Vector3 p = at(&s, e[i])->position;
        under += p.y < Terrain_HeightAt(t, p.x, p.z);
        speed += Vector3Length(body(&s, e[i])->velocity) / (float)n;
    }
    printf("%d on hills: %.2f ms a step, after 15 s %d awake, %d under the ground, average speed %.3f m/s\n", n, ms, Physics_GetStats(s.p).awake_bodies, under, speed);
    free(e);
    done(&s);
    Terrain_Free(t);
}

// n bodies asleep on terrain while a brush works on it, away from them
static void brush(int n) {
    Sim s = sim();
    Terrain *t = Terrain_Create(512, 1);
    Physics_SetTerrain(s.p, t, PHYS_LAYER_DEFAULT);
    for (int i = 0; i < n; i++)
        put(&s, i % 3, (Vector3){ 8 + (float)(i % 100) * 2.4f, 0.4f, 8 + (float)(i / 100) * 2.4f }, (Vector3){ 0.4f, 0.4f, 0.4f }, 1);
    Scene_UpdateTransforms(s.w);
    step(&s, 300);
    double t0 = now_ms();
    step(&s, 60);
    double rest = (now_ms() - t0) / 60, edit = 0;
    int asleep = n - Physics_GetStats(s.p).awake_bodies;
    for (int i = 0; i < 60; i++) {
        Terrain_SetSample(t, 500, 500, (float)i * 0.01f);
        t0 = now_ms(); step(&s, 1); edit += (now_ms() - t0) / 60;
    }
    printf("%d bodies on terrain, %d asleep: %.2f ms a step, %.2f while the terrain is edited elsewhere, then %d asleep\n", n, asleep, rest, edit, n - Physics_GetStats(s.p).awake_bodies);
    done(&s);
    Terrain_Free(t);
}

// A ball of 'mass' on a chain of 20 links of 1 kg, 0.4 m each, swinging
static void chain(float mass) {
    Sim s = sim();
    Entity last = ENTITY_NULL;
    for (int i = 0; i <= 20; i++) {
        Vector3 p = { 0.2f + 0.4f * (float)i, 0, 0 };
        Entity e = i < 20 ? put(&s, PHYS_SHAPE_BOX, p, (Vector3){ 0.2f, 0.06f, 0.06f }, 1)
                          : put(&s, PHYS_SHAPE_SPHERE, p, (Vector3){ 0.2f, 0, 0 }, mass);
        Entity j = Scene_Create(s.w, "j", ENTITY_NULL);
        at(&s, j)->position = (Vector3){ p.x - 0.2f, 0, 0 };
        CJoint *c = World_AddRaw(s.w, j, s.ids.joint);
        c->type = PHYS_JOINT_BALL;
        c->a = e;
        c->b = last;
        last = e;
    }
    Scene_UpdateTransforms(s.w);
    float longest = 0;
    for (int i = 0; i < 600; i++) { step(&s, 1); longest = fmaxf(longest, Vector3Length(at(&s, last)->position)); }
    printf("chain of 20 links, %3.0fx heavier end: %.1f %% longer at most, end at %.1f m/s after 10 s\n", mass, (longest / 8.2f - 1) * 100, Vector3Length(body(&s, last)->velocity));
    done(&s);
}

int main(int argc, char **argv) {
    int threads = 0;
    const char *only = NULL;
    for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], "--threads")) threads = atoi(argv[i + 1]);
    for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], "--only")) only = argv[i + 1];
    if (threads != 1) Jobs_Init(threads > 1 ? threads - 1 : 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!only || !strcmp(only, "steady")) {
        stack(5, 1); stack(10, 1); stack(20, 1); stack(40, 1);
        stack(3, 20); stack(5, 100);
        pyramid(10); pyramid(20);
        tiles(PHYS_SHAPE_BOX); tiles(PHYS_SHAPE_SPHERE);
        chain(1); chain(20); chain(100);
        hills(400);
        brush(5000);
    }
    if (!only || !strcmp(only, "bullets"))
        for (int shape = 0; shape < 3; shape++) {
            bullets(false, 0.05f, 60, shape); bullets(false, 0.05f, 300, shape);
            bullets(true, 0.1f, 5, shape); bullets(true, 0.05f, 60, shape);
        }
    if (!only || !strcmp(only, "piles")) { pile(500, true); pile(1000, false); pile(2000, false); }
    if (!only || !strcmp(only, "levels")) { level(1000, 200); level(100000, 200); }
    if (threads != 1) Jobs_Shutdown();
    return 0;
}
