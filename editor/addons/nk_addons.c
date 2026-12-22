// The Add-ons panel: every add-on the editor knows, built in or found in the project's
// addons folder, each with a switch (addons.h)
#include "app/editor.h"
#include "addons/addons.h"
#include "addons/addon_loader.h"
#include "addons/addon_pack.h"
#include "addons/addon_trust.h"
#include "ui/nk_panels.h"
#include "ui/nk_config.h"
#include <stdio.h>

static char install_path[512];
static char message[640];
static bool message_bad;

void NkAddons_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    struct nk_color grey = nk_rgb(150, 150, 150);
    nk_layout_row_dynamic(ctx, 20, 1);
    if (!ed.has_project) { nk_label(ctx, "No project open.", NK_TEXT_LEFT); return; }
    char line[640];
    for (int i = 0; i < Addons_Count(); i++) {
        const Addon *a = Addons_At(i);
        nk_layout_row_dynamic(ctx, 24, 1);
        snprintf(line, sizeof line, "%s %s", a->name, a->version);
        bool on = a->on;
        bool was = on;
        if (Play_IsPlaying()) nk_widget_disable_begin(ctx);
        nk_checkbox_label(ctx, line, &on);
        if (Play_IsPlaying()) nk_widget_disable_end(ctx);
        if (on != was) Addons_SetOn(i, on);
        nk_layout_row_dynamic(ctx, 18, 1);
        if (a->description[0]) nk_label_colored(ctx, a->description, NK_TEXT_LEFT, grey);
        snprintf(line, sizeof line, "%s%s", a->builtin ? "Built in" : ADDON_IS_LUA(a) ? "Lua script: " : "Native code: ", a->builtin ? "" : a->folder);
        nk_label_colored(ctx, line, NK_TEXT_LEFT, grey);
        if (a->failed) nk_label_colored(ctx, "Did not load or start: see the log", NK_TEXT_LEFT, nk_rgb(240, 110, 100));
        else if (!a->builtin && !a->on) nk_label_colored(ctx, "Off. It runs code of its own: you are asked before it first runs.", NK_TEXT_LEFT, nk_rgb(230, 190, 90));
        if (!a->builtin) {
            nk_layout_row_dynamic(ctx, 22, 4);
            if (nk_button_label(ctx, "Package")) {
                char out[640], why[256] = "";
                message_bad = !Addons_Package(i, out, sizeof out, why, sizeof why);
                snprintf(message, sizeof message, message_bad ? "Could not package %s: %s" : "Packaged to %s", message_bad ? a->name : out, why);
            }
        }
        nk_layout_row_dynamic(ctx, 6, 1);
        nk_spacing(ctx, 1);
    }
    nk_layout_row_dynamic(ctx, 20, 1);
    nk_label(ctx, "Install a package (.ebaddon):", NK_TEXT_LEFT);
    nk_layout_row_template_begin(ctx, 26);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_push_static(ctx, 90);
    nk_layout_row_template_end(ctx);
    nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, install_path, sizeof install_path, nk_filter_default);
    if (nk_button_label(ctx, "Install") && install_path[0]) {
        char id[64] = "", why[256] = "";
        message_bad = !Addons_Install(install_path, true, id, why, sizeof why);
        snprintf(message, sizeof message, message_bad ? "Could not install: %s" : "Installed %s: turn it on to run it", message_bad ? why : id);
    }
    nk_layout_row_dynamic(ctx, 18, 1);
    if (message[0]) nk_label_colored(ctx, message, NK_TEXT_LEFT, message_bad ? nk_rgb(240, 110, 100) : nk_rgb(110, 200, 120));
    snprintf(line, sizeof line, "Add-ons live in addons/<name>/ with an addon.json: a library (%s) or a Lua script.", AddonLoader_LibrarySuffix());
    nk_label_colored(ctx, line, NK_TEXT_LEFT, grey);
    nk_label_colored(ctx, "Saved with the project. Allowed add-ons are remembered for you, not for the project.", NK_TEXT_LEFT, grey);
}

// "Allow this add-on to run?": over everything, one add-on at a time (addons.h)
void NkAddons_TrustPrompt(struct nk_context *ctx, float w, float h) {
    int i = Addons_TrustRequest();
    if (i < 0) return;
    const Addon *a = Addons_At(i);
    char hash[ADDON_HASH_LEN] = "?", line[700];
    AddonTrust_Hash(a->folder, hash);
    struct nk_rect r = nk_rect(w / 2 - 290, h / 2 - 190, 580, 380);
    bool allow = false, deny = false;
    if (nk_begin(ctx, "Allow add-on to run", r, NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_NO_SCROLLBAR)) {
        struct nk_color grey = nk_rgb(150, 150, 150);
        nk_layout_row_dynamic(ctx, 24, 1);
        snprintf(line, sizeof line, "%s %s wants to run", a->name, a->version);
        nk_label(ctx, line, NK_TEXT_LEFT);
        nk_layout_row_dynamic(ctx, 18, 1);
        snprintf(line, sizeof line, "%s code from %s", ADDON_IS_LUA(a) ? "Lua" : "Native", a->folder);
        nk_label_colored(ctx, line, NK_TEXT_LEFT, grey);
        snprintf(line, sizeof line, "id %s, files %s", a->id, hash);
        nk_label_colored(ctx, line, NK_TEXT_LEFT, grey);
        if (a->description[0]) nk_label_colored(ctx, a->description, NK_TEXT_LEFT, grey);
        nk_layout_row_dynamic(ctx, 6, 1);
        nk_spacing(ctx, 1);
        nk_layout_row_dynamic(ctx, 18, 1);
        nk_label_colored(ctx, ADDON_IS_LUA(a) ? "It can read and write files in this project and change the scene." : "It runs with all your user's rights: it can read or change any file you can.", NK_TEXT_LEFT, nk_rgb(230, 190, 90));
        nk_label_colored(ctx, "Only allow add-ons from people you trust. It is asked again if its files change.", NK_TEXT_LEFT, grey);
        static char files[24][256];
        int n = AddonPack_ListFiles(a->folder, files, 24);
        nk_layout_row_dynamic(ctx, 16, 1);
        nk_label(ctx, "Files:", NK_TEXT_LEFT);
        for (int k = 0; k < n && k < 8; k++) nk_label_colored(ctx, files[k], NK_TEXT_LEFT, grey);
        if (n > 8) { snprintf(line, sizeof line, "... and %d more", n - 8); nk_label_colored(ctx, line, NK_TEXT_LEFT, grey); }
        nk_layout_row_dynamic(ctx, 30, 2);
        allow = nk_button_label(ctx, "Allow");
        deny = nk_button_label(ctx, "Don't allow") || IsKeyPressed(KEY_ESCAPE);
    }
    nk_end(ctx);
    nk_window_set_focus(ctx, "Allow add-on to run");
    if (allow) Addons_TrustAnswer(true);
    else if (deny) Addons_TrustAnswer(false);
}
