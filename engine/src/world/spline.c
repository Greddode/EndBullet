// Splines (spline.h): the curve, a measured copy of it, and the functions scripts use
#include "engine/log.h"
#include "engine/spline.h"
#include "engine/scene.h"
#include <raymath.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// ---------- The component ----------

static const FieldInfo spline_fields[] = {
    REFLECT_FIELD(CSpline, count, FIELD_I32, .flags = FIELD_READONLY, .min = 0, .max = SPLINE_MAX_POINTS, .tooltip = "Points on the curve (edit them in the viewport: drag, Ctrl+click to add, Delete to remove)"),
    REFLECT_FIELD(CSpline, closed, FIELD_BOOL, .tooltip = "Joins the last point back to the first"),
    REFLECT_FIELD(CSpline, show, FIELD_BOOL, .tooltip = "Draw the curve in the editor even when this entity is not selected"),
    REFLECT_FIELD(CSpline, points, FIELD_VEC3, .flags = FIELD_HIDDEN | FIELD_TRIM),
    REFLECT_FIELD(CSpline, handles, FIELD_VEC3, .flags = FIELD_HIDDEN | FIELD_TRIM),
    REFLECT_FIELD(CSpline, corner, FIELD_BOOL, .flags = FIELD_HIDDEN | FIELD_TRIM),
};
static const CSpline spline_defaults = { .count = 0, .show = true };
const TypeInfo CSplineType = REFLECT_NAMED_TYPE(CSpline, "Spline", spline_fields, &spline_defaults,
    .tooltip = "A smooth curve through points, in this entity's space. Scripts can follow it; a SplineMesh builds walls, fences, roads and more along it");

// ---------- Bezier segments ----------

static inline Vector3 v3(float x, float y, float z) { return (Vector3){ x, y, z }; }
static inline bool is_zero(Vector3 v) { return v.x == 0 && v.y == 0 && v.z == 0; }

int Spline_SegmentCount(const CSpline *s) {
    if (!s || s->count < 2) return 0;
    return s->closed && s->count > 2 ? s->count : s->count - 1;
}

Vector3 Spline_Handle(const CSpline *s, int i) {
    if (!s || i < 0 || i >= s->count) return v3(0, 0, 0);
    if (s->corner[i]) return v3(0, 0, 0);
    if (!is_zero(s->handles[i])) return s->handles[i];
    int n = s->count;
    bool closed = s->closed && n > 2;
    Vector3 here = s->points[i];
    Vector3 prev = i > 0 ? s->points[i - 1] : closed ? s->points[n - 1] : here;
    Vector3 next = i < n - 1 ? s->points[i + 1] : closed ? s->points[0] : here;
    return Vector3Scale(Vector3Subtract(next, prev), 1.0f / 6.0f);       // the Catmull-Rom curve
}

void Spline_Segment(const CSpline *s, int i, Vector3 out[4]) {
    int a = i, b = (i + 1) % s->count;
    Vector3 ha = Spline_Handle(s, a), hb = Spline_Handle(s, b);
    out[0] = s->points[a];
    out[1] = Vector3Add(s->points[a], ha);
    out[2] = Vector3Subtract(s->points[b], hb);
    out[3] = s->points[b];
}

static Vector3 bezier(const Vector3 p[4], float t, Vector3 *d) {
    float u = 1 - t;
    float b0 = u * u * u, b1 = 3 * u * u * t, b2 = 3 * u * t * t, b3 = t * t * t;
    if (d) {
        float d0 = 3 * u * u, d1 = 6 * u * t, d2 = 3 * t * t;
        Vector3 q0 = Vector3Subtract(p[1], p[0]), q1 = Vector3Subtract(p[2], p[1]), q2 = Vector3Subtract(p[3], p[2]);
        *d = Vector3Add(Vector3Add(Vector3Scale(q0, d0), Vector3Scale(q1, d1)), Vector3Scale(q2, d2));
    }
    return v3(p[0].x * b0 + p[1].x * b1 + p[2].x * b2 + p[3].x * b3,
              p[0].y * b0 + p[1].y * b1 + p[2].y * b2 + p[3].y * b3,
              p[0].z * b0 + p[1].z * b1 + p[2].z * b2 + p[3].z * b3);
}

Vector3 Spline_Evaluate(const CSpline *s, int i, float t, Vector3 *tangent) {
    if (!s || s->count < 1) { if (tangent) *tangent = v3(0, 0, -1); return v3(0, 0, 0); }
    if (s->count == 1 || i < 0 || i >= Spline_SegmentCount(s)) {
        if (tangent) *tangent = v3(0, 0, -1);
        return s->points[s->count == 1 || i < 0 ? 0 : s->count - 1];
    }
    Vector3 p[4];
    Spline_Segment(s, i, p);
    return bezier(p, t, tangent);
}

