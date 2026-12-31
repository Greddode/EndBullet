#include "ui/nk_shell.h"
#include "ui/nk_palette.h"
#include "engine/quality.h"
#include "scene/inspector.h"
#include "ui/nk_dock.h"
#include "ui/nk_panels.h"
#include "assets/thumbs.h"
#include "assets/material_preview.h"
#include "engine/config.h"
#include "app/editor.h"
#include "app/prefs.h"
#include "app/actions.h"
#include "script/script_docs.h"
#include "addons/addons.h"
#include "engine/app.h"
#include "engine/crash.h"
#include "engine/version.h"
#include "engine/render.h"
#include "ui_font.h"
#include "ui/nk_config.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_nuklear.h"
#include <stdio.h>
#include <string.h>

#define MENU_H   30
#define STATUS_H 22
#define LAYOUT_KEY     "nk.layout"
#define LAYOUT_VER_KEY "nk.layout.version"
#define LAYOUT_VERSION 2
// Everyday panels only. The rest (terrain, tile, graph, sprite sheet, add-ons, profiler) are closed
// until the tool or file that needs them is used, and open from the View menu at any time.
#define DEFAULT_LAYOUT "v0.72(h0.18(scene|files,h0.68(viewport,inspector|project|game)),log)"

static struct nk_context *ctx;
static struct nk_font_atlas atlas;
static sg_image font_img;
static sg_view font_view;
static sg_sampler font_smp;
static snk_image_t font_snk;
static bool show_about;
static unsigned frame_number;
static int  font_px, theme = -1;     // what the font and colours were made for
static float scale;
static NkWorkspace workspace;

void EbNk_SetScale(float scale);     // nuklear_impl.c

float NkShell_Scale(void) { return scale > 0 ? scale : sapp_dpi_scale(); }

// Inter (generated/ui_font.h), baked at the UI's pixel scale; Nuklear lays text out at
// font_px, so it stays sharp on high-DPI screens and at any UI scale.
static void free_font(void) {
    nk_font_atlas_clear(&atlas);
    snk_destroy_image(font_snk);
    sg_destroy_sampler(font_smp);
    sg_destroy_view(font_view);
    sg_destroy_image(font_img);
}

static void load_font(void) {
    font_px = Prefs()->font_px;
    nk_font_atlas_init_default(&atlas);
    nk_font_atlas_begin(&atlas);
    struct nk_font *font = nk_font_atlas_add_from_memory(&atlas, (void *)ui_font, ui_font_size, font_px * scale, NULL);
    int w = 0, h = 0;
    const void *pixels = nk_font_atlas_bake(&atlas, &w, &h, NK_FONT_ATLAS_RGBA32);
    font_img = sg_make_image(&(sg_image_desc){ .width = w, .height = h, .pixel_format = SG_PIXELFORMAT_RGBA8,
                                               .data = { pixels, (size_t)w * h * 4 } });
    font_view = sg_make_view(&(sg_view_desc){ .texture.image = font_img });
    font_smp = sg_make_sampler(&(sg_sampler_desc){ .min_filter = SG_FILTER_LINEAR, .mag_filter = SG_FILTER_LINEAR,
                                                   .wrap_u = SG_WRAP_CLAMP_TO_EDGE, .wrap_v = SG_WRAP_CLAMP_TO_EDGE });
    font_snk = snk_make_image(&(snk_image_desc_t){ .texture_view = font_view, .sampler = font_smp });
    nk_font_atlas_end(&atlas, snk_nkhandle(font_snk), NULL);
    nk_font_atlas_cleanup(&atlas);
    font->handle.height = (float)font_px;
}

// Settings changed (or the window moved to a screen of another density): scale, font, colours
static void apply_prefs(void) {
    float want = sapp_dpi_scale() * Prefs()->ui_scale / 100.0f;
    bool rescale = want != scale;
    if (rescale) { scale = want; EbNk_SetScale(scale); }
    if (rescale || font_px != Prefs()->font_px) {
        if (font_px) free_font();
        load_font();
        nk_style_set_font(ctx, &atlas.fonts->handle);
    }
    if (theme != (int)Prefs()->theme) {
        theme = (int)Prefs()->theme;
        NkTheme_Apply(ctx, theme);
        nk_style_hide_cursor(ctx);      // the system cursor shows (sokol_app sets its shape); no drawn copy
    }
}

