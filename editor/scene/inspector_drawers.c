#include "scene/inspector.h"
#include "ui/nk_palette.h"
#include "engine/lighting.h"
#include "engine/shadows.h"
#include "engine/reflection_probe.h"
#include "engine/gui.h"
#include "engine/prefab.h"
#include "engine/assets.h"
#include "cJSON.h"
#include "app/editor.h"
#include "ui/nk_config.h"
#include "ui/nk_panels.h"
#include <stdio.h>
#include <string.h>

// Inspector drawers (inspector.h): the registry and the built-in ones.

#define MAX_FIELD_DRAWERS 32
#define MAX_COMPONENT_DRAWERS 32
#define ROW 24

static InspectorFieldDrawer fields[MAX_FIELD_DRAWERS];
static int field_n;
static struct { const char *type; InspectorComponentDraw draw; } comps[MAX_COMPONENT_DRAWERS];
static int comp_n;
static bool builtins_added;

static void add_builtins(void);

// ---------- Light: bake the shadows ----------

static bool light(struct nk_context *ctx, Entity entity, void *data) {
    CLight *l = data;
    // A new type gets its own default intensity, unless the old one had been changed
    // (the Inspector records it in the same undo step as the type)
    static Entity seen;
    static int32_t seen_type;
    if (seen == entity && seen_type != l->type && l->intensity == Light_DefaultIntensity((LightType)seen_type))
        l->intensity = Light_DefaultIntensity((LightType)l->type);
    seen = entity;
    seen_type = l->type;
    if (l->type != LIGHT_DIRECTIONAL || l->shadows == SHADOWS_OFF || l->shadow_mode != SHADOWS_BAKED) return false;
    nk_layout_row_dynamic(ctx, 26, 2);
    char text[48];
    snprintf(text, sizeof text, "Baked %d time%s", Shadows_BakeCount(), Shadows_BakeCount() == 1 ? "" : "s");
    nk_label_colored(ctx, text, NK_TEXT_LEFT, Pal()->overlay1);
    if (nk_button_label(ctx, "Bake shadows")) Shadows_Bake();
    return false;
}

// ---------- ReflectionProbe: take its picture again ----------

static bool reflection_probe(struct nk_context *ctx, Entity entity, void *data) {
    if (((const CReflectionProbe *)data)->mode != PROBE_ONCE) return false;
    nk_layout_row_dynamic(ctx, 26, 2);
    if (nk_button_label(ctx, "Capture")) ReflectionProbe_Capture(entity);
    if (nk_button_label(ctx, "Capture all")) ReflectionProbe_Capture(ENTITY_NULL);
    return false;
}

void Inspector_AddFieldDrawer(const InspectorFieldDrawer *d) {
    if (!d || !d->name || !d->draw) return;
    for (int i = 0; i < field_n; i++) if (strcmp(fields[i].name, d->name) == 0) { fields[i] = *d; return; }
    if (field_n < MAX_FIELD_DRAWERS) fields[field_n++] = *d;
}

void Inspector_AddComponentDrawer(const char *type, InspectorComponentDraw draw) {
    if (!type || !draw) return;
    for (int i = 0; i < comp_n; i++) if (strcmp(comps[i].type, type) == 0) { comps[i].draw = draw; return; }
    if (comp_n < MAX_COMPONENT_DRAWERS) { comps[comp_n].type = type; comps[comp_n++].draw = draw; }
}

const InspectorFieldDrawer *Inspector_FieldDrawer(const FieldInfo *f) {
    add_builtins();
    if (!f || !f->drawer) return NULL;
    for (int i = 0; i < field_n; i++)
        if (strcmp(fields[i].name, f->drawer) == 0) return (fields[i].kinds & (1u << f->kind)) ? &fields[i] : NULL;
    return NULL;
}

InspectorComponentDraw Inspector_ComponentDrawer(const char *type) {
    add_builtins();
    for (int i = 0; type && i < comp_n; i++) if (strcmp(comps[i].type, type) == 0) return comps[i].draw;
    return NULL;
}

// ---------- slider: a number between min and max ----------

