// The Files panel on Nuklear (the model is files.c).
//   click: select   double-click: open a folder, place a model, open a file with its program
//   the arrow left of a folder opens it   F2 / Rename, Del / Delete, New folder
//   drag a model or prefab into the view: placed where it lands
//   Thumbs: rows show thumbnails; below the list, the selection's preview, what it uses and
//   what uses it (click one to go to it)
#include "ui/nk_panels.h"
#include "viewport/tile_paint.h"
#include "ui/nk_shell.h"
#include "app/editor.h"
#include "ui/nk_config.h"
#include "assets/thumbs.h"
#include "scene/inspector.h"
#include "script/graph_edit.h"
#include "script/timeline_edit.h"
#include "engine/log.h"
#include "engine/material.h"
#include "engine/material_kit.h"
#include "engine/vfs.h"
#include "cJSON.h"
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROW    22
#define BIG    40                         // a row with its thumbnail
#define INDENT 14
#define DETAILS_H (THUMB_SIZE + 12)

static bool   show_thumbs;
static bool   renaming, rename_focus;
static char   rename_buf[256];
static double delete_armed;           // time "Delete" was pressed once
static char   delete_rel[1024];       // ...on this file: another selection starts over
static double last_click;
static char   last_click_rel[1024];
static char   pressed[1024], drag[1024];   // a file the mouse went down on; being dragged ("" none)
static Vector2 press_at;
static char   dropped[1024];               // dropped outside the view, for NkFiles_TakeDrop
static unsigned dropped_frame;
static char   drop_folder[1024];           // files from outside dropped on this row go here
static bool   drop_on_row;
static unsigned panel_frame;              // when the Files panel was last drawn
static bool   over_panel;                  // the mouse is over the Files panel (this frame)
static char   move_folder[1024];           // a file dragged within it would move here

static void start_rename(void) {
    if (!Files_Selected()[0]) return;
    snprintf(rename_buf, sizeof rename_buf, "%s", GetFileName(Files_Selected()));
    renaming = rename_focus = true;
}

static void ask_delete(void) {
    if (!Files_Selected()[0]) return;
    if (delete_armed > 0 && GetTime() - delete_armed < 3.0 && strcmp(delete_rel, Files_Selected()) == 0) { Files_Delete(); delete_armed = 0; }
    else { delete_armed = GetTime(); snprintf(delete_rel, sizeof delete_rel, "%s", Files_Selected()); }
}

static unsigned hovered_frame;            // the last frame the mouse was over the panel

bool NkFiles_Hovered(void) { return hovered_frame && hovered_frame + 1 >= NkShell_FrameNumber(); }
void NkFiles_Rename(void) { if (!renaming) start_rename(); }
void NkFiles_Delete(void) { if (!renaming) ask_delete(); }

// The mouse went down on r this frame, where r is not scrolled out of sight
static bool pressed_in(struct nk_context *ctx, struct nk_rect r) {
    const struct nk_mouse_button *b = &ctx->input.mouse.buttons[NK_BUTTON_LEFT];
    struct nk_rect clip = ctx->current->layout->clip;
    struct nk_vec2 p = b->clicked_pos;
    return b->clicked && b->down && NK_INBOX(p.x, p.y, r.x, r.y, r.w, r.h) && NK_INBOX(p.x, p.y, clip.x, clip.y, clip.w, clip.h);
}

// Where files from outside were dropped, in Nuklear's units ("drop" false: none this frame)
static struct nk_vec2 os_drop_point(bool *drop) {
    *drop = IsFileDropped();
    Vector2 m = GetMousePosition();
    float k = NkShell_Scale();
    return nk_vec2(m.x / k, m.y / k);
}

static char   kit_said[160];            // what "Make materials from pictures" did
static double kit_at = -100;

