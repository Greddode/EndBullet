// Navigation components (NavSurface, NavAgent), the active mesh, and the agent system.
#include "engine/profiler.h"
#include "engine/navmesh.h"
#include "engine/character.h"
#include "engine/scene.h"
#include "engine/network.h"
#include "engine/script.h"
#include "engine/log.h"
#include "engine/vfs.h"
#include "gameplay/game_core.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- Components ----------

static const FieldInfo surface_fields[] = {
    REFLECT_FIELD(CNavSurface, data, FIELD_ASSET, .tooltip = "The baked .navmesh file (written by Bake)"),
    REFLECT_FIELD(CNavSurface, center, FIELD_VEC3, .tooltip = "Middle of the box that is baked (world space)"),
    REFLECT_FIELD(CNavSurface, size, FIELD_VEC3, .tooltip = "Size of the box that is baked"),
    REFLECT_FIELD(CNavSurface, cell, FIELD_F32, .min = 0.1f, .max = 4, .step = 0.05f, .tooltip = "Metres per cell: smaller finds narrower gaps and takes longer"),
    REFLECT_FIELD(CNavSurface, agent_radius, FIELD_F32, .min = 0.05f, .max = 3, .step = 0.05f, .tooltip = "Radius of the agent that walks it"),
    REFLECT_FIELD(CNavSurface, agent_height, FIELD_F32, .min = 0.2f, .max = 8, .step = 0.05f, .tooltip = "Height of the agent: lower ceilings are not walkable"),
    REFLECT_FIELD(CNavSurface, step_height, FIELD_F32, .min = 0, .max = 2, .step = 0.05f, .tooltip = "The highest step an agent climbs"),
    REFLECT_FIELD(CNavSurface, max_slope, FIELD_F32, .min = 5, .max = 85, .step = 1, .tooltip = "Steepest ground in degrees"),
    REFLECT_FIELD(CNavSurface, mask, FIELD_U32, .drawer = "layers", .tooltip = "The physics layers that count as ground and obstacles"),
    REFLECT_FIELD(CNavSurface, show, FIELD_BOOL, .tooltip = "Draw the baked mesh in the editor"),
};
static const CNavSurface surface_defaults = { .data = "navmesh/navmesh.navmesh", .size = { 40, 40, 40 }, .cell = 0.5f,
    .agent_radius = 0.4f, .agent_height = 1.8f, .step_height = 0.4f, .max_slope = 46, .mask = PHYS_LAYER_ALL, .show = true };
const TypeInfo CNavSurfaceType = REFLECT_NAMED_TYPE(CNavSurface, "NavSurface", surface_fields, &surface_defaults,
    .tooltip = "Where agents can walk: the box and agent size to bake, and the baked file");

static const FieldInfo agent_fields[] = {
    REFLECT_FIELD(CNavAgent, speed, FIELD_F32, .min = 0, .max = 50, .step = 0.1f, .tooltip = "Walking speed in m/s"),
    REFLECT_FIELD(CNavAgent, stopping_distance, FIELD_F32, .min = 0, .max = 20, .step = 0.05f, .tooltip = "Arrives when this close to the target"),
    REFLECT_FIELD(CNavAgent, turn_speed, FIELD_F32, .min = 0, .max = 2000, .step = 10, .tooltip = "Degrees per second it turns to face its way (0: at once)"),
    REFLECT_FIELD(CNavAgent, face_move, FIELD_BOOL, .tooltip = "Turn to face the way it walks"),
    REFLECT_FIELD(CNavAgent, partial, FIELD_BOOL, .tooltip = "A target that cannot be reached: walk to the nearest point instead of failing"),
    REFLECT_FIELD(CNavAgent, group, FIELD_I32, .min = 0, .max = 100000, .tooltip = "0: finds its own path. Else the squad it walks with (Navigation.set_group_target)"),
    REFLECT_FIELD(CNavAgent, radius, FIELD_F32, .min = 0, .max = 10, .step = 0.05f, .tooltip = "Above 0: keeps this far from other agents with a radius"),
    REFLECT_FIELD(CNavAgent, slot, FIELD_VEC2, .tooltip = "Its place in the squad: x to the side, y ahead of the squad's target"),
};
static const CNavAgent agent_defaults = { .speed = 3.5f, .stopping_distance = 0.2f, .turn_speed = 540, .face_move = true };
const TypeInfo CNavAgentType = REFLECT_NAMED_TYPE(CNavAgent, "NavAgent", agent_fields, &agent_defaults,
    .tooltip = "Walks its entity to a target along the navigation mesh");

