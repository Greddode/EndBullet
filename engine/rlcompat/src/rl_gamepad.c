// Gamepads (raylib's gamepad API), which sokol_app does not have: evdev on Linux (devices
// that follow the kernel's gamepad layout, found again every two seconds so they can be
// plugged in while running) and XInput on Windows (loaded at run time). Polled once a frame.
#include "rl_internal.h"
#include <string.h>

#define PADS     4
#define BUTTONS  18
#define AXES     6
#define RESCAN   2.0          // seconds between looks for newly connected gamepads

typedef struct {
    bool on;
    char name[128];
    bool down[BUTTONS], prev[BUTTONS];
    float axis[AXES];
    int axes;
    double rumble_until;
} Pad;

static struct { Pad p[PADS]; int last; double scan_at; } G;

static Pad *pad(int i) { return (i >= 0 && i < PADS && G.p[i].on) ? &G.p[i] : NULL; }

static void pad_reset(Pad *p) {
    memset(p, 0, sizeof *p);
    p->axis[GAMEPAD_AXIS_LEFT_TRIGGER] = p->axis[GAMEPAD_AXIS_RIGHT_TRIGGER] = -1.0f;
}

#if defined(__linux__)
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define BIT(a, n) (((a)[(n) / 8] >> ((n) % 8)) & 1)

static struct { int fd; char path[280]; int min[ABS_CNT], max[ABS_CNT]; short effect; } L[PADS];

static int map_button(int code) {
    switch (code) {
    case BTN_SOUTH: return GAMEPAD_BUTTON_RIGHT_FACE_DOWN;
    case BTN_EAST: return GAMEPAD_BUTTON_RIGHT_FACE_RIGHT;
    case BTN_NORTH: return GAMEPAD_BUTTON_RIGHT_FACE_UP;
    case BTN_WEST: return GAMEPAD_BUTTON_RIGHT_FACE_LEFT;
    case BTN_TL: return GAMEPAD_BUTTON_LEFT_TRIGGER_1;
    case BTN_TR: return GAMEPAD_BUTTON_RIGHT_TRIGGER_1;
    case BTN_TL2: return GAMEPAD_BUTTON_LEFT_TRIGGER_2;
    case BTN_TR2: return GAMEPAD_BUTTON_RIGHT_TRIGGER_2;
    case BTN_SELECT: return GAMEPAD_BUTTON_MIDDLE_LEFT;
    case BTN_MODE: return GAMEPAD_BUTTON_MIDDLE;
    case BTN_START: return GAMEPAD_BUTTON_MIDDLE_RIGHT;
    case BTN_THUMBL: return GAMEPAD_BUTTON_LEFT_THUMB;
    case BTN_THUMBR: return GAMEPAD_BUTTON_RIGHT_THUMB;
    case BTN_DPAD_UP: return GAMEPAD_BUTTON_LEFT_FACE_UP;
    case BTN_DPAD_DOWN: return GAMEPAD_BUTTON_LEFT_FACE_DOWN;
    case BTN_DPAD_LEFT: return GAMEPAD_BUTTON_LEFT_FACE_LEFT;
    case BTN_DPAD_RIGHT: return GAMEPAD_BUTTON_LEFT_FACE_RIGHT;
    default: return -1;
    }
}

static int map_axis(int code) {
    switch (code) {
    case ABS_X: return GAMEPAD_AXIS_LEFT_X;
    case ABS_Y: return GAMEPAD_AXIS_LEFT_Y;
    case ABS_RX: return GAMEPAD_AXIS_RIGHT_X;
    case ABS_RY: return GAMEPAD_AXIS_RIGHT_Y;
    case ABS_Z: return GAMEPAD_AXIS_LEFT_TRIGGER;
    case ABS_RZ: return GAMEPAD_AXIS_RIGHT_TRIGGER;
    default: return -1;
    }
}

static void set_abs(int i, int code, int value) {
    Pad *p = &G.p[i];
    if (code == ABS_HAT0X || code == ABS_HAT0Y) {             // a d-pad reported as a hat
        bool x = code == ABS_HAT0X;
        p->down[x ? GAMEPAD_BUTTON_LEFT_FACE_LEFT : GAMEPAD_BUTTON_LEFT_FACE_UP] = value < 0;
        p->down[x ? GAMEPAD_BUTTON_LEFT_FACE_RIGHT : GAMEPAD_BUTTON_LEFT_FACE_DOWN] = value > 0;
        return;
    }
    int a = map_axis(code);
    if (a < 0 || L[i].max[code] <= L[i].min[code]) return;
    float v = 2.0f * (float)(value - L[i].min[code]) / (float)(L[i].max[code] - L[i].min[code]) - 1.0f;
    p->axis[a] = v < -1.0f ? -1.0f : v > 1.0f ? 1.0f : v;
    if (a == GAMEPAD_AXIS_LEFT_TRIGGER) p->down[GAMEPAD_BUTTON_LEFT_TRIGGER_2] = p->axis[a] > 0.1f;      // as raylib does
    if (a == GAMEPAD_AXIS_RIGHT_TRIGGER) p->down[GAMEPAD_BUTTON_RIGHT_TRIGGER_2] = p->axis[a] > 0.1f;
}

