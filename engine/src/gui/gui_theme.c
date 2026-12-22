#include "engine/gui_theme.h"
#include "gui/gui_internal.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Themes (gui_theme.h)

static const FieldInfo style_fields[] = {
    REFLECT_FIELD(ThemeStyle, fill, FIELD_COLOR),
    REFLECT_FIELD(ThemeStyle, border, FIELD_COLOR),
    REFLECT_FIELD(ThemeStyle, border_width, FIELD_F32, .min = 0, .max = 32, .step = 0.5f),
    REFLECT_FIELD(ThemeStyle, radius, FIELD_F32, .min = 0, .max = 256, .step = 0.5f),
    REFLECT_FIELD(ThemeStyle, texture, FIELD_ASSET, .tooltip = "A nine-patch picture (empty: the flat box)"),
    REFLECT_FIELD(ThemeStyle, patch_left, FIELD_F32, .min = 0, .max = 4096, .step = 1, .visible_if = "texture",
                  .tooltip = "The corners' size in the picture, pixels"),
    REFLECT_FIELD(ThemeStyle, patch_top, FIELD_F32, .min = 0, .max = 4096, .step = 1, .visible_if = "texture"),
    REFLECT_FIELD(ThemeStyle, patch_right, FIELD_F32, .min = 0, .max = 4096, .step = 1, .visible_if = "texture"),
    REFLECT_FIELD(ThemeStyle, patch_bottom, FIELD_F32, .min = 0, .max = 4096, .step = 1, .visible_if = "texture"),
    REFLECT_FIELD(ThemeStyle, tint, FIELD_COLOR, .visible_if = "texture"),
};
const TypeInfo ThemeStyleType = REFLECT_NAMED_TYPE(ThemeStyle, "ThemeStyle", style_fields, NULL,
                                                   .tooltip = "One box of a theme: a flat fill and border, or a nine-patch picture");

#define STYLE(name) REFLECT_FIELD(Theme, name, FIELD_STRUCT, .type = &ThemeStyleType)
static const FieldInfo theme_fields[] = {
    REFLECT_FIELD(Theme, font, FIELD_ASSET, .tooltip = "A .ttf or .otf file (empty: the built-in font)"),
    REFLECT_FIELD(Theme, font_size, FIELD_F32, .min = 4, .max = 256, .step = 0.5f, .tooltip = "The text size the list, dropdown and tab widgets use"),
    REFLECT_FIELD(Theme, text, FIELD_COLOR), REFLECT_FIELD(Theme, text_dim, FIELD_COLOR),
    REFLECT_FIELD(Theme, text_selected, FIELD_COLOR), REFLECT_FIELD(Theme, accent, FIELD_COLOR, .tooltip = "Ticks, focus, links"),
    STYLE(panel), STYLE(popup), STYLE(button), STYLE(button_hover), STYLE(button_pressed), STYLE(button_disabled),
    STYLE(field), STYLE(field_focus), STYLE(check_box), STYLE(slider_track), STYLE(slider_fill), STYLE(slider_grab),
    STYLE(progress_back), STYLE(progress_fill), STYLE(item_hover), STYLE(item_selected), STYLE(tab), STYLE(tab_active),
    STYLE(scroll_track), STYLE(scroll_grab), STYLE(focus),
};
const TypeInfo ThemeType = REFLECT_NAMED_TYPE(Theme, "Theme", theme_fields, NULL,
                                              .tooltip = "How every widget of a UI looks: colours, boxes, nine-patch pictures and the font");

static ThemeStyle flat(Color fill, Color border, float bw, float radius) {
    ThemeStyle s = { .fill = fill, .border = border, .border_width = bw, .radius = radius, .tint = { 255, 255, 255, 255 } };
    return s;
}

