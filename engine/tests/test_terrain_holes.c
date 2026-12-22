// Terrain holes, the surface under a point, and 16-bit heightmaps. No window needed.
#include "test.h"
#include "engine/terrain.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include "engine/savefile.h"
#include "engine/log.h"
#include "test_files.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DIR "test_terrain_holes_tmp"

static Terrain *flat(float h) {
    Terrain *terrain = Terrain_Create(64, 1.0f);
    for (int z = 0; z <= 64; z++)
        for (int x = 0; x <= 64; x++) Terrain_SetSample(terrain, x, z, h);
    return terrain;
}

TEST(set_and_query_holes) {
    Terrain *terrain = flat(2);
    CHECK_EQ_INT(Terrain_HoleCount(terrain), 0);
    CHECK(!Terrain_IsHole(terrain, 10.5f, 10.5f));
    Terrain_SetHole(terrain, 10, 10, true);
    Terrain_SetHole(terrain, 10, 10, true);                              // again: still one
    CHECK_EQ_INT(Terrain_HoleCount(terrain), 1);
    CHECK(Terrain_IsHole(terrain, 10.5f, 10.5f) && Terrain_IsHole(terrain, 10.99f, 10.01f));
    CHECK(!Terrain_IsHole(terrain, 11.01f, 10.5f) && !Terrain_IsHole(terrain, 9.99f, 10.5f));
    CHECK(Terrain_GetHole(terrain, 10, 10) && !Terrain_GetHole(terrain, 11, 10));
    CHECK_NEAR(Terrain_HeightAt(terrain, 10.5f, 10.5f), 2, 1e-5);        // the ground it would have had
    Terrain_SetHole(terrain, -1, 5, true);                               // outside: ignored
    Terrain_SetHole(terrain, 64, 5, true);                               // the far edge has no cell
    CHECK_EQ_INT(Terrain_HoleCount(terrain), 1);
    CHECK(!Terrain_IsHole(terrain, -3, 5) && !Terrain_IsHole(terrain, 500, 5));
    Terrain_SetHole(terrain, 10, 10, false);
    CHECK_EQ_INT(Terrain_HoleCount(terrain), 0);
    Terrain_Free(terrain);
}

TEST(brush_cuts_and_fills_with_undo) {
    Terrain *terrain = flat(1);
    TerrainBrush b = { .op = TERRAIN_BRUSH_HOLE, .center = { 20, 20 }, .radius = 3.0f };
    Terrain_BeginEdit(terrain);
    Terrain_ApplyBrush(terrain, &b, 0.016f);
    TerrainUndo *cut = Terrain_EndEdit(terrain);
    CHECK(cut != NULL);
    int n = Terrain_HoleCount(terrain);
    CHECK(n >= 24 && n <= 32);                                     // about pi * 3^2 cells, centres inside the circle
    CHECK(Terrain_IsHole(terrain, 20, 20) && Terrain_IsHole(terrain, 22.4f, 20) && !Terrain_IsHole(terrain, 23.6f, 20));
    for (int z = 0; z < 64; z++)
        for (int x = 0; x < 64; x++) {
            float dx = x + 0.5f - 20, dz = z + 0.5f - 20;
            CHECK_EQ_INT(Terrain_GetHole(terrain, x, z), dx * dx + dz * dz <= 9.0f);
        }
    Terrain_Undo(terrain, cut);
    CHECK_EQ_INT(Terrain_HoleCount(terrain), 0);
    CHECK(!Terrain_IsHole(terrain, 20, 20));
    Terrain_Redo(terrain, cut);
    CHECK_EQ_INT(Terrain_HoleCount(terrain), n);
    CHECK(Terrain_IsHole(terrain, 20, 20));
    b.op = TERRAIN_BRUSH_FILL; b.radius = 1.0f;
    Terrain_BeginEdit(terrain);
    Terrain_ApplyBrush(terrain, &b, 0.016f);
    TerrainUndo *fill = Terrain_EndEdit(terrain);
    CHECK(fill != NULL);
    CHECK(!Terrain_IsHole(terrain, 20, 20) && Terrain_IsHole(terrain, 22, 20));
    CHECK(Terrain_HoleCount(terrain) < n);
    Terrain_Undo(terrain, fill);
    CHECK_EQ_INT(Terrain_HoleCount(terrain), n);
    Terrain_FreeUndo(fill);
    Terrain_FreeUndo(cut);
    Terrain_Free(terrain);
}

