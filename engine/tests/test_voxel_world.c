// VoxelWorld: the scene component, its generators and its saved form
#include "test.h"
#include "engine/scene.h"
#include "engine/voxelworld.h"
#include "cJSON.h"
#include <math.h>
#include <raymath.h>
#include <stdio.h>
#include <string.h>

static CVoxelWorld make(VoxelGenerator gen) {
    CVoxelWorld c;
    Reflect_SetDefaults(&CVoxelWorldType, &c);
    c.generator = gen;
    return c;
}

TEST(the_component_is_registered_and_saves_round_trip) {
    CHECK(Reflect_Validate(&CVoxelWorldType));
    CVoxelWorld c = make(VOXELGEN_SPHERE);
    c.seed = 42; c.ground_height = 123.5f; c.water = false;
    struct cJSON *json = Reflect_ToJSON(&CVoxelWorldType, &c, NULL, NULL);
    CHECK(json != NULL);
    CVoxelWorld back;
    Reflect_SetDefaults(&CVoxelWorldType, &back);
    CHECK(Reflect_FromJSON(&CVoxelWorldType, &back, json, NULL, NULL));
    CHECK_EQ_INT(back.generator, VOXELGEN_SPHERE);
    CHECK_EQ_INT(back.seed, 42);
    CHECK_NEAR(back.ground_height, 123.5f, 1e-6);
    CHECK(!back.water);
    cJSON_Delete(json);
}

TEST(a_scene_knows_the_component) {
    World *w = World_Create();
    Scene_Register(w);
    CHECK(World_FindComponent(w, "VoxelWorld") != COMPONENT_NONE);
    World_Destroy(w);
}

TEST(flat_ground_is_solid_below_and_air_above) {
    CVoxelWorld c = make(VOXELGEN_FLAT);
    c.ground_height = 10; c.water = false;
    VoxelMaterial m = 0;
    CHECK(VoxelWorld_Density(&c, 3, 4, 5, &m) > 0 && m == VOXELWORLD_MAT_GROUND);
    CHECK(VoxelWorld_Density(&c, 3, 16, 5, &m) <= 0);
    CHECK_NEAR(VoxelWorld_Density(&c, 0, 8, 0, &m), 2, 1e-5);   // metres below the surface
}

TEST(noise_hills_follow_the_seed_and_stay_within_their_amplitude) {
    CVoxelWorld c = make(VOXELGEN_NOISE);
    c.water = false; c.ground_height = 20; c.amplitude = 5; c.seed = 1;
    CVoxelWorld d = c; d.seed = 2;
    VoxelMaterial m;
    int differs = 0;
    for (int i = 0; i < 50; i++) {
        float x = i * 7.3f, z = i * 3.1f;
        float a = VoxelWorld_Density(&c, x, 20, z, &m), b = VoxelWorld_Density(&d, x, 20, z, &m);
        CHECK(a == VoxelWorld_Density(&c, x, 20, z, &m));       // the same every time
        CHECK(fabsf(a) <= 5.001f);
        if (fabsf(a - b) > 1e-4f) differs++;
    }
    CHECK(differs > 10);
}

TEST(a_sphere_is_solid_inside_its_radius_in_every_direction) {
    CVoxelWorld c = make(VOXELGEN_SPHERE);
    c.ground_height = 100; c.amplitude = 0; c.water = false;
    VoxelMaterial m;
    CHECK(VoxelWorld_Density(&c, 90, 0, 0, &m) > 0);
    CHECK(VoxelWorld_Density(&c, 0, -90, 0, &m) > 0);
    CHECK(VoxelWorld_Density(&c, 0, 0, 90, &m) > 0);
    CHECK(VoxelWorld_Density(&c, 110, 0, 0, &m) <= 0);
    CHECK(VoxelWorld_Density(&c, 0, 0, -110, &m) <= 0);
}

TEST(water_fills_low_ground_and_its_fill_falls_at_the_surface) {
    CVoxelWorld c = make(VOXELGEN_FLAT);
    c.ground_height = 10; c.water = true; c.sea_level = 6;
    VoxelMaterial m = 0;
    float deep = VoxelWorld_Density(&c, 0, 2, 0, &m);          // solid ground
    CHECK(deep > 0 && m == VOXELWORLD_MAT_GROUND);
    c.ground_height = -10;
    float under = VoxelWorld_Density(&c, 0, 3, 0, &m);          // 3 m under the sea: brim full
    CHECK(m == VOXELWORLD_MAT_WATER && under == -1.0f);
    float top = VoxelWorld_Density(&c, 0, 6, 0, &m);            // at the surface: part filled
    CHECK(m == VOXELWORLD_MAT_WATER && top < 0 && top > -1);
    float above = VoxelWorld_Density(&c, 0, 8, 0, &m);          // above the sea: air
    CHECK(above <= 0 && m == 0);
}

