// The Tile Map panel and painting in the 2D view (engine/tilemap.h): pick a tile in the
// panel, turn on Paint, and draw on the selected entity's map. Each stroke is one undo
// step and is written to the .tilemap file as it ends.
#include "viewport/tile_paint.h"
#include "ui/nk_palette.h"
#include "ui/nk_panels.h"
#include "ui/nk_dock.h"
#include "app/editor.h"
#include "undo/command.h"
#include "engine/draw3d.h"
#include "engine/render.h"
#include "engine/savefile.h"
#include "engine/tilemap.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui/nk_config.h"
#include "sokol_app.h"
#include "sokol_gfx.h"
#include "sokol_nuklear.h"

typedef enum { PAINT_BRUSH, PAINT_ERASE, PAINT_RECT, PAINT_FILL } PaintTool;

static bool      painting;              // the view paints instead of picking
static PaintTool tool;
static int       picked;                // tile
static bool      autotile;

// ---------- Changes and undo ----------

typedef struct { int x, y, before, after; } Change;
typedef struct { char map[128]; Change *list; int n, cap; } Stroke;

static Stroke stroke;

static void write_map(const char *name) {
    TileData *d = TileMaps_Data(name);
    if (!d) return;
    const char *path = TileMaps_FullPath(name);
    char folder[1200];
    snprintf(folder, sizeof folder, "%s", GetDirectoryPath(path));
    if (!SaveFile_MakeFolder(folder) || !TileData_Save(d, path)) Log_Error("Tile map: cannot write %s", path);
}

static void apply(const Stroke *s, bool after) {
    TileData *d = TileMaps_Data(s->map);
    for (int i = 0; d && i < s->n; i++) {
        const Change *c = &s->list[after ? i : s->n - 1 - i];
        TileData_Set(d, c->x, c->y, after ? c->after : c->before);
    }
    write_map(s->map);
}

static bool stroke_redo(void *d) { apply(d, true); return true; }
static void stroke_undo(void *d) { apply(d, false); }
static void stroke_free(void *d) { free(((Stroke *)d)->list); }
static long long stroke_bytes(const void *d) { return (long long)((const Stroke *)d)->cap * (long long)sizeof(Change); }
static const CommandType stroke_cmd = { "Paint tiles", NULL, stroke_redo, stroke_undo, NULL, stroke_free, stroke_bytes };

static void change(TileData *d, int x, int y, int tile) {
    int before = TileData_Get(d, x, y);
    if (!TileData_Set(d, x, y, tile)) return;
    if (stroke.n == stroke.cap) {
        int cap = stroke.cap ? stroke.cap * 2 : 64;
        Change *grown = realloc(stroke.list, sizeof *grown * (size_t)cap);
        if (!grown) return;
        stroke.list = grown; stroke.cap = cap;
    }
    stroke.list[stroke.n++] = (Change){ x, y, before, tile };
}

static void end_stroke(void) {
    if (!stroke.n) return;
    write_map(stroke.map);
    Command_Record(&stroke_cmd, &stroke, sizeof stroke, false);    // the history owns the list now
    stroke.list = NULL;
    stroke.n = stroke.cap = 0;
}

// ---------- Putting tiles down ----------

// The autotile of group g at x, y, by which neighbours are in the group
static void settle(const TileSet *set, TileData *d, int g, int x, int y) {
    if (TileSet_AutotileOf(set, TileData_Get(d, x, y)) != g) return;
    int mask = (TileSet_AutotileOf(set, TileData_Get(d, x, y + 1)) == g ? 1 : 0) | (TileSet_AutotileOf(set, TileData_Get(d, x + 1, y)) == g ? 2 : 0) |
               (TileSet_AutotileOf(set, TileData_Get(d, x, y - 1)) == g ? 4 : 0) | (TileSet_AutotileOf(set, TileData_Get(d, x - 1, y)) == g ? 8 : 0);
    if (set->autotiles[g].tiles[mask] >= 0) change(d, x, y, set->autotiles[g].tiles[mask]);
}

