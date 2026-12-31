// The tile tool (tile_tool.h).
#include "viewport/tile_tool.h"
#include "ui/nk_palette.h"
#include "app/editor.h"
#include "undo/scene_cmd.h"
#include "ui/nk_dock.h"
#include "engine/content_types.h"
#include "engine/prefab.h"
#include "engine/draw3d.h"
#include "engine/log.h"
#include "engine/vfs.h"
#include "cJSON.h"
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static TileToolSettings set = { .mode = TILE_PAINT, .selected = 0, .cell = 2.0f, .floor_height = 3.0f, .show_grid = true };
static TilePaletteEntry palette[TILE_PALETTE_MAX];
static int palette_n;

static bool  has_hit;
static int   hover_x, hover_y;
static bool  stroking, rect_active;
static int   rect_x, rect_y, last_x, last_y;
static int   stroke_changes;

TileToolSettings *TileTool_Settings(void) { return &set; }
int TileTool_PaletteCount(void) { return palette_n; }
const TilePaletteEntry *TileTool_Palette(int i) { return i >= 0 && i < palette_n ? &palette[i] : NULL; }

void TileTool_Init(void) { palette_n = 0; stroking = rect_active = false; }

void TileTool_ResetStroke(void) { stroking = rect_active = false; }

void TileTool_CellOf(float cell, float origin_x, float origin_z, float x, float z, int *cx, int *cy) {
    *cx = (int)floorf((x - origin_x) / cell + 0.5f);
    *cy = (int)floorf((z - origin_z) / cell + 0.5f);
}

// ---------- The palette ----------

static void add_entry(const char *id, const cJSON *def) {
    if (palette_n >= TILE_PALETTE_MAX || !id[0]) return;
    TilePaletteEntry *e = &palette[palette_n++];
    memset(e, 0, sizeof *e);
    snprintf(e->id, sizeof e->id, "%s", id);
    snprintf(e->name, sizeof e->name, "%s", id);
    const cJSON *n = cJSON_GetObjectItem(def, "name");
    if (cJSON_IsString(n)) snprintf(e->name, sizeof e->name, "%s", n->valuestring);
    const cJSON *p = cJSON_GetObjectItem(def, "prefab");
    if (cJSON_IsString(p)) snprintf(e->prefab, sizeof e->prefab, "%s", p->valuestring);
    e->solid = cJSON_IsTrue(cJSON_GetObjectItem(def, "solid"));
}

static void read_tiles_json(const cJSON *root) {
    const cJSON *tiles = cJSON_GetObjectItem(root, "tile");
    for (const cJSON *t = cJSON_IsObject(tiles) ? tiles->child : NULL; t; t = t->next)
        if (cJSON_IsObject(t) && t->string) add_entry(t->string, t);
}

// A content .lua file returns the same shape; it is run in a bare Lua with no engine in it
static void read_tiles_lua(const char *text, const char *name) {
    lua_State *L = luaL_newstate();
    if (!L) return;
    luaL_requiref(L, "_G", luaopen_base, 1); lua_pop(L, 1);
    luaL_requiref(L, "table", luaopen_table, 1); lua_pop(L, 1);
    luaL_requiref(L, "string", luaopen_string, 1); lua_pop(L, 1);
    luaL_requiref(L, "math", luaopen_math, 1); lua_pop(L, 1);
    if (luaL_loadbuffer(L, text, strlen(text), name) == LUA_OK && lua_pcall(L, 0, 1, 0) == LUA_OK && lua_istable(L, -1)) {
        lua_getfield(L, -1, "tile");
        if (lua_istable(L, -1)) {
            lua_pushnil(L);
            while (lua_next(L, -2)) {
                if (lua_type(L, -2) == LUA_TSTRING && lua_istable(L, -1) && palette_n < TILE_PALETTE_MAX) {
                    cJSON *def = cJSON_CreateObject();
                    lua_getfield(L, -1, "name"); if (lua_isstring(L, -1)) cJSON_AddStringToObject(def, "name", lua_tostring(L, -1)); lua_pop(L, 1);
                    lua_getfield(L, -1, "prefab"); if (lua_isstring(L, -1)) cJSON_AddStringToObject(def, "prefab", lua_tostring(L, -1)); lua_pop(L, 1);
                    lua_getfield(L, -1, "solid"); cJSON_AddBoolToObject(def, "solid", lua_toboolean(L, -1)); lua_pop(L, 1);
                    add_entry(lua_tostring(L, -2), def);
                    cJSON_Delete(def);
                }
                lua_pop(L, 1);
            }
        }
    } else {
        Log_Warning("Tile palette: %s: %s", name, lua_tostring(L, -1));
    }
    lua_close(L);
}