static float always_ten(float x, float y, float z, void *user, VoxelMaterial *mat) {
    (void)x; (void)z; *mat = 7; return *(float *)user - y;
}

TEST(a_registered_generator_makes_a_custom_world) {
    static float level = 10;
    VoxelWorld_RegisterGenerator("test-shelf", always_ten, &level);
    CVoxelWorld c = make(VOXELGEN_CUSTOM);
    snprintf(c.custom, sizeof c.custom, "test-shelf");
    VoxelMaterial m = 0;
    CHECK_NEAR(VoxelWorld_Density(&c, 0, 4, 0, &m), 6, 1e-5);
    CHECK_EQ_INT(m, 7);
    snprintf(c.custom, sizeof c.custom, "nothing-called-this");
    CHECK(VoxelWorld_Density(&c, 0, 4, 0, &m) <= 0);            // unknown name: empty world
}

TEST(scripts_read_dig_and_build_the_loaded_world) {
    World *w = World_Create();
    SceneIds ids = Scene_Register(w);
    (void)ids;
    Entity e = Scene_Create(w, "Ground", ENTITY_NULL);
    CVoxelWorld *c = World_Add(w, e, CVoxelWorld, World_FindComponent(w, "VoxelWorld"));
    *c = make(VOXELGEN_FLAT);
    c->ground_height = 10; c->water = false; c->view_chunks = 2; c->height_chunks = 2; c->depth_chunks = 1; c->background = false;
    CHECK(VoxelWorld_Map(e) == NULL);
    VoxelWorlds_Update(w, (Vector3){ 8, 8, 8 });
    CHECK(VoxelWorld_Map(e) != NULL);
    CHECK(VoxelWorld_IsSolid(w, e, 4, 5, 4));
    CHECK(!VoxelWorld_IsSolid(w, e, 4, 14, 4));
    CHECK_EQ_INT(VoxelWorld_GetMaterial(w, e, 4, 5, 4), VOXELWORLD_MAT_GROUND);
    Vector3 hit = { 0 };
    CHECK(VoxelWorld_Raycast(w, e, (Vector3){ 4, 14, 4 }, (Vector3){ 0, -1, 0 }, 20, &hit));
    CHECK_NEAR(hit.y, 9.375f, 0.05f);        // where the meshed surface is: between the last solid voxel (0.6) and the first air (-1)
    CHECK(!VoxelWorld_Raycast(w, e, (Vector3){ 4, 14, 4 }, (Vector3){ 0, 1, 0 }, 20, &hit));
    int dug = VoxelWorld_Dig(w, e, 4, 10, 4, 3);
    CHECK(dug > 0);
    CHECK(!VoxelWorld_IsSolid(w, e, 4, 10, 4));               // a hole where the ground was
    CHECK(VoxelWorld_IsSolid(w, e, 20, 5, 20));               // the rest is untouched
    int built = VoxelWorld_Build(w, e, 4, 16, 4, 2, 5);
    CHECK(built > 0);
    CHECK(VoxelWorld_IsSolid(w, e, 4, 16, 4));
    CHECK_EQ_INT(VoxelWorld_GetMaterial(w, e, 4, 16, 4), 5);
    CHECK(!VoxelWorld_SetVoxel(w, e, 0, 0, 0, 1, 99999));      // not a material
    VoxelWorlds_FreeAll();
    World_Destroy(w);
}