static void put(const TileSet *set, TileData *d, int x, int y, int tile) {
    int old = TileSet_AutotileOf(set, TileData_Get(d, x, y));
    int group = autotile ? TileSet_AutotileOf(set, tile) : -1;
    change(d, x, y, tile);                              // settle() then picks the group's shape
    const int near[5][2] = { { 0, 0 }, { 0, 1 }, { 1, 0 }, { 0, -1 }, { -1, 0 } };
    for (int i = 0; i < 5; i++) {
        if (group >= 0) settle(set, d, group, x + near[i][0], y + near[i][1]);
        if (old >= 0 && old != group && i) settle(set, d, old, x + near[i][0], y + near[i][1]);
    }
}

#define FILL_MOST 16384

// The area of the same tile around x, y; empty space fills only within the map's chunks
static void flood(const TileSet *set, TileData *d, int x, int y, int tile) {
    int old = TileData_Get(d, x, y);
    if (old == tile || !d->chunk_count) return;
    int min_x = d->chunks[0]->x, max_x = min_x, min_y = d->chunks[0]->y, max_y = min_y;
    for (int i = 1; i < d->chunk_count; i++) {
        const TileChunk *c = d->chunks[i];
        min_x = c->x < min_x ? c->x : min_x;
        max_x = c->x > max_x ? c->x : max_x;
        min_y = c->y < min_y ? c->y : min_y;
        max_y = c->y > max_y ? c->y : max_y;
    }
    min_x *= TILE_CHUNK; min_y *= TILE_CHUNK;
    max_x = max_x * TILE_CHUNK + TILE_CHUNK - 1; max_y = max_y * TILE_CHUNK + TILE_CHUNK - 1;
    static int queue[FILL_MOST][2];
    int n = 0;
    queue[n][0] = x; queue[n][1] = y; n++;
    put(set, d, x, y, tile);
    if (TileData_Get(d, x, y) == old) return;
    for (int at = 0; at < n; at++) {
        const int step[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
        for (int i = 0; i < 4 && n < FILL_MOST; i++) {
            int nx = queue[at][0] + step[i][0], ny = queue[at][1] + step[i][1];
            if (nx < min_x || nx > max_x || ny < min_y || ny > max_y || TileData_Get(d, nx, ny) != old) continue;
            put(set, d, nx, ny, tile);
            queue[n][0] = nx; queue[n][1] = ny; n++;
        }
    }
}

// ---------- In the view ----------

static bool dragging;
static int  from_x, from_y, at_x, at_y;
static bool at_valid;

static const CTileMap *target(Entity *entity) {
    Entity e = Selection_Primary();
    if (entity) *entity = e;
    return e && ed.world ? World_GetRaw(ed.world, e, World_FindComponent(ed.world, "TileMap")) : NULL;
}

bool TilePaint_Active(void) { return painting && target(NULL) != NULL; }
void TilePaint_Stop(void) { painting = false; dragging = false; end_stroke(); }
bool TilePaint_CanStart(void) { return target(NULL) != NULL; }
void TilePaint_Start(void) {
    NkDock_ShowWith(NkDock_Find("tilemap"), NkDock_Find("inspector"), false);
    painting = true;
    Viewport_Set2D(true);
}

void TilePaint_Frame(bool hovered) {
    Entity e;
    const CTileMap *m = target(&e);
    if (!m) return;
    TileMaps_SetRoot(ed.project.root);
    const TileSet *set = TileMaps_Set(m->tileset);
    TileData *d = TileMaps_Data(m->map);
    if (IsKeyPressed(KEY_ESCAPE)) { TilePaint_Stop(); return; }
    Ray ray = Viewport_MouseRay();
    at_valid = (hovered || dragging) && TileMap_CellAt(ed.world, e, (Vector3){ ray.position.x, ray.position.y, Scene_WorldPosition(ed.world, e).z }, &at_x, &at_y);
    if (!set || !d || !at_valid) { if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) { dragging = false; end_stroke(); } return; }
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    PaintTool now = shift && tool == PAINT_BRUSH ? PAINT_ERASE : tool;
    if (hovered && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        end_stroke();
        snprintf(stroke.map, sizeof stroke.map, "%s", m->map);
        dragging = true;
        from_x = at_x; from_y = at_y;
        if (now == PAINT_FILL) flood(set, d, at_x, at_y, picked);
    }
    if (!dragging) return;
    if (now == PAINT_BRUSH || now == PAINT_ERASE) {                 // the line since last frame, no gaps
        int steps = abs(at_x - from_x) > abs(at_y - from_y) ? abs(at_x - from_x) : abs(at_y - from_y);
        for (int i = 0; i <= steps && i < 4096; i++) {
            float t = steps ? (float)i / (float)steps : 0;
            put(set, d, (int)lroundf(Lerp((float)from_x, (float)at_x, t)), (int)lroundf(Lerp((float)from_y, (float)at_y, t)),
                now == PAINT_ERASE ? -1 : picked);
        }
        from_x = at_x; from_y = at_y;
    }
    if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) return;
    if (now == PAINT_RECT) {
        int x0 = from_x < at_x ? from_x : at_x, x1 = from_x < at_x ? at_x : from_x;
        int y0 = from_y < at_y ? from_y : at_y, y1 = from_y < at_y ? at_y : from_y;
        if ((long)(x1 - x0 + 1) * (y1 - y0 + 1) <= FILL_MOST)
            for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) put(set, d, x, y, shift ? -1 : picked);
    }
    dragging = false;
    end_stroke();
}

