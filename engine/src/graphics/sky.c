#include "engine/sky.h"
#include "engine/terrain.h"
#include "engine/render.h"
#include "assets/material_cache.h"
#include "graphics/environment.h"
#include "graphics/clouds.h"
#include "engine/lighting.h"
#include <raymath.h>
#include <rlgl.h>
#include <math.h>

static const char *mode_names[] = { "Color", "Picture", "Gradient", "Realistic" };

static const FieldInfo fields[] = {
    REFLECT_FIELD(CSky, mode, FIELD_ENUM, .enum_names = mode_names, .enum_count = 4,
                  .tooltip = "Color: one flat colour. Picture: a panorama image. Gradient: from the horizon to the top, with the sun. Realistic: the colours of real air for where the sun stands"),
    REFLECT_FIELD(CSky, color, FIELD_COLOR, .visible_if = "mode!=Realistic", .tooltip = "The sky's colour (a gradient's horizon), and the fog's"),
    REFLECT_FIELD(CSky, top, FIELD_COLOR, .visible_if = "mode==Gradient", .tooltip = "The colour straight up"),
    REFLECT_FIELD(CSky, ground, FIELD_COLOR, .tooltip = "Below the horizon. With a colour or a gradient it also lights things from below"),
    REFLECT_FIELD(CSky, sun_size, FIELD_F32, .min = 0, .max = 30, .step = 0.1f, .visible_if = "mode==Gradient|Realistic",
                  .tooltip = "How wide the sun is, degrees; 0: not shown. It stands where the Directional light comes from"),
    REFLECT_FIELD(CSky, sun_glow, FIELD_F32, .min = 0, .max = 4, .step = 0.01f, .visible_if = "mode==Gradient|Realistic", .tooltip = "The brightness around the sun"),
    REFLECT_FIELD(CSky, texture, FIELD_ASSET, .visible_if = "mode==Picture",
                  .tooltip = "A panorama picture (equirectangular, twice as wide as tall)"),
    REFLECT_FIELD(CSky, tint, FIELD_COLOR, .visible_if = "mode==Picture", .tooltip = "Multiplies the picture"),
    REFLECT_FIELD(CSky, rotation, FIELD_F32, .min = 0, .max = 360, .step = 1, .visible_if = "mode==Picture",
                  .tooltip = "Degrees about the up axis"),
    REFLECT_FIELD(CSky, light, FIELD_F32, .min = 0, .max = 8, .step = 0.01f,
                  .tooltip = "How much the sky lights the scene, in place of the Directional light's ambient colour. 0: not at all"),
    REFLECT_FIELD(CSky, reflections, FIELD_F32, .min = 0, .max = 4, .step = 0.01f, .visible_if = "light!=0",
                  .tooltip = "How strong its reflections on shiny things are"),
    REFLECT_FIELD(CSky, haze, FIELD_F32, .min = 0, .max = 20, .step = 0.05f, .visible_if = "mode==Realistic", .tooltip = "Dust and damp in the air. 0: high in the mountains, 1: a clear day, 5: hazy"),
    REFLECT_FIELD(CSky, color_sun, FIELD_BOOL, .visible_if = "mode==Realistic", .tooltip = "The Directional light gets the sun's colour through the air: white at noon, red when it sets, none at night"),
    REFLECT_FIELD(CSky, stars, FIELD_F32, .min = 0, .max = 4, .step = 0.05f, .visible_if = "mode==Realistic", .tooltip = "How bright the stars are once the sun is down"),
    REFLECT_FIELD(CSky, clouds, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .visible_if = "mode!=Picture", .drawer = "slider", .tooltip = "0: none, 0.4: fair weather, 1: overcast"),
    REFLECT_FIELD(CSky, high_clouds, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .visible_if = "mode!=Picture", .drawer = "slider", .tooltip = "Thin streaks far above the others"),
    REFLECT_FIELD(CSky, cloud_color, FIELD_COLOR, .visible_if = "clouds!=0"),
    REFLECT_FIELD(CSky, cloud_height, FIELD_F32, .min = 100, .max = 8000, .step = 10, .visible_if = "clouds!=0", .tooltip = "Metres from the ground to their foot"),
    REFLECT_FIELD(CSky, cloud_depth, FIELD_F32, .min = 50, .max = 5000, .step = 10, .visible_if = "clouds!=0", .tooltip = "Metres from their foot to their top"),
    REFLECT_FIELD(CSky, cloud_size, FIELD_F32, .min = 0.05f, .max = 10, .step = 0.05f, .visible_if = "clouds!=0", .tooltip = "1: heaps about 1 km wide"),
    REFLECT_FIELD(CSky, cloud_speed, FIELD_F32, .min = 0, .max = 300, .step = 0.5f, .visible_if = "clouds!=0", .tooltip = "Metres a second, the way the scene's Wind blows"),
    REFLECT_FIELD(CSky, cloud_shadows, FIELD_F32, .min = 0, .max = 1, .step = 0.01f, .visible_if = "clouds!=0", .drawer = "slider", .tooltip = "How dark their shadows are on the ground"),
};