static int by_id(const void *a, const void *b) { return strcmp(((const TilePaletteEntry *)a)->id, ((const TilePaletteEntry *)b)->id); }

void TileTool_Reload(void) {
    palette_n = 0;
    if (!ed.has_project) return;
    const char *list = Project_GetString(&ed.project, "content", "");
    char buf[1024];
    snprintf(buf, sizeof buf, "%s", list);
    for (char *tok = strtok(buf, ","); tok; tok = strtok(NULL, ",")) {
        while (*tok == ' ') tok++;
        if (!*tok) continue;
        const char *path = Project_Path(&ed.project, tok);
        size_t n = strlen(tok);
        if (n > 4 && strcmp(tok + n - 4, ".lua") == 0) {
            char *text = VirtualFiles_ReadText(path);
            if (text) { read_tiles_lua(text, tok); VirtualFiles_Free(text); }
        } else {
            cJSON *j = VirtualFiles_LoadJSON(path);
            if (j) { read_tiles_json(j); cJSON_Delete(j); }
        }
    }
    qsort(palette, (size_t)palette_n, sizeof palette[0], by_id);
    if (set.selected >= palette_n) set.selected = palette_n - 1;
    if (set.selected < 0) set.selected = 0;
    const char *c = Project_GetString(&ed.project, "grid_cell", "");
    const char *f = Project_GetString(&ed.project, "grid_floor_height", "");
    set.cell = c[0] ? (float)atof(c) : 2.0f;
    set.floor_height = f[0] ? (float)atof(f) : 3.0f;
    if (set.cell < 0.1f) set.cell = 2.0f;
    if (set.floor_height < 0.1f) set.floor_height = 3.0f;
}

void TileTool_SettingsChanged(void) {
    if (!ed.has_project) return;
    char v[32];
    snprintf(v, sizeof v, "%g", set.cell);
    Project_SetString(&ed.project, "grid_cell", v);
    snprintf(v, sizeof v, "%g", set.floor_height);
    Project_SetString(&ed.project, "grid_floor_height", v);
    Editor_MarkDirty();
}

void TileTool_Activate(void) {
    ed.tool = TOOL_TILES;
    TileTool_ResetStroke();
    TileTool_Reload();
    TileTool_ReloadPieces();
    NkDock_ShowWith(NkDock_Find("tile_tools"), NkDock_Find("inspector"), false);
}

// ---------- Tiles in the scene ----------

static Vector3 cell_centre(int x, int y, int floor) {
    return (Vector3){ x * set.cell, floor * set.floor_height, y * set.cell };
}

static Entity tile_at(int x, int y, int floor) {
    ComponentId cid = World_RegisterComponent(ed.world, &CGridCellType);
    for (Query q = World_Query(ed.world, &cid, 1); Query_Next(&q);) {
        const CGridCell *c = q.data[0];
        if (c->x == x && c->y == y && c->floor == floor) return q.entity;
    }
    return ENTITY_NULL;
}

static bool erase_at(int x, int y) {
    Entity entity = tile_at(x, y, set.floor);
    if (!entity) return false;
    return SceneCmd_Delete(&ed.world, entity);
}

static int quarter_of(const CTransform *tr) {
    return tr ? (int)lroundf(2.0f * atan2f(tr->rotation.y, tr->rotation.w) / (PI / 2)) & 3 : 0;
}

static const TilePaletteEntry *palette_find(const char *id) {
    for (int i = 0; i < palette_n; i++) if (strcmp(palette[i].id, id) == 0) return &palette[i];
    return NULL;
}

bool TileTool_TileAt(int x, int y, int floor, char *id, int id_size, int *rot, bool *solid) {
    Entity entity = tile_at(x, y, floor);
    if (!entity) return false;
    const CContentRef *r = World_GetRaw(ed.world, entity, World_RegisterComponent(ed.world, &CContentRefType));
    if (!r) return false;
    snprintf(id, (size_t)id_size, "%s", r->id);
    if (rot) *rot = quarter_of(World_GetRaw(ed.world, entity, ed.ids.transform));
    if (solid) { const TilePaletteEntry *t = palette_find(r->id); *solid = t && t->solid; }
    return true;
}

