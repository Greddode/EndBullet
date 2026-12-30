// Material files round-trip; lights are gathered from a scene, nearest first, one sun.
#include "test.h"
#include "engine/material.h"
#include "engine/lighting.h"
#include "graphics/lamp_grid.h"
#include "engine/scene.h"
#include "engine/sky.h"
#include "graphics/environment.h"
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

TEST(material_files) {
    SurfaceMaterial a, b;
    Material_Defaults(&a);
    CHECK(a.opacity == 1 && a.tiling.x == 1 && a.blend == MATERIAL_OPAQUE);
    a.metallic = 0.75f; a.roughness = 0.25f; a.blend = MATERIAL_CUTOUT; a.albedo = (Color){ 10, 20, 30, 255 };
    strcpy(a.albedo_map, "assets/rock.png");
    CHECK(a.clear_coat == 0 && a.subsurface == 0 && a.translucency == 0 && a.occlusion_strength == 1 && !a.height_map[0]);      // the defaults change nothing
    a.clear_coat = 0.5f; a.subsurface = 0.5f; a.subsurface_radius = 0.25f; a.translucency = 0.25f; a.height_depth = 0.125f; a.detail_tiling = (Vector2){ 3, 4 };
    strcpy(a.packed_map, "assets/orm.png");
    strcpy(a.detail_normal_map, "assets/fine.png");
    const char *path = "test_lighting.mat";
    CHECK(Material_Save(&a, path));
    CHECK(Material_Load(&b, path));
    CHECK(b.metallic == 0.75f && b.roughness == 0.25f && b.blend == MATERIAL_CUTOUT);
    CHECK(b.albedo.g == 20 && strcmp(b.albedo_map, "assets/rock.png") == 0);
    CHECK(b.clear_coat == 0.5f && b.subsurface == 0.5f && b.subsurface_radius == 0.25f && b.translucency == 0.25f && b.height_depth == 0.125f && b.detail_tiling.y == 4);
    CHECK(strcmp(b.packed_map, "assets/orm.png") == 0 && strcmp(b.detail_normal_map, "assets/fine.png") == 0);
    remove(path);
    CHECK(!Material_Load(&b, "no_such.mat"));
    CHECK(b.opacity == 1);                                   // defaults when missing
}

#include "graphics/light_volume.h"
TEST(light_volume) {
    CLightVolume v;
    Reflect_SetDefaults(&CLightVolumeType, &v);
    v.size = (Vector3){ 4, 2, 6 }; v.spacing = 1;
    Matrix m = MatrixIdentity();
    int n[3];
    CHECK(LightVolume_Points(&v, &m, n) == 5 * 3 * 7 && n[0] == 5 && n[1] == 3 && n[2] == 7);
    v.size = (Vector3){ 1000, 300, 1000 }; v.spacing = 0.1f;
    CHECK(LightVolume_Points(&v, &m, n) <= LIGHT_VOLUME_POINTS && n[0] <= 256 && n[1] >= 2);      // made coarser
    v.size = (Vector3){ 0 };
    CHECK(LightVolume_Points(&v, &m, n) == 8);
    static const Vector3 c[] = { { 0, 0, 0 }, { 1, 0.5f, 0.25f }, { 90, 3, 0 }, { 0.001f, 0.002f, 0.0005f } };
    for (int i = 0; i < 4; i++) {
        uint8_t t[4];
        LightVolume_Encode(c[i], t);
        Vector3 d = LightVolume_Decode(t);
        float top = fmaxf(c[i].x, fmaxf(c[i].y, c[i].z));
        CHECK(t[3] > 0 && t[3] < 160 && Vector3Distance(c[i], d) <= top * 0.01f);
    }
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
    CHECK(LIGHT_MAX >= 512);
    Vector3 dir;
    Entity got;
    CHECK(Lighting_Sun(&dir, NULL, &got));
    CHECK(got == sun);
    CHECK(fabsf(dir.z + 1.0f) < 1e-4f);                      // an unrotated entity looks down -Z
    World_Destroy(world);
}

