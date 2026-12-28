// Hooks (hooks.h)
#include "engine/hooks.h"
#include "engine/profiler.h"
#include "engine/render.h"
#include "raymath.h"
#include <string.h>

typedef struct { char name[HOOK_NAME_MAX]; int stage; SystemHookFn sfn; DrawHookFn dfn; void *user; } Hook;

static Hook sys[HOOK_MAX], draw[HOOK_MAX];
static int  n_sys, n_draw;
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

void Hooks_Clear(void) { n_sys = n_draw = 0; }
void Hooks_SetWorld(World *world) { hook_world = world; }
int  Hooks_Count(void) { return n_sys + n_draw; }

void Hooks_RunSystems(HookStage stage, World *world, float dt) {
    if (n_sys == 0) return;
    PROFILE_ZONE(z, "Hooks");
    Profiler_Begin(z);
    for (int i = 0; i < n_sys; i++) {                  // by index: a hook may add or remove hooks
        if (sys[i].stage != (int)stage) continue;
        SystemHookFn fn = sys[i].sfn;
        void *user = sys[i].user;
        fn(world, dt, user);
    }
    Profiler_End(z);
}

void Hooks_RunDraw(DrawHookStage stage, Matrix view, Matrix projection, Vector3 eye, bool shadow, unsigned depth_shader) {
    if (n_draw == 0) return;
    DrawHookInfo info = { stage, view, projection, eye, shadow, depth_shader };
    for (int i = 0; i < n_draw; i++) {
        if (draw[i].stage != (int)stage) continue;
        DrawHookFn fn = draw[i].dfn;
        void *user = draw[i].user;
        fn(hook_world, &info, user);
    }
}

void Hooks_RunDrawNow(DrawHookStage stage) {
    if (n_draw == 0) return;
    Matrix view = Render_View();
    Matrix inv = MatrixInvert(view);
    Hooks_RunDraw(stage, view, Render_Projection(), (Vector3){ inv.m12, inv.m13, inv.m14 }, false, 0);
}
