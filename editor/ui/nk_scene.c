// The Scene panel on Nuklear: the tree of entities.
//   click: select   Ctrl+click: add/remove   double-click or F2: rename
//   drag onto an entity: make it a child   onto the top part of one: put it before
//   drag below the list: make it a root      right-click: menu   (Delete, Ctrl+D: main.c)
//   the arrow left of a name folds its children away
#include "ui/nk_panels.h"
#include "ui/nk_palette.h"
#include "app/editor.h"
#include "app/actions.h"
#include "ui/nk_config.h"
#include "ui/nk_shell.h"
#include <raymath.h>
#include <stdio.h>
#include <string.h>

#define ROW        22
#define INDENT     14
#define MAX_FOLDED 1024
#define DRAG_START 6

static Entity folded[MAX_FOLDED];
static int    folded_count;
static Entity rename_entity;
static bool   rename_focus;
static char   rename_buf[64];
static Entity press_entity;          // the mouse went down on this row
static bool   dragging;
static Entity menu_entity;           // the row the menu was opened on (none: the empty part)
static bool   menu_was_open;         // last frame: clicks went to the menu
static double last_click_time;
static Entity last_click_entity;

// This frame's walk: the row under the mouse and its rectangle
static Entity hover_row;
static struct nk_rect hover_rect, list_clip;
static float list_bottom;
static unsigned hovered_frame;       // the last frame the mouse was over the panel

bool NkScene_Hovered(void) { return hovered_frame && hovered_frame + 1 >= NkShell_FrameNumber(); }

static bool is_folded(Entity entity) {
    for (int i = 0; i < folded_count; i++) if (folded[i] == entity) return true;
    return false;
}

static void toggle_fold(Entity entity) {
    for (int i = 0; i < folded_count; i++)
        if (folded[i] == entity) { folded[i] = folded[--folded_count]; return; }
    if (folded_count < MAX_FOLDED) folded[folded_count++] = entity;
}

static void start_rename(Entity entity) {
    if (!ed.world || !World_IsAlive(ed.world, entity)) return;
    rename_entity = entity;
    rename_focus = true;
    snprintf(rename_buf, sizeof rename_buf, "%s", Scene_Name(ed.world, entity));
}

// F2 (the action scene.rename, editor_actions.c)
void NkScene_Rename(void) { if (!rename_entity) start_rename(Selection_Primary()); }

static bool in_rect(struct nk_vec2 p, struct nk_rect r) { return NK_INBOX(p.x, p.y, r.x, r.y, r.w, r.h); }

static bool left_pressed(struct nk_context *ctx) {
    const struct nk_mouse_button *b = &ctx->input.mouse.buttons[NK_BUTTON_LEFT];
    return b->clicked && b->down;
}