void TilePaint_Draw3D(void) {
    Entity e;
    const CTileMap *m = target(&e);
    if (!painting || !m || !at_valid) return;
    Matrix world = Scene_WorldMatrix(ed.world, e);
    bool rect = dragging && tool == PAINT_RECT;
    float x0 = (float)(rect && from_x < at_x ? from_x : at_x) * m->cell, x1 = (float)((rect && from_x > at_x ? from_x : at_x) + 1) * m->cell;
    float y0 = (float)(rect && from_y < at_y ? from_y : at_y) * m->cell, y1 = (float)((rect && from_y > at_y ? from_y : at_y) + 1) * m->cell;
    Vector3 k[4] = { { x0, y0, 0 }, { x1, y0, 0 }, { x1, y1, 0 }, { x0, y1, 0 } };
    for (int i = 0; i < 4; i++) k[i] = Vector3Transform(k[i], world);
    for (int i = 0; i < 4; i++) Draw3D_Line(k[i], k[(i + 1) % 4], Pal_Raylib(Pal_Alpha(Pal()->text, 230)));
}

// ---------- The panel ----------

static Texture2D   picture;
static snk_image_t picture_snk;
static char        picture_path[1200];

static void close_picture(void) {
    if (picture.id) { snk_destroy_image(picture_snk); UnloadTexture(picture); }
    picture = (Texture2D){ 0 };
    picture_path[0] = 0;
}

static void load_picture(const char *texture) {
    const char *path = texture[0] ? TileMaps_FullPath(texture) : "";
    if (strcmp(path, picture_path) == 0) return;
    close_picture();
    snprintf(picture_path, sizeof picture_path, "%s", path);
    if (!path[0] || !FileExists(path)) return;
    picture = LoadTexture(picture_path);
    if (!picture.id) return;
    SetTextureFilter(picture, TEXTURE_FILTER_POINT);
    uint32_t view = 0, sampler = 0;
    if (!Render_NativeImage((RenderImage){ picture.id }, &view, &sampler)) { UnloadTexture(picture); picture = (Texture2D){ 0 }; return; }
    picture_snk = snk_make_image(&(snk_image_desc_t){ .texture_view = { view }, .sampler = { sampler } });
}

void TilePaint_CloseAll(void) {
    painting = dragging = false;
    stroke.n = 0;                                  // the history goes with the project
    close_picture();
}

// Sets a text field of the selected map, as one undo step
static void set_field(Entity e, char *field, size_t size, const char *value) {
    ComponentId id = World_FindComponent(ed.world, "TileMap");
    CTileMap *m = World_GetRaw(ed.world, e, id);
    CTileMap before = *m;
    snprintf(field, size, "%s", value);
    History_Values(e, id, &before, m, sizeof *m);
}

