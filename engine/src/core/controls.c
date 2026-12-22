// Named, rebindable actions (input.h) and the player's accessibility options (accessibility.h),
// kept together in the settings file.
#include "engine/input.h"
#include "engine/accessibility.h"
#include "engine/savefile.h"
#include "engine/log.h"
#include "engine/gui.h"
#include <raylib.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAX_ACTIONS 64
#define NAME_CAP    32
#define DEADZONE    0.2f
#define SAVE_DELAY  0.5f

typedef struct {
    char name[NAME_CAP];
    int  def[INPUT_SLOTS], cur[INPUT_SLOTS];
    bool declared;            // the game added it (not only read from the file)
    bool changed;             // the player's bindings, not the defaults
    bool toggle, latched;
} Action;

static struct {
    Action actions[MAX_ACTIONS];
    int    count;
    bool   ready;
    float  sensitivity, text_scale;
    bool   invert_y, high_contrast, reduce_motion;
    char   file[640];
    float  dirty;             // seconds until it is saved; 0: nothing to save
    int    rebind_action, rebind_slot;
    bool   rebinding, just_taken;
    bool   stick[8], stick_before[8];
} C;

static void options_defaults(void) {
    C.sensitivity = C.text_scale = 1;
    C.invert_y = C.high_contrast = C.reduce_motion = false;
}

static Action *find(const char *name) {
    for (int i = 0; i < C.count; i++)
        if (strcmp(C.actions[i].name, name) == 0) return &C.actions[i];
    return NULL;
}

static bool name_ok(const char *name) {
    if (!name || !name[0] || strlen(name) >= NAME_CAP) return false;
    for (const char *p = name; *p; p++)
        if ((unsigned char)*p <= ' ') return false;
    return true;
}

static Action *make(const char *name) {
    Action *a = find(name);
    if (a) return a;
    if (!name_ok(name) || C.count >= MAX_ACTIONS) {
        Log_Error("Input: cannot add the action '%s' (no spaces, up to %d letters, %d actions)", name ? name : "", NAME_CAP - 1, MAX_ACTIONS);
        return NULL;
    }
    a = &C.actions[C.count++];
    memset(a, 0, sizeof *a);
    snprintf(a->name, sizeof a->name, "%s", name);
    return a;
}

static void add(const char *name, int k0, int k1, int pad) {
    Action *a = make(name);
    if (!a) return;
    a->def[0] = k0; a->def[1] = k1; a->def[2] = pad;
    a->declared = true;
    if (!a->changed) memcpy(a->cur, a->def, sizeof a->cur);
}

static void ensure(void) {
    if (C.ready) return;
    C.ready = true;
    options_defaults();
    add("move_forward", KEY_W, KEY_UP, INPUT_STICK(1, 0));
    add("move_back", KEY_S, KEY_DOWN, INPUT_STICK(1, 1));
    add("move_left", KEY_A, KEY_LEFT, INPUT_STICK(0, 0));
    add("move_right", KEY_D, KEY_RIGHT, INPUT_STICK(0, 1));
    add("run", KEY_LEFT_SHIFT, KEY_RIGHT_SHIFT, INPUT_PAD(GAMEPAD_BUTTON_LEFT_THUMB));
    add("jump", KEY_SPACE, 0, INPUT_PAD(GAMEPAD_BUTTON_RIGHT_FACE_DOWN));
}

static void changed(void) { C.dirty = SAVE_DELAY; }

// ---------- Codes ----------

static bool code_ok(int code) {
    return code == 0 || (code >= 32 && code < 512) || (code >= 1000 && code <= 1006) ||
           (code > 2000 && code <= 2000 + GAMEPAD_BUTTON_RIGHT_THUMB) || (code >= 3000 && code < 3008);
}

static float stick_value(int code) {          // 0..1 past the dead zone
    int i = code - 3000;
    if (!IsGamepadAvailable(0)) return 0;
    float v = GetGamepadAxisMovement(0, i / 2) * ((i & 1) ? 1.0f : -1.0f);
    return v <= DEADZONE ? 0 : fminf(1, (v - DEADZONE) / (1 - DEADZONE));
}

static float code_value(int code) {
    if (code == 0 || Input_Capturing()) return 0;
    if (code >= 3000) return stick_value(code);
    if (code >= 2000) return !Gui_WantsKeyboard() && IsGamepadAvailable(0) && IsGamepadButtonDown(0, code - 2000) ? 1.0f : 0;
    if (code >= 1000) return Input_MouseDown(code - 1000) ? 1.0f : 0;
    return Input_KeyDown(code) ? 1.0f : 0;
}