uint32_t Spline_Hash(const CSpline *s) {
    uint32_t h = 2166136261u;
    if (!s) return h;
#define MIX(ptr, bytes) do { const unsigned char *b_ = (const unsigned char *)(ptr); for (size_t k_ = 0; k_ < (bytes); k_++) h = (h ^ b_[k_]) * 16777619u; } while (0)
    int n = s->count < 0 ? 0 : s->count > SPLINE_MAX_POINTS ? SPLINE_MAX_POINTS : s->count;
    MIX(&n, sizeof n);
    MIX(&s->closed, sizeof s->closed);
    MIX(s->points, sizeof(Vector3) * (size_t)n);
    MIX(s->handles, sizeof(Vector3) * (size_t)n);
    MIX(s->corner, sizeof(bool) * (size_t)n);
#undef MIX
    return h;
}

// ---------- Editing ----------

bool SplineData_Insert(CSpline *s, int index, Vector3 p) {
    if (s && s->count >= SPLINE_MAX_POINTS) { Log_Warning("Spline: a spline holds at most %d points; use a second spline for more", SPLINE_MAX_POINTS); return false; }
    if (!s || index < 0 || index > s->count) return false;
    for (int i = s->count; i > index; i--) {
        s->points[i] = s->points[i - 1];
        s->handles[i] = s->handles[i - 1];
        s->corner[i] = s->corner[i - 1];
    }
    s->points[index] = p;
    s->handles[index] = v3(0, 0, 0);
    s->corner[index] = false;
    s->count++;
    return true;
}

bool SplineData_Remove(CSpline *s, int index) {
    if (!s || index < 0 || index >= s->count) return false;
    for (int i = index; i < s->count - 1; i++) {
        s->points[i] = s->points[i + 1];
        s->handles[i] = s->handles[i + 1];
        s->corner[i] = s->corner[i + 1];
    }
    s->count--;
    s->points[s->count] = v3(0, 0, 0);
    s->handles[s->count] = v3(0, 0, 0);
    s->corner[s->count] = false;
    return true;
}

void SplineData_Reverse(CSpline *s) {
    if (!s) return;
    for (int i = 0, j = s->count - 1; i < j; i++, j--) {
        Vector3 t = s->points[i]; s->points[i] = s->points[j]; s->points[j] = t;
        t = s->handles[i]; s->handles[i] = s->handles[j]; s->handles[j] = t;
        bool c = s->corner[i]; s->corner[i] = s->corner[j]; s->corner[j] = c;
    }
    for (int i = 0; i < s->count; i++) s->handles[i] = Vector3Negate(s->handles[i]);   // the way ahead is now the other way
}

int SplineData_InsertNear(CSpline *s, Vector3 p) {
    if (!s || s->count < 2 || s->count >= SPLINE_MAX_POINTS) return -1;
    SplineLine line;
    if (!SplineLine_Build(&line, s, 0.25f)) return -1;
    Vector3 at;
    float d = SplineLine_Closest(&line, p, &at);
    int segment = 0, segs = Spline_SegmentCount(s);
    for (int i = 0; i < segs; i++) if (line.at_point[i] <= d + 1e-4f) segment = i;
    SplineLine_Free(&line);
    int index = segment + 1;                    // between point 'segment' and the next
    if (!SplineData_Insert(s, index, at)) return -1;
    return index;
}

// ---------- The measured copy ----------

#define MIN_PER_SEGMENT 8
#define MAX_PER_SEGMENT 96

