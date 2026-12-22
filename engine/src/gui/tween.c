#include "engine/accessibility.h"
#include "gui/gui_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Tweens (gui.h): the Tween component moves one number of an entity from a value to another
// over time; this is the system that does it. It works on any reflected number, not just the
// UI's: "Control.offset_left", "Control.modulate.a", "Transform.position.y", "Light.intensity".

static const char *const ease_names[GUI_EASE_COUNT] = {
    "Linear", "In quad", "Out quad", "In-out quad", "In cubic", "Out cubic", "In-out cubic",
    "In sine", "Out sine", "In-out sine", "Out back", "Out bounce", "Out elastic",
};
const char *Gui_EaseName(GuiEase e) { return e >= 0 && e < GUI_EASE_COUNT ? ease_names[e] : "?"; }

float Gui_Ease(GuiEase ease, float t) {
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float c1 = 1.70158f, pi = 3.14159265f;
    switch (ease) {
    case GUI_EASE_IN_QUAD: return t * t;
    case GUI_EASE_OUT_QUAD: return 1 - (1 - t) * (1 - t);
    case GUI_EASE_IN_OUT_QUAD: return t < 0.5f ? 2 * t * t : 1 - powf(-2 * t + 2, 2) / 2;
    case GUI_EASE_IN_CUBIC: return t * t * t;
    case GUI_EASE_OUT_CUBIC: return 1 - powf(1 - t, 3);
    case GUI_EASE_IN_OUT_CUBIC: return t < 0.5f ? 4 * t * t * t : 1 - powf(-2 * t + 2, 3) / 2;
    case GUI_EASE_IN_SINE: return 1 - cosf(t * pi / 2);
    case GUI_EASE_OUT_SINE: return sinf(t * pi / 2);
    case GUI_EASE_IN_OUT_SINE: return -(cosf(pi * t) - 1) / 2;
    case GUI_EASE_OUT_BACK: return 1 + (c1 + 1) * powf(t - 1, 3) + c1 * powf(t - 1, 2);
    case GUI_EASE_OUT_BOUNCE: {
        const float n = 7.5625f, d = 2.75f;
        if (t < 1 / d) return n * t * t;
        if (t < 2 / d) { t -= 1.5f / d; return n * t * t + 0.75f; }
        if (t < 2.5f / d) { t -= 2.25f / d; return n * t * t + 0.9375f; }
        t -= 2.625f / d; return n * t * t + 0.984375f;
    }
    case GUI_EASE_OUT_ELASTIC:
        if (t <= 0 || t >= 1) return t;
        return powf(2, -10 * t) * sinf((t * 10 - 0.75f) * (2 * pi / 3)) + 1;
    default: return t;
    }
}

// A pointer to the number a property names, and what it is (a byte for a colour channel)
typedef struct { void *p; bool byte; } Slot;

static Slot resolve(const World *world, Entity target, const char *prop) {
    Slot none = { NULL, false };
    char comp[48], field[48], sub[8] = "";
    const char *d1 = strchr(prop, '.');
    if (!d1 || d1 == prop || (size_t)(d1 - prop) >= sizeof comp) return none;
    memcpy(comp, prop, (size_t)(d1 - prop)); comp[d1 - prop] = 0;
    const char *d2 = strchr(d1 + 1, '.');
    size_t flen = d2 ? (size_t)(d2 - d1 - 1) : strlen(d1 + 1);
    if (!flen || flen >= sizeof field) return none;
    memcpy(field, d1 + 1, flen); field[flen] = 0;
    if (d2) snprintf(sub, sizeof sub, "%s", d2 + 1);
    ComponentId id = World_FindComponent(world, comp);
    const TypeInfo *t = id == COMPONENT_NONE ? NULL : World_ComponentType(world, id);
    void *obj = t ? World_GetRaw(world, target, id) : NULL;
    const FieldInfo *f = obj ? Reflect_FindField(t, field) : NULL;
    if (!f) return none;
    char *base = (char *)obj + f->offset;
    int comp_i = -1;
    if (sub[0]) {
        static const char *const xyzw = "xyzw", *const rgba = "rgba";
        const char *a = strchr(xyzw, sub[0]), *b = strchr(rgba, sub[0]);
        comp_i = sub[1] ? -1 : a ? (int)(a - xyzw) : b ? (int)(b - rgba) : -1;
        if (comp_i < 0) return none;
    }
    switch (f->kind) {
    case FIELD_F32: return comp_i <= 0 && !sub[0] ? (Slot){ base, false } : none;
    case FIELD_VEC2: return comp_i >= 0 && comp_i < 2 ? (Slot){ base + 4 * comp_i, false } : none;
    case FIELD_VEC3: return comp_i >= 0 && comp_i < 3 ? (Slot){ base + 4 * comp_i, false } : none;
    case FIELD_VEC4: case FIELD_QUAT: return comp_i >= 0 && comp_i < 4 ? (Slot){ base + 4 * comp_i, false } : none;
    case FIELD_COLOR: return comp_i >= 0 && comp_i < 4 && strchr("rgba", sub[0]) ? (Slot){ base + comp_i, true } : none;
    default: return none;
    }
}

