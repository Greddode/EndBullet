// Window, input and time (raylib rcore) on sokol_app. Input arrives as events between frames;
// the "pressed" and "released" flags last for the one frame after them.
#include "rl_internal.h"
#include "rlcompat.h"
#include "sokol_app.h"
#include "sokol_time.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define KEY_SLOTS    512
#define MOUSE_SLOTS  3
#define CHAR_QUEUE   32

static struct {
    char title[256];
    int width, height, min_width, min_height;
    unsigned flags;
    int exit_key;
    bool opened, timer_ready;
    RLC_RunDesc run;
    uint64_t start, last;
    float frame_time;
    int fps, fps_frames;
    double fps_since;
    unsigned char key_down[KEY_SLOTS], key_pressed[KEY_SLOTS], key_released[KEY_SLOTS], key_repeat[KEY_SLOTS];
    int chars[CHAR_QUEUE], char_count;
    bool mouse_down[MOUSE_SLOTS], mouse_pressed[MOUSE_SLOTS], mouse_released[MOUSE_SLOTS];
    Vector2 mouse, mouse_delta, mouse_offset, mouse_scale;
    Vector2 wheel;
    FilePathList dropped;      // files dropped on the window, kept until UnloadDroppedFiles
} core = { .exit_key = KEY_ESCAPE, .mouse_scale = { 1.0f, 1.0f } };

static void timer_setup(void) {
    if (core.timer_ready) return;
    stm_setup();
    core.start = core.last = stm_now();
    core.timer_ready = true;
}

// --- Window ---

void SetConfigFlags(unsigned int flags) { core.flags |= flags; }
unsigned rlc_config_flags(void) { return core.flags; }
void rlc_core_size(int w, int h) { if (w > 0) core.width = w; if (h > 0) core.height = h; }

void InitWindow(int width, int height, const char *title) {
    core.width = width > 0 ? width : 1280;
    core.height = height > 0 ? height : 720;
    snprintf(core.title, sizeof core.title, "%s", title ? title : "");
    timer_setup();
}

void CloseWindow(void) { if (core.opened) sapp_quit(); }
bool WindowShouldClose(void) { return false; }     // RLC_Run's close_requested handles closing
bool IsWindowReady(void) { return core.opened; }
void SetExitKey(int key) { core.exit_key = key; }
void SetTargetFPS(int fps) { (void)fps; }          // frames follow the display's refresh (vsync)

void SetWindowTitle(const char *title) {
    snprintf(core.title, sizeof core.title, "%s", title ? title : "");
    if (core.opened) sapp_set_window_title(core.title);
}

void SetWindowMinSize(int width, int height) {
    core.min_width = width;
    core.min_height = height;
    if (core.opened) rlc_platform_min_size(width, height);
}

static int virtual_w, virtual_h;
void RLC_SetVirtualScreen(int w, int h) { virtual_w = w > 0 && h > 0 ? w : 0; virtual_h = virtual_w ? h : 0; }
int GetScreenWidth(void)  { return virtual_w ? virtual_w : core.opened ? sapp_width() : core.width; }
int GetScreenHeight(void) { return virtual_h ? virtual_h : core.opened ? sapp_height() : core.height; }
int GetRenderWidth(void)  { return GetScreenWidth(); }
int GetRenderHeight(void) { return GetScreenHeight(); }

Vector2 GetWindowScaleDPI(void) {
    float s = core.opened ? sapp_dpi_scale() : 1.0f;
    return (Vector2){ s, s };
}

void SetClipboardText(const char *text) { if (core.opened) sapp_set_clipboard_string(text ? text : ""); }
const char *GetClipboardText(void) { return core.opened ? sapp_get_clipboard_string() : ""; }

// --- Cursor ---