static void row(struct nk_context *ctx, Entity entity, int depth) {
    Entity child = Scene_FirstChild(ed.world, entity);
    nk_layout_row_template_begin(ctx, ROW);
    nk_layout_row_template_push_static(ctx, (float)(1 + depth * INDENT));
    nk_layout_row_template_push_static(ctx, 12);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_end(ctx);
    nk_spacer(ctx);
    struct nk_rect arrow = nk_widget_bounds(ctx);
    nk_label_colored(ctx, child ? (is_folded(entity) ? ">" : "v") : "", NK_TEXT_LEFT, Pal()->overlay1);
    struct nk_rect name_r = nk_widget_bounds(ctx);
    struct nk_vec2 m = ctx->input.mouse.pos;
    struct nk_rect whole = nk_rect(list_clip.x, name_r.y, list_clip.w, name_r.h);
    if (in_rect(m, whole) && in_rect(m, list_clip)) { hover_row = entity; hover_rect = whole; }
    list_bottom = name_r.y + name_r.h;

    if (rename_entity == entity) {
        if (rename_focus) { nk_edit_focus(ctx, NK_EDIT_FIELD); rename_focus = false; }
        nk_flags ev = nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER, rename_buf, sizeof rename_buf, nk_filter_default);
        if (IsKeyPressed(KEY_ESCAPE)) rename_entity = ENTITY_NULL;
        else if (ev & (NK_EDIT_COMMITED | NK_EDIT_DEACTIVATED)) { SceneEdit_Rename(entity, rename_buf); rename_entity = ENTITY_NULL; }
    } else {
        const char *name = Scene_Name(ed.world, entity);
        bool on = Selection_Has(entity);
        bool miss = MissingAssets_Has(entity);              // red: it uses a missing asset
        // Red: it uses a missing asset. Otherwise lights, cameras and terrain have a tint of their own.
        static ComponentId light_id = COMPONENT_NONE;
        if (light_id == COMPONENT_NONE) light_id = World_FindComponent(ed.world, "Light");
        struct nk_color tone = Pal()->text;
        bool tinted = true;
        if (miss) tone = Pal()->red;
        else if (light_id != COMPONENT_NONE && World_GetRaw(ed.world, entity, light_id)) tone = Pal()->yellow;
        else if (World_GetRaw(ed.world, entity, ed.ids.camera)) tone = Pal()->teal;
        else if (World_GetRaw(ed.world, entity, ed.ids.terrain)) tone = Pal()->green;
        else tinted = false;
        if (tinted) {
            nk_style_push_color(ctx, &ctx->style.selectable.text_normal, tone);
            nk_style_push_color(ctx, &ctx->style.selectable.text_hover, tone);
            if (miss) {
                nk_style_push_color(ctx, &ctx->style.selectable.text_normal_active, tone);
                nk_style_push_color(ctx, &ctx->style.selectable.text_hover_active, tone);
            }
        }
        if (name[0]) nk_selectable_label(ctx, name, NK_TEXT_LEFT, &on);
        else nk_selectable_label(ctx, "(no name)", NK_TEXT_LEFT, &on);
        if (tinted) for (int i = 0; i < (miss ? 4 : 2); i++) nk_style_pop_color(ctx);
    }
    if (child && left_pressed(ctx) && in_rect(ctx->input.mouse.buttons[NK_BUTTON_LEFT].clicked_pos, arrow) && in_rect(m, list_clip)) {
        toggle_fold(entity);
        press_entity = ENTITY_NULL;
        hover_row = ENTITY_NULL;           // not a click on the row
    }
    if (is_folded(entity)) return;
    for (; child; child = Scene_NextSibling(ed.world, child)) row(ctx, child, depth + 1);
}

// "Delete (Del)": the label with the action's shortcut, if it has one
static const char *with_keys(const char *label, const char *action) {
    static char text[2][64];
    static int which;
    char *t = text[which ^= 1];
    const char *keys = Actions_KeyText(action);
    if (keys[0]) snprintf(t, sizeof text[0], "%s (%s)", label, keys);
    else snprintf(t, sizeof text[0], "%s", label);
    return t;
}

