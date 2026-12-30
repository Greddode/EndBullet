// Material_DrawPreview (material.h): a world of its own with a sky, a sun and one shape, drawn at twice the size and scaled down
#include "engine/material.h"
#include "engine/lighting.h"
#include "engine/render.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "engine/sky.h"
#include "graphics/environment.h"
#include <raymath.h>
#include <rlgl.h>
#include <stdio.h>
#include <string.h>

static World      *studio;
static Entity      thing;
static RenderImage big;
static const char *const SHAPE[] = { "gen:preview_ball", "gen:preview_box", "gen:preview_card" };

static void *add(Entity e, const char *type, const TypeInfo *t) {
    void *c = World_AddRaw(studio, e, World_FindComponent(studio, type));
    Reflect_SetDefaults(t, c);
    return c;
}

static void build(void) {
    studio = World_Create();
    Scene_Register(studio);
    CSky *sky = add(Scene_Create(studio, "Sky", ENTITY_NULL), "Sky", &CSkyType);
    sky->mode = SKY_GRADIENT;
    sky->light = 0.5f;
    Entity sun = Scene_Create(studio, "Sun", ENTITY_NULL);
    CTransform *t = World_GetRaw(studio, sun, World_FindComponent(studio, "Transform"));
    t->rotation = QuaternionFromVector3ToVector3((Vector3){ 0, 0, -1 }, Vector3Normalize((Vector3){ -0.6f, -0.7f, -0.6f }));
    CLight *l = add(sun, "Light", &CLightType);
    l->type = LIGHT_DIRECTIONAL;
    l->intensity = 0.85f;
    l->shadows = SHADOWS_OFF;
    thing = Scene_Create(studio, "Shape", ENTITY_NULL);
    add(thing, "Model", &CModelType);
}

static bool shape_ready(ModelCache *c, MaterialPreviewShape shape) {
    if (ModelCache_Loads(c, SHAPE[shape]) > 0) return true;
    Mesh m = shape == PREVIEW_BALL ? GenMeshSphere(0.5f, 48, 48) : shape == PREVIEW_BOX ? GenMeshCube(0.72f, 0.72f, 0.72f) : GenMeshPlane(1, 1, 1, 1);
    Model model = LoadModelFromMesh(m);
    if (shape == PREVIEW_BALL) model.transform = MatrixRotateX(-90 * DEG2RAD);      // its poles up and down
    if (shape == PREVIEW_CARD) model.transform = MatrixRotateX(90 * DEG2RAD);       // standing up, facing +z
    return ModelCache_SetGenerated(c, SHAPE[shape], &model);
}

bool Material_DrawPreview(ModelCache *c, const char *path, MaterialPreviewShape shape, float turn, RenderImage target) {
    if (!c || !ModelCache_Gpu(c) || !target.id || (int)shape < 0 || shape > PREVIEW_CARD || !shape_ready(c, shape)) return false;
    if (!studio) build();
    RenderImageInfo want = Render_ImageInfo(target), have = Render_ImageInfo(big);
    int w = want.width * 2, h = want.height * 2;
    if (w <= 0 || h <= 0) return false;
    if (big.id && (have.width != w || have.height != h)) { Render_FreeImage(big); big.id = 0; }
    if (!big.id) {
        big = Render_MakeTarget(w, h, RENDER_FORMAT_RGBA8);
        if (!big.id) return false;
        RenderSampling s = Render_GetSampling(big);
        s.min = s.mag = RENDER_FILTER_LINEAR;
        s.wrap_u = s.wrap_v = RENDER_WRAP_CLAMP;
        Render_SetSampling(big, s);
    }
    CModel *m = World_GetRaw(studio, thing, World_FindComponent(studio, "Model"));
    snprintf(m->path, sizeof m->path, "%s", SHAPE[shape]);
    snprintf(m->material, sizeof m->material, "%s", path);
    CTransform *t = World_GetRaw(studio, thing, World_FindComponent(studio, "Transform"));
    t->rotation = QuaternionFromAxisAngle((Vector3){ 0, 1, 0 }, turn * DEG2RAD);
    Scene_UpdateTransforms(studio);

    Camera3D cam = { .position = { 0, 0.45f, 2.3f }, .up = { 0, 1, 0 }, .fovy = 28, .projection = CAMERA_PERSPECTIVE };
    RenderImage was = Render_Target();
    RenderState flat = Render_GetState(), deep = flat;
    double near = rlGetCullDistanceNear(), far = rlGetCullDistanceFar();
    deep.depth_test = true;
    rlSetClipPlanes(0.1, 50);
    Environment_Swap();
    Render_SetTarget(big);
    Render_Clear((Color){ 0, 0, 0, 255 });
    Render_SetState(deep);
    BeginMode3D(cam);
    Scene_Lighting(studio, c, NULL, cam.position);
    Scene_Draw(studio, c);
    EndMode3D();
    Environment_Swap();
    Render_SetState(flat);
    rlSetClipPlanes(near, far);
    Render_SetTarget(target);
    Render_Clear((Color){ 0, 0, 0, 255 });
    Render_DrawImage(big, (Rectangle){ 0, 0, (float)w * 0.5f, (float)h * 0.5f }, WHITE);
    Render_SetTarget(was);
    return true;
}

void MaterialPreview_Unload(void) {
    if (studio) World_Destroy(studio);
    studio = NULL;
    Render_FreeImage(big);
    big.id = 0;
}