void ShowCursor(void) { sapp_show_mouse(true); }
void HideCursor(void) { sapp_show_mouse(false); }
bool IsCursorHidden(void) { return core.opened && (sapp_mouse_locked() || !sapp_mouse_shown()); }
void EnableCursor(void) { sapp_lock_mouse(false); sapp_show_mouse(true); }
void DisableCursor(void) { sapp_lock_mouse(true); }

// raylib's MOUSE_CURSOR_* match sapp_mouse_cursor value for value
void SetMouseCursor(int cursor) {
    if (core.opened && cursor >= 0 && cursor < _SAPP_MOUSECURSOR_NUM) sapp_set_mouse_cursor((sapp_mouse_cursor)cursor);
}

void SetMousePosition(int x, int y) {
    core.mouse = (Vector2){ (float)x, (float)y };
    if (core.opened) rlc_platform_warp_mouse(x, y);
}

// --- Time ---

float  GetFrameTime(void) { return core.frame_time; }
double GetTime(void) { timer_setup(); return stm_sec(stm_since(core.start)); }
int    GetFPS(void) { return core.fps; }

// --- Keyboard ---

static bool key_ok(int key) { return key > 0 && key < KEY_SLOTS; }
bool IsKeyDown(int key)          { return key_ok(key) && core.key_down[key]; }
bool IsKeyUp(int key)            { return !IsKeyDown(key); }
bool IsKeyPressed(int key)       { return key_ok(key) && core.key_pressed[key]; }
bool IsKeyPressedRepeat(int key) { return key_ok(key) && core.key_repeat[key]; }
bool IsKeyReleased(int key)      { return key_ok(key) && core.key_released[key]; }

int GetCharPressed(void) {
    if (core.char_count == 0) return 0;
    int c = core.chars[0];
    memmove(core.chars, core.chars + 1, (size_t)--core.char_count * sizeof core.chars[0]);
    return c;
}

// --- Mouse ---

static bool button_ok(int b) { return b >= 0 && b < MOUSE_SLOTS; }
bool IsMouseButtonDown(int b)     { return button_ok(b) && core.mouse_down[b]; }
bool IsMouseButtonUp(int b)       { return !IsMouseButtonDown(b); }
bool IsMouseButtonPressed(int b)  { return button_ok(b) && core.mouse_pressed[b]; }
bool IsMouseButtonReleased(int b) { return button_ok(b) && core.mouse_released[b]; }
// As raylib: (position + offset) * scale
Vector2 GetMousePosition(void) {
    return (Vector2){ (core.mouse.x + core.mouse_offset.x) * core.mouse_scale.x, (core.mouse.y + core.mouse_offset.y) * core.mouse_scale.y };
}
Vector2 GetMouseDelta(void) { return core.mouse_delta; }
int   GetMouseX(void) { return (int)GetMousePosition().x; }
int   GetMouseY(void) { return (int)GetMousePosition().y; }
float GetMouseWheelMove(void) { return fabsf(core.wheel.x) > fabsf(core.wheel.y) ? core.wheel.x : core.wheel.y; }
Vector2 GetMouseWheelMoveV(void) { return core.wheel; }
void SetMouseOffset(int offsetX, int offsetY) { core.mouse_offset = (Vector2){ (float)offsetX, (float)offsetY }; }
void SetMouseScale(float scaleX, float scaleY) { core.mouse_scale = (Vector2){ scaleX, scaleY }; }

void rlc_sokol_log(const char *tag, uint32_t level, uint32_t item, const char *message,
                   uint32_t line, const char *file, void *user) {
    (void)user;
    int type = level <= 1 ? LOG_ERROR : level == 2 ? LOG_WARNING : LOG_INFO;
    if (message) TraceLog(type, "%s: %s", tag ? tag : "sokol", message);
    else TraceLog(type, "%s: error %u (%s:%u)", tag ? tag : "sokol", item, file ? file : "?", line);
}

// --- The loop ---

