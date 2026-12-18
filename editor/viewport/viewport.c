#include "app/editor.h"
#include "ui/nk_shell.h"
#include "ui/nk_panels.h"
#include "app/actions.h"
#include "engine/draw3d.h"
#include "engine/render.h"
#include <rlgl.h>
#include <raymath.h>
#include "app/prefs.h"
#include "engine/lighting.h"
#include "engine/particles.h"
#include <math.h>
#include <stdio.h>

// The 3D view. Hold the right mouse button to look around and fly with W A S D (Q down,
// E up, Shift faster, wheel changes the speed). Without it, the wheel moves forward and
// back and the middle button pans. F glides to frame the selection (or the terrain), wherever
// the mouse is.
//
// Select tool: click picks an entity (Ctrl+click adds or removes), the handles move,
// turn or scale it (W / E / R), Shift+click on the ground places a copy of the selected
// entity there. Terrain tool: the brushes (terrain_tool.c).

static Camera3D cam;
static float yaw = -2.35f, pitch = -0.45f, speed = 30.0f;
static RenderImage rt;               // the view is drawn here (a render target)
static Rectangle rect;              // where the view is on screen this frame
static bool has_rect, hovered, flying, panning;
static bool area_mouse_free;        // the Viewport panel reports the view's area (Viewport_SetArea)
static double fly_start;           // a short right click without moving: the view's menu
static float  fly_moved;
static bool   menu_click;
static Vector3 menu_point;
static Vector2 grab_pos;           // where the cursor was when flying began: put back after
static bool gliding;               // easing toward glide_to after F
static Vector3 glide_to;
static int  settle;                 // frames to ignore the mouse after capturing it (its first move is a jump)

static const Color SKY = { 150, 182, 214, 255 };

static Vector3 forward(void) {
    return (Vector3){ cosf(pitch) * cosf(yaw), sinf(pitch), cosf(pitch) * sinf(yaw) };
}

void Viewport_Init(void) {
    cam = (Camera3D){ .position = { -40, 60, -40 }, .up = { 0, 1, 0 }, .fovy = 60, .projection = CAMERA_PERSPECTIVE };
    cam.target = Vector3Add(cam.position, forward());
    speed = Prefs()->fly_speed;
    Terrain_SetFog(SKY, 0.0012f);
}

void Viewport_Shutdown(void) {
    Render_FreeImage(rt);
    rt.id = 0;
}

void Viewport_FocusOn(Vector3 target) {
    Vector3 back = Vector3Scale(forward(), -fmaxf(60.0f, speed * 2.0f));
    cam.position = Vector3Add(target, back);
    cam.target = target;
    gliding = false;
}

void Viewport_Size(int *w, int *h) {
    *w = has_rect ? (int)rect.width : 1;
    *h = has_rect ? (int)rect.height : 1;
}

bool    Viewport_Hovered(void) { return hovered; }
bool    Viewport_Flying(void)  { return flying; }
Vector3 Viewport_Eye(void)     { return cam.position; }

Vector3 Viewport_PlacePoint(void) {
    Ray ahead = { cam.position, forward() };
    Vector3 hit;
    if (ed.terrain && Terrain_Raycast(ed.terrain, ahead, 400.0f, &hit)) return hit;
    return Vector3Add(cam.position, Vector3Scale(forward(), 10.0f));
}

RenderImage Viewport_Image(void) { return rt; }

void Viewport_SetArea(Rectangle pixels, bool mouse_free) {
    rect = pixels;
    has_rect = pixels.width >= 8 && pixels.height >= 8;
    area_mouse_free = mouse_free;
}

void Viewport_Status(char *out, size_t size) {
    int n = snprintf(out, size, "%d FPS   %d tiles   fly speed %.0f m/s", GetFPS(), Terrain_TilesDrawn(), speed);
    if (ed.terrain && Terrain_IsStreamed(ed.terrain) && n > 0 && (size_t)n < size) {
        TerrainStreamInfo info = Terrain_StreamInfo(ed.terrain);
        snprintf(out + n, size - (size_t)n, "   %d regions (%.0f MB)%s", info.loaded, info.bytes / 1048576.0, info.tiles_pending ? ", building" : "");
    }
}

