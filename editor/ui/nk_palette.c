// The command palette: type a few letters, pick any editor action that can run now.
#include "ui/nk_panels.h"
#include "ui/nk_config.h"
#include "app/actions.h"
#include "app/palette.h"
#include "engine/app.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

#define SHOWN 12

static bool open_now, first;
static char query[64];
static int picked, last_n = SHOWN;

void NkPalette_Show(void) { open_now = true; first = true; query[0] = '\0'; picked = 0; last_n = SHOWN; }

void NkPalette_Window(struct nk_context *ctx, float w, float h) {
    (void)h;
    if (!open_now) return;
    float ww = 460, wh = 50 + (float)(last_n > 0 ? last_n : 1) * 26;      // (as tall as the last frame's list)
    const char *ids[SHOWN];
    const char *run = NULL;
    if (nk_begin(ctx, "Command palette", nk_rect(w / 2 - ww / 2, 70, ww, wh), NK_WINDOW_BORDER | NK_WINDOW_NO_SCROLLBAR)) {
        nk_layout_row_dynamic(ctx, 26, 1);
        if (first) { nk_edit_focus(ctx, NK_EDIT_FIELD); }
        char before[64];
        memcpy(before, query, sizeof before);
        nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, query, sizeof query, nk_filter_default);
        if (first) {                                   // (the key that opened it may have typed a letter)
            first = false;
            if (strlen(query) <= 1) query[0] = '\0';
        }
        if (strcmp(before, query)) picked = 0;
        int n = Palette_Search(query, ids, SHOWN);
        last_n = n;
        if (picked >= n) picked = n ? n - 1 : 0;
        if (IsKeyPressed(KEY_DOWN) && picked < n - 1) picked++;
        if (IsKeyPressed(KEY_UP) && picked > 0) picked--;
        for (int i = 0; i < n; i++) {
            nk_layout_row_begin(ctx, NK_DYNAMIC, 24, 2);
            nk_layout_row_push(ctx, 0.7f);
            nk_bool on = i == picked;
            if (nk_selectable_label(ctx, Actions_Label(ids[i]), NK_TEXT_LEFT, &on)) { picked = i; run = ids[i]; }
            nk_layout_row_push(ctx, 0.3f);
            nk_label(ctx, Actions_KeyText(ids[i]), NK_TEXT_RIGHT);
            nk_layout_row_end(ctx);
        }
        if (n == 0) { nk_layout_row_dynamic(ctx, 24, 1); nk_label(ctx, "Nothing matches", NK_TEXT_LEFT); }
        if (IsKeyPressed(KEY_ENTER) && n > 0) run = ids[picked];
    }
    nk_end(ctx);
    if (IsKeyPressed(KEY_ESCAPE)) open_now = false;
    if (run) {
        open_now = false;
        Actions_Run(run);
    }
}