static const CSky defaults = {
    .mode = SKY_COLOR, .color = { 150, 182, 214, 255 }, .tint = { 255, 255, 255, 255 },
    .top = { 64, 112, 184, 255 }, .ground = { 104, 98, 88, 255 }, .sun_size = 2, .sun_glow = 0.6f, .light = 0, .reflections = 1,
    .haze = 1, .color_sun = true, .stars = 1, .cloud_color = { 255, 255, 255, 255 }, .cloud_height = 1500, .cloud_depth = 900, .cloud_size = 1, .cloud_speed = 12, .cloud_shadows = 0.8f,
};

const TypeInfo CSkyType = REFLECT_NAMED_TYPE(CSky, "Sky", fields, &defaults,
                                             .tooltip = "The background, and the light that comes from it");

const CSky *Sky_Find(const World *world) {
    if (!world) return NULL;
    ComponentId id = World_FindComponent(world, CSkyType.name);
    if (id == COMPONENT_NONE) return NULL;
    Query q = World_Query((World *)world, &id, 1);
    return Query_Next(&q) ? q.data[0] : NULL;
}

// A sphere around eye, its texture coordinates an equirectangular map: the middle of the
// picture looks down -Z, and its right side is on the right
#define SLICES 48
#define STACKS 24
static void sphere(Vector3 eye, float turn) {
    const float r = 10.0f;    // any size: drawn first, with no depth
    for (int j = 0; j < STACKS; j++) {
        float v0 = (float)j / STACKS, v1 = (float)(j + 1) / STACKS;
        for (int i = 0; i < SLICES; i++) {
            float u[2] = { (float)i / SLICES, (float)(i + 1) / SLICES }, v[2] = { v0, v1 };
            Vector3 p[2][2];
            for (int a = 0; a < 2; a++)
                for (int b = 0; b < 2; b++) {
                    float phi = (u[a] - 0.5f) * 2 * PI + turn, theta = v[b] * PI;
                    p[a][b] = (Vector3){ eye.x + r * sinf(theta) * sinf(phi), eye.y + r * cosf(theta),
                                         eye.z - r * sinf(theta) * cosf(phi) };
                }
            static const int quad[6][2] = { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 0, 0 }, { 1, 1 }, { 1, 0 } };
            for (int k = 0; k < 6; k++) {
                int a = quad[k][0], b = quad[k][1];
                rlTexCoord2f(u[a], v[b]);
                rlVertex3f(p[a][b].x, p[a][b].y, p[a][b].z);
            }
        }
    }
}

void Sky_Draw(const World *world, const char *root, Vector3 eye) {
    const CSky *s = Sky_Find(world);
    if (!s) return;
    float density;
    Terrain_GetFog(NULL, &density);
    Terrain_SetFog(Sky_Horizon(s), density);
    if ((s->mode >= SKY_GRADIENT || Clouds_On(s)) && environment_draw_sky(s, root)) return;
    Texture2D tex = s->mode == SKY_PICTURE && s->texture[0] ? MatCache_Texture(root, s->texture) : (Texture2D){ 0 };
    Color c = tex.id ? s->tint : s->color;
    rlDrawRenderBatchActive();
    RenderState before = Render_GetState(), st = before;
    st.depth_test = false;
    st.depth_write = false;
    st.cull = RENDER_CULL_NONE;
    Render_SetState(st);
    rlSetTexture(tex.id);
    rlBegin(RL_TRIANGLES);
    rlColor4ub(c.r, c.g, c.b, 255);
    sphere(eye, s->rotation * DEG2RAD);
    rlEnd();
    rlSetTexture(0);
    rlDrawRenderBatchActive();
    Render_SetState(before);
}
