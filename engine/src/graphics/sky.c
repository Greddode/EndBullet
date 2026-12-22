#include "engine/sky.h"
#include "engine/terrain.h"
#include "engine/render.h"
#include "assets/material_cache.h"
#include <raymath.h>
#include <rlgl.h>
#include <math.h>

static const char *mode_names[] = { "Color", "Picture" };

static const FieldInfo fields[] = {
    REFLECT_FIELD(CSky, mode, FIELD_ENUM, .enum_names = mode_names, .enum_count = 2,
                  .tooltip = "Color: one flat colour. Picture: a panorama image"),
    REFLECT_FIELD(CSky, color, FIELD_COLOR, .tooltip = "The sky's colour, and the fog's"),
    REFLECT_FIELD(CSky, texture, FIELD_ASSET, .visible_if = "mode==Picture",
                  .tooltip = "A panorama picture (equirectangular, twice as wide as tall)"),
    REFLECT_FIELD(CSky, tint, FIELD_COLOR, .visible_if = "mode==Picture", .tooltip = "Multiplies the picture"),
    REFLECT_FIELD(CSky, rotation, FIELD_F32, .min = 0, .max = 360, .step = 1, .visible_if = "mode==Picture",
                  .tooltip = "Degrees about the up axis"),
};

static const CSky defaults = {
    .mode = SKY_COLOR, .color = { 150, 182, 214, 255 }, .tint = { 255, 255, 255, 255 },
};

const TypeInfo CSkyType = REFLECT_NAMED_TYPE(CSky, "Sky", fields, &defaults,
                                             .tooltip = "The background: a colour or a panorama picture");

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
    Terrain_SetFog(s->color, density);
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
