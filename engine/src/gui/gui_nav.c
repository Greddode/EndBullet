#include "gui/gui_internal.h"
#include "engine/scene.h"
#include <math.h>
#include <string.h>

// Keyboard and gamepad navigation (gui.h): the arrow keys, Tab and the d-pad move the focus
// between the widgets of a Canvas with navigate on, Enter, Space and the gamepad's A press it.

static Entity nav;
static bool   nav_shown, took_keys;
static const World *state_world;

Entity Gui_NavFocused(void) { return nav; }
bool   GuiNav_TookKeys(void) { return took_keys; }
void   GuiNav_Skip(void) { took_keys = false; }
void   GuiNav_Reset(void) { nav = ENTITY_NULL; nav_shown = took_keys = false; }

static void set_nav(Entity entity) {
    if (entity == nav) return;
    if (nav) Gui_Emit(GUI_EVENT_FOCUS_EXITED, nav, 0);
    nav = entity;
    if (nav) Gui_Emit(GUI_EVENT_FOCUS_ENTERED, nav, 0);
}

static bool focusable(const World *world, GuiIds *g, Entity entity) {
    const CFocus *f = Gui_Get(world, entity, g->focus);
    if (f && f->skip) return false;
    const CButton *b = Gui_Get(world, entity, g->button);
    if (b) return !b->disabled;
    const CCheckBox *c = Gui_Get(world, entity, g->checkbox);
    if (c) return !c->disabled;
    const CSlider *s = Gui_Get(world, entity, g->slider);
    if (s) return !s->disabled;
    const CTextBox *t = Gui_Get(world, entity, g->textbox);
    if (t) return t->editable;
    return GuiData_Focusable(world, g, entity) || Gui_Get(world, entity, g->dropdown) || Gui_Get(world, entity, g->listbox) || Gui_Get(world, entity, g->tabs) || f;
}

#define MAX_CAND 256

static Vector2 center(const GuiItem *it) { return (Vector2){ it->screen.x + it->screen.width * 0.5f, it->screen.y + it->screen.height * 0.5f }; }

static bool key_hit(int k) { return IsKeyPressed(k) || IsKeyPressedRepeat(k); }
static bool pad_hit(int b) { return IsGamepadAvailable(0) && IsGamepadButtonPressed(0, b); }

static int find(const Entity *c, int n, Entity entity) { for (int i = 0; i < n; i++) if (c[i] == entity) return i; return -1; }

// The widget the arrow key leads to: its Focus neighbour, else the nearest one that way
static Entity step(const World *world, GuiIds *g, const GuiItem *items, const int *idx, const Entity *cand, int n, int cur, GuiKey dir) {
    const CFocus *f = Gui_Get(world, cand[cur], g->focus);
    Entity named = f ? (dir == GUI_KEY_UP ? f->up : dir == GUI_KEY_DOWN ? f->down : dir == GUI_KEY_LEFT ? f->left : f->right) : ENTITY_NULL;
    if (named && World_IsAlive(world, named) && find(cand, n, named) >= 0) return named;
    Vector2 c = center(&items[idx[cur]]), d = { dir == GUI_KEY_LEFT ? -1.0f : dir == GUI_KEY_RIGHT ? 1.0f : 0, dir == GUI_KEY_UP ? -1.0f : dir == GUI_KEY_DOWN ? 1.0f : 0 };
    float best = 1e30f;
    Entity pick = ENTITY_NULL;
    for (int i = 0; i < n; i++) {
        if (i == cur) continue;
        Vector2 v = { center(&items[idx[i]]).x - c.x, center(&items[idx[i]]).y - c.y };
        float along = v.x * d.x + v.y * d.y, perp = fabsf(v.x * d.y - v.y * d.x);
        if (along < 1) continue;
        float score = along * along + 4 * perp * perp;
        if (score < best) { best = score; pick = cand[i]; }
    }
    return pick;
}