static bool code_pressed(int code) {
    if (code == 0 || Input_Capturing()) return false;
    if (code >= 3000) return C.stick[code - 3000] && !C.stick_before[code - 3000];
    if (code >= 2000) return !Gui_WantsKeyboard() && IsGamepadAvailable(0) && IsGamepadButtonPressed(0, code - 2000);
    if (code >= 1000) return Input_MousePressed(code - 1000);
    return Input_KeyPressed(code);
}

const char *Input_CodeName(int code) {
    static char name[32];
    static const char *mouse[] = { "Left mouse", "Right mouse", "Middle mouse", "Mouse 4", "Mouse 5", "Mouse 6", "Mouse 7" };
    static const char *pad[] = { "?", "D-pad up", "D-pad right", "D-pad down", "D-pad left", "Pad Y", "Pad B", "Pad A", "Pad X",
                                 "Pad LB", "Pad LT", "Pad RB", "Pad RT", "Pad Back", "Pad Guide", "Pad Start", "Left stick click", "Right stick click" };
    static const char *stick[] = { "Left stick left", "Left stick right", "Left stick up", "Left stick down",
                                   "Right stick left", "Right stick right", "Right stick up", "Right stick down" };
    static const struct { int key; const char *name; } keys[] = {
        { KEY_SPACE, "Space" }, { KEY_ESCAPE, "Escape" }, { KEY_ENTER, "Enter" }, { KEY_TAB, "Tab" }, { KEY_BACKSPACE, "Backspace" },
        { KEY_INSERT, "Insert" }, { KEY_DELETE, "Delete" }, { KEY_RIGHT, "Right" }, { KEY_LEFT, "Left" }, { KEY_DOWN, "Down" }, { KEY_UP, "Up" },
        { KEY_PAGE_UP, "Page up" }, { KEY_PAGE_DOWN, "Page down" }, { KEY_HOME, "Home" }, { KEY_END, "End" }, { KEY_CAPS_LOCK, "Caps lock" },
        { KEY_LEFT_SHIFT, "Left Shift" }, { KEY_LEFT_CONTROL, "Left Ctrl" }, { KEY_LEFT_ALT, "Left Alt" },
        { KEY_RIGHT_SHIFT, "Right Shift" }, { KEY_RIGHT_CONTROL, "Right Ctrl" }, { KEY_RIGHT_ALT, "Right Alt" },
    };
    if (code == 0) return "-";
    if (!code_ok(code)) return "?";
    if (code >= 3000) return stick[code - 3000];
    if (code >= 2000) return pad[code - 2000];
    if (code >= 1000) return mouse[code - 1000];
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++)
        if (keys[i].key == code) return keys[i].name;
    if (code >= KEY_F1 && code <= KEY_F12) snprintf(name, sizeof name, "F%d", code - KEY_F1 + 1);
    else if (code >= KEY_KP_0 && code <= KEY_KP_9) snprintf(name, sizeof name, "Keypad %d", code - KEY_KP_0);
    else if (code > ' ' && code <= 'Z') snprintf(name, sizeof name, "%c", code);
    else {
        const char *k = GetKeyName(code);
        if (k) snprintf(name, sizeof name, "%s", k);
        else snprintf(name, sizeof name, "Key %d", code);
    }
    return name;
}

// ---------- Actions ----------

void Input_AddAction(const char *action, int key, int other_key, int pad) {
    ensure();
    if (!code_ok(key) || !code_ok(other_key) || !code_ok(pad)) { Log_Error("Input: a bad binding code for '%s'", action ? action : ""); return; }
    add(action, key, other_key, pad);
}

static Action *asked(const char *name) {
    ensure();
    Action *a = name ? find(name) : NULL;
    if (a && a->declared) return a;
    static char warned[NAME_CAP];                      // once per name, not every frame
    if (name && strncmp(warned, name, NAME_CAP - 1) != 0) {
        snprintf(warned, sizeof warned, "%s", name);
        Log_Warning("Input: no action called '%s' (Input.AddAction adds one)", name);
    }
    return NULL;
}

static float raw_value(const Action *a) {
    float v = 0;
    for (int i = 0; i < INPUT_SLOTS; i++) v = fmaxf(v, code_value(a->cur[i]));
    return v;
}

static bool raw_pressed(const Action *a) {
    for (int i = 0; i < INPUT_SLOTS; i++)
        if (code_pressed(a->cur[i])) return true;
    return false;
}

float Input_ActionValue(const char *action) {
    const Action *a = asked(action);
    if (!a) return 0;
    if (a->toggle) return a->latched && !Input_Capturing() ? 1.0f : 0;
    return raw_value(a);
}

bool Input_ActionDown(const char *action) { return Input_ActionValue(action) >= 0.5f; }

bool Input_ActionPressed(const char *action) {
    const Action *a = asked(action);
    return a && raw_pressed(a);
}

