// bench_nav: what placing a building costs the navigation of a big map, with a crowd walking on it
//   bench_nav [size_m] [obstacles] [agents]
#include "engine/navmesh.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include "engine/profiler.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

static Entity make_box(World *w, PhysicsIds ids, Vector3 pos, Vector3 half) {
    Entity e = Scene_Create(w, "ground", ENTITY_NULL);
    CTransform *t = World_GetRaw(w, e, World_FindComponent(w, "Transform"));
    t->position = pos;
    CCollider *c = World_AddRaw(w, e, ids.collider);
    *c = (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = half, .layer = 1, .mask = PHYS_LAYER_ALL };
    return e;
}

static Entity place(World *w, float x, float z) {
    Entity e = Scene_Create(w, "building", ENTITY_NULL);
    CTransform *t = World_GetRaw(w, e, World_FindComponent(w, "Transform"));
    t->position = (Vector3){ x, 1, z };
    CNavObstacle *o = World_AddRaw(w, e, World_FindComponent(w, "NavObstacle"));
    *o = *(const CNavObstacle *)CNavObstacleType.defaults;
    o->shape = NAV_BLOCK_BOX; o->size = (Vector3){ 6, 2, 6 };
    return e;
}

int main(int argc, char **argv) {
    float size = argc > 1 ? (float)atof(argv[1]) : 400;
    int obstacles = argc > 2 ? atoi(argv[2]) : 300, agents = argc > 3 ? atoi(argv[3]) : 1000;
    if (getenv("BUDGET")) Navigation_SetPathBudget(atoi(getenv("BUDGET")));
    World *w = World_Create();
    Scene_Register(w);
    PhysicsWorld *p = Physics_Create(w);
    PhysicsIds ids = Physics_Register(w);
    make_box(w, ids, (Vector3){ 0, -0.5f, 0 }, (Vector3){ size / 2, 0.5f, size / 2 });
    Scene_UpdateTransforms(w);
    Physics_Sync(p);
    NavigationBakeSettings bs = NavBakeSettings_Default();
    bs.min = (Vector3){ -size / 2, -2, -size / 2 }; bs.max = (Vector3){ size / 2, 5, size / 2 };
    double t0 = GetTime();
    NavigationMesh *m = NavigationMesh_Bake(p, &bs);
    printf("bake %.0f m: %.0f ms, %d spans\n", size, (GetTime() - t0) * 1000, m ? NavigationMesh_SpanCount(m) : 0);
    if (!m) return 1;
    Navigation_SetActive(m);
    srand(7);
    for (int i = 0; i < obstacles; i++) place(w, ((float)rand() / RAND_MAX - 0.5f) * (size - 20), ((float)rand() / RAND_MAX - 0.5f) * (size - 20));
    ComponentId nav_id = World_FindComponent(w, "NavAgent"), tid = World_FindComponent(w, "Transform");
    for (int i = 0; i < agents; i++) {
        Entity e = Scene_Create(w, "u", ENTITY_NULL);
        CTransform *t = World_GetRaw(w, e, tid);
        t->position = (Vector3){ ((float)rand() / RAND_MAX - 0.5f) * (size - 20), 0, ((float)rand() / RAND_MAX - 0.5f) * (size - 20) };
        CNavAgent *a = World_AddRaw(w, e, nav_id);
        *a = *(const CNavAgent *)CNavAgentType.defaults;
        a->speed = 3; a->partial = true;
        a->target = (Vector3){ ((float)rand() / RAND_MAX - 0.5f) * (size - 20), 0, ((float)rand() / RAND_MAX - 0.5f) * (size - 20) };
        a->has_target = true;
    }
    Scene_UpdateTransforms(w);
    static Vector3 start_pos[8192];
    { int k = 0; for (Query q = World_Query(w, &nav_id, 1); Query_Next(&q) && k < 8192;) start_pos[k++] = ((const CTransform *)World_GetRaw(w, q.entity, tid))->position; }
    for (int f = 0; f < 120; f++) Navigation_Update(w, 1.0f / 30, NULL);          // settle: everyone has a path
    double sum = 0, worst = 0;
    for (int f = 0; f < 60; f++) { double a0 = GetTime(); Navigation_Update(w, 1.0f / 30, NULL); double ms = (GetTime() - a0) * 1000; sum += ms; if (ms > worst) worst = ms; }
    { int mv = 0, ar = 0, fl = 0; ComponentId na = nav_id; (void)na; for (Query q = World_Query(w, &nav_id, 1); Query_Next(&q);) { NavigationState st = Navigation_State(w, q.entity); if (st == NAV_MOVING) mv++; else if (st == NAV_ARRIVED) ar++; else if (st == NAV_FAILED) fl++; } int tot = 0, ht = 0; for (Query q = World_Query(w, &nav_id, 1); Query_Next(&q);) { tot++; ht += ((const CNavAgent *)q.data[0])->has_target; } printf("agents: %d total, %d with target; %d moving, %d arrived, %d failed\n", tot, ht, mv, ar, fl); }
    { int k = 0, moved = 0; for (Query q = World_Query(w, &nav_id, 1); Query_Next(&q) && k < 8192; k++) { Vector3 p = ((const CTransform *)World_GetRaw(w, q.entity, tid))->position; if (hypotf(p.x - start_pos[k].x, p.z - start_pos[k].z) > 2) moved++; } printf("moved more than 2 m: %d\n", moved); }
    printf("steady: avg %.2f ms, worst %.2f ms\n", sum / 60, worst);
    place(w, 0, 0);                                                                // a building goes up
    Scene_UpdateTransforms(w);
    for (int f = 0; f < 6; f++) { double a0 = GetTime(); Navigation_Update(w, 1.0f / 30, NULL); printf("  frame %d after placing: %.2f ms\n", f, (GetTime() - a0) * 1000); }
    Navigation_SetActive(NULL);
    Physics_Destroy(p);
    World_Destroy(w);
    return 0;
}
