// "This project needs plugins": shown when a project is opened and has scripts or code whose plugin (JavaScript, Python, the
// engine's source for C code) is not installed, so an older project does not just stop working after an update. It offers the
// Plugin Store, or a package file downloaded by hand (an offline computer), or "Not now".
#include "ui/nk_panels.h"
#include "ui/nk_config.h"
#include "app/editor.h"
#include "app/store_window.h"
#include "app/project_template.h"
#include "engine/pluginstore.h"
#include "raylib.h"
#include <stdio.h>
#include <string.h>

static char shown_for[PROJECT_PATH_MAX];       // the project the answer below is for
static bool dismissed, from_file;
static char missing[4][48];
static int  missing_count, seen_changes = -1;
static char file_path[600];
static double checked_at;

static const char *label_of(const char *id) {
    return strcmp(id, "javascript") == 0 ? "JavaScript scripts (.js)" : strcmp(id, "python") == 0 ? "Python scripts (.py)" : "C game code (needs the engine's source)";
}

static void rescan(void) {
    missing_count = PluginStore_Missing(&ed.project, missing, 3);
    if (!ProjectTemplate_CanWriteCode() && missing_count < 3 && Project_GetString(&ed.project, "game_source", "")[0] &&
        strcmp(Project_GetString(&ed.project, "game_module", "builtin"), "builtin") != 0)
        snprintf(missing[missing_count++], 48, "engine-source");
    seen_changes = PluginStore_Changes();
    checked_at = GetTime();
}

void NkPluginPrompt_Window(struct nk_context *ctx, float w, float h) {
    if (!ed.has_project) { shown_for[0] = 0; return; }
    if (strcmp(shown_for, ed.project.root) != 0) {
        snprintf(shown_for, sizeof shown_for, "%s", ed.project.root);
        dismissed = from_file = false;
        file_path[0] = 0;
        rescan();
    }
    if (PluginStore_Changes() != seen_changes || GetTime() - checked_at > 5.0) rescan();      // an install in the store window
    if (dismissed || missing_count == 0) return;
    float W = 560, H = from_file ? 330.0f : 150.0f + 26.0f * (float)missing_count + 40;
    if (nk_begin(ctx, "Plugins this project needs", nk_rect((w - W) / 2, h / 2 - H / 2, W, H), NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_NO_SCROLLBAR)) {
        nk_layout_row_dynamic(ctx, 24, 1);
        nk_label(ctx, "This project uses something that is not installed:", NK_TEXT_LEFT);
        for (int i = 0; i < missing_count; i++) {
            char line[160];
            snprintf(line, sizeof line, "  %s", label_of(missing[i]));
            nk_label_colored(ctx, line, NK_TEXT_LEFT, nk_rgb(240, 200, 100));
        }
        nk_label_colored(ctx, "Plugins are installed once and work offline after that.", NK_TEXT_LEFT, nk_rgb(150, 150, 150));
        nk_layout_row_dynamic(ctx, 32, 3);
        if (nk_button_label(ctx, "Open the Plugin Store")) PluginStoreWindow_Open(missing[0]);
        if (nk_button_label(ctx, "Install from a file...")) from_file = !from_file;
        if (nk_button_label(ctx, "Not now")) dismissed = true;
        if (from_file) {
            nk_layout_row_dynamic(ctx, 40, 1);
            nk_label_wrap(ctx, "For a computer without internet: download the package (EndBullet-plugin-...tar.gz) from the EndBullet release on another computer and give its path here. It is not checked against the store's list, so only use a file from EndBullet's own releases.");
            nk_layout_row_template_begin(ctx, 30);
            nk_layout_row_template_push_dynamic(ctx);
            nk_layout_row_template_push_static(ctx, 100);
            nk_layout_row_template_end(ctx);
            nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, file_path, sizeof file_path, nk_filter_default);
            if (nk_button_label(ctx, "Install")) PluginStore_InstallFile(file_path);
            char id[48] = "", msg[200];
            const char *name = GetFileName(file_path);
            if (strncmp(name, "EndBullet-plugin-", 17) == 0) {
                snprintf(id, sizeof id, "%s", name + 17);
                for (char *c = id; *c; c++) if (*c == '-' && c[1] >= '0' && c[1] <= '9') { *c = 0; break; }
                StoreState st = PluginStore_State(id, msg, sizeof msg);
                nk_layout_row_dynamic(ctx, 24, 1);
                if (st != STORE_IDLE) nk_label_colored(ctx, msg, NK_TEXT_LEFT, st == STORE_FAILED ? nk_rgb(240, 110, 110) : nk_rgb(110, 200, 130));
            }
        }
    }
    nk_end(ctx);
}
