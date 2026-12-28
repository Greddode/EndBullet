// The Minimap widget (gui.h): the baked ground, the viewing team's fog, MapIcon markers and the camera's view.
#include "gui_internal.h"
#include "engine/strategy.h"
#include "engine/scene.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static Texture2D map_tex, fog_tex;
static int       map_version = -1, fog_changes = -1, fog_w, fog_h;
static unsigned char *fog_px;
static bool      dragging;
static Entity    drag_entity;

bool GuiMinimap_Dragging(void) { return dragging; }

void GuiMinimap_Reset(void) {
    if (map_tex.id) UnloadTexture(map_tex);
    if (fog_tex.id) UnloadTexture(fog_tex);
    memset(&map_tex, 0, sizeof map_tex);
    memset(&fog_tex, 0, sizeof fog_tex);
    free(fog_px);
    fog_px = NULL;
    map_version = fog_changes = -1;
    dragging = false;
}

static void world_to_pixel(Rectangle r, float wx, float wz, float mx, float mz, float sx, float sz, Vector2 *out) {
    out->x = r.x + (wx - mx) / sx * r.width;
    out->y = r.y + (wz - mz) / sz * r.height;
}

static void refresh_textures(void) {
    int version;
    const Image *img = Minimap_Image(&version);
    if (img && version != map_version) {
        if (map_tex.id) UnloadTexture(map_tex);
        map_tex = LoadTextureFromImage(*img);
        SetTextureFilter(map_tex, TEXTURE_FILTER_BILINEAR);
        map_version = version;
    } else if (!img && map_tex.id) { UnloadTexture(map_tex); memset(&map_tex, 0, sizeof map_tex); map_version = version; }
}

