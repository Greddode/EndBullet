// Particles (particles.h): the component, simulation and drawing.
#include "engine/profiler.h"
#include "engine/particles.h"
#include "engine/scene.h"
#include "engine/lighting.h"
#include "engine/terrain.h"
#include "assets/material_cache.h"
#include <raymath.h>
#include <rlgl.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char *const shape_names[] = { "Point", "Sphere", "Box" };
static const char *const blend_names[] = { "Alpha", "Additive" };

static const FieldInfo fields[] = {
    REFLECT_FIELD(CParticles, emitting, FIELD_BOOL),
    REFLECT_FIELD(CParticles, rate, FIELD_F32, .min = 0, .max = 2000, .step = 0.5f, .tooltip = "Particles per second"),
    REFLECT_FIELD(CParticles, max, FIELD_I32, .min = 1, .max = PARTICLES_MAX, .tooltip = "Alive at once"),
    REFLECT_FIELD(CParticles, burst, FIELD_I32, .min = 0, .max = PARTICLES_MAX, .tooltip = "Spawned at once when it starts"),
    REFLECT_FIELD(CParticles, duration, FIELD_F32, .min = 0, .max = 600, .step = 0.1f, .tooltip = "Seconds it emits for (0: for ever)"),
    REFLECT_FIELD(CParticles, loop, FIELD_BOOL, .tooltip = "Start again when the duration is over"),
    REFLECT_FIELD(CParticles, prewarm, FIELD_BOOL, .tooltip = "Start as if it had been running a while"),
    REFLECT_FIELD(CParticles, world_space, FIELD_BOOL, .tooltip = "Particles stay where they were born when the entity moves"),
    REFLECT_FIELD(CParticles, shape, FIELD_ENUM, .enum_names = shape_names, .enum_count = 3, .tooltip = "Where they are born"),
    REFLECT_FIELD(CParticles, shape_size, FIELD_VEC3, .step = 0.05f, .visible_if = "shape!=Point",
                  .tooltip = "Box: width, height, depth. Sphere: x is the radius"),
    REFLECT_FIELD(CParticles, direction, FIELD_VEC3, .step = 0.05f, .tooltip = "The way they move, in the entity's space"),
    REFLECT_FIELD(CParticles, speed, FIELD_F32, .min = 0, .max = 200, .step = 0.05f, .tooltip = "Metres per second"),
    REFLECT_FIELD(CParticles, spread, FIELD_F32, .min = 0, .max = 180, .step = 0.5f, .tooltip = "Degrees off the direction, at random"),
    REFLECT_FIELD(CParticles, gravity, FIELD_F32, .min = -5, .max = 5, .step = 0.01f, .tooltip = "1: falls like a stone. Negative: rises"),
    REFLECT_FIELD(CParticles, drag, FIELD_F32, .min = 0, .max = 20, .step = 0.01f, .tooltip = "How fast they slow down"),
    REFLECT_FIELD(CParticles, life_min, FIELD_F32, .min = 0.01f, .max = 120, .step = 0.05f, .tooltip = "Seconds"),
    REFLECT_FIELD(CParticles, life_max, FIELD_F32, .min = 0.01f, .max = 120, .step = 0.05f, .tooltip = "Seconds"),
    REFLECT_FIELD(CParticles, size_start, FIELD_F32, .min = 0, .max = 100, .step = 0.01f, .tooltip = "Metres"),
    REFLECT_FIELD(CParticles, size_end, FIELD_F32, .min = 0, .max = 100, .step = 0.01f, .tooltip = "Metres"),
    REFLECT_FIELD(CParticles, spin, FIELD_F32, .min = 0, .max = 1000, .step = 1, .tooltip = "Degrees per second, at random up to this either way"),
    REFLECT_FIELD(CParticles, color_start, FIELD_COLOR),
    REFLECT_FIELD(CParticles, color_end, FIELD_COLOR),
    REFLECT_FIELD(CParticles, fade_in, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider", .tooltip = "Part of the life to fade in over"),
    REFLECT_FIELD(CParticles, fade_out, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .drawer = "slider", .tooltip = "Part of the life to fade out over"),
    REFLECT_FIELD(CParticles, texture, FIELD_ASSET, .tooltip = "A picture (empty: a soft round dot)"),
    REFLECT_FIELD(CParticles, blend, FIELD_ENUM, .enum_names = blend_names, .enum_count = 2,
                  .tooltip = "Alpha: smoke, dust, fog. Additive: fire, sparks, magic"),
    REFLECT_FIELD(CParticles, lit, FIELD_BOOL, .tooltip = "Darker when the scene's sun and sky are darker"),
    REFLECT_FIELD(CParticles, fogged, FIELD_BOOL, .tooltip = "The scene's distance fog covers them (a PostFx's fog)"),
};

static const CParticles defaults = {
    .emitting = true, .rate = 20, .max = 500, .loop = true, .shape = PARTICLE_SHAPE_POINT, .shape_size = { 1, 1, 1 },
    .direction = { 0, 1, 0 }, .speed = 2, .spread = 20, .gravity = 0, .drag = 0, .life_min = 1.5f, .life_max = 2.5f,
    .size_start = 0.3f, .size_end = 0.6f, .color_start = { 255, 255, 255, 220 }, .color_end = { 200, 200, 200, 0 },
    .fade_in = 0.1f, .fade_out = 0.3f, .blend = PARTICLE_BLEND_ALPHA, .lit = true, .fogged = true,
};

const TypeInfo CParticlesType = REFLECT_NAMED_TYPE(CParticles, "Particles", fields, &defaults,
                                                   .tooltip = "Makes particles: smoke, sparks, dust, fog");

CParticles Particles_FogPreset(void) {
    CParticles p = defaults;
    p.rate = 6; p.max = 300; p.prewarm = true; p.world_space = true;
    p.shape = PARTICLE_SHAPE_BOX; p.shape_size = (Vector3){ 40, 4, 40 };
    p.direction = (Vector3){ 1, 0, 0 }; p.speed = 0.3f; p.spread = 180;
    p.life_min = 14; p.life_max = 20; p.size_start = 8; p.size_end = 12; p.spin = 6;
    p.color_start = (Color){ 235, 238, 245, 60 }; p.color_end = (Color){ 235, 238, 245, 60 };
    p.fade_in = 0.3f; p.fade_out = 0.4f;
    return p;
}

// ---------- Emitters ----------

typedef struct { Vector3 pos, vel; float age, life, rot, spin; } Particle;

typedef struct {
    const World *world;
    Entity   e;
    bool     seen, started;
    float    time, carry;     // seconds emitting; part of a particle owed
    uint32_t rng;
    Particle *p;
    int      n, cap;
} Emitter;

static Emitter *ems;
static int      em_n, em_cap;
static Texture2D dot;

static float rnd(uint32_t *s) {                     // xorshift: 0..1
    *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5;
    return (float)(*s >> 8) / 16777216.0f;
}
static float rnd2(uint32_t *s) { return rnd(s) * 2.0f - 1.0f; }

static Emitter *find(const World *world, Entity entity) {
    for (int i = 0; i < em_n; i++) if (ems[i].world == world && ems[i].e == entity) return &ems[i];
    return NULL;
}

static Emitter *add(const World *world, Entity entity) {
    if (em_n == em_cap) {
        int cap = em_cap ? em_cap * 2 : 16;
        Emitter *grown = realloc(ems, sizeof *ems * (size_t)cap);
        if (!grown) return NULL;
        ems = grown; em_cap = cap;
    }
    Emitter *m = &ems[em_n++];
    memset(m, 0, sizeof *m);
    m->world = world; m->e = entity;
    m->rng = 0x9E3779B9u ^ (entity * 2654435761u);
    if (!m->rng) m->rng = 1;
    return m;
}

static void drop(int i) {
    free(ems[i].p);
    ems[i] = ems[--em_n];
}

// A direction up to 'spread' degrees off d
static Vector3 cone(Vector3 d, float spread, uint32_t *s) {
    if (Vector3LengthSqr(d) < 1e-8f) d = (Vector3){ 0, 1, 0 };
    d = Vector3Normalize(d);
    float a = spread * DEG2RAD;
    float cz = 1.0f - rnd(s) * (1.0f - cosf(a)), sz = sqrtf(fmaxf(0.0f, 1.0f - cz * cz)), phi = rnd(s) * 2.0f * PI;
    Vector3 u = fabsf(d.y) < 0.99f ? Vector3Normalize(Vector3CrossProduct(d, (Vector3){ 0, 1, 0 }))
                                   : Vector3Normalize(Vector3CrossProduct(d, (Vector3){ 1, 0, 0 }));
    Vector3 v = Vector3CrossProduct(d, u);
    return Vector3Add(Vector3Scale(d, cz), Vector3Add(Vector3Scale(u, sz * cosf(phi)), Vector3Scale(v, sz * sinf(phi))));
}

static void spawn(Emitter *m, const CParticles *c, Matrix world) {
    int max = c->max < 1 ? 1 : c->max > PARTICLES_MAX ? PARTICLES_MAX : c->max;
    if (m->n >= max) return;
    if (m->n == m->cap) {
        int cap = m->cap ? m->cap * 2 : 64;
        if (cap > PARTICLES_MAX) cap = PARTICLES_MAX;
        Particle *grown = realloc(m->p, sizeof *m->p * (size_t)cap);
        if (!grown) return;
        m->p = grown; m->cap = cap;
    }
    uint32_t *s = &m->rng;
    Particle *p = &m->p[m->n++];
    Vector3 pos = { 0 };
    if (c->shape == PARTICLE_SHAPE_BOX)
        pos = (Vector3){ rnd2(s) * c->shape_size.x * 0.5f, rnd2(s) * c->shape_size.y * 0.5f, rnd2(s) * c->shape_size.z * 0.5f };
    else if (c->shape == PARTICLE_SHAPE_SPHERE)
        pos = Vector3Scale(cone((Vector3){ 0, 1, 0 }, 180, s), c->shape_size.x * cbrtf(rnd(s)));
    Vector3 vel = Vector3Scale(cone(c->direction, c->spread, s), c->speed);
    if (c->world_space) {
        pos = Vector3Transform(pos, world);
        Matrix r = world;
        r.m12 = r.m13 = r.m14 = 0;
        vel = Vector3Transform(vel, r);
    }
    float lo = fmaxf(0.01f, fminf(c->life_min, c->life_max)), hi = fmaxf(lo, fmaxf(c->life_min, c->life_max));
    *p = (Particle){ pos, vel, 0, lo + (hi - lo) * rnd(s), rnd(s) * 360.0f, rnd2(s) * c->spin };
}

static void step(Emitter *m, const CParticles *c, Matrix world, float dt) {
    if (!m->started) {
        m->started = true;
        for (int i = 0; i < c->burst; i++) spawn(m, c, world);
    }
    for (int i = 0; i < m->n;) {                    // move, and drop the dead
        Particle *p = &m->p[i];
        p->age += dt;
        if (p->age >= p->life) { m->p[i] = m->p[--m->n]; continue; }
        p->vel.y -= 9.81f * c->gravity * dt;
        p->vel = Vector3Scale(p->vel, 1.0f / (1.0f + c->drag * dt));
        p->pos = Vector3Add(p->pos, Vector3Scale(p->vel, dt));
        p->rot += p->spin * dt;
        i++;
    }
    if (!c->emitting) return;
    m->time += dt;
    if (c->duration > 0 && m->time > c->duration) {
        if (!c->loop) return;
        m->time = 0;
        for (int i = 0; i < c->burst; i++) spawn(m, c, world);
    }
    m->carry += c->rate * dt;
    int count = (int)m->carry;
    m->carry -= (float)count;
    if (count > PARTICLES_MAX) count = PARTICLES_MAX;
    for (int i = 0; i < count; i++) spawn(m, c, world);
}

static void update_all(World *w, float dt) {
    if (!w || dt <= 0) return;
    if (dt > 0.25f) dt = 0.25f;                     // after a hitch: no huge jumps
    ComponentId pid = World_FindComponent(w, "Particles"), wid = World_FindComponent(w, "WorldTransform");
    for (int i = 0; i < em_n; i++) if (ems[i].world == w) ems[i].seen = false;
    if (pid != COMPONENT_NONE && wid != COMPONENT_NONE) {
        ComponentId ids[] = { pid, wid };
        for (Query q = World_Query(w, ids, 2); Query_Next(&q);) {
            const CParticles *c = q.data[0];
            Matrix world = ((const CWorldTransform *)q.data[1])->matrix;
            Emitter *m = find(w, q.entity);
            bool fresh = !m;
            if (fresh && !(m = add(w, q.entity))) continue;
            m->seen = true;
            if (fresh && c->prewarm)
                for (float t = 0; t < fmaxf(c->life_min, c->life_max); t += 0.1f) step(m, c, world, 0.1f);
            step(m, c, world, dt);
        }
    }
    for (int i = em_n - 1; i >= 0; i--) if (ems[i].world == w && !ems[i].seen) drop(i);
}

void Particles_Update(World *w, float dt) {
    PROFILE_ZONE(z, "Particles");
    Profiler_Begin(z);
    update_all(w, dt);
    Profiler_End(z);
}

void Particles_Restart(const World *world, Entity entity) {
    for (int i = 0; i < em_n; i++) if (ems[i].world == world && ems[i].e == entity) { drop(i); return; }
}

int Particles_Alive(const World *world, Entity entity) {
    Emitter *m = find(world, entity);
    return m ? m->n : 0;
}

void Particles_Clear(void) {
    while (em_n) drop(em_n - 1);
}

void Particles_Unload(void) {
    Particles_Clear();
    free(ems);
    ems = NULL; em_cap = 0;
    if (dot.id) UnloadTexture(dot);
    dot = (Texture2D){ 0 };
}

// ---------- Drawing ----------

static Texture2D soft_dot(void) {
    if (dot.id) return dot;
    enum { N = 64 };
    Image img = GenImageColor(N, N, (Color){ 255, 255, 255, 0 });
    Color *px = img.data;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float dx = (x + 0.5f) / N * 2 - 1, dy = (y + 0.5f) / N * 2 - 1;
            float d = fminf(1.0f, sqrtf(dx * dx + dy * dy)), a = (1.0f - d) * (1.0f - d) * (3.0f - 2.0f * (1.0f - d));
            px[y * N + x].a = (unsigned char)(fminf(1.0f, a) * 255.0f);
        }
    dot = LoadTextureFromImage(img);
    UnloadImage(img);
    if (dot.id) GenTextureMipmaps(&dot), SetTextureFilter(dot, TEXTURE_FILTER_TRILINEAR);
    return dot;
}

