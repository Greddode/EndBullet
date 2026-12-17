#include "ui/nk_panels.h"
#include "ui/nk_dock.h"
#include "app/log_store.h"
#include "app/editor.h"
#include "ui/nk_config.h"
#include "app/console.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The Log panel: the store's lines (log_store.h) with level toggles, a search, Clear and Copy.
// It follows the newest line while scrolled to the bottom. A click selects a line and shows
// all of it below the list (a Lua error's traceback, say). The menu bar shows the errors and
// warnings that came in while the panel was hidden. Its last row is the console (console.h):
// Lua run in the playing game, Enter to run, Up and Down for earlier lines.

#define ROW_H    18
#define BAR_H    26
#define DETAIL_H 96

static unsigned show = LOG_SHOW_ALL;
static char     search[96];
static unsigned ids[LOG_STORE_LINES];
static unsigned selected;               // an entry's id, or 0
static unsigned seen_version;
static bool     at_bottom = true;       // the list was scrolled to its end last frame
static int      seen[3];                // totals when the panel was last on screen
static char     command[CONSOLE_LINE];

static void console_row(struct nk_context *ctx) {
    nk_layout_row_template_begin(ctx, BAR_H);
    nk_layout_row_template_push_static(ctx, 30);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_push_static(ctx, 56);
    nk_layout_row_template_end(ctx);
    bool live = Play_Scripts() != NULL;
    nk_label_colored(ctx, "Lua", NK_TEXT_LEFT, live ? nk_rgb(120, 170, 240) : nk_rgb(110, 110, 110));
    if (!live && nk_widget_is_hovered(ctx)) nk_tooltip(ctx, "Runs in the game while playing");
    nk_flags f = nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD | NK_EDIT_SIG_ENTER, command,
                                                (int)sizeof command, nk_filter_default);
    if (f & NK_EDIT_ACTIVE) {
        int dir = IsKeyPressed(KEY_UP) ? -1 : IsKeyPressed(KEY_DOWN) ? 1 : 0;
        if (dir) snprintf(command, sizeof command, "%s", Console_Recall(dir));
    }
    bool run = nk_button_label(ctx, "Run") || (f & NK_EDIT_COMMITED);
    if (run && Console_Run(Play_Scripts(), command)) command[0] = '\0';
}

static struct nk_color level_color(LogLevel level, struct nk_color normal) {
    if (level == LOG_LEVEL_ERROR) return nk_rgb(240, 110, 100);
    if (level == LOG_LEVEL_WARNING) return nk_rgb(230, 190, 90);
    return normal;
}

static const char *level_mark(LogLevel level) {
    return level == LOG_LEVEL_ERROR ? "E" : level == LOG_LEVEL_WARNING ? "W" : "i";
}

// The text's first line, with "  (+N lines)" if there are more
static void first_line(const char *text, char *out, size_t size) {
    const char *nl = strchr(text, '\n');
    if (!nl) { snprintf(out, size, "%s", text); return; }
    int more = 0;
    for (const char *p = nl; p; p = strchr(p + 1, '\n')) more++;
    snprintf(out, size, "%.*s  (+%d line%s)", (int)(nl - text), text, more, more == 1 ? "" : "s");
}

static bool toggle(struct nk_context *ctx, const char *name, LogLevel level) {
    char label[32];
    snprintf(label, sizeof label, "%s %d", name, LogStore_Total(level));
    nk_bool on = (show >> level) & 1u;
    struct nk_color old = ctx->style.selectable.text_normal;
    ctx->style.selectable.text_normal = level_color(level, old);
    bool changed = nk_selectable_label(ctx, label, NK_TEXT_CENTERED, &on);
    ctx->style.selectable.text_normal = old;
    if (changed) show = on ? show | (1u << level) : show & ~(1u << level);
    return changed;
}

// The shown lines (or only the entry 'one'), one per line, to the clipboard
static void copy(int n, unsigned one) {
    size_t cap = 4096, len = 0;
    char *all = malloc(cap);
    if (!all) return;
    all[0] = '\0';
    LogEntry e;
    for (int i = 0; i < (one ? 1 : n); i++) {
        if (!LogStore_Get(one ? one : ids[i], &e)) continue;
        char when[16];
        LogStore_FormatTime(e.time, when, sizeof when);
        size_t need = strlen(e.text) + 48;
        if (len + need >= cap) {
            while (len + need >= cap) cap *= 2;
            char *grown = realloc(all, cap);
            if (!grown) break;
            all = grown;
        }
        static const char *const names[] = { "INFO", "WARNING", "ERROR" };
        len += (size_t)snprintf(all + len, cap - len, "%s [%s] %s%s", when, names[e.level], e.text,
                                !one && i + 1 < n ? "\n" : "");
    }
    SetClipboardText(all);
    free(all);
}

