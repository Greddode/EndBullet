// The Plugin Store window (the program started with --store): browse the list of plugins, install, update and remove.
// Nothing goes online until someone presses Refresh, or on the first frame when no list has been kept yet.
#include "ui/nk_panels.h"
#include "ui/nk_config.h"
#include "engine/pluginstore.h"
#include "raylib.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

#define ROW 28
#define MAX_PLUGINS 64
#define MAX_CATS 12

static StorePlugin plugins[MAX_PLUGINS];
static int  count, selected = -1, category;            // category 0: all
static char search[64];
static char want[48];                                  // the plugin to show first (--store <id>)
static bool loaded, asked_list;
static char file_path[600];
static double reloaded_at;
static char cats[MAX_CATS][32];
static int  cat_count;
static const struct nk_color dim = { 150, 150, 150, 255 };

void NkStore_Select(const char *id) { snprintf(want, sizeof want, "%s", id && strcmp(id, "-") ? id : ""); }

static void reload(void) {
    count = PluginStore_Load(plugins, MAX_PLUGINS);
    cat_count = 0;
    for (int i = 0; i < count; i++) {
        bool known = false;
        for (int c = 0; c < cat_count; c++) if (strcmp(cats[c], plugins[i].category) == 0) known = true;
        if (!known && cat_count < MAX_CATS) snprintf(cats[cat_count++], sizeof cats[0], "%s", plugins[i].category);
    }
    loaded = true;
    if (want[0]) for (int i = 0; i < count; i++) if (strcmp(plugins[i].id, want) == 0) { selected = i; want[0] = 0; }
    reloaded_at = GetTime();
}

static bool matches(const StorePlugin *p) {
    if (category > 0 && strcmp(p->category, cats[category - 1]) != 0) return false;
    if (!search[0]) return true;
    char hay[700], needle[64];
    snprintf(hay, sizeof hay, "%s %s %s", p->name, p->description, p->category);
    snprintf(needle, sizeof needle, "%s", search);
    for (char *c = hay; *c; c++) *c = (char)tolower((unsigned char)*c);
    for (char *c = needle; *c; c++) *c = (char)tolower((unsigned char)*c);
    return strstr(hay, needle) != NULL;
}

static void size_text(uint64_t bytes, char *out, size_t n) {
    if (bytes >= 1048576) snprintf(out, n, "%.1f MB", (double)bytes / 1048576.0);
    else snprintf(out, n, "%.0f KB", (double)bytes / 1024.0 + 0.5);
}

// A picture for a plugin without one: its first letters on a colour taken from its category
static void tile(struct nk_context *ctx, const StorePlugin *p, float side) {
    unsigned h = 7;
    for (const char *c = p->category; *c; c++) h = h * 31 + (unsigned char)*c;
    struct nk_color col = nk_rgb(60 + h % 120, 80 + (h >> 8) % 110, 110 + (h >> 16) % 120);
    struct nk_rect r = nk_widget_bounds(ctx);
    r.w = r.h = side;
    struct nk_command_buffer *out = nk_window_get_canvas(ctx);
    nk_fill_rect(out, r, 8, col);
    char letters[3] = { (char)toupper((unsigned char)p->name[0]), p->name[1] && p->name[1] != ' ' ? (char)tolower((unsigned char)p->name[1]) : 0, 0 };
    const struct nk_user_font *f = ctx->style.font;
    float tw = f->width(f->userdata, f->height, letters, (int)strlen(letters));
    nk_draw_text(out, nk_rect(r.x + (side - tw) / 2, r.y + (side - f->height) / 2, tw + 4, f->height), letters, (int)strlen(letters), f, col, nk_rgb(255, 255, 255));
    nk_spacing(ctx, 1);
}

