// The Inspector on Nuklear: the selected entity's components, drawn from their reflection
// data. Every field kind has an editor; each change becomes an undo step (dragging a number
// is one step however long it lasts). Add component lists the types this world knows.
#include "nk_panels.h"
#include "editor.h"
#include "nk_config.h"
#include <raymath.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define ROW 24
#define LABEL_W 0.38f
#define MAX_COMP_BYTES 4096

static struct nk_context *ctx;
static const void *asset_editing;    // the asset field being typed in
static char asset_typed[512];

static const struct nk_color dim = { 150, 150, 150, 255 };

static void pretty(const char *name, char *out, int cap, int depth) {
    // "first_child" -> "First child", indented by depth
    int n = 0;
    for (int d = 0; d < depth * 2 && n < cap - 1; d++) out[n++] = ' ';
    for (int i = 0; name[i] && n < cap - 1; i++) {
        char c = name[i] == '_' ? ' ' : name[i];
        if (i == 0 && c >= 'a' && c <= 'z') c = (char)(c - 32);
        out[n++] = c;
    }
    out[n] = 0;
}

// A row: the label, then `parts` value widgets sharing the rest
static void label_row(const char *label, const char *tooltip, int parts) {
    nk_layout_row_begin(ctx, NK_DYNAMIC, ROW, 1 + parts);
    nk_layout_row_push(ctx, parts ? LABEL_W : 1.0f);
    if (tooltip && nk_input_is_mouse_hovering_rect(&ctx->input, nk_widget_bounds(ctx))) nk_tooltip(ctx, tooltip);
    nk_label(ctx, label, NK_TEXT_LEFT);
}

static float lo(const FieldInfo *f) { return f->min < f->max ? f->min : -FLT_MAX; }
static float hi(const FieldInfo *f) { return f->min < f->max ? f->max : FLT_MAX; }

// Vectors: the parts get the whole next row (a property needs room for its arrows)
static bool floats(float *v, int n, float step, float min, float max) {
    static const char *axis[] = { "#", "#", "#", "#" };   // no names (x y z w in order): the room goes to the value
    bool changed = false;
    nk_layout_row_end(ctx);
    nk_layout_row_begin(ctx, NK_DYNAMIC, ROW, n);
    for (int i = 0; i < n; i++) {
        nk_layout_row_push(ctx, 1.0f / (float)n);
        float before = v[i];
        nk_property_float(ctx, axis[i], min, &v[i], max, step, step * 0.5f);
        changed |= v[i] != before;
    }
    return changed;
}

static bool asset_field(const FieldInfo *f, void *p, bool *missing) {
    // Stored as "guid:..." when the file is a known asset (so renames keep working),
    // shown and typed as the file's path
    const char *now = p;
    const char *path = Asset_IsRef(now) ? Assets_Resolve(ed.project.root, now) : now;
    char shown[512];
    snprintf(shown, sizeof shown, "%s", path ? path : now);
    bool mine = asset_editing == p;
    nk_layout_row_push(ctx, 1.0f - LABEL_W);
    bool changed = false;
    const char *dropped = NkFiles_TakeDrop(ctx);   // a file from the Files panel
    if (dropped) {
        const char *store = AssetDB_RefFor(ed.assets, dropped);
        if (strlen(store) < f->size && strcmp(store, now) != 0) { snprintf(p, f->size, "%s", store); changed = true; }
    }
    nk_flags ev = nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER, mine ? asset_typed : shown,
                                                 (int)sizeof shown, nk_filter_default);
    if (ev & NK_EDIT_ACTIVATED) { asset_editing = p; memcpy(asset_typed, shown, sizeof asset_typed); }
    if (mine && (ev & (NK_EDIT_COMMITED | NK_EDIT_DEACTIVATED))) {
        asset_editing = NULL;
        const char *store = asset_typed[0] ? AssetDB_RefFor(ed.assets, asset_typed) : "";
        if (strlen(store) < f->size && strcmp(store, now) != 0) { snprintf(p, f->size, "%s", store); changed = true; }
        if (ev & NK_EDIT_COMMITED) nk_edit_unfocus(ctx);
    }
    *missing = !path;
    return changed;
}