// A lamp is on the list of every place it reaches, near and far, and lists stay short
static float table[LAMP_ROWS * LAMP_WIDTH * 4];
static bool listed(const LampGrid *g, Vector3 p, int lamp, int *many) {
    const float *c = table + LampGrid_Cell(g, p) * 4;
    int at = ((int)c[1] * LAMP_WIDTH + (int)c[0]) * 4;
    *many = (int)c[2];
    for (int i = 0; i < *many; i++) if ((int)table[at + i] == lamp) return true;
    return false;
}
static float rnd(float lo, float hi) { return lo + (hi - lo) * (float)rand() / (float)RAND_MAX; }

TEST(lamp_lists) {
    static LampReach lamps[LIGHT_MAX];
    struct { float spread, near_, far_; Vector3 eye; int most; } round[] = {
        { 200, 2, 10, { 0, 0, 0 }, 40 }, { 3000, 5, 50, { 5000, -300, 777 }, 200 }, { 300, 100, 900, { 10, 20, 30 }, LIGHT_MAX }, { 0, 1000, 1000, { 0, 0, 0 }, LIGHT_MAX },
    };
    srand(7);
    for (int r = 0; r < 4; r++) {
        for (int i = 0; i < LIGHT_MAX; i++)
            lamps[i] = (LampReach){ Vector3Add(round[r].eye, (Vector3){ rnd(-1, 1) * round[r].spread, rnd(-0.2f, 0.2f) * round[r].spread, rnd(-1, 1) * round[r].spread }), rnd(round[r].near_, round[r].far_) };
        LampGrid g;
        LampGrid_Build(lamps, LIGHT_MAX, round[r].eye, table, &g);
        CHECK(g.rows <= LAMP_ROWS);
        int missing = 0, most = 0;
        for (int i = 0; i < 20000; i++) {                       // places inside lamps, up to their rims
            int k = rand() % LIGHT_MAX, many;
            Vector3 dir = Vector3Normalize((Vector3){ rnd(-1, 1), rnd(-1, 1), rnd(-1, 1) });
            if (!listed(&g, Vector3Add(lamps[k].at, Vector3Scale(dir, lamps[k].reach * rnd(0, 0.9999f))), k, &many)) missing++;
        }
        for (int i = 0; i < LAMP_CELLS / LAMP_LEVELS; i++) if ((int)table[i * 4 + 2] > most) most = (int)table[i * 4 + 2];
        CHECK_EQ_INT(missing, 0);
        CHECK(most <= round[r].most);
    }
}

// Every direction has its place on the map, and a point past an edge is the one across it
TEST(octahedral_map) {
    for (int i = 0; i < 500; i++) {
        float y = 1 - 2 * ((float)i + 0.5f) / 500, r = sqrtf(1 - y * y), a = (float)i * 2.399963f;
        Vector3 d = { r * cosf(a), y, r * sinf(a) };
        Vector2 at = Environment_Encode(d);
        CHECK(at.x >= 0 && at.x <= 1 && at.y >= 0 && at.y <= 1);
        CHECK(Vector3Distance(Environment_Decode(at), d) < 1e-3f);
    }
    for (int i = 1; i < 20; i++) {
        float k = (float)i / 20;
        CHECK(Vector3Distance(Environment_Decode((Vector2){ -0.001f, k }), Environment_Decode((Vector2){ 0.001f, k })) < 0.05f);
        CHECK(Vector3Distance(Environment_Decode((Vector2){ k, 1.001f }), Environment_Decode((Vector2){ k, 0.999f })) < 0.05f);
    }
}

// Old scenes keep their look: a Sky lights nothing unless it is told to
TEST(sky_defaults) {
    CSky s;
    Reflect_SetDefaults(&CSkyType, &s);
    CHECK(s.light == 0 && s.reflections == 1);
    CReflectionProbe p;
    Reflect_SetDefaults(&CReflectionProbeType, &p);
    CHECK(p.mode == PROBE_ONCE && p.intensity == 1 && p.box_projection);
    CHECK(Reflect_Validate(&CSkyType) && Reflect_Validate(&CReflectionProbeType));
}

int main(void) {
    RUN(light_volume);
    RUN(octahedral_map);
    RUN(sky_defaults);
    RUN(material_files);
    RUN(gathering);
    RUN(lamp_lists);
    return TEST_RESULT();
}