TEST(rays_and_bodies_pass_through) {
    World *world = World_Create();
    Scene_Register(world);
    PhysicsWorld *physics = Physics_Create(world);
    PhysicsIds ids = Physics_Register(world);
    Terrain *terrain = flat(1);
    for (int z = 28; z < 36; z++)
        for (int x = 28; x < 36; x++) Terrain_SetHole(terrain, x, z, true);
    Physics_SetTerrain(physics, terrain, PHYS_LAYER_DEFAULT);
    PhysicsHit h;
    CHECK(Physics_Raycast(physics, (Vector3){ 10, 5, 10 }, (Vector3){ 0, -1, 0 }, 20, NULL, &h) && h.terrain);   // ground
    CHECK(!Physics_Raycast(physics, (Vector3){ 32, 5, 32 }, (Vector3){ 0, -1, 0 }, 20, NULL, &h));               // a hole
    CHECK(Physics_Raycast(physics, (Vector3){ 32, 5, 40 }, (Vector3){ 0, -1, 0 }, 20, NULL, &h));               // beside it
    CHECK(Terrain_Raycast(terrain, (Ray){ { 10, 5, 10 }, { 0, -1, 0 } }, 20, &(Vector3){ 0 }));
    CHECK(!Terrain_Raycast(terrain, (Ray){ { 32, 5, 32 }, { 0, -1, 0 } }, 20, &(Vector3){ 0 }));
    // sideways across it at ground level: the ray goes in under the lip and finds the far side's wall of nothing
    PhysicsShape in = PhysicsShape_Sphere((Vector3){ 32, 0.5f, 32 }, 0.4f);
    CHECK(!Physics_OverlapTerrain(physics, &in));                        // under where the ground would be, in a hole
    PhysicsShape out = PhysicsShape_Sphere((Vector3){ 10, 0.5f, 10 }, 0.4f);
    CHECK(Physics_OverlapTerrain(physics, &out));
    // a ball dropped over the hole falls through, one beside it lands
    Entity a = Scene_Create(world, "a", ENTITY_NULL), b = Scene_Create(world, "b", ENTITY_NULL);
    ComponentId tid = World_FindComponent(world, "Transform");
    World_Get(world, a, CTransform, tid)->position = (Vector3){ 32, 4, 32 };
    World_Get(world, b, CTransform, tid)->position = (Vector3){ 10, 4, 10 };
    Entity both[2] = { a, b };
    for (int i = 0; i < 2; i++) {
        *(CCollider *)World_AddRaw(world, both[i], ids.collider) =
            (CCollider){ .shape = PHYS_SHAPE_SPHERE, .radius = 0.5f, .layer = 1, .mask = PHYS_LAYER_ALL };
        *(CRigidBody *)World_AddRaw(world, both[i], ids.rigid_body) =
            (CRigidBody){ .mass = 1, .friction = 0.6f, .gravity_scale = 1 };
    }
    Scene_UpdateTransforms(world);
    for (int i = 0; i < 180; i++) Physics_Step(physics, 1.0f / 60, 1.0f / 60, 4);
    CHECK(World_Get(world, a, CTransform, tid)->position.y < -5);      // fell
    CHECK_NEAR(World_Get(world, b, CTransform, tid)->position.y, 1.5, 0.05);
    Physics_Destroy(physics);
    Terrain_Free(terrain);
    World_Destroy(world);
}

TEST(holes_are_saved) {
    SaveFile_MakeFolder(DIR);
    Terrain *terrain = flat(3);
    Terrain_SetHole(terrain, 5, 6, true);
    Terrain_SetHole(terrain, 63, 63, true);
    Terrain_SetHole(terrain, 0, 0, true);
    CHECK(Terrain_Save(terrain, DIR "/a.terrain"));
    Terrain *r = Terrain_Load(DIR "/a.terrain");
    CHECK(r != NULL);
    if (r) {
        CHECK_EQ_INT(Terrain_HoleCount(r), 3);
        CHECK(Terrain_GetHole(r, 5, 6) && Terrain_GetHole(r, 63, 63) && Terrain_GetHole(r, 0, 0) && !Terrain_GetHole(r, 6, 5));
        Terrain *c = Terrain_Clone(r);
        CHECK_EQ_INT(Terrain_HoleCount(c), 3);
        Terrain_Free(c);
        Terrain_Free(r);
    }
    SaveFile *sf = SaveFile_Create();
    CHECK(Terrain_Write(terrain, sf));
    CHECK(SaveFile_Write(sf, DIR "/old.terrain"));
    SaveFile_Free(sf);
    Terrain *b = Terrain_Load(DIR "/old.terrain");                 // the section form a game save uses
    CHECK(b && Terrain_HoleCount(b) == 3 && Terrain_GetHole(b, 5, 6) && Terrain_GetHole(b, 0, 0));
    Terrain_Free(b);
    Terrain *none = flat(0);                                       // none set: no sidecar, nothing to read
    CHECK(Terrain_Save(none, DIR "/b.terrain"));
    CHECK(!FileExists(DIR "/b.holes.raw"));
    Terrain *rn = Terrain_Load(DIR "/b.terrain");
    CHECK(rn && Terrain_HoleCount(rn) == 0);
    Terrain_Free(rn);
    Terrain_Free(none);
    Terrain_Free(terrain);
    remove_tree(DIR);
}