static const char *const block_names[] = { "Box", "Cylinder" };
static const FieldInfo obstacle_fields[] = {
    REFLECT_FIELD(CNavObstacle, shape, FIELD_ENUM, .enum_names = block_names, .enum_count = 2, .tooltip = "Box or upright cylinder"),
    REFLECT_FIELD(CNavObstacle, size, FIELD_VEC3, .tooltip = "Box: full extents. Cylinder: x is the diameter, y the height"),
    REFLECT_FIELD(CNavObstacle, offset, FIELD_VEC3, .tooltip = "Centre of the shape, in the entity's own space"),
    REFLECT_FIELD(CNavObstacle, margin, FIELD_F32, .min = 0, .max = 10, .step = 0.05f, .tooltip = "Extra clearance around it"),
    REFLECT_FIELD(CNavObstacle, enabled, FIELD_BOOL, .tooltip = "Off: it stops blocking (an open door)"),
    REFLECT_FIELD(CNavObstacle, show, FIELD_BOOL, .tooltip = "Draw its shape in the editor"),
};
static const CNavObstacle obstacle_defaults = { .shape = NAV_BLOCK_BOX, .size = { 1, 1, 1 }, .enabled = true, .show = true };
const TypeInfo CNavObstacleType = REFLECT_NAMED_TYPE(CNavObstacle, "NavObstacle", obstacle_fields, &obstacle_defaults,
    .tooltip = "Blocks the navigation mesh where it stands: agents walk around it, even when it moves");

void Navigation_Register(World *world) {
    World_RegisterComponent(world, &CNavObstacleType);
    World_RegisterComponent(world, &CNavSurfaceType);
    World_RegisterComponent(world, &CNavAgentType);
}

// ---------- The active mesh ----------

static NavigationMesh *active;

void Navigation_SetActive(NavigationMesh *navigation_mesh) {
    if (active == navigation_mesh) return;
    NavigationMesh_Free(active);
    active = navigation_mesh;
}
const NavigationMesh *Navigation_Active(void) { return active; }
NavigationMesh *Navigation_TakeActive(void) { NavigationMesh *m = active; active = NULL; return m; }

static const CNavSurface *first_surface(World *world, Entity *owner) {
    ComponentId id = World_FindComponent(world, "NavSurface");
    if (id == COMPONENT_NONE) return NULL;
    ComponentId ids[1] = { id };
    for (Query q = World_Query(world, ids, 1); Query_Next(&q);) {
        if (owner) *owner = q.entity;
        return q.data[0];
    }
    return NULL;
}

bool Navigation_LoadScene(World *world, const char *root) {
    const CNavSurface *s = first_surface(world, NULL);
    if (!s || !s->data[0]) return false;
    char path[1100];
    snprintf(path, sizeof path, "%s%s%s", root ? root : "", root && root[0] ? "/" : "", s->data);
    if (!VirtualFiles_Exists(path)) { Log_Info("NavSurface: %s is not baked yet (Bake it in the editor, or Navigation.bake() in a script)", s->data); return false; }
    NavigationMesh *navigation_mesh = NavigationMesh_Load(path);
    if (!navigation_mesh) return false;
    NavigationMesh_SetFromLevel(navigation_mesh);
    Navigation_SetActive(navigation_mesh);
    return true;
}

bool Navigation_BakeScene(World *world, PhysicsWorld *physics, NavigationMesh **out) {
    Entity owner = ENTITY_NULL;
    const CNavSurface *s = first_surface(world, &owner);
    NavigationBakeSettings b = NavBakeSettings_Default();
    if (s) {
        Vector3 c = s->center;
        b.min = (Vector3){ c.x - s->size.x * 0.5f, c.y - s->size.y * 0.5f, c.z - s->size.z * 0.5f };
        b.max = (Vector3){ c.x + s->size.x * 0.5f, c.y + s->size.y * 0.5f, c.z + s->size.z * 0.5f };
        b.cell = s->cell; b.agent_radius = s->agent_radius; b.agent_height = s->agent_height;
        b.step_height = s->step_height; b.max_slope = s->max_slope * 0.01745329252f; b.mask = s->mask;
    }
    Scene_UpdateTransforms(world);
    Physics_Sync(physics);
    NavigationMesh *navigation_mesh = NavigationMesh_Bake(physics, &b);
    if (!navigation_mesh) return false;
    if (out) *out = navigation_mesh; else Navigation_SetActive(navigation_mesh);
    return true;
}

// ---------- Obstacles ----------

// Makes a list that is kept between frames hold at least n items
static bool room_for(void **list, int *cap, int n, size_t item) {
    if (n <= *cap) return true;
    int more = *cap ? *cap : 256;
    while (more < n) more *= 2;
    void *grown = realloc(*list, item * (size_t)more);
    if (!grown) { Log_Error("Navigation: out of memory"); return false; }
    *list = grown;
    *cap = more;
    return true;
}