const char *Viewport_Hint(void) {
    if (flying) return NULL;
    static char hint[160];
    const char *key = Actions_KeyText("view.frame");
    snprintf(hint, sizeof hint, "%s   Right mouse + WASD: fly%s%s%s",
             ed.tool == TOOL_SELECT ? "Click: select   Shift+click: place a copy"
             : ed.tool == TOOL_TILES ? TileTool_Hint() : "Left: brush   Middle: pan",
             key[0] ? "   " : "", key, key[0] ? ": frame" : "");
    return hint;
}

void Viewport_SetTool(EditorTool tool) {
    if (ed.tool != tool) { ed.tool = tool; TerrainTool_ResetStroke(); TileTool_ResetStroke(); }
    if (tool == TOOL_TILES) TileTool_Activate();
}

// A model or prefab dropped at the mouse: placed where it lands in the view. False if the
// mouse is not over the view or the file can't be placed.
bool Viewport_DropFile(const char *path) {
    if (!has_rect || !Files_Placeable(path) || !CheckCollisionPointRec(GetMousePosition(), rect)) return false;
    Ray r = Viewport_MouseRay();
    Vector3 at = Viewport_PlacePoint();
    if (ed.terrain && Terrain_Raycast(ed.terrain, r, 4000.0f, &at)) { /* on the ground */ }
    else if (r.direction.y < -1e-4f) at = Vector3Add(r.position, Vector3Scale(r.direction, -r.position.y / r.direction.y));
    Files_Place(path, at);
    return true;
}

bool Viewport_ScreenRect(Rectangle *out) {
    if (has_rect && out) *out = rect;
    return has_rect;
}

// The view glides to the selection (or the whole terrain); the view.frame action (F)
void Viewport_FrameSelection(void) {
    if (flying) return;
    if (Selection_Primary() && ed.world) {
        BoundingBox b = Scene_EntityBounds(ed.world, ed.models, Selection_Primary());
        Vector3 c = Vector3Scale(Vector3Add(b.min, b.max), 0.5f);
        float radius = fmaxf(0.5f, Vector3Distance(b.min, b.max) * 0.5f);
        float dist = radius / sinf(30.0f * DEG2RAD) * 1.2f;          // the whole box fits the 60 degree view
        glide_to = Vector3Add(c, Vector3Scale(forward(), -dist));
        gliding = true;
    } else if (ed.terrain) {
        speed = fmaxf(Prefs()->fly_speed, Terrain_Size(ed.terrain) / 12.0f);
        glide_to = Vector3Add(Terrain_Center(ed.terrain), Vector3Scale(forward(), -Terrain_Size(ed.terrain) * 0.8f));
        gliding = true;
    }
}

Ray Viewport_MouseRay(void) {
    Vector2 m = GetMousePosition();
    return GetScreenToWorldRayEx((Vector2){ m.x - rect.x, m.y - rect.y }, cam, (int)rect.width, (int)rect.height);
}

// A right click (no drag): what is under the mouse is selected, and where it points is kept
// for "Create here"
static void open_menu(void) {
    Ray ray = Viewport_MouseRay();
    menu_point = Viewport_PlacePoint();
    if (ed.terrain && Terrain_Raycast(ed.terrain, ray, 8000.0f, &menu_point)) { /* on the ground */ }
    else if (ray.direction.y < -1e-4f) menu_point = Vector3Add(ray.position, Vector3Scale(ray.direction, -ray.position.y / ray.direction.y));
    if (ed.world && ed.tool == TOOL_SELECT) {
        Entity e = Scene_Pick(ed.world, ed.models, ray, NULL);
        if (e && !Selection_Has(e)) Selection_Set(e);
        else if (!e) Selection_Clear();
    }
    menu_click = true;
}

bool Viewport_TakeMenuClick(Vector3 *at) {
    if (!menu_click) return false;
    menu_click = false;
    if (at) *at = menu_point;
    return true;
}

