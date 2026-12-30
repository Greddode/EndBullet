// Decals in the game (decal.h): placing, turning, ageing. What they look like: bench_environment.
#include "test.h"
#include "engine/decal.h"
#include "engine/scene.h"
#include <raymath.h>

static Vector3 way(World *w, Entity e, Vector3 local) {      // a direction of the decal, in the world
    Matrix m = Scene_WorldMatrix(w, e);
    return Vector3Normalize(Vector3Subtract(Vector3Transform(local, m), (Vector3){ m.m12, m.m13, m.m14 }));
}

TEST(lies_on_the_surface) {
    World *w = World_Create();
    Scene_Register(w);
    static const Vector3 normals[] = { { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 1, 0, 0 }, { 0.3f, 0.8f, -0.5f }, { 0, 0, 0 } };
    for (int i = 0; i < 6; i++) {
        Entity e = Decal_Place(w, "crack.mat", (Vector3){ 1, 2, 3 }, normals[i], 2, 40, 0);
        Vector3 want = i == 5 ? normals[0] : Vector3Normalize(normals[i]);
        CHECK(e != ENTITY_NULL && Vector3Distance(way(w, e, (Vector3){ 0, 1, 0 }), want) < 0.001f);
        CHECK(Vector3Distance(Scene_WorldPosition(w, e), (Vector3){ 1, 2, 3 }) < 0.001f);
    }
    Entity wall = Decal_Place(w, "", (Vector3){ 0 }, (Vector3){ 0, 0, 1 }, 1, 0, 0);
    CHECK(Vector3Distance(way(w, wall, (Vector3){ 0, 0, -1 }), (Vector3){ 0, 1, 0 }) < 0.001f);      // the picture's top is up
    World_Destroy(w);
}

TEST(goes_away) {
    World *w = World_Create();
    Scene_Register(w);
    Entity brief = Decal_Place(w, "", (Vector3){ 0 }, (Vector3){ 0, 1, 0 }, 1, 0, 2), stays = Decal_Place(w, "", (Vector3){ 0 }, (Vector3){ 0, 1, 0 }, 1, 0, 0);
    Decals_Update(w, 1.5f);
    CHECK(World_IsAlive(w, brief));
    Decals_Update(w, 1);
    CHECK(!World_IsAlive(w, brief) && World_IsAlive(w, stays));
    for (int i = 0; i < 600; i++) Decal_Place(w, "", (Vector3){ 0 }, (Vector3){ 0, 1, 0 }, 1, 0, 0.1f);
    for (int i = 0; i < 4; i++) Decals_Update(w, 1);
    ComponentId id = World_FindComponent(w, "Decal");
    int left = 0;
    for (Query q = World_Query(w, &id, 1); Query_Next(&q);) left++;
    CHECK(left == 1);
    World_Destroy(w);
}

int main(void) {
    RUN(lies_on_the_surface);
    RUN(goes_away);
    return TEST_RESULT();
}