bool SplineLine_Build(SplineLine *line, const CSpline *s, float step) {
    memset(line, 0, sizeof *line);
    if (!s || s->count < 1) return true;
    if (step <= 0) step = 0.25f;
    int segs = Spline_SegmentCount(s);
    line->closed = segs > 0 && s->closed && s->count > 2;
    line->point_count = s->count;
    line->at_point = calloc((size_t)s->count + 1, sizeof(float));
    if (!line->at_point) return false;
    if (segs == 0) {                               // one point: a curve of no length
        line->pos = malloc(sizeof(Vector3)); line->dir = malloc(sizeof(Vector3)); line->dist = malloc(sizeof(float));
        if (!line->pos || !line->dir || !line->dist) { SplineLine_Free(line); return false; }
        line->pos[0] = s->points[0]; line->dir[0] = v3(0, 0, -1); line->dist[0] = 0;
        line->n = 1;
        return true;
    }
    int per[SPLINE_MAX_POINTS], total = 1;
    for (int i = 0; i < segs; i++) {
        Vector3 p[4];
        Spline_Segment(s, i, p);
        float poly = Vector3Distance(p[0], p[1]) + Vector3Distance(p[1], p[2]) + Vector3Distance(p[2], p[3]);
        int k = (int)ceilf(poly / step);
        per[i] = k < MIN_PER_SEGMENT ? MIN_PER_SEGMENT : k > MAX_PER_SEGMENT ? MAX_PER_SEGMENT : k;
        total += per[i];
    }
    line->pos = malloc((size_t)total * sizeof(Vector3));
    line->dir = malloc((size_t)total * sizeof(Vector3));
    line->dist = malloc((size_t)total * sizeof(float));
    if (!line->pos || !line->dir || !line->dist) { SplineLine_Free(line); return false; }
    int n = 0;
    float d = 0;
    for (int i = 0; i < segs; i++) {
        Vector3 p[4];
        Spline_Segment(s, i, p);
        line->at_point[i] = d;
        for (int k = (i == 0 ? 0 : 1); k <= per[i]; k++) {
            Vector3 tan;
            Vector3 q = bezier(p, (float)k / (float)per[i], &tan);
            if (Vector3Length(tan) < 1e-6f) tan = n > 0 ? line->dir[n - 1] : Vector3Subtract(p[3], p[0]);      // a pinched point
            if (Vector3Length(tan) < 1e-6f) tan = v3(0, 0, -1);
            if (n > 0) d += Vector3Distance(q, line->pos[n - 1]);
            line->pos[n] = q;
            line->dir[n] = Vector3Normalize(tan);
            line->dist[n] = d;
            n++;
        }
    }
    line->at_point[segs] = d;
    line->n = n;
    line->length = d;
    return true;
}

void SplineLine_Free(SplineLine *line) {
    if (!line) return;
    free(line->pos); free(line->dir); free(line->dist); free(line->at_point);
    memset(line, 0, sizeof *line);
}

void SplineLine_At(const SplineLine *line, float d, Vector3 *pos, Vector3 *dir) {
    if (!line || line->n == 0) { if (pos) *pos = v3(0, 0, 0); if (dir) *dir = v3(0, 0, -1); return; }
    if (line->n == 1 || line->length <= 0) { if (pos) *pos = line->pos[0]; if (dir) *dir = line->dir[0]; return; }
    if (line->closed) { d = fmodf(d, line->length); if (d < 0) d += line->length; }
    else d = d < 0 ? 0 : d > line->length ? line->length : d;
    int lo = 0, hi = line->n - 1;
    while (hi - lo > 1) {
        int mid = (lo + hi) / 2;
        if (line->dist[mid] <= d) lo = mid; else hi = mid;
    }
    float span = line->dist[hi] - line->dist[lo];
    float t = span > 1e-9f ? (d - line->dist[lo]) / span : 0;
    if (pos) *pos = Vector3Lerp(line->pos[lo], line->pos[hi], t);
    if (dir) {
        Vector3 q = Vector3Lerp(line->dir[lo], line->dir[hi], t);
        *dir = Vector3Length(q) > 1e-6f ? Vector3Normalize(q) : line->dir[lo];
    }
}

float SplineLine_Closest(const SplineLine *line, Vector3 p, Vector3 *at) {
    if (!line || line->n == 0) { if (at) *at = v3(0, 0, 0); return 0; }
    if (line->n == 1) { if (at) *at = line->pos[0]; return 0; }
    float best = 1e30f, best_d = 0;
    Vector3 best_p = line->pos[0];
    for (int i = 0; i + 1 < line->n; i++) {
        Vector3 a = line->pos[i], e = Vector3Subtract(line->pos[i + 1], a);
        float len2 = Vector3DotProduct(e, e);
        float t = len2 > 1e-12f ? Clamp(Vector3DotProduct(Vector3Subtract(p, a), e) / len2, 0, 1) : 0;
        Vector3 q = Vector3Add(a, Vector3Scale(e, t));
        float dd = Vector3DistanceSqr(p, q);
        if (dd < best) { best = dd; best_p = q; best_d = line->dist[i] + (line->dist[i + 1] - line->dist[i]) * t; }
    }
    if (at) *at = best_p;
    return best_d;
}

void Spline_Frame(Vector3 dir, Vector3 *right, Vector3 *up) {
    Vector3 r = Vector3CrossProduct(dir, v3(0, 1, 0));
    if (Vector3Length(r) < 1e-4f) r = v3(1, 0, 0);
    r = Vector3Normalize(r);
    if (right) *right = r;
    if (up) *up = Vector3Normalize(Vector3CrossProduct(r, dir));
}

// ---------- Scripts ----------