static void select_tool(Terrain *t) {
    bool usable = hovered && !flying && !panning;
    Ray ray = Viewport_MouseRay();
    if (Gizmo_Frame(cam, ray, usable)) return;          // the handles have the mouse
    if (!usable || !IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) return;
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    Vector3 ground;
    if (shift && t && Terrain_Raycast(t, ray, 8000.0f, &ground)) {
        // Place: a copy of the selected entity (or a new one) where the ground was clicked
        if (Selection_Primary()) {
            History_Begin("Place");                       // the copy and its move: one step
            Entity src = Selection_Primary();
            Selection_Set(src);
            SceneEdit_DuplicateSelected();
            if (Selection_Primary() && Selection_Primary() != src) {
                CTransform *tr = World_GetRaw(ed.world, Selection_Primary(), ed.ids.transform);
                CTransform before = tr ? *tr : (CTransform){ 0 };
                Scene_SetWorldPosition(ed.world, Selection_Primary(), ground);
                if (tr) History_Values(Selection_Primary(), ed.ids.transform, &before, tr, sizeof *tr);
            }
            History_End();
        } else {
            SceneEdit_Create("Entity", ENTITY_NULL, ground, NULL);
        }
        return;
    }
    Entity e = Scene_Pick(ed.world, ed.models, ray, NULL);
    if (ctrl) { if (e) Selection_Toggle(e); }
    else Selection_Set(e);
}

void Viewport_Frame(Terrain *t) {
    Vector2 m = GetMousePosition();
    if (Play_IsPlaying()) {
        hovered = false;
        if (flying) { flying = false; panning = false; }
        return;
    }
    bool inside = has_rect && CheckCollisionPointRec(m, rect);
    hovered = inside && area_mouse_free;
    float dt = GetFrameTime();

    // Look and fly
    if (!flying && hovered && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
        flying = true; settle = 3; grab_pos = m; DisableCursor();
        fly_start = GetTime(); fly_moved = 0;
    }
    if (flying && !IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) {
        flying = false; EnableCursor(); SetMousePosition((int)grab_pos.x, (int)grab_pos.y);
        if (GetTime() - fly_start < 0.3 && fly_moved < 6 && !Play_IsPlaying()) open_menu();
    }
    if (flying) {
        Vector2 d = GetMouseDelta();
        if (settle > 0) { settle--; d = (Vector2){ 0, 0 }; }
        fly_moved += fabsf(d.x) + fabsf(d.y);
        float look = 0.0035f * Prefs()->look_speed;
        yaw += d.x * look;
        pitch = Clamp(pitch - d.y * look * (Prefs()->invert_y ? -1.0f : 1.0f), -1.55f, 1.55f);
        float wheel = GetMouseWheelMove();
        if (wheel != 0) speed = Clamp(speed * (wheel > 0 ? 1.25f : 0.8f), 2.0f, 600.0f);
        Vector3 f = forward(), r = Vector3Normalize(Vector3CrossProduct(f, (Vector3){ 0, 1, 0 }));
        Vector3 move = { 0 };
        if (IsKeyDown(KEY_W)) move = Vector3Add(move, f);
        if (IsKeyDown(KEY_S)) move = Vector3Subtract(move, f);
        if (IsKeyDown(KEY_D)) move = Vector3Add(move, r);
        if (IsKeyDown(KEY_A)) move = Vector3Subtract(move, r);
        if (IsKeyDown(KEY_E)) move.y += 1;
        if (IsKeyDown(KEY_Q)) move.y -= 1;
        if (move.x != 0 || move.y != 0 || move.z != 0) fly_moved += 100;   // flew: not a click
        float k = speed * dt * (IsKeyDown(KEY_LEFT_SHIFT) ? 3.0f : 1.0f);
        cam.position = Vector3Add(cam.position, Vector3Scale(move, k));
    } else if (hovered) {
        float wheel = GetMouseWheelMove();
        if (wheel != 0 && !IsKeyDown(KEY_LEFT_CONTROL)) cam.position = Vector3Add(cam.position, Vector3Scale(forward(), wheel * speed * 0.25f));
        if (IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE)) panning = true;
    }
    if (panning) {
        if (!IsMouseButtonDown(MOUSE_BUTTON_MIDDLE)) panning = false;
        Vector2 d = GetMouseDelta();
        Vector3 f = forward(), r = Vector3Normalize(Vector3CrossProduct(f, (Vector3){ 0, 1, 0 }));
        Vector3 u = Vector3CrossProduct(r, f);
        float k = speed * 0.004f;
        cam.position = Vector3Add(cam.position, Vector3Add(Vector3Scale(r, -d.x * k), Vector3Scale(u, d.y * k)));
    }
    if (gliding) {
        bool user_moved = flying || panning || (hovered && GetMouseWheelMove() != 0);
        cam.position = Vector3Lerp(cam.position, glide_to, 1.0f - expf(-12.0f * dt));
        if (user_moved || Vector3Distance(cam.position, glide_to) < 0.01f) {
            if (!user_moved) cam.position = glide_to;
            gliding = false;
        }
    }
    cam.target = Vector3Add(cam.position, forward());
    cam.fovy = 60;
    if (ed.tool == TOOL_SELECT && ed.world) select_tool(t);
}