// Right-click menu items for the selection (or, with none, for the project)
static void file_menu(struct nk_context *ctx, const char *rel) {
    nk_layout_row_dynamic(ctx, ROW, 1);
    bool folder = rel[0] && DirectoryExists(Project_Path(&ed.project, rel));
    if (rel[0] && !folder) {
        if (Files_Placeable(rel) && nk_contextual_item_label(ctx, "Place in scene", NK_TEXT_LEFT)) Files_Place(rel, Viewport_PlacePoint());
        if (IsFileExtension(rel, ".prefab") && nk_contextual_item_label(ctx, "Create variant", NK_TEXT_LEFT)) PrefabEdit_CreateVariant(rel);
        if (IsFileExtension(rel, ".lua;.js;.mjs;.py;.cpp;.cc;.cxx;.hpp;.hh;.hxx;.h;.inl;.rs") && nk_contextual_item_label(ctx, "Edit script", NK_TEXT_LEFT)) ScriptEdit_Open(rel, 0);
        if (IsFileExtension(rel, ".vcode;.animgraph;.shadergraph") && nk_contextual_item_label(ctx, "Edit graph", NK_TEXT_LEFT)) NkGraph_Open(rel);
        if (IsFileExtension(rel, ".shadergraph") && nk_contextual_item_label(ctx, "New material from it", NK_TEXT_LEFT)) {
            char mat[1024];
            if (AssetInspector_MaterialFromGraph(rel, mat, sizeof mat)) { Files_Refresh(); Files_Reveal(mat); }
        }
        if (IsFileExtension(rel, ".sheet") && nk_contextual_item_label(ctx, "Edit sheet", NK_TEXT_LEFT)) NkSheet_Open(rel);
        if (IsFileExtension(rel, ".timeline") && nk_contextual_item_label(ctx, "Edit timeline", NK_TEXT_LEFT)) NkTimeline_Open(rel);
        if (IsFileExtension(rel, ".png;.jpg;.jpeg;.bmp;.tga") && nk_contextual_item_label(ctx, "New sprite sheet", NK_TEXT_LEFT)) NkSheet_New(rel);
        if (IsFileExtension(rel, ".png;.jpg;.jpeg;.bmp;.tga") && nk_contextual_item_label(ctx, "New tile set", NK_TEXT_LEFT)) TilePaint_NewSet(rel);
        if (nk_contextual_item_label(ctx, "Open with system", NK_TEXT_LEFT)) Files_OpenExternal(rel);
    }
    if (folder && nk_contextual_item_label(ctx, "Make materials from pictures", NK_TEXT_LEFT)) {
        MaterialKitReport r;
        if (MaterialKit_Make(ed.project.root, rel, &r)) {
            snprintf(kit_said, sizeof kit_said, "%d new materials, %d slots filled%s", r.made, r.slots, r.empty_slots ? TextFormat(", %d empty", r.empty_slots) : "");
            kit_at = GetTime();
            Files_Refresh();
        }
    }
    if (rel[0]) {
        if (nk_contextual_item_label(ctx, "Show in file manager", NK_TEXT_LEFT)) Files_ShowInFolder(rel);
        if (nk_contextual_item_label(ctx, "Copy path", NK_TEXT_LEFT)) SetClipboardText(rel);
        if (nk_contextual_item_label(ctx, "Rename", NK_TEXT_LEFT)) start_rename();
        bool armed = delete_armed > 0 && GetTime() - delete_armed < 3.0 && strcmp(delete_rel, Files_Selected()) == 0;
        if (armed) { if (nk_contextual_item_label(ctx, "Really delete?", NK_TEXT_LEFT)) ask_delete(); }
        else {                                                          // stays open: asks again
            struct nk_style_button st = ctx->style.contextual_button;
            st.text_alignment = NK_TEXT_LEFT;
            if (nk_button_label_styled(ctx, &st, "Delete")) ask_delete();
        }
    }
    if (nk_contextual_item_label(ctx, "New folder", NK_TEXT_LEFT) && Files_NewFolder()) start_rename();
    char made[1024];
    for (int i = 0; ScriptEdit_LanguageName(i); i++)
        if (nk_contextual_item_label(ctx, TextFormat("New %s script", ScriptEdit_LanguageName(i)), NK_TEXT_LEFT) && ScriptEdit_New(i, made, sizeof made)) { Files_Refresh(); Files_Reveal(made); }
    if (nk_contextual_item_label(ctx, "New visual script", NK_TEXT_LEFT) && GraphEdit_New(GRAPH_SCRIPT, made, sizeof made)) { Files_Refresh(); Files_Reveal(made); NkGraph_Open(made); }
    if (nk_contextual_item_label(ctx, "New animation graph", NK_TEXT_LEFT) && GraphEdit_New(GRAPH_ANIM, made, sizeof made)) { Files_Refresh(); Files_Reveal(made); NkGraph_Open(made); }
    if (nk_contextual_item_label(ctx, "New shader graph", NK_TEXT_LEFT) && GraphEdit_New(GRAPH_SHADER, made, sizeof made)) { Files_Refresh(); Files_Reveal(made); NkGraph_Open(made); }
    if (nk_contextual_item_label(ctx, "New timeline", NK_TEXT_LEFT) && TimelineEdit_New(made, sizeof made)) { Files_Refresh(); Files_Reveal(made); NkTimeline_Open(made); }
    if (nk_contextual_item_label(ctx, "New material", NK_TEXT_LEFT) && AssetInspector_NewMaterial(made, sizeof made)) { Files_Refresh(); Files_Reveal(made); }
    if (nk_contextual_item_label(ctx, "New UI theme", NK_TEXT_LEFT) && AssetInspector_NewTheme(made, sizeof made)) { Files_Refresh(); Files_Reveal(made); }
    if (nk_contextual_item_label(ctx, "New string table", NK_TEXT_LEFT) && AssetInspector_NewStrings(made, sizeof made)) { Files_Refresh(); Files_Reveal(made); }
    if (!rel[0] && nk_contextual_item_label(ctx, "Show project folder", NK_TEXT_LEFT)) Files_OpenExternal("");
}

