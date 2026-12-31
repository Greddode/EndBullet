// World queries: raycasts, overlaps, sweeps and contacts against colliders and the terrain.
#include "physics/physics_internal.h"
#include <float.h>
#include <math.h>

static const PhysicsFilter default_filter = { PHYS_LAYER_ALL, ENTITY_NULL, 0 };

static bool use_voxels(const PhysicsWorld *physics, const PhysicsFilter *f) {
    return physics->voxels && !(f->flags & PHYS_QUERY_NO_TERRAIN) && (physics->voxel_layer & f->mask);
}

static bool use_terrain(const PhysicsWorld *physics, const PhysicsFilter *f) {
    return physics->terrain && !(f->flags & PHYS_QUERY_NO_TERRAIN) && (physics->terrain_layer & f->mask);
}

// ---------- Terrain as triangles ----------

static inline Vector3 vtx(const Terrain *terrain, int ix, int iz, float s) {
    return (Vector3){ ix * s, Terrain_GetSample(terrain, ix, iz), iz * s };
}

void terrain_triangles(const Terrain *terrain, Vector3 mn, Vector3 mx, TriVisit fn, void *user) {
    if (!terrain) return;
    int cells = Terrain_Cells(terrain);
    float s = Terrain_Spacing(terrain), size = cells * s;
    if (mx.x < 0 || mx.z < 0 || mn.x > size || mn.z > size) return;
    int ix0 = (int)Clamp(floorf(mn.x / s), 0, (float)(cells - 1)), ix1 = (int)Clamp(floorf(mx.x / s), 0, (float)(cells - 1));
    int iz0 = (int)Clamp(floorf(mn.z / s), 0, (float)(cells - 1)), iz1 = (int)Clamp(floorf(mx.z / s), 0, (float)(cells - 1));
    for (int iz = iz0; iz <= iz1; iz++) {
        for (int ix = ix0; ix <= ix1; ix++) {
            if (Terrain_GetHole(terrain, ix, iz)) continue;           // no ground here
            Vector3 v00 = vtx(terrain, ix, iz, s), v10 = vtx(terrain, ix + 1, iz, s);
            Vector3 v01 = vtx(terrain, ix, iz + 1, s), v11 = vtx(terrain, ix + 1, iz + 1, s);
            float top = fmaxf(fmaxf(v00.y, v10.y), fmaxf(v01.y, v11.y));
            if (mn.y > top) continue;                       // wholly above this cell
            // The two triangles Terrain_HeightAt uses
            PShape a = pshape_triangle(v00, v10, v01);
            if (!fn(&a, user)) return;
            PShape b = pshape_triangle(v11, v01, v10);
            if (!fn(&b, user)) return;
        }
    }
}

