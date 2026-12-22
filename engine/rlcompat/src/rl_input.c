// Input beyond rl_core.c's keys and mouse: the queue of pressed keys, key names, touch points
// and gestures (raylib's rgestures.h, vendored in external/, zlib licence). As in raylib on the
// desktop, the mouse stands in for touch point 0 when no touch screen has been used, and its
// left button drives the gestures. rl_core.c passes each event and frame end here.
#include "rl_internal.h"
#include "sokol_app.h"
#include <string.h>
#include <math.h>

#define RGESTURES_IMPLEMENTATION
#include "rgestures.h"

#define KEY_QUEUE 16

static struct {
    int keys[KEY_QUEUE], nkeys;
    Vector2 pos[MAX_TOUCH_POINTS];
    int ids[MAX_TOUCH_POINTS], count;
    bool touched;                       // a real touch event has arrived
} I;

static void gesture(int action, const Vector2 *pos, const int *ids, int count) {
    GestureEvent g = { .touchAction = action, .pointCount = count };
    float w = (float)GetScreenWidth(), h = (float)GetScreenHeight();
    for (int i = 0; i < count && i < MAX_TOUCH_POINTS; i++) {
        g.pointId[i] = ids[i];
        g.position[i] = (Vector2){ pos[i].x / (w > 0 ? w : 1), pos[i].y / (h > 0 ? h : 1) };
    }
    ProcessGestureEvent(g);
}

static void touches(const sapp_event *e, int action) {
    I.touched = true;
    I.count = 0;
    Vector2 changed[MAX_TOUCH_POINTS];
    int changed_ids[MAX_TOUCH_POINTS], nchanged = 0;
    for (int i = 0; i < e->num_touches; i++) {
        const sapp_touchpoint *t = &e->touches[i];
        Vector2 p = { t->pos_x, t->pos_y };
        bool gone = (action == TOUCH_ACTION_UP || action == TOUCH_ACTION_CANCEL) && t->changed;
        if (!gone && I.count < MAX_TOUCH_POINTS) { I.pos[I.count] = p; I.ids[I.count++] = (int)t->identifier; }
        if (nchanged < MAX_TOUCH_POINTS) { changed[nchanged] = p; changed_ids[nchanged++] = (int)t->identifier; }
    }
    gesture(action, changed, changed_ids, nchanged);
}

void rlc_input_event(const void *ev) {
    const sapp_event *e = ev;
    switch (e->type) {
    case SAPP_EVENTTYPE_KEY_DOWN:
        if (!e->key_repeat && I.nkeys < KEY_QUEUE) I.keys[I.nkeys++] = (int)e->key_code;
        break;
    case SAPP_EVENTTYPE_MOUSE_DOWN:
    case SAPP_EVENTTYPE_MOUSE_UP:
        if (I.touched || e->mouse_button != SAPP_MOUSEBUTTON_LEFT) break;
        gesture(e->type == SAPP_EVENTTYPE_MOUSE_DOWN ? TOUCH_ACTION_DOWN : TOUCH_ACTION_UP,
                &(Vector2){ e->mouse_x, e->mouse_y }, &(int){ 0 }, 1);
        break;
    case SAPP_EVENTTYPE_MOUSE_MOVE:
        if (!I.touched && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) gesture(TOUCH_ACTION_MOVE, &(Vector2){ e->mouse_x, e->mouse_y }, &(int){ 0 }, 1);
        break;
    case SAPP_EVENTTYPE_TOUCHES_BEGAN: touches(e, TOUCH_ACTION_DOWN); break;
    case SAPP_EVENTTYPE_TOUCHES_MOVED: touches(e, TOUCH_ACTION_MOVE); break;
    case SAPP_EVENTTYPE_TOUCHES_ENDED: touches(e, TOUCH_ACTION_UP); break;
    case SAPP_EVENTTYPE_TOUCHES_CANCELLED: touches(e, TOUCH_ACTION_CANCEL); break;
    default: break;
    }
}

void rlc_input_frame_start(void) { UpdateGestures(); }
void rlc_input_frame_end(void) { I.nkeys = 0; }

// --- Keys ---

int GetKeyPressed(void) {
    if (I.nkeys == 0) return 0;
    int k = I.keys[0];
    memmove(I.keys, I.keys + 1, (size_t)--I.nkeys * sizeof I.keys[0]);
    return k;
}

// The character a printable key makes, on a US layout (raylib asks GLFW, which follows the
// active layout); NULL for other keys, as there
const char *GetKeyName(int key) {
    static char name[2];
    static const struct { int key; char c; } punct[] = {
        { KEY_APOSTROPHE, '\'' }, { KEY_COMMA, ',' }, { KEY_MINUS, '-' }, { KEY_PERIOD, '.' }, { KEY_SLASH, '/' },
        { KEY_SEMICOLON, ';' }, { KEY_EQUAL, '=' }, { KEY_LEFT_BRACKET, '[' }, { KEY_BACKSLASH, '\\' },
        { KEY_RIGHT_BRACKET, ']' }, { KEY_GRAVE, '`' }, { KEY_KP_DECIMAL, '.' }, { KEY_KP_DIVIDE, '/' },
        { KEY_KP_MULTIPLY, '*' }, { KEY_KP_SUBTRACT, '-' }, { KEY_KP_ADD, '+' }, { KEY_KP_EQUAL, '=' },
    };
    char c = 0;
    if (key >= KEY_A && key <= KEY_Z) c = (char)('a' + key - KEY_A);
    else if (key >= KEY_ZERO && key <= KEY_NINE) c = (char)('0' + key - KEY_ZERO);
    else if (key >= KEY_KP_0 && key <= KEY_KP_9) c = (char)('0' + key - KEY_KP_0);
    else for (size_t i = 0; i < sizeof punct / sizeof punct[0]; i++) if (punct[i].key == key) c = punct[i].c;
    if (!c) return NULL;
    name[0] = c;
    return name;
}

// --- Touch ---

int GetTouchPointCount(void) { return I.touched ? I.count : (IsMouseButtonDown(MOUSE_BUTTON_LEFT) ? 1 : 0); }

Vector2 GetTouchPosition(int index) {
    if (index < 0 || index >= MAX_TOUCH_POINTS) {
        TRACELOG(LOG_WARNING, "INPUT: Required touch point out of range (Max touch points: %i)", MAX_TOUCH_POINTS);
        return (Vector2){ -1.0f, -1.0f };
    }
    if (!I.touched) return index == 0 ? GetMousePosition() : (Vector2){ -1.0f, -1.0f };
    return index < I.count ? I.pos[index] : (Vector2){ -1.0f, -1.0f };
}

int GetTouchPointId(int index) {
    if (!I.touched) return index == 0 ? 0 : -1;
    return index >= 0 && index < I.count ? I.ids[index] : -1;
}

int GetTouchX(void) { return (int)GetTouchPosition(0).x; }
int GetTouchY(void) { return (int)GetTouchPosition(0).y; }
