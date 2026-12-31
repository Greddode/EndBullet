// Materials made from the names of a pack's pictures (material_kit.h)
#include "test.h"
#include "test_files.h"
#include "engine/material.h"
#include "engine/material_kit.h"
#include "engine/savefile.h"
#include "engine/vfs.h"
#include "cJSON.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define DIR "material_kit_tmp"
#define P DIR "/assets/castle/"

static bool reads(const char *file, KitMap map, const char *base, int green) {
    char got[128];
    int g;
    KitMap m = MaterialKit_ReadName(file, got, sizeof got, &g);
    bool ok = m == map && strcmp(got, base) == 0 && g == green;
    if (!ok) printf("    %s: map %d, \"%s\", green %d\n", file, (int)m, got, g);
    return ok;
}

TEST(names) {
    CHECK(reads("assets/T_Wall_Brick_BC.png", KIT_ALBEDO, "Wall_Brick", 0));
    CHECK(reads("T_Wall_Brick_N.TGA", KIT_NORMAL, "Wall_Brick", 0));
    CHECK(reads("T_Wall_Brick_ORM.png", KIT_ORM, "Wall_Brick", 0));
    CHECK(reads("T_Rock_01_D.png", KIT_ALBEDO, "Rock_01", 0));
    CHECK(reads("rock_wall_08_diff_4k.jpg", KIT_ALBEDO, "rock_wall_08", 0));
    CHECK(reads("rock_wall_08_nor_gl_4k.png", KIT_NORMAL, "rock_wall_08", 1));
    CHECK(reads("rock_wall_08_nor_dx_4k.png", KIT_NORMAL, "rock_wall_08", -1));
    CHECK(reads("rock_wall_08_arm_4k.png", KIT_ORM, "rock_wall_08", 0));
    CHECK(reads("Bricks059_2K-JPG_Color.jpg", KIT_ALBEDO, "Bricks059_2K-JPG", 0));
    CHECK(reads("Wood_Base_Color.png", KIT_ALBEDO, "Wood", 0));
    CHECK(reads("WoodBaseColor.png", KIT_ALBEDO, "Wood", 0));
    CHECK(reads("Door_MetallicSmoothness.png", KIT_UNITY_METALLIC, "Door", 0));
    CHECK(reads("Door_MaskMap.png", KIT_UNITY_MASK, "Door", 0));
    CHECK(reads("Door_Normal_01.png", KIT_NORMAL, "Door_01", 0));
    CHECK(reads("Door_AmbientOcclusion.png", KIT_OCCLUSION, "Door", 0));
    CHECK(reads("Door_RMA.png", KIT_RMO, "Door", 0));
    CHECK(reads("Gate.png", KIT_NONE, "Gate", 0));
    CHECK(reads("Woodland.png", KIT_NONE, "Woodland", 0));       // ends in d, but no separator
    CHECK(reads("normal.png", KIT_NONE, "normal", 0));
}

#define N 64
static void picture(const char *path, int kind) {               // 0 grey, 1 leaf with holes, 2 normals green up, 3 normals green down, 4 a leaf's holes in red
    Image img = GenImageColor(N, N, (Color){ 120, 120, 120, 255 });
    Color *px = img.data;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            bool in = (x / 16 + y / 16) % 2 == 0;
            Color *c = &px[y * N + x];
            if (kind == 1) c->a = in ? 255 : 0;
            if (kind == 4) *c = in ? WHITE : BLACK;
            if (kind == 2 || kind == 3) {                       // bumps
                float dx = -sinf((float)x * 0.4f) * sinf((float)y * 0.4f), dy = cosf((float)x * 0.4f) * cosf((float)y * 0.4f);
                float nx = -dx * 0.5f, ny = (kind == 2 ? dy : -dy) * 0.5f, l = 1 / sqrtf(nx * nx + ny * ny + 1);
                *c = (Color){ (unsigned char)(127.5f + nx * l * 127), (unsigned char)(127.5f + ny * l * 127), (unsigned char)(127.5f + l * 127), 255 };
            }
        }
    CHECK(ExportImage(img, path));
    UnloadImage(img);
}