static void toolbar(struct nk_context *ctx, int n) {
    nk_layout_row_template_begin(ctx, BAR_H);
    nk_layout_row_template_push_static(ctx, 74);
    nk_layout_row_template_push_static(ctx, 104);
    nk_layout_row_template_push_static(ctx, 84);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_push_static(ctx, 56);
    nk_layout_row_template_push_static(ctx, 70);
    nk_layout_row_template_end(ctx);
    toggle(ctx, "Info", LOG_LEVEL_INFO);
    toggle(ctx, "Warnings", LOG_LEVEL_WARNING);
    toggle(ctx, "Errors", LOG_LEVEL_ERROR);
    nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, search, (int)sizeof search, nk_filter_default);
    if (nk_button_label(ctx, "Clear")) NkLog_Clear();
    if (nk_button_label(ctx, "Copy all")) copy(n, 0);
}

static int shown_n;             // rows the filters show (for Copy all)

static void row(struct nk_context *ctx, const LogEntry *e) {
    char when[16], line[LOG_STORE_TEXT + 32];
    LogStore_FormatTime(e->time, when, sizeof when);
    first_line(e->text, line, sizeof line);
    struct nk_color normal = ctx->style.text.color;
    nk_layout_row_template_begin(ctx, ROW_H);
    nk_layout_row_template_push_static(ctx, 58);
    nk_layout_row_template_push_static(ctx, 12);
    nk_layout_row_template_push_dynamic(ctx);
    bool at = ScriptEdit_HasLocation(e->text);           // a Lua error: open the file at its line
    if (at) nk_layout_row_template_push_static(ctx, 48);
    if (e->repeats > 1) nk_layout_row_template_push_static(ctx, 44);
    nk_layout_row_template_end(ctx);
    struct nk_rect first = nk_widget_bounds(ctx);
    struct nk_rect whole = nk_rect(first.x, first.y, nk_window_get_content_region(ctx).w, first.h);
    nk_label_colored(ctx, when, NK_TEXT_LEFT, nk_rgb(130, 130, 130));
    nk_label_colored(ctx, level_mark(e->level), NK_TEXT_CENTERED, level_color(e->level, nk_rgb(130, 130, 130)));
    nk_bool on = e->id == selected;
    struct nk_style_selectable old = ctx->style.selectable, *st = &ctx->style.selectable;
    st->text_normal = st->text_hover = st->text_pressed = st->text_normal_active = st->text_hover_active =
        st->text_pressed_active = level_color(e->level, normal);
    if (nk_selectable_label(ctx, line, NK_TEXT_LEFT, &on)) selected = on ? e->id : 0;
    ctx->style.selectable = old;
    if (at && nk_button_label(ctx, "Open")) ScriptEdit_OpenLocation(e->text);
    if (nk_contextual_begin(ctx, 0, nk_vec2(190, 140), whole)) {
        selected = e->id;
        nk_layout_row_dynamic(ctx, ROW_H, 1);
        if (nk_contextual_item_label(ctx, "Copy", NK_TEXT_LEFT)) copy(1, e->id);
        if (at && nk_contextual_item_label(ctx, "Open at the line", NK_TEXT_LEFT)) ScriptEdit_OpenLocation(e->text);
        if (nk_contextual_item_label(ctx, "Copy all shown", NK_TEXT_LEFT)) copy(shown_n, 0);
        if (nk_contextual_item_label(ctx, "Clear", NK_TEXT_LEFT)) NkLog_Clear();
        nk_contextual_end(ctx);
    }
    if (e->repeats > 1) {
        char times[16];
        snprintf(times, sizeof times, "x%d", e->repeats);
        nk_label_colored(ctx, times, NK_TEXT_RIGHT, nk_rgb(150, 150, 150));
    }
}