bool TileTool_PlaceTile(const char *tile_id, int x, int y, int floor, int rot) {
    const TilePaletteEntry *t = palette_find(tile_id);
    if (!t) return false;
    Entity old = tile_at(x, y, floor);
    ComponentId rid = World_RegisterComponent(ed.world, &CContentRefType);
    if (old) {
        const CContentRef *r = World_GetRaw(ed.world, old, rid);
        if (r && strcmp(r->id, t->id) == 0 && quarter_of(World_GetRaw(ed.world, old, ed.ids.transform)) == (rot & 3)) return false;   // already that
        SceneCmd_Delete(&ed.world, old);
    }
    Vector3 at = cell_centre(x, y, floor);
    Entity entity = ENTITY_NULL;
    if (t->prefab[0]) {
        cJSON *j = Prefab_Load(ed.project.root, t->prefab);
        if (j) {
            entity = Prefab_Instantiate(ed.world, j, AssetDatabase_RefFor(ed.assets, t->prefab), ENTITY_NULL, at);
            cJSON_Delete(j);
        } else {
            Log_Warning("Tile %s: the prefab %s is missing", t->id, t->prefab);
        }
    }
    if (!entity) {
        entity = Scene_Create(ed.world, t->name, ENTITY_NULL);
        if (!entity) return false;
        Scene_SetWorldPosition(ed.world, entity, at);
    }
    CContentRef *r = World_AddRaw(ed.world, entity, rid);
    memset(r, 0, sizeof *r);
    snprintf(r->kind, sizeof r->kind, "tile");
    snprintf(r->id, sizeof r->id, "%s", t->id);
    CGridCell *c = World_AddRaw(ed.world, entity, World_RegisterComponent(ed.world, &CGridCellType));
    *c = (CGridCell){ x, y, floor };
    CTransform *tr = World_GetRaw(ed.world, entity, ed.ids.transform);
    if (tr) tr->rotation = QuaternionFromAxisAngle((Vector3){ 0, 1, 0 }, (float)(rot & 3) * (PI / 2));
    Scene_UpdateTransforms(ed.world);
    return SceneCmd_Created(&ed.world, entity);
}

static bool paint_at(int x, int y) {
    if (palette_n == 0 || set.selected < 0 || set.selected >= palette_n) return false;
    return TileTool_PlaceTile(palette[set.selected].id, x, y, set.floor, set.rot);
}

static bool apply(int x, int y, bool erase) {
    bool changed = erase ? erase_at(x, y) : paint_at(x, y);
    if (changed) stroke_changes++;
    return changed;
}

static bool erasing(void) { return set.mode == TILE_ERASE || IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT); }

static void begin_stroke(void) {
    stroke_changes = 0;
    History_Begin(erasing() ? "Erase tiles" : "Paint tiles");
}

static void end_stroke(void) {
    History_End();
    if (stroke_changes > 0) Editor_MarkDirty();
}

void TileTool_Frame(float dt) {
    (void)dt;
    has_hit = false;
    if (!ed.world || Play_IsPlaying()) { TileTool_ResetStroke(); return; }
    if (Viewport_Hovered() && !Viewport_Flying()) {
        Ray ray = Viewport_MouseRay();
        float py = set.floor * set.floor_height;
        if (fabsf(ray.direction.y) > 1e-5f) {
            float t = (py - ray.position.y) / ray.direction.y;
            if (t > 0 && t < 4000.0f) {
                Vector3 p = Vector3Add(ray.position, Vector3Scale(ray.direction, t));
                TileTool_CellOf(set.cell, 0, 0, p.x, p.z, &hover_x, &hover_y);
                has_hit = true;
            }
        }
    }
    if (has_hit && IsKeyPressed(KEY_R) && !stroking) set.rot = (set.rot + 1) & 3;

    if (has_hit && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !stroking) {
        stroking = true;
        if (set.mode == TILE_PIECE) {                    // one click, one piece, one undo step
            History_Begin("Stamp piece");
            if (TileTool_StampPiece(set.piece, hover_x, hover_y)) Editor_MarkDirty();
            History_End();
            stroking = false;
            return;
        }
        if (set.mode == TILE_SELECT) { rect_active = true; rect_x = hover_x; rect_y = hover_y; last_x = hover_x; last_y = hover_y; }
        else {
            begin_stroke();
            last_x = hover_x; last_y = hover_y;
            if (set.mode == TILE_RECT) { rect_active = true; rect_x = hover_x; rect_y = hover_y; }
            else apply(hover_x, hover_y, erasing());
        }
    }
    if (stroking) {
        bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
        if (down && has_hit && set.mode != TILE_RECT && set.mode != TILE_SELECT && (hover_x != last_x || hover_y != last_y)) {
            // A fast drag skips cells: fill the line between
            int dx = abs(hover_x - last_x), dy = abs(hover_y - last_y), n = dx > dy ? dx : dy;
            for (int i = 1; i <= n; i++) {
                int x = last_x + (hover_x - last_x) * i / n, y = last_y + (hover_y - last_y) * i / n;
                apply(x, y, erasing());
            }
            last_x = hover_x; last_y = hover_y;
        }
        if (!down) {
            if (set.mode == TILE_SELECT) {
                if (has_hit) {
                    set.sel_x1 = rect_x < hover_x ? rect_x : hover_x; set.sel_x2 = rect_x < hover_x ? hover_x : rect_x;
                    set.sel_y1 = rect_y < hover_y ? rect_y : hover_y; set.sel_y2 = rect_y < hover_y ? hover_y : rect_y;
                    set.sel_valid = true;
                }
                stroking = rect_active = false;
                return;
            }
            if (rect_active && has_hit) {
                int x1 = rect_x < hover_x ? rect_x : hover_x, x2 = rect_x < hover_x ? hover_x : rect_x;
                int y1 = rect_y < hover_y ? rect_y : hover_y, y2 = rect_y < hover_y ? hover_y : rect_y;
                bool er = erasing();
                for (int y = y1; y <= y2; y++) for (int x = x1; x <= x2; x++) apply(x, y, er);
            }
            end_stroke();
            stroking = rect_active = false;
        }
    }
}

