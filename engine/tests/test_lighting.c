// Material files round-trip; lights are gathered from a scene, nearest first, one sun.
#include "test.h"
#include "engine/material.h"
#include "engine/lighting.h"
#include "engine/scene.h"
#include <raymath.h>
#include <stdio.h>
#include <string.h>

TEST(material_files) {
    SurfaceMaterial a, b;
    Material_Defaults(&a);
    CHECK(a.opacity == 1 && a.tiling.x == 1 && a.blend == MATERIAL_OPAQUE);
    a.metallic = 0.75f; a.roughness = 0.25f; a.blend = MATERIAL_CUTOUT; a.albedo = (Color){ 10, 20, 30, 255 };
    strcpy(a.albedo_map, "assets/rock.png");
    const char *path = "test_lighting.mat";
    CHECK(Material_Save(&a, path));
    CHECK(Material_Load(&b, path));
    CHECK(b.metallic == 0.75f && b.roughness == 0.25f && b.blend == MATERIAL_CUTOUT);
    CHECK(b.albedo.g == 20 && strcmp(b.albedo_map, "assets/rock.png") == 0);
    remove(path);
    CHECK(!Material_Load(&b, "no_such.mat"));
    CHECK(b.opacity == 1);                                   // defaults when missing
}

static Entity light(World *world, int type, Vector3 at, float range) {
    Entity entity = Scene_Create(world, "L", ENTITY_NULL);
    Scene_SetWorldPosition(world, entity, at);
    CLight *l = World_AddRaw(world, entity, World_FindComponent(world, "Light"));
    Reflect_SetDefaults(&CLightType, l);
    l->type = type;
    l->range = range;
    return entity;
}

TEST(gathering) {
    World *world = World_Create();
    Scene_Register(world);
    Lighting_Collect(world, (Vector3){ 0 });
    CHECK_EQ_INT(Lighting_Count(), 0);
    CHECK(!Lighting_Sun(NULL, NULL, NULL));
    Entity sun = light(world, LIGHT_DIRECTIONAL, (Vector3){ 0, 50, 0 }, 1);
    for (int i = 0; i < LIGHT_MAX + 4; i++) light(world, LIGHT_POINT, (Vector3){ (float)i * 10, 0, 0 }, 5);
    Scene_UpdateTransforms(world);
    Lighting_Collect(world, (Vector3){ 0 });
    CHECK_EQ_INT(Lighting_Count(), LIGHT_MAX);              // the nearest ones
    CHECK_EQ_INT(Lighting_Total(), LIGHT_MAX + 4);
    CHECK(LIGHT_MAX >= 64);                                  // dark interiors: dozens of torches
    Vector3 dir;
    Entity got;
    CHECK(Lighting_Sun(&dir, NULL, &got));
    CHECK(got == sun);
    CHECK(fabsf(dir.z + 1.0f) < 1e-4f);                      // an unrotated entity looks down -Z
    World_Destroy(world);
}

int main(void) {
    RUN(material_files);
    RUN(gathering);
    return TEST_RESULT();
}