static void menu(struct nk_context *ctx) {
    menu_was_open = nk_contextual_begin(ctx, 0, nk_vec2(220, 340), list_clip);
    if (!menu_was_open) return;
    nk_layout_row_dynamic(ctx, ROW, 1);
    Vector3 at = menu_entity ? Scene_WorldPosition(ed.world, menu_entity) : Viewport_PlacePoint();
    if (menu_entity) {
        if (nk_contextual_item_label(ctx, "Create child", NK_TEXT_LEFT)) SceneEdit_Create("Entity", menu_entity, at, NULL);
        if (nk_contextual_item_label(ctx, with_keys("Duplicate", "scene.duplicate"), NK_TEXT_LEFT)) SceneEdit_DuplicateSelected();
        char rename_label[48];
        const char *key = Actions_KeyText("scene.rename");
        snprintf(rename_label, sizeof rename_label, key[0] ? "Rename (%s)" : "Rename", key);
        if (nk_contextual_item_label(ctx, rename_label, NK_TEXT_LEFT)) start_rename(menu_entity);
        if (nk_contextual_item_label(ctx, with_keys("Delete", "scene.delete"), NK_TEXT_LEFT)) SceneEdit_DeleteSelected();
        if (nk_contextual_item_label(ctx, "Save as prefab", NK_TEXT_LEFT)) PrefabEdit_Save(menu_entity);
        if (World_Has(ed.world, menu_entity, World_FindComponent(ed.world, "Prefab")) &&
            nk_contextual_item_label(ctx, "Save as prefab variant", NK_TEXT_LEFT)) PrefabEdit_SaveAsVariant(menu_entity);
    } else {
        if (nk_contextual_item_label(ctx, "Create entity", NK_TEXT_LEFT)) SceneEdit_Create("Entity", ENTITY_NULL, at, NULL);
        if (nk_contextual_item_label(ctx, "Create camera", NK_TEXT_LEFT)) SceneEdit_CreateCamera(Vector3Add(at, (Vector3){ 0, 1.7f, 0 }));
        if (nk_contextual_item_label(ctx, "Create terrain", NK_TEXT_LEFT)) SceneEdit_CreateTerrain();
        static const char *lights[] = { "Create sun light", "Create point light", "Create spot light", "Create area light" };
        for (int i = 0; i < 4; i++)
            if (nk_contextual_item_label(ctx, lights[i], NK_TEXT_LEFT)) SceneEdit_CreateLight(i, Vector3Add(at, (Vector3){ 0, i ? 3.0f : 30.0f, 0 }));
        if (nk_contextual_item_label(ctx, "Create particles", NK_TEXT_LEFT)) SceneEdit_CreateParticles(false, Vector3Add(at, (Vector3){ 0, 1, 0 }));
        if (nk_contextual_item_label(ctx, "Create fog", NK_TEXT_LEFT)) SceneEdit_CreateParticles(true, Vector3Add(at, (Vector3){ 0, 2, 0 }));
        if (nk_contextual_item_label(ctx, "Create sky", NK_TEXT_LEFT)) SceneEdit_CreateSky();
        if (nk_contextual_item_label(ctx, "Create water", NK_TEXT_LEFT)) SceneEdit_CreateWater(at);
        if (nk_contextual_item_label(ctx, "Create decal", NK_TEXT_LEFT)) SceneEdit_CreateDecal(at, (Vector3){ 0, 1, 0 });
        if (nk_contextual_item_label(ctx, "Create reflection probe", NK_TEXT_LEFT)) SceneEdit_CreateReflectionProbe(at);
        if (nk_contextual_item_label(ctx, "Create baked light volume", NK_TEXT_LEFT)) SceneEdit_CreateLightVolume(at);
        if (nk_contextual_item_label(ctx, "Create mist volume", NK_TEXT_LEFT)) SceneEdit_CreateMistVolume(at);
        if (nk_contextual_item_label(ctx, "Create post-processing", NK_TEXT_LEFT)) SceneEdit_CreatePostFx();
        if (nk_contextual_item_label(ctx, "Create effect area", NK_TEXT_LEFT)) SceneEdit_CreatePostFxArea(at);
        if (nk_contextual_item_label(ctx, "Create post effect", NK_TEXT_LEFT)) SceneEdit_CreatePostEffect();
    }
    nk_contextual_end(ctx);
}

// Where a drop over the hovered row goes (none hovered: the end, as a root)
static void drop_target(float mouse_y, Entity *parent, Entity *before) {
    *parent = *before = ENTITY_NULL;
    if (!hover_row) return;
    if (mouse_y < hover_rect.y + hover_rect.h * 0.3f) { *parent = Scene_Parent(ed.world, hover_row); *before = hover_row; }
    else *parent = hover_row;
}

