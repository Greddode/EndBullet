// Editor colour themes as Nuklear colour tables. Ticked checkboxes and the chosen radio
// button use the accent colour, so "on" is never mistaken for "off".
#include "ui/nk_panels.h"
#include "app/prefs.h"
#include "ui/nk_config.h"
#include "ui/nk_palette.h"


#define C(hex) { (((hex) >> 16) & 0xff), (((hex) >> 8) & 0xff), ((hex) & 0xff), 255 }

// Catppuccin Mocha and Dracula are MIT licensed (see docs/third-party-notices.md); the other
// three are this editor's own.
static const EdPal pals[THEME_COUNT] = {
    [THEME_DARK] = {
        C(0x212123), C(0x262629), C(0x2d2d30), C(0x40404a), C(0x44444c), C(0x50505a),
        C(0x787880), C(0x969696), C(0xa8a8b0), C(0xc8c8c8),
        C(0x5692e0), C(0xf06e64), C(0xeb9a50), C(0xe6be5a), C(0x78cd82), C(0x69cdeb), C(0xe17de1), C(0xc678dd), C(0x5692e0),
        C(0x3e5478), false },
    [THEME_DARKER] = {
        C(0x0c0c0e), C(0x121214), C(0x1c1c1e), C(0x32323a), C(0x36363c), C(0x42424a),
        C(0x6e6e78), C(0x8c8c96), C(0xa8a8b0), C(0xd6d6d6),
        C(0x40a0ff), C(0xf06e64), C(0xeb9a50), C(0xe6be5a), C(0x78cd82), C(0x69cdeb), C(0xe17de1), C(0xc678dd), C(0x40a0ff),
        C(0x2c4c7c), false },
    [THEME_LIGHT] = {
        C(0xc4c6ce), C(0xd2d2d8), C(0xe4e4e8), C(0xaaaab2), C(0xdee2ec), C(0xc8d0e0),
        C(0x8c8c96), C(0x6e6e78), C(0x50505a), C(0x222226),
        C(0x286ed2), C(0xdc3c32), C(0xc86e1e), C(0xaa7814), C(0x3c8c3c), C(0x1e8ca0), C(0xaa3caa), C(0x8c3cc8), C(0x286ed2),
        C(0xb0c8ec), true },
    [THEME_CATPPUCCIN] = {   // Mocha
        C(0x11111b), C(0x181825), C(0x1e1e2e), C(0x313244), C(0x45475a), C(0x585b70),
        C(0x6c7086), C(0x7f849c), C(0xa6adc8), C(0xcdd6f4),
        C(0x89b4fa), C(0xf38ba8), C(0xfab387), C(0xf9e2af), C(0xa6e3a1), C(0x94e2d5), C(0xf5c2e7), C(0xcba6f7), C(0x89b4fa),
        C(0x3a4260), false },
    [THEME_DRACULA] = {
        C(0x191a21), C(0x21222c), C(0x282a36), C(0x343746), C(0x44475a), C(0x565a72),
        C(0x6272a4), C(0x8390c0), C(0xb4bcd8), C(0xf8f8f2),
        C(0xbd93f9), C(0xff5555), C(0xffb86c), C(0xf1fa8c), C(0x50fa7b), C(0x8be9fd), C(0xff79c6), C(0xbd93f9), C(0x8be9fd),
        C(0x44475a), false },
};
static int current = THEME_CATPPUCCIN;

const EdPal *Pal(void) { return &pals[current]; }
struct nk_color Pal_Alpha(struct nk_color c, int a) { c.a = (nk_byte)a; return c; }
Color Pal_Raylib(struct nk_color c) { return (Color){ c.r, c.g, c.b, c.a }; }

static struct nk_color mix(struct nk_color a, struct nk_color b, float t) {
    return nk_rgb((int)(a.r + (b.r - a.r) * t), (int)(a.g + (b.g - a.g) * t), (int)(a.b + (b.b - a.b) * t));
}