void TilePaint_NewMap(Vector3 at) {
    if (!ed.world) return;
    char map[128];
    for (int i = 1; i < 1000; i++) {
        snprintf(map, sizeof map, "assets/tilemaps/map%d.tilemap", i);
        if (!FileExists(Project_Path(&ed.project, map))) break;
    }
    char set[128] = "";
    FilePathList found = LoadDirectoryFilesEx(Project_Path(&ed.project, "assets"), ".tileset", true);
    size_t root = strlen(ed.project.root);
    if (found.count && strlen(found.paths[0]) > root) snprintf(set, sizeof set, "%s", found.paths[0] + root + 1);
    UnloadDirectoryFiles(found);
    SceneEdit_CreateTileMap(set, map, at);
    TileMaps_SetRoot(ed.project.root);
    write_map(map);                                // there from the start, so no other map takes the name
    NkDock_ShowWith(NkDock_Find("tilemap"), NkDock_Find("inspector"), false);
}

void TilePaint_NewSet(const char *image) {
    char rel[256];
    const char *dot = strrchr(image, '.');
    int stem = dot ? (int)(dot - image) : (int)strlen(image);
    if (snprintf(rel, sizeof rel, "%.*s.tileset", stem, image) >= (int)sizeof rel) return;
    if (FileExists(Project_Path(&ed.project, rel))) { Log_Warning("Tile set: %s is there already", rel); return; }
    static TileSet set;
    set = (TileSet){ .columns = 1, .rows = 1 };
    snprintf(set.texture, sizeof set.texture, "%s", image);
    Image picture_file = LoadImage(Project_Path(&ed.project, image));
    if (picture_file.width >= 32) set.columns = picture_file.width / 16;       // a guess: 16 pixel tiles
    if (picture_file.height >= 32) set.rows = picture_file.height / 16;
    UnloadImage(picture_file);
    if (TileSet_Save(&set, Project_Path(&ed.project, rel))) Files_Refresh();
}

