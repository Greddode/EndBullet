#include "engine/loading.h"
#include "gui/gui_internal.h"
#include "eb_platform.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// The loading screen (loading.h).

static struct {
    bool active;
    float progress, shown;
    char name[128], detail[128];
    double begin;
    LoadingStyle style;
    bool styled;
} L;

static void default_style(void) {
    memset(&L.style, 0, sizeof L.style);
    L.style.background = (Color){ 24, 25, 32, 255 };
    L.style.accent = (Color){ 137, 180, 250, 255 };
    L.style.text = (Color){ 205, 214, 244, 255 };
    L.styled = true;
}

LoadingStyle *Loading_Style(void) {
    if (!L.styled) default_style();
    return &L.style;
}
void Loading_ResetStyle(void) { default_style(); }

void Loading_Begin(const char *name) {
    if (!L.styled) default_style();
    L.active = true;
    L.progress = L.shown = 0;
    L.detail[0] = 0;
    snprintf(L.name, sizeof L.name, "%s", name ? name : "");
    L.begin = GetTime();
}

void Loading_Update(float fraction, const char *detail) {
    if (!L.active) return;
    if (fraction < 0) fraction = 0;
    if (fraction > 1) fraction = 1;
    if (fraction > L.progress) L.progress = fraction;        // it never goes back
    if (detail) snprintf(L.detail, sizeof L.detail, "%s", detail);
}

void Loading_End(void) { L.active = false; L.progress = 1; }
bool Loading_Active(void) { return L.active; }
float Loading_Progress(void) { return L.progress; }
const char *Loading_Detail(void) { return L.detail; }
const char *Loading_Name(void) { return L.name; }
double Loading_Elapsed(void) { return L.active ? GetTime() - L.begin : 0; }

void Loading_Draw(int width, int height, float dt) {
    if (!L.active || !L.styled) return;
    const LoadingStyle *s = &L.style;
    if (s->hide) return;
    L.shown += (L.progress - L.shown) * fminf(1.0f, dt * 8.0f);
    if (L.progress >= 1.0f || fabsf(L.progress - L.shown) < 0.002f) L.shown = L.progress;
    float w = (float)width, h = (float)height;
    DrawRectangle(0, 0, width, height, s->background);
    if (s->image[0]) {
        const Texture2D *t = GuiDraw_Texture(s->image);
        if (t && t->id) DrawTexturePro(*t, (Rectangle){ 0, 0, (float)t->width, (float)t->height }, (Rectangle){ 0, 0, w, h }, (Vector2){ 0, 0 }, 0, WHITE);
    }
    float unit = h / 1080.0f;
    if (unit < 0.6f) unit = 0.6f;
    const char *title = s->title[0] ? s->title : L.name;
    if (title[0]) GuiDraw_Text((Rectangle){ 0, h * 0.34f, w, 80 * unit }, title, s->font, 48 * unit, s->text, 1, 1, false, false);
    float bar_w = w * 0.4f, bar_h = 8 * unit;
    Rectangle bar = { (w - bar_w) * 0.5f, h * 0.5f, bar_w, bar_h };
    GuiDraw_Box(bar, GuiDraw_Fade(s->text, 0.15f), (Color){ 0, 0, 0, 0 }, 0, bar_h * 0.5f);
    if (L.shown > 0.001f) GuiDraw_Box((Rectangle){ bar.x, bar.y, bar_w * L.shown, bar_h }, s->accent, (Color){ 0, 0, 0, 0 }, 0, bar_h * 0.5f);
    char line[160];
    if (L.detail[0]) snprintf(line, sizeof line, "%s  %d%%", L.detail, (int)(L.shown * 100.0f + 0.5f));
    else snprintf(line, sizeof line, "%d%%", (int)(L.shown * 100.0f + 0.5f));
    GuiDraw_Text((Rectangle){ 0, bar.y + bar_h + 14 * unit, w, 30 * unit }, line, s->font, 20 * unit, GuiDraw_Fade(s->text, 0.7f), 1, 0, false, false);
    if (s->tip[0]) GuiDraw_Text((Rectangle){ w * 0.15f, h - 90 * unit, w * 0.7f, 40 * unit }, s->tip, s->font, 20 * unit, GuiDraw_Fade(s->text, 0.6f), 1, 1, true, false);
}