// The strip along the bottom: project, saved or not, what is selected, play state, entities, speed
static void status_bar(float w, float h) {
    const EdPal *p = Pal();
    struct nk_style_item saved = ctx->style.window.fixed_background;
    ctx->style.window.fixed_background = nk_style_item_color(p->mantle);
    struct nk_vec2 pad = ctx->style.window.padding;
    ctx->style.window.padding = nk_vec2(8, 2);
    if (nk_begin(ctx, "statusbar", nk_rect(0, h - STATUS_H, w, STATUS_H), NK_WINDOW_NO_SCROLLBAR | NK_WINDOW_BACKGROUND)) {
        char project[512] = "", sel[96] = "Nothing selected", right[96];
        const char *name = strrchr(ed.project.root, '/');
        snprintf(project, sizeof project, "%s", name ? name + 1 : ed.project.root);
        int n = Selection_Count();
        if (n == 1) snprintf(sel, sizeof sel, "%s", Scene_Name(ed.world, Selection_Primary()));
        else if (n > 1) snprintf(sel, sizeof sel, "%d selected", n);
        bool playing = Play_IsPlaying();
        snprintf(right, sizeof right, "%u entities    %d FPS", World_EntityCount(ed.world), GetFPS());
        struct nk_rect b = nk_window_get_bounds(ctx);
        struct nk_command_buffer *cv = nk_window_get_canvas(ctx);
        const struct nk_user_font *f = ctx->style.font;
        float y = b.y + (STATUS_H - f->height) * 0.5f - 1, x = b.x + 10;
        struct nk_color cols[4] = { p->text, ed.dirty ? p->yellow : p->green, p->overlay1, playing ? p->green : p->overlay1 };
        const char *parts[4] = { project, ed.dirty ? "Unsaved changes" : "Saved", sel, playing ? "Playing" : "Editing" };
        for (int i = 0; i < 4; i++) {
            float tw = f->width(f->userdata, f->height, parts[i], (int)strlen(parts[i]));
            nk_draw_text(cv, nk_rect(x, y, tw + 2, f->height + 2), parts[i], (int)strlen(parts[i]), f, nk_rgba(0, 0, 0, 0), cols[i]);
            x += tw + 8;
            if (i < 3) { nk_stroke_line(cv, x, b.y + 5, x, b.y + STATUS_H - 5, 1, p->surface1); x += 10; }
        }
        float rw = f->width(f->userdata, f->height, right, (int)strlen(right));
        nk_draw_text(cv, nk_rect(b.x + b.w - rw - 12, y, rw + 2, f->height + 2), right, (int)strlen(right), f, nk_rgba(0, 0, 0, 0), p->overlay1);
    }
    nk_end(ctx);
    ctx->style.window.fixed_background = saved;
    ctx->style.window.padding = pad;
}

static void add_panels(const Config *settings);

void NkShell_Init(const Config *settings) {
    add_panels(settings);

    snk_setup(&(snk_desc_t){ .dpi_scale = sapp_dpi_scale(), .sample_count = sapp_sample_count(),
                             .enable_set_mouse_cursor = true });   // (its default font stays: snk_shutdown expects it)
    ctx = snk_new_frame();               // a context to style; the real first frame starts later
    apply_prefs();
}

void NkShell_Event(const void *ev) { if (ctx) snk_handle_event(ev); }

// A menu item for an action (actions.h), with its shortcut; greyed out when it cannot run
static void menu_action(const char *id, const char *label) {
    char text[128];
    const char *keys = Actions_KeyText(id);
    if (!label) label = Actions_Label(id);
    if (!label) return;
    if (keys[0]) snprintf(text, sizeof text, "%s  (%s)", label, keys);
    else snprintf(text, sizeof text, "%s", label);
    bool can = Actions_Enabled(id);
    if (!can) nk_widget_disable_begin(ctx);
    if (nk_menu_item_label(ctx, text, NK_TEXT_LEFT) && can) Actions_Run(id);
    if (!can) nk_widget_disable_end(ctx);
}

// 3D and 2D share the Viewport panel: 2D is the viewport's straight-on view (Viewport_Is2D), so
// terrain tools, tile painting and Ctrl+2 switch the tab too.
NkWorkspace NkShell_Workspace(void) {
    return workspace == NK_WORKSPACE_3D && Viewport_Is2D() ? NK_WORKSPACE_2D : workspace;
}

void NkShell_SetWorkspace(NkWorkspace w) {
    if (w == NK_WORKSPACE_2D) { Viewport_Set2D(true); w = NK_WORKSPACE_3D; }
    workspace = w;
    int p = NkDock_Find("viewport");
    NkDock_SetTitle(p, w == NK_WORKSPACE_SCRIPT ? "Script" : w == NK_WORKSPACE_UI ? "UI" : "Viewport");
    NkDock_Show(p);
}