// One field, or one element of an array field. Returns true if it changed the value.
static bool field_editor(const FieldInfo *f, void *p, const char *label, int depth);

static bool struct_fields(const TypeInfo *t, void *obj, int depth) {
    bool changed = false;
    for (int i = 0; i < t->field_count; i++) {
        const FieldInfo *f = &t->fields[i];
        if (f->flags & FIELD_HIDDEN) continue;
        char label[64];
        pretty(f->name, label, sizeof label, depth);
        int n = f->count > 1 ? (int)f->count : 1;
        size_t elem = f->size / (uint32_t)n;
        for (int k = 0; k < n; k++) {
            char l[80];
            if (n > 1) snprintf(l, sizeof l, "%s %d", label, k); else snprintf(l, sizeof l, "%s", label);
            changed |= field_editor(f, (char *)obj + f->offset + (size_t)k * elem, l, depth);
        }
    }
    return changed;
}

static bool field_editor(const FieldInfo *f, void *p, const char *label, int depth) {
    if (f->kind == FIELD_STRUCT && f->type) {
        nk_layout_row_dynamic(ctx, ROW - 4, 1);
        nk_label_colored(ctx, label, NK_TEXT_LEFT, dim);
        return struct_fields(f->type, p, depth + 1);
    }
    bool readonly = f->flags & FIELD_READONLY, changed = false, missing = false;
    bool vector = f->kind == FIELD_VEC2 || f->kind == FIELD_VEC3 || f->kind == FIELD_VEC4 || f->kind == FIELD_QUAT;
    label_row(label, f->tooltip, vector ? 0 : f->kind == FIELD_ENTITY ? 3 : 1);
    if (readonly) nk_widget_disable_begin(ctx);
    float step = f->step > 0 ? f->step : 0.01f;
    switch (f->kind) {
    case FIELD_BOOL: {
        nk_layout_row_push(ctx, 1.0f - LABEL_W);
        bool b = *(bool *)p;
        nk_checkbox_label(ctx, "", &b);
        if (b != *(bool *)p) { *(bool *)p = b; changed = true; }
        break;
    }
    case FIELD_I32: {
        nk_layout_row_push(ctx, 1.0f - LABEL_W);
        int v = *(int *)p;
        nk_property_int(ctx, "#", f->min < f->max ? (int)f->min : INT_MIN, &v, f->min < f->max ? (int)f->max : INT_MAX, 1, 0.2f);
        if (v != *(int *)p) { *(int *)p = v; changed = true; }
        break;
    }
    case FIELD_U32: {
        // Through a double: 0xFFFFFFFF (all layers) does not fit an int
        nk_layout_row_push(ctx, 1.0f - LABEL_W);
        uint32_t *u = p;
        double v = *u;
        nk_property_double(ctx, "#", f->min < f->max ? f->min : 0, &v, f->min < f->max ? f->max : 4294967295.0, 1, 0.2f);
        v = fmin(fmax(round(v), 0.0), 4294967295.0);
        if ((uint32_t)v != *u) { *u = (uint32_t)v; changed = true; }
        break;
    }
    case FIELD_F32: {
        nk_layout_row_push(ctx, 1.0f - LABEL_W);
        float *v = p, before = *v;
        if (f->flags & FIELD_ANGLE) {
            float deg = *v * RAD2DEG, d0 = deg;
            nk_property_float(ctx, "#", f->min < f->max ? f->min * RAD2DEG : -FLT_MAX, &deg, f->min < f->max ? f->max * RAD2DEG : FLT_MAX,
                              f->step > 0 ? f->step : 0.5f, 0.25f);
            if (deg != d0) *v = deg * DEG2RAD;
        } else {
            nk_property_float(ctx, "#", lo(f), v, hi(f), step, step * 0.5f);
        }
        changed = *v != before;
        break;
    }
    case FIELD_VEC2: changed = floats(p, 2, step, lo(f), hi(f)); break;
    case FIELD_VEC3: changed = floats(p, 3, step, lo(f), hi(f)); break;
    case FIELD_VEC4: changed = floats(p, 4, step, lo(f), hi(f)); break;
    case FIELD_QUAT: {
        // Shown as turns about X, Y and Z in degrees; written back only when one changes
        Quaternion q = *(Quaternion *)p;
        Vector3 e = Vector3Scale(QuaternionToEuler(q), RAD2DEG);
        if (floats(&e.x, 3, 0.5f, -FLT_MAX, FLT_MAX)) {
            *(Quaternion *)p = QuaternionNormalize(QuaternionFromEuler(e.x * DEG2RAD, e.y * DEG2RAD, e.z * DEG2RAD));
            changed = true;
        }
        break;
    }
    case FIELD_COLOR: {
        nk_layout_row_push(ctx, 1.0f - LABEL_W);
        Color *col = p;
        struct nk_color c = { col->r, col->g, col->b, 255 };
        if (nk_combo_begin_color(ctx, c, NkDropSize(ctx, 240, 280))) {
            nk_layout_row_dynamic(ctx, 200, 1);
            struct nk_colorf cf = nk_color_cf(c);
            if (nk_color_pick(ctx, &cf, NK_RGB)) {
                struct nk_color n = nk_rgb_cf(cf);
                if (n.r != col->r || n.g != col->g || n.b != col->b) { col->r = n.r; col->g = n.g; col->b = n.b; changed = true; }
            }
            nk_combo_end(ctx);
        }
        break;
    }
    case FIELD_ASSET: changed = asset_field(f, p, &missing); break;
    case FIELD_STRING: {
        nk_layout_row_push(ctx, 1.0f - LABEL_W);
        char before[512];
        int cap = (int)f->size < (int)sizeof before ? (int)f->size : (int)sizeof before;
        memcpy(before, p, (size_t)cap);
        nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, p, cap, nk_filter_default);
        changed = memcmp(before, p, (size_t)cap) != 0;
        break;
    }
    case FIELD_ENUM: {
        nk_layout_row_push(ctx, 1.0f - LABEL_W);
        int v = *(int *)p;
        if (v < 0 || v >= f->enum_count) v = 0;
        if (f->enum_count > 0) v = nk_combo(ctx, (const char **)f->enum_names, f->enum_count, v, ROW, NkDropSize(ctx, 220, 200));
        if (v != *(int *)p) { *(int *)p = v; changed = true; }
        break;
    }
    case FIELD_ENTITY: {
        Entity *e = p;
        bool alive = *e && World_IsAlive(ed.world, *e);
        nk_layout_row_push(ctx, (1.0f - LABEL_W) * 0.64f);
        nk_label_colored(ctx, !*e ? "(none)" : alive ? Scene_Name(ed.world, *e) : "(gone)", NK_TEXT_LEFT, alive ? nk_rgb(220, 220, 220) : dim);
        nk_layout_row_push(ctx, (1.0f - LABEL_W) * 0.18f);
        if (nk_button_label(ctx, "<")) {
            // Set it to the other selected entity (select the target, then Ctrl+click this one)
            Entity other = Selection_Count() > 1 ? Selection_Get(1) : ENTITY_NULL;
            if (other && other != *e) { *e = other; changed = true; }
        }
        nk_layout_row_push(ctx, (1.0f - LABEL_W) * 0.18f);
        if (nk_button_label(ctx, "x") && *e) { *e = ENTITY_NULL; changed = true; }
        break;
    }
    case FIELD_STRUCT:
    default:
        nk_layout_row_push(ctx, 1.0f - LABEL_W);
        nk_spacer(ctx);
        break;
    }
    nk_layout_row_end(ctx);
    if (readonly) { nk_widget_disable_end(ctx); changed = false; }
    if (missing) {
        nk_layout_row_dynamic(ctx, ROW - 4, 1);
        nk_label_colored(ctx, "missing asset", NK_TEXT_RIGHT, nk_rgb(240, 90, 80));
    }
    return changed;
}