// Walks the cells under the ray in order (a 2D DDA) and tests their two triangles.
bool terrain_raycast(const Terrain *terrain, Vector3 o, Vector3 d, float max_dist, float *dist, Vector3 *normal) {
    int cells = Terrain_Cells(terrain);
    float s = Terrain_Spacing(terrain), size = cells * s;
    float t0 = 0, t1 = max_dist;
    for (int k = 0; k < 2; k++) {                           // clip to the grid's square
        float oc = k ? o.z : o.x, dc = k ? d.z : d.x;
        if (fabsf(dc) < 1e-12f) { if (oc < 0 || oc > size) return false; continue; }
        float u = (0 - oc) / dc, v = (size - oc) / dc;
        if (u > v) { float tmp = u; u = v; v = tmp; }
        if (u > t0) t0 = u;
        if (v < t1) t1 = v;
    }
    if (t0 > t1) return false;
    Vector3 p0 = Vector3Add(o, Vector3Scale(d, t0));
    int ix = (int)Clamp(floorf(p0.x / s), 0, (float)(cells - 1)), iz = (int)Clamp(floorf(p0.z / s), 0, (float)(cells - 1));
    int stx = d.x > 0 ? 1 : -1, stz = d.z > 0 ? 1 : -1;
    float tmx = fabsf(d.x) > 1e-12f ? ((ix + (d.x > 0)) * s - o.x) / d.x : FLT_MAX;
    float tmz = fabsf(d.z) > 1e-12f ? ((iz + (d.z > 0)) * s - o.z) / d.z : FLT_MAX;
    float tdx = fabsf(d.x) > 1e-12f ? s / fabsf(d.x) : FLT_MAX;
    float tdz = fabsf(d.z) > 1e-12f ? s / fabsf(d.z) : FLT_MAX;
    float tc = t0;
    for (int guard = 0; guard < 4 * cells + 4; guard++) {
        float te = fminf(fminf(tmx, tmz), t1);
        Vector3 v00 = vtx(terrain, ix, iz, s), v10 = vtx(terrain, ix + 1, iz, s);
        Vector3 v01 = vtx(terrain, ix, iz + 1, s), v11 = vtx(terrain, ix + 1, iz + 1, s);
        float top = fmaxf(fmaxf(v00.y, v10.y), fmaxf(v01.y, v11.y));
        float ya = o.y + d.y * tc, yb = o.y + d.y * te;
        if (fminf(ya, yb) <= top && !Terrain_GetHole(terrain, ix, iz)) {                         // the ray dips below this cell's highest point
            PShape tri[2] = { pshape_triangle(v00, v10, v01), pshape_triangle(v11, v01, v10) };
            float best = FLT_MAX;
            Vector3 bn = { 0, 1, 0 };
            for (int i = 0; i < 2; i++) {
                float h;
                Vector3 n;
                if (pshape_raycast(&tri[i], o, d, max_dist, &h, &n) && h < best) { best = h; bn = n; }
            }
            if (best != FLT_MAX) { *dist = best; *normal = bn; return true; }
        }
        if (te >= t1) break;
        if (tmx < tmz) { ix += stx; tc = tmx; tmx += tdx; }
        else           { iz += stz; tc = tmz; tmz += tdz; }
        if (ix < 0 || iz < 0 || ix >= cells || iz >= cells) break;
    }
    return false;
}

// ---------- Raycast ----------

typedef struct {
    const PhysicsFilter *f;
    Vector3 o, d;
    float best;
    Vector3 normal;
    Entity e;
    bool any;
} RayCtx;

static float ray_visit(const PhysicsWorld *physics, int ci, void *user) {
    RayCtx *r = user;
    const PCollider *c = &physics->cols[ci];
    if (!filter_accepts(physics, r->f, c)) return r->best;
    float t;
    Vector3 n;
    if (pshape_raycast(&c->shape, r->o, r->d, r->best, &t, &n) && (t < r->best || !r->any)) {
        r->best = t; r->normal = n; r->e = c->e; r->any = true;
    }
    return r->best;
}

bool Physics_Raycast(const PhysicsWorld *physics, Vector3 origin, Vector3 dir, float max_dist,
                     const PhysicsFilter *f, PhysicsHit *hit) {
    if (!f) f = &default_filter;
    float l = Vector3Length(dir);
    if (l < 1e-12f || max_dist < 0) return false;
    RayCtx r = { f, origin, Vector3Scale(dir, 1.0f / l), max_dist, { 0, 1, 0 }, ENTITY_NULL, false };
    bool terrain = false;
    float td;
    Vector3 tn;
    if (use_terrain(physics, f) && terrain_raycast(physics->terrain, origin, r.d, max_dist, &td, &tn)) {
        r.best = td; r.normal = tn; r.any = true; terrain = true;
    }
    if (use_voxels(physics, f) && voxel_raycast(physics->voxels, origin, r.d, r.best, &td, &tn) && (td < r.best || !r.any)) {
        r.best = td; r.normal = tn; r.any = true; terrain = true;
    }
    float before = r.best;
    bvh_raycast(physics, filter_trees(f), origin, r.d, r.best, ray_visit, &r);
    if (r.best < before) terrain = false;
    if (!r.any) return false;
    if (hit) {
        hit->entity = terrain ? ENTITY_NULL : r.e;
        hit->terrain = terrain;
        hit->distance = r.best;
        hit->fraction = max_dist > 0 ? r.best / max_dist : 0;
        hit->point = Vector3Add(origin, Vector3Scale(r.d, r.best));
        hit->normal = r.normal;
    }
    return true;
}

