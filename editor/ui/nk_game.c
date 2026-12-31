// The Game panel on Nuklear (playing and building are play.c).
#include "ui/nk_panels.h"
#include "ui/nk_palette.h"
#include "app/editor.h"
#include "app/play_windows.h"
#include "ui/nk_config.h"

#define ROW 24

#define dim (Pal()->overlay1)

static void heading(struct nk_context *ctx, const char *text) {
    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_label_colored(ctx, text, NK_TEXT_LEFT, Pal()->accent);
}

void NkGame_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    if (!ed.has_project) { nk_layout_row_dynamic(ctx, ROW, 1); nk_label_colored(ctx, "No project open.", NK_TEXT_LEFT, dim); return; }
    heading(ctx, "Game");
    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_label(ctx, Play_Status(), NK_TEXT_LEFT);
    nk_layout_row_dynamic(ctx, ROW + 4, 2);
    bool going = Play_IsPlaying() || Play_InWindow();
    if (NkButtonTone(ctx, going ? "Stop (F5)" : "Play (F5)", going ? Pal()->red : Pal()->green)) Play_Toggle();
    bool building = Play_Building();
    if (building) nk_widget_disable_begin(ctx);
    if (nk_button_label(ctx, building ? "Building..." : "Build now")) Play_Build();
    if (building) nk_widget_disable_end(ctx);
    nk_layout_row_dynamic(ctx, ROW, 1);
    if (Play_IsPlaying() || Play_InWindow()) nk_widget_disable_begin(ctx);
    nk_property_int(ctx, "#Players", 1, Play_Players(), PLAY_WINDOWS_MAX + 1, 1, 0.1f);     // multiplayer: the others get windows
    if (Play_IsPlaying() || Play_InWindow()) nk_widget_disable_end(ctx);
    NkCheckbox(ctx, "Rebuild when code is saved", Play_AutoRebuild());
    static const char *titles[] = { "Library", "Build command", "Code folder" };
    for (int i = 0; i < 3; i++) {
        heading(ctx, titles[i]);
        nk_layout_row_dynamic(ctx, ROW - 4, 1);
        nk_label_colored(ctx, Play_Setting(i), NK_TEXT_LEFT, dim);
    }
    nk_layout_row_dynamic(ctx, ROW - 4, 1);
    nk_label_colored(ctx, "Set these in project.json", NK_TEXT_LEFT, dim);
}
