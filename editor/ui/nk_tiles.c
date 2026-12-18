// The Tile Tools panel on Nuklear (the tool itself is tile_tool.c).
#include "ui/nk_panels.h"
#include "app/editor.h"
#include "ui/nk_config.h"
#include <stdio.h>
#include <string.h>

#define ROW 24

static const struct nk_color dim = { 150, 150, 150, 255 };

static void note(struct nk_context *ctx, const char *text) {
    nk_layout_row_dynamic(ctx, ROW - 4, 1);
    nk_label_colored(ctx, text, NK_TEXT_LEFT, dim);
}

void NkTileTools_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    if (!ed.has_project) { note(ctx, "Open a project first"); return; }
    TileToolSettings *s = TileTool_Settings();
    bool active = ed.tool == TOOL_TILES;

    nk_layout_row_dynamic(ctx, ROW, 1);
    if (nk_button_label(ctx, active ? "Painting tiles" : "Use the tile tool")) Viewport_SetTool(TOOL_TILES);

    static const char *modes[] = { "Paint", "Erase", "Rectangle" };
    nk_layout_row_dynamic(ctx, ROW, 3);
    for (int i = 0; i < 3; i++) {
        nk_bool on = s->mode == i;
        if (nk_selectable_label(ctx, modes[i], NK_TEXT_CENTERED, &on) && on) { s->mode = i; Viewport_SetTool(TOOL_TILES); }
    }

    nk_layout_row_dynamic(ctx, ROW, 3);
    char text[48];
    snprintf(text, sizeof text, "Turn: %d°", (s->rot & 3) * 90);
    if (nk_button_label(ctx, text)) s->rot = (s->rot + 1) & 3;
    snprintf(text, sizeof text, "Floor %d", s->floor);
    if (nk_button_label(ctx, "Floor -")) s->floor--;
    if (nk_button_label(ctx, "Floor +")) s->floor++;
    nk_layout_row_dynamic(ctx, ROW - 4, 1);
    nk_label_colored(ctx, text, NK_TEXT_LEFT, dim);

    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_bool grid = s->show_grid;
    if (nk_checkbox_label(ctx, "Show cell outlines", &grid)) s->show_grid = grid;

    float cell = s->cell, fh = s->floor_height;
    nk_layout_row_dynamic(ctx, ROW, 2);
    nk_property_float(ctx, "Cell size", 0.25f, &cell, 20.0f, 0.25f, 0.05f);
    nk_property_float(ctx, "Floor height", 0.5f, &fh, 40.0f, 0.5f, 0.1f);
    if (cell != s->cell || fh != s->floor_height) {
        s->cell = cell; s->floor_height = fh;
        TileTool_SettingsChanged();
    }

    nk_layout_row_dynamic(ctx, ROW, 1);
    if (nk_button_label(ctx, "Reload tiles from content files")) TileTool_Reload();

    // ---- Pieces: hand-made rooms ----
    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_label(ctx, "Pieces (rooms and vaults)", NK_TEXT_LEFT);
    nk_layout_row_dynamic(ctx, ROW, 2);
    {
        nk_bool on = s->mode == TILE_SELECT;
        if (nk_selectable_label(ctx, "Select cells", NK_TEXT_CENTERED, &on) && on) { s->mode = TILE_SELECT; Viewport_SetTool(TOOL_TILES); }
        bool has_pieces = TileTool_PieceCount() > 0;
        on = s->mode == TILE_PIECE;
        if (nk_selectable_label(ctx, "Put down piece", NK_TEXT_CENTERED, &on) && on && has_pieces) { s->mode = TILE_PIECE; Viewport_SetTool(TOOL_TILES); }
    }
    static char piece_name[48] = "room";
    nk_layout_row_dynamic(ctx, ROW, 1);
    nk_edit_string_zero_terminated(ctx, NK_EDIT_FIELD, piece_name, sizeof piece_name, nk_filter_default);
    nk_layout_row_dynamic(ctx, ROW, 1);
    if (nk_button_label(ctx, s->sel_valid ? "Save selection as piece" : "Save selection as piece (select cells first)") && s->sel_valid)
        TileTool_SavePiece(piece_name);
    for (int i = 0; i < TileTool_PieceCount(); i++) {
        nk_layout_row_dynamic(ctx, ROW, 1);
        nk_bool on = s->mode == TILE_PIECE && s->piece == i;
        if (nk_selectable_label(ctx, TileTool_PieceName(i), NK_TEXT_LEFT, &on) && on) {
            s->piece = i; s->mode = TILE_PIECE; Viewport_SetTool(TOOL_TILES);
        }
    }
    note(ctx, "A piece's doors are its walkable cells on the edge. R turns it.");

    int n = TileTool_PaletteCount();
    if (n == 0) {
        note(ctx, "No tiles yet. Add content files to project.json:");
        note(ctx, "  \"content\": \"data/tiles.json\"");
        note(ctx, "with { \"tile\": { \"wall\": { \"solid\": true } } }");
        return;
    }
    for (int i = 0; i < n; i++) {
        const TilePaletteEntry *t = TileTool_Palette(i);
        char label[128];
        snprintf(label, sizeof label, "%s%s%s", t->name, strcmp(t->name, t->id) ? "  (" : "", strcmp(t->name, t->id) ? t->id : "");
        if (strcmp(t->name, t->id)) strncat(label, ")", sizeof label - strlen(label) - 1);
        if (t->solid) strncat(label, "  [solid]", sizeof label - strlen(label) - 1);
        nk_layout_row_dynamic(ctx, ROW, 1);
        nk_bool on = s->selected == i;
        if (nk_selectable_label(ctx, label, NK_TEXT_LEFT, &on) && on) {
            s->selected = i;
            if (s->mode == TILE_ERASE) s->mode = TILE_PAINT;
            Viewport_SetTool(TOOL_TILES);
        }
    }
}