static void actions(struct nk_context *ctx, const StorePlugin *p) {
    char have[24] = "", msg[200];
    bool installed = PluginStore_Installed(p->id, have, sizeof have);
    StoreState st = PluginStore_State(p->id, msg, sizeof msg);
    bool working = st == STORE_WORKING;
    bool update = installed && have[0] && p->version[0] && PluginStore_Newer(p->version, have);
    nk_layout_row_dynamic(ctx, ROW + 4, 3);
    if (working) {
        nk_label_colored(ctx, msg[0] ? msg : "Working...", NK_TEXT_LEFT, nk_rgb(240, 200, 100));
    } else if (!installed) {
        if (!p->url[0]) nk_label_colored(ctx, "Not available for this system", NK_TEXT_LEFT, dim);
        else if (nk_button_label(ctx, "Install")) PluginStore_Fetch(p);
    } else if (update) {
        if (nk_button_label(ctx, "Update")) PluginStore_Fetch(p);
    } else nk_label_colored(ctx, "Installed", NK_TEXT_LEFT, nk_rgb(110, 200, 130));
    if (installed && !working) {
        if (nk_button_label(ctx, "Remove")) { PluginStore_Remove(p->id); reload(); }
    } else nk_spacing(ctx, 1);
    nk_spacing(ctx, 1);
    if (st == STORE_FAILED) { nk_layout_row_dynamic(ctx, ROW, 1); nk_label_colored(ctx, msg, NK_TEXT_LEFT, nk_rgb(240, 110, 110)); }
}

