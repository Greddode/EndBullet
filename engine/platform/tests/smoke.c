// eb_platform smoke test: a window through the raylib API on sokol. Draws 2D shapes, text in
// the default font, a generated texture, a 3D scene into a render texture and a screenshot
// check; logs keys, clicks, text and the wheel. Closes after 5 seconds (or the given number),
// on Esc, or when the close button is pressed twice (the first press is refused, as an
// editor with unsaved work would).
#include "raylib.h"
#include "eb_platform.h"
#include "rlgl.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

static int frames, refused;
static double seconds = 5.0;
static const char *shot;
static Texture2D checker;
static RenderTexture2D scene;
static Font ttf;
static Model cube;

static void init(void *u) {
    (void)u;
    SetWindowMinSize(320, 240);
    TraceLog(LOG_INFO, "smoke: %dx%d, dpi scale %.2f", GetScreenWidth(), GetScreenHeight(), GetWindowScaleDPI().x);
    Image img = GenImageChecked(64, 64, 8, 8, ORANGE, DARKBLUE);
    checker = LoadTextureFromImage(img);
    UnloadImage(img);
    GenTextureMipmaps(&checker);
    SetTextureFilter(checker, TEXTURE_FILTER_TRILINEAR);
    scene = LoadRenderTexture(320, 240);
    cube = LoadModelFromMesh(GenMeshCube(1, 1, 1));   // a mesh through the default shader
    const char *font = getenv("SMOKE_TTF");                  // e.g. engine/fonts/Inter-Medium.ttf
    if (font) { ttf = LoadFontEx(font, 28, NULL, 0); SetTextureFilter(ttf.texture, TEXTURE_FILTER_BILINEAR); }
}

static void frame(void *u) {
    (void)u;
    frames++;
    for (int k = KEY_SPACE; k <= KEY_KB_MENU; k++) if (IsKeyPressed(k)) TraceLog(LOG_INFO, "smoke: key %d down", k);
    for (int c; (c = GetCharPressed());) TraceLog(LOG_INFO, "smoke: char U+%04X", c);
    for (int b = 0; b < 3; b++) if (IsMouseButtonPressed(b)) TraceLog(LOG_INFO, "smoke: button %d at %.0f,%.0f", b, GetMousePosition().x, GetMousePosition().y);
    if (GetMouseWheelMove() != 0) TraceLog(LOG_INFO, "smoke: wheel %.1f", GetMouseWheelMove());
    float t = (float)GetTime();

    BeginDrawing();
    ClearBackground((Color){ 40, 44, 52, 255 });

    BeginTextureMode(scene);                                 // 3D into a render texture
    ClearBackground(SKYBLUE);
    Camera3D cam = { { 6 * cosf(t), 4, 6 * sinf(t) }, { 0, 0, 0 }, { 0, 1, 0 }, 45, CAMERA_PERSPECTIVE };
    BeginMode3D(cam);
    DrawGrid(10, 1.0f);
    DrawCube((Vector3){ 0, 0.5f, 0 }, 1, 1, 1, RED);
    DrawSphere((Vector3){ 2, 0.5f, 0 }, 0.5f, GREEN);
    DrawCylinderEx((Vector3){ -2, 0, 0 }, (Vector3){ -2, 1.5f, 0 }, 0.4f, 0.2f, 12, YELLOW);
    DrawBoundingBox((BoundingBox){ { -3, 0, -1 }, { 3, 2, 1 } }, WHITE);
    DrawLine3D((Vector3){ 0, 0, 0 }, (Vector3){ 0, 3, 0 }, PURPLE);
    DrawModel(cube, (Vector3){ 0, 0.5f, 2 }, 1.0f, BLUE);
    EndMode3D();
    EndTextureMode();

    DrawTexturePro(scene.texture, (Rectangle){ 0, 0, 320, -240 }, (Rectangle){ 420, 40, 320, 240 }, (Vector2){ 0 }, 0, WHITE);
    DrawRectangle(20, 20, 180, 100, MAROON);
    DrawRectangleGradientEx((Rectangle){ 220, 20, 180, 100 }, RED, GOLD, LIME, BLUE);
    DrawRectangleLinesEx((Rectangle){ 20, 140, 180, 100 }, 3, RAYWHITE);
    DrawCircle(310, 190, 50, Fade(SKYBLUE, 0.7f));
    DrawTextureEx(checker, (Vector2){ 20, 260 }, 0, 2.0f, WHITE);
    BeginScissorMode(180, 260, 120, 60);
    DrawRectangle(150, 250, 200, 100, PINK);                 // clipped to the scissor box
    EndScissorMode();
    DrawText(TextFormat("eb_platform on sokol  %d fps", GetFPS()), 20, 400, 20, RAYWHITE);
    DrawTextEx(GetFontDefault(), "Default font, spacing 2", (Vector2){ 420, 300 }, 20, 2, GOLD);
    if (ttf.texture.id) DrawTextEx(ttf, "TrueType: Inter, 28 px", (Vector2){ 420, 340 }, 28, 0, RAYWHITE);
    if (shot && frames == 30 && getenv("SMOKE_SHOT_INSIDE")) { TakeScreenshot(shot); shot = NULL; }
    EndDrawing();
    if (shot && frames == 30) { TakeScreenshot(shot); shot = NULL; }   // outside the frame: the last one shown
}

static bool close_requested(void *u) { (void)u; return refused++ > 0; }
static bool should_quit(void *u) { (void)u; return GetTime() > seconds; }
static void cleanup(void *u) {
    (void)u;
    UnloadRenderTexture(scene);
    UnloadModel(cube);
    if (ttf.texture.id) UnloadFont(ttf);
    UnloadTexture(checker);
    TraceLog(LOG_INFO, "smoke: %d frames, %d fps", frames, GetFPS());
}

int main(int argc, char **argv) {
    if (argc > 1) seconds = atof(argv[1]);
    if (argc > 2) shot = argv[2];
    if (!getenv("SMOKE_NO_MSAA")) SetConfigFlags(FLAG_MSAA_4X_HINT);
    InitWindow(800, 450, "eb_platform smoke");
    return RLC_Run(&(RLC_RunDesc){ .init = init, .frame = frame, .cleanup = cleanup,
                                   .close_requested = close_requested, .should_quit = should_quit });
}
