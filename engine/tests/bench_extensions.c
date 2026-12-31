// Checks the renderer's extension points on a real GPU (OpenGL; needs a display, under Xvfb it runs on software GL):
// a material with its own shader, per-instance attribute buffers, a data image that is updated, and the draw hooks
// (after models, before post, shadow passes). Exits 1 when a check fails.
//
//   ./bench_extensions [--dir tmp_folder] [--shot out.png]
#include "engine/app.h"
#include "engine/hooks.h"
#include "engine/lighting.h"
#include "engine/material.h"
#include "engine/postfx.h"
#include "engine/render.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include <raylib.h>
#include "eb_platform.h"
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(RLC_HLSL)
int main(void) { printf("bench_extensions: its shaders are GLSL; build with OpenGL to run it\n"); return 0; }
#else

static char dir[512] = "bench_extensions_tmp";
static const char *shot;
static ModelCache *models;
static int frame, failed;
static RenderShader quad_shader, data_shader;
static RenderBuffer quad_pos, quad_idx, inst_color, inst_offset;
static RenderImage data_image;
static int hook_order[8], hook_n, shadow_calls, shadow_depth_ok;

#define CHECK(cond, ...) do { if (!(cond)) { failed++; printf("  FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void put(const char *name, const char *text) {
    char path[700];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    SaveFileText(path, (char *)text);
}

static const char *CUBE =
    "v -1 -1 -1\nv 1 -1 -1\nv 1 1 -1\nv -1 1 -1\nv -1 -1 1\nv 1 -1 1\nv 1 1 1\nv -1 1 1\n"
    "f 1 3 2\nf 1 4 3\nf 5 6 7\nf 5 7 8\nf 1 5 8\nf 1 8 4\nf 2 3 7\nf 2 7 6\nf 4 8 7\nf 4 7 3\nf 1 2 6\nf 1 6 5\n";
static const char *FLAT =
    "//@vertex\n#version 330\nin vec3 vertexPosition; uniform mat4 mvp;\nvoid main() { gl_Position = mvp * vec4(vertexPosition, 1.0); }\n"
    "//@fragment\n#version 330\nuniform vec4 userParam0; out vec4 finalColor;\nvoid main() { finalColor = userParam0; }\n";
static const char *QUAD_VS =
    "#version 330\nin vec3 vertexPosition; in vec4 vertexColor; in vec2 vertexTexCoord2; out vec4 c;\n"
    "void main() { c = vertexColor; gl_Position = vec4(vertexPosition.xy * 0.1 + vertexTexCoord2, 0.0, 1.0); }\n";
static const char *QUAD_FS = "#version 330\nin vec4 c; out vec4 finalColor;\nvoid main() { finalColor = c; }\n";
static const char *DATA_VS = "#version 330\nin vec3 vertexPosition;\nvoid main() { gl_Position = vec4(vertexPosition.xy * 0.1 + vec2(-0.8, 0.8), 0.0, 1.0); }\n";
static const char *DATA_FS = "#version 330\nuniform sampler2D dataValues; out vec4 finalColor;\nvoid main() { finalColor = texelFetch(dataValues, ivec2(0, 0), 0); }\n";