static void row_menu(struct nk_context *ctx, const FileItem *it, struct nk_rect r) {
    const struct nk_mouse_button *b = &ctx->input.mouse.buttons[NK_BUTTON_RIGHT];
    if (b->clicked && b->down && NK_INBOX(b->clicked_pos.x, b->clicked_pos.y, r.x, r.y, r.w, r.h)) {
        Files_Select(it->rel);
        renaming = false;
    }
    if (nk_contextual_begin(ctx, 0, nk_vec2(210, 300), r)) {
        file_menu(ctx, it->rel);
        nk_contextual_end(ctx);
    }
}

static void row_body(struct nk_context *ctx, const FileItem *it, struct nk_rect *bounds) {
    bool drop;
    struct nk_vec2 at = os_drop_point(&drop);
    bool sel = strcmp(it->rel, Files_Selected()) == 0;
    Color c;
    const char *tag = Files_Tag(it->rel, it->folder, &c);
    bool thumb = show_thumbs && !it->folder && Thumbs_Has(it->rel);
    float rh = thumb ? (float)BIG : (float)ROW;
    nk_layout_row_template_begin(ctx, rh);
    nk_layout_row_template_push_static(ctx, (float)(1 + it->depth * INDENT));
    nk_layout_row_template_push_static(ctx, 12);
    if (thumb) nk_layout_row_template_push_static(ctx, BIG - 4);
    else if (tag[0]) nk_layout_row_template_push_static(ctx, 36);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_end(ctx);
    struct nk_rect first = nk_widget_bounds(ctx);
    *bounds = nk_rect(first.x, first.y, nk_window_get_content_region(ctx).w, rh);
    struct nk_vec2 mouse = ctx->input.mouse.pos;
    if (drag[0] && mouse.y >= first.y && mouse.y < first.y + rh) {   // the folder a dragged file would go to
        if (it->folder) snprintf(move_folder, sizeof move_folder, "%s", it->rel);
        else { const char *s = strrchr(it->rel, '/'); snprintf(move_folder, sizeof move_folder, "%.*s", s ? (int)(s - it->rel) : 0, it->rel); }
        if (strcmp(move_folder, drag) != 0)                           // show where it goes
            nk_fill_rect(nk_window_get_canvas(ctx), nk_rect(first.x, first.y, nk_window_get_content_region(ctx).w, rh), 0, nk_rgba(70, 110, 160, 90));
    }
    if (drop && at.y >= first.y && at.y < first.y + rh) {           // a folder takes them in, a file next to it
        if (it->folder) snprintf(drop_folder, sizeof drop_folder, "%s", it->rel);
        else { const char *s = strrchr(it->rel, '/'); snprintf(drop_folder, sizeof drop_folder, "%.*s", s ? (int)(s - it->rel) : 0, it->rel); }
        drop_on_row = true;
    }
    nk_spacer(ctx);

    struct nk_rect arrow = nk_widget_bounds(ctx);
    nk_label_colored(ctx, it->folder ? (Files_IsOpen(it->rel) ? "v" : ">") : "", NK_TEXT_LEFT, nk_rgb(130, 130, 130));
    if (it->folder && pressed_in(ctx, arrow)) { Files_SetOpen(it->rel, !Files_IsOpen(it->rel)); return; }

    struct nk_image img = { 0 };
    if (thumb && Thumbs_Get(it->rel, &img)) nk_image(ctx, img);
    else if (tag[0] || thumb) nk_label_colored(ctx, tag, NK_TEXT_LEFT, nk_rgb(c.r, c.g, c.b));

    if (sel && renaming) {
        // (not while a click is new: the edit would take it as a click away, e.g. on Rename)
        if (rename_focus && !ctx->input.mouse.buttons[NK_BUTTON_LEFT].clicked) { nk_edit_focus(ctx, NK_EDIT_FIELD); rename_focus = false; }
        nk_flags ev = nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER, rename_buf, sizeof rename_buf, nk_filter_default);
        if (IsKeyPressed(KEY_ESCAPE)) renaming = false;                            // Escape keeps the old name
        else if (ev & (NK_EDIT_COMMITED | NK_EDIT_DEACTIVATED)) { renaming = false; Files_Rename(rename_buf); }   // Enter or a click away
        return;
    }
    struct nk_rect name = nk_widget_bounds(ctx);
    bool on = sel;
    if (!it->folder && Files_HasError(it->rel)) nk_label_colored(ctx, GetFileName(it->rel), NK_TEXT_LEFT, nk_rgb(240, 110, 100));
    else nk_selectable_label(ctx, GetFileName(it->rel), NK_TEXT_LEFT, &on);
    if (!pressed_in(ctx, name)) return;
    bool twice = GetTime() - last_click < 0.35 && strcmp(last_click_rel, it->rel) == 0;
    Files_Select(it->rel);
    snprintf(pressed, sizeof pressed, "%s", it->rel);                // files and folders can be dragged
    press_at = GetMousePosition();
    snprintf(last_click_rel, sizeof last_click_rel, "%s", it->rel);
    last_click = GetTime();
    renaming = false;
    if (twice) Files_Activate(it->rel);
}

