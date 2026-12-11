// The start screen on Nuklear, shown while no project is open: open a project folder,
// a recent one, or create one; and the folder picker (folder_picker.c) for Browse.
#include "nk_panels.h"
#include "editor.h"
#include "folder_picker.h"
#include "project_template.h"
#include "nk_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROW 28
#define SHOWN_RECENT 5

static char open_path[PROJECT_PATH_MAX], new_path[PROJECT_PATH_MAX], new_name[PROJECT_NAME_MAX] = "My Game";
static bool filled;
static int  c_code = -1;           // the "C game code" box (-1: not set yet)

static const struct nk_color dim = { 150, 150, 150, 255 };

static void heading(struct nk_context *ctx, const char *text) {
    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_label_colored(ctx, text, NK_TEXT_LEFT, nk_rgb(120, 170, 240));
}

// Label | text field | buttons, the field taking what the others leave
static nk_flags field_row(struct nk_context *ctx, const char *label, char *text, int size, int buttons) {
    nk_layout_row_template_begin(ctx, ROW);
    if (label) nk_layout_row_template_push_static(ctx, 80);
    nk_layout_row_template_push_dynamic(ctx);
    for (int i = 0; i < buttons; i++) nk_layout_row_template_push_static(ctx, 100);
    nk_layout_row_template_end(ctx);
    if (label) nk_label(ctx, label, NK_TEXT_LEFT);
    return nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER, text, size, nk_filter_default);
}

static void picker(struct nk_context *ctx, float w, float h) {
    if (!FolderPicker_IsOpen()) return;
    float W = 640, H = 480;
    if (nk_begin_titled(ctx, "picker", FolderPicker_Title(), nk_rect((w - W) / 2, (h - H) / 2, W, H),
                        NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_NO_SCROLLBAR)) {
        nk_layout_row_template_begin(ctx, ROW);
        nk_layout_row_template_push_static(ctx, 60);
        nk_layout_row_template_push_static(ctx, 70);
        nk_layout_row_template_push_dynamic(ctx);
        nk_layout_row_template_end(ctx);
        if (nk_button_label(ctx, "Up")) FolderPicker_Up();
        if (nk_button_label(ctx, "Home")) FolderPicker_Home();
        nk_label(ctx, FolderPicker_Current(), NK_TEXT_LEFT);

        nk_layout_row_dynamic(ctx, H - 2 * ROW - 64, 1);
        int enter = -1;
        if (nk_group_begin(ctx, "folders", NK_WINDOW_BORDER)) {
            nk_layout_row_dynamic(ctx, ROW - 4, 1);
            nk_style_push_flags(ctx, &ctx->style.button.text_alignment, NK_TEXT_LEFT);
            int n = FolderPicker_Count();
            for (int i = 0; i < n; i++) {
                char label[300];
                snprintf(label, sizeof label, "%s%s", FolderPicker_Name(i), FolderPicker_IsProject(i) ? "   (project)" : "");
                if (nk_button_label(ctx, label)) enter = i;      // a click opens the folder
            }
            if (!n) nk_label_colored(ctx, "(no folders here)", NK_TEXT_LEFT, dim);
            nk_style_pop_flags(ctx);
            nk_group_end(ctx);
        }
        if (enter >= 0) FolderPicker_Enter(enter);
        nk_layout_row_template_begin(ctx, ROW);
        nk_layout_row_template_push_dynamic(ctx);
        nk_layout_row_template_push_static(ctx, 150);
        nk_layout_row_template_push_static(ctx, 100);
        nk_layout_row_template_end(ctx);
        nk_spacer(ctx);
        if (nk_button_label(ctx, "Select this folder")) FolderPicker_Close(true);
        if (nk_button_label(ctx, "Cancel") || IsKeyPressed(KEY_ESCAPE)) FolderPicker_Close(false);
    }
    nk_end(ctx);
    if (FolderPicker_IsOpen()) nk_window_set_focus(ctx, "picker");   // on top while open
}