static unsigned char mix(unsigned char a, unsigned char b, float t) { return (unsigned char)(a + (b - a) * t + 0.5f); }

typedef struct { const Emitter *m; float dist; } Order;
typedef struct { int i; float dist; } Back;

static int far_first(const void *a, const void *b) {
    float x = ((const Order *)a)->dist, y = ((const Order *)b)->dist;
    return (x < y) - (x > y);
}
static int far_first_p(const void *a, const void *b) {
    float x = ((const Back *)a)->dist, y = ((const Back *)b)->dist;
    return (x < y) - (x > y);
}

// The scene's light on a lit particle: the sky plus some of the sun, 0..1
static Vector3 light_now(void) {
    const CLight *sun = NULL;
    if (!Lighting_Sun(NULL, &sun, NULL) || !sun) return (Vector3){ 1, 1, 1 };
    float ka = sun->ambient_intensity, ks = sun->intensity * 0.5f;
    Vector3 l = { sun->ambient.r / 255.0f * ka + sun->color.r / 255.0f * ks, sun->ambient.g / 255.0f * ka + sun->color.g / 255.0f * ks,
                  sun->ambient.b / 255.0f * ka + sun->color.b / 255.0f * ks };
    return (Vector3){ fminf(l.x, 1), fminf(l.y, 1), fminf(l.z, 1) };
}