// In the middle of the menu bar, as in Godot: 3D, UI or Script in the Viewport panel's place.
// used: the bar's width taken so far (grows)
static void workspace_tabs(float width, float *used) {
    float sx = ctx->style.window.spacing.x, w[4] = { 64, 64, 64, 84 };
    float left = width * 0.5f - (w[0] + w[1] + w[2] + w[3] + 3 * sx) * 0.5f - *used;
    if (left < 0) left = 0;
    nk_layout_row_push(ctx, left);
    nk_spacing(ctx, 1);
    *used += left + sx;
    const char *names[4] = { "3D", "2D", "UI", "Script" };
    const NkWorkspace which[4] = { NK_WORKSPACE_3D, NK_WORKSPACE_2D, NK_WORKSPACE_UI, NK_WORKSPACE_SCRIPT };
    if (ScriptDocs_AnyModified()) names[3] = "Script *";
    NkWorkspace now = NkShell_Workspace();
    for (int i = 0; i < 4; i++) {
        nk_layout_row_push(ctx, w[i]);
        bool on = now == which[i];
        if (!ed.has_project) nk_spacing(ctx, 1);
        else {
            struct nk_style_selectable keep = ctx->style.selectable;
            NkTabStyle(ctx);
            bool changed = nk_select_label(ctx, names[i], NK_TEXT_CENTERED, on) != on;
            ctx->style.selectable = keep;
            if (changed) {
                if (which[i] == NK_WORKSPACE_3D) Viewport_Set2D(false);   // the 3D tab is the 3D view
                NkShell_SetWorkspace(which[i]);
            }
        }
        *used += w[i] + sx;
    }
}

// At the right end of the menu bar: errors and warnings logged while the Log panel was not
// on screen. A click shows the panel.
static void log_alert(float width, float used) {
    int errors = NkLog_Unseen(LOG_LEVEL_ERROR), warnings = NkLog_Unseen(LOG_LEVEL_WARNING);
    float w = 190, gap = width - used - w - ctx->style.window.spacing.x - 16;
    nk_layout_row_push(ctx, gap > 0 ? gap : 0);
    nk_spacing(ctx, 1);
    nk_layout_row_push(ctx, w);
    if (!errors && !warnings) { nk_spacing(ctx, 1); return; }
    char text[64];
    if (errors && warnings) snprintf(text, sizeof text, "%d error%s, %d warning%s", errors, errors == 1 ? "" : "s",
                                     warnings, warnings == 1 ? "" : "s");
    else if (errors) snprintf(text, sizeof text, "%d new error%s", errors, errors == 1 ? "" : "s");
    else snprintf(text, sizeof text, "%d new warning%s", warnings, warnings == 1 ? "" : "s");
    struct nk_style_button style = ctx->style.button;
    style.text_normal = style.text_hover = style.text_active = errors ? Pal()->red : Pal()->yellow;
    if (nk_button_label_styled(ctx, &style, text)) NkLog_Show();
}

static bool tools_item(struct nk_context *c, const char *label) { return nk_menu_item_label(c, label, NK_TEXT_LEFT); }