void NkStart_Frame(struct nk_context *ctx, float x, float y, float w, float h) {
    if (!filled) {                                     // the last project, ready to open again
        snprintf(open_path, sizeof open_path, "%s", Editor_Recent(0));
        const char *home = getenv("USERPROFILE");          // new projects go in Documents
        if (!home) home = getenv("HOME");
        if (home) {
            snprintf(new_path, sizeof new_path, "%s/Documents", home);
            if (!DirectoryExists(new_path)) snprintf(new_path, sizeof new_path, "%s", home);
        }
        filled = true;
    }
    float W = 760, H = 410;
    struct nk_rect r = nk_rect(x + (w - W) / 2, y + (h - H) / 2, W, H);
    nk_flags flags = NK_WINDOW_BORDER | NK_WINDOW_NO_SCROLLBAR | (FolderPicker_IsOpen() ? NK_WINDOW_NO_INPUT : 0);
    if (nk_begin(ctx, "start", r, flags)) {
        nk_window_set_bounds(ctx, "start", r);
        nk_layout_row_dynamic(ctx, 36, 1);
        nk_label_colored(ctx, EDITOR_TITLE, NK_TEXT_LEFT, nk_rgb(120, 170, 240));

        heading(ctx, "Open a project folder");
        bool go = field_row(ctx, NULL, open_path, sizeof open_path, 2) & NK_EDIT_COMMITED;
        if (nk_button_label(ctx, "Browse...")) FolderPicker_Open("Open a project folder", open_path, sizeof open_path);
        if (nk_button_label(ctx, "Open") || go) Editor_OpenProject(open_path);

        heading(ctx, "Recent");
        nk_layout_row_dynamic(ctx, ROW, 1);
        int shown = 0;
        for (int i = 0; shown < SHOWN_RECENT && Editor_Recent(i)[0]; i++, shown++) {
            char copy[PROJECT_PATH_MAX];
            snprintf(copy, sizeof copy, "%s", Editor_Recent(i));     // opening rewrites the list
            // The folder's name first: a long path would hide it at the end
            const char *name = copy + strlen(copy);
            while (name > copy && (name[-1] == '/' || name[-1] == '\\')) name--;
            size_t name_end = (size_t)(name - copy);
            while (name > copy && name[-1] != '/' && name[-1] != '\\') name--;
            char label[PROJECT_PATH_MAX + 80];
            snprintf(label, sizeof label, "%.*s   %s", (int)(copy + name_end - name), name, copy);
            if (nk_widget_is_hovered(ctx)) nk_tooltip(ctx, copy);
            if (nk_button_label(ctx, label)) { Editor_OpenProject(copy); break; }
        }
        if (!shown) nk_label_colored(ctx, "No recent projects", NK_TEXT_LEFT, dim);

        heading(ctx, "New project");
        field_row(ctx, "Location", new_path, sizeof new_path, 1);
        if (nk_button_label(ctx, "Browse...")) FolderPicker_Open("Where the new project goes", new_path, sizeof new_path);
        field_row(ctx, "Name", new_name, sizeof new_name, 1);
        char folder[PROJECT_PATH_MAX + PROJECT_NAME_MAX + 2];
        Editor_NewProjectFolder(new_path, new_name, folder, sizeof folder);
        bool create = nk_button_label(ctx, "Create") && folder[0];
        // C game code needs the engine's source folder (and CMake and a C compiler); without
        // it, the project runs on the built-in game and Lua scripts
        bool can_code = ProjectTemplate_CanWriteCode();
        if (c_code < 0) c_code = can_code;
        if (!can_code) c_code = 0;
        nk_layout_row_dynamic(ctx, ROW, 1);
        if (can_code) {
            nk_bool on = c_code != 0;
            nk_checkbox_label(ctx, "C game code (needs CMake and a C compiler)", &on);
            c_code = on;
        }
        char hint[PROJECT_PATH_MAX + PROJECT_NAME_MAX + 64];
        snprintf(hint, sizeof hint, !folder[0] ? "Pick a location and a name"
                 : c_code ? "Makes %s, with starter game code and a camera"
                 : "Makes %s, with a player, a camera and a sample Lua script", folder);
        nk_label_colored(ctx, hint, NK_TEXT_LEFT, dim);
        if (create) Editor_CreateProject(folder, new_name, c_code != 0);
    }
    nk_end(ctx);
    picker(ctx, x + w, y + h);
}