int Input_ActionCount(void) {
    ensure();
    int n = 0;
    for (int i = 0; i < C.count; i++) n += C.actions[i].declared;
    return n;
}

const char *Input_ActionName(int index) {
    ensure();
    for (int i = 0; i < C.count; i++)
        if (C.actions[i].declared && index-- == 0) return C.actions[i].name;
    return "";
}

int Input_Binding(const char *action, int slot) {
    const Action *a = asked(action);
    return a && slot >= 0 && slot < INPUT_SLOTS ? a->cur[slot] : 0;
}

void Input_Rebind(const char *action, int slot, int code) {
    Action *a = asked(action);
    if (!a) return;
    if (slot < 0 || slot >= INPUT_SLOTS || !code_ok(code)) { Log_Error("Input: cannot bind code %d to slot %d of '%s'", code, slot, action); return; }
    a->cur[slot] = code;
    a->changed = true;
    changed();
}

void Input_ResetBindings(void) {
    ensure();
    for (int i = 0; i < C.count; i++) {
        Action *a = &C.actions[i];
        memcpy(a->cur, a->def, sizeof a->cur);
        a->changed = a->toggle = a->latched = false;
    }
    changed();
}

const char *Input_Conflict(const char *action, int code) {
    ensure();
    if (code == 0) return "";
    for (int i = 0; i < C.count; i++) {
        const Action *a = &C.actions[i];
        if (!a->declared || (action && strcmp(a->name, action) == 0)) continue;
        for (int s = 0; s < INPUT_SLOTS; s++)
            if (a->cur[s] == code) return a->name;
    }
    return "";
}

void Input_SetToggle(const char *action, bool toggle) {
    Action *a = asked(action);
    if (!a || a->toggle == toggle) return;
    a->toggle = toggle;
    a->latched = false;
    changed();
}

bool Input_Toggle(const char *action) {
    const Action *a = asked(action);
    return a && a->toggle;
}

// ---------- Rebinding ----------

void Input_StartRebind(const char *action, int slot) {
    Action *a = asked(action);
    if (!a || slot < 0 || slot >= INPUT_SLOTS) return;
    C.rebind_action = (int)(a - C.actions);
    C.rebind_slot = slot;
    C.rebinding = true;
}

bool Input_Rebinding(void)    { return C.rebinding; }
void Input_CancelRebind(void) { C.rebinding = false; }
bool Input_Capturing(void)    { return C.rebinding || C.just_taken; }

// The key, button or stick pushed this frame (0: none)
static int pushed(void) {
    for (int k = 32; k < 512; k++)
        if (IsKeyPressed(k)) return k;
    for (int b = 0; b <= 6; b++)
        if (IsMouseButtonPressed(b)) return INPUT_MOUSE(b);
    if (IsGamepadAvailable(0))
        for (int b = 1; b <= GAMEPAD_BUTTON_RIGHT_THUMB; b++)
            if (IsGamepadButtonPressed(0, b)) return INPUT_PAD(b);
    for (int i = 0; i < 8; i++)
        if (C.stick[i] && !C.stick_before[i]) return 3000 + i;
    return 0;
}

void Input_Update(float dt) {
    ensure();
    for (int i = 0; i < 8; i++) {
        C.stick_before[i] = C.stick[i];
        C.stick[i] = stick_value(3000 + i) >= 0.5f;
    }
    C.just_taken = false;
    if (C.rebinding) {
        int code = pushed();
        if (code == KEY_ESCAPE || code == INPUT_PAD(GAMEPAD_BUTTON_MIDDLE_RIGHT)) {
            C.rebinding = false;
            C.just_taken = true;
        } else if (code && code_ok(code)) {
            C.rebinding = false;
            C.just_taken = true;
            Action *a = &C.actions[C.rebind_action];
            a->cur[C.rebind_slot] = code;
            a->changed = true;
            changed();
        }
    }
    for (int i = 0; i < C.count; i++) {
        Action *a = &C.actions[i];
        if (a->toggle && raw_pressed(a)) a->latched = !a->latched;
    }
    if (C.dirty > 0) {
        C.dirty -= dt;
        if (C.dirty <= 0) Input_SaveSettings();
    }
}

// ---------- Looking ----------

float Input_LookSensitivity(void) { ensure(); return C.sensitivity; }
bool  Input_LookInvertY(void)     { ensure(); return C.invert_y; }

void Input_SetLookSensitivity(float multiplier) {
    ensure();
    if (multiplier != multiplier) return;
    multiplier = fminf(5, fmaxf(0.1f, multiplier));
    if (multiplier != C.sensitivity) { C.sensitivity = multiplier; changed(); }
}

void Input_SetLookInvertY(bool invert) {
    ensure();
    if (invert != C.invert_y) { C.invert_y = invert; changed(); }
}