void NkStore_Frame(struct nk_context *ctx, float w, float h) {
    if (!loaded) reload();
    char message[200];
    StoreState list_state = PluginStore_State(NULL, message, sizeof message);
    static StoreState last_list_state = STORE_IDLE;
    // Looking for newer versions happens here and only here: when the store is open (the list is fetched when there is none, or it is a day old)
    if (!asked_list && list_state != STORE_WORKING && (count == 0 || PluginStore_ListAgeHours() >= 24)) { asked_list = true; PluginStore_Fetch(NULL); }
    int updates = 0;
    for (int i = 0; i < count; i++) {
        char have[24];
        if (PluginStore_Installed(plugins[i].id, have, sizeof have) && have[0] && plugins[i].version[0] && PluginStore_Newer(plugins[i].version, have) && plugins[i].url[0]) updates++;
    }
    if (list_state != last_list_state && list_state == STORE_DONE) reload();
    last_list_state = list_state;
    if (GetTime() - reloaded_at > 1.0) {                 // an install finished in this or another window
        int before = selected;
        reload();
        selected = before;
    }
    if (nk_begin(ctx, "store", nk_rect(0, 0, w, h), NK_WINDOW_NO_SCROLLBAR)) {
        nk_layout_row_template_begin(ctx, ROW + 6);
        nk_layout_row_template_push_static(ctx, 130);
        nk_layout_row_template_push_static(ctx, 60);
        nk_layout_row_template_push_dynamic(ctx);
        nk_layout_row_template_push_static(ctx, 120);
        nk_layout_row_template_end(ctx);
        nk_label_colored(ctx, "Plugin Store", NK_TEXT_LEFT, nk_rgb(120, 170, 240));
        nk_label_colored(ctx, "Search", NK_TEXT_RIGHT, dim);
        nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, search, sizeof search, nk_filter_default);
        if (nk_button_label(ctx, "Refresh")) PluginStore_Fetch(NULL);
        nk_layout_row_dynamic(ctx, 20, 1);
        if (list_state == STORE_WORKING) nk_label_colored(ctx, "Getting the list of plugins...", NK_TEXT_LEFT, nk_rgb(240, 200, 100));
        else if (list_state == STORE_FAILED) {
            char text[320];
            snprintf(text, sizeof text, "Could not reach the store: %s%s", message, count ? " (showing the list from the last time)" : "");
            nk_label_colored(ctx, text, NK_TEXT_LEFT, nk_rgb(240, 110, 110));
        } else if (updates) {
            char text[120];
            snprintf(text, sizeof text, "%d update%s available", updates, updates == 1 ? "" : "s");
            nk_layout_row_template_begin(ctx, 24);
            nk_layout_row_template_push_static(ctx, 220);
            nk_layout_row_template_push_static(ctx, 120);
            nk_layout_row_template_end(ctx);
            nk_label_colored(ctx, text, NK_TEXT_LEFT, nk_rgb(240, 200, 100));
            if (nk_button_label(ctx, "Update all")) {
                for (int i = 0; i < count; i++) {
                    char have[24];
                    if (PluginStore_Installed(plugins[i].id, have, sizeof have) && have[0] && PluginStore_Newer(plugins[i].version, have) && plugins[i].url[0]) PluginStore_Fetch(&plugins[i]);
                }
            }
        } else nk_label_colored(ctx, count ? "Plugins you install stay on this computer and work offline." : "No plugins listed yet.", NK_TEXT_LEFT, dim);

        float body = h - (ROW + 6) - 24 - 40 - 44;
        nk_layout_row_template_begin(ctx, body);
        nk_layout_row_template_push_static(ctx, 170);
        nk_layout_row_template_push_dynamic(ctx);
        nk_layout_row_template_push_static(ctx, 380);
        nk_layout_row_template_end(ctx);
        if (nk_group_begin(ctx, "categories", 0)) {
            nk_layout_row_dynamic(ctx, ROW, 1);
            if (nk_select_label(ctx, "All", NK_TEXT_LEFT, category == 0)) category = 0;
            for (int c = 0; c < cat_count; c++) if (nk_select_label(ctx, cats[c], NK_TEXT_LEFT, category == c + 1)) category = c + 1;
            nk_group_end(ctx);
        }
        if (nk_group_begin(ctx, "list", 0)) {
            for (int i = 0; i < count; i++) {
                if (!matches(&plugins[i])) continue;
                char have[24];
                bool installed = PluginStore_Installed(plugins[i].id, have, sizeof have);
                nk_layout_row_template_begin(ctx, 52);
                nk_layout_row_template_push_static(ctx, 52);
                nk_layout_row_template_push_dynamic(ctx);
                nk_layout_row_template_push_static(ctx, 150);
                nk_layout_row_template_end(ctx);
                tile(ctx, &plugins[i], 48);
                char line[300], info[100], sz[24];
                size_text(plugins[i].size, sz, sizeof sz);
                snprintf(line, sizeof line, "%s%s", plugins[i].name, installed ? "   (installed)" : "");
                if (nk_select_label(ctx, line, NK_TEXT_LEFT, selected == i)) selected = i;
                snprintf(info, sizeof info, "%s  %s", plugins[i].version, plugins[i].size ? sz : "");
                nk_label_colored(ctx, info, NK_TEXT_RIGHT, dim);
            }
            nk_group_end(ctx);
        }
        if (nk_group_begin(ctx, "detail", 0)) {
            if (selected >= 0 && selected < count) {
                const StorePlugin *p = &plugins[selected];
                char sz[24], line[200];
                size_text(p->size, sz, sizeof sz);
                nk_layout_row_dynamic(ctx, 34, 1);
                nk_label_colored(ctx, p->name, NK_TEXT_LEFT, nk_rgb(220, 220, 230));
                snprintf(line, sizeof line, "%s  -  version %s  -  download %s", p->category, p->version, p->size ? sz : "n/a");
                nk_layout_row_dynamic(ctx, ROW - 6, 1);
                nk_label_colored(ctx, line, NK_TEXT_LEFT, dim);
                nk_layout_row_dynamic(ctx, 110, 1);
                nk_label_wrap(ctx, p->description);
                if (p->needs[0]) {
                    snprintf(line, sizeof line, "Needs: %s", p->needs);
                    nk_layout_row_dynamic(ctx, ROW - 6, 1);
                    nk_label_colored(ctx, line, NK_TEXT_LEFT, dim);
                }
                actions(ctx, p);
            } else {
                nk_layout_row_dynamic(ctx, ROW, 1);
                nk_label_colored(ctx, "Pick a plugin to see what it does.", NK_TEXT_LEFT, dim);
            }
            nk_group_end(ctx);
        }
        // a package file downloaded by hand, for a computer without internet
        nk_layout_row_template_begin(ctx, 30);
        nk_layout_row_template_push_static(ctx, 150);
        nk_layout_row_template_push_dynamic(ctx);
        nk_layout_row_template_push_static(ctx, 100);
        nk_layout_row_template_end(ctx);
        nk_label_colored(ctx, "Install from a file", NK_TEXT_LEFT, dim);
        nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, file_path, sizeof file_path, nk_filter_default);
        if (nk_button_label(ctx, "Install")) PluginStore_InstallFile(file_path);
        const char *fname = GetFileName(file_path);
        if (strncmp(fname, "EndBullet-plugin-", 17) == 0) {
            char id[48], msg[200];
            snprintf(id, sizeof id, "%s", fname + 17);
            for (char *c = id; *c; c++) if (*c == '-' && c[1] >= '0' && c[1] <= '9') { *c = 0; break; }
            StoreState fs = PluginStore_State(id, msg, sizeof msg);
            if (fs != STORE_IDLE) {
                nk_layout_row_dynamic(ctx, 20, 1);
                nk_label_colored(ctx, msg, NK_TEXT_LEFT, fs == STORE_FAILED ? nk_rgb(240, 110, 110) : fs == STORE_DONE ? nk_rgb(110, 200, 130) : nk_rgb(240, 200, 100));
            }
        }
    }
    nk_end(ctx);
}