static bool slider(struct nk_context *ctx, const FieldInfo *f, void *value, float w) {
    float lo = f->min, hi = f->min < f->max ? f->max : f->min + 1;
    nk_layout_row_push(ctx, w * 0.7f);
    bool changed = false;
    if (f->kind == FIELD_I32) {
        int *v = value, before = *v;
        nk_slider_int(ctx, (int)lo, v, (int)hi, 1);
        changed = *v != before;
        nk_layout_row_push(ctx, w * 0.3f);
        nk_property_int(ctx, "#", (int)lo, v, (int)hi, 1, 0.2f);
    } else {
        float *v = value, before = *v, step = f->step > 0 ? f->step : (hi - lo) / 100.0f;
        nk_slider_float(ctx, lo, v, hi, step);
        nk_layout_row_push(ctx, w * 0.3f);
        nk_property_float(ctx, "#", lo, v, hi, step, step * 0.5f);
        changed = *v != before;
    }
    return changed;
}

// ---------- layers: the 32 bits of a U32, as checkboxes ----------

static bool layers(struct nk_context *ctx, const FieldInfo *f, void *value, float w) {
    (void)f;
    uint32_t *bits = value, before = *bits;
    char text[64];
    if (*bits == 0) snprintf(text, sizeof text, "None");
    else if (*bits == 0xFFFFFFFFu) snprintf(text, sizeof text, "All");
    else {
        int n = 0, count = 0;
        text[0] = 0;
        for (int i = 0; i < 32; i++) if (*bits & (1u << i)) count++;
        for (int i = 0; i < 32 && n < (int)sizeof text - 8; i++)
            if (*bits & (1u << i)) n += snprintf(text + n, sizeof text - (size_t)n, "%s%d", n ? ", " : "", i);
        if (count > 6) snprintf(text, sizeof text, "%d layers", count);
    }
    nk_layout_row_push(ctx, w);
    if (nk_combo_begin_label(ctx, text, NkDropSize(ctx, 260, 330))) {
        nk_layout_row_dynamic(ctx, ROW, 2);
        if (nk_button_label(ctx, "All")) *bits = 0xFFFFFFFFu;
        if (nk_button_label(ctx, "None")) *bits = 0;
        nk_layout_row_dynamic(ctx, ROW, 4);
        for (int i = 0; i < 32; i++) {
            char l[8];
            snprintf(l, sizeof l, "%d", i);
            nk_bool on = (*bits >> i) & 1u;
            NkCheckbox(ctx, l, &on);
            *bits = on ? *bits | (1u << i) : *bits & ~(1u << i);
        }
        nk_combo_end(ctx);
    }
    return *bits != before;
}

// ---------- Animator: the model's clips, one button each (picks it and starts it over) ----------

static bool animator(struct nk_context *ctx, Entity entity, void *data) {
    CAnimator *a = data;
    const CModel *m = World_GetRaw(ed.world, entity, ed.ids.model);
    const ModelAnimation *clips = NULL;
    int n = m ? ModelCache_Clips(ed.models, m->path, &clips) : 0;
    nk_layout_row_dynamic(ctx, ROW, 1);
    if (n == 0) { nk_label_colored(ctx, "The model has no animation clips", NK_TEXT_LEFT, Pal()->overlay1); return false; }
    for (int i = 0; i < n; i++) {
        char label[96];
        bool on = a->clip[0] ? strcmp(a->clip, clips[i].name) == 0 : i == 0;
        snprintf(label, sizeof label, "%s%s  (%.1f s)", on ? "> " : "", clips[i].name, ModelCache_ClipLength(&clips[i]));
        if (nk_button_label(ctx, label)) {
            snprintf(a->clip, sizeof a->clip, "%s", clips[i].name);
            a->time = 0;
            a->playing = true;
        }
    }
    return false;
}

// ---------- multiline: text with line breaks, typed as \n ----------

static bool multiline(struct nk_context *ctx, const FieldInfo *f, void *value, float w) {
    char *text = value;
    char shown[1200];
    size_t n = 0;
    for (const char *c = text; *c && n < sizeof shown - 3; c++) {
        if (*c == '\n') { shown[n++] = '\\'; shown[n++] = 'n'; }
        else shown[n++] = *c;
    }
    shown[n] = 0;
    nk_layout_row_push(ctx, w);
    nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, shown, (int)sizeof shown, nk_filter_default);
    char back[1200];
    size_t k = 0;
    for (const char *c = shown; *c && k < sizeof back - 1; c++) {
        if (c[0] == '\\' && c[1] == 'n') { back[k++] = '\n'; c++; }
        else back[k++] = *c;
    }
    back[k] = 0;
    if (k >= f->size) {                    // cut to fit, never inside a UTF-8 character
        k = f->size - 1;
        while (k > 0 && ((unsigned char)back[k] & 0xC0) == 0x80) k--;
        back[k] = 0;
    }
    if (strcmp(back, text) == 0) return false;
    memcpy(text, back, k + 1);
    return true;
}