static void mouse(struct nk_context *ctx) {
    const struct nk_input *in = &ctx->input;
    struct nk_vec2 m = in->mouse.pos;
    bool in_list = in_rect(m, list_clip);
    const struct nk_mouse_button *left = &in->mouse.buttons[NK_BUTTON_LEFT];
    if (left_pressed(ctx) && in_list && !rename_entity && !menu_was_open) {
        bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
        press_entity = hover_row;
        dragging = false;
        if (hover_row) {
            bool dbl = hover_row == last_click_entity && GetTime() - last_click_time < 0.35;
            last_click_entity = hover_row;
            last_click_time = GetTime();
            if (ctrl) Selection_Toggle(hover_row);
            else if (!Selection_Has(hover_row)) Selection_Set(hover_row);
            if (dbl) start_rename(hover_row);
        } else if (!ctrl) {
            Selection_Clear();
        }
    }
    if (press_entity && left->down) {
        float dx = m.x - left->clicked_pos.x, dy = m.y - left->clicked_pos.y;
        if (dx * dx + dy * dy > DRAG_START * DRAG_START) dragging = true;
    }
    if (dragging) {
        Entity parent, before;
        drop_target(m.y, &parent, &before);
        struct nk_command_buffer *canvas = nk_window_get_canvas(ctx);
        struct nk_color line = Pal()->accent;
        if (hover_row && before) nk_fill_rect(canvas, nk_rect(hover_rect.x, hover_rect.y - 1, hover_rect.w, 3), 0, line);
        else if (hover_row) nk_stroke_rect(canvas, hover_rect, 0, 2, line);
        else if (in_list) nk_fill_rect(canvas, nk_rect(list_clip.x, list_bottom + 1, list_clip.w, 3), 0, line);
        if (!left->down) {
            if (in_list) SceneEdit_MoveSelected(parent, before);
            dragging = false;
        }
    }
    if (!left->down) press_entity = ENTITY_NULL;
    if (in->mouse.buttons[NK_BUTTON_RIGHT].clicked && in->mouse.buttons[NK_BUTTON_RIGHT].down && in_list) {
        menu_entity = hover_row;
        if (hover_row && !Selection_Has(hover_row)) Selection_Set(hover_row);
    }
}

void NkScene_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    if (!ed.world) { nk_layout_row_dynamic(ctx, ROW, 1); nk_label(ctx, "No project open.", NK_TEXT_LEFT); return; }
    if (rename_entity && !World_IsAlive(ed.world, rename_entity)) rename_entity = ENTITY_NULL;

    nk_layout_row_dynamic(ctx, ROW + 4, 2);
    if (nk_button_label(ctx, "+ Entity")) SceneEdit_Create("Entity", ENTITY_NULL, Viewport_PlacePoint(), NULL);
    char count[48];
    snprintf(count, sizeof count, "%d entities", World_EntityCount(ed.world));
    struct nk_rect bar = nk_widget_bounds(ctx);
    nk_label_colored(ctx, count, NK_TEXT_LEFT, Pal()->overlay1);

    list_clip = ctx->current->layout->clip;          // the group's visible part, below the toolbar
    float top = bar.y + bar.h;
    if (top > list_clip.y) { list_clip.h -= top - list_clip.y; list_clip.y = top; }
    if (list_clip.h < 0) list_clip.h = 0;
    hover_row = ENTITY_NULL;
    list_bottom = list_clip.y;
    for (Entity entity = Scene_FirstRoot(ed.world); entity; entity = Scene_NextSibling(ed.world, entity)) row(ctx, entity, 0);
    if (!World_EntityCount(ed.world)) {
        nk_layout_row_dynamic(ctx, ROW, 1);
        nk_label_colored(ctx, "Empty. Right-click or + Entity to add one.", NK_TEXT_LEFT, Pal()->overlay1);
    }
    nk_layout_row_dynamic(ctx, 40, 1);   // room below the list to drop onto (as a root)
    nk_spacer(ctx);
    mouse(ctx);
    menu(ctx);

    bool hovered = nk_input_is_mouse_hovering_rect(&ctx->input, nk_window_get_bounds(ctx));
    if (hovered) hovered_frame = NkShell_FrameNumber();
}