// Under an Animator: the model's clips, one button each (picks it and starts it over)
static void clip_buttons(Entity e, CAnimator *a) {
    const CModel *m = World_GetRaw(ed.world, e, ed.ids.model);
    const ModelAnimation *clips = NULL;
    int n = m ? ModelCache_Clips(ed.models, m->path, &clips) : 0;
    nk_layout_row_dynamic(ctx, ROW, 1);
    if (n == 0) { nk_label_colored(ctx, "The model has no animation clips", NK_TEXT_LEFT, dim); return; }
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
}

// Under a Prefab: Apply (this instance becomes the prefab, others follow) and Revert
static bool prefab_buttons(Entity e) {
    nk_layout_row_dynamic(ctx, ROW, 2);
    if (nk_button_label(ctx, "Apply to prefab")) { PrefabEdit_Apply(e); return true; }
    if (nk_button_label(ctx, "Revert")) { PrefabEdit_Revert(e); return true; }
    return false;
}

static void add_component(Entity e) {
    nk_layout_row_dynamic(ctx, ROW + 4, 1);
    if (!nk_combo_begin_label(ctx, "Add component", NkDropSize(ctx, nk_widget_width(ctx), 300))) {
        nk_layout_row_dynamic(ctx, 200, 1);           // room under it, so the panel scrolls far enough for the list
        nk_spacer(ctx);
        return;
    }
    nk_layout_row_dynamic(ctx, ROW, 1);
    int shown = 0;
    for (int i = 0; i < World_ComponentTypeCount(ed.world); i++) {
        ComponentId id = (ComponentId)i;
        const TypeInfo *t = World_ComponentType(ed.world, id);
        if (!t || World_Has(ed.world, e, id) || id == ed.ids.hierarchy || id == ed.ids.world_transform) continue;
        if (nk_combo_item_label(ctx, t->name, NK_TEXT_LEFT)) SceneEdit_AddComponent(e, id);
        shown++;
    }
    if (!shown) nk_label_colored(ctx, "Nothing more to add", NK_TEXT_LEFT, dim);
    nk_combo_end(ctx);
    nk_layout_row_dynamic(ctx, 200, 1);
    nk_spacer(ctx);
}