static void close_pad(int i) {
    if (G.p[i].on) TRACELOG(LOG_INFO, "GAMEPAD: [%d] %s disconnected", i, G.p[i].name);
    close(L[i].fd);
    pad_reset(&G.p[i]);
    L[i].path[0] = '\0';
}

static void open_device(const char *path) {
    int slot = -1;
    for (int i = 0; i < PADS; i++) {
        if (G.p[i].on && strcmp(L[i].path, path) == 0) return;
        if (!G.p[i].on && slot < 0) slot = i;
    }
    if (slot < 0) return;
    int fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);   // no rumble then
    if (fd < 0) return;
    unsigned char keys[KEY_CNT / 8 + 1] = { 0 }, abs[ABS_CNT / 8 + 1] = { 0 }, ff[FF_CNT / 8 + 1] = { 0 };
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) < 0 || !BIT(keys, BTN_GAMEPAD)) { close(fd); return; }
    ioctl(fd, EVIOCGBIT(EV_ABS, sizeof abs), abs);
    Pad *p = &G.p[slot];
    pad_reset(p);
    p->on = true;
    if (ioctl(fd, EVIOCGNAME(sizeof p->name), p->name) < 0) snprintf(p->name, sizeof p->name, "Gamepad");
    L[slot].fd = fd;
    snprintf(L[slot].path, sizeof L[slot].path, "%s", path);
    L[slot].effect = -1;
    if (ioctl(fd, EVIOCGBIT(EV_FF, sizeof ff), ff) >= 0 && BIT(ff, FF_RUMBLE)) L[slot].effect = -2;   // can rumble
    for (int code = 0; code < ABS_CNT; code++) {
        struct input_absinfo info;
        if (!BIT(abs, code) || ioctl(fd, EVIOCGABS(code), &info) < 0) continue;
        L[slot].min[code] = info.minimum;
        L[slot].max[code] = info.maximum;
        if (map_axis(code) >= 0) p->axes++;
        set_abs(slot, code, info.value);
    }
    TRACELOG(LOG_INFO, "GAMEPAD: [%d] %s connected", slot, p->name);
}

static void scan(void) {
    DIR *d = opendir("/dev/input");
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        if (strncmp(e->d_name, "event", 5) != 0) continue;
        char path[280];
        snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
        open_device(path);
    }
    closedir(d);
}

static void poll_pads(void) {
    for (int i = 0; i < PADS; i++) {
        if (!G.p[i].on) continue;
        struct input_event ev;
        ssize_t n;
        while ((n = read(L[i].fd, &ev, sizeof ev)) == (ssize_t)sizeof ev) {
            if (ev.type == EV_KEY) {
                int b = map_button(ev.code);
                if (b >= 0) G.p[i].down[b] = ev.value != 0;
            } else if (ev.type == EV_ABS && ev.code < ABS_CNT) set_abs(i, ev.code, ev.value);
        }
        if (n < 0 && errno != EAGAIN) close_pad(i);
    }
}

static void rumble(int i, float left, float right, float seconds) {
    if (L[i].effect == -1) return;
    struct ff_effect fx = { .type = FF_RUMBLE, .id = L[i].effect >= 0 ? L[i].effect : -1 };
    fx.u.rumble.strong_magnitude = (unsigned short)(left * 0xFFFF);
    fx.u.rumble.weak_magnitude = (unsigned short)(right * 0xFFFF);
    fx.replay.length = (unsigned short)(seconds * 1000.0f > 0xFFFF ? 0xFFFF : seconds * 1000.0f);
    if (ioctl(L[i].fd, EVIOCSFF, &fx) < 0) return;
    L[i].effect = fx.id;
    struct input_event play = { .type = EV_FF, .code = (unsigned short)fx.id, .value = 1 };
    if (write(L[i].fd, &play, sizeof play) < 0) TRACELOG(LOG_DEBUG, "GAMEPAD: [%d] rumble failed", i);
}

