// The Inspector on Nuklear: the selected entity's components, drawn from their reflection
// data. Every field kind has an editor; each change becomes an undo step (dragging a number
// is one step however long it lasts). Add component lists the types this world knows.
//
// With several entities selected it shows the components they all have, with the first
// one's values; a field whose values differ has its label tinted. An edit sets that field
// (only the changed parts of a vector) on every selected entity, as one undo step.
//
// Fields follow their reflection data: a tooltip on the label, visible_if (hidden while
// another field says so), a named drawer (inspector.h). Right-click a label to reset that
// field to its default, or a component's header to reset all of it.
#include "ui/nk_panels.h"
#include "ui/nk_palette.h"
#include "app/editor.h"
#include "ui/nk_config.h"
#include "scene/inspector.h"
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

#define dim (Pal()->overlay1)
#define differs (Pal()->yellow)

// Several selected: the component being drawn, the primary's and the others' copies, and
// the fields the primary's edits changed this frame
#define MAX_OTHERS 1024
#define MAX_EDITS 64
static unsigned char *base;
static unsigned char *others[MAX_OTHERS];
static int other_n;
static struct { size_t off, size; bool axes; } edits[MAX_EDITS];   // axes: only the floats that changed
static int edit_n;
static const unsigned char *defaults;   // the component type's defaults (all zero if it has none)
static bool reset_asked;                // the label's menu asked for its default this frame

static bool mixed(const void *p, size_t size) {
    size_t off = (size_t)((const unsigned char *)p - base);
    for (int i = 0; i < other_n; i++) if (memcmp(others[i] + off, p, size) != 0) return true;
    return false;
}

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
static void label_row(const char *label, const char *tooltip, int parts, bool mix) {
    nk_layout_row_begin(ctx, NK_DYNAMIC, ROW, 1 + parts);
    nk_layout_row_push(ctx, parts ? LABEL_W : 1.0f);
    if (mix && !tooltip) tooltip = "Differs across the selection (showing the first)";
    if (tooltip && nk_input_is_mouse_hovering_rect(&ctx->input, nk_widget_bounds(ctx))) nk_tooltip(ctx, tooltip);
    struct nk_rect at = nk_widget_bounds(ctx);
    if (mix) nk_label_colored(ctx, label, NK_TEXT_LEFT, differs);
    else nk_label(ctx, label, NK_TEXT_LEFT);
    reset_asked = false;
    if (nk_contextual_begin(ctx, 0, nk_vec2(170, 40), at)) {
        nk_layout_row_dynamic(ctx, ROW, 1);
        reset_asked = nk_contextual_item_label(ctx, "Reset to default", NK_TEXT_LEFT);
        nk_contextual_end(ctx);
    }
}

static float lo(const FieldInfo *f) { return f->min < f->max ? f->min : -FLT_MAX; }
static float hi(const FieldInfo *f) { return f->min < f->max ? f->max : FLT_MAX; }

// A number box. A value a hair from zero (say -0.0001, left by a float sum) shows as 0, not
// "-0.00"; it is only written back when the box changes it
static void property(const char *name, float min, float *v, float max, float step, float inc) {
    float shown = fabsf(*v) < 0.005f ? 0.0f : *v, s0 = shown;
    nk_property_float(ctx, name, min, &shown, max, step, inc);
    if (shown != s0) *v = shown;
}