// ---------- Overlap ----------

typedef struct {
    const PhysicsFilter *f;
    const PShape *s;
    Entity *out;
    int max, count;
} OverlapCtx;

static bool overlap_visit(const PhysicsWorld *physics, int ci, void *user) {
    OverlapCtx *o = user;
    const PCollider *c = &physics->cols[ci];
    if (!filter_accepts(physics, o->f, c) || !pshape_overlap(o->s, &c->shape)) return true;
    if (o->out && o->count < o->max) o->out[o->count] = c->e;
    o->count++;
    return true;
}

int Physics_Overlap(const PhysicsWorld *physics, const PhysicsShape *s, const PhysicsFilter *f, Entity *out, int max) {
    if (!f) f = &default_filter;
    PShape ps = pshape_from_public(s);
    Vector3 mn, mx;
    pshape_bounds(&ps, &mn, &mx);
    OverlapCtx o = { f, &ps, out, max, 0 };
    bvh_query(physics, filter_trees(f), mn, mx, overlap_visit, &o);
    return o.count;
}

typedef struct { const PShape *s; bool hit; } TerrainOverlapCtx;

static bool tri_overlap_visit(const PShape *tri, void *user) {
    TerrainOverlapCtx *c = user;
    if (pshape_overlap(c->s, tri)) { c->hit = true; return false; }
    return true;
}

bool Physics_OverlapTerrain(const PhysicsWorld *physics, const PhysicsShape *s) {
    if (physics->voxels) {
        PShape vs = pshape_from_public(s);
        Vector3 vmn, vmx;
        pshape_bounds(&vs, &vmn, &vmx);
        TerrainOverlapCtx vc = { &vs, false };
        voxel_triangles(physics->voxels, vmn, vmx, tri_overlap_visit, &vc);
        if (vc.hit) return true;
    }
    if (!physics->terrain) return false;
    PShape ps = pshape_from_public(s);
    Vector3 ctr = ps.type == PS_BOX ? ps.c : Vector3Scale(Vector3Add(ps.a, ps.b), 0.5f);
    if (Terrain_Contains(physics->terrain, ctr.x, ctr.z) && !Terrain_IsHole(physics->terrain, ctr.x, ctr.z) &&
        ctr.y < Terrain_HeightAt(physics->terrain, ctr.x, ctr.z)) return true;
    Vector3 mn, mx;
    pshape_bounds(&ps, &mn, &mx);
    TerrainOverlapCtx c = { &ps, false };
    terrain_triangles(physics->terrain, mn, mx, tri_overlap_visit, &c);
    return c.hit;
}

// ---------- Sweep ----------

typedef struct {
    const PhysicsFilter *f;
    const PShape *s;
    Vector3 motion;
    PSweepHit best;
    bool any;
} SweepCtx;

static void sweep_try(SweepCtx *x, const PShape *t, Entity entity, bool terrain) {
    float f;
    Vector3 n, pt;
    if (!pshape_sweep(x->s, x->motion, t, &f, &n, &pt)) return;
    if (x->any && f >= x->best.h.fraction) return;
    x->any = true;
    x->best.h = (PhysicsHit){ .entity = entity, .terrain = terrain, .point = pt, .normal = n,
                              .distance = f * Vector3Length(x->motion), .fraction = f };
    x->best.shape = *t;
}

static bool sweep_visit(const PhysicsWorld *physics, int ci, void *user) {
    SweepCtx *x = user;
    const PCollider *c = &physics->cols[ci];
    if (filter_accepts(physics, x->f, c)) sweep_try(x, &c->shape, c->e, false);
    return true;
}

static bool sweep_tri_visit(const PShape *tri, void *user) {
    sweep_try(user, tri, ENTITY_NULL, true);
    return true;
}