static void on_init(World *w) {
    MakeDirectory(dir);
    char sub[600];
    snprintf(sub, sizeof sub, "%s/shaders", dir);
    MakeDirectory(sub);
    put("cube.obj", CUBE);
    put("shaders/flat.glsl", FLAT);
    SurfaceMaterial m;
    Material_Defaults(&m);
    snprintf(m.shader, sizeof m.shader, "shaders/flat");
    m.param0 = (Vector4){ 0, 1, 0, 1 };
    char path[700];
    snprintf(path, sizeof path, "%s/green.mat", dir);
    Material_Save(&m, path);
    models = ModelCache_Create(dir, true);

    Entity cube = Scene_Create(w, "cube", ENTITY_NULL);
    CModel *cm = World_AddRaw(w, cube, World_FindComponent(w, "Model"));
    snprintf(cm->path, sizeof cm->path, "cube.obj");
    snprintf(cm->material, sizeof cm->material, "green.mat");
    cm->tint = WHITE;
    Entity sun = Scene_Create(w, "sun", ENTITY_NULL);
    ((CTransform *)World_GetRaw(w, sun, World_FindComponent(w, "Transform")))->rotation = QuaternionFromEuler(-1.0f, 0.5f, 0);
    CLight *l = World_AddRaw(w, sun, World_FindComponent(w, "Light"));
    l->type = LIGHT_DIRECTIONAL; l->color = WHITE; l->intensity = 1;
    l->shadows = SHADOWS_SOFT; l->shadow_mode = SHADOWS_REALTIME; l->shadow_strength = 0.7f; l->shadow_distance = 50; l->shadow_cascades = 1;

    float quad[4 * 3] = { -1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0 };
    uint16_t idx[6] = { 0, 1, 2, 0, 2, 3 };
    quad_pos = Render_MakeBuffer(quad, sizeof quad, false);
    quad_idx = Render_MakeBuffer(idx, sizeof idx, true);
    uint8_t colors[3 * 4] = { 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255 };
    float offsets[3 * 2] = { -0.5f, -0.8f, 0.0f, -0.8f, 0.5f, -0.8f };
    inst_color = Render_MakeBuffer(colors, sizeof colors, false);
    inst_offset = Render_MakeBuffer(offsets, sizeof offsets, false);
    quad_shader = Render_LoadShader(QUAD_VS, QUAD_FS);
    data_shader = Render_LoadShader(DATA_VS, DATA_FS);
    float first[4] = { 1, 0, 1, 1 };
    data_image = Render_MakeDataImage(1, 1, first);
    CHECK(Render_ShaderValid(quad_shader) && Render_ShaderValid(data_shader), "the check's own shaders did not build");
}

static void draw_instances(World *w, const DrawHookInfo *info, void *user) {
    (void)w; (void)user;
    hook_order[hook_n++ & 7] = info->stage;
    if (info->stage != DRAW_AFTER_MODELS) return;
    RenderDraw d = { .shader = quad_shader, .model = MatrixIdentity(), .count = 6, .instances = 3,
                     .instance_attrs = 1u << RENDER_ATTR_COLOR | 1u << RENDER_ATTR_TEXCOORD2 };
    d.attrs[RENDER_ATTR_POSITION] = quad_pos;
    d.attrs[RENDER_ATTR_COLOR] = inst_color;
    d.attrs[RENDER_ATTR_TEXCOORD2] = inst_offset;
    d.indices = quad_idx;
    Render_Draw(&d);
}

static void draw_data(World *w, const DrawHookInfo *info, void *user) {
    (void)w; (void)user;
    hook_order[hook_n++ & 7] = info->stage;
    RenderDraw d = { .shader = data_shader, .model = MatrixIdentity(), .count = 6 };
    d.attrs[RENDER_ATTR_POSITION] = quad_pos;
    d.indices = quad_idx;
    int loc = Render_ShaderLocation(data_shader, "dataValues");
    if (loc >= RENDER_IMAGE_LOC) d.images[loc - RENDER_IMAGE_LOC] = data_image;
    Render_Draw(&d);
}

static void in_shadow(World *w, const DrawHookInfo *info, void *user) {
    (void)w; (void)user;
    shadow_calls++;
    if (info->shadow && info->depth_shader) shadow_depth_ok++;
}

static void pixel(const unsigned char *px, int w, int x, int y, int rgb[3]) {
    const unsigned char *p = px + ((size_t)y * (size_t)w + (size_t)x) * 4;
    rgb[0] = p[0]; rgb[1] = p[1]; rgb[2] = p[2];
}
static bool near_color(const int c[3], int r, int g, int b) { return abs(c[0] - r) < 24 && abs(c[1] - g) < 24 && abs(c[2] - b) < 24; }

static void on_update(World *w, float dt) { (void)w; (void)dt; }

