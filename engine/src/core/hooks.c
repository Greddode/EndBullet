// Hooks (hooks.h)
#include "engine/hooks.h"
#include "engine/log.h"
#include "engine/profiler.h"
#include "engine/render.h"
#include "raymath.h"
#include <stdio.h>
#include <string.h>

typedef struct { char name[HOOK_NAME_MAX]; int stage; SystemHookFn sfn; DrawHookFn dfn; void *user; } Hook;

static Hook sys[HOOK_MAX], draw[HOOK_MAX];
static int  n_sys, n_draw;

// Hooks_Order: "first runs before second". Kept by name, so one may be declared before the other is added.
#define ORDER_MAX (HOOK_MAX * 2)
typedef struct { char first[HOOK_NAME_MAX], second[HOOK_NAME_MAX]; } Order;
static Order sys_order[ORDER_MAX], draw_order[ORDER_MAX];
static int   n_sys_order, n_draw_order;
static World *hook_world;

static bool add(Hook *list, int *n, int stage, const char *name, SystemHookFn sfn, DrawHookFn dfn, void *user) {
    if ((!sfn && !dfn) || !name || !name[0]) return false;
    for (int i = 0; i < *n; i++)
        if (strncmp(list[i].name, name, HOOK_NAME_MAX - 1) == 0) {      // the same name: replaced, keeping its place
            list[i].stage = stage; list[i].sfn = sfn; list[i].dfn = dfn; list[i].user = user;
            return true;
        }
    if (*n >= HOOK_MAX) return false;
    Hook *h = &list[(*n)++];
    strncpy(h->name, name, HOOK_NAME_MAX - 1);
    h->name[HOOK_NAME_MAX - 1] = 0;
    h->stage = stage; h->sfn = sfn; h->dfn = dfn; h->user = user;
    return true;
}

static bool remove_named(Hook *list, int *n, const char *name) {
    if (!name) return false;
    for (int i = 0; i < *n; i++)
        if (strncmp(list[i].name, name, HOOK_NAME_MAX - 1) == 0) {
            memmove(&list[i], &list[i + 1], sizeof(Hook) * (size_t)(*n - i - 1));
            (*n)--;
            return true;
        }
    return false;
}

bool Hooks_AddSystem(HookStage stage, const char *name, SystemHookFn fn, void *user) {
    if (stage < 0 || stage >= HOOK_STAGE_COUNT) return false;
    return add(sys, &n_sys, (int)stage, name, fn, NULL, user);
}
bool Hooks_RemoveSystem(const char *name) { return remove_named(sys, &n_sys, name); }

bool Hooks_AddDraw(DrawHookStage stage, const char *name, DrawHookFn fn, void *user) {
    if (stage < 0 || stage >= DRAW_STAGE_COUNT) return false;
    return add(draw, &n_draw, (int)stage, name, NULL, fn, user);
}
bool Hooks_RemoveDraw(const char *name) { return remove_named(draw, &n_draw, name); }

void Hooks_Clear(void) { n_sys = n_draw = 0; n_sys_order = n_draw_order = 0; }
void Hooks_SetWorld(World *world) { hook_world = world; }
int  Hooks_Count(void) { return n_sys + n_draw; }

static bool order_add(Order *list, int *n, const char *first, const char *second) {
    if (!first || !second || !first[0] || !second[0] || strncmp(first, second, HOOK_NAME_MAX - 1) == 0) return false;
    for (int i = 0; i < *n; i++)
        if (strncmp(list[i].first, first, HOOK_NAME_MAX - 1) == 0 && strncmp(list[i].second, second, HOOK_NAME_MAX - 1) == 0) return true;
    if (*n >= ORDER_MAX) return false;
    snprintf(list[*n].first, HOOK_NAME_MAX, "%s", first);
    snprintf(list[*n].second, HOOK_NAME_MAX, "%s", second);
    (*n)++;
    return true;
}
bool Hooks_Order(const char *first, const char *second)     { return order_add(sys_order, &n_sys_order, first, second); }
bool Hooks_OrderDraw(const char *first, const char *second) { return order_add(draw_order, &n_draw_order, first, second); }