void Input_StickLook(float dt, float *dx, float *dy) {
    ensure();
    float k = Input_Capturing() ? 0 : 800 * dt * C.sensitivity;   // full push: 800 mouse pixels a second
    *dx = (stick_value(INPUT_STICK(2, 1)) - stick_value(INPUT_STICK(2, 0))) * k;
    *dy = (stick_value(INPUT_STICK(3, 1)) - stick_value(INPUT_STICK(3, 0))) * k * (C.invert_y ? -1 : 1);
}

// ---------- Accessibility ----------

float Accessibility_TextScale(void)    { ensure(); return C.text_scale; }
bool  Accessibility_HighContrast(void) { ensure(); return C.high_contrast; }
bool  Accessibility_ReduceMotion(void) { ensure(); return C.reduce_motion; }

void Accessibility_SetTextScale(float scale) {
    ensure();
    if (scale != scale) return;
    scale = fminf(1.75f, fmaxf(0.75f, scale));
    if (scale != C.text_scale) { C.text_scale = scale; changed(); }
}

void Accessibility_SetHighContrast(bool on) {
    ensure();
    if (on != C.high_contrast) { C.high_contrast = on; changed(); }
}

void Accessibility_SetReduceMotion(bool on) {
    ensure();
    if (on != C.reduce_motion) { C.reduce_motion = on; changed(); }
}

void Accessibility_Reset(void) {
    ensure();
    options_defaults();
    changed();
}

// ---------- The settings file ----------
//
//     EBCONTROLS 1
//     look <sensitivity> <invert_y>
//     see <text_scale> <high_contrast> <reduce_motion>
//     action <name> <changed> <code> <code> <code> <toggle>

bool Input_SaveSettings(void) {
    ensure();
    C.dirty = 0;
    if (!C.file[0]) return false;
    char folder[640];
    snprintf(folder, sizeof folder, "%s", C.file);
    char *slash = strrchr(folder, '/');
    if (!slash) slash = strrchr(folder, '\\');
    if (slash) { *slash = 0; if (folder[0] && !SaveFile_MakeFolder(folder)) return false; }
    char tmp[660];
    snprintf(tmp, sizeof tmp, "%s.tmp", C.file);
    FILE *f = fopen(tmp, "w");
    if (!f) return false;
    fprintf(f, "EBCONTROLS 1\nlook %.3f %d\nsee %.3f %d %d\n", C.sensitivity, C.invert_y, C.text_scale, C.high_contrast, C.reduce_motion);
    for (int i = 0; i < C.count; i++) {
        const Action *a = &C.actions[i];
        if (a->changed || a->toggle)
            fprintf(f, "action %s %d %d %d %d %d\n", a->name, a->changed, a->cur[0], a->cur[1], a->cur[2], a->toggle);
    }
    bool ok = fclose(f) == 0;
    if (ok) {
        remove(C.file);                       // (Windows will not rename over a file)
        ok = rename(tmp, C.file) == 0;
    }
    if (!ok) remove(tmp);
    return ok;
}

static void load(void) {
    FILE *f = fopen(C.file, "r");
    if (!f) return;
    char line[256];
    if (fgets(line, sizeof line, f) && strncmp(line, "EBCONTROLS 1", 12) == 0)
        while (fgets(line, sizeof line, f)) {
            float v;
            int a, b, c, d, e;
            char name[NAME_CAP];
            if (sscanf(line, "look %f %d", &v, &a) == 2) {
                Input_SetLookSensitivity(v);
                C.invert_y = a != 0;
            } else if (sscanf(line, "see %f %d %d", &v, &a, &b) == 3) {
                Accessibility_SetTextScale(v);
                C.high_contrast = a != 0;
                C.reduce_motion = b != 0;
            } else if (sscanf(line, "action %31s %d %d %d %d %d", name, &a, &b, &c, &d, &e) == 6) {
                Action *act = make(name);
                if (!act) continue;
                if (a && code_ok(b) && code_ok(c) && code_ok(d)) {
                    act->changed = true;
                    act->cur[0] = b; act->cur[1] = c; act->cur[2] = d;
                }
                act->toggle = e != 0;
            }
        }
    fclose(f);
    C.dirty = 0;
}

// Actions stay declared (a game may add its own before the file is set); everything the
// player or the last game chose goes back to normal first
void Input_SetSettingsFile(const char *path) {
    ensure();
    if (C.dirty > 0) Input_SaveSettings();
    options_defaults();
    for (int i = 0; i < C.count; i++) {
        Action *x = &C.actions[i];
        memcpy(x->cur, x->def, sizeof x->cur);
        x->changed = x->toggle = x->latched = false;
    }
    C.rebinding = C.just_taken = false;
    snprintf(C.file, sizeof C.file, "%s", path ? path : "");
    if (C.file[0]) load();
    C.dirty = 0;
}