// The Nuklear colour table of a themed palette, in enum nk_style_colors order
static void table_from_pal(const EdPal *p, struct nk_color t[NK_COLOR_COUNT]) {
    t[NK_COLOR_TEXT] = p->text;            t[NK_COLOR_WINDOW] = p->base;
    t[NK_COLOR_HEADER] = p->mantle;        t[NK_COLOR_BORDER] = p->surface1;
    t[NK_COLOR_BUTTON] = p->surface0;      t[NK_COLOR_BUTTON_HOVER] = p->surface1;
    t[NK_COLOR_BUTTON_ACTIVE] = p->surface2;
    t[NK_COLOR_TOGGLE] = p->crust;         t[NK_COLOR_TOGGLE_HOVER] = p->mantle;
    t[NK_COLOR_TOGGLE_CURSOR] = p->accent;
    t[NK_COLOR_SELECT] = p->base;          t[NK_COLOR_SELECT_ACTIVE] = p->selection;
    t[NK_COLOR_SLIDER] = p->mantle;        t[NK_COLOR_SLIDER_CURSOR] = mix(p->accent, p->base, 0.3f);
    t[NK_COLOR_SLIDER_CURSOR_HOVER] = mix(p->accent, p->base, 0.1f); t[NK_COLOR_SLIDER_CURSOR_ACTIVE] = p->accent;
    t[NK_COLOR_PROPERTY] = p->mantle;      t[NK_COLOR_EDIT] = p->crust;
    t[NK_COLOR_EDIT_CURSOR] = p->text;     t[NK_COLOR_COMBO] = p->surface0;
    t[NK_COLOR_CHART] = p->overlay0;       t[NK_COLOR_CHART_COLOR] = p->accent;
    t[NK_COLOR_CHART_COLOR_HIGHLIGHT] = p->red;
    t[NK_COLOR_SCROLLBAR] = p->mantle;     t[NK_COLOR_SCROLLBAR_CURSOR] = p->surface1;
    t[NK_COLOR_SCROLLBAR_CURSOR_HOVER] = p->surface2; t[NK_COLOR_SCROLLBAR_CURSOR_ACTIVE] = p->overlay0;
    t[NK_COLOR_TAB_HEADER] = p->mantle;    t[NK_COLOR_KNOB] = p->mantle;
    t[NK_COLOR_KNOB_CURSOR] = p->surface2; t[NK_COLOR_KNOB_CURSOR_HOVER] = p->overlay0;
    t[NK_COLOR_KNOB_CURSOR_ACTIVE] = p->accent;
}

static struct nk_color accent, box_off, box_outline;


// A checkbox that shows plainly whether it is on: ticked, the box takes the accent colour
// (outline, a tinted fill and a solid square), so on is never mistaken for off.
bool NkCheckbox(struct nk_context *ctx, const char *label, bool *active) {
    struct nk_style_toggle saved = ctx->style.checkbox;
    if (*active) {
        ctx->style.checkbox.normal = nk_style_item_color(mix(box_off, accent, 0.35f));
        ctx->style.checkbox.hover = nk_style_item_color(mix(box_off, accent, 0.5f));
        ctx->style.checkbox.active = ctx->style.checkbox.hover;
        ctx->style.checkbox.border_color = accent;
        ctx->style.checkbox.padding = nk_vec2(2, 2);
    }
    nk_bool changed = nk_checkbox_label(ctx, label, active);
    ctx->style.checkbox = saved;
    return changed;
}