static void menu_bar(float width) {
    if (!nk_begin(ctx, "menubar", nk_rect(0, 0, width, MENU_H), NK_WINDOW_NO_SCROLLBAR | NK_WINDOW_BACKGROUND)) { nk_end(ctx); return; }
    nk_menubar_begin(ctx);
    int menus = Addons_MenuCount("Tools") > 0 ? 5 : 4;          // File Edit View (Tools) Help
    nk_layout_row_begin(ctx, NK_STATIC, MENU_H - 8, 6 + menus);
    for (int i = 0; i < menus; i++) nk_layout_row_push(ctx, 60);
    if (nk_menu_begin_label(ctx, "File", NK_TEXT_LEFT, nk_vec2(180, 200))) {
        nk_layout_row_dynamic(ctx, 24, 1);
        menu_action("file.save", NULL);
        menu_action("file.autosave", NULL);
        menu_action("file.export", NULL);
        menu_action("file.upgrade", NULL);
        menu_action("file.close", NULL);
        menu_action("app.quit", NULL);
        if (IsKeyPressed(KEY_ESCAPE)) nk_menu_close(ctx);     // Escape closes an open menu
        nk_menu_end(ctx);
    }
    if (nk_menu_begin_label(ctx, "Edit", NK_TEXT_LEFT, nk_vec2(260, 400))) {
        nk_layout_row_dynamic(ctx, 24, 1);
        char undo[96], redo[96];
        snprintf(undo, sizeof undo, "Undo %s", History_CanUndo() ? History_UndoLabel() : "");
        snprintf(redo, sizeof redo, "Redo %s", History_CanRedo() ? History_RedoLabel() : "");
        menu_action("edit.undo", undo);
        menu_action("edit.redo", redo);
        menu_action("play.toggle", Play_IsPlaying() || Play_InWindow() ? "Stop" : "Play");
        menu_action("play.pause", Play_IsPaused() ? "Resume" : "Pause");
        menu_action("play.step", NULL);
        for (int i = 0; i < Actions_Count(); i++) {          // macros from shortcuts.cfg
            const char *id = Actions_IdAt(i);
            if (strncmp(id, "macro.", 6) == 0) menu_action(id, NULL);
        }
        if (nk_menu_item_label(ctx, "Reload shortcuts", NK_TEXT_LEFT)) EditorActions_Reload();
        menu_action("editor.settings", "Settings...");
        if (IsKeyPressed(KEY_ESCAPE)) nk_menu_close(ctx);     // Escape closes an open menu
        nk_menu_end(ctx);
    }
    if (nk_menu_begin_label(ctx, "View", NK_TEXT_LEFT, nk_vec2(250, 350))) {
        nk_layout_row_dynamic(ctx, 24, 1);
        menu_action("view.frame_terrain", NULL);
        menu_action("log.show", NULL);
        menu_action("profiler.show", NULL);
        menu_action("log.clear", NULL);
        for (int p = 0; p < NkDock_Count(); p++) {
            bool open = NkDock_IsOpen(p);
            if (NkCheckbox(ctx, NkDock_Title(p), &open)) NkDock_SetOpen(p, open);
        }
        if (IsKeyPressed(KEY_ESCAPE)) nk_menu_close(ctx);     // Escape closes an open menu
        nk_menu_end(ctx);
    }
    if (menus == 5 && nk_menu_begin_label(ctx, "Tools", NK_TEXT_LEFT, nk_vec2(220, (float)(40 + 28 * Addons_MenuCount("Tools"))))) {
        nk_layout_row_dynamic(ctx, 24, 1);
        Addons_MenuItems(ctx, "Tools", tools_item);           // the add-ons' (addons.h)
        if (IsKeyPressed(KEY_ESCAPE)) nk_menu_close(ctx);
        nk_menu_end(ctx);
    }
    if (nk_menu_begin_label(ctx, "Help", NK_TEXT_LEFT, nk_vec2(180, 200))) {
        nk_layout_row_dynamic(ctx, 24, 1);
        if (nk_menu_item_label(ctx, "About", NK_TEXT_LEFT)) show_about = true;
        if (IsKeyPressed(KEY_ESCAPE)) nk_menu_close(ctx);     // Escape closes an open menu
        nk_menu_end(ctx);
    }
    float used = (float)menus * (60 + ctx->style.window.spacing.x);
    workspace_tabs(width, &used);
    log_alert(width, used);
    nk_layout_row_end(ctx);
    nk_menubar_end(ctx);
    nk_end(ctx);
}

// A label and a text field bound to a char array
static void field(const char *label, char *text, int size) {
    nk_layout_row_begin(ctx, NK_DYNAMIC, 26, 2);
    nk_layout_row_push(ctx, 0.3f);
    nk_label(ctx, label, NK_TEXT_LEFT);
    nk_layout_row_push(ctx, 0.7f);
    nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, text, size, nk_filter_default);
    nk_layout_row_end(ctx);
}

// The project's graphics quality levels (quality.h): saved as they are edited
static void quality_section(void) {
    static QualityLevels levels;
    static char of[PROJECT_PATH_MAX];
    static long mtime;
    static int shown = QUALITY_HIGH;
    static bool in_view, dirty;
    static const char *names[] = { "Low", "Medium", "High", "Ultra" };
    const char *path = Project_Path(&ed.project, QUALITY_FILE);
    long now = FileExists(path) ? GetFileModTime(path) : 0;
    if (strcmp(of, ed.project.root) != 0 || (now != mtime && !dirty)) {
        if (strcmp(of, ed.project.root) != 0) in_view = false;
        snprintf(of, sizeof of, "%s", ed.project.root);
        mtime = now;
        Quality_Load(&levels, path);
    }
    if (!nk_tree_push(ctx, NK_TREE_TAB, "Graphics quality", NK_MINIMIZED)) {
        if (in_view && !Play_IsPlaying()) Quality_Use(NULL);
        in_view = false;
        return;
    }
    nk_layout_row_dynamic(ctx, 26, 2);
    nk_label(ctx, "Windows starts at", NK_TEXT_LEFT);
    int32_t w = nk_combo(ctx, names, QUALITY_LEVELS, levels.windows, 24, NkDropSize(ctx, 160, 140));
    nk_label(ctx, "Linux starts at", NK_TEXT_LEFT);
    int32_t l = nk_combo(ctx, names, QUALITY_LEVELS, levels.linux_, 24, NkDropSize(ctx, 160, 140));
    dirty |= w != levels.windows || l != levels.linux_;
    levels.windows = w; levels.linux_ = l;
    nk_layout_row_dynamic(ctx, 26, QUALITY_LEVELS);
    for (int i = 0; i < QUALITY_LEVELS; i++) if (nk_option_label(ctx, names[i], shown == i)) shown = i;
    nk_layout_row_dynamic(ctx, 26, 1);
    bool was = in_view;
    NkCheckbox(ctx, "Show this level in the view", &in_view);
    if (!Play_IsPlaying()) {                               // (a game that plays has the player's choice)
        if (in_view) Quality_Use(&levels.level[shown]);
        else if (was) Quality_Use(NULL);
    }
    if (NkInspector_Fields(ctx, &GraphicsQualityType, &levels.level[shown])) dirty = true;
    nk_layout_row_dynamic(ctx, 26, 1);
    if (nk_button_label(ctx, "Back to the engine's levels")) {
        QualityLevels d;
        Quality_Defaults(&d);
        for (int i = 0; i < QUALITY_LEVELS; i++) levels.level[i] = d.level[i];
        dirty = true;
    }
    if (dirty && !ctx->input.mouse.buttons[NK_BUTTON_LEFT].down) {          // a drag ends: write it once
        MakeDirectory(Project_Path(&ed.project, "assets"));
        if (Quality_Save(&levels, path)) mtime = GetFileModTime(path);
        dirty = false;
    }
    nk_tree_pop(ctx);
}

