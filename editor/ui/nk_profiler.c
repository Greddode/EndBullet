#include "ui/nk_panels.h"
#include "ui/nk_dock.h"
#include "ui/nk_config.h"
#include "engine/profiler.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_nuklear.h"

// The Profiler panel (engine/profiler.h): a graph of the last frames (the whole frame behind,
// the frame's own work in front), then every timed zone with its average and worst time over
// the last second. Zones are inclusive, so they add up to more than the frame when nested.
// Freeze stops the picture to read it; Copy puts the report on the clipboard.

#define WINDOW 60                   // frames in the table's average (about a second)
#define GRAPH_H 84

static bool frozen;
static float shot_frame[PROFILE_HISTORY], shot_work[PROFILE_HISTORY];
static float shot_zone[PROFILE_MAX_ZONES][PROFILE_HISTORY];
static int   shot_count, shot_zones;
static char  names[PROFILE_MAX_ZONES][32];

// The numbers drawn: the live history, or the copy taken when frozen
static float v_frame(int back) { return frozen ? (back < shot_count ? shot_frame[back] : 0) : Profiler_FrameMs(back); }
static float v_work(int back) { return frozen ? (back < shot_count ? shot_work[back] : 0) : Profiler_WorkMs(back); }
static float v_zone(int z, int back) { return frozen ? (back < shot_count ? shot_zone[z][back] : 0) : Profiler_ZoneMs(z, back); }
static int   v_count(void) { return frozen ? shot_count : Profiler_HistoryCount(); }
static int   v_zones(void) { return frozen ? shot_zones : Profiler_ZoneCount(); }
static const char *v_name(int z) { return frozen ? names[z] : Profiler_ZoneName(z); }

static void freeze(void) {
    shot_count = Profiler_HistoryCount();
    shot_zones = Profiler_ZoneCount();
    for (int i = 0; i < shot_count; i++) {
        shot_frame[i] = Profiler_FrameMs(i);
        shot_work[i] = Profiler_WorkMs(i);
        for (int z = 0; z < shot_zones; z++) shot_zone[z][i] = Profiler_ZoneMs(z, i);
    }
    for (int z = 0; z < shot_zones; z++) snprintf(names[z], sizeof names[z], "%s", Profiler_ZoneName(z));
    frozen = true;
}

static float avg_zone(int z, int n) {
    if (n > v_count()) n = v_count();
    double s = 0;
    for (int i = 0; i < n; i++) s += v_zone(z, i);
    return n > 0 ? (float)(s / n) : 0;
}

static float max_zone(int z, int n) {
    if (n > v_count()) n = v_count();
    float m = 0;
    for (int i = 0; i < n; i++) if (v_zone(z, i) > m) m = v_zone(z, i);
    return m;
}

static float order_avg[PROFILE_MAX_ZONES];
static int by_average(const void *a, const void *b) {
    float x = order_avg[*(const int *)a], y = order_avg[*(const int *)b];
    return x < y ? 1 : x > y ? -1 : 0;
}

static void graph(struct nk_context *ctx) {
    nk_layout_row_dynamic(ctx, GRAPH_H, 1);
    struct nk_rect r;
    if (nk_widget(&r, ctx) == NK_WIDGET_INVALID) return;
    struct nk_command_buffer *cv = nk_window_get_canvas(ctx);
    nk_fill_rect(cv, r, 2, nk_rgb(24, 24, 27));
    int n = v_count();
    float top = 33.4f;                                  // 30 fps at the top
    for (int i = 0; i < n; i++) if (v_frame(i) > top) top = v_frame(i) * 1.1f;
    float slot = r.w / PROFILE_HISTORY;
    for (int i = 0; i < n; i++) {
        float x = r.x + r.w - slot * (i + 1);
        float fh = v_frame(i) / top * r.h, wh = v_work(i) / top * r.h;
        if (fh > r.h) fh = r.h;
        if (wh > r.h) wh = r.h;
        nk_fill_rect(cv, nk_rect(x, r.y + r.h - fh, slot > 1.5f ? slot - 0.5f : slot, fh), 0, nk_rgb(70, 74, 92));
        nk_fill_rect(cv, nk_rect(x, r.y + r.h - wh, slot > 1.5f ? slot - 0.5f : slot, wh), 0, nk_rgb(86, 146, 224));
    }
    static const float marks[] = { 16.67f, 33.33f };    // 60 and 30 fps
    static const char *labels[] = { "60 fps", "30 fps" };
    const struct nk_user_font *font = ctx->style.font;
    for (int m = 0; m < 2; m++) {
        if (marks[m] >= top) continue;
        float y = r.y + r.h - marks[m] / top * r.h;
        nk_stroke_line(cv, r.x, y, r.x + r.w, y, 1, nk_rgba(230, 190, 90, 120));
        nk_draw_text(cv, nk_rect(r.x + 4, y + 1, 60, font->height), labels[m], (int)strlen(labels[m]), font,
                     nk_rgba(0, 0, 0, 0), nk_rgba(230, 190, 90, 200));
    }
}