TEST(a_lua_function_can_make_the_world) {
    World *world = World_Create();
    Scene_Register(world);
    ScriptVMOptions o = { 16u << 20, 5000000 };
    ScriptVM *vm = ScriptVM_Create(world, &o);
    CHECK(ScriptVM_RunString(vm, "function shelf(x, y, z) if x > 8 then return 12 - y, 3 end return 4 - y, 1 end", "shelf"));
    VoxelWorlds_SetScripts(vm);
    CVoxelWorld c = make(VOXELGEN_CUSTOM);
    snprintf(c.custom, sizeof c.custom, "shelf");
    VoxelMaterial m = 0;
    CHECK_NEAR(VoxelWorld_Density(&c, 2, 1, 0, &m), 3, 1e-5);
    CHECK_EQ_INT(m, 1);
    CHECK_NEAR(VoxelWorld_Density(&c, 20, 2, 0, &m), 10, 1e-5);
    CHECK_EQ_INT(m, 3);
    // a running world made by it: chunks load on the main thread and can be read and edited
    Entity e = Scene_Create(world, "Shelf", ENTITY_NULL);
    CVoxelWorld *w = World_Add(world, e, CVoxelWorld, World_FindComponent(world, "VoxelWorld"));
    *w = c;
    w->view_chunks = 1; w->background = true;
    for (int i = 0; i < 30; i++) VoxelWorlds_Update(world, (Vector3){ 8, 4, 8 });
    CHECK(VoxelWorld_IsSolid(world, e, 2, 1, 2));
    CHECK(!VoxelWorld_IsSolid(world, e, 2, 6, 2));
    CHECK(VoxelWorld_IsSolid(world, e, 12, 8, 2));
    VoxelWorlds_FreeAll();
    VoxelWorlds_SetScripts(NULL);
    ScriptVM_Destroy(vm);
    World_Destroy(world);
}

TEST(edits_are_kept_in_a_file_and_survive_a_rebuild) {
    VoxelWorlds_SetRoot("");                                      // paths are the working folder's
    remove("eb_test_hole.voxels");
    World *w = World_Create();
    Scene_Register(w);
    Entity e = Scene_Create(w, "Ground", ENTITY_NULL);
    CVoxelWorld *c = World_Add(w, e, CVoxelWorld, World_FindComponent(w, "VoxelWorld"));
    *c = make(VOXELGEN_FLAT);
    c->ground_height = 10; c->water = false; c->view_chunks = 2; c->height_chunks = 2; c->depth_chunks = 1; c->background = false;
    snprintf(c->edits, sizeof c->edits, "eb_test_hole.voxels");
    for (int i = 0; i < 30; i++) VoxelWorlds_Update(w, (Vector3){ 8, 8, 8 });
    CHECK(VoxelWorld_IsSolid(w, e, 4, 5, 4));
    CHECK(VoxelWorld_Dig(w, e, 4, 6, 4, 3) > 0);
    CHECK(!VoxelWorld_IsSolid(w, e, 4, 6, 4));
    c->seed = 5;                                                  // editing the component rebuilds the world...
    for (int i = 0; i < 30; i++) VoxelWorlds_Update(w, (Vector3){ 8, 8, 8 });
    CHECK(!VoxelWorld_IsSolid(w, e, 4, 6, 4));                    // ...and the dug hole is still there
    CHECK(VoxelWorld_SaveEdits(w, e));
    VoxelWorlds_FreeAll();                                        // the scene closes; a new run reads the file
    for (int i = 0; i < 30; i++) VoxelWorlds_Update(w, (Vector3){ 8, 8, 8 });
    CHECK(!VoxelWorld_IsSolid(w, e, 4, 6, 4));
    CHECK(VoxelWorld_IsSolid(w, e, 20, 5, 20));
    VoxelWorlds_FreeAll();
    World_Destroy(w);
    remove("eb_test_hole.voxels");
}

static Entity moved_ground(World *w, Vector3 pos, Quaternion rot) {
    Entity e = Scene_Create(w, "Moved", ENTITY_NULL);
    CTransform *t = World_Get(w, e, CTransform, World_FindComponent(w, "Transform"));
    t->position = pos; t->rotation = rot;
    CVoxelWorld *c = World_Add(w, e, CVoxelWorld, World_FindComponent(w, "VoxelWorld"));
    *c = make(VOXELGEN_FLAT);
    c->ground_height = 10; c->water = false; c->view_chunks = 2; c->height_chunks = 2; c->depth_chunks = 1; c->background = false;
    Scene_UpdateTransforms(w);
    return e;
}

TEST(a_grid_moves_with_its_entity) {
    World *w = World_Create();
    Scene_Register(w);
    Entity e = moved_ground(w, (Vector3){ 0, 50, 0 }, QuaternionIdentity());
    for (int i = 0; i < 30; i++) VoxelWorlds_Update(w, (Vector3){ 8, 58, 8 });
    CHECK(VoxelWorld_IsSolid(w, e, 4, 55, 4));                 // 5 m above the entity's origin: inside the ground
    CHECK(!VoxelWorld_IsSolid(w, e, 4, 65, 4));
    Vector3 hit = { 0 };
    CHECK(VoxelWorld_Raycast(w, e, (Vector3){ 4, 70, 4 }, (Vector3){ 0, -1, 0 }, 40, &hit));
    CHECK_NEAR(hit.y, 59.375f, 0.1f);
    CHECK(VoxelWorld_Dig(w, e, 4, 59, 4, 3) > 0);
    CHECK(!VoxelWorld_IsSolid(w, e, 4, 59, 4));
    VoxelWorlds_FreeAll();
    World_Destroy(w);
}