// The entity's curve in the world: its points through its world matrix, handles turned and scaled with it
bool Spline_ToWorld(const World *world, Entity entity, CSpline *out, Matrix *m_out) {
    if (!world || !entity || !World_IsAlive(world, entity)) return false;
    ComponentId id = World_FindComponent(world, "Spline");
    const CSpline *s = id != COMPONENT_NONE ? World_GetRaw(world, entity, id) : NULL;
    if (!s) return false;
    Matrix m = Scene_WorldMatrix(world, entity);
    *out = *s;
    for (int i = 0; i < s->count && i < SPLINE_MAX_POINTS; i++) {
        out->points[i] = Vector3Transform(s->points[i], m);
        Matrix linear = m;
        linear.m12 = linear.m13 = linear.m14 = 0;
        out->handles[i] = Vector3Transform(s->handles[i], linear);
    }
    if (m_out) *m_out = m;
    return true;
}

// A few measured curves are kept, for scripts that ask every frame
#define CACHE_N 8
static struct { const World *world; Entity entity; uint32_t hash; bool used; SplineLine line; } cache[CACHE_N];
static int cache_next;

static const SplineLine *line_of(const World *world, Entity entity) {
    CSpline w;
    if (!Spline_ToWorld(world, entity, &w, NULL)) return NULL;
    uint32_t h = Spline_Hash(&w);
    for (int i = 0; i < CACHE_N; i++)
        if (cache[i].used && cache[i].world == world && cache[i].entity == entity && cache[i].hash == h) return &cache[i].line;
    int slot = cache_next++ % CACHE_N;
    if (cache[slot].used) SplineLine_Free(&cache[slot].line);
    cache[slot].used = false;
    if (!SplineLine_Build(&cache[slot].line, &w, 0.25f)) return NULL;
    cache[slot].world = world; cache[slot].entity = entity; cache[slot].hash = h; cache[slot].used = true;
    return &cache[slot].line;
}

int Spline_PointCount(const World *world, Entity entity) {
    ComponentId id = World_FindComponent(world, "Spline");
    const CSpline *s = id != COMPONENT_NONE && entity && World_IsAlive(world, entity) ? World_GetRaw(world, entity, id) : NULL;
    return s ? s->count : 0;
}

bool Spline_IsClosed(const World *world, Entity entity) {
    ComponentId id = World_FindComponent(world, "Spline");
    const CSpline *s = id != COMPONENT_NONE && entity && World_IsAlive(world, entity) ? World_GetRaw(world, entity, id) : NULL;
    return s && s->closed && s->count > 2;
}

float Spline_Length(const World *world, Entity entity) {
    const SplineLine *l = line_of(world, entity);
    return l ? l->length : 0;
}

bool Spline_PointAt(const World *world, Entity entity, float distance, Vector3 *position, Vector3 *direction) {
    const SplineLine *l = line_of(world, entity);
    if (!l || l->n == 0) return false;
    SplineLine_At(l, distance, position, direction);
    return true;
}

bool Spline_Closest(const World *world, Entity entity, Vector3 point, float *distance, Vector3 *position) {
    const SplineLine *l = line_of(world, entity);
    if (!l || l->n == 0) return false;
    Vector3 at;
    float d = SplineLine_Closest(l, point, &at);
    if (distance) *distance = d;
    if (position) *position = at;
    return true;
}

Vector3 Spline_Point(const World *world, Entity entity, int number) {
    CSpline w;
    if (!Spline_ToWorld(world, entity, &w, NULL) || number < 1 || number > w.count) return v3(0, 0, 0);
    return w.points[number - 1];
}

static CSpline *editable(World *world, Entity entity) {
    ComponentId id = World_FindComponent(world, "Spline");
    return id != COMPONENT_NONE && entity && World_IsAlive(world, entity) ? World_GetRaw(world, entity, id) : NULL;
}

static Vector3 to_local(const World *world, Entity entity, Vector3 p) {
    return Vector3Transform(p, MatrixInvert(Scene_WorldMatrix(world, entity)));
}

bool Spline_SetPoint(World *world, Entity entity, int number, Vector3 position) {
    CSpline *s = editable(world, entity);
    if (!s || number < 1 || number > s->count) return false;
    s->points[number - 1] = to_local(world, entity, position);
    return true;
}

bool Spline_AddPoint(World *world, Entity entity, Vector3 position) {
    CSpline *s = editable(world, entity);
    return s && SplineData_Insert(s, s->count, to_local(world, entity, position));
}

bool Spline_RemovePoint(World *world, Entity entity, int number) {
    CSpline *s = editable(world, entity);
    return s && SplineData_Remove(s, number - 1);
}