static void project_panel(struct nk_context *c, void *user) {
    (void)c; (void)user;
    if (!ed.has_project) { nk_layout_row_dynamic(ctx, 22, 1); nk_label(ctx, "No project open.", NK_TEXT_LEFT); return; }
    char name[sizeof ed.project.name], version[sizeof ed.project.version];
    memcpy(name, ed.project.name, sizeof name);
    memcpy(version, ed.project.version, sizeof version);
    field("Name", ed.project.name, (int)sizeof ed.project.name);
    field("Version", ed.project.version, (int)sizeof ed.project.version);
    if (strcmp(name, ed.project.name) != 0 || strcmp(version, ed.project.version) != 0) Editor_MarkDirty();
    nk_layout_row_dynamic(ctx, 22, 1);
    nk_label(ctx, "Folder", NK_TEXT_LEFT);
    nk_label_colored(ctx, ed.project.root, NK_TEXT_LEFT, Pal()->overlay1);
    nk_label(ctx, "Terrain", NK_TEXT_LEFT);
    const char *terrain = ed.project.main_terrain[0] ? ed.project.main_terrain : (ed.world ? Scene_TerrainPath(ed.world, NULL) : "");
    nk_label_colored(ctx, terrain[0] ? terrain : "(none)", NK_TEXT_LEFT, Pal()->overlay1);
    nk_layout_row_dynamic(ctx, 28, 1);
    if (nk_button_label(ctx, ed.dirty ? "Save project (Ctrl+S)" : "Saved") && ed.dirty) Editor_Save();
    quality_section();
}

static void about(float width) {
    if (!show_about) return;
    if (nk_begin(ctx, "About", nk_rect(width / 2 - 200, 120, 400, 170), NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_CLOSABLE | NK_WINDOW_MOVABLE)) {
        nk_layout_row_dynamic(ctx, 22, 1);
        nk_label(ctx, EDITOR_TITLE, NK_TEXT_LEFT);
        nk_label(ctx, "Engine " EB_VERSION_STRING, NK_TEXT_LEFT);
        nk_label(ctx, "UI: Nuklear on sokol_gfx", NK_TEXT_LEFT);
        nk_label(ctx, "Log and crash reports:", NK_TEXT_LEFT);
        nk_label_colored(ctx, Crash_Folder() ? Crash_Folder() : "(none)", NK_TEXT_LEFT, Pal()->overlay1);
    } else {
        show_about = false;
    }
    nk_end(ctx);
}

// A panel id as a whole word of a layout line
static bool in_layout(const char *line, const char *id) {
    size_t n = strlen(id);
    for (const char *at = line; (at = strstr(at, id)); at += n) {
        bool before = at == line || strchr("(,|*", at[-1]);
        bool after = !at[n] || strchr("|,)", at[n]);
        if (before && after) return true;
    }
    return false;
}

// SetLayout puts every panel the line leaves out into the first stack. These specialised panels
// are meant to stay closed instead, so a layout without them (a new default, a layout saved
// before they existed, or one where the user closed them) opens without them. One that the
// layout does list stays where the user put it. Add-on panels are the same.
static void close_unlisted(const char *line) {
    static const char *const rare[] = { "voxel_tools", "world_cells", "terrain_tools", "terrain", "tile_tools", "profiler", "graph", "addons", "sheet", "tilemap", "timeline" };
    for (size_t i = 0; i < sizeof rare / sizeof *rare; i++)
        if (!in_layout(line, rare[i])) NkDock_SetOpen(NkDock_Find(rare[i]), false);
    for (int p = 0; p < NkDock_Count(); p++) {           // add-on panels: opened by their add-on
        const char *id = NkDock_Id(p);
        if (strcmp(id, "scene") && strcmp(id, "files") && strcmp(id, "viewport") && strcmp(id, "inspector") &&
            strcmp(id, "project") && strcmp(id, "game") && strcmp(id, "log") && !in_layout(line, id))
            NkDock_SetOpen(p, false);
    }
}

