// raylib's frame and modes (BeginDrawing / ClearBackground / EndDrawing, texture, 2D, 3D and
// scissor modes) on eb_render, which begins passes lazily: a clear before drawing becomes the
// pass's clear colour.
#include "rl_gfx.h"
#include "eb_platform.h"
#include "rlgl.h"
#include "raymath.h"

static bool committed;                  // this frame reached EndDrawing

static void render_log(int level, const char *text) {
    TraceLog(level == RENDER_LOG_ERROR ? LOG_ERROR : level == RENDER_LOG_WARNING ? LOG_WARNING : LOG_INFO, "%s", text);
}

void rlc_gfx_init(void) {
    if (!Render_Init(&(RenderDesc){ .log = render_log })) TRACELOG(LOG_ERROR, "RLCOMPAT: Graphics failed to start");
    rlc_rlgl_init();
    rlc_shader_init();
}

void rlc_gfx_shutdown(void) {
    UnloadFontDefault();
    rlc_shader_shutdown();
    Render_Shutdown();
}

void BeginDrawing(void) {
    Render_BeginFrame();
    rlc_rlgl_reset();
}

void ClearBackground(Color color) { Render_Clear(color); }

void EndDrawing(void) {
    Render_EndFrame();
    rlc_rlgl_reset();
    committed = true;
}

void RLC_BeginScreenPass(void) {
    if (Render_Target().id) EndTextureMode();
    Render_BeginNative();
}

void rlc_gfx_end_frame(void) {
    if (!committed) EndDrawing();
    committed = false;
}

void BeginTextureMode(RenderTexture2D target) {
    RenderImageInfo info = Render_ImageInfo((RenderImage){ target.id });
    if (!info.target) {
        Render_Flush();
        TRACELOG(LOG_WARNING, "RLCOMPAT: BeginTextureMode: not a render texture");
        return;
    }
    Render_SetTarget((RenderImage){ target.id });
    rlc_rlgl_reset();
}

void EndTextureMode(void) {
    Render_SetTarget((RenderImage){ 0 });
    rlc_rlgl_reset();
}

void BeginMode2D(Camera2D camera) {
    rlLoadIdentity();
    rlMultMatrixf(MatrixToFloat(GetCameraMatrix2D(camera)));
}

void EndMode2D(void) { rlLoadIdentity(); }

void BeginMode3D(Camera3D camera) {
    int w, h;
    Render_TargetSize(&w, &h);
    rlMatrixMode(RL_PROJECTION);
    rlPushMatrix();
    rlLoadIdentity();
    double aspect = (double)w / (double)(h > 0 ? h : 1);
    if (camera.projection == CAMERA_PERSPECTIVE) {
        double top = rlGetCullDistanceNear() * tan(camera.fovy * 0.5 * DEG2RAD);
        double right = top * aspect;
        rlFrustum(-right, right, -top, top, rlGetCullDistanceNear(), rlGetCullDistanceFar());
    } else {
        double top = camera.fovy / 2.0;
        double right = top * aspect;
        rlOrtho(-right, right, -top, top, rlGetCullDistanceNear(), rlGetCullDistanceFar());
    }
    rlMatrixMode(RL_MODELVIEW);
    rlLoadIdentity();
    rlMultMatrixf(MatrixToFloat(MatrixLookAt(camera.position, camera.target, camera.up)));
    rlEnableDepthTest();
}

void EndMode3D(void) {
    rlMatrixMode(RL_PROJECTION);
    rlPopMatrix();
    rlMatrixMode(RL_MODELVIEW);
    rlLoadIdentity();
    rlDisableDepthTest();
}

void BeginScissorMode(int x, int y, int width, int height) {
    rlEnableScissorTest();
    rlScissor(x, y, width, height);             // top-left origin, as given
}

void EndScissorMode(void) { rlDisableScissorTest(); }

Matrix GetCameraMatrix(Camera camera) { return MatrixLookAt(camera.position, camera.target, camera.up); }

Matrix GetCameraMatrix2D(Camera2D camera) {
    Matrix origin = MatrixTranslate(-camera.target.x, -camera.target.y, 0.0f);
    Matrix rotation = MatrixRotate((Vector3){ 0.0f, 0.0f, 1.0f }, camera.rotation * DEG2RAD);
    Matrix scale = MatrixScale(camera.zoom, camera.zoom, 1.0f);
    Matrix translation = MatrixTranslate(camera.offset.x, camera.offset.y, 0.0f);
    return MatrixMultiply(MatrixMultiply(origin, MatrixMultiply(scale, rotation)), translation);
}