// Vectors: the parts get the whole next row (a property needs room for its arrows)
static bool floats(float *v, int n, float step, float min, float max) {
    static const char *axis[] = { "#", "#", "#", "#" };   // no names (x y z w in order): the room goes to the value
    bool changed = false;
    nk_layout_row_end(ctx);
    nk_layout_row_begin(ctx, NK_DYNAMIC, ROW, n);
    for (int i = 0; i < n; i++) {
        nk_layout_row_push(ctx, 1.0f / (float)n);
        float before = v[i];
        struct nk_rect cell = nk_widget_bounds(ctx);
        property(axis[i], min, &v[i], max, step, step * 0.5f);
        changed |= v[i] != before;
        if (n <= 3 || i < 3) {                                        // x red, y green, z blue (w quiet)
            const EdPal *pl = Pal();
            struct nk_color tint = i == 0 ? pl->red : i == 1 ? pl->green : i == 2 ? pl->blue : pl->overlay1;
            nk_fill_rect(nk_window_get_canvas(ctx), nk_rect(cell.x + 10, cell.y + cell.h - 3, cell.w - 20, 2), 1, Pal_Alpha(tint, 120));
        }
    }
    return changed;
}

static bool asset_field(const FieldInfo *f, void *p, const char **missing) {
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
        const char *store = AssetDatabase_RefFor(ed.assets, dropped);
        if (strlen(store) < f->size && strcmp(store, now) != 0) { snprintf(p, f->size, "%s", store); changed = true; }
    }
    nk_flags ev = nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER, mine ? asset_typed : shown,
                                                 (int)sizeof shown, nk_filter_default);
    if (ev & NK_EDIT_ACTIVATED) { asset_editing = p; memcpy(asset_typed, shown, sizeof asset_typed); }
    if (mine && (ev & (NK_EDIT_COMMITED | NK_EDIT_DEACTIVATED))) {
        asset_editing = NULL;
        const char *store = asset_typed[0] ? AssetDatabase_RefFor(ed.assets, asset_typed) : "";
        if (strlen(store) < f->size && strcmp(store, now) != 0) { snprintf(p, f->size, "%s", store); changed = true; }
        if (ev & NK_EDIT_COMMITED) nk_edit_unfocus(ctx);
    }
    *missing = Assets_Problem(ed.project.root, p);
    return changed;
}

// One field, or one element of an array field. Returns true if it changed the value.
static bool field_editor(const FieldInfo *f, void *p, size_t elem, const char *label, int depth);

static bool struct_fields(const TypeInfo *t, void *obj, int depth) {
    bool changed = false;
    for (int i = 0; i < t->field_count; i++) {
        const FieldInfo *f = &t->fields[i];
        if ((f->flags & FIELD_HIDDEN) || !Reflect_FieldVisible(t, f, obj)) continue;
        char label[64];
        pretty(f->name, label, sizeof label, depth);
        int n = f->count > 1 ? (int)f->count : 1;
        size_t elem = f->size / (uint32_t)n;
        for (int k = 0; k < n; k++) {
            char l[80];
            if (n > 1) snprintf(l, sizeof l, "%s %d", label, k); else snprintf(l, sizeof l, "%s", label);
            changed |= field_editor(f, (char *)obj + f->offset + (size_t)k * elem, elem, l, depth);
        }
    }
    return changed;
}