void NkProfiler_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    char line[160];
    int n = v_count() < WINDOW ? v_count() : WINDOW;
    double fa = 0, wa = 0;
    for (int i = 0; i < n; i++) { fa += v_frame(i); wa += v_work(i); }
    if (n) { fa /= n; wa /= n; }

    nk_layout_row_template_begin(ctx, 26);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_push_static(ctx, 76);
    nk_layout_row_template_push_static(ctx, 56);
    nk_layout_row_template_push_static(ctx, 56);
    nk_layout_row_template_end(ctx);
    snprintf(line, sizeof line, "%.1f ms a frame (%.0f fps), %.1f ms of work%s", fa, fa > 0 ? 1000.0 / fa : 0.0, wa,
             Profiler_Enabled() ? "" : "   (off)");
    nk_label(ctx, line, NK_TEXT_LEFT);
    if (nk_button_label(ctx, frozen ? "Resume" : "Freeze")) { if (frozen) frozen = false; else freeze(); }
    if (nk_button_label(ctx, "Copy")) {
        char report[4096];
        if (frozen) {
            int at = snprintf(report, sizeof report, "Frozen, %d frames\n", shot_count);
            for (int z = 0; z < shot_zones && at < (int)sizeof report; z++)
                at += snprintf(report + at, sizeof report - (size_t)at, "  %-24s avg %7.3f ms   max %7.3f ms\n", names[z],
                               avg_zone(z, WINDOW), max_zone(z, WINDOW));
        } else {
            Profiler_Report(report, sizeof report, WINDOW);
        }
        SetClipboardText(report);
    }
    if (nk_button_label(ctx, "Clear")) { Profiler_Reset(); frozen = false; }

    graph(ctx);

    int zones = v_zones(), order[PROFILE_MAX_ZONES];
    for (int z = 0; z < zones; z++) { order[z] = z; order_avg[z] = avg_zone(z, WINDOW); }
    qsort(order, (size_t)zones, sizeof order[0], by_average);

    nk_layout_row_template_begin(ctx, 20);
    nk_layout_row_template_push_static(ctx, 150);
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_push_static(ctx, 62);
    nk_layout_row_template_push_static(ctx, 62);
    nk_layout_row_template_push_static(ctx, 40);
    nk_layout_row_template_end(ctx);
    nk_label_colored(ctx, "Zone", NK_TEXT_LEFT, nk_rgb(140, 140, 150));
    nk_spacing(ctx, 1);
    nk_label_colored(ctx, "avg ms", NK_TEXT_RIGHT, nk_rgb(140, 140, 150));
    nk_label_colored(ctx, "max ms", NK_TEXT_RIGHT, nk_rgb(140, 140, 150));
    nk_label_colored(ctx, "calls", NK_TEXT_RIGHT, nk_rgb(140, 140, 150));
    float scale = fa > 1.0 ? (float)fa : 1.0f;
    for (int k = 0; k < zones; k++) {
        int z = order[k];
        nk_layout_row_template_begin(ctx, 20);
        nk_layout_row_template_push_static(ctx, 150);
        nk_layout_row_template_push_dynamic(ctx);
        nk_layout_row_template_push_static(ctx, 62);
        nk_layout_row_template_push_static(ctx, 62);
        nk_layout_row_template_push_static(ctx, 40);
        nk_layout_row_template_end(ctx);
        nk_label(ctx, v_name(z), NK_TEXT_LEFT);
        struct nk_rect r;
        if (nk_widget(&r, ctx) != NK_WIDGET_INVALID) {
            float frac = order_avg[z] / scale;
            nk_fill_rect(nk_window_get_canvas(ctx), nk_rect(r.x, r.y + 5, (frac > 1 ? 1 : frac) * r.w, r.h - 10), 2, nk_rgb(86, 146, 224));
        }
        snprintf(line, sizeof line, "%.3f", order_avg[z]);
        nk_label(ctx, line, NK_TEXT_RIGHT);
        snprintf(line, sizeof line, "%.3f", max_zone(z, WINDOW));
        nk_label(ctx, line, NK_TEXT_RIGHT);
        int calls = frozen ? 0 : Profiler_ZoneCalls(z, 0);
        snprintf(line, sizeof line, frozen ? "-" : "%d", calls);
        nk_label(ctx, line, NK_TEXT_RIGHT);
    }
    if (!zones) {
        nk_layout_row_dynamic(ctx, 22, 1);
        nk_label_colored(ctx, "No frames timed yet.", NK_TEXT_LEFT, nk_rgb(140, 140, 150));
    }
}

void NkProfiler_Show(void) { NkDock_Show(NkDock_Find("profiler")); }