void GuiNav_Update(World *world, GuiIds *g, bool typing) {
    took_keys = false;
    if (world != state_world) { state_world = world; nav = ENTITY_NULL; nav_shown = false; }
    int n;
    const GuiItem *items = Gui_Items(&n);
    Entity cand[MAX_CAND];
    int idx[MAX_CAND], cn = 0;
    for (int i = 0; i < n && cn < MAX_CAND; i++) {
        const CCanvas *cv = items[i].canvas ? Gui_Get(world, items[i].canvas, g->canvas) : NULL;
        if (!cv || !cv->navigate || !focusable(world, g, items[i].e)) continue;
        cand[cn] = items[i].e; idx[cn++] = i;
    }
    int cur = nav ? find(cand, cn, nav) : -1;
    if (nav && cur < 0) { set_nav(ENTITY_NULL); GuiWidgets_Close(); }
    if (!cn || typing) return;

    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool up = key_hit(KEY_UP) || pad_hit(GAMEPAD_BUTTON_LEFT_FACE_UP), down = key_hit(KEY_DOWN) || pad_hit(GAMEPAD_BUTTON_LEFT_FACE_DOWN);
    bool left = key_hit(KEY_LEFT) || pad_hit(GAMEPAD_BUTTON_LEFT_FACE_LEFT), right = key_hit(KEY_RIGHT) || pad_hit(GAMEPAD_BUTTON_LEFT_FACE_RIGHT);
    bool tab = IsKeyPressed(KEY_TAB) && !IsCursorHidden();
    bool accept = (cur >= 0 && IsKeyPressed(KEY_SPACE) && nav_shown) || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || pad_hit(GAMEPAD_BUTTON_RIGHT_FACE_DOWN);
    bool cancel = IsKeyPressed(KEY_ESCAPE) || pad_hit(GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);
    if (!(up || down || left || right || tab || accept || cancel)) return;
    if (cur < 0) {                                  // the first key puts the focus on the first widget
        if (accept || cancel) return;
        set_nav(cand[0]);
        nav_shown = true; took_keys = true;
        return;
    }
    nav_shown = true;
    took_keys = true;
    Entity entity = cand[cur];
    GuiKey keys[6]; int kn = 0;
    if (up) keys[kn++] = GUI_KEY_UP;
    if (down) keys[kn++] = GUI_KEY_DOWN;
    if (left) keys[kn++] = GUI_KEY_LEFT;
    if (right) keys[kn++] = GUI_KEY_RIGHT;
    if (accept) keys[kn++] = GUI_KEY_ACCEPT;
    if (cancel) keys[kn++] = GUI_KEY_CANCEL;
    bool moved_off = false;
    for (int k = 0; k < kn && !moved_off; k++) {
        GuiKey key = keys[k];
        if (GuiWidgets_Key(world, g, entity, key)) continue;                  // a list, a dropdown, tabs
        CSlider *sl = Gui_Get(world, entity, g->slider);
        if (sl && (key == GUI_KEY_LEFT || key == GUI_KEY_RIGHT)) {
            float range = sl->max - sl->min, st = sl->step > 0 ? sl->step : range / 20;
            float v = sl->value + (key == GUI_KEY_LEFT ? -st : st);
            float lo = fminf(sl->min, sl->max), hi = fmaxf(sl->min, sl->max);
            v = v < lo ? lo : v > hi ? hi : v;
            if (v != sl->value) { sl->value = v; Gui_Emit(GUI_EVENT_VALUE_CHANGED, entity, v); }
            continue;
        }
        if (key == GUI_KEY_ACCEPT) {
            CButton *b = Gui_Get(world, entity, g->button);
            CCheckBox *cb = Gui_Get(world, entity, g->checkbox);
            if (b && !b->disabled) {
                if (b->toggle) { b->on = !b->on; Gui_Emit(GUI_EVENT_TOGGLED, entity, b->on); }
                Gui_Emit(GUI_EVENT_PRESSED, entity, b->on);
            } else if (cb && !cb->disabled) { cb->checked = !cb->checked; Gui_Emit(GUI_EVENT_TOGGLED, entity, cb->checked); }
            else if (Gui_Get(world, entity, g->textbox)) Gui_Focus(world, entity);
            continue;
        }
        if (key == GUI_KEY_CANCEL) continue;
        Entity to = step(world, g, items, idx, cand, cn, cur, key);
        if (to) { GuiWidgets_Close(); set_nav(to); moved_off = true; }
    }
    if (tab && !moved_off) {
        int to = (cur + (shift ? cn - 1 : 1)) % cn;
        GuiWidgets_Close();
        set_nav(cand[to]);
    }
}

void Gui_NavFocus(World *world, Entity entity) {
    GuiIds g = Gui_Ids(world);
    (void)g;
    state_world = world;
    set_nav(entity && World_IsAlive(world, entity) ? entity : ENTITY_NULL);
    nav_shown = nav != ENTITY_NULL;
}

void GuiNav_Mouse(World *world, GuiIds *g, Entity clicked) {
    nav_shown = false;
    if (clicked && clicked != nav && focusable(world, g, clicked)) set_nav(clicked);
}

void GuiNav_DrawRing(const World *world, GuiIds *g, const GuiItem *items, int n) {
    if (!nav || !nav_shown) return;
    for (int i = 0; i < n; i++) {
        if (items[i].e != nav) continue;
        const Theme *th = GuiTheme_Of(world, g, items[i].canvas);
        if (!th) th = Gui_Theme("");
        float s = items[i].scale, grow = 3 * s;
        Rectangle r = items[i].screen;
        r = (Rectangle){ r.x - grow, r.y - grow, r.width + 2 * grow, r.height + 2 * grow };
        GuiDraw_Scissor(GuiLayout_Screen());
        GuiDraw_Style(&th->focus, r, items[i].modulate, s);
        return;
    }
}