static bool field_editor(const FieldInfo *f, void *p, size_t elem, const char *label, int depth) {
    if (f->kind == FIELD_STRUCT && f->type) {
        nk_layout_row_dynamic(ctx, ROW - 4, 1);
        nk_label_colored(ctx, label, NK_TEXT_LEFT, dim);
        return struct_fields(f->type, p, depth + 1);
    }
    bool readonly = f->flags & FIELD_READONLY, changed = false;
    const char *missing = NULL;
    bool vector = f->kind == FIELD_VEC2 || f->kind == FIELD_VEC3 || f->kind == FIELD_VEC4 || f->kind == FIELD_QUAT;
    const InspectorFieldDrawer *drawer = Inspector_FieldDrawer(f);
    label_row(label, f->tooltip, drawer ? drawer->parts : vector ? 0 : f->kind == FIELD_ENTITY ? 3 : 1, other_n && mixed(p, elem));
    bool reset = reset_asked && !readonly && defaults;
    if (readonly) nk_widget_disable_begin(ctx);
    float step = f->step > 0 ? f->step : 0.01f;
    if (drawer) {
        changed = drawer->draw(ctx, f, p, 1.0f - LABEL_W);
    } else switch (f->kind) {
    case FIELD_BOOL: {
        nk_layout_row_push(ctx, 1.0f - LABEL_W);
        bool b = *(bool *)p;
        NkCheckbox(ctx, "", &b);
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
            property("#", f->min < f->max ? f->min * RAD2DEG : -FLT_MAX, &deg, f->min < f->max ? f->max * RAD2DEG : FLT_MAX,
                     f->step > 0 ? f->step : 0.5f, 0.25f);
            if (deg != d0) *v = deg * DEG2RAD;
        } else {
            property("#", lo(f), v, hi(f), step, step * 0.5f);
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
        Vector3 entity = Vector3Scale(QuaternionToEuler(q), RAD2DEG);
        if (floats(&entity.x, 3, 0.5f, -FLT_MAX, FLT_MAX)) {
            *(Quaternion *)p = QuaternionNormalize(QuaternionFromEuler(entity.x * DEG2RAD, entity.y * DEG2RAD, entity.z * DEG2RAD));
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
        Entity *entity = p;
        bool alive = *entity && World_IsAlive(ed.world, *entity);
        nk_layout_row_push(ctx, (1.0f - LABEL_W) * 0.64f);
        nk_label_colored(ctx, !*entity ? "(none)" : alive ? Scene_Name(ed.world, *entity) : "(gone)", NK_TEXT_LEFT, alive ? Pal()->text : dim);
        nk_layout_row_push(ctx, (1.0f - LABEL_W) * 0.18f);
        if (nk_button_label(ctx, "<")) {
            // Set it to the other selected entity (select the target, then Ctrl+click this one)
            Entity other = Selection_Count() > 1 ? Selection_Get(1) : ENTITY_NULL;
            if (other && other != *entity) { *entity = other; changed = true; }
        }
        nk_layout_row_push(ctx, (1.0f - LABEL_W) * 0.18f);
        if (nk_button_label(ctx, "x") && *entity) { *entity = ENTITY_NULL; changed = true; }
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
    size_t off = (size_t)((unsigned char *)p - base);
    bool axes = f->kind == FIELD_VEC2 || f->kind == FIELD_VEC3 || f->kind == FIELD_VEC4;
    if (reset && (memcmp(p, defaults + off, elem) != 0 || (other_n && mixed(p, elem)))) {
        memcpy(p, defaults + off, elem);
        changed = true;
        axes = false;                            // every selected one gets the whole default
    }
    if (changed && other_n && edit_n < MAX_EDITS) {
        edits[edit_n].off = off;
        edits[edit_n].size = elem;
        edits[edit_n++].axes = axes;
    }
    if (missing) {
        nk_layout_row_dynamic(ctx, ROW - 4, 1);
        char why[160];
        snprintf(why, sizeof why, "missing: %s", missing);
        nk_label_colored(ctx, why, NK_TEXT_LEFT, Pal()->red);
    }
    return changed;
}

static Entity picked[MAX_OTHERS + 1];   // the selection (primary first)
static int picked_n;

static bool all_have(ComponentId id) {
    for (int i = 0; i < picked_n; i++) if (!World_Has(ed.world, picked[i], id)) return false;
    return true;
}

static void add_component(void) {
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
        if (!t || all_have(id) || id == ed.ids.hierarchy || id == ed.ids.world_transform) continue;
        if (nk_combo_item_label(ctx, t->name, NK_TEXT_LEFT)) {     // to each selected one without it
            History_Begin("Add component");
            for (int k = 0; k < picked_n; k++) SceneEdit_AddComponent(picked[k], id);
            History_End();
        }
        shown++;
    }
    if (!shown) nk_label_colored(ctx, "Nothing more to add", NK_TEXT_LEFT, dim);
    nk_combo_end(ctx);
    nk_layout_row_dynamic(ctx, 200, 1);
    nk_spacer(ctx);
}

// The primary's edits this frame, made to the others too (the same undo step)
static void spread(ComponentId id, const unsigned char *before, size_t size) {
    static unsigned char was[MAX_COMP_BYTES];
    for (int i = 0; i < other_n; i++) {
        unsigned char *o = others[i];
        memcpy(was, o, size);
        for (int k = 0; k < edit_n; k++) {
            size_t off = edits[k].off, n = edits[k].size;
            if (edits[k].axes) {
                for (size_t j = 0; j + sizeof(float) <= n; j += sizeof(float))   // just the axes that changed
                    if (memcmp(before + off + j, base + off + j, sizeof(float)) != 0)
                        memcpy(o + off + j, base + off + j, sizeof(float));
            } else {
                memcpy(o + off, base + off, n);
            }
        }
        History_ValuesAlso(picked[i + 1], id, was, o, (unsigned)size);
    }
}

// The header just pushed: its tooltip, and its right-click menu
typedef enum { HEADER_NONE, HEADER_RESET, HEADER_COPY, HEADER_PASTE, HEADER_REMOVE } HeaderPick;
static unsigned char clip[MAX_COMP_BYTES];      // Copy values: one component's bytes
static ComponentId   clip_id;
static bool          clip_full;

static HeaderPick header_menu(const TypeInfo *t, ComponentId id, bool removable) {
    struct nk_rect at = nk_layout_widget_bounds(ctx);   // the header's row, in panel space
    at.x -= (float)*ctx->current->layout->offset_x;
    at.y -= (float)*ctx->current->layout->offset_y;
    if (t->tooltip && nk_input_is_mouse_hovering_rect(&ctx->input, at)) nk_tooltip(ctx, t->tooltip);
    HeaderPick pick = HEADER_NONE;
    if (nk_contextual_begin(ctx, 0, nk_vec2(200, 130), at)) {
        nk_layout_row_dynamic(ctx, ROW, 1);
        if (nk_contextual_item_label(ctx, "Reset component", NK_TEXT_LEFT)) pick = HEADER_RESET;
        if (nk_contextual_item_label(ctx, "Copy values", NK_TEXT_LEFT)) pick = HEADER_COPY;
        if (clip_full && clip_id == id && nk_contextual_item_label(ctx, "Paste values", NK_TEXT_LEFT)) pick = HEADER_PASTE;
        if (removable && nk_contextual_item_label(ctx, "Remove component", NK_TEXT_LEFT)) pick = HEADER_REMOVE;
        nk_contextual_end(ctx);
    }
    return pick;
}

// Fields of any reflected object (an asset's settings: asset_inspector.c)
bool NkInspector_Fields(struct nk_context *c, const TypeInfo *t, void *obj) {
    ctx = c;
    base = obj;
    other_n = edit_n = 0;
    defaults = t->defaults;
    return struct_fields(t, obj, 0);
}

void NkInspector_Panel(struct nk_context *c, void *user) {
    (void)user;
    ctx = c;
    if (AssetInspector_Wanted()) { AssetInspector_Draw(c); return; }
    Entity entity = ed.world ? Selection_Primary() : ENTITY_NULL;
    if (!entity || Selection_Count() > 1) nk_layout_row_dynamic(ctx, ROW, 1);
    if (!entity) {
        nk_label_colored(ctx, "Select something in the Scene panel or the viewport.", NK_TEXT_LEFT, dim);
        static const char *tips[] = { "", "Click an object in the view to pick it.", "Shift+click adds to the selection.",
                                      "+ Entity in the Scene panel makes a new one.", "Ctrl+Z undoes, Ctrl+Y redoes." };
        for (size_t i = 0; i < sizeof tips / sizeof *tips; i++) {
            nk_layout_row_dynamic(ctx, ROW, 1);
            nk_label_colored(ctx, tips[i], NK_TEXT_LEFT, Pal()->overlay0);
        }
        return;
    }
    picked_n = Selection_Count() < MAX_OTHERS + 1 ? Selection_Count() : MAX_OTHERS + 1;
    for (int i = 0; i < picked_n; i++) picked[i] = Selection_Get(i);
    bool multi = picked_n > 1;
    if (multi) {
        char t[64];
        snprintf(t, sizeof t, "%d selected: editing what they share", Selection_Count());
        nk_label_colored(ctx, t, NK_TEXT_LEFT, dim);
    }
    ComponentId ids[64];
    int n = World_EntityComponents(ed.world, entity, ids, 64);
    if (n > 64) n = 64;
    static unsigned char before[MAX_COMP_BYTES], zero[MAX_COMP_BYTES];
    for (int k = 0; k < n; k++) {
        ComponentId id = ids[k];
        const TypeInfo *t = World_ComponentType(ed.world, id);
        if (!t || id == ed.ids.hierarchy || id == ed.ids.world_transform || !all_have(id)) continue;
        void *data = World_GetRaw(ed.world, entity, id);
        if (!data) continue;
        bool open = nk_tree_push_id(ctx, NK_TREE_TAB, t->name, NK_MAXIMIZED, (int)id);
        bool removed = false, gone = false, fits = t->size <= MAX_COMP_BYTES;
        base = data;
        other_n = edit_n = 0;
        for (int i = 1; fits && i < picked_n; i++) {
            unsigned char *o = World_GetRaw(ed.world, picked[i], id);
            if (o) others[other_n++] = o;
        }
        defaults = !fits ? NULL : t->defaults ? t->defaults : zero;
        if (fits) memcpy(before, data, t->size);
        HeaderPick pick = header_menu(t, id, !SceneEdit_IsCore(id));
        if (pick == HEADER_COPY && fits) { memcpy(clip, data, t->size); clip_id = id; clip_full = true; }
        if (pick == HEADER_REMOVE) removed = true;
        if ((pick == HEADER_RESET || pick == HEADER_PASTE) && fits && id != ed.ids.name) {   // the whole component (not the name)
            memcpy(data, pick == HEADER_PASTE ? clip : defaults, t->size);
            History_Values(entity, id, before, data, t->size);
            edits[0].off = 0;
            edits[0].size = t->size;
            edits[0].axes = false;
            edit_n = 1;
            spread(id, before, t->size);
            memcpy(before, data, t->size);
            edit_n = 0;
        }
        if (!open || removed) {
            other_n = 0;
            if (open) nk_tree_pop(ctx);
            if (!removed) continue;
            History_Begin("Remove component");
            for (int i = 0; i < picked_n; i++) SceneEdit_RemoveComponent(picked[i], id);
            History_End();
            break;
        }
        struct_fields(t, data, 0);
        InspectorComponentDraw extra = multi ? NULL : Inspector_ComponentDrawer(t->name);
        if (extra) gone = extra(ctx, entity, data);           // e or its components may have changed
        if (fits && !gone) History_Values(entity, id, before, data, t->size);
        if (fits && !gone && edit_n) spread(id, before, t->size);
        other_n = 0;
        if (!gone && !SceneEdit_IsCore(id)) {
            nk_layout_row_dynamic(ctx, ROW, 3);
            nk_spacer(ctx);
            nk_spacer(ctx);
            removed = nk_button_label(ctx, "Remove");
        }
        nk_tree_pop(ctx);
        nk_layout_row_dynamic(ctx, 6, 1);                              // air between components
        nk_spacer(ctx);
        if (removed) {                                                 // from every selected one
            History_Begin("Remove component");
            for (int i = 0; i < picked_n; i++) SceneEdit_RemoveComponent(picked[i], id);
            History_End();
            break;                                                     // the list changed under us
        }
        if (gone) break;
    }
    add_component();
}