// Layouts saved before version 2 have the specialised panels (and the add-ons' panels) piled
// into the Scene stack, which was the old default. Take them out of that stack once, so they
// start closed (View menu). Panels the user put anywhere else stay where they are.
static void migrate_layout(char *line, size_t size) {
    static const char *const piled[] = { "terrain_tools", "tile_tools", "profiler", "graph", "addons", "sheet", "tilemap", "mesh_tool" };
    const char *at = NULL;
    for (const char *p = line; (p = strstr(p, "scene")); p += 5)
        if ((p == line || strchr("(,|*", p[-1])) && (!p[5] || strchr("|,)", p[5]))) { at = p; break; }
    if (!at) return;
    const char *a = at, *b = at;
    while (a > line && !strchr("(,", a[-1])) a--;
    while (*b && !strchr(",)", *b)) b++;
    char kept[CONFIG_VALUE_MAX]; kept[0] = 0;
    const char *t = a;
    while (t < b) {
        const char *e = t;
        while (e < b && *e != '|') e++;
        char id[64]; size_t n = (size_t)(e - t);
        if (n >= sizeof id) n = sizeof id - 1;
        memcpy(id, t, n); id[n] = 0;
        const char *name = id + (id[0] == '*');
        bool drop = false;
        for (size_t i = 0; i < sizeof piled / sizeof *piled; i++)
            if (!strncmp(name, piled[i], strlen(piled[i])) && (!name[strlen(piled[i])] || name[strlen(piled[i])] == '.')) drop = true;
        if (!drop) {
            if (kept[0]) strncat(kept, "|", sizeof kept - strlen(kept) - 1);
            strncat(kept, id, sizeof kept - strlen(kept) - 1);
        }
        t = e < b ? e + 1 : e;
    }
    char out[CONFIG_VALUE_MAX];
    size_t used = 0, head = (size_t)(a - line), klen = strlen(kept), tail = strlen(b);
    if (head > sizeof out - 1) head = sizeof out - 1;
    memcpy(out, line, head); used = head;
    if (klen > sizeof out - 1 - used) klen = sizeof out - 1 - used;
    memcpy(out + used, kept, klen); used += klen;
    if (tail > sizeof out - 1 - used) tail = sizeof out - 1 - used;
    memcpy(out + used, b, tail); used += tail;
    out[used] = 0;
    snprintf(line, size, "%s", out);
}

static void add_panels(const Config *settings) {
    NkDock_Add("scene", "Scene", NkScene_Panel, NULL);
    NkDock_Add("files", "Files", NkFiles_Panel, NULL);
    NkDock_SetNoScroll(NkDock_Add("viewport", "Viewport", NkViewport_Panel, NULL), true);   // or the script editor
    NkDock_Add("inspector", "Inspector", NkInspector_Panel, NULL);
    NkDock_Add("terrain_tools", "Terrain Tools", NkTerrainTools_Panel, NULL);
    NkDock_Add("terrain", "Terrain", NkTerrain_Panel, NULL);
    NkDock_Add("tile_tools", "Tile Tools", NkTileTools_Panel, NULL);
    NkDock_Add("voxel_tools", "Voxel Tools", NkVoxelTools_Panel, NULL);
    NkDock_Add("world_cells", "World Cells", NkCells_Panel, NULL);
    NkDock_Add("project", "Project", project_panel, NULL);
    NkDock_Add("game", "Game", NkGame_Panel, NULL);
    NkDock_Add("profiler", "Profiler", NkProfiler_Panel, NULL);
    NkDock_SetNoScroll(NkDock_Add("graph", "Graph", NkGraph_Panel, NULL), true);   // visual scripts, animation graphs
    NkDock_Add("addons", "Add-ons", NkAddons_Panel, NULL);
    NkDock_Add("sheet", "Sprite Sheet", NkSheet_Panel, NULL);
    NkDock_Add("tilemap", "Tile Map", NkTileMap_Panel, NULL);
    NkDock_SetNoScroll(NkDock_Add("timeline", "Timeline", NkTimeline_Panel, NULL), true);   // cutscenes, camera moves, timed events
    Addons_AddPanels();                                   // the add-ons' own (addons.h)
    NkDock_Add("log", "Log", NkLog_Panel, NULL);
    NkDock_SetDefault(DEFAULT_LAYOUT);
    NkDock_SetResetHook(close_unlisted);
    char saved[CONFIG_VALUE_MAX];
    snprintf(saved, sizeof saved, "%s", Config_Get(settings, LAYOUT_KEY, DEFAULT_LAYOUT));
    if (Config_GetInt(settings, LAYOUT_VER_KEY, 1, 1, 1000) < LAYOUT_VERSION) migrate_layout(saved, sizeof saved);
    if (!NkDock_SetLayout(saved)) { NkDock_SetLayout(DEFAULT_LAYOUT); snprintf(saved, sizeof saved, "%s", DEFAULT_LAYOUT); }
    close_unlisted(saved);
}

