// The Settings window (Edit > Settings): the editor's own preferences (prefs.h). Changes
// show at once; editor.cfg is written when the window closes.
#include "ui/nk_panels.h"
#include "app/prefs.h"
#include "app/editor.h"
#include "app/external_editor.h"
#include "app/toolchains.h"
#include "app/project_template.h"
#include "ui/nk_config.h"
#include "rlcompat.h"
#include <stdio.h>
#include <string.h>

static bool open_now, was_open;
static ToolStatus tools[TOOL_COUNT];                 // looked up when the window opens and on Check again

static void check_tools(void) {
    Toolchains_UseInstalled();
    for (int i = 0; i < TOOL_COUNT; i++) tools[i] = Toolchains_Status((Tool)i);
}

void NkSettings_Show(void) { open_now = true; }

static void row_label(struct nk_context *ctx, const char *label) {
    nk_layout_row_begin(ctx, NK_DYNAMIC, 26, 2);
    nk_layout_row_push(ctx, 0.4f);
    nk_label(ctx, label, NK_TEXT_LEFT);
    nk_layout_row_push(ctx, 0.6f);
}

static void heading(struct nk_context *ctx, const char *text) {
    nk_layout_row_dynamic(ctx, 26, 1);
    nk_label_colored(ctx, text, NK_TEXT_LEFT, ctx->style.slider.cursor_active.data.color);
}

static void build_tools(struct nk_context *ctx) {
    heading(ctx, "Build tools (for C++ and Rust scripts, and games with their own C code)");
    for (int i = 0; i < TOOL_COUNT; i++) {
        row_label(ctx, Toolchains_Name((Tool)i));
        nk_label(ctx, !tools[i].found ? "not found" : tools[i].ours ? "installed by EndBullet" : tools[i].path, NK_TEXT_LEFT);
        nk_layout_row_end(ctx);
    }
    if (Toolchains_CanDownload()) {
        nk_layout_row_dynamic(ctx, 30, 3);
        if (nk_button_label(ctx, "Get CMake + compiler")) Toolchains_Download(TOOL_COMPILER);
        if (nk_button_label(ctx, "Get Rust")) Toolchains_Download(TOOL_RUST);
        if (nk_button_label(ctx, "Check again")) check_tools();
    } else {
        nk_layout_row_dynamic(ctx, 30, 2);
        if (nk_button_label(ctx, "Copy install command")) SetClipboardText(Toolchains_InstallCommand());
        if (nk_button_label(ctx, "Check again")) check_tools();
    }
    nk_layout_row_dynamic(ctx, 30, 2);
    nk_label(ctx, ProjectTemplate_CanWriteCode() ? "Engine source (for C game code): installed" : "Engine source (for C game code): not installed", NK_TEXT_LEFT);
    if (!ProjectTemplate_CanWriteCode()) {
        if (Toolchains_CanDownloadSource()) { if (nk_button_label(ctx, "Get the engine source")) Toolchains_DownloadSource(ProjectTemplate_SourceDownloadFolder()); }
        else if (nk_button_label(ctx, "Copy the steps")) SetClipboardText(ProjectTemplate_SourceHelp());
    } else nk_spacing(ctx, 1);
    nk_layout_row_dynamic(ctx, 20, 1);
    nk_label_colored(ctx, Toolchains_CanDownload() ? "A download runs in its own window."
                                                   : Toolchains_InstallCommand(), NK_TEXT_LEFT, nk_rgb(140, 140, 140));
}

static void apply(void) {
    EditorPrefs *p = Prefs();
    AutosaveEdit_SetInterval(p->autosave_seconds);
    ExternalEditor_SetCommand(p->script_editor);
    Editor_SaveSettings();
}

void NkSettings_Window(struct nk_context *ctx, float w, float h) {
    if (!open_now) {
        if (was_open) { was_open = false; apply(); }
        return;
    }
    bool first = !was_open;
    was_open = true;
    if (first) check_tools();
    EditorPrefs *p = Prefs();
    float ww = 470, wh = 520;
    if (nk_begin(ctx, "Settings", nk_rect(w / 2 - ww / 2, h / 2 - wh / 2, ww, wh),
                 NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_CLOSABLE | NK_WINDOW_MOVABLE | NK_WINDOW_SCALABLE)) {
        heading(ctx, "Interface");
        row_label(ctx, "UI scale (%)");
        nk_property_int(ctx, "#", 75, &p->ui_scale, 200, 5, 1);
        nk_layout_row_end(ctx);
        row_label(ctx, "Font size (px)");
        nk_property_int(ctx, "#", 11, &p->font_px, 22, 1, 0.2f);
        nk_layout_row_end(ctx);
        row_label(ctx, "Theme");
        static const char *names[THEME_COUNT] = { "Dark", "Darker", "Light" };
        int theme = (int)p->theme;
        nk_combobox(ctx, names, THEME_COUNT, &theme, 24, nk_vec2(200, 120));
        p->theme = (EditorTheme)theme;
        nk_layout_row_end(ctx);

        heading(ctx, "Viewport camera");
        row_label(ctx, "Look speed");
        nk_property_float(ctx, "#", 0.1f, &p->look_speed, 5.0f, 0.1f, 0.01f);
        nk_layout_row_end(ctx);
        row_label(ctx, "Fly speed (m/s)");
        nk_property_float(ctx, "#", 2.0f, &p->fly_speed, 600.0f, 1.0f, 0.5f);
        nk_layout_row_end(ctx);
        row_label(ctx, "Invert mouse Y");
        NkCheckbox(ctx, "", &p->invert_y);
        nk_layout_row_end(ctx);

        heading(ctx, "Graphics");
        row_label(ctx, "Use the dedicated GPU");
        NkCheckbox(ctx, "", &p->dedicated_gpu);
        nk_layout_row_end(ctx);
        nk_layout_row_dynamic(ctx, 20, 1);
        char gpu[300];
        snprintf(gpu, sizeof gpu, "Running on: %s. A change applies after a restart.", RLC_GpuName()[0] ? RLC_GpuName() : "unknown");
        nk_label_colored(ctx, gpu, NK_TEXT_LEFT, nk_rgb(140, 140, 140));

        heading(ctx, "Files");
        row_label(ctx, "Autosave every (s, 0 = off)");
        nk_property_int(ctx, "#", 0, &p->autosave_seconds, 3600, 10, 1);
        nk_layout_row_end(ctx);
        row_label(ctx, "Script editor");
        nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, p->script_editor, (int)sizeof p->script_editor, nk_filter_default);
        nk_layout_row_end(ctx);
        nk_layout_row_dynamic(ctx, 20, 1);
        nk_label_colored(ctx, "Empty: the built-in editor. system: the system's program. Or e.g. code -g {file}:{line}", NK_TEXT_LEFT, nk_rgb(140, 140, 140));

        build_tools(ctx);

        nk_layout_row_dynamic(ctx, 30, 2);
        if (nk_button_label(ctx, "Defaults")) {
            char keep[sizeof p->script_editor];
            memcpy(keep, p->script_editor, sizeof keep);
            Prefs_Defaults(p);
            memcpy(p->script_editor, keep, sizeof keep);
        }
        if (nk_button_label(ctx, "Close")) open_now = false;
    } else {
        open_now = false;
    }
    nk_end(ctx);
    if (first) nk_window_set_focus(ctx, "Settings");
}