static float get(Slot s) { return s.byte ? (float)*(unsigned char *)s.p : *(float *)s.p; }
static void  put(Slot s, float v) {
    if (s.byte) *(unsigned char *)s.p = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v + 0.5f);
    else *(float *)s.p = v;
}

void GuiTween_Update(World *world, GuiIds *g, float dt) {
    if (g->tween == COMPONENT_NONE) return;
    for (Query q = World_Query(world, &g->tween, 1); Query_Next(&q);) {
        CTween *t = q.data[0];
        if (!t->playing) continue;
        Entity target = t->target ? t->target : q.entity;
        Slot s = World_IsAlive(world, target) ? resolve(world, target, t->property) : (Slot){ NULL, false };
        if (!s.p) { if (t->remove_when_done) World_DestroyEntity(world, q.entity); else t->playing = false; continue; }
        t->time += dt;
        bool still = Accessibility_ReduceMotion();
        float local = t->time - t->delay;
        if (local < 0) continue;
        if (!t->started) { if (t->from_current) t->from = get(s); t->started = true; }
        float k = t->duration > 0 ? local / t->duration : 1;
        bool done = false;
        if (still && t->loop == GUI_TWEEN_ONCE) k = 1;
        if (still && t->loop != GUI_TWEEN_ONCE) k = 0;          // rests where it began
        else if (t->loop == GUI_TWEEN_LOOP) k = k - floorf(k);
        else if (t->loop == GUI_TWEEN_PINGPONG) { k = fmodf(k, 2); if (k > 1) k = 2 - k; }
        else if (k >= 1) { k = 1; done = true; }
        float e = Gui_Ease((GuiEase)t->ease, k);
        put(s, t->from + (t->to - t->from) * e);
        if (done) {
            Gui_Emit(GUI_EVENT_TWEEN_FINISHED, target, t->to);
            if (t->remove_when_done) World_DestroyEntity(world, q.entity); else t->playing = false;
        }
    }
}

void Gui_StopTweens(World *world, Entity target) {
    GuiIds g = Gui_Ids(world);
    if (g.tween == COMPONENT_NONE) return;
    for (Query q = World_Query(world, &g.tween, 1); Query_Next(&q);) {
        CTween *t = q.data[0];
        if ((t->target ? t->target : q.entity) != target) continue;
        if (t->remove_when_done) World_DestroyEntity(world, q.entity); else t->playing = false;
    }
}

Entity Gui_Tween(World *world, Entity target, const char *property, float to, float duration, GuiEase ease, float delay) {
    Gui_Register(world);
    GuiIds g = Gui_Ids(world);
    if (!World_IsAlive(world, target) || !resolve(world, target, property).p) return ENTITY_NULL;
    for (Query q = World_Query(world, &g.tween, 1); Query_Next(&q);) {         // one tween per property
        CTween *t = q.data[0];
        if ((t->target ? t->target : q.entity) == target && strcmp(t->property, property) == 0 && t->remove_when_done)
            World_DestroyEntity(world, q.entity);
    }
    Entity entity = World_CreateEntity(world);
    if (!entity) return ENTITY_NULL;
    CTween *t = World_AddRaw(world, entity, g.tween);
    Reflect_SetDefaults(&CTweenType, t);
    t->target = target;
    snprintf(t->property, sizeof t->property, "%s", property);
    t->to = to;
    t->from_current = true;
    t->duration = duration;
    t->delay = delay;
    t->ease = ease;
    t->remove_when_done = true;
    return entity;
}