// ---------- Control (UI elements, engine/gui.h): anchor presets ----------

static bool control(struct nk_context *ctx, Entity entity, void *data) {
    CControl *c = data;
    if (Gui_InContainer(ed.world, entity)) {
        nk_layout_row_dynamic(ctx, ROW, 1);
        nk_label_colored(ctx, "Placed by its parent's Container: anchors and offsets are not used", NK_TEXT_LEFT, Pal()->overlay1);
        return false;
    }
    nk_layout_row_dynamic(ctx, ROW, 2);
    if (nk_combo_begin_label(ctx, "Anchor preset", NkDropSize(ctx, 240, 420))) {
        nk_layout_row_dynamic(ctx, ROW, 1);
        for (int p = 0; p < GUI_PRESET_COUNT; p++)
            if (nk_combo_item_label(ctx, Gui_PresetName((GuiPreset)p), NK_TEXT_LEFT))
                Gui_SetPreset(c, (GuiPreset)p, Gui_ParentRect(ed.world, entity), 0);
        nk_combo_end(ctx);
    }
    if (nk_button_label(ctx, "Size to content")) {
        Vector2 m = Gui_MinSize(ed.world, entity);
        Rectangle parent = Gui_ParentRect(ed.world, entity), r = Gui_AnchoredRect(c, parent);
        if (m.x > 0) r.width = m.x;
        if (m.y > 0) r.height = m.y;
        Gui_SetRect(c, r, parent);
    }
    return false;
}

// ---------- Prefab: Apply (this instance becomes the prefab, others follow) and Revert ----------

// The base of a variant prefab file, "" for an ordinary prefab (read again about once a second)
static const char *variant_base(const CPrefab *p) {
    static char file[128], base[128];
    static double read_at;
    if (strcmp(file, p->path) != 0 || GetTime() - read_at > 1.0) {
        snprintf(file, sizeof file, "%s", p->path);
        read_at = GetTime();
        base[0] = 0;
        cJSON *raw = Prefab_LoadRaw(ed.project.root, p->path);
        const char *of = Prefab_VariantOf(raw);
        if (of) {
            const char *rel = Asset_IsRef(of) ? Assets_Resolve(ed.project.root, of) : of;
            snprintf(base, sizeof base, "%s", rel ? GetFileName(rel) : of);
        }
        cJSON_Delete(raw);
    }
    return base;
}

static bool prefab(struct nk_context *ctx, Entity entity, void *data) {
    const CPrefab *pp = data;
    const char *vb = pp ? variant_base(pp) : "";
    if (vb[0]) {
        nk_layout_row_dynamic(ctx, 20, 1);
        char text[160];
        snprintf(text, sizeof text, "Variant of %s", vb);
        nk_label_colored(ctx, text, NK_TEXT_LEFT, Pal()->accent);
    }
    nk_layout_row_dynamic(ctx, ROW, 2);
    if (nk_button_label(ctx, "Apply to prefab")) { PrefabEdit_Apply(entity); return true; }
    if (nk_button_label(ctx, "Revert")) { PrefabEdit_Revert(entity); return true; }
    return false;
}

static void add_builtins(void) {
    if (builtins_added) return;
    builtins_added = true;
    static const InspectorFieldDrawer slider_d = { "slider", 1u << FIELD_F32 | 1u << FIELD_I32, 2, slider };
    static const InspectorFieldDrawer layers_d = { "layers", 1u << FIELD_U32, 1, layers };
    Inspector_AddFieldDrawer(&slider_d);
    Inspector_AddFieldDrawer(&layers_d);
    static const InspectorFieldDrawer multiline_d = { "multiline", 1u << FIELD_STRING, 1, multiline };
    Inspector_AddFieldDrawer(&multiline_d);
    Inspector_AddComponentDrawer("Control", control);
    Inspector_AddComponentDrawer("Animator", animator);
    Inspector_AddComponentDrawer("Prefab", prefab);
    Inspector_AddComponentDrawer("Script", ScriptEdit_Drawer);
    Inspector_AddComponentDrawer("Light", light);
    Inspector_AddComponentDrawer("ReflectionProbe", reflection_probe);
    NavEdit_Register();
    SplineEdit_Register();
    LightBakeEdit_Register();
}