// The scene's models, a marker for each entity without one, and boxes round the selection
// A camera entity: lines from its eye along its view (its -Z), as wide as its field of view.
static void draw_camera(Matrix m, const CCamera *cc, Color c) {
    Vector3 eye = { m.m12, m.m13, m.m14 };
    Vector3 x = Vector3Normalize((Vector3){ m.m0, m.m1, m.m2 }), y = Vector3Normalize((Vector3){ m.m4, m.m5, m.m6 });
    Vector3 f = Vector3Normalize((Vector3){ -m.m8, -m.m9, -m.m10 });
    float d = 1.0f, h = d * tanf(cc->fov * 0.5f * DEG2RAD), w = h * 16.0f / 9.0f;
    Vector3 mid = Vector3Add(eye, Vector3Scale(f, d)), corner[4];
    for (int i = 0; i < 4; i++)
        corner[i] = Vector3Add(mid, Vector3Add(Vector3Scale(x, (i == 0 || i == 3) ? -w : w), Vector3Scale(y, i < 2 ? h : -h)));
    for (int i = 0; i < 4; i++) { Draw3D_Line(eye, corner[i], c); Draw3D_Line(corner[i], corner[(i + 1) % 4], c); }
    Draw3D_Line(Vector3Add(mid, Vector3Scale(y, h)), Vector3Add(mid, Vector3Scale(y, h * 1.4f)), c);   // which way is up
    if (cc->main) Draw3D_Sphere(eye, 0.06f, c);
}

// A light: a small sun, bulb, cone or panel in its colour; its reach when selected
static void draw_light(Matrix m, const CLight *l, bool selected) {
    Vector3 p = { m.m12, m.m13, m.m14 };
    Vector3 x = Vector3Normalize((Vector3){ m.m0, m.m1, m.m2 }), y = Vector3Normalize((Vector3){ m.m4, m.m5, m.m6 });
    Vector3 f = Vector3Normalize((Vector3){ -m.m8, -m.m9, -m.m10 });
    Color c = selected ? (Color){ 250, 220, 60, 255 } : (Color){ l->color.r, l->color.g, l->color.b, 255 };
    Vector3 X = { 1, 0, 0 }, Y = { 0, 1, 0 }, Z = { 0, 0, 1 };
    switch (l->type) {
    case LIGHT_DIRECTIONAL:
        Draw3D_Circle(p, x, y, 0.5f, 16, c);
        for (int i = 0; i < 4; i++) {
            Vector3 o = Vector3Add(p, Vector3Scale(i < 2 ? x : y, (i & 1) ? 0.4f : -0.4f));
            Draw3D_Line(o, Vector3Add(o, Vector3Scale(f, 2.0f)), c);
        }
        break;
    case LIGHT_POINT:
        Draw3D_Sphere(p, 0.12f, c);
        Draw3D_Circle(p, X, Y, 0.35f, 16, c); Draw3D_Circle(p, X, Z, 0.35f, 16, c); Draw3D_Circle(p, Y, Z, 0.35f, 16, c);
        if (selected) { Draw3D_Circle(p, X, Z, l->range, 48, c); Draw3D_Circle(p, X, Y, l->range, 48, c); Draw3D_Circle(p, Y, Z, l->range, 48, c); }
        break;
    case LIGHT_SPOT: {
        Draw3D_Sphere(p, 0.1f, c);
        float len = selected ? l->range : 1.5f, r = len * tanf(l->spot_angle * 0.5f * DEG2RAD);
        Vector3 end = Vector3Add(p, Vector3Scale(f, len));
        Draw3D_Circle(end, x, y, r, 24, c);
        for (int i = 0; i < 4; i++) Draw3D_Line(p, Vector3Add(end, Vector3Scale(i < 2 ? x : y, (i & 1) ? r : -r)), c);
        break;
    }
    case LIGHT_AREA: {
        Vector3 hx = Vector3Scale(x, l->area_size.x * 0.5f), hy = Vector3Scale(y, l->area_size.y * 0.5f);
        Vector3 k[4] = { Vector3Subtract(Vector3Subtract(p, hx), hy), Vector3Subtract(Vector3Add(p, hx), hy),
                         Vector3Add(Vector3Add(p, hx), hy), Vector3Add(Vector3Subtract(p, hx), hy) };
        for (int i = 0; i < 4; i++) Draw3D_Line(k[i], k[(i + 1) % 4], c);
        Draw3D_Line(p, Vector3Add(p, Vector3Scale(f, selected ? l->range : 1.0f)), c);
        break;
    }
    }
}