static void row(struct nk_context *ctx, const FileItem *it) {
    struct nk_rect r = { 0 };
    row_body(ctx, it, &r);
    if (r.h > 0 && !(renaming && strcmp(it->rel, Files_Selected()) == 0)) row_menu(ctx, it, r);
}

// One "Uses" or "Used by" list; a click goes to the file
static void dep_list(struct nk_context *ctx, const char *title, const char **list, int n, int shown) {
    char head[64];
    snprintf(head, sizeof head, "%s (%d)", title, n);
    nk_layout_row_dynamic(ctx, ROW - 4, 1);
    nk_label_colored(ctx, head, NK_TEXT_LEFT, nk_rgb(150, 150, 150));
    nk_layout_row_dynamic(ctx, ROW - 2, 1);
    for (int i = 0; i < shown; i++) {
        if (Asset_IsRef(list[i])) {
            char miss[96];
            snprintf(miss, sizeof miss, "missing asset %.40s", list[i]);
            nk_label_colored(ctx, miss, NK_TEXT_LEFT, nk_rgb(240, 110, 100));
        } else if (nk_select_label(ctx, list[i], NK_TEXT_LEFT, 0)) {
            static char go[1024];              // list[i] belongs to a graph the next frame may rebuild
            snprintf(go, sizeof go, "%s", list[i]);
            Files_Reveal(go);
        }
    }
    if (n > shown) { char more[32]; snprintf(more, sizeof more, "... %d more", n - shown); nk_label(ctx, more, NK_TEXT_LEFT); }
}

