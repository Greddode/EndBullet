// Pieces in the tile tool (tile_tool.h): hand-made rooms saved as .piece files and put down again.
// The file format is read by the game's engine/lua/pieces.lua; this is the editor's side of it.
#include "viewport/tile_tool.h"
#include "app/editor.h"
#include "engine/log.h"
#include "engine/savefile.h"
#include "engine/vfs.h"
#include "cJSON.h"
#include <ctype.h>
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PIECES_MAX   64
#define PIECE_FOLDER "data/pieces"

typedef struct { int x, y, rot; char tile[48]; } PieceCell;
typedef struct {
    char       name[48];
    int        w, h;
    PieceCell *cells;
    int        count;
} Piece;

static Piece pieces[PIECES_MAX];
static int   piece_n;

static void free_pieces(void) {
    for (int i = 0; i < piece_n; i++) free(pieces[i].cells);
    piece_n = 0;
}

int TileTool_PieceCount(void) { return piece_n; }
const char *TileTool_PieceName(int i) { return i >= 0 && i < piece_n ? pieces[i].name : ""; }

// One legend entry: a tile id, or { "tile", "rot" }
static bool legend_entry(const cJSON *spec, char *tile, size_t size, int *rot) {
    *rot = 0;
    if (cJSON_IsString(spec)) { snprintf(tile, size, "%s", spec->valuestring); return true; }
    const cJSON *t = cJSON_GetObjectItem(spec, "tile");
    if (!cJSON_IsString(t)) return false;                  // a cell with no tile (a mark only)
    snprintf(tile, size, "%s", t->valuestring);
    const cJSON *r = cJSON_GetObjectItem(spec, "rot");
    if (cJSON_IsNumber(r)) *rot = (int)r->valuedouble & 3;
    return true;
}

static bool read_piece(const char *rel, Piece *p) {
    cJSON *j = VirtualFiles_LoadJSON(Project_Path(&ed.project, rel));
    if (!j) return false;
    const cJSON *rows = cJSON_GetObjectItem(j, "rows"), *legend = cJSON_GetObjectItem(j, "legend");
    if (!cJSON_IsArray(rows) || !cJSON_IsObject(legend)) { cJSON_Delete(j); return false; }
    memset(p, 0, sizeof *p);
    const char *slash = strrchr(rel, '/');
    snprintf(p->name, sizeof p->name, "%s", slash ? slash + 1 : rel);
    char *dot = strrchr(p->name, '.');
    if (dot) *dot = 0;
    int y = 0, cap = 0;
    for (const cJSON *row = rows->child; row; row = row->next, y++) {
        if (!cJSON_IsString(row)) continue;
        const char *s = row->valuestring;
        for (int x = 0; s[x]; x++) {
            if (s[x] == ' ') continue;
            char key[2] = { s[x], 0 };
            char tile[48];
            int rot;
            if (!legend_entry(cJSON_GetObjectItem(legend, key), tile, sizeof tile, &rot)) continue;
            if (p->count == cap) {
                cap = cap ? cap * 2 : 64;
                p->cells = realloc(p->cells, (size_t)cap * sizeof *p->cells);
                if (!p->cells) { cJSON_Delete(j); return false; }
            }
            PieceCell *c = &p->cells[p->count++];
            c->x = x; c->y = y; c->rot = rot;
            snprintf(c->tile, sizeof c->tile, "%s", tile);
            if (x + 1 > p->w) p->w = x + 1;
        }
        if (y + 1 > p->h) p->h = y + 1;
    }
    cJSON_Delete(j);
    return p->count > 0;
}

void TileTool_ReloadPieces(void) {
    free_pieces();
    if (!ed.has_project) return;
    char buf[2048];
    snprintf(buf, sizeof buf, "%s", Project_GetString(&ed.project, "pieces", ""));
    for (char *tok = strtok(buf, ","); tok && piece_n < PIECES_MAX; tok = strtok(NULL, ",")) {
        while (*tok == ' ') tok++;
        if (!*tok) continue;
        if (read_piece(tok, &pieces[piece_n])) piece_n++;
        else Log_Warning("Piece %s could not be read", tok);
    }
    if (TileTool_Settings()->piece >= piece_n) TileTool_Settings()->piece = 0;
}

// A cell turned like Grid.set's rot (and pieces.lua): rot quarter turns of a w x h piece
static void turn_cell(int x, int y, int w, int h, int rot, int *ox, int *oy) {
    switch (rot & 3) {
        case 1:  *ox = y;         *oy = w - 1 - x; break;
        case 2:  *ox = w - 1 - x; *oy = h - 1 - y; break;
        case 3:  *ox = h - 1 - y; *oy = x;         break;
        default: *ox = x;         *oy = y;         break;
    }
}

void TileTool_PieceSize(int piece, int *w, int *h) {
    *w = *h = 1;
    if (piece < 0 || piece >= piece_n) return;
    bool odd = TileTool_Settings()->rot & 1;
    *w = odd ? pieces[piece].h : pieces[piece].w;
    *h = odd ? pieces[piece].w : pieces[piece].h;
}