static void draw_scene(void) {
    Scene_Draw(ed.world, ed.models);
    ComponentId light_id = World_FindComponent(ed.world, "Light");
    ComponentId ids[] = { ed.ids.world_transform };
    for (Query q = World_Query(ed.world, ids, 1); Query_Next(&q);) {
        CModel *m = World_GetRaw(ed.world, q.entity, ed.ids.model);
        bool selected = Selection_Has(q.entity);
        if (m && m->path[0] && !selected) continue;
        BoundingBox b = Scene_EntityBounds(ed.world, ed.models, q.entity);
        Color c = selected ? (q.entity == Selection_Primary() ? (Color){ 250, 220, 60, 255 } : (Color){ 250, 170, 60, 255 })
                           : (Color){ 60, 70, 90, 200 };
        const CCamera *camc = World_GetRaw(ed.world, q.entity, ed.ids.camera);
        const CLight *light = light_id != COMPONENT_NONE ? World_GetRaw(ed.world, q.entity, light_id) : NULL;
        if (light) { draw_light(((const CWorldTransform *)q.data[0])->matrix, light, selected); continue; }
        if (camc) draw_camera(((const CWorldTransform *)q.data[0])->matrix, camc, selected ? c : (Color){ 230, 230, 240, 255 });
        else Draw3D_WireBox(b, c);
        Entity parent = Scene_Parent(ed.world, q.entity);
        if (selected && parent) Draw3D_Line(Scene_WorldPosition(ed.world, q.entity), Scene_WorldPosition(ed.world, parent), c);
    }
}

void Viewport_Render(Terrain *t) {
    if (!has_rect) return;
    int w = (int)rect.width, h = (int)rect.height;
    RenderImageInfo info = Render_ImageInfo(rt);
    if (!rt.id || info.width != w || info.height != h) {
        Render_FreeImage(rt);
        rt = Render_MakeTarget(w, h, RENDER_FORMAT_RGBA8);
    }
    rlSetClipPlanes(0.1, 6000.0);      // a game's camera too: big terrains reach well past the default 1 km
    Render_SetTarget(rt);
    if (Play_IsPlaying()) {
        Play_Draw(w, h);
        Render_SetTarget((RenderImage){ 0 });
        return;
    }
    if (NkShell_Workspace() == NK_WORKSPACE_UI) {          // the UI editor's preview (nk_ui.c)
        NkUi_Render(w, h);
        Render_SetTarget((RenderImage){ 0 });
        return;
    }
    Render_Clear(SKY);
    Render_SetView(MatrixLookAt(cam.position, cam.target, cam.up));
    Render_SetProjection(MatrixPerspective(cam.fovy * DEG2RAD, (double)w / (double)(h > 0 ? h : 1), 0.1, 6000.0));
    RenderState flat = Render_GetState(), deep = flat;
    deep.depth_test = true;
    Render_SetState(deep);
    Terrain_SetFog(SKY, 0.0012f);                  // a Sky in the scene recolours it
    if (ed.world) Scene_Lighting(ed.world, ed.models, t, cam.position);
    if (t) Terrain_Draw(t, cam.position);
    else Draw3D_Grid(40, 10.0f);
    if (ed.world) { draw_scene(); ColliderView_Draw(); }
    if (ed.world) { Particles_Update(ed.world, GetFrameTime()); Particles_Draw(ed.world, cam, ed.project.root); }   // a preview
    if (ed.world) Scene_DrawViewModels(ed.world, ed.models);
    if (t && ed.tool == TOOL_TERRAIN) TerrainTool_Draw3D(t);
    if (ed.tool == TOOL_TILES) TileTool_Draw3D();
    if (ed.tool == TOOL_SELECT) Gizmo_Draw3D(cam);
    Render_SetState(flat);
    Render_SetTarget((RenderImage){ 0 });
}