// A picture's import settings (its .meta file): how large it may be in the game, and whether it is compressed
static void picture_settings(struct nk_context *ctx, const char *rel) {
    static const int   sizes[] = { 0, 256, 512, 1024, 2048, 4096 };
    static const char *names[] = { "Full size", "256 at most", "512 at most", "1024 at most", "2048 at most", "4096 at most" };
    static char of[1024];
    static int  size;
    static bool plain;
    static long read_at;
    char meta[1100];
    snprintf(meta, sizeof meta, "%s.meta", Project_Path(&ed.project, rel));
    long now = GetFileModTime(meta);
    if (strcmp(of, rel) != 0 || now != read_at) {
        snprintf(of, sizeof of, "%s", rel);
        read_at = now;
        cJSON *doc = VirtualFiles_LoadJSON(meta);
        const cJSON *s = cJSON_GetObjectItemCaseSensitive(doc, "settings"), *max = cJSON_GetObjectItemCaseSensitive(s, "max_size");
        size = 0;
        for (int i = 1; i < 6 && cJSON_IsNumber(max); i++) if (max->valueint >= sizes[i]) size = i;
        plain = cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(s, "compress"));
        cJSON_Delete(doc);
    }
    if (!now) return;                                       // outside assets/: it has none
    nk_layout_row_dynamic(ctx, ROW, ctx->current->layout->bounds.w < 260 ? 1 : 2);
    int size_now = nk_combo(ctx, names, 6, size, ROW, nk_vec2(150, 170));
    nk_bool squeeze = !plain;
    nk_checkbox_label(ctx, "Compressed", &squeeze);
    if (size_now == size && squeeze == !plain) return;
    size = size_now;
    plain = !squeeze;
    cJSON *doc = VirtualFiles_LoadJSON(meta);
    if (!doc) return;
    cJSON *s = cJSON_GetObjectItemCaseSensitive(doc, "settings");
    if (!cJSON_IsObject(s)) { cJSON_DeleteItemFromObject(doc, "settings"); s = cJSON_AddObjectToObject(doc, "settings"); }
    cJSON_DeleteItemFromObject(s, "max_size");
    cJSON_DeleteItemFromObject(s, "compress");
    if (size) cJSON_AddNumberToObject(s, "max_size", sizes[size]);
    if (plain) cJSON_AddBoolToObject(s, "compress", false);
    char *text = cJSON_Print(doc);
    cJSON_Delete(doc);
    if (text && !SaveFileText(meta, text)) Log_Error("Cannot write %s", meta);
    free(text);
    read_at = GetFileModTime(meta);
}

// The selection's thumbnail, what it uses and what uses it
static void details_pane(struct nk_context *ctx, const char *sel) {
    struct nk_image img = { 0 };
    bool has_img = Thumbs_Has(sel) && Thumbs_Get(sel, &img);
    nk_layout_row_template_begin(ctx, DETAILS_H);
    if (has_img) nk_layout_row_template_push_static(ctx, THUMB_SIZE + 8);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_end(ctx);
    if (has_img) {
        if (nk_group_begin(ctx, "files_thumb", NK_WINDOW_NO_SCROLLBAR)) {
            nk_layout_row_static(ctx, THUMB_SIZE, THUMB_SIZE, 1);
            nk_image(ctx, img);
            nk_group_end(ctx);
        }
    }
    if (nk_group_begin(ctx, "files_deps", 0)) {
        enum { SHOWN = 64 };
        if (IsFileExtension(sel, ".png;.jpg;.jpeg;.tga;.bmp;.psd")) picture_settings(ctx, sel);
        const char *uses[SHOWN], *users[SHOWN];
        const AssetDependencies *d = Files_Deps();
        int nu = AssetDependencies_Uses(d, sel, uses, SHOWN), nb = AssetDependencies_UsedBy(d, sel, users, SHOWN);
        dep_list(ctx, "Used by", users, nb, nb < SHOWN ? nb : SHOWN);
        dep_list(ctx, "Uses", uses, nu, nu < SHOWN ? nu : SHOWN);
        nk_group_end(ctx);
    }
}