void NkTheme_Apply(struct nk_context *ctx, int theme) {
    if (theme < 0 || theme >= THEME_COUNT) theme = THEME_CATPPUCCIN;
    struct nk_color table[NK_COLOR_COUNT];
    current = theme;
    table_from_pal(&pals[theme], table);
    const struct nk_user_font *font = ctx->style.font;
    nk_style_from_table(ctx, table);
    if (font) nk_style_set_font(ctx, font);
    // The boxes: an empty one has a clear outline; NkCheckbox fills a ticked one with the accent
    accent = table[NK_COLOR_TOGGLE_CURSOR];
    box_off = table[NK_COLOR_TOGGLE];
    box_outline = nk_rgb((table[NK_COLOR_TEXT].r + table[NK_COLOR_WINDOW].r) / 2,
                         (table[NK_COLOR_TEXT].g + table[NK_COLOR_WINDOW].g) / 2,
                         (table[NK_COLOR_TEXT].b + table[NK_COLOR_WINDOW].b) / 2);
    // Where it carries meaning: the chosen tab, tool and row, section headers, selected text
    const EdPal *pl = &pals[theme];
    ctx->style.selectable.text_normal_active = ctx->style.selectable.text_hover_active =
        ctx->style.selectable.text_pressed_active = pl->accent;
    ctx->style.tab.text = pl->accent;
    // Rows light up under the mouse, and the lists sit a little closer together
    ctx->style.selectable.hover = nk_style_item_color(pl->surface0);
    ctx->style.selectable.pressed = nk_style_item_color(pl->surface1);
    ctx->style.selectable.hover_active = nk_style_item_color(mix(pl->selection, pl->accent, 0.15f));
    ctx->style.window.spacing = nk_vec2(4, 3);
    ctx->style.edit.selected_normal = ctx->style.edit.selected_hover = pl->selection;
    ctx->style.edit.selected_text_normal = ctx->style.edit.selected_text_hover = pl->text;
    // Shapes: rounder, fewer outlines. Levels of background separate things; an outline marks focus.
    struct nk_color none = nk_rgba(0, 0, 0, 0);
    ctx->style.button.border = 0;           ctx->style.button.rounding = 4;
    ctx->style.contextual_button.rounding = 3;  ctx->style.menu_button.rounding = 3;
    ctx->style.selectable.rounding = 4;
    ctx->style.edit.rounding = 4;           ctx->style.edit.border_color = pl->surface0;
    ctx->style.combo.symbol_normal = pl->overlay1; ctx->style.combo.symbol_hover = pl->text; ctx->style.combo.symbol_active = pl->accent;
    ctx->style.combo.button.text_normal = pl->overlay1; ctx->style.combo.button.text_hover = pl->text; ctx->style.combo.button.text_active = pl->accent;
    ctx->style.combo.rounding = 4;          ctx->style.combo.border = 0;
    ctx->style.slider.rounding = 4;         ctx->style.slider.cursor_hover = ctx->style.slider.cursor_normal;
    ctx->style.window.border_color = pl->mantle;
    ctx->style.window.group_border_color = pl->surface0;
    ctx->style.window.popup_border_color = pl->surface1;
    ctx->style.window.rounding = 0;
    ctx->style.tab.background = nk_style_item_color(pl->surface0);
    ctx->style.tab.border = 0;              ctx->style.tab.rounding = 4;
    ctx->style.tab.border_color = none;       // (it is filled square under the rounded bar otherwise)
    struct nk_style_button *fold[4] = { &ctx->style.tab.tab_minimize_button, &ctx->style.tab.tab_maximize_button,
                                        &ctx->style.tab.node_minimize_button, &ctx->style.tab.node_maximize_button };
    for (int i = 0; i < 4; i++) {            // the fold arrow: no box, small, quiet
        fold[i]->normal = fold[i]->hover = fold[i]->active = nk_style_item_color(none);
        fold[i]->border = 0;
        fold[i]->padding = nk_vec2(3, 3);
        fold[i]->text_normal = pl->overlay1; fold[i]->text_hover = pl->text; fold[i]->text_active = pl->accent;
    }
    ctx->style.combo.button.padding = nk_vec2(4, 4);
    ctx->style.tab.padding = nk_vec2(6, 4);
    struct nk_style_property *pr = &ctx->style.property;       // number boxes: soft, with quiet arrows
    pr->border = 0; pr->rounding = 4;
    pr->normal = pr->hover = pr->active = nk_style_item_color(pl->mantle);
    struct nk_style_button *arrows[2] = { &pr->inc_button, &pr->dec_button };
    for (int i = 0; i < 2; i++) {
        arrows[i]->normal = arrows[i]->hover = arrows[i]->active = nk_style_item_color(none);
        arrows[i]->border = 0;
        arrows[i]->text_normal = Pal_Alpha(pl->overlay0, 70); arrows[i]->padding = nk_vec2(3, 3); arrows[i]->text_hover = pl->text; arrows[i]->text_active = pl->accent;
    }
    ctx->style.checkbox.padding = nk_vec2(3, 3);
    ctx->style.checkbox.border = 1;
    ctx->style.checkbox.border_color = box_outline;
    ctx->style.option.border = 1;
    ctx->style.option.border_color = table[NK_COLOR_BORDER];
    ctx->style.property.padding = nk_vec2(2, 4);    // narrow number boxes keep room for the value
}

// The colour behind the panels (the gaps between them, the start screen around its window)
void NkTheme_Backdrop(int theme, unsigned char rgb[3]) {
    if (theme < 0 || theme >= THEME_COUNT) theme = THEME_CATPPUCCIN;
    rgb[0] = pals[theme].crust.r; rgb[1] = pals[theme].crust.g; rgb[2] = pals[theme].crust.b;
}

// A button with a tone of its own (Play green, Stop red): tinted fill, coloured text and outline
bool NkButtonTone(struct nk_context *ctx, const char *label, struct nk_color tone) {
    const EdPal *p = Pal();
    struct nk_style_button saved = ctx->style.button;
    struct nk_style_button *b = &ctx->style.button;
    b->normal = nk_style_item_color(mix(p->surface0, tone, 0.22f));
    b->hover = nk_style_item_color(mix(p->surface0, tone, 0.38f));
    b->active = nk_style_item_color(mix(p->surface0, tone, 0.55f));
    b->border_color = tone;
    b->text_normal = b->text_hover = b->text_active = tone;
    bool pressed = nk_button_label(ctx, label);
    ctx->style.button = saved;
    return pressed;
}

// Tabs: quiet when closed, the open one lifted a level and in the accent colour (the caller keeps and restores selectable)
void NkTabStyle(struct nk_context *ctx) {
    const EdPal *p = Pal();
    struct nk_style_selectable *st = &ctx->style.selectable;
    st->normal = nk_style_item_color(nk_rgba(0, 0, 0, 0));
    st->hover = nk_style_item_color(p->surface0);
    st->pressed = st->hover;
    st->normal_active = st->hover_active = st->pressed_active = nk_style_item_color(p->surface0);
    st->text_normal = p->overlay1; st->text_hover = p->text; st->text_pressed = p->text;
    st->text_normal_active = st->text_hover_active = st->text_pressed_active = p->accent;
    st->rounding = 5;
}