// The scene's fog on a particle at distance d: how much of the fog colour replaces its own
static struct { bool on; Vector3 color; float density, start; } pfog;

static float fog_factor(float d) {
    if (!pfog.on) return 0;
    float f = 1.0f - expf(-pfog.density * fmaxf(d - pfog.start, 0));
    return f < 0 ? 0 : f > 1 ? 1 : f;
}

static void draw_one(const Emitter *m, const CParticles *c, Matrix world, Camera3D cam, Texture2D tex, Vector3 light) {
    Back *back = malloc(sizeof *back * (size_t)(m->n ? m->n : 1));
    if (!back) return;
    for (int i = 0; i < m->n; i++) {
        Vector3 p = c->world_space ? m->p[i].pos : Vector3Transform(m->p[i].pos, world);
        back[i] = (Back){ i, Vector3DistanceSqr(p, cam.position) };
    }
    if (c->blend == PARTICLE_BLEND_ALPHA) qsort(back, (size_t)m->n, sizeof *back, far_first_p);
    Rectangle rec = { 0, 0, (float)tex.width, (float)tex.height };
    Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));   // the camera's own up: quads face it
    Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, cam.up));
    Vector3 up = Vector3CrossProduct(right, fwd);
    for (int k = 0; k < m->n; k++) {
        const Particle *p = &m->p[back[k].i];
        float t = p->age / p->life;
        float fade = 1.0f;
        if (c->fade_in > 0 && t < c->fade_in) fade = t / c->fade_in;
        if (c->fade_out > 0 && t > 1.0f - c->fade_out) fade = fminf(fade, (1.0f - t) / c->fade_out);
        Color col = { mix(c->color_start.r, c->color_end.r, t), mix(c->color_start.g, c->color_end.g, t),
                      mix(c->color_start.b, c->color_end.b, t), mix(c->color_start.a, c->color_end.a, t) };
        col.a = (unsigned char)(col.a * fade);
        if (c->lit) { col.r = (unsigned char)(col.r * light.x); col.g = (unsigned char)(col.g * light.y); col.b = (unsigned char)(col.b * light.z); }
        if (c->blend == PARTICLE_BLEND_ADDITIVE) {   // additive has no alpha: fade the colour instead
            float a = col.a / 255.0f;
            col = (Color){ (unsigned char)(col.r * a), (unsigned char)(col.g * a), (unsigned char)(col.b * a), 255 };
        }
        float size = c->size_start + (c->size_end - c->size_start) * t;
        Vector3 pos = c->world_space ? p->pos : Vector3Transform(p->pos, world);
        float f = c->fogged ? fog_factor(sqrtf(back[k].dist)) : 0.0f;
        if (f > 0) {
            if (c->blend == PARTICLE_BLEND_ADDITIVE) {      // light fades into the haze: nothing left to add
                col.r = (unsigned char)(col.r * (1 - f)); col.g = (unsigned char)(col.g * (1 - f)); col.b = (unsigned char)(col.b * (1 - f));
            } else {
                col.r = (unsigned char)(col.r + (pfog.color.x * 255.0f - col.r) * f);
                col.g = (unsigned char)(col.g + (pfog.color.y * 255.0f - col.g) * f);
                col.b = (unsigned char)(col.b + (pfog.color.z * 255.0f - col.b) * f);
            }
        }
        DrawBillboardPro(cam, tex, rec, pos, up, (Vector2){ size, size }, (Vector2){ size * 0.5f, size * 0.5f }, p->rot, col);
    }
    free(back);
}