TEST(a_turned_grid_turns_its_ground) {
    World *w = World_Create();
    Scene_Register(w);
    // a quarter turn about z: the grid's +y (up) points along the scene's -x
    Entity e = moved_ground(w, (Vector3){ 0, 0, 0 }, QuaternionFromAxisAngle((Vector3){ 0, 0, 1 }, PI / 2));
    for (int i = 0; i < 40; i++) VoxelWorlds_Update(w, (Vector3){ -8, 8, 8 });
    CHECK(VoxelWorld_IsSolid(w, e, -5, 0, 4));                 // grid (0, 5, 4): ground
    CHECK(!VoxelWorld_IsSolid(w, e, -14, 0, 4));               // grid (0, 14, 4): sky
    Vector3 hit = { 0 };
    CHECK(VoxelWorld_Raycast(w, e, (Vector3){ -20, 0, 4 }, (Vector3){ 1, 0, 0 }, 40, &hit));
    CHECK_NEAR(hit.x, -9.375f, 0.1f);
    VoxelWorlds_FreeAll();
    World_Destroy(w);
}

static float cliff_and_tunnel(float x, float y, float z, void *user, VoxelMaterial *mat) {
    (void)user;
    *mat = 1;
    if (x < 0) return 5.0f - y;                                   // low ground in front of a hillside
    if (y > 5 && y < 8 && z > 6 && z < 10) { *mat = 0; return -1; }   // a tunnel into the hill, open at x = 0
    return 10.0f - y;
}

static int sky_at(ChunkMap *m, int x, int y, int z) {            // sky light of one voxel (whole metres)
    int cx = (int)floorf(x / 16.0f), cy = (int)floorf(y / 16.0f), cz = (int)floorf(z / 16.0f);
    const Chunk *c = ChunkMap_Find(m, cx, cy, cz);
    return c && c->sky_valid ? c->sky[(x - cx * 16) + CHUNK_S * ((y - cy * 16) + CHUNK_S * (z - cz * 16))] : -1;
}

TEST(a_tunnel_is_dark_and_its_mouth_fades) {
    World *w = World_Create();
    Scene_Register(w);
    VoxelWorld_RegisterGenerator("cliff-tunnel", cliff_and_tunnel, NULL);
    Entity e = Scene_Create(w, "Hill", ENTITY_NULL);
    CVoxelWorld *c = World_Add(w, e, CVoxelWorld, World_FindComponent(w, "VoxelWorld"));
    *c = make(VOXELGEN_CUSTOM);
    snprintf(c->custom, sizeof c->custom, "cliff-tunnel");
    c->view_chunks = 3; c->background = false; c->cave_light = true;
    for (int i = 0; i < 400; i++) VoxelWorlds_Update(w, (Vector3){ 8, 8, 8 });
    ChunkMap *m = VoxelWorld_Map(e);
    CHECK(m != NULL);
    CHECK_EQ_INT(sky_at(m, -5, 8, 8), 15);                        // open air in front of the hill
    CHECK_EQ_INT(sky_at(m, 20, 12, 8), 15);                       // open air above the hill
    int mouth = sky_at(m, 2, 6, 8), inside = sky_at(m, 10, 6, 8), deep = sky_at(m, 30, 6, 8);
    CHECK(mouth >= 12 && mouth < 15);                             // light spreads in, a step less each voxel
    CHECK(inside < mouth && inside > 0);
    CHECK_EQ_INT(deep, 0);                                        // far inside: no sky reaches
    CHECK_EQ_INT(sky_at(m, 20, 3, 8), 0);                         // rock
    // dig a shaft down from the top into the tunnel: light comes down it
    for (int y = 6; y <= 11; y++) VoxelWorld_SetVoxel(w, e, 30, y, 8, -1, 0);
    for (int i = 0; i < 60; i++) VoxelWorlds_Update(w, (Vector3){ 8, 8, 8 });
    CHECK(sky_at(m, 30, 6, 8) >= 14);
    VoxelWorlds_FreeAll();
    World_Destroy(w);
}