static void on_draw(World *w) {
    if (frame == 0) {
        Hooks_SetWorld(w);
        Hooks_AddDraw(DRAW_AFTER_MODELS, "instances", draw_instances, NULL);
        Hooks_AddDraw(DRAW_BEFORE_POST, "data", draw_data, NULL);
        Hooks_AddDraw(DRAW_SHADOW_PASS, "shadow", in_shadow, NULL);
    }
    if (frame == 7) {                                              // new numbers for the data image
        float second[4] = { 1, 1, 0, 1 };
        Render_UpdateDataImage(data_image, second);
    }
    hook_n = 0;
    Camera3D cam = { .position = { 0, 1, 6 }, .target = { 0, 0, 0 }, .up = { 0, 1, 0 }, .fovy = 60, .projection = CAMERA_PERSPECTIVE };
    ClearBackground((Color){ 20, 20, 30, 255 });
    BeginMode3D(cam);
    Scene_Lighting(w, models, NULL, cam.position);
    Scene_Draw(w, models);
    PostFx_End();                                                  // where the before-post hooks run
    EndMode3D();
    Render_Flush();
    if (frame == 5 || frame == 9) {
        int W = GetScreenWidth(), H = GetScreenHeight();
        unsigned char *px = Render_ReadScreen(W, H);
        CHECK(px != NULL, "no pixels");
        if (px) {
            int c[3];
            pixel(px, W, W / 2, H / 2, c);
            CHECK(near_color(c, 0, 255, 0), "the cube with a material shader: %d %d %d, wanted green", c[0], c[1], c[2]);
            pixel(px, W, (int)(W * 0.25), (int)(H * 0.9), c);
            CHECK(near_color(c, 255, 0, 0), "instance 0: %d %d %d, wanted red", c[0], c[1], c[2]);
            pixel(px, W, (int)(W * 0.5), (int)(H * 0.9), c);
            CHECK(near_color(c, 0, 255, 0), "instance 1: %d %d %d, wanted green", c[0], c[1], c[2]);
            pixel(px, W, (int)(W * 0.75), (int)(H * 0.9), c);
            CHECK(near_color(c, 0, 0, 255), "instance 2: %d %d %d, wanted blue", c[0], c[1], c[2]);
            pixel(px, W, (int)(W * 0.1), (int)(H * 0.1), c);
            if (frame == 5) CHECK(near_color(c, 255, 0, 255), "data image: %d %d %d, wanted magenta", c[0], c[1], c[2]);
            else CHECK(near_color(c, 255, 255, 0), "updated data image: %d %d %d, wanted yellow", c[0], c[1], c[2]);
            CHECK(hook_n == 2 && hook_order[0] == DRAW_AFTER_MODELS && hook_order[1] == DRAW_BEFORE_POST, "hooks ran in the wrong order (%d of them)", hook_n);
            if (shot && frame == 9) TakeScreenshot(shot);
            free(px);
        }
    }
    if (++frame >= 10) App_RequestQuit();
}

static void on_shutdown(World *w) {
    (void)w;
    CHECK(shadow_calls > 0 && shadow_depth_ok == shadow_calls, "the shadow pass hook ran %d times, %d with a depth shader", shadow_calls, shadow_depth_ok);
    Hooks_Clear();
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--dir") == 0 && i + 1 < argc) snprintf(dir, sizeof dir, "%s", argv[++i]);
        else if (strcmp(argv[i], "--shot") == 0 && i + 1 < argc) shot = argv[++i];
        else { printf("Unknown option %s (see the top of bench_extensions.c)\n", argv[i]); return 1; }
    }
    AppConfig cfg = { .title = "EndBullet extension points", .width = 1280, .height = 720,
                      .on_init = on_init, .on_update = on_update, .on_draw = on_draw, .on_shutdown = on_shutdown };
    App_Run(&cfg);
    printf(failed ? "bench_extensions: %d checks FAILED\n" : "bench_extensions: all checks passed\n", failed);
    return failed ? 1 : 0;
}
#endif