static void stop_all(void) { for (int i = 0; i < PADS; i++) if (G.p[i].on) close_pad(i); }

#elif defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOGDI                       // wingdi.h and winuser.h clash with raylib.h (Rectangle, CloseWindow...)
#define NOUSER
#include <windows.h>
#include <xinput.h>
#include <stdio.h>

typedef DWORD (WINAPI *GetStateFn)(DWORD, XINPUT_STATE *);
typedef DWORD (WINAPI *SetStateFn)(DWORD, XINPUT_VIBRATION *);
static struct { HMODULE dll; GetStateFn get; SetStateFn set; bool tried; } X;

static bool load_xinput(void) {
    if (X.tried) return X.get != NULL;
    X.tried = true;
    const char *names[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
    for (int i = 0; i < 3 && !X.dll; i++) X.dll = LoadLibraryA(names[i]);
    if (!X.dll) { TRACELOG(LOG_WARNING, "GAMEPAD: XInput not found"); return false; }
    X.get = (GetStateFn)(void (*)(void))GetProcAddress(X.dll, "XInputGetState");
    X.set = (SetStateFn)(void (*)(void))GetProcAddress(X.dll, "XInputSetState");
    return X.get != NULL;
}

static float stick(SHORT v) { float f = v / 32767.0f; return f < -1.0f ? -1.0f : f; }

static void read_pad(int i, bool connect) {
    XINPUT_STATE s;
    Pad *p = &G.p[i];
    if (X.get((DWORD)i, &s) != ERROR_SUCCESS) {
        if (p->on) { TRACELOG(LOG_INFO, "GAMEPAD: [%d] disconnected", i); pad_reset(p); }
        return;
    }
    if (!p->on) {
        if (!connect) return;
        pad_reset(p);
        p->on = true;
        p->axes = AXES;
        snprintf(p->name, sizeof p->name, "Xbox Controller");
        TRACELOG(LOG_INFO, "GAMEPAD: [%d] connected", i);
    }
    static const struct { WORD bit; int button; } B[] = {
        { XINPUT_GAMEPAD_DPAD_UP, GAMEPAD_BUTTON_LEFT_FACE_UP }, { XINPUT_GAMEPAD_DPAD_RIGHT, GAMEPAD_BUTTON_LEFT_FACE_RIGHT },
        { XINPUT_GAMEPAD_DPAD_DOWN, GAMEPAD_BUTTON_LEFT_FACE_DOWN }, { XINPUT_GAMEPAD_DPAD_LEFT, GAMEPAD_BUTTON_LEFT_FACE_LEFT },
        { XINPUT_GAMEPAD_Y, GAMEPAD_BUTTON_RIGHT_FACE_UP }, { XINPUT_GAMEPAD_B, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT },
        { XINPUT_GAMEPAD_A, GAMEPAD_BUTTON_RIGHT_FACE_DOWN }, { XINPUT_GAMEPAD_X, GAMEPAD_BUTTON_RIGHT_FACE_LEFT },
        { XINPUT_GAMEPAD_LEFT_SHOULDER, GAMEPAD_BUTTON_LEFT_TRIGGER_1 }, { XINPUT_GAMEPAD_RIGHT_SHOULDER, GAMEPAD_BUTTON_RIGHT_TRIGGER_1 },
        { XINPUT_GAMEPAD_BACK, GAMEPAD_BUTTON_MIDDLE_LEFT }, { XINPUT_GAMEPAD_START, GAMEPAD_BUTTON_MIDDLE_RIGHT },
        { XINPUT_GAMEPAD_LEFT_THUMB, GAMEPAD_BUTTON_LEFT_THUMB }, { XINPUT_GAMEPAD_RIGHT_THUMB, GAMEPAD_BUTTON_RIGHT_THUMB },
    };
    for (size_t k = 0; k < sizeof B / sizeof B[0]; k++) p->down[B[k].button] = (s.Gamepad.wButtons & B[k].bit) != 0;
    p->axis[GAMEPAD_AXIS_LEFT_X] = stick(s.Gamepad.sThumbLX);
    p->axis[GAMEPAD_AXIS_LEFT_Y] = -stick(s.Gamepad.sThumbLY);      // raylib's y points down
    p->axis[GAMEPAD_AXIS_RIGHT_X] = stick(s.Gamepad.sThumbRX);
    p->axis[GAMEPAD_AXIS_RIGHT_Y] = -stick(s.Gamepad.sThumbRY);
    p->axis[GAMEPAD_AXIS_LEFT_TRIGGER] = s.Gamepad.bLeftTrigger / 127.5f - 1.0f;
    p->axis[GAMEPAD_AXIS_RIGHT_TRIGGER] = s.Gamepad.bRightTrigger / 127.5f - 1.0f;
    p->down[GAMEPAD_BUTTON_LEFT_TRIGGER_2] = p->axis[GAMEPAD_AXIS_LEFT_TRIGGER] > 0.1f;
    p->down[GAMEPAD_BUTTON_RIGHT_TRIGGER_2] = p->axis[GAMEPAD_AXIS_RIGHT_TRIGGER] > 0.1f;
}

static void scan(void) { if (load_xinput()) for (int i = 0; i < PADS; i++) if (!G.p[i].on) read_pad(i, true); }
static void poll_pads(void) { if (X.get) for (int i = 0; i < PADS; i++) if (G.p[i].on) read_pad(i, false); }

static void rumble(int i, float left, float right, float seconds) {
    (void)seconds;                                                // stopped by rlc_gamepad_update
    XINPUT_VIBRATION v = { (WORD)(left * 65535.0f), (WORD)(right * 65535.0f) };
    if (X.set) X.set((DWORD)i, &v);
}

static void stop_all(void) {
    for (int i = 0; i < PADS; i++) if (G.p[i].on && G.p[i].rumble_until > 0) rumble(i, 0, 0, 0);
    memset(&G, 0, sizeof G);
}

#else
static void scan(void) {}
static void poll_pads(void) {}
static void rumble(int i, float left, float right, float seconds) { (void)i; (void)left; (void)right; (void)seconds; }
static void stop_all(void) {}
#endif

void rlc_gamepad_update(void) {
    double now = GetTime();
    if (now >= G.scan_at) { scan(); G.scan_at = now + RESCAN; }
    for (int i = 0; i < PADS; i++) memcpy(G.p[i].prev, G.p[i].down, sizeof G.p[i].down);
    poll_pads();
    G.last = GAMEPAD_BUTTON_UNKNOWN;
    for (int i = 0; i < PADS; i++) {
        Pad *p = &G.p[i];
        if (!p->on) continue;
        if (p->rumble_until > 0 && now >= p->rumble_until) { rumble(i, 0, 0, 0); p->rumble_until = 0; }
        for (int b = 1; b < BUTTONS; b++) if (p->down[b]) G.last = b;
    }
}

void rlc_gamepad_shutdown(void) { stop_all(); }

static bool held(Pad *p, int b, bool now) {
    if (!p || b <= 0 || b >= BUTTONS) return false;
    return now ? p->down[b] : p->prev[b];
}

bool IsGamepadAvailable(int gamepad) { return pad(gamepad) != NULL; }
const char *GetGamepadName(int gamepad) { Pad *p = pad(gamepad); return p ? p->name : NULL; }
bool IsGamepadButtonDown(int gamepad, int button) { return held(pad(gamepad), button, true); }
bool IsGamepadButtonUp(int gamepad, int button) { return !held(pad(gamepad), button, true); }
bool IsGamepadButtonPressed(int gamepad, int button) { Pad *p = pad(gamepad); return held(p, button, true) && !held(p, button, false); }
bool IsGamepadButtonReleased(int gamepad, int button) { Pad *p = pad(gamepad); return !held(p, button, true) && held(p, button, false); }
int GetGamepadButtonPressed(void) { return G.last; }
int GetGamepadAxisCount(int gamepad) { Pad *p = pad(gamepad); return p ? p->axes : 0; }
int SetGamepadMappings(const char *mappings) { (void)mappings; return 0; }   // the layout is fixed (see the top)

float GetGamepadAxisMovement(int gamepad, int axis) {
    Pad *p = pad(gamepad);
    if (!p || axis < 0 || axis >= AXES) return 0.0f;
    float v = p->axis[axis];
    if (axis < GAMEPAD_AXIS_LEFT_TRIGGER && v > -0.1f && v < 0.1f) return 0.0f;   // raylib's dead zone
    return v;
}

void SetGamepadVibration(int gamepad, float leftMotor, float rightMotor, float duration) {
    Pad *p = pad(gamepad);
    if (!p || duration <= 0) return;
    leftMotor = leftMotor < 0 ? 0 : leftMotor > 1 ? 1 : leftMotor;
    rightMotor = rightMotor < 0 ? 0 : rightMotor > 1 ? 1 : rightMotor;
    rumble(gamepad, leftMotor, rightMotor, duration);
    p->rumble_until = GetTime() + duration;
}