void Theme_Defaults(Theme *t) {
    memset(t, 0, sizeof *t);
    t->font_size = 18;
    t->text = (Color){ 235, 238, 245, 255 };
    t->text_dim = (Color){ 150, 158, 175, 255 };
    t->text_selected = (Color){ 255, 255, 255, 255 };
    t->accent = (Color){ 110, 170, 255, 255 };
    Color none = { 0, 0, 0, 0 }, edge = { 255, 255, 255, 28 };
    t->panel = flat((Color){ 24, 28, 36, 220 }, (Color){ 255, 255, 255, 40 }, 1, 6);
    t->popup = flat((Color){ 28, 32, 42, 245 }, (Color){ 255, 255, 255, 60 }, 1, 5);
    t->button = flat((Color){ 52, 60, 76, 255 }, edge, 1, 5);
    t->button_hover = flat((Color){ 66, 78, 100, 255 }, edge, 1, 5);
    t->button_pressed = flat((Color){ 38, 44, 56, 255 }, edge, 1, 5);
    t->button_disabled = flat((Color){ 52, 60, 76, 128 }, edge, 1, 5);
    t->field = flat((Color){ 20, 23, 30, 230 }, (Color){ 90, 100, 120, 255 }, 1, 4);
    t->field_focus = flat((Color){ 20, 23, 30, 230 }, (Color){ 110, 170, 255, 255 }, 2, 4);
    t->check_box = flat((Color){ 20, 23, 30, 230 }, (Color){ 255, 255, 255, 70 }, 1, 3);
    t->slider_track = flat((Color){ 20, 23, 30, 230 }, none, 0, 99);
    t->slider_fill = flat((Color){ 80, 140, 230, 255 }, none, 0, 99);
    t->slider_grab = flat((Color){ 230, 235, 245, 255 }, none, 0, 99);
    t->progress_back = flat((Color){ 20, 23, 30, 230 }, none, 0, 4);
    t->progress_fill = flat((Color){ 80, 170, 100, 255 }, none, 0, 4);
    t->item_hover = flat((Color){ 255, 255, 255, 22 }, none, 0, 3);
    t->item_selected = flat((Color){ 80, 140, 230, 150 }, none, 0, 3);
    t->tab = flat((Color){ 36, 42, 54, 255 }, edge, 1, 4);
    t->tab_active = flat((Color){ 66, 78, 100, 255 }, edge, 1, 4);
    t->scroll_track = flat((Color){ 255, 255, 255, 14 }, none, 0, 99);
    t->scroll_grab = flat((Color){ 255, 255, 255, 80 }, none, 0, 99);
    t->focus = flat(none, (Color){ 110, 170, 255, 255 }, 2, 6);
}

bool Theme_Load(Theme *t, const char *path) {
    Theme_Defaults(t);
    cJSON *doc = path && path[0] ? VirtualFiles_LoadJSON(path) : NULL;
    if (!doc) return false;
    bool ok = Reflect_FromJSON(&ThemeType, t, doc, NULL, NULL);
    cJSON_Delete(doc);
    return ok;
}

bool Theme_Save(const Theme *t, const char *path) {
    cJSON *doc = Reflect_ToJSON(&ThemeType, t, NULL, NULL);
    char *text = doc ? cJSON_Print(doc) : NULL;
    cJSON_Delete(doc);
    if (!text) return false;
    FILE *f = fopen(path, "wb");
    bool ok = f && fputs(text, f) >= 0 && fputc('\n', f) != EOF;
    if (f && fclose(f) != 0) ok = false;
    if (!ok) Log_Error("Theme: cannot write %s", path);
    free(text);
    return ok;
}

// ---------- The cache ----------

#define THEME_SLOTS 8
typedef struct { char name[128]; Theme theme; long mtime; bool used; double checked; } ThemeSlot;
static ThemeSlot slots[THEME_SLOTS];
static Theme builtin;
static bool  builtin_ready;
static int   next_slot;

const Theme *Gui_Theme(const char *path) {
    if (!builtin_ready) { Theme_Defaults(&builtin); builtin_ready = true; }
    if (!path || !path[0]) return &builtin;
    for (int i = 0; i < THEME_SLOTS; i++) {
        ThemeSlot *s = &slots[i];
        if (!s->used || strcmp(s->name, path) != 0) continue;
        double now = GuiDraw_Time();
        if (now - s->checked > 0.5) {                      // the file changed: load it again
            s->checked = now;
            const char *p = GuiDraw_FullPath(path);
            long m = p ? VirtualFiles_ModTime(p) : 0;
            if (m != s->mtime) { s->mtime = m; Theme_Load(&s->theme, p); }
        }
        return &s->theme;
    }
    ThemeSlot *s = &slots[next_slot++ % THEME_SLOTS];
    snprintf(s->name, sizeof s->name, "%s", path);
    const char *p = GuiDraw_FullPath(path);
    s->mtime = p ? VirtualFiles_ModTime(p) : 0;
    s->used = true;
    s->checked = GuiDraw_Time();
    if (!p || !Theme_Load(&s->theme, p)) {
        Theme_Defaults(&s->theme);
        Log_Warning("UI: cannot read the theme %s; using the built-in one", path);
    }
    return &s->theme;
}