bool TileTool_StampPiece(int piece, int x, int y) {
    if (piece < 0 || piece >= piece_n || !ed.world) return false;
    const Piece *p = &pieces[piece];
    TileToolSettings *s = TileTool_Settings();
    int placed = 0, missing = 0;
    for (int i = 0; i < p->count; i++) {
        const PieceCell *c = &p->cells[i];
        int cx, cy;
        turn_cell(c->x, c->y, p->w, p->h, s->rot, &cx, &cy);
        if (TileTool_PlaceTile(c->tile, x + cx, y + cy, s->floor, c->rot + s->rot)) placed++;
        else {
            // "already that" also returns false: only an unknown tile counts as missing
            int found = 0;
            for (int k = 0; k < TileTool_PaletteCount(); k++) if (strcmp(TileTool_Palette(k)->id, c->tile) == 0) found = 1;
            if (!found) missing++;
        }
    }
    if (missing) Log_Warning("Piece %s: %d cells use tiles that are not in the palette", p->name, missing);
    return placed > 0;
}

// ---------- Saving the selection ----------

typedef struct { char tile[48]; int rot; bool solid; char ch; } LegendKey;

static char next_char(bool solid, bool *used_hash, bool *used_dot, int *letter) {
    if (solid && !*used_hash) { *used_hash = true; return '#'; }
    if (!solid && !*used_dot) { *used_dot = true; return '.'; }
    static const char pool[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    return pool[(*letter)++ % (int)(sizeof pool - 1)];
}

bool TileTool_SavePiece(const char *name_in) {
    TileToolSettings *s = TileTool_Settings();
    if (!ed.has_project || !ed.world || !s->sel_valid) return false;
    char name[48];
    int n = 0;
    for (const char *c = name_in; *c && n < (int)sizeof name - 1; c++)
        if (isalnum((unsigned char)*c) || *c == '_' || *c == '-') name[n++] = *c;
    name[n] = 0;
    if (!n) { Log_Warning("Give the piece a name (letters, digits, - and _)"); return false; }

    int w = s->sel_x2 - s->sel_x1 + 1, h = s->sel_y2 - s->sel_y1 + 1;
    LegendKey keys[64];
    int key_n = 0, letter = 0, tiles = 0;
    bool used_hash = false, used_dot = false;
    cJSON *rows = cJSON_CreateArray();
    for (int y = 0; y < h; y++) {
        char *line = calloc((size_t)w + 1, 1);
        for (int x = 0; x < w; x++) {
            char id[48]; int rot; bool solid;
            if (!TileTool_TileAt(s->sel_x1 + x, s->sel_y1 + y, s->floor, id, sizeof id, &rot, &solid)) { line[x] = ' '; continue; }
            int k = 0;
            while (k < key_n && !(strcmp(keys[k].tile, id) == 0 && keys[k].rot == rot)) k++;
            if (k == key_n) {
                if (key_n >= 64) { line[x] = ' '; continue; }
                snprintf(keys[key_n].tile, sizeof keys[key_n].tile, "%s", id);
                keys[key_n].rot = rot; keys[key_n].solid = solid;
                keys[key_n].ch = next_char(solid, &used_hash, &used_dot, &letter);
                key_n++;
            }
            line[x] = keys[k].ch;
            tiles++;
        }
        cJSON_AddItemToArray(rows, cJSON_CreateString(line));
        free(line);
    }
    if (!tiles) { cJSON_Delete(rows); Log_Warning("The selection has no tiles"); return false; }

    cJSON *root = cJSON_CreateObject(), *legend = cJSON_CreateObject();
    cJSON_AddItemToObject(root, "rows", rows);
    for (int k = 0; k < key_n; k++) {
        char key[2] = { keys[k].ch, 0 };
        if (keys[k].solid || keys[k].rot) {
            cJSON *o = cJSON_CreateObject();
            cJSON_AddStringToObject(o, "tile", keys[k].tile);
            if (keys[k].rot) cJSON_AddNumberToObject(o, "rot", keys[k].rot);
            if (keys[k].solid) cJSON_AddBoolToObject(o, "solid", true);
            cJSON_AddItemToObject(legend, key, o);
        } else {
            cJSON_AddStringToObject(legend, key, keys[k].tile);
        }
    }
    cJSON_AddItemToObject(root, "legend", legend);
    cJSON *tags = cJSON_CreateArray();
    cJSON_AddItemToArray(tags, cJSON_CreateString("room"));
    cJSON_AddItemToObject(root, "tags", tags);
    cJSON_AddNumberToObject(root, "weight", 1);
    cJSON_AddBoolToObject(root, "rotate", true);
    char *text = cJSON_Print(root);
    cJSON_Delete(root);

    char rel[160];
    snprintf(rel, sizeof rel, "%s/%s.piece", PIECE_FOLDER, name);
    SaveFile_MakeFolder(Project_Path(&ed.project, PIECE_FOLDER));
    bool ok = text && SaveFileText(Project_Path(&ed.project, rel), text);
    free(text);
    if (!ok) { Log_Error("Could not write %s", rel); return false; }

    // List it in project.json ("pieces") so the game loads it
    const char *list = Project_GetString(&ed.project, "pieces", "");
    if (!strstr(list, rel)) {
        char joined[2048];
        snprintf(joined, sizeof joined, "%s%s%s", list, list[0] ? ", " : "", rel);
        Project_SetString(&ed.project, "pieces", joined);
        Editor_MarkDirty();
    }
    Log_Info("Saved piece %s (%d x %d, %d tiles)", rel, w, h, tiles);
    TileTool_ReloadPieces();
    return true;
}