static void release_all(void) {
    for (int k = 0; k < KEY_SLOTS; k++) if (core.key_down[k]) { core.key_down[k] = 0; core.key_released[k] = 1; }
    for (int b = 0; b < MOUSE_SLOTS; b++) if (core.mouse_down[b]) { core.mouse_down[b] = false; core.mouse_released[b] = true; }
}

static void on_event(const sapp_event *e) {
    if (core.run.event) core.run.event(e, core.run.user);
    rlc_input_event(e);
    rlc_window_event(e);
    rlc_automation_event(e);
    switch (e->type) {
    case SAPP_EVENTTYPE_KEY_DOWN:
        if (!key_ok((int)e->key_code)) break;
        if (e->key_repeat) core.key_repeat[e->key_code] = 1;
        else if (!core.key_down[e->key_code]) core.key_pressed[e->key_code] = 1;
        core.key_down[e->key_code] = 1;
        break;
    case SAPP_EVENTTYPE_KEY_UP:
        if (!key_ok((int)e->key_code)) break;
        core.key_down[e->key_code] = 0;
        core.key_released[e->key_code] = 1;
        break;
    case SAPP_EVENTTYPE_CHAR:
        if (e->char_code >= 32 && e->char_code != 127 && core.char_count < CHAR_QUEUE)
            core.chars[core.char_count++] = (int)e->char_code;
        break;
    case SAPP_EVENTTYPE_MOUSE_DOWN:
        if (!button_ok((int)e->mouse_button)) break;
        core.mouse_down[e->mouse_button] = true;
        core.mouse_pressed[e->mouse_button] = true;
        break;
    case SAPP_EVENTTYPE_MOUSE_UP:
        if (!button_ok((int)e->mouse_button)) break;
        core.mouse_down[e->mouse_button] = false;
        core.mouse_released[e->mouse_button] = true;
        break;
    case SAPP_EVENTTYPE_MOUSE_MOVE:
        core.mouse_delta.x += e->mouse_dx;
        core.mouse_delta.y += e->mouse_dy;
        if (!sapp_mouse_locked()) core.mouse = (Vector2){ e->mouse_x, e->mouse_y };
        break;
    case SAPP_EVENTTYPE_MOUSE_SCROLL:
        core.wheel.x += e->scroll_x;
        core.wheel.y += e->scroll_y;
        break;
    case SAPP_EVENTTYPE_FILES_DROPPED: {
        UnloadDroppedFiles(core.dropped);            // an unread earlier drop is replaced
        int n = sapp_get_num_dropped_files();
        core.dropped.paths = calloc((size_t)(n > 0 ? n : 1), sizeof *core.dropped.paths);
        for (int i = 0; i < n && core.dropped.paths; i++) {
            const char *p = sapp_get_dropped_file_path(i);
            size_t len = strlen(p) + 1;
            char *copy = malloc(len);
            if (!copy) break;
            memcpy(copy, p, len);
            core.dropped.paths[core.dropped.count++] = copy;
        }
        core.mouse = (Vector2){ e->mouse_x, e->mouse_y };   // where they were dropped
        break;
    }
    case SAPP_EVENTTYPE_UNFOCUSED:
        release_all();          // no keys stay held while another window has them
        break;
    case SAPP_EVENTTYPE_QUIT_REQUESTED:
        if (core.run.close_requested && !core.run.close_requested(core.run.user)) sapp_cancel_quit();
        break;
    default:
        break;
    }
}

// --- Input set by automation playback, as the events would ---

void rlc_core_key(int key, bool down) {
    if (!key_ok(key)) return;
    if (down && !core.key_down[key]) core.key_pressed[key] = 1;
    if (!down && core.key_down[key]) core.key_released[key] = 1;
    core.key_down[key] = down;
}

void rlc_core_button(int b, bool down) {
    if (!button_ok(b)) return;
    if (down && !core.mouse_down[b]) core.mouse_pressed[b] = true;
    if (!down && core.mouse_down[b]) core.mouse_released[b] = true;
    core.mouse_down[b] = down;
}