TEST(surface_under_a_point) {
    Terrain *terrain = flat(0);
    CHECK(strcmp(Terrain_SurfaceAt(terrain, 10, 10), "grass") == 0);     // the default is layer 0
    for (int z = 0; z <= 64; z++)
        for (int x = 32; x <= 64; x++) Terrain_SetSplat(terrain, x, z, (Color){ 0, 0, 255, 0 });   // rock on the right half
    CHECK(strcmp(Terrain_SurfaceAt(terrain, 10, 10), "grass") == 0);
    CHECK(strcmp(Terrain_SurfaceAt(terrain, 50, 10), "rock") == 0);
    CHECK_EQ_INT(Terrain_LayerAt(terrain, 50, 10), 2);
    CHECK_EQ_INT(Terrain_LayerAt(terrain, 10, 10), 0);
    float w[TERRAIN_LAYERS];
    Terrain_SplatAt(terrain, 31.5f, 10, w);                              // between the two: half and half
    CHECK_NEAR(w[0], 0.5, 0.01); CHECK_NEAR(w[2], 0.5, 0.01);
    Terrain_SetLayerSurface(terrain, 2, "stone");
    CHECK(strcmp(Terrain_SurfaceAt(terrain, 50, 10), "stone") == 0);
    CHECK(strcmp(Terrain_LayerSurface(terrain, 3), "sand") == 0);
    Terrain_SetHole(terrain, 50, 10, true);
    CHECK(strcmp(Terrain_SurfaceAt(terrain, 50.5f, 10.5f), "") == 0);    // nothing under a hole
    CHECK_EQ_INT(Terrain_LayerAt(terrain, 50.5f, 10.5f), -1);
    CHECK(strcmp(Terrain_SurfaceAt(terrain, -5, 10), "") == 0);          // nor outside
    SaveFile_MakeFolder(DIR);
    CHECK(Terrain_Save(terrain, DIR "/s.terrain"));
    Terrain *r = Terrain_Load(DIR "/s.terrain");
    CHECK(r && strcmp(Terrain_LayerSurface(r, 2), "stone") == 0 && strcmp(Terrain_LayerSurface(r, 0), "grass") == 0);
    Terrain_Free(r);
    Terrain_Free(terrain);
    remove_tree(DIR);
}

TEST(sixteen_bit_heightmaps) {
    SaveFile_MakeFolder(DIR);
    enum { S = 129 };
    unsigned char *raw = malloc(S * S * 2);
    for (int z = 0; z < S; z++)
        for (int x = 0; x < S; x++) {                              // a gentle ramp: 129 columns across 0..51200 of 65535
            unsigned v = (unsigned)(x * 400 + z * 3);
            raw[(z * S + x) * 2] = (unsigned char)(v & 255);
            raw[(z * S + x) * 2 + 1] = (unsigned char)(v >> 8);
        }
    put_file(DIR "/ramp.r16", raw, S * S * 2);
    free(raw);
    Terrain *terrain = Terrain_Create(128, 1.0f);
    CHECK(Terrain_ImportHeightFile(terrain, DIR "/ramp.r16", 0, 65535));  // 1 unit per step: the file's own numbers
    CHECK_NEAR(Terrain_GetSample(terrain, 0, 0), 0, 0.01);
    CHECK_NEAR(Terrain_GetSample(terrain, 1, 0), 400, 0.01);
    CHECK_NEAR(Terrain_GetSample(terrain, 128, 0), 128 * 400, 0.01);
    CHECK_NEAR(Terrain_GetSample(terrain, 5, 10), 5 * 400 + 10 * 3, 0.01);   // all 16 bits kept, not rounded to 256 steps
    CHECK(!Terrain_ImportHeightFile(terrain, DIR "/missing.r16", 0, 1));
    put_text(DIR "/bad.r16", "123456");                             // not square
    Log_SetHook(NULL, NULL);
    CHECK(!Terrain_ImportHeightFile(terrain, DIR "/bad.r16", 0, 1));
    Terrain_Free(terrain);
    remove_tree(DIR);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    RUN(set_and_query_holes);
    RUN(brush_cuts_and_fills_with_undo);
    RUN(rays_and_bodies_pass_through);
    RUN(holes_are_saved);
    RUN(surface_under_a_point);
    RUN(sixteen_bit_heightmaps);
    return TEST_RESULT();
}