// The hooks of one stage, in the order they run: the order they were added in, except that every hook comes after the ones that must
// run before it. Hooks left in a cycle run last, in the order they were added (logged once). Returns how many.
static int ordered(const Hook *list, int n, int stage, const Order *rules, int n_rules, int out[HOOK_MAX]) {
    int inside[HOOK_MAX], count = 0;
    for (int i = 0; i < n; i++) if (list[i].stage == stage) inside[count++] = i;
    if (n_rules == 0) { memcpy(out, inside, sizeof(int) * (size_t)count); return count; }
    int waiting[HOOK_MAX] = { 0 };                           // how many unplaced hooks each must still wait for
    for (int a = 0; a < count; a++)
        for (int r = 0; r < n_rules; r++) {
            if (strncmp(list[inside[a]].name, rules[r].second, HOOK_NAME_MAX - 1) != 0) continue;
            for (int b = 0; b < count; b++) if (strncmp(list[inside[b]].name, rules[r].first, HOOK_NAME_MAX - 1) == 0) waiting[a]++;
        }
    bool placed[HOOK_MAX] = { false };
    int done = 0;
    while (done < count) {
        int pick = -1;
        for (int a = 0; a < count && pick < 0; a++) if (!placed[a] && waiting[a] == 0) pick = a;
        if (pick < 0) {
            static bool told;
            if (!told) { told = true; Log_Warning("Hooks: hooks that must run before each other form a loop; they run in the order they were added"); }
            for (int a = 0; a < count; a++) if (!placed[a]) { placed[a] = true; out[done++] = inside[a]; }
            break;
        }
        placed[pick] = true;
        out[done++] = inside[pick];
        for (int a = 0; a < count; a++) {
            if (placed[a]) continue;
            for (int r = 0; r < n_rules; r++)
                if (strncmp(list[inside[pick]].name, rules[r].first, HOOK_NAME_MAX - 1) == 0 && strncmp(list[inside[a]].name, rules[r].second, HOOK_NAME_MAX - 1) == 0) waiting[a]--;
        }
    }
    return count;
}

void Hooks_RunSystems(HookStage stage, World *world, float dt) {
    if (n_sys == 0) return;
    PROFILE_ZONE(z, "Hooks");
    Profiler_Begin(z);
    if (n_sys_order == 0) {
        for (int i = 0; i < n_sys; i++) {              // by index: a hook may add or remove hooks
            if (sys[i].stage != (int)stage) continue;
            SystemHookFn fn = sys[i].sfn;
            void *user = sys[i].user;
            fn(world, dt, user);
        }
    } else {
        int run[HOOK_MAX];
        Hook copy[HOOK_MAX];
        memcpy(copy, sys, sizeof(Hook) * (size_t)n_sys);
        int n = ordered(copy, n_sys, (int)stage, sys_order, n_sys_order, run);
        for (int k = 0; k < n; k++) {                  // (one that an earlier hook removed does not run)
            const Hook *h = &copy[run[k]];
            bool alive = false;
            for (int i = 0; i < n_sys && !alive; i++) alive = strncmp(sys[i].name, h->name, HOOK_NAME_MAX - 1) == 0;
            if (alive) h->sfn(world, dt, h->user);
        }
    }
    Profiler_End(z);
}

void Hooks_RunDraw(DrawHookStage stage, Matrix view, Matrix projection, Vector3 eye, bool shadow, unsigned depth_shader) {
    if (n_draw == 0) return;
    DrawHookInfo info = { stage, view, projection, eye, shadow, depth_shader };
    if (n_draw_order == 0) {
        for (int i = 0; i < n_draw; i++) {
            if (draw[i].stage != (int)stage) continue;
            DrawHookFn fn = draw[i].dfn;
            void *user = draw[i].user;
            fn(hook_world, &info, user);
        }
        return;
    }
    int run[HOOK_MAX];
    Hook copy[HOOK_MAX];
    memcpy(copy, draw, sizeof(Hook) * (size_t)n_draw);
    int n = ordered(copy, n_draw, (int)stage, draw_order, n_draw_order, run);
    for (int k = 0; k < n; k++) copy[run[k]].dfn(hook_world, &info, copy[run[k]].user);
}

void Hooks_RunDrawNow(DrawHookStage stage) {
    if (n_draw == 0) return;
    Matrix view = Render_View();
    Matrix inv = MatrixInvert(view);
    Hooks_RunDraw(stage, view, Render_Projection(), (Vector3){ inv.m12, inv.m13, inv.m14 }, false, 0);
}