TEST(makes_a_folders_materials) {
    remove_tree(DIR);
    SaveFile_MakeFolder(P "textures");
    picture(P "textures/T_Wall_BC.png", 0);
    picture(P "textures/T_Wall_N.png", 3);
    picture(P "textures/T_Wall_ORM.png", 0);
    picture(P "textures/Door_Albedo.png", 0);
    picture(P "textures/Door_Normal.png", 2);
    picture(P "textures/Door_Smoothness.png", 0);
    picture(P "textures/Door_Metallic.png", 0);
    picture(P "textures/T_Ivy_Leaf_D.png", 1);
    picture(P "textures/Fence_BaseColor.png", 0);
    picture(P "textures/Fence_Opacity.png", 4);
    picture(P "textures/Banner.png", 0);
    picture(P "textures/Banner_N.png", 2);
    picture(P "textures/Loose.png", 0);
    put_text(P "textures/Kept_D.txt", "not a picture");
    put_text(P "SM_Gate.obj", "mtllib gate.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl M_Wall\nf 1 2 3\nusemtl MI_Door_02\nf 1 2 3\nusemtl Glass\nf 1 2 3\n");
    put_text(P "gate.mtl", "newmtl M_Wall\nnewmtl MI_Door_02\nnewmtl Glass\n");
    put_text(P "SM_Banner.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");

    MaterialKitReport r;
    CHECK(MaterialKit_Make(DIR, "assets/castle", &r));
    CHECK_EQ_INT(r.pictures, 13);
    CHECK_EQ_INT(r.made, 5);
    CHECK_EQ_INT(r.unknown, 1);
    CHECK_EQ_INT(r.slots, 3);
    CHECK_EQ_INT(r.empty_slots, 1);

    SurfaceMaterial m;
    CHECK(Material_Load(&m, P "textures/Wall.mat"));
    CHECK(strcmp(m.albedo_map, "assets/castle/textures/T_Wall_BC.png") == 0);
    CHECK(strcmp(m.packed_map, "assets/castle/textures/T_Wall_ORM.png") == 0 && m.packed_layout == PACKED_ORM);
    CHECK(m.normal_map[0] && m.normal_directx && m.metallic == 1 && m.roughness == 1);
    CHECK(Material_Load(&m, P "textures/Door.mat"));
    CHECK(m.normal_map[0] && !m.normal_directx && m.roughness_inverted && m.roughness_map[0] && m.metallic_map[0] && !m.packed_map[0]);
    CHECK(Material_Load(&m, P "textures/Ivy_Leaf.mat"));
    CHECK(m.blend == MATERIAL_CUTOUT && m.double_sided && m.translucency > 0);
    CHECK(Material_Load(&m, P "textures/Fence.mat"));
    CHECK(m.blend == MATERIAL_CUTOUT && strcmp(m.albedo_map, "assets/castle/textures/Fence_ColorOpacity.png") == 0 && m.translucency == 0);
    CHECK(Material_Load(&m, P "textures/Banner.mat"));
    CHECK(strcmp(m.albedo_map, "assets/castle/textures/Banner.png") == 0 && m.normal_map[0]);

    cJSON *doc = VirtualFiles_LoadJSON(P "SM_Gate.obj.meta");
    const cJSON *slots = cJSON_GetObjectItem(cJSON_GetObjectItem(doc, "settings"), "slots");
    CHECK_EQ_INT(cJSON_GetArraySize(slots), 4);
    if (cJSON_GetArraySize(slots) == 4) {
        const char *want[] = { "", "assets/castle/textures/Wall.mat", "assets/castle/textures/Door.mat", "" };
        for (int i = 0; i < 4; i++) CHECK(strcmp(cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetArrayItem(slots, i), "material")), want[i]) == 0);
    }
    cJSON_Delete(doc);
    CHECK(FileExists(P "SM_Banner.obj.meta"));

    m.roughness = 0.25f;                                        // someone's own change stays
    CHECK(Material_Save(&m, P "textures/Banner.mat"));
    CHECK(MaterialKit_Make(DIR, "assets/castle", &r));
    CHECK_EQ_INT(r.made, 0);
    CHECK_EQ_INT(r.kept, 5);
    CHECK_EQ_INT(r.slots, 0);
    CHECK(Material_Load(&m, P "textures/Banner.mat") && m.roughness == 0.25f);
    CHECK(!MaterialKit_Make(DIR, "assets/nothing", &r));
    remove_tree(DIR);
}

int main(void) {
    SetTraceLogLevel(LOG_WARNING);
    RUN(names);
    RUN(makes_a_folders_materials);
    return TEST_RESULT();
}
