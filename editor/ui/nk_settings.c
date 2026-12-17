// The Settings window (Edit > Settings): the editor's own preferences (prefs.h). Changes
// show at once; editor.cfg is written when the window closes.
#include "ui/nk_panels.h"
#include "app/prefs.h"
#include "app/editor.h"
#include "app/external_editor.h"
#include "ui/nk_config.h"
#include <stdio.h>
#include <string.h>

static bool open_now, was_open;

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
    EditorPrefs *p = Prefs();
    float ww = 470, wh = 470;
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
        nk_checkbox_label(ctx, "", &p->invert_y);
        nk_layout_row_end(ctx);

        heading(ctx, "Files");
        row_label(ctx, "Autosave every (s, 0 = off)");
        nk_property_int(ctx, "#", 0, &p->autosave_seconds, 3600, 10, 1);
        nk_layout_row_end(ctx);
        row_label(ctx, "Script editor");
        nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, p->script_editor, (int)sizeof p->script_editor, nk_filter_default);
        nk_layout_row_end(ctx);
        nk_layout_row_dynamic(ctx, 20, 1);
        nk_label_colored(ctx, "Empty: the built-in editor. system: the system's program. Or e.g. code -g {file}:{line}", NK_TEXT_LEFT, nk_rgb(140, 140, 140));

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