static void draw_all(const World *world, Camera3D cam, const char *root) {
    ComponentId pid = world ? World_FindComponent(world, "Particles") : COMPONENT_NONE;
    ComponentId wid = world ? World_FindComponent(world, "WorldTransform") : COMPONENT_NONE;
    if (pid == COMPONENT_NONE || wid == COMPONENT_NONE) return;
    int n = 0;
    for (int i = 0; i < em_n; i++) n += ems[i].world == world && ems[i].n > 0;
    if (!n) return;
    Order *order = malloc(sizeof *order * (size_t)n);
    if (!order) return;
    n = 0;
    for (int i = 0; i < em_n; i++) {
        if (ems[i].world != world || !ems[i].n) continue;
        const CWorldTransform *wt = World_GetRaw(world, ems[i].e, wid);
        Vector3 at = wt ? (Vector3){ wt->matrix.m12, wt->matrix.m13, wt->matrix.m14 } : cam.position;
        order[n++] = (Order){ &ems[i], Vector3DistanceSqr(at, cam.position) };
    }
    qsort(order, (size_t)n, sizeof *order, far_first);
    Vector3 light = light_now();
    pfog.on = false;
    {   // the same fog terrain and models get
        Vector3 fc; float fd;
        Terrain_GetFog(&fc, &fd);
        pfog.on = fd > 0; pfog.color = fc; pfog.density = fd; pfog.start = Terrain_FogStart();
    }
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    for (int i = 0; i < n; i++) {
        const Emitter *m = order[i].m;
        const CParticles *c = World_GetRaw(world, m->e, pid);
        const CWorldTransform *wt = World_GetRaw(world, m->e, wid);
        if (!c || !wt) continue;
        Texture2D tex = c->texture[0] ? MatCache_Texture(root, c->texture) : (Texture2D){ 0 };
        if (!tex.id) tex = soft_dot();
        if (!tex.id) continue;
        BeginBlendMode(c->blend == PARTICLE_BLEND_ADDITIVE ? BLEND_ADDITIVE : BLEND_ALPHA);
        draw_one(m, c, wt->matrix, cam, tex, light);
        EndBlendMode();
    }
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
    free(order);
}

void Particles_Draw(const World *world, Camera3D cam, const char *root) {
    PROFILE_ZONE(z, "Particles");
    Profiler_Begin(z);
    draw_all(world, cam, root);
    Profiler_End(z);
}