static void refresh_fog(int team) {
    int w, h;
    const unsigned char *cells = Fog_Cells(team, &w, &h, NULL, NULL, NULL, NULL);
    if (!cells) return;
    int changes = Fog_Changes();
    if (changes == fog_changes && fog_tex.id && w == fog_w && h == fog_h) return;
    if (!fog_tex.id || w != fog_w || h != fog_h) {
        if (fog_tex.id) UnloadTexture(fog_tex);
        free(fog_px);
        fog_px = calloc((size_t)w * (size_t)h, 4);
        if (!fog_px) return;
        Image blank = { .data = fog_px, .width = w, .height = h, .mipmaps = 1, .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
        fog_tex = LoadTextureFromImage(blank);
        SetTextureFilter(fog_tex, TEXTURE_FILTER_BILINEAR);
        fog_w = w; fog_h = h;
    }
    for (int i = 0; i < w * h; i++) {
        unsigned char *o = fog_px + (size_t)i * 4;
        o[0] = o[1] = o[2] = 0;
        o[3] = cells[i] == 2 ? 0 : cells[i] == 1 ? 120 : 235;
    }
    UpdateTexture(fog_tex, fog_px);
    fog_changes = changes;
}

void GuiMinimap_Draw(const World *world, GuiIds *g, const GuiItem *it, const Theme *th, const CMinimap *m) {
    (void)g; (void)th;
    Rectangle r = it->screen;
    Color mod = it->modulate;
    DrawRectangleRec(r, GuiDraw_Tint(m->background, mod));
    float mx, mz, sx, sz;
    if (!Minimap_Rect(&mx, &mz, &sx, &sz)) { DrawRectangleLinesEx(r, 1, GuiDraw_Tint(m->border_color, mod)); return; }
    refresh_textures();
    GuiDraw_Scissor(GuiDraw_ClipAnd(it->clip, r));
    if (map_tex.id) DrawTexturePro(map_tex, (Rectangle){ 0, 0, (float)map_tex.width, (float)map_tex.height }, r, (Vector2){ 0 }, 0, GuiDraw_Tint(WHITE, mod));
    int viewer = Fog_Viewer();
    if (m->show_fog && viewer >= 0 && Fog_Active()) {
        refresh_fog(viewer);
        float fx, fz, fsx, fsz;
        if (fog_tex.id && Fog_Cells(viewer, NULL, NULL, &fx, &fz, &fsx, &fsz)) {
            Vector2 a, b;
            world_to_pixel(r, fx, fz, mx, mz, sx, sz, &a);
            world_to_pixel(r, fx + fsx, fz + fsz, mx, mz, sx, sz, &b);
            DrawTexturePro(fog_tex, (Rectangle){ 0, 0, (float)fog_tex.width, (float)fog_tex.height }, (Rectangle){ a.x, a.y, b.x - a.x, b.y - a.y }, (Vector2){ 0 }, 0, GuiDraw_Tint(WHITE, mod));
        }
    }
    // The markers
    ComponentId iid = World_FindComponent(world, "MapIcon");
    if (iid != COMPONENT_NONE) {
        for (Query q = World_Query((World *)world, &iid, 1); Query_Next(&q);) {
            const CMapIcon *ic = q.data[0];
            Vector3 p = Scene_WorldPosition(world, q.entity);
            if (ic->hide_in_fog && viewer >= 0 && Fog_Active() && ic->team != viewer && !Fog_Visible(viewer, p.x, p.z)) continue;
            Vector2 at;
            world_to_pixel(r, p.x, p.z, mx, mz, sx, sz, &at);
            if (at.x < r.x || at.y < r.y || at.x > r.x + r.width || at.y > r.y + r.height) continue;
            float s = ic->size * it->scale;
            Color c = GuiDraw_Tint(ic->color, mod);
            if (ic->square) DrawRectangleRec((Rectangle){ at.x - s * 0.5f, at.y - s * 0.5f, s, s }, c);
            else DrawCircleV(at, s * 0.5f, c);
        }
    }
    // The camera's view
    if (m->show_camera) {
        Rectangle screen = GuiLayout_Screen();
        float w = screen.width, h = screen.height;
        const float xs[4] = { 0, w, w, 0 }, ys[4] = { 0, 0, h, h };
        Vector2 pts[4];
        bool ok = w > 0 && h > 0;
        for (int i = 0; i < 4 && ok; i++) {
            Vector3 hit;
            if (!OverheadCamera_GroundAtView(world, NULL, xs[i], ys[i], w, h, &hit)) ok = false;
            else world_to_pixel(r, hit.x, hit.z, mx, mz, sx, sz, &pts[i]);
        }
        if (ok) for (int i = 0; i < 4; i++) DrawLineEx(pts[i], pts[(i + 1) % 4], 1.5f, GuiDraw_Tint(m->camera_color, mod));
    }
    GuiDraw_Scissor(it->clip);
    DrawRectangleLinesEx(r, 1, GuiDraw_Tint(m->border_color, mod));
}

// ---------- Clicks ----------

static bool point_of(const GuiItem *it, Vector2 mouse, float *wx, float *wz) {
    float mx, mz, sx, sz;
    if (!Minimap_Rect(&mx, &mz, &sx, &sz) || it->screen.width <= 0 || it->screen.height <= 0) return false;
    float u = (mouse.x - it->screen.x) / it->screen.width, v = (mouse.y - it->screen.y) / it->screen.height;
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    v = v < 0 ? 0 : v > 1 ? 1 : v;
    *wx = mx + u * sx;
    *wz = mz + v * sz;
    return true;
}

static void click(World *world, CMinimap *m, Entity e, float x, float z, int button) {
    m->click_x = x; m->click_z = z; m->click_button = button;
    if (button == 0 && m->jump_camera) OverheadCamera_LookAt(world, NULL, x, z);
    Gui_Emit(GUI_EVENT_MAP_CLICKED, e, (float)button);
}

bool GuiMinimap_Pointer(World *world, GuiIds *g, const GuiItem *it, CMinimap *m, const GuiPointer *p) {
    (void)g;
    bool right = IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
    if (!p->press && !right) return false;
    float x, z;
    if (!point_of(it, p->mouse, &x, &z)) return p->press;
    click(world, m, p->target, x, z, p->press ? 0 : 1);
    if (p->press) { dragging = true; drag_entity = p->target; }
    return true;
}

void GuiMinimap_Drag(World *world, GuiIds *g, const GuiPointer *p) {
    if (!p->down || !World_IsAlive(world, drag_entity)) { dragging = false; return; }
    CMinimap *m = Gui_Get(world, drag_entity, g->minimap);
    int count;
    const GuiItem *items = Gui_Items(&count);
    const GuiItem *it = NULL;
    for (int i = 0; i < count; i++) if (items[i].e == drag_entity) { it = &items[i]; break; }
    float x, z;
    if (!m || !it || !point_of(it, p->mouse, &x, &z)) { dragging = false; return; }
    click(world, m, drag_entity, x, z, 0);
}