void NkInspector_Panel(struct nk_context *c, void *user) {
    (void)user;
    ctx = c;
    Entity e = ed.world ? Selection_Primary() : ENTITY_NULL;
    if (!e || Selection_Count() > 1) nk_layout_row_dynamic(ctx, ROW, 1);
    if (!e) { nk_label_colored(ctx, "Select something in the Scene panel or the viewport.", NK_TEXT_LEFT, dim); return; }
    if (Selection_Count() > 1) {
        char t[64];
        snprintf(t, sizeof t, "%d selected (showing the first)", Selection_Count());
        nk_label_colored(ctx, t, NK_TEXT_LEFT, dim);
    }
    ComponentId ids[64];
    int n = World_EntityComponents(ed.world, e, ids, 64);
    if (n > 64) n = 64;
    static unsigned char before[MAX_COMP_BYTES];
    for (int k = 0; k < n; k++) {
        ComponentId id = ids[k];
        const TypeInfo *t = World_ComponentType(ed.world, id);
        if (!t || id == ed.ids.hierarchy || id == ed.ids.world_transform) continue;
        void *data = World_GetRaw(ed.world, e, id);
        if (!data) continue;
        if (!nk_tree_push_id(ctx, NK_TREE_TAB, t->name, NK_MAXIMIZED, (int)id)) continue;
        bool removed = false, gone = false, fits = t->size <= MAX_COMP_BYTES;
        if (fits) memcpy(before, data, t->size);
        struct_fields(t, data, 0);
        if (id == ed.ids.animator) clip_buttons(e, data);
        if (id == World_FindComponent(ed.world, "Prefab")) gone = prefab_buttons(e);   // e may be gone
        if (fits && !gone) History_Values(e, id, before, data, t->size);
        if (!gone && !SceneEdit_IsCore(id)) {
            nk_layout_row_dynamic(ctx, ROW, 3);
            nk_spacer(ctx);
            nk_spacer(ctx);
            removed = nk_button_label(ctx, "Remove");
        }
        nk_tree_pop(ctx);
        if (removed) { SceneEdit_RemoveComponent(e, id); break; }    // the list changed under us
        if (gone) break;
    }
    add_component(e);
}
