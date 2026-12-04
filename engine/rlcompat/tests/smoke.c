// rlcompat smoke test: a window through the raylib API on sokol. Clears to a changing colour,
// logs keys, clicks, text and the wheel, and closes after 5 seconds, on Esc or when the
// close button is pressed twice (the first press is refused, as an editor with unsaved work would).
#include "raylib.h"
#include "rlcompat.h"
#include <stdio.h>

static int frames, refused;

static void init(void *u) {
    (void)u;
    SetWindowMinSize(320, 240);
    TraceLog(LOG_INFO, "smoke: %dx%d, dpi scale %.2f", GetScreenWidth(), GetScreenHeight(), GetWindowScaleDPI().x);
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
    ClearBackground((Color){ (unsigned char)(127 + 120 * (t - (int)t)), 60, 90, 255 });
    EndDrawing();
}

static bool close_requested(void *u) { (void)u; return refused++ > 0; }
static bool should_quit(void *u) { (void)u; return GetTime() > 5.0; }
static void cleanup(void *u) { (void)u; TraceLog(LOG_INFO, "smoke: %d frames, %d fps", frames, GetFPS()); }

int main(void) {
    SetConfigFlags(FLAG_MSAA_4X_HINT);
    InitWindow(800, 450, "rlcompat smoke");
    return RLC_Run(&(RLC_RunDesc){ .init = init, .frame = frame, .cleanup = cleanup,
                                   .close_requested = close_requested, .should_quit = should_quit });
}