// "Save changes before closing?" over everything
static NkSaveAnswer save_question(float w, float h) {
    NkSaveAnswer answer = NK_SAVE_NONE;
    struct nk_rect r = nk_rect(w / 2 - 230, h / 2 - 80, 460, 150);
    if (nk_begin(ctx, "Unsaved changes", r, NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_NO_SCROLLBAR)) {
        nk_layout_row_dynamic(ctx, 24, 1);
        nk_label(ctx, "Save changes before closing?", NK_TEXT_LEFT);
        nk_label_colored(ctx, "Unsaved changes will be lost otherwise.", NK_TEXT_LEFT, Pal()->overlay1);
        nk_layout_row_dynamic(ctx, 30, 3);
        if (nk_button_label(ctx, "Save")) answer = NK_SAVE_YES;
        if (nk_button_label(ctx, "Don't save")) answer = NK_SAVE_NO;
        if (nk_button_label(ctx, "Cancel") || IsKeyPressed(KEY_ESCAPE)) answer = NK_SAVE_CANCEL;
    }
    nk_end(ctx);
    nk_window_set_focus(ctx, "Unsaved changes");     // on top, and the only thing taking clicks
    return answer;
}

// "Recover unsaved changes?" when a project opens with an autosave left by a crash
static void recover_question(float w, float h) {
    char when[64];
    if (!AutosaveEdit_Offered(when, sizeof when)) return;
    struct nk_rect r = nk_rect(w / 2 - 250, h / 2 - 90, 500, 170);
    if (nk_begin(ctx, "Recover unsaved changes", r, NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_NO_SCROLLBAR)) {
        char line[128];
        nk_layout_row_dynamic(ctx, 24, 1);
        snprintf(line, sizeof line, "There are unsaved changes from %s.", when);
        nk_label(ctx, line, NK_TEXT_LEFT);
        nk_label_colored(ctx, "The editor did not close properly. Recover them?", NK_TEXT_LEFT, Pal()->overlay1);
        nk_label_colored(ctx, "Discard deletes them; the saved project stays as it is.", NK_TEXT_LEFT, Pal()->overlay1);
        nk_layout_row_dynamic(ctx, 30, 2);
        bool recover = nk_button_label(ctx, "Recover"), discard = nk_button_label(ctx, "Discard");
        if (recover) AutosaveEdit_Recover();
        else if (discard) AutosaveEdit_Discard();
    }
    nk_end(ctx);
    nk_window_set_focus(ctx, "Recover unsaved changes");
}

bool Editor_TextEditing(void) { return NkShell_TextEditing(); }

bool NkShell_TextEditing(void) {
    if (!ctx) return false;
    for (struct nk_window *win = ctx->begin; win; win = win->next)
        if (win->edit.active) return true;
    return false;
}

unsigned NkShell_FrameNumber(void) { return frame_number; }

struct nk_vec2 NkDropSize(struct nk_context *c, float w, float h) {
    struct nk_rect at = nk_widget_bounds(c), win = nk_window_get_bounds(c);
    float room = win.y + win.h - (at.y + at.h) - 6;
    if (room < 80) room = 80;
    return nk_vec2(w, h < room ? h : room);
}

// Nuklear focuses a window on a left click only, and a right-click menu opens only in the
// focused window: a right click focuses the window under the mouse first
static void focus_on_right_click(void) {
    const struct nk_input *in = &ctx->input;
    if (!in->mouse.buttons[NK_BUTTON_RIGHT].clicked || !in->mouse.buttons[NK_BUTTON_RIGHT].down) return;
    for (struct nk_window *w = ctx->begin; w; w = w->next)            // over an open menu: leave it
        if (w->popup.win && w->popup.active && nk_input_is_mouse_hovering_rect(in, w->popup.win->bounds)) return;
    for (struct nk_window *w = ctx->end; w; w = w->prev) {
        if (w->flags & (NK_WINDOW_HIDDEN | NK_WINDOW_CLOSED | NK_WINDOW_MINIMIZED)) continue;
        if (!nk_input_is_mouse_hovering_rect(in, w->bounds)) continue;
        if (w != ctx->active && !(w->flags & NK_WINDOW_BACKGROUND)) nk_window_set_focus(ctx, w->name_string);
        return;
    }
}

// Nuklear only activates a window (and clears its read-only flag) when it is not already on
// top. When a window over it goes away while the menu bar holds the focus (the folder picker
// closed by a click), the window left on top stays read-only for good: its buttons never react
static void unlock_top_window(void) {
    struct nk_window *top = ctx->end;
    if (top && !(top->flags & (NK_WINDOW_BACKGROUND | NK_WINDOW_HIDDEN | NK_WINDOW_CLOSED)))
        top->flags &= ~(nk_flags)NK_WINDOW_ROM;
}