void rlc_core_mouse(float x, float y) { core.mouse = (Vector2){ x, y }; }
void rlc_core_wheel(float x, float y) { core.wheel = (Vector2){ x, y }; }

// Dropped files, as raylib: IsFileDropped stays true until UnloadDroppedFiles
bool IsFileDropped(void) { return core.dropped.count > 0; }

FilePathList LoadDroppedFiles(void) {
    FilePathList l = core.dropped;
    core.dropped = (FilePathList){ 0 };            // the caller owns them now
    return l;
}

void UnloadDroppedFiles(FilePathList files) {
    for (unsigned i = 0; i < files.count; i++) free(files.paths[i]);
    free(files.paths);
}

static void clear_frame_input(void) {
    memset(core.key_pressed, 0, sizeof core.key_pressed);
    memset(core.key_released, 0, sizeof core.key_released);
    memset(core.key_repeat, 0, sizeof core.key_repeat);
    memset(core.mouse_pressed, 0, sizeof core.mouse_pressed);
    memset(core.mouse_released, 0, sizeof core.mouse_released);
    core.mouse_delta = (Vector2){ 0 };
    core.wheel = (Vector2){ 0 };
    rlc_input_frame_end();
    rlc_window_frame_end();
    rlc_automation_frame_end();
    core.char_count = 0;
}

void rlc_core_next_frame(void) { clear_frame_input(); }    // for tests that play key presses

static void on_init(void) {
    core.opened = true;
    rlc_gfx_init();
    TRACELOG(LOG_INFO, "GPU: %s", RLC_GpuName());
    if (core.min_width > 0) rlc_platform_min_size(core.min_width, core.min_height);
    rlc_window_opened(core.flags);
    core.last = stm_now();
    core.fps_since = GetTime();
    if (core.run.init) core.run.init(core.run.user);
}

static void on_frame(void) {
    core.frame_time = (float)stm_sec(stm_laptime(&core.last));
    core.fps_frames++;
    double now = GetTime();
    if (now - core.fps_since >= 0.5) {
        core.fps = (int)(core.fps_frames / (now - core.fps_since) + 0.5);
        core.fps_frames = 0;
        core.fps_since = now;
    }
    rlc_gamepad_update();
    rlc_input_frame_start();
    if (core.exit_key != KEY_NULL && IsKeyPressed(core.exit_key)) sapp_request_quit();
    if (core.run.frame) core.run.frame(core.run.user);
    rlc_gfx_end_frame();
    clear_frame_input();
    if (core.run.should_quit && core.run.should_quit(core.run.user)) sapp_quit();
}

static void on_cleanup(void) {
    if (core.run.cleanup) core.run.cleanup(core.run.user);
    rlc_gfx_shutdown();
    rlc_gamepad_shutdown();
    core.opened = false;
}

void rlc_gpu_prepare(void);

int RLC_Run(const RLC_RunDesc *desc) {
    rlc_gpu_prepare();
    if (!core.width) InitWindow(0, 0, "");
    core.run = *desc;
    float scale = rlc_platform_window_scale();
    sapp_run(&(sapp_desc){
        .init_cb = on_init,
        .frame_cb = on_frame,
        .cleanup_cb = on_cleanup,
        .event_cb = on_event,
        .width = (int)(core.width / scale + 0.5f),      // sokol multiplies by the scale again
        .height = (int)(core.height / scale + 0.5f),
        .sample_count = (core.flags & FLAG_MSAA_4X_HINT) ? 4 : 1,
        .high_dpi = true,
        .window_title = core.title,
        .enable_clipboard = true,
        .enable_dragndrop = true,
        .max_dropped_files = 64,
        .max_dropped_file_path_length = 4096,
        .clipboard_size = 1 << 20,          // a whole script fits
        .logger.func = rlc_sokol_log,
    });
    return 0;
}