static uint64_t fnv(uint64_t h, const void *data, size_t n) {
    const unsigned char *p = data;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

// The world-space shape of an obstacle entity; false if it cannot be placed
static bool obstacle_block(World *world, Entity entity, const CNavObstacle *o, ComponentId wt_id, NavBlock *out) {
    const CWorldTransform *wt = wt_id == COMPONENT_NONE ? NULL : World_GetRaw(world, entity, wt_id);
    if (!wt) return false;
    Matrix m = wt->matrix;
    Vector3 sc = { Vector3Length((Vector3){ m.m0, m.m1, m.m2 }), Vector3Length((Vector3){ m.m4, m.m5, m.m6 }),
                   Vector3Length((Vector3){ m.m8, m.m9, m.m10 }) };
    if (sc.x < 1e-6f || sc.y < 1e-6f || sc.z < 1e-6f) return false;
    Matrix r = m;                                  // strip the scale to get the rotation
    r.m0 /= sc.x; r.m1 /= sc.x; r.m2 /= sc.x; r.m4 /= sc.y; r.m5 /= sc.y; r.m6 /= sc.y; r.m8 /= sc.z; r.m9 /= sc.z; r.m10 /= sc.z;
    Vector3 off = { o->offset.x * sc.x, o->offset.y * sc.y, o->offset.z * sc.z };
    Quaternion q = QuaternionNormalize(QuaternionFromMatrix(r));
    Vector3 c = Vector3Add((Vector3){ m.m12, m.m13, m.m14 }, Vector3RotateByQuaternion(off, q));
    out->shape = o->shape == NAV_BLOCK_CYLINDER ? NAV_BLOCK_CYLINDER : NAV_BLOCK_BOX;
    out->center = c;
    out->rotation = q;
    out->margin = o->margin;
    if (out->shape == NAV_BLOCK_CYLINDER) out->half = (Vector3){ fabsf(o->size.x * 0.5f * fmaxf(sc.x, sc.z)), fabsf(o->size.y * 0.5f * sc.y), 0 };
    else out->half = (Vector3){ fabsf(o->size.x * 0.5f * sc.x), fabsf(o->size.y * 0.5f * sc.y), fabsf(o->size.z * 0.5f * sc.z) };
    return true;
}

bool Navigation_ApplyObstacles(World *world, NavigationMesh *navigation_mesh) {
    if (!world || !navigation_mesh) return false;
    ComponentId oid = World_FindComponent(world, "NavObstacle"), wt = World_FindComponent(world, "WorldTransform");
    static NavBlock *list;
    static uint64_t *keys;
    static int list_cap, keys_cap;
    int n = 0;
    uint64_t sig = 14695981039346656037ull;
    if (oid != COMPONENT_NONE) {
        ComponentId ids[1] = { oid };
        for (Query q = World_Query(world, ids, 1); Query_Next(&q);) {
            const CNavObstacle *o = q.data[0];
            if (!o->enabled || !World_IsAlive(world, q.entity)) continue;
            if (!room_for((void **)&list, &list_cap, n + 1, sizeof *list) || !room_for((void **)&keys, &keys_cap, n + 1, sizeof *keys)) break;
            if (!obstacle_block(world, q.entity, o, wt, &list[n])) continue;
            // Positions are rounded to a centimetre so a resting body does not flicker the signature
            float key[11] = { roundf(list[n].center.x * 100), roundf(list[n].center.y * 100), roundf(list[n].center.z * 100),
                              roundf(list[n].rotation.x * 1000), roundf(list[n].rotation.y * 1000), roundf(list[n].rotation.z * 1000),
                              roundf(list[n].half.x * 100), roundf(list[n].half.y * 100), roundf(list[n].half.z * 100),
                              roundf(list[n].margin * 100), (float)list[n].shape };
            sig = fnv(sig, key, sizeof key);
            keys[n] = fnv(14695981039346656037ull, key, sizeof key);
            n++;
        }
    }
    sig = fnv(sig, &n, sizeof n);
    if (sig == 0) sig = 1;
    if (NavigationMesh_BlockSignature(navigation_mesh) == sig) return false;
    NavigationMesh_SetBlocks(navigation_mesh, list, keys, n);         // only the obstacles that came or went are touched
    NavigationMesh_SetBlockSignature(navigation_mesh, sig);
    return true;
}

bool Navigation_SetObstacle(World *world, Entity entity, bool enabled) {
    ComponentId id = World_FindComponent(world, "NavObstacle");
    CNavObstacle *o = id == COMPONENT_NONE || !World_IsAlive(world, entity) ? NULL : World_GetRaw(world, entity, id);
    if (!o) return false;
    o->enabled = enabled;
    return true;
}

// ---------- Agents ----------

static CNavAgent *agent_of(World *world, Entity entity) {
    ComponentId id = World_FindComponent(world, "NavAgent");
    return id == COMPONENT_NONE || !World_IsAlive(world, entity) ? NULL : World_GetRaw(world, entity, id);
}

bool Navigation_SetTarget(World *world, Entity entity, Vector3 target) {
    CNavAgent *a = agent_of(world, entity);
    if (!a) return false;
    a->target = target;
    a->has_target = true;
    a->own_way = true;
    a->state = NAV_MOVING;
    a->path_count = a->path_index = 0;
    a->stuck_time = 0;
    return true;
}

void Navigation_Stop(World *world, Entity entity) {
    CNavAgent *a = agent_of(world, entity);
    if (!a) return;
    a->has_target = false;
    a->state = NAV_IDLE;
    a->path_count = a->path_index = 0;
}

NavigationState Navigation_State(const World *world, Entity entity) {
    ComponentId id = World_FindComponent(world, "NavAgent");
    if (id == COMPONENT_NONE || !World_IsAlive(world, entity)) return NAV_IDLE;
    const CNavAgent *a = World_GetRaw((World *)world, entity, id);
    return a ? (NavigationState)a->state : NAV_IDLE;
}

static float flat_dist(Vector3 a, Vector3 b) { return hypotf(a.x - b.x, a.z - b.z); }

static ComponentId c_transform, c_controller, c_agent;      // looked up once a frame

static void finish(World *world, struct ScriptVM *vm, Entity entity, CNavAgent *a, NavigationState st) {
    a->state = st;
    a->has_target = false;
    a->path_count = a->path_index = 0;
    CCharacter *cc = World_GetRaw(world, entity, c_controller);
    if (cc) cc->move = (Vector3){ 0 };
    const char *method = st == NAV_ARRIVED ? "on_nav_arrived" : "on_nav_failed";
    GameCore_EmitEntities(st == NAV_ARRIVED ? "nav.arrived" : "nav.failed", entity, ENTITY_NULL);
    if (vm) ScriptVM_CallMethod(vm, entity, method, ENTITY_NULL);
}

// ---------- Squads: one flow field each ----------

typedef struct { int id; Vector3 target; float fx, fz; NavFlow *flow; unsigned advanced; } Group;
struct NavGroups { int count, cap; Group *list; };
static unsigned frame_no;               // counts Navigation_Update calls, so a flow field is searched on once a frame, not once an agent
static NavGroups groups;

static Group *group_find(int id) {
    for (int i = 0; i < groups.count; i++) if (groups.list[i].id == id) return &groups.list[i];
    return NULL;
}

// Forgets the squads nobody walks with any more, so that a game may number each order's squad anew
static void groups_tidy(World *world) {
    ComponentId id = World_FindComponent(world, "NavAgent");
    bool *walked = calloc((size_t)groups.count + 1, sizeof *walked);
    if (!walked) return;
    for (Query q = World_Query(world, &id, 1); Query_Next(&q);) {
        const CNavAgent *a = q.data[0];
        Group *g = a->has_target && !a->own_way && a->group ? group_find(a->group) : NULL;
        if (g) walked[g - groups.list] = true;
    }
    int n = 0;
    for (int i = 0; i < groups.count; i++) {
        if (walked[i]) groups.list[n++] = groups.list[i];
        else NavFlow_Free(groups.list[i].flow);
    }
    groups.count = n;
    free(walked);
}

static Group *group_make(World *world, int id) {
    Group *g = group_find(id);
    if (g) return g;
    if (groups.count == groups.cap) groups_tidy(world);
    if (!room_for((void **)&groups.list, &groups.cap, groups.count + 1, sizeof *groups.list)) return NULL;
    groups.list[groups.count] = (Group){ .id = id };
    return &groups.list[groups.count++];
}

static void groups_free(NavGroups *of) {
    for (int i = 0; i < of->count; i++) NavFlow_Free(of->list[i].flow);
    free(of->list);
    *of = (NavGroups){ 0 };
}

NavGroups *Navigation_TakeGroups(void) {
    NavGroups *taken = groups.count ? malloc(sizeof *taken) : NULL;
    if (!taken) return NULL;
    *taken = groups;
    groups = (NavGroups){ 0 };
    return taken;
}

void Navigation_FreeGroups(NavGroups *taken) {
    if (!taken) return;
    groups_free(taken);
    free(taken);
}

void Navigation_SetGroups(NavGroups *put) {
    groups_free(&groups);
    if (put) groups = *put;
    free(put);
}

int Navigation_ListGroups(const NavGroups *taken, NavGroupTarget *out, int max) {
    const NavGroups *of = taken ? taken : &groups;
    for (int i = 0; i < of->count && i < max; i++)
        out[i] = (NavGroupTarget){ of->list[i].id, of->list[i].target, { of->list[i].fx, of->list[i].fz } };
    return of->count;
}

NavGroups *Navigation_MakeGroups(const NavGroupTarget *list, int count) {
    NavGroups *made = count > 0 ? calloc(1, sizeof *made) : NULL;
    if (made && !room_for((void **)&made->list, &made->cap, count, sizeof *made->list)) { free(made); return NULL; }
    for (int i = 0; made && i < count; i++)                            // the flow fields are made when they are needed
        made->list[made->count++] = (Group){ .id = list[i].group, .target = list[i].target, .fx = list[i].facing.x, .fz = list[i].facing.y };
    return made;
}

static Vector3 slot_point(const Group *g, const CNavAgent *a) {
    // side = (-fz, fx), ahead = (fx, fz)
    return (Vector3){ g->target.x - g->fz * a->slot.x + g->fx * a->slot.y, g->target.y, g->target.z + g->fx * a->slot.x + g->fz * a->slot.y };
}

int Navigation_SetGroupTarget(World *world, int group, Vector3 target) {
    ComponentId id = World_FindComponent(world, "NavAgent");
    ComponentId tid = World_FindComponent(world, "Transform");
    if (id == COMPONENT_NONE || group == 0) return 0;
    ComponentId ids[2] = { id, tid };
    float cx = 0, cz = 0;
    int n = 0;
    for (Query q = World_Query(world, ids, 2); Query_Next(&q);) {
        if (((const CNavAgent *)q.data[0])->group != group) continue;
        cx += ((const CTransform *)q.data[1])->position.x; cz += ((const CTransform *)q.data[1])->position.z; n++;
    }
    Group *g = n ? group_make(world, group) : NULL;
    if (!g) return 0;
    float dx = target.x - cx / (float)n, dz = target.z - cz / (float)n, len = hypotf(dx, dz);
    g->fx = len > 1e-3f ? dx / len : 0; g->fz = len > 1e-3f ? dz / len : 1;     // the squad faces the way it goes
    g->target = target;
    NavFlow_Free(g->flow);
    g->flow = NULL;                                  // made when the first agent needs it, inside the frame's search budget
    for (Query q = World_Query(world, ids, 2); Query_Next(&q);) {
        CNavAgent *a = q.data[0];
        if (a->group != group) continue;
        a->target = slot_point(g, a);
        a->has_target = true;
        a->own_way = false;
        a->state = NAV_MOVING;
        a->path_count = a->path_index = 0;
        a->stuck_time = 0;
    }
    return n;
}

// ---------- Keeping agents apart ----------

typedef struct { Entity e; CTransform *t; CNavAgent *a; bool moving, edge; } Body;

// A grid of the bodies' positions, rebuilt each pass
typedef struct { int *start, *items; int w, h; float x0, z0, size; } Grid;

static bool grid_build(Grid *gr, const Body *b, int n, float size, int **buf_start, int **buf_items, int *cap_start, int *cap_items) {
    float x0 = 1e30f, z0 = 1e30f, x1 = -1e30f, z1 = -1e30f;
    for (int i = 0; i < n; i++) {
        float x = b[i].t->position.x, z = b[i].t->position.z;
        x0 = fminf(x0, x); x1 = fmaxf(x1, x); z0 = fminf(z0, z); z1 = fmaxf(z1, z);
    }
    gr->size = size;
    while ((int)((x1 - x0) / gr->size) + 1 > 512 || (int)((z1 - z0) / gr->size) + 1 > 512) gr->size *= 2;
    gr->x0 = x0; gr->z0 = z0;
    gr->w = (int)((x1 - x0) / gr->size) + 1; gr->h = (int)((z1 - z0) / gr->size) + 1;
    int cells = gr->w * gr->h;
    if (*cap_start < cells + 1) { free(*buf_start); *buf_start = malloc(sizeof(int) * (size_t)(cells + 1)); *cap_start = *buf_start ? cells + 1 : 0; }
    if (*cap_items < n) { free(*buf_items); *buf_items = malloc(sizeof(int) * (size_t)n); *cap_items = *buf_items ? n : 0; }
    if (!*buf_start || !*buf_items) return false;
    gr->start = *buf_start; gr->items = *buf_items;
    memset(gr->start, 0, sizeof(int) * (size_t)(cells + 1));
    for (int i = 0; i < n; i++) {
        int cx = (int)((b[i].t->position.x - x0) / gr->size), cz = (int)((b[i].t->position.z - z0) / gr->size);
        gr->start[cz * gr->w + cx + 1]++;
    }
    for (int c = 0; c < cells; c++) gr->start[c + 1] += gr->start[c];
    static int fill[512 * 512];
    memcpy(fill, gr->start, sizeof(int) * (size_t)cells);
    for (int i = 0; i < n; i++) {
        int cx = (int)((b[i].t->position.x - x0) / gr->size), cz = (int)((b[i].t->position.z - z0) / gr->size);
        gr->items[fill[cz * gr->w + cx]++] = i;
    }
    return true;
}

// Agents with a radius that overlap are pushed apart: two walkers share the push, a walker and one standing still 70 / 30.
// A push that would leave the mesh is dropped.
static void separate_pass(const Body *b, int n, float max_radius, const NavigationMesh *m) {
    static int *bs, *bi, cs, ci;
    Grid gr;
    if (n < 2 || !grid_build(&gr, b, n, fmaxf(2 * max_radius, 0.25f), &bs, &bi, &cs, &ci)) return;
    for (int i = 0; i < n; i++) {
        CTransform *ti = b[i].t;
        int cx = (int)((ti->position.x - gr.x0) / gr.size), cz = (int)((ti->position.z - gr.z0) / gr.size);
        for (int oz = -1; oz <= 1; oz++) for (int ox = -1; ox <= 1; ox++) {
            int x = cx + ox, z = cz + oz;
            if (x < 0 || z < 0 || x >= gr.w || z >= gr.h) continue;
            for (int k = gr.start[z * gr.w + x]; k < gr.start[z * gr.w + x + 1]; k++) {
                int j = gr.items[k];
                if (j <= i) continue;
                CTransform *tj = b[j].t;
                float dx = ti->position.x - tj->position.x, dz = ti->position.z - tj->position.z;
                float want = b[i].a->radius + b[j].a->radius, d2 = dx * dx + dz * dz;
                if (d2 >= want * want || fabsf(ti->position.y - tj->position.y) > 2.0f) continue;
                float d = sqrtf(d2), over = want - d;
                if (d < 1e-4f) { dx = 1; dz = 0; d = 1; }          // exactly together: any way apart
                float ux = dx / d, uz = dz / d;
                float wi = b[i].moving == b[j].moving ? 0.5f : (b[i].moving ? 0.7f : 0.3f);
                Vector3 pi = { ti->position.x + ux * over * wi, ti->position.y, ti->position.z + uz * over * wi };
                Vector3 pj = { tj->position.x - ux * over * (1 - wi), tj->position.y, tj->position.z - uz * over * (1 - wi) };
                if (b[i].edge || b[j].edge) {             // beside a wall: a push must not leave the mesh
                    float reach = Navigation_CellSize() * 0.75f;
                    Vector3 q;
                    bool oki = NavigationMesh_Nearest(m, pi, reach, &q), okj = NavigationMesh_Nearest(m, pj, reach, &q);
                    if (oki && !okj) { pi = (Vector3){ ti->position.x + ux * over, ti->position.y, ti->position.z + uz * over }; oki = NavigationMesh_Nearest(m, pi, reach, &q); }
                    else if (okj && !oki) { pj = (Vector3){ tj->position.x - ux * over, tj->position.y, tj->position.z - uz * over }; okj = NavigationMesh_Nearest(m, pj, reach, &q); }
                    if (oki) { ti->position.x = pi.x; ti->position.z = pi.z; }
                    if (okj) { tj->position.x = pj.x; tj->position.z = pj.z; }
                } else {
                    ti->position.x = pi.x; ti->position.z = pi.z;
                    tj->position.x = pj.x; tj->position.z = pj.z;
                }
            }
        }
    }
}

// Moved sideways from 'was': up or down as much as the floor is there
static void follow_floor(CTransform *t, Vector3 was) {
    float from, to;
    if (Navigation_GroundHeight(was, &from) && Navigation_GroundHeight((Vector3){ t->position.x, was.y, t->position.z }, &to)) t->position.y = was.y + to - from;
}

// Agents with a radius that overlap are pushed apart, in a few passes (a push ripples through a dense crowd). Where the
// result would leave the mesh the agent is put back on its edge.
static void separate(const Body *b, int n, float max_radius) {
    static Vector3 *before;
    static int before_cap;
    if (!room_for((void **)&before, &before_cap, n, sizeof *before)) return;
    const NavigationMesh *m = Navigation_Active();
    for (int i = 0; i < n; i++) { before[i] = b[i].t->position; ((Body *)b)[i].edge = m ? NavigationMesh_NearEdge(m, before[i]) : false; }
    for (int pass = 0; pass < 6; pass++) separate_pass(b, n, max_radius, m);
    float cell = Navigation_CellSize();
    for (int i = 0; i < n; i++) {
        if (b[i].t->position.x == before[i].x && b[i].t->position.z == before[i].z) continue;
        follow_floor(b[i].t, before[i]);
        if (!m) continue;
        Vector3 p = b[i].t->position, q;
        if (NavigationMesh_Contains(m, p)) continue;          // still on the mesh, also in the corners of a cell
        if (NavigationMesh_Nearest(m, p, cell * 3, &q)) {                    // pushed off it: back to its edge (not onto one point)
            float dx = p.x - q.x, dz = p.z - q.z, L = hypotf(dx, dz), k = L > cell * 0.45f ? cell * 0.45f / L : 1;
            b[i].t->position.x = q.x + dx * k; b[i].t->position.z = q.z + dz * k;
            follow_floor(b[i].t, before[i]);
        }
        else b[i].t->position = before[i];
    }
}

static int path_budget = 3000, path_spent;
static bool path_waiting;               // an agent was turned away this frame

void Navigation_SetPathBudget(int spans) { path_budget = spans; }

static float walk_dt;
// One step of an agent along a flat unit direction; 'dist' is how far the point it heads for is, 'to_y' that point's height
// (only for where there is no floor to stand on: else it stays on the floor all the way)
static void walk(World *world, Entity entity, CNavAgent *a, CTransform *t, float dx, float dz, float dist, float to_y) {
    CCharacter *cc = World_GetRaw(world, entity, c_controller);
    if (cc) {                                     // the controller does the walking
        float f = cc->walk_speed > 0 ? fminf(1.0f, a->speed / cc->walk_speed) : 1.0f;
        cc->move = (Vector3){ dx * f, 0, dz * f };
        cc->run = false;
        return;
    }
    float dt = walk_dt;
    float step = fminf(a->speed * dt, dist);
    float k = dist > 1e-5f ? step / dist : 1.0f;
    float py = t->position.y;
    t->position.x += dx * step;
    t->position.z += dz * step;
    float floor_y;
    if (Navigation_GroundHeight((Vector3){ t->position.x, py, t->position.z }, &floor_y)) {
        float most = step * 4;                    // steeper than any floor: an agent that starts off the floor comes to it without a jump
        t->position.y += fminf(fmaxf(floor_y - py, -most), most);
    } else t->position.y += (to_y - py) * k;
    if (a->face_move) {
        Quaternion to = QuaternionFromAxisAngle((Vector3){ 0, 1, 0 }, atan2f(-dx, -dz));
        if (a->turn_speed <= 0) t->rotation = to;
        else {
            float ang = 2.0f * acosf(fminf(1.0f, fabsf(t->rotation.x * to.x + t->rotation.y * to.y + t->rotation.z * to.z + t->rotation.w * to.w)));
            float max_turn = a->turn_speed * 0.01745329252f * dt;
            t->rotation = ang <= max_turn ? to : QuaternionSlerp(t->rotation, to, max_turn / ang);
        }
    }
}

static void update_grouped(World *world, struct ScriptVM *vm, Entity entity, CNavAgent *a, CTransform *t, Group *g) {
    Vector3 pos = t->position;
    const NavigationMesh *m = Navigation_Active();
    if (!m) { finish(world, vm, entity, a, NAV_FAILED); return; }
    float dist = flat_dist(pos, a->target);
    if (dist <= a->stopping_distance && fabsf(pos.y - a->target.y) < 2.0f) { finish(world, vm, entity, a, NAV_ARRIVED); return; }
    if (!NavFlow_Current(g->flow, m)) {
        if (path_budget > 0 && path_spent >= path_budget) {      // this frame's searching is used up: stand
            path_waiting = true;
            return;
        }
        NavFlow_Free(g->flow);
        g->flow = NavFlow_Build(m, g->target);
        if (!g->flow) { finish(world, vm, entity, a, NAV_FAILED); return; }
        path_spent += 1;
    }
    if (!NavFlow_Done(g->flow)) {                  // still being searched: some of it each frame, the budget permitting (always a little, so a late group still moves)
        if (g->advanced != frame_no) {
            g->advanced = frame_no;
            int room = path_budget > 0 ? path_budget - path_spent : 1 << 30;
            path_spent += NavFlow_Advance(g->flow, m, room > 150 ? room : 150);
        }
        if (!NavFlow_Reaches(g->flow, m, pos)) return;          // the search has not got to this agent yet: it waits
    }
    Vector3 dir = { 0 };
    bool direct = dist <= 6.0f && Navigation_WalkableLine(pos, a->target);      // near its slot: straight there
    if (!direct) {
        if (!NavFlow_Direction(g->flow, m, pos, &dir)) { finish(world, vm, entity, a, NAV_FAILED); return; }
        direct = dir.x == 0 && dir.z == 0;                                      // already at the goal's own span
    }
    float dx = a->target.x - pos.x, dz = a->target.z - pos.z, d = hypotf(dx, dz);
    if (direct) { if (d < 1e-5f) return; dir = (Vector3){ dx / d, 0, dz / d }; }
    walk(world, entity, a, t, dir.x, dir.z, direct ? d : 1e9f, direct ? a->target.y : pos.y);
}

// A path starts at the middle of the agent's own cell, which may lie behind it: goes on from where it stands if it can
static int skip_start(CNavAgent *a, Vector3 pos, int n, float cell) {
    if (n == 1) {                                   // the target is in this very cell
        if (flat_dist(a->path[0], a->target) <= cell * 0.75f && Navigation_WalkableLine(pos, a->target)) { a->path[0].x = a->target.x; a->path[0].z = a->target.z; }
        return 0;
    }
    if (Navigation_WalkableLine(pos, a->path[1])) return 1;
    Vector3 s = a->path[0], e = a->path[1];         // round a corner: at least not back to the middle, but to the next cell on the way
    float len = flat_dist(s, e);
    if (len > cell) {
        float k = cell / len;
        Vector3 next = { s.x + (e.x - s.x) * k, s.y, s.z + (e.z - s.z) * k };
        Navigation_GroundHeight(next, &next.y);
        if (Navigation_WalkableLine(pos, next) && Navigation_WalkableLine(next, e)) a->path[0] = next;
    }
    return 0;
}

static void update_agent(World *world, struct ScriptVM *vm, Entity entity, CNavAgent *a, float dt) {
    CTransform *t = World_GetRaw(world, entity, c_transform);
    if (!t || !a->has_target) return;
    Group *grp = a->group && !a->own_way ? group_find(a->group) : NULL;
    if (grp) { update_grouped(world, vm, entity, a, t, grp); return; }
    Vector3 pos = t->position;
    if (!Navigation_Ready()) { finish(world, vm, entity, a, NAV_FAILED); return; }
    float cell = Navigation_CellSize();
    if (flat_dist(pos, a->target) <= a->stopping_distance && fabsf(pos.y - a->target.y) < 2.0f) { finish(world, vm, entity, a, NAV_ARRIVED); return; }
    bool fresh = false;
    if (a->path_count > 0 && a->block_version != Navigation_BlockVersion()) {       // an obstacle moved: look again, if it was anywhere near the way
        if (NavigationMesh_ChangedAlong(Navigation_Active(), a->block_version, pos, a->path + a->path_index, a->path_count - a->path_index)) a->path_count = a->path_index = 0;
        else a->block_version = Navigation_BlockVersion();
    }
    if (a->path_index >= a->path_count) {         // no path yet, or the walked one ran out
        if (path_budget > 0 && path_spent >= path_budget) {      // this frame's searching is used up
            CCharacter *wait = World_GetRaw(world, entity, c_controller);
            if (wait) wait->move = (Vector3){ 0 };
            path_waiting = true;
            return;
        }
        int searched = 0;
        int n = Navigation_FindPath(pos, a->target, a->partial, a->path, NAV_AGENT_PATH, &searched);
        path_spent += searched + 1;
        if (n < 1) { finish(world, vm, entity, a, NAV_FAILED); return; }
        a->path_count = n;
        a->path_index = skip_start(a, pos, n, cell);
        a->block_version = Navigation_BlockVersion();
        a->best_dist = 1e9f;
        a->stuck_time = 0;
        fresh = true;
    }
    float reach = fmaxf(0.12f, a->speed * dt);
    while (a->path_index < a->path_count && flat_dist(pos, a->path[a->path_index]) <= reach) { a->path_index++; a->best_dist = 1e9f; }
    if (a->path_index >= a->path_count) {
        if (!fresh) { a->path_count = a->path_index = 0; return; }       // the path was cut short: look again next frame
        // The path ends where the mesh does: the agent is as near as it can get
        Vector3 end = a->path[a->path_count - 1];
        bool close = flat_dist(end, a->target) <= a->stopping_distance + 2 * cell;
        finish(world, vm, entity, a, close || a->partial ? NAV_ARRIVED : NAV_FAILED);
        return;
    }
    Vector3 wp = a->path[a->path_index];
    float dx = wp.x - pos.x, dz = wp.z - pos.z, dist = hypotf(dx, dz);
    if (dist < a->best_dist - 0.02f) { a->best_dist = dist; a->stuck_time = 0; }
    else if ((a->stuck_time += dt) > 1.0f) {      // not getting closer: look for another way, then give up
        if (a->stuck_time > 3.0f) { finish(world, vm, entity, a, NAV_FAILED); return; }
        a->path_count = a->path_index = 0;
        return;
    }
    if (dist < 1e-5f) return;
    dx /= dist; dz /= dist;
    walk(world, entity, a, t, dx, dz, dist, wp.y);
}

static void update_agents(World *world, float dt, struct ScriptVM *vm) {
    ComponentId id = World_FindComponent(world, "NavAgent");
    if (active) Navigation_ApplyObstacles(world, active);
    NavTiles_ApplyObstacles(world);
    if (id == COMPONENT_NONE || dt <= 0) return;
    static Entity *list;
    static int list_cap;
    int n = 0;
    ComponentId ids[1] = { id };
    for (Query q = World_Query(world, ids, 1); Query_Next(&q);) {
        if (!((const CNavAgent *)q.data[0])->has_target) continue;
        if (!room_for((void **)&list, &list_cap, n + 1, sizeof *list)) break;
        list[n++] = q.entity;
    }
    static int first;                             // where the last frame ran out of searching
    walk_dt = dt;
    c_transform = World_FindComponent(world, "Transform");
    c_controller = World_FindComponent(world, "CharacterController");
    c_agent = id;
    path_spent = 0;
    path_waiting = false;
    frame_no++;
    int start = n ? first % n : 0, next = 0;
    for (int k = 0; k < n; k++) {                 // scripts may destroy entities, so look each one up again
        int i = (start + k) % n;
        CNavAgent *a = World_IsAlive(world, list[i]) ? World_GetRaw(world, list[i], c_agent) : NULL;
        if (!a || Network_IsRemote(world, list[i])) continue;
        bool waited = path_waiting;
        update_agent(world, vm, list[i], a, dt);
        if (path_waiting && !waited) next = i;    // that one goes first next frame
    }
    first = next;
    // Agents with a radius keep apart (after everyone has moved)
    static Body *bodies;
    static int bodies_cap;
    int nb = 0;
    float max_r = 0;
    ComponentId tid = c_transform, cid = c_controller;
    ComponentId bids[2] = { id, tid };
    for (Query q = World_Query(world, bids, 2); Query_Next(&q);) {
        CNavAgent *a = q.data[0];
        if (a->radius <= 0 || (cid != COMPONENT_NONE && World_Has(world, q.entity, cid))) continue;
        if (!room_for((void **)&bodies, &bodies_cap, nb + 1, sizeof *bodies)) break;
        bodies[nb++] = (Body){ .e = q.entity, .t = q.data[1], .a = a, .moving = a->has_target };
        if (a->radius > max_r) max_r = a->radius;
    }
    if (nb > 1) separate(bodies, nb, max_r);
}

void Navigation_Update(World *world, float dt, struct ScriptVM *vm) {
    PROFILE_ZONE(z, "Nav");
    Profiler_Begin(z);
    update_agents(world, dt, vm);
    Profiler_End(z);
}