// A text field keeps the keyboard only while its window is the active one: Nuklear stops
// giving an inactive window input, so a field there would stay "editing" (with its caret,
// and holding back the shortcuts) until the window is clicked again
static void drop_stale_fields(void) {
    for (struct nk_window *w = ctx->begin; w; w = w->next)
        if (w != ctx->active) w->edit.active = nk_false;
}

// The panels drawn after the menu bar would also take a click meant for its open menu (the
// menu is the bar's popup, and the bar sits below them): over the menu, hide the mouse from them
static bool over_menu(void) {
    struct nk_window *bar = nk_window_find(ctx, "menubar");
    return bar && bar->popup.win && bar->popup.active && nk_input_is_mouse_hovering_rect(&ctx->input, bar->popup.win->bounds);
}

NkSaveAnswer NkShell_Frame(bool ask_save) {
    apply_prefs();
    static bool was_playing;                        // Play shows the game: the 3D view
    if (Play_IsPlaying() && !was_playing && workspace != NK_WORKSPACE_3D) NkShell_SetWorkspace(NK_WORKSPACE_3D);
    was_playing = Play_IsPlaying();
    float w = sapp_widthf() / scale, h = sapp_heightf() / scale;
    frame_number++;
    ctx = snk_new_frame();
    unlock_top_window();
    drop_stale_fields();
    focus_on_right_click();
    struct nk_window *keep = ctx->active;
    bool hide_mouse = over_menu();
    menu_bar(w);
    struct nk_mouse mouse = ctx->input.mouse;
    if (hide_mouse) {
        ctx->input.mouse.pos = nk_vec2(-100000, -100000);
        for (int b = 0; b < NK_BUTTON_MAX; b++) { ctx->input.mouse.buttons[b].down = nk_false; ctx->input.mouse.buttons[b].clicked = 0; }
        ctx->input.mouse.scroll_delta = nk_vec2(0, 0);
    }
    // The menu bar (a background window) takes the focus on any frame; give it back unless
    // the bar was clicked or has a menu open, so panels keep their right-click menus
    struct nk_window *bar = ctx->active;
    // (a click elsewhere, say on a right-click menu reaching past its panel, keeps it too)
    if (keep && bar != keep && bar && strcmp(bar->name_string, "menubar") == 0 && !(bar->popup.win && bar->popup.active) &&
        !(ctx->input.mouse.buttons[NK_BUTTON_LEFT].clicked && nk_input_is_mouse_hovering_rect(&ctx->input, bar->bounds)))
        ctx->active = keep;
    if (ed.has_project) { NkDock_Frame(ctx, 0, MENU_H, w, h - MENU_H - STATUS_H); status_bar(w, h); }
    else NkStart_Frame(ctx, 0, MENU_H, w, h - MENU_H);
    NkLog_Window(ctx, 0, MENU_H, w, h - MENU_H);
    about(w);
    if (ed.has_project) NkViewport_Menu(ctx);
    if (ed.has_project) NkScript_Window(ctx, w, h);
    NkSettings_Window(ctx, w, h);
    NkSaveAnswer answer = ask_save ? save_question(w, h) : NK_SAVE_NONE;
    if (!ask_save && ed.has_project) recover_question(w, h);
    if (!ask_save && ed.has_project) NkAddons_TrustPrompt(ctx, w, h);
    if (hide_mouse) ctx->input.mouse = mouse;
    if (Render_Target().id) Render_SetTarget((RenderImage){ 0 });
    Render_BeginNative();                           // the screen's pass, for sokol_nuklear
    snk_render(sapp_width(), sapp_height());
    // sokol_nuklear leaves its viewport (scaled by the DPI factor) and clip set; raylib's
    // draws after it (the dragged file's name) need the plain screen again
    sg_apply_viewport(0, 0, sapp_width(), sapp_height(), true);
    sg_apply_scissor_rect(0, 0, sapp_width(), sapp_height(), true);
    if (ed.has_project) NkFiles_DragFrame();        // (raylib draws: on top of the UI)
    return answer;
}

void NkShell_Shutdown(Config *settings) {
    if (!ctx) return;
    char layout[CONFIG_VALUE_MAX];
    NkDock_Layout(layout, sizeof layout);
    if (layout[0]) Config_Set(settings, LAYOUT_KEY, layout);
    Config_SetInt(settings, LAYOUT_VER_KEY, LAYOUT_VERSION);
    NkViewport_Shutdown();
    Thumbs_Clear();
    MaterialPreview_Clear();
    free_font();
    font_px = 0;
    snk_shutdown();
    ctx = NULL;
}