void NkFiles_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    if (!ed.has_project) { nk_layout_row_dynamic(ctx, ROW, 1); nk_label(ctx, "No project open.", NK_TEXT_LEFT); return; }
    Files_Update();

    bool armed = delete_armed > 0 && GetTime() - delete_armed < 3.0 && strcmp(delete_rel, Files_Selected()) == 0;
    // The buttons' names need about 380 px in one row; a narrower panel takes two
    bool narrow = ctx->current->layout->bounds.w < 380;
    nk_layout_row_template_begin(ctx, ROW + 4);
    for (int i = 0; i < (narrow ? 2 : 3); i++) nk_layout_row_template_push_dynamic(ctx);
    if (!narrow) nk_layout_row_template_push_static(ctx, 64);
    nk_layout_row_template_end(ctx);
    if (nk_button_label(ctx, "New folder") && Files_NewFolder()) start_rename();
    if (nk_button_label(ctx, "Rename")) start_rename();
    if (narrow) nk_layout_row_dynamic(ctx, ROW + 4, 2);
    if (nk_button_label(ctx, armed ? "Really delete?" : "Delete")) ask_delete();
    nk_bool thumbs_on = show_thumbs;
    nk_selectable_label(ctx, "Thumbs", NK_TEXT_CENTERED, &thumbs_on);
    show_thumbs = thumbs_on;

    char info[1100];
    bool error;
    Files_Info(info, sizeof info, &error);
    if (!error && GetTime() - kit_at < 12) snprintf(info, sizeof info, "%s", kit_said);
    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_label_colored(ctx, info, NK_TEXT_LEFT, error ? nk_rgb(240, 110, 100) : nk_rgb(150, 150, 150));

    // F2 and Delete are the actions files.rename and files.delete (editor_actions.c)
    if (nk_input_is_mouse_hovering_rect(&ctx->input, nk_window_get_bounds(ctx))) hovered_frame = NkShell_FrameNumber();

    int n = Files_Count();
    drop_on_row = false;
    move_folder[0] = '\0';
    panel_frame = NkShell_FrameNumber();
    over_panel = nk_input_is_mouse_hovering_rect(&ctx->input, nk_window_get_bounds(ctx));
    const char *sel = Files_Selected();
    bool details = sel[0] && !DirectoryExists(Project_Path(&ed.project, sel));
    struct nk_rect next = nk_widget_bounds(ctx), area = nk_window_get_content_region(ctx);
    float list_h = area.y + area.h - next.y - (details ? DETAILS_H + ctx->style.window.spacing.y : 0) - ctx->style.window.padding.y - 2;
    nk_layout_row_dynamic(ctx, list_h > ROW ? list_h : ROW, 1);
    if (nk_group_begin(ctx, "files_list", 0)) {
        Files_ListBusy(true);                                        // a delete or rename in a row rescans afterwards
        for (int i = 0; i < n; i++) row(ctx, Files_At(i));
        Files_ListBusy(false);
        if (!n) { nk_layout_row_dynamic(ctx, ROW, 1); nk_label_colored(ctx, "(empty project)", NK_TEXT_LEFT, nk_rgb(130, 130, 130)); }
        // Below the rows: a menu for the project itself
        struct nk_rect rest = nk_widget_bounds(ctx), clip = ctx->current->layout->clip;
        rest.h = clip.y + clip.h - rest.y;
        rest.w = clip.w;
        if (rest.h > 4) {
            nk_layout_row_dynamic(ctx, rest.h, 1);
            nk_spacer(ctx);
            if (nk_contextual_begin(ctx, 0, nk_vec2(210, 120), rest)) {
                file_menu(ctx, "");
                nk_contextual_end(ctx);
            }
        }
        nk_group_end(ctx);
    }
    if (details) details_pane(ctx, sel);

    // Files dragged in from the system's file manager are copied into the project
    bool drop;
    struct nk_vec2 at = os_drop_point(&drop);
    struct nk_rect win = nk_window_get_bounds(ctx);
    if (drop && NK_INBOX(at.x, at.y, win.x, win.y, win.w, win.h)) {
        FilePathList list = LoadDroppedFiles();
        Files_Import(list.paths, (int)list.count, drop_on_row ? drop_folder : "");
        UnloadDroppedFiles(list);
    }
}

// After the UI is drawn: a file being dragged follows the mouse, and drops into the view
void NkFiles_DragFrame(void) {
    if (IsFileDropped()) {                          // not taken by the Files panel
        UnloadDroppedFiles(LoadDroppedFiles());
        if (ed.has_project) Log_Info("Files: drop files on the Files panel to add them to the project");
    }
    bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    if (pressed[0] && !drag[0] && down && Vector2Distance(press_at, GetMousePosition()) > 6)
        snprintf(drag, sizeof drag, "%s", pressed);
    if (drag[0] && down) {
        Vector2 m = GetMousePosition();
        const char *name = GetFileName(drag);
        int size = 18;
        DrawRectangleRec((Rectangle){ m.x + 12, m.y + 8, (float)MeasureText(name, size) + 16, (float)size + 10 }, (Color){ 50, 90, 140, 230 });
        DrawText(name, (int)m.x + 20, (int)m.y + 13, size, RAYWHITE);
    }
    if (!down) {
        if (drag[0] && over_panel && NkShell_FrameNumber() == panel_frame) Files_Move(drag, move_folder);
        else if (drag[0] && !Viewport_DropFile(drag)) {      // not into the view: a panel may take it
            snprintf(dropped, sizeof dropped, "%s", drag);
            dropped_frame = NkShell_FrameNumber();
        }
        drag[0] = pressed[0] = '\0';
    }
}

const char *NkFiles_TakeDrop(struct nk_context *ctx) {
    if (!dropped[0] || NkShell_FrameNumber() - dropped_frame > 2 ||
        !nk_input_is_mouse_hovering_rect(&ctx->input, nk_widget_bounds(ctx))) return NULL;
    static char taken[1024];
    memcpy(taken, dropped, sizeof taken);
    dropped[0] = '\0';
    return taken;
}