static void cell_outline(int x, int y, int floor, float inset, float h, Color c) {
    Vector3 m = cell_centre(x, y, floor);
    float r = set.cell * 0.5f - inset;
    Vector3 a = { m.x - r, m.y + h, m.z - r }, b = { m.x + r, m.y + h, m.z - r };
    Vector3 cc = { m.x + r, m.y + h, m.z + r }, d = { m.x - r, m.y + h, m.z + r };
    Draw3D_Line(a, b, c); Draw3D_Line(b, cc, c); Draw3D_Line(cc, d, c); Draw3D_Line(d, a, c);
}

void TileTool_Draw3D(void) {
    if (!ed.world) return;
    if (set.show_grid) {
        ComponentId cid = World_RegisterComponent(ed.world, &CGridCellType);
        ComponentId rid = World_RegisterComponent(ed.world, &CContentRefType);
        int drawn = 0;
        for (Query q = World_Query(ed.world, &cid, 1); Query_Next(&q) && drawn < 4000; drawn++) {
            const CGridCell *c = q.data[0];
            if (c->floor != set.floor) continue;
            const CContentRef *r = World_GetRaw(ed.world, q.entity, rid);
            bool solid = false;
            for (int i = 0; r && i < palette_n; i++) if (strcmp(palette[i].id, r->id) == 0) solid = palette[i].solid;
            cell_outline(c->x, c->y, c->floor, 0.08f, 0.03f, solid ? Pal_Raylib(Pal_Alpha(Pal()->red, 200)) : Pal_Raylib(Pal_Alpha(Pal()->blue, 200)));
        }
    }
    if (set.sel_valid)
        for (int y = set.sel_y1; y <= set.sel_y2; y++) for (int x = set.sel_x1; x <= set.sel_x2; x++)
            cell_outline(x, y, set.floor, 0.04f, 0.05f, Pal_Raylib(Pal()->blue));
    if (!has_hit) return;
    int x1 = hover_x, x2 = hover_x, y1 = hover_y, y2 = hover_y;
    if (set.mode == TILE_PIECE && TileTool_PieceCount() > 0) {          // the piece's footprint
        int pw, ph;
        TileTool_PieceSize(set.piece, &pw, &ph);
        x2 = hover_x + pw - 1; y2 = hover_y + ph - 1;
        for (int y = y1; y <= y2; y++) for (int x = x1; x <= x2; x++) cell_outline(x, y, set.floor, 0.02f, 0.06f, Pal_Raylib(Pal()->green));
        return;
    }
    if (rect_active) {
        x1 = rect_x < hover_x ? rect_x : hover_x; x2 = rect_x < hover_x ? hover_x : rect_x;
        y1 = rect_y < hover_y ? rect_y : hover_y; y2 = rect_y < hover_y ? hover_y : rect_y;
    }
    Color c = erasing() ? Pal_Raylib(Pal()->red) : Pal_Raylib(Pal()->yellow);
    for (int y = y1; y <= y2; y++) for (int x = x1; x <= x2; x++) cell_outline(x, y, set.floor, 0.02f, 0.06f, c);
    Vector3 m = cell_centre(hover_x, hover_y, set.floor);          // an arrow for the facing: rot 0 points to -Z
    Vector3 dir = Vector3RotateByAxisAngle((Vector3){ 0, 0, -1 }, (Vector3){ 0, 1, 0 }, (float)(set.rot & 3) * (PI / 2));
    Draw3D_Line((Vector3){ m.x, m.y + 0.1f, m.z }, (Vector3){ m.x + dir.x * set.cell * 0.4f, m.y + 0.1f, m.z + dir.z * set.cell * 0.4f }, c);
}

const char *TileTool_Hint(void) {
    if (set.mode == TILE_SELECT) return "Drag: choose the cells to save as a piece   Middle: pan";
    if (set.mode == TILE_PIECE) return "Left: put the piece down   R: turn   Middle: pan";
    return "Left: paint   Shift: erase   R: turn   Middle: pan";
}