TEST(a_cave_in_a_round_world_is_dark_with_the_sky_outwards) {
    World *w = World_Create();
    Scene_Register(w);
    Entity e = Scene_Create(w, "Planet", ENTITY_NULL);
    CVoxelWorld *c = World_Add(w, e, CVoxelWorld, World_FindComponent(w, "VoxelWorld"));
    *c = make(VOXELGEN_SPHERE);
    c->ground_height = 40; c->amplitude = 0; c->water = false;
    c->view_chunks = 4; c->background = false; c->cave_light = true;
    Vector3 eye = { 60, 0, 0 };
    for (int i = 0; i < 600; i++) VoxelWorlds_Update(w, eye);
    ChunkMap *m = VoxelWorld_Map(e);
    CHECK(m != NULL);
    CHECK_EQ_INT(sky_at(m, 45, 0, 0), 15);                        // open air above the +x side
    CHECK_EQ_INT(sky_at(m, 0, 45, 0), 15);                        // and above the top
    CHECK_EQ_INT(sky_at(m, 30, 0, 0), 0);                         // inside the rock
    CHECK_EQ_INT(sky_at(m, 0, 0, -30), 0);
    // a tunnel just under the +x surface running along z, and a shaft from the surface down into it
    for (int z = -14; z <= 14; z++) for (int y = -1; y <= 1; y++) for (int x = 33; x <= 35; x++) VoxelWorld_SetVoxel(w, e, x, y, z, -1, 0);
    for (int x = 34; x <= 41; x++) for (int y = -1; y <= 1; y++) for (int z = 11; z <= 13; z++) VoxelWorld_SetVoxel(w, e, x, y, z, -1, 0);
    for (int i = 0; i < 120; i++) VoxelWorlds_Update(w, eye);
    CHECK(sky_at(m, 34, 0, 12) >= 14);                            // the foot of the shaft
    int near = sky_at(m, 34, 0, 8), mid = sky_at(m, 34, 0, 2), far = sky_at(m, 34, 0, -12);
    CHECK(near < 15 && near > mid);                               // fades along the tunnel
    CHECK(mid > far);
    CHECK_EQ_INT(far, 0);
    VoxelWorlds_FreeAll();
    World_Destroy(w);
}

TEST(a_parked_world_keeps_what_was_dug) {
    World *w = World_Create();
    Scene_Register(w);
    Entity e = Scene_Create(w, "Ground", ENTITY_NULL);
    CVoxelWorld *c = World_Add(w, e, CVoxelWorld, World_FindComponent(w, "VoxelWorld"));
    *c = make(VOXELGEN_FLAT);
    c->ground_height = 10; c->water = false; c->view_chunks = 2; c->height_chunks = 2; c->depth_chunks = 1; c->background = false;
    VoxelWorlds_Update(w, (Vector3){ 8, 8, 8 });
    CHECK(VoxelWorld_Dig(w, e, 4, 10, 4, 3) > 0);
    WorldPark *park = World_Park(w, &e, 1);
    VoxelWorlds_Update(w, (Vector3){ 8, 8, 8 });
    CHECK(VoxelWorld_Map(e) == NULL);
    CHECK(World_Unpark(w, park));
    VoxelWorlds_Update(w, (Vector3){ 8, 8, 8 });
    CHECK(!VoxelWorld_IsSolid(w, e, 4, 10, 4) && VoxelWorld_IsSolid(w, e, 20, 5, 20));
    park = World_Park(w, &e, 1);                              // forgotten: freed with it
    VoxelWorlds_Update(w, (Vector3){ 8, 8, 8 });
    World_DropPark(w, park);
    VoxelWorlds_Update(w, (Vector3){ 8, 8, 8 });
    CHECK(VoxelWorld_Map(e) == NULL);
    VoxelWorlds_FreeAll();
    World_Destroy(w);
}

int main(void) {
    RUN(the_component_is_registered_and_saves_round_trip);
    RUN(a_scene_knows_the_component);
    RUN(flat_ground_is_solid_below_and_air_above);
    RUN(noise_hills_follow_the_seed_and_stay_within_their_amplitude);
    RUN(a_sphere_is_solid_inside_its_radius_in_every_direction);
    RUN(water_fills_low_ground_and_its_fill_falls_at_the_surface);
    RUN(a_registered_generator_makes_a_custom_world);
    RUN(a_lua_function_can_make_the_world);
    RUN(edits_are_kept_in_a_file_and_survive_a_rebuild);
    RUN(a_tunnel_is_dark_and_its_mouth_fades);
    RUN(a_cave_in_a_round_world_is_dark_with_the_sky_outwards);
    RUN(a_grid_moves_with_its_entity);
    RUN(a_turned_grid_turns_its_ground);
    RUN(scripts_read_dig_and_build_the_loaded_world);
    RUN(a_parked_world_keeps_what_was_dug);
    return TEST_RESULT();
}
