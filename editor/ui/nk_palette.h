#ifndef NK_PALETTE_H
#define NK_PALETTE_H
// The editor's colours, by role, in one place. Every theme (nk_theme.c) fills one EdPal; panels,
// the script editor, the graphs and the 3D view's helpers read their colours from Pal() instead
// of writing numbers, so a new theme is one table and nothing keeps an old grey.
// Role names follow the Catppuccin palette: base is the panel colour, crust the deepest.
#include "ui/nk_config.h"
#include "raylib.h"

typedef struct EdPal {
    struct nk_color crust, mantle, base, surface0, surface1, surface2;   // dark -> light backgrounds
    struct nk_color overlay0, overlay1, subtext, text;                   // faint -> normal text and lines
    struct nk_color accent, red, orange, yellow, green, teal, pink, purple, blue;
    struct nk_color selection;                                          // a picked row or range
    bool light;
} EdPal;

const EdPal *Pal(void);                       // the colours of the theme in use
struct nk_color Pal_Alpha(struct nk_color c, int a);
Color Pal_Raylib(struct nk_color c);          // for the 3D view's helpers (grid, handles, sky)
#endif
