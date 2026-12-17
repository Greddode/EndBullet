// Editor colour themes as Nuklear colour tables. Ticked checkboxes and the chosen radio
// button use the accent colour, so "on" is never mistaken for "off".
#include "ui/nk_panels.h"
#include "app/prefs.h"
#include "ui/nk_config.h"

typedef struct { unsigned char r, g, b; } RGB;

// In enum nk_style_colors order (TEXT .. KNOB_CURSOR_ACTIVE)
static const RGB themes[THEME_COUNT][NK_COLOR_COUNT] = {
    [THEME_DARK] = {
        {200,200,200}, {45,45,48}, {38,38,41}, {64,64,68}, {56,56,60}, {68,68,74}, {80,80,88},
        {32,32,35}, {40,40,44}, {86,146,224}, {45,45,48}, {62,84,120}, {36,36,39}, {104,104,112},
        {124,124,134}, {86,146,224}, {36,36,39}, {33,33,36}, {200,200,200}, {50,50,54},
        {120,120,120}, {86,146,224}, {255,90,80}, {40,40,43}, {84,84,90}, {104,104,112},
        {124,124,134}, {40,40,43}, {36,36,39}, {104,104,112}, {124,124,134}, {86,146,224} },
    [THEME_DARKER] = {
        {214,214,214}, {28,28,30}, {22,22,24}, {50,50,54}, {40,40,44}, {54,54,60}, {66,66,74},
        {16,16,18}, {24,24,27}, {64,160,255}, {28,28,30}, {44,76,124}, {20,20,22}, {90,90,98},
        {110,110,120}, {64,160,255}, {20,20,22}, {18,18,20}, {214,214,214}, {34,34,37},
        {110,110,110}, {64,160,255}, {255,90,80}, {24,24,26}, {70,70,76}, {90,90,98},
        {110,110,120}, {24,24,26}, {20,20,22}, {90,90,98}, {110,110,120}, {64,160,255} },
    [THEME_LIGHT] = {
        {34,34,38}, {228,228,232}, {210,210,216}, {170,170,178}, {244,244,248}, {222,226,236},
        {200,208,224}, {250,250,252}, {236,238,244}, {40,110,210}, {228,228,232}, {176,200,236},
        {205,205,212}, {130,130,140}, {110,110,120}, {40,110,210}, {250,250,252}, {252,252,254},
        {34,34,38}, {240,240,244}, {150,150,150}, {40,110,210}, {220,60,50}, {214,214,220},
        {160,160,168}, {140,140,150}, {120,120,130}, {214,214,220}, {250,250,252}, {130,130,140},
        {110,110,120}, {40,110,210} },
};

void NkTheme_Apply(struct nk_context *ctx, int theme) {
    if (theme < 0 || theme >= THEME_COUNT) theme = THEME_DARK;
    struct nk_color table[NK_COLOR_COUNT];
    for (int i = 0; i < NK_COLOR_COUNT; i++) {
        RGB c = themes[theme][i];
        table[i] = nk_rgb(c.r, c.g, c.b);
    }
    const struct nk_user_font *font = ctx->style.font;
    nk_style_from_table(ctx, table);
    if (font) nk_style_set_font(ctx, font);
    // A ticked box: an accent square inset in the box, wide enough to see at a glance
    ctx->style.checkbox.padding = nk_vec2(3, 3);
    ctx->style.checkbox.border = 1;
    ctx->style.checkbox.border_color = table[NK_COLOR_BORDER];
    ctx->style.option.border = 1;
    ctx->style.option.border_color = table[NK_COLOR_BORDER];
    ctx->style.property.padding = nk_vec2(2, 4);    // narrow number boxes keep room for the value
}

// The colour behind the panels (the gaps between them, the start screen around its window)
void NkTheme_Backdrop(int theme, unsigned char rgb[3]) {
    static const RGB back[THEME_COUNT] = {
        [THEME_DARK] = { 34, 35, 38 }, [THEME_DARKER] = { 12, 12, 14 }, [THEME_LIGHT] = { 196, 198, 206 } };
    if (theme < 0 || theme >= THEME_COUNT) theme = THEME_DARK;
    rgb[0] = back[theme].r; rgb[1] = back[theme].g; rgb[2] = back[theme].b;
}