void NkTileMap_Panel(struct nk_context *ctx, void *user) {
    (void)user;
    if (!ed.has_project || !ed.world) return;
    TileMaps_SetRoot(ed.project.root);
    Entity e;
    const CTileMap *m = target(&e);
    if (!m) {
        nk_layout_row_dynamic(ctx, 48, 1);
        nk_label_wrap(ctx, "Select an entity with a TileMap to paint on it.");
        nk_layout_row_dynamic(ctx, 26, 1);
        if (nk_button_label(ctx, "New tile map")) TilePaint_NewMap(Viewport_PlacePoint());
        return;
    }
    CTileMap *edit = World_GetRaw(ed.world, e, World_FindComponent(ed.world, "TileMap"));
    nk_layout_row_dynamic(ctx, 24, 1);
    static FilePathList sets;
    static double listed = -10;
    if (GetTime() - listed > 2) {
        if (listed >= 0) UnloadDirectoryFiles(sets);
        sets = LoadDirectoryFilesEx(Project_Path(&ed.project, "assets"), ".tileset", true);
        listed = GetTime();
    }
    size_t root = strlen(ed.project.root);
    if (nk_combo_begin_label(ctx, m->tileset[0] ? m->tileset : "Pick a tile set", NkDropSize(ctx, nk_widget_width(ctx), 200))) {
        nk_layout_row_dynamic(ctx, 22, 1);
        for (unsigned i = 0; i < sets.count; i++) {
            if (strlen(sets.paths[i]) <= root) continue;
            const char *rel = sets.paths[i] + root + 1;
            if (nk_combo_item_label(ctx, rel, NK_TEXT_LEFT)) set_field(e, edit->tileset, sizeof edit->tileset, rel);
        }
        nk_combo_end(ctx);
    }
    TileSet *set = TileMaps_Set(m->tileset);
    if (!set) {
        nk_layout_row_dynamic(ctx, 60, 1);
        nk_label_wrap(ctx, "Make one from a picture of tiles: right click it in Files > New tile set.");
        return;
    }
    nk_layout_row_dynamic(ctx, 26, 1);
    nk_bool on = painting;
    if (nk_selectable_label(ctx, on ? "Painting (Esc stops)" : "Paint", NK_TEXT_CENTERED, &on)) {
        painting = on;
        if (painting) Viewport_Set2D(true);
        else TilePaint_Stop();
    }
    static const char *names[] = { "Brush", "Erase", "Rect", "Fill" };
    nk_layout_row_dynamic(ctx, 24, 4);
    for (int i = 0; i < 4; i++) {
        nk_bool is = tool == (PaintTool)i;
        if (nk_selectable_label(ctx, names[i], NK_TEXT_CENTERED, &is)) tool = (PaintTool)i;
    }

    bool changed = false;
    load_picture(set->texture);
    if (picked >= set->columns * set->rows) picked = 0;
    if (picture.id) {
        float width = nk_window_get_content_region(ctx).w - 24;
        float scale = width / (float)picture.width;
        nk_layout_row_static(ctx, (float)picture.height * scale, (int)((float)picture.width * scale), 1);
        struct nk_rect r = nk_widget_bounds(ctx);
        bool clicked = nk_input_is_mouse_click_down_in_rect(&ctx->input, NK_BUTTON_LEFT, r, nk_true);
        nk_image(ctx, (struct nk_image){ .handle = snk_nkhandle(picture_snk), .w = (nk_ushort)picture.width, .h = (nk_ushort)picture.height,
                                         .region = { 0, 0, (nk_ushort)picture.width, (nk_ushort)picture.height } });
        struct nk_command_buffer *canvas = nk_window_get_canvas(ctx);
        float fw = r.w / (float)set->columns, fh = r.h / (float)set->rows;
        if (clicked) {
            int x = (int)((ctx->input.mouse.pos.x - r.x) / fw), y = (int)((ctx->input.mouse.pos.y - r.y) / fh);
            if (x >= 0 && x < set->columns && y >= 0 && y < set->rows) picked = y * set->columns + x;
        }
        for (int i = 0; i < set->columns * set->rows && i < 1024; i++) {
            struct nk_rect cell = nk_rect(r.x + (float)(i % set->columns) * fw, r.y + (float)(i / set->columns) * fh, fw, fh);
            nk_stroke_rect(canvas, cell, 0, 1, Pal_Alpha(Pal()->text, 60));
            if (TileSet_Solid(set, i)) nk_fill_circle(canvas, nk_rect(cell.x + 2, cell.y + 2, 6, 6), Pal()->red);
        }
        nk_stroke_rect(canvas, nk_rect(r.x + (float)(picked % set->columns) * fw, r.y + (float)(picked / set->columns) * fh, fw, fh),
                       0, 3, Pal()->yellow);
    }
    nk_layout_row_dynamic(ctx, 24, 1);
    nk_bool solid = TileSet_Solid(set, picked);
    char label[96];
    snprintf(label, sizeof label, "Tile %d is solid", picked);
    nk_checkbox_label(ctx, label, &solid);
    if (solid != TileSet_Solid(set, picked)) { TileSet_SetSolid(set, picked, solid); changed = true; }
    int columns = set->columns, rows = set->rows;
    nk_layout_row_dynamic(ctx, 24, 2);
    nk_property_int(ctx, "Columns", 1, &set->columns, 64, 1, 0.2f);
    nk_property_int(ctx, "Rows", 1, &set->rows, 64, 1, 0.2f);
    if (columns != set->columns || rows != set->rows) changed = true;

    int group = TileSet_AutotileOf(set, picked);
    nk_layout_row_dynamic(ctx, 24, 1);
    nk_bool use = autotile;
    nk_checkbox_label(ctx, "Autotile brush", &use);
    autotile = use;
    if (group >= 0) {
        snprintf(label, sizeof label, "Remove autotile '%.47s'", set->autotiles[group].name);
        if (nk_button_label(ctx, label)) {
            memmove(&set->autotiles[group], &set->autotiles[group + 1], (size_t)(set->autotile_count - group - 1) * sizeof set->autotiles[0]);
            set->autotile_count--;
            changed = true;
        }
    } else if (picked + 16 <= set->columns * set->rows && set->autotile_count < TILESET_AUTOTILES &&
               nk_button_label(ctx, "16 tiles from here are an autotile")) {
        Autotile *a = &set->autotiles[set->autotile_count++];
        snprintf(a->name, sizeof a->name, "autotile %d", set->autotile_count);
        for (int i = 0; i < 16; i++) a->tiles[i] = picked + i;
        changed = true;
    }
    if (changed) TileSet_Save(set, TileMaps_FullPath(m->tileset));
}
