// 2D physics (physics2d.h): movement one axis at a time, so a body slides along walls and
// never snags between two tiles in a row.
#include "engine/physics2d.h"
#include "engine/network.h"
#include "engine/profiler.h"
#include "engine/scene.h"
#include "engine/tilemap.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char *const body_names[] = { "Dynamic", "Kinematic" };
static const char *const shape_names[] = { "Box", "Circle" };

static const FieldInfo body_fields[] = {
    REFLECT_FIELD(CBody2D, type, FIELD_ENUM, .enum_names = body_names, .enum_count = 2),
    REFLECT_FIELD(CBody2D, velocity, FIELD_VEC2),
    REFLECT_FIELD(CBody2D, gravity_scale, FIELD_F32, .visible_if = "type==Dynamic"),
    REFLECT_FIELD(CBody2D, on_floor, FIELD_BOOL, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
    REFLECT_FIELD(CBody2D, on_wall, FIELD_BOOL, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
    REFLECT_FIELD(CBody2D, on_ceiling, FIELD_BOOL, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
};
static const CBody2D body_defaults = { .gravity_scale = 1 };
const TypeInfo CBody2DType = REFLECT_NAMED_TYPE(CBody2D, "Body2D", body_fields, &body_defaults, .tooltip = "Moves a Collider2D in the XY plane");

static const FieldInfo collider_fields[] = {
    REFLECT_FIELD(CCollider2D, shape, FIELD_ENUM, .enum_names = shape_names, .enum_count = 2),
    REFLECT_FIELD(CCollider2D, size, FIELD_VEC2, .visible_if = "shape==Box"),
    REFLECT_FIELD(CCollider2D, radius, FIELD_F32, .min = 0, .max = 1000, .visible_if = "shape==Circle"),
    REFLECT_FIELD(CCollider2D, offset, FIELD_VEC2),
    REFLECT_FIELD(CCollider2D, is_trigger, FIELD_BOOL, .tooltip = "Stops nothing; reports what is inside"),
    REFLECT_FIELD(CCollider2D, layer, FIELD_U32, .drawer = "layers"),
    REFLECT_FIELD(CCollider2D, mask, FIELD_U32, .drawer = "layers", .tooltip = "What stops it, or what a trigger notices"),
};
static const CCollider2D collider_defaults = { .size = { 1, 1 }, .radius = 0.5f, .layer = 1, .mask = 0xFFFFFFFFu };
const TypeInfo CCollider2DType = REFLECT_NAMED_TYPE(CCollider2D, "Collider2D", collider_fields, &collider_defaults,
                                                    .tooltip = "A box or circle in the XY plane");

static Vector2 gravity = { 0, -20 };
void Physics2D_SetGravity(Vector2 g) { gravity = g; }

// ---------- Shapes ----------

typedef struct { Entity entity; float x, y, hw, hh, r; uint32_t layer, mask; bool trigger; } Shape;   // r > 0: a circle
typedef struct { Shape *list; int n, cap; } Shapes;

static bool push(Shapes *s, Shape shape) {
    if (s->n == s->cap) {
        int cap = s->cap ? s->cap * 2 : 64;
        Shape *grown = realloc(s->list, sizeof *grown * (size_t)cap);
        if (!grown) return false;
        s->list = grown; s->cap = cap;
    }
    s->list[s->n++] = shape;
    return true;
}

static bool shape_of(const World *w, Entity e, Shape *out) {
    const CCollider2D *c = World_GetRaw(w, e, World_FindComponent(w, "Collider2D"));
    if (!c) return false;
    const Matrix m = Scene_WorldMatrix(w, e);
    float sx = sqrtf(m.m0 * m.m0 + m.m1 * m.m1), sy = sqrtf(m.m4 * m.m4 + m.m5 * m.m5);
    *out = (Shape){ e, m.m12 + c->offset.x * sx, m.m13 + c->offset.y * sy, fabsf(c->size.x) * sx * 0.5f, fabsf(c->size.y) * sy * 0.5f, 0,
                    c->layer, c->mask, c->is_trigger };
    if (c->shape == COLLIDER2D_CIRCLE) out->r = out->hw = out->hh = fabsf(c->radius) * (sx > sy ? sx : sy);
    return true;
}

static void all_shapes(const World *w, Shapes *out) {
    out->n = 0;
    ComponentId id = World_FindComponent(w, "Collider2D");
    if (id == COMPONENT_NONE) return;
    Shape s;
    for (Query q = World_Query((World *)w, &id, 1); Query_Next(&q);) if (shape_of(w, q.entity, &s)) push(out, s);
}

// The solid tiles under a box
#define TILES_MOST 65536
static void tile_shapes(const World *w, float x0, float y0, float x1, float y1, Shapes *out) {
    out->n = 0;
    ComponentId id = World_FindComponent(w, "TileMap");
    if (id == COMPONENT_NONE) return;
    for (Query q = World_Query((World *)w, &id, 1); Query_Next(&q);) {
        const CTileMap *map = q.data[0];
        const TileSet *set = TileMaps_Set(map->tileset);
        const TileData *data = TileMaps_Data(map->map);
        if (!set || !data || !data->chunk_count || map->cell <= 0) continue;
        const Matrix m = Scene_WorldMatrix(w, q.entity);
        float cw = map->cell * sqrtf(m.m0 * m.m0 + m.m1 * m.m1), ch = map->cell * sqrtf(m.m4 * m.m4 + m.m5 * m.m5);
        if (cw <= 0 || ch <= 0) continue;
        int i0 = (int)floorf((x0 - m.m12) / cw), i1 = (int)floorf((x1 - m.m12) / cw);
        int j0 = (int)floorf((y0 - m.m13) / ch), j1 = (int)floorf((y1 - m.m13) / ch);
        if ((double)(i1 - i0 + 1) * (j1 - j0 + 1) > TILES_MOST) continue;
        for (int j = j0; j <= j1; j++)
            for (int i = i0; i <= i1; i++)
                if (TileSet_Solid(set, TileData_Get(data, i, j)))
                    push(out, (Shape){ q.entity, m.m12 + ((float)i + 0.5f) * cw, m.m13 + ((float)j + 0.5f) * ch, cw * 0.5f, ch * 0.5f, 0, 1, 0, false });
    }
}

// How far apart the centres must be along one axis (x, or y) for the two not to overlap,
// given how far apart they are on the other; <= 0 when they cannot touch at all
static float reach(const Shape *a, const Shape *b, bool along_x) {
    float other = fabsf(along_x ? a->y - b->y : a->x - b->x);
    float ah = along_x ? a->hw : a->hh, bh = along_x ? b->hw : b->hh;
    float ao = along_x ? a->hh : a->hw, bo = along_x ? b->hh : b->hw;
    if (a->r > 0 && b->r > 0) { float r = a->r + b->r; return other < r ? sqrtf(r * r - other * other) : 0; }
    if (a->r <= 0 && b->r <= 0) return other < ao + bo - 1e-4f ? ah + bh : 0;
    float r = a->r > 0 ? a->r : b->r;
    float box_other = a->r > 0 ? bo : ao, box_along = a->r > 0 ? bh : ah;
    float gap = other - box_other;
    if (gap < 0) gap = 0;
    return gap < r - 1e-4f ? box_along + sqrtf(r * r - gap * gap) : 0;
}

static bool overlaps(const Shape *a, const Shape *b) {
    float need = reach(a, b, true);
    return need > 0 && fabsf(a->x - b->x) < need - 1e-4f;
}

// ---------- Who touched whom ----------

typedef Physics2DPair Pair;
typedef struct { Pair *list; int n, cap; } Pairs;
static Pairs touching, before;

static void add_pair(Pairs *p, Entity a, Entity b, bool trigger) {
    if (!trigger && a > b) { Entity t = a; a = b; b = t; }
    for (int i = p->n - 1; i >= 0; i--) if (p->list[i].a == a && p->list[i].b == b && p->list[i].trigger == trigger) return;
    if (p->n == p->cap) {
        int cap = p->cap ? p->cap * 2 : 64;
        Pair *grown = realloc(p->list, sizeof *grown * (size_t)cap);
        if (!grown) return;
        p->list = grown; p->cap = cap;
    }
    p->list[p->n++] = (Pair){ a, b, trigger };
}

static bool has_pair(const Pairs *p, const Pair *x) {
    for (int i = 0; i < p->n; i++) if (p->list[i].a == x->a && p->list[i].b == x->b && p->list[i].trigger == x->trigger) return true;
    return false;
}

void Physics2D_Reset(void) { touching.n = before.n = 0; }

struct Physics2DTouches { int n; Pair list[]; };

Physics2DTouches *Physics2D_TakeTouches(void) {
    Physics2DTouches *t = before.n ? malloc(sizeof *t + sizeof(Pair) * (size_t)before.n) : NULL;
    if (t) { t->n = before.n; memcpy(t->list, before.list, sizeof(Pair) * (size_t)before.n); }
    before.n = 0;
    return t;
}

void Physics2D_FreeTouches(Physics2DTouches *t) { free(t); }

void Physics2D_SetTouches(Physics2DTouches *t) {
    before.n = 0;
    for (int i = 0; t && i < t->n; i++) add_pair(&before, t->list[i].a, t->list[i].b, t->list[i].trigger);
    free(t);
}

int Physics2D_ListTouches(const Physics2DTouches *t, const Physics2DPair **list) {
    *list = t ? t->list : before.list;
    return t ? t->n : before.n;
}

Physics2DTouches *Physics2D_MakeTouches(const Physics2DPair *list, int count) {
    Physics2DTouches *t = count > 0 ? malloc(sizeof *t + sizeof *list * (size_t)count) : NULL;
    if (t) { t->n = count; memcpy(t->list, list, sizeof *list * (size_t)count); }
    return t;
}

// ---------- Moving ----------

typedef struct { bool floor, wall, ceiling; } Hits;

// One axis of one small step: back to the edge of whatever is now overlapped
static bool resolve(Shape *me, const Shapes *s, float delta, bool along_x) {
    bool hit = false;
    for (int i = 0; i < s->n; i++) {
        const Shape *o = &s->list[i];
        if (o->entity == me->entity || o->trigger || !(me->mask & o->layer)) continue;
        float need = reach(me, o, along_x);
        float *mine = along_x ? &me->x : &me->y, theirs = along_x ? o->x : o->y;
        if (need <= 0 || fabsf(*mine - theirs) >= need - 1e-4f) continue;
        // only what lies ahead stops it: something already overlapped can be walked out of
        if ((delta > 0 && theirs < *mine - delta) || (delta < 0 && theirs > *mine - delta)) continue;
        *mine = delta > 0 ? theirs - need : theirs + need;
        add_pair(&touching, me->entity, o->entity, false);
        hit = true;
    }
    return hit;
}

static Hits move_shape(const World *w, Shape *me, const Shapes *others, float dx, float dy) {
    Hits hits = { 0 };
    static Shapes tiles;
    tile_shapes(w, me->x - me->hw + (dx < 0 ? dx : 0), me->y - me->hh + (dy < 0 ? dy : 0),
                me->x + me->hw + (dx > 0 ? dx : 0), me->y + me->hh + (dy > 0 ? dy : 0), &tiles);
    float small = me->hw < me->hh ? me->hw : me->hh;          // no step longer than half the body: nothing is jumped over
    float far = fabsf(dx) > fabsf(dy) ? fabsf(dx) : fabsf(dy);
    int steps = small > 1e-4f ? (int)ceilf(far / small) : 1;
    if (steps < 1) steps = 1;
    if (steps > 64) steps = 64;
    float sx = dx / (float)steps, sy = dy / (float)steps;
    for (int i = 0; i < steps; i++) {
        if (sx != 0) {
            me->x += sx;
            bool a = resolve(me, others, sx, true), b = resolve(me, &tiles, sx, true);
            if (a || b) { hits.wall = true; sx = 0; }
        }
        if (sy != 0) {
            me->y += sy;
            bool a = resolve(me, others, sy, false), b = resolve(me, &tiles, sy, false);
            if (a || b) { if (sy < 0) hits.floor = true; else hits.ceiling = true; sy = 0; }
        }
    }
    return hits;
}

static void shift(World *w, Entity e, float dx, float dy) {
    if (dx == 0 && dy == 0) return;
    Vector3 p = Scene_WorldPosition(w, e);
    Scene_SetWorldPosition(w, e, (Vector3){ p.x + dx, p.y + dy, p.z });
}

static Vector2 slide(World *w, Entity e, Vector2 velocity, float dt, const Shapes *others) {
    Shape me;
    if (!shape_of(w, e, &me)) return velocity;
    float x = me.x, y = me.y;
    Hits hits = move_shape(w, &me, others, velocity.x * dt, velocity.y * dt);
    shift(w, e, me.x - x, me.y - y);
    CBody2D *body = World_GetRaw(w, e, World_FindComponent(w, "Body2D"));
    if (body) { body->on_floor = hits.floor; body->on_wall = hits.wall; body->on_ceiling = hits.ceiling; }
    if (hits.wall) velocity.x = 0;
    if (hits.floor || hits.ceiling) velocity.y = 0;
    return velocity;
}

Vector2 Physics2D_MoveAndSlide(World *w, Entity e, Vector2 velocity, float dt) {
    static Shapes others;
    all_shapes(w, &others);
    return slide(w, e, velocity, dt, &others);
}

static const CBody2D *body_of(const World *w, Entity e) { return World_GetRaw(w, e, World_FindComponent(w, "Body2D")); }
bool Physics2D_OnFloor(const World *w, Entity e)   { const CBody2D *b = body_of(w, e); return b && b->on_floor; }
bool Physics2D_OnWall(const World *w, Entity e)    { const CBody2D *b = body_of(w, e); return b && b->on_wall; }
bool Physics2D_OnCeiling(const World *w, Entity e) { const CBody2D *b = body_of(w, e); return b && b->on_ceiling; }

void Physics2D_Step(World *w, float dt, Physics2DEventFn fn, void *user) {
    ComponentId collider = World_FindComponent(w, "Collider2D"), body = World_FindComponent(w, "Body2D");
    bool colliders = collider != COMPONENT_NONE && World_ComponentCount(w, collider);
    if (!colliders && (body == COMPONENT_NONE || !World_ComponentCount(w, body))) return;
    PROFILE_ZONE(z, "Physics 2D");
    Profiler_Begin(z);
    static Shapes shapes;
    all_shapes(w, &shapes);
    if (dt > 0.1f) dt = 0.1f;                            // a long frame does not throw things through the world
    if (body != COMPONENT_NONE) {
        for (Query q = World_Query(w, &body, 1); Query_Next(&q);) {
            CBody2D *b = q.data[0];
            if (Network_IsRemote(w, q.entity)) continue;  // another player's machine moves it
            if (b->type == BODY2D_KINEMATIC) { shift(w, q.entity, b->velocity.x * dt, b->velocity.y * dt); continue; }
            b->velocity.x += gravity.x * b->gravity_scale * dt;
            b->velocity.y += gravity.y * b->gravity_scale * dt;
            Vector2 left = slide(w, q.entity, b->velocity, dt, &shapes);
            b = World_GetRaw(w, q.entity, body);
            b->velocity = left;
            Shape moved;                                  // the ones after it see where it is now
            for (int i = 0; shape_of(w, q.entity, &moved) && i < shapes.n; i++) if (shapes.list[i].entity == q.entity) shapes.list[i] = moved;
        }
    }
    all_shapes(w, &shapes);
    for (int i = 0; i < shapes.n; i++) {
        const Shape *t = &shapes.list[i];
        if (!t->trigger) continue;
        for (int k = 0; k < shapes.n; k++) {
            const Shape *o = &shapes.list[k];
            if (o->entity != t->entity && !o->trigger && (t->mask & o->layer) && overlaps(t, o)) add_pair(&touching, t->entity, o->entity, true);
        }
    }
    // report after everything has moved: the handlers may change the world
    static Pairs begun, ended;
    begun.n = ended.n = 0;
    for (int i = 0; i < touching.n; i++) if (!has_pair(&before, &touching.list[i])) add_pair(&begun, touching.list[i].a, touching.list[i].b, touching.list[i].trigger);
    for (int i = 0; i < before.n; i++) if (before.list[i].trigger && !has_pair(&touching, &before.list[i])) add_pair(&ended, before.list[i].a, before.list[i].b, true);
    Pairs swap = before; before = touching; touching = swap; touching.n = 0;
    for (int pass = 0; fn && pass < 2; pass++) {
        const Pairs *p = pass ? &ended : &begun;
        for (int i = 0; i < p->n; i++) {
            Pair x = p->list[i];
            Physics2DEvent event = !x.trigger ? PHYSICS2D_COLLISION : pass ? PHYSICS2D_EXIT : PHYSICS2D_ENTER;
            if (World_IsAlive(w, x.a)) fn(x.a, x.b, event, user);
            if (World_IsAlive(w, x.b)) fn(x.b, x.a, event, user);
        }
    }
    Profiler_End(z);
}

// ---------- Asking ----------

// Where along from -> to (0..1) the shape is first met; 2 if never
static float ray_shape(Vector2 from, Vector2 to, const Shape *s) {
    float dx = to.x - from.x, dy = to.y - from.y;
    if (s->r > 0) {
        float fx = from.x - s->x, fy = from.y - s->y;
        float a = dx * dx + dy * dy, b = 2 * (fx * dx + fy * dy), c = fx * fx + fy * fy - s->r * s->r;
        if (c <= 0) return 0;
        float d = b * b - 4 * a * c;
        if (a <= 0 || d < 0) return 2;
        float t = (-b - sqrtf(d)) / (2 * a);
        return t >= 0 && t <= 1 ? t : 2;
    }
    float near = 0, far = 1;
    const float o[2] = { from.x, from.y }, dir[2] = { dx, dy }, lo[2] = { s->x - s->hw, s->y - s->hh }, hi[2] = { s->x + s->hw, s->y + s->hh };
    for (int i = 0; i < 2; i++) {
        if (fabsf(dir[i]) < 1e-9f) { if (o[i] < lo[i] || o[i] > hi[i]) return 2; continue; }
        float t0 = (lo[i] - o[i]) / dir[i], t1 = (hi[i] - o[i]) / dir[i];
        if (t0 > t1) { float t = t0; t0 = t1; t1 = t; }
        if (t0 > near) near = t0;
        if (t1 < far) far = t1;
        if (near > far) return 2;
    }
    return near;
}

static float cast(const World *w, Vector2 from, Vector2 to, Entity *hit) {
    static Shapes shapes, tiles;
    all_shapes(w, &shapes);
    tile_shapes(w, fminf(from.x, to.x), fminf(from.y, to.y), fmaxf(from.x, to.x), fmaxf(from.y, to.y), &tiles);
    float best = 1;
    *hit = ENTITY_NULL;
    for (int i = 0; i < tiles.n; i++) { float t = ray_shape(from, to, &tiles.list[i]); if (t < best) best = t; }
    for (int i = 0; i < shapes.n; i++) {
        if (shapes.list[i].trigger) continue;
        float t = ray_shape(from, to, &shapes.list[i]);
        if (t <= best && t <= 1) { best = t; *hit = shapes.list[i].entity; }
    }
    return best;
}

Entity Physics2D_Raycast(World *w, Vector2 from, Vector2 to) {
    Entity hit;
    cast(w, from, to, &hit);
    return hit;
}

Vector2 Physics2D_RaycastPoint(World *w, Vector2 from, Vector2 to) {
    Entity hit;
    float t = cast(w, from, to, &hit);
    return (Vector2){ from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t };
}

static Entity overlap(const World *w, Shape probe) {
    static Shapes shapes, tiles;
    all_shapes(w, &shapes);
    for (int i = 0; i < shapes.n; i++) if (!shapes.list[i].trigger && overlaps(&probe, &shapes.list[i])) return shapes.list[i].entity;
    tile_shapes(w, probe.x - probe.hw, probe.y - probe.hh, probe.x + probe.hw, probe.y + probe.hh, &tiles);
    for (int i = 0; i < tiles.n; i++) if (overlaps(&probe, &tiles.list[i])) return tiles.list[i].entity;
    return ENTITY_NULL;
}

Entity Physics2D_OverlapBox(World *w, Vector2 centre, Vector2 size) {
    return overlap(w, (Shape){ 0, centre.x, centre.y, fabsf(size.x) * 0.5f, fabsf(size.y) * 0.5f, 0, 0, 0, false });
}

Entity Physics2D_OverlapCircle(World *w, Vector2 centre, float radius) {
    float r = fabsf(radius);
    return overlap(w, (Shape){ 0, centre.x, centre.y, r, r, r, 0, 0, false });
}