void NkLog_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    for (int l = 0; l <= LOG_LEVEL_ERROR; l++) seen[l] = LogStore_Total((LogLevel)l);
    int n = LogStore_Filter(show, search, ids, LOG_STORE_LINES);
    struct nk_rect area = nk_window_get_content_region(ctx);
    toolbar(ctx, n);
    shown_n = n;

    LogEntry sel = { 0 };
    bool has_sel = selected && LogStore_Get(selected, &sel);
    if (!has_sel) selected = 0;
    float spacing = ctx->style.window.spacing.y;
    float list_h = area.h - 2 * BAR_H - spacing * 4 - ctx->style.window.group_padding.y * 2
                 - (has_sel ? DETAIL_H + spacing : 0);
    nk_layout_row_dynamic(ctx, list_h > ROW_H ? list_h : ROW_H, 1);
    unsigned version = LogStore_Version();
    struct nk_list_view view;
    if (nk_list_view_begin(ctx, &view, "log_lines", 0, ROW_H, n)) {
        float clip_h = ctx->current->layout->clip.h;        // the list's visible height
        LogEntry e;
        for (int i = view.begin; i < view.end; i++)
            if (LogStore_Get(ids[i], &e)) row(ctx, &e);
            else { nk_layout_row_dynamic(ctx, ROW_H, 1); nk_label(ctx, "", NK_TEXT_LEFT); }
        float step = ROW_H + spacing;                       // the offset that shows the last line,
        float end = (float)view.total_height - (float)(int)(clip_h / step) * step;   // rows kept whole
        bool bottom = (float)view.scroll_value + ROW_H >= end;
        nk_list_view_end(&view);
        if (version != seen_version && at_bottom)                // new lines: keep following them
            *view.scroll_pointer = (nk_uint)(end > 0 ? end : 0);
        at_bottom = (version != seen_version && at_bottom) || bottom;
    }
    seen_version = version;

    if (has_sel) {
        nk_layout_row_dynamic(ctx, DETAIL_H, 1);
        if (nk_group_begin(ctx, "log_detail", NK_WINDOW_BORDER)) {
            char when[16];
            LogStore_FormatTime(sel.time, when, sizeof when);
            nk_layout_row_template_begin(ctx, ROW_H);
            nk_layout_row_template_push_dynamic(ctx);
            nk_layout_row_template_push_static(ctx, 70);
            nk_layout_row_template_end(ctx);
            char head[64];
            snprintf(head, sizeof head, "%s  %s%s", when, sel.level == LOG_LEVEL_ERROR ? "Error" :
                     sel.level == LOG_LEVEL_WARNING ? "Warning" : "Info", sel.repeats > 1 ? "  (repeated)" : "");
            nk_label_colored(ctx, head, NK_TEXT_LEFT, nk_rgb(150, 150, 150));
            if (nk_button_label(ctx, "Copy line")) copy(n, selected);
            // one wrapped label per line of the message
            const char *p = sel.text;
            while (*p) {
                const char *nl = strchr(p, '\n');
                size_t len = nl ? (size_t)(nl - p) : strlen(p);
                char part[LOG_STORE_TEXT];
                snprintf(part, sizeof part, "%.*s", (int)len, p);
                nk_layout_row_dynamic(ctx, ROW_H * (1 + (float)len / 90.0f), 1);
                nk_label_colored_wrap(ctx, part[0] ? part : " ", level_color(sel.level, ctx->style.text.color));
                p += len + (nl ? 1 : 0);
            }
            nk_group_end(ctx);
        }
    }
    console_row(ctx);
}

void NkLog_Clear(void) {
    LogStore_Clear();
    selected = 0;
    for (int l = 0; l <= LOG_LEVEL_ERROR; l++) seen[l] = 0;
}

// With no project open there is no dock: the Log opens as a window over the start screen
static bool floating;

void NkLog_Show(void) {
    if (ed.has_project) NkDock_Show(NkDock_Find("log"));
    else floating = true;
}

void NkLog_Window(struct nk_context *ctx, float x, float y, float w, float h) {
    if (ed.has_project) floating = false;
    if (!floating) return;
    float W = w - 80 < 900 ? w - 80 : 900, H = h * 0.45f;
    struct nk_rect r = nk_rect(x + (w - W) / 2, y + h - H - 20, W, H);
    if (nk_begin(ctx, "Log", r, NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_CLOSABLE | NK_WINDOW_MOVABLE |
                 NK_WINDOW_SCALABLE | NK_WINDOW_NO_SCROLLBAR))
        NkLog_Panel(ctx, NULL);
    else floating = false;
    nk_end(ctx);
}

int NkLog_Unseen(LogLevel level) {
    if ((unsigned)level > LOG_LEVEL_ERROR) return 0;
    int n = LogStore_Total(level) - seen[level];
    return n > 0 ? n : 0;
}