bool query_sweep(const PhysicsWorld *physics, const PShape *s, Vector3 motion, const PhysicsFilter *f, PSweepHit *hit) {
    Vector3 mn, mx, mn2, mx2;
    pshape_bounds(s, &mn, &mx);
    mn2 = Vector3Add(mn, motion); mx2 = Vector3Add(mx, motion);
    mn = Vector3Min(mn, mn2); mx = Vector3Max(mx, mx2);
    SweepCtx x = { .f = f, .s = s, .motion = motion };
    bvh_query(physics, filter_trees(f), mn, mx, sweep_visit, &x);
    if (use_terrain(physics, f)) terrain_triangles(physics->terrain, mn, mx, sweep_tri_visit, &x);
    if (use_voxels(physics, f)) voxel_triangles(physics->voxels, mn, mx, sweep_tri_visit, &x);
    if (x.any && hit) *hit = x.best;
    return x.any;
}

bool Physics_Sweep(const PhysicsWorld *physics, const PhysicsShape *s, Vector3 motion,
                   const PhysicsFilter *f, PhysicsHit *hit) {
    if (!f) f = &default_filter;
    PShape ps = pshape_from_public(s);
    if (!pshape_is_round(&ps)) return false;
    PSweepHit h;
    if (!query_sweep(physics, &ps, motion, f, &h)) return false;
    if (hit) *hit = h.h;
    return true;
}

// ---------- Contacts ----------

typedef struct {
    const PhysicsFilter *f;
    const PShape *s;
    float margin;
    PContact *out;          // internal records, or
    PhysicsContact *pub;    // public ones
    int max, count;
} ContactCtx;

static void contact_try(ContactCtx *x, const PShape *t, Entity entity, bool terrain) {
    PhysicsContact c;
    if (!pshape_contact(x->s, t, x->margin, &c)) return;
    c.entity = entity;
    c.terrain = terrain;
    if (x->count < x->max) {
        if (x->out) { x->out[x->count].c = c; x->out[x->count].shape = *t; }
        if (x->pub) x->pub[x->count] = c;
    }
    x->count++;
}

static bool contact_visit(const PhysicsWorld *physics, int ci, void *user) {
    ContactCtx *x = user;
    const PCollider *c = &physics->cols[ci];
    if (filter_accepts(physics, x->f, c)) contact_try(x, &c->shape, c->e, false);
    return true;
}

static bool contact_tri_visit(const PShape *tri, void *user) {
    contact_try(user, tri, ENTITY_NULL, true);
    return true;
}

static int contacts(const PhysicsWorld *physics, const PShape *s, const PhysicsFilter *f, float margin,
                    PContact *out, PhysicsContact *pub, int max) {
    Vector3 mn, mx, m = { margin, margin, margin };
    pshape_bounds(s, &mn, &mx);
    mn = Vector3Subtract(mn, m); mx = Vector3Add(mx, m);
    ContactCtx x = { f, s, margin, out, pub, max, 0 };
    bvh_query(physics, filter_trees(f), mn, mx, contact_visit, &x);
    if (use_terrain(physics, f)) terrain_triangles(physics->terrain, mn, mx, contact_tri_visit, &x);
    if (use_voxels(physics, f)) voxel_triangles(physics->voxels, mn, mx, contact_tri_visit, &x);
    return x.count;
}

int Physics_Contacts(const PhysicsWorld *physics, const PhysicsShape *s, const PhysicsFilter *f,
                     PhysicsContact *out, int max) {
    if (!f) f = &default_filter;
    PShape ps = pshape_from_public(s);
    if (!pshape_is_round(&ps)) return 0;
    return contacts(physics, &ps, f, 0.0f, NULL, out, out ? max : 0);
}

int query_contacts(const PhysicsWorld *physics, const PShape *s, const PhysicsFilter *f, float margin, PContact *out, int max) {
    return contacts(physics, s, f, margin, out, NULL, out ? max : 0);
}
