// The start screen on Nuklear, shown while no project is open: open a project folder,
// a recent one, or create one; and the folder picker (folder_picker.c) for Browse.
#include "ui/nk_panels.h"
#include "app/toolchains.h"
#include "app/editor.h"
#include "app/folder_picker.h"
#include "app/project_template.h"
#include "ui/nk_config.h"
#include "engine/render.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_nuklear.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROW 28
#define SHOWN_RECENT 5

static char open_path[PROJECT_PATH_MAX], new_path[PROJECT_PATH_MAX], new_name[PROJECT_NAME_MAX] = "My Game";
static bool filled;
static int  c_code = -1;           // the "C game code" box (-1: not set yet)
static const struct nk_color dim = { 150, 150, 150, 255 };

static bool creating;              // the New project page, not the start page
static int  chosen_template = -1;  // an index in the templates (-1: the default, once known)

#define THUMB_W 192                // the picture of a template, 16:9
#define THUMB_H 108
#define CARD_H  (THUMB_H + 24 + 84 + 30)
#define CARDS_PER_ROW 3

// A template's picture, made on first use (the graphics are up by then) and kept
typedef struct { RenderImage img; snk_image_t snk; bool tried, made; } CardPicture;
static CardPicture pictures[32];

static bool card_picture(int i, struct nk_image *out) {
    const ProjectTemplateInfo *t = ProjectTemplate_Get(i);
    if (!t || i >= (int)(sizeof pictures / sizeof *pictures) || !t->thumbnail[0]) return false;
    CardPicture *p = &pictures[i];
    if (!p->tried) {
        p->tried = true;
        Image im = LoadImage(t->thumbnail);
        if (im.data) {
            ImageFormat(&im, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
            p->img = Render_MakeImage(im.width, im.height, im.data);
            UnloadImage(im);
            uint32_t view = 0, smp = 0;
            if (p->img.id) {
                RenderSampling s = Render_GetSampling(p->img);
                s.min = s.mag = RENDER_FILTER_LINEAR;
                s.wrap_u = s.wrap_v = RENDER_WRAP_CLAMP;
                Render_SetSampling(p->img, s);
            }
            if (p->img.id && Render_NativeImage(p->img, &view, &smp)) {
                p->snk = snk_make_image(&(snk_image_desc_t){ .texture_view = { view }, .sampler = { smp } });
                p->made = true;
            }
        }
    }
    if (!p->made) return false;
    *out = (struct nk_image){ .handle = snk_nkhandle(p->snk) };
    return true;
}

// The templates as cards: a picture (click to choose), the name and what it is
static void template_cards(struct nk_context *ctx) {
    int n = ProjectTemplate_Count();
    if (chosen_template < 0 || chosen_template >= n) chosen_template = ProjectTemplate_Find(PROJECT_TEMPLATE_DEFAULT);
    if (chosen_template < 0) chosen_template = 0;
    if (!n) {
        nk_layout_row_dynamic(ctx, ROW, 1);
        nk_label_colored(ctx, "No project templates found: a new project will be empty", NK_TEXT_LEFT, dim);
        return;
    }
    int rows = (n + CARDS_PER_ROW - 1) / CARDS_PER_ROW;
    nk_layout_row_dynamic(ctx, CARD_H + 12, 1);
    if (!nk_group_begin(ctx, "templates", rows > 1 ? NK_WINDOW_BORDER : NK_WINDOW_NO_SCROLLBAR)) return;
    for (int r = 0; r < rows; r++) {
        nk_layout_row_dynamic(ctx, CARD_H, CARDS_PER_ROW);
        for (int c = 0; c < CARDS_PER_ROW; c++) {
            int i = r * CARDS_PER_ROW + c;
            if (i >= n) { nk_spacer(ctx); continue; }
            const ProjectTemplateInfo *t = ProjectTemplate_Get(i);
            bool on = i == chosen_template;
            char id[32];
            snprintf(id, sizeof id, "card%d", i);
            if (nk_group_begin(ctx, id, NK_WINDOW_BORDER | NK_WINDOW_NO_SCROLLBAR)) {
                nk_layout_row_static(ctx, THUMB_H, THUMB_W, 1);
                struct nk_image img;
                if (card_picture(i, &img) ? nk_button_image(ctx, img) : nk_button_label(ctx, "No picture")) chosen_template = i;
                nk_layout_row_dynamic(ctx, ROW - 4, 1);
                nk_bool sel = on;
                if (nk_selectable_label(ctx, t->name, NK_TEXT_LEFT, &sel)) chosen_template = i;
                nk_layout_row_dynamic(ctx, 84, 1);
                nk_label_wrap(ctx, t->description);
                nk_group_end(ctx);
            }
        }
    }
    nk_group_end(ctx);
}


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

static void start_page(struct nk_context *ctx) {
    heading(ctx, "Open a project folder");
    bool go = field_row(ctx, NULL, open_path, sizeof open_path, 2) & NK_EDIT_COMMITED;
    if (nk_button_label(ctx, "Browse...")) FolderPicker_Open("Open a project folder", open_path, sizeof open_path);
    if (nk_button_label(ctx, "Open") || go) Editor_OpenProject(open_path);

    heading(ctx, "New project");
    nk_layout_row_dynamic(ctx, ROW + 6, 1);
    if (nk_button_label(ctx, "New project...")) creating = true;   // above Recent: always in reach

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

}

// Pick a template, a place and a name
static void new_project_page(struct nk_context *ctx) {
    heading(ctx, "Template");
    template_cards(ctx);
    heading(ctx, "Where");
    field_row(ctx, "Location", new_path, sizeof new_path, 1);
    if (nk_button_label(ctx, "Browse...")) FolderPicker_Open("Where the new project goes", new_path, sizeof new_path);
    field_row(ctx, "Name", new_name, sizeof new_name, 1);
    char folder[PROJECT_PATH_MAX + PROJECT_NAME_MAX + 2];
    Editor_NewProjectFolder(new_path, new_name, folder, sizeof folder);
    bool create = nk_button_label(ctx, "Create") && folder[0];
    // C game code needs the engine's source folder (and CMake and a C compiler); without
    // it, the project runs on the built-in game and Lua scripts
    bool can_code = ProjectTemplate_CanWriteCode();
    if (c_code < 0) c_code = 0;                        // off unless asked for: Lua is the way in
    if (!can_code) c_code = 0;
    nk_layout_row_dynamic(ctx, ROW, 1);
    if (can_code) {
        nk_bool on = c_code != 0;
        NkCheckbox(ctx, "C game code (needs CMake and a C compiler)", &on);
        c_code = on;
    } else {                                             // the source is a download of its own
        nk_layout_row_dynamic(ctx, ROW, 1);
        nk_label_colored(ctx, "C game code needs the engine's source, which is not installed", NK_TEXT_LEFT, dim);
        nk_layout_row_dynamic(ctx, ROW, 2);
        if (Toolchains_CanDownloadSource()) {
            if (nk_button_label(ctx, "Get the engine source")) Toolchains_DownloadSource(ProjectTemplate_SourceDownloadFolder());
        } else if (nk_button_label(ctx, "Copy the steps")) SetClipboardText(ProjectTemplate_SourceHelp());
        nk_label_colored(ctx, "it appears here when the download is done", NK_TEXT_LEFT, dim);
    }
    if (c_code) {                                      // say so before Play fails for want of a tool
        static double checked = -1;
        static bool have;
        if (checked < 0 || GetTime() - checked > 2) {
            checked = GetTime();
            have = Toolchains_Status(TOOL_CMAKE).found && Toolchains_Status(TOOL_COMPILER).found;
        }
        if (!have) {
            nk_layout_row_dynamic(ctx, ROW, 1);
            nk_label_colored(ctx, "CMake or a C compiler was not found: see Edit > Settings > Build tools", NK_TEXT_LEFT, dim);
        }
    }
    const ProjectTemplateInfo *t = ProjectTemplate_Get(chosen_template);
    char hint[PROJECT_PATH_MAX + PROJECT_NAME_MAX + 96];
    snprintf(hint, sizeof hint, !folder[0] ? "Pick a location and a name"
             : c_code ? "Makes %s from the template, with starter game code" : "Makes %s from the template, running on Lua scripts", folder);
    nk_label_colored(ctx, hint, NK_TEXT_LEFT, dim);
    nk_layout_row_template_begin(ctx, ROW + 6);
    nk_layout_row_template_push_static(ctx, 120);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_end(ctx);
    if (nk_button_label(ctx, "Back") || (IsKeyPressed(KEY_ESCAPE) && !FolderPicker_IsOpen())) creating = false;
    nk_spacer(ctx);
    if (create) {
        Editor_CreateProject(folder, new_name, t ? t->id : PROJECT_TEMPLATE_DEFAULT, c_code != 0);
        creating = false;
    }
}

void NkStart_ShowNew(void) { creating = true; }

void NkStart_Frame(struct nk_context *ctx, float x, float y, float w, float h) {
    static int frames;
    if (frames++ % 30 == 0) Editor_PruneRecent();      // a folder deleted while this page is open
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
    float W = 820, H = creating ? 590.0f : 350.0f;     // a smaller window: the page shrinks and scrolls
    if (W > w - 20) W = w - 20;
    if (H > h - 20) H = h - 20;
    struct nk_rect r = nk_rect(x + (w - W) / 2, y + (h - H) / 2, W, H);
    nk_flags flags = NK_WINDOW_BORDER | (FolderPicker_IsOpen() ? NK_WINDOW_NO_INPUT : 0);
    if (nk_begin(ctx, "start", r, flags)) {
        nk_window_set_bounds(ctx, "start", r);
        nk_layout_row_dynamic(ctx, 36, 1);
        nk_label_colored(ctx, creating ? "New project" : EDITOR_TITLE, NK_TEXT_LEFT, nk_rgb(120, 170, 240));
        if (creating) new_project_page(ctx);
        else start_page(ctx);
    }
    nk_end(ctx);
    picker(ctx, x + w, y + h);
}
