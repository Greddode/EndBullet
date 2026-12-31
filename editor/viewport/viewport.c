#include "app/editor.h"
#include "engine/material.h"
#include "engine/profiler.h"
#include "ui/nk_shell.h"
#include "ui/nk_dock.h"
#include "ui/nk_panels.h"
#include "app/actions.h"
#include "engine/draw3d.h"
#include "engine/render.h"
#include <rlgl.h>
#include <raymath.h>
#include "app/prefs.h"
#include "ui/nk_palette.h"
#include "viewport/snap.h"
#include "viewport/tile_paint.h"
#include "engine/lighting.h"
#include "engine/postfx.h"
#include "engine/particles.h"
#include "engine/sprite2d.h"
#include "engine/physics2d.h"
#include "addons/addons.h"
#include <math.h>
#include <stdio.h>

// The 3D view. Hold the right mouse button to look around and fly with W A S D (Q down,
// E up, Shift faster, wheel changes the speed). Without it, the wheel moves forward and
// back and the middle button pans. F glides to frame the selection (or the terrain), wherever
// the mouse is.
//
// 2D (the 2D button, view.2d): the view looks straight at the XY plane. Right or middle
// drag pans, the wheel zooms at the mouse, and a picked entity can be dragged about.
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
static Ray    menu_ray;
static Vector3 menu_point;
static Vector2 grab_pos;           // where the cursor was when flying began: put back after
static bool gliding;               // easing toward glide_to after F
static Vector3 glide_to;
static int  settle;                 // frames to ignore the mouse after capturing it (its first move is a jump)

static const Color SKY = { 150, 182, 214, 255 };

static bool    flat;                 // the 2D view
static Vector2 flat_at;              // its centre
static float   flat_height = 14;     // world units from top to bottom
static bool    dragging;             // the picked entities follow the mouse (2D)
static bool    drag_moved;
static Vector2 drag_from_screen;
static Vector3 drag_from;            // where on the plane it was grabbed
#define DRAG_MAX 256
static Entity  dragged[DRAG_MAX];
static Vector3 dragged_at[DRAG_MAX];
static int     dragged_n;

static Vector3 forward(void);

static void flat_camera(void) {
    cam = (Camera3D){ { flat_at.x, flat_at.y, CAMERA2D_DISTANCE }, { flat_at.x, flat_at.y, 0 }, { 0, 1, 0 },
                      flat_height, CAMERA_ORTHOGRAPHIC };
}

// Where the mouse points on the z = 0 plane
static Vector3 flat_mouse(void) {
    Ray r = Viewport_MouseRay();
    return (Vector3){ r.position.x, r.position.y, 0 };
}

bool Viewport_Is2D(void) { return flat; }

void Viewport_Set2D(bool on) {
    static Camera3D back;            // the 3D camera, for coming back
    if (on == flat) return;
    flat = on;
    gliding = false;
    if (flying) { flying = false; EnableCursor(); }
    panning = dragging = false;
    if (on) {
        back = cam;
        ed.tool = TOOL_SELECT;
        flat_camera();
    } else {
        const CCamera2D *two = NULL;
        if (ed.world && Camera2D_Find(ed.world, &two) && two->main) {   // a 2D scene: the same pictures, in depth
            yaw = -PI / 2;
            pitch = 0;
            cam = (Camera3D){ { flat_at.x, flat_at.y, flat_height * 0.87f }, { 0, 0, 0 }, { 0, 1, 0 }, 60, CAMERA_PERSPECTIVE };
            cam.target = Vector3Add(cam.position, forward());
        } else cam = back;
    }
}

static Vector3 forward(void) {
    return (Vector3){ cosf(pitch) * cosf(yaw), sinf(pitch), cosf(pitch) * sinf(yaw) };
}

void Viewport_Show2D(Vector2 centre, float height) {
    flat_at = centre;
    flat_height = Clamp(height, 1.0f, 2000.0f);
    if (flat) flat_camera();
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
    if (flat) { flat_at = (Vector2){ target.x, target.y }; flat_camera(); return; }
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
Camera3D Viewport_Camera(void) { return cam; }
bool    Viewport_Busy(void)    { return flying || panning; }

Vector3 Viewport_PlacePoint(void) {
    if (flat) return (Vector3){ flat_at.x, flat_at.y, 0 };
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
    if (flat) { snprintf(out, size, "%d FPS   2D   %.1f units high", GetFPS(), flat_height); return; }
    int n = snprintf(out, size, "%d FPS   %d tiles   fly speed %.0f m/s", GetFPS(), Terrain_TilesDrawn(), speed);
    if (ed.terrain && Terrain_IsStreamed(ed.terrain) && n > 0 && (size_t)n < size) {
        TerrainStreamInfo info = Terrain_StreamInfo(ed.terrain);
        snprintf(out + n, size - (size_t)n, "   %d regions (%.0f MB)%s", info.loaded, info.bytes / 1048576.0, info.tiles_pending ? ", building" : "");
    }
    int left = Material_PicturesLeft();
    size_t used = strlen(out);
    if (left && used < size) snprintf(out + used, size - used, "   compressing %d picture%s", left, left == 1 ? "" : "s");
}

const char *Viewport_Hint(void) {
    if (flying) return NULL;
    static char hint[160];
    const char *key = Actions_KeyText("view.frame");
    if (flat) {
        snprintf(hint, sizeof hint, "Click: select, drag: move   Right or middle drag: pan   Wheel: zoom%s%s%s",
                 key[0] ? "   " : "", key, key[0] ? ": frame" : "");
        return hint;
    }
    snprintf(hint, sizeof hint, "%s   Right mouse + WASD: fly%s%s%s",
             ed.tool == TOOL_ADDON && Addons_Hint() ? Addons_Hint()
             : ed.tool == TOOL_SELECT ? "Click: select   Shift+click: place a copy"
             : ed.tool == TOOL_TILES ? TileTool_Hint()
             : ed.tool == TOOL_VOXELS ? VoxelTool_Hint() : "Left: brush   Middle: pan",
             key[0] ? "   " : "", key, key[0] ? ": frame" : "");
    return hint;
}

void Viewport_SetTool(EditorTool tool) {
    if (ed.tool == TOOL_ADDON && tool != TOOL_ADDON) Addons_DeactivateTool();   // leaves the add-on tool first
    if (tool != TOOL_SELECT && tool != TOOL_ADDON) Viewport_Set2D(false);   // terrain and tiles are 3D tools
    if (ed.tool != tool) { ed.tool = tool; TerrainTool_ResetStroke(); TileTool_ResetStroke(); VoxelTool_ResetStroke(); }
    if (tool == TOOL_TILES) TileTool_Activate();
    if (tool == TOOL_VOXELS) NkDock_ShowWith(NkDock_Find("voxel_tools"), NkDock_Find("inspector"), false);
    if (tool == TOOL_TERRAIN) {                        // its panels are closed until the tool is used
        int inspector = NkDock_Find("inspector");
        NkDock_ShowWith(NkDock_Find("terrain"), inspector, false);
        NkDock_ShowWith(NkDock_Find("terrain_tools"), inspector, false);
    }
}

// A model or prefab dropped at the mouse: placed where it lands in the view. False if the
// mouse is not over the view or the file can't be placed.
bool Viewport_DropFile(const char *path) {
    bool image = flat && IsFileExtension(path, ".png;.jpg;.jpeg;.bmp;.tga");
    if (!has_rect || !(image || Files_Placeable(path)) || !CheckCollisionPointRec(GetMousePosition(), rect)) return false;
    if (flat) {
        if (image) SceneEdit_CreateSprite(path, flat_mouse());
        else Files_Place(path, flat_mouse());
        return true;
    }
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
    if (flat) {
        if (!Selection_Primary() || !ed.world) return;
        BoundingBox b = Scene_EntityBounds(ed.world, ed.models, Selection_Primary());
        flat_at = (Vector2){ (b.min.x + b.max.x) * 0.5f, (b.min.y + b.max.y) * 0.5f };
        flat_height = fmaxf(4.0f, fmaxf(b.max.y - b.min.y, (b.max.x - b.min.x) * 0.6f) * 2.5f);
        flat_camera();
        return;
    }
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
    Ray ray = menu_ray = Viewport_MouseRay();
    menu_point = Viewport_PlacePoint();
    if (flat) menu_point = flat_mouse();
    else if (ed.terrain && Terrain_Raycast(ed.terrain, ray, 8000.0f, &menu_point)) { /* on the ground */ }
    else if (ray.direction.y < -1e-4f) menu_point = Vector3Add(ray.position, Vector3Scale(ray.direction, -ray.position.y / ray.direction.y));
    if (ed.world && ed.tool == TOOL_SELECT) {
        Entity entity = Scene_Pick(ed.world, ed.models, ray, NULL);
        if (entity && !Selection_Has(entity)) Selection_Set(entity);
        else if (!entity) Selection_Clear();
    }
    menu_click = true;
}

bool Viewport_TakeMenuClick(Vector3 *at) {
    if (!menu_click) return false;
    menu_click = false;
    if (at) *at = menu_point;
    return true;
}

// The surface the menu was opened on: a model's or the ground's, whichever is nearer
void Viewport_MenuSurface(Vector3 *at, Vector3 *normal) {
    *at = menu_point;
    *normal = (Vector3){ 0, 1, 0 };
    if (flat || !ed.world) return;
    Vector3 dir = Vector3Normalize(menu_ray.direction), side = Vector3Normalize(Vector3Perpendicular(dir)), up = Vector3CrossProduct(side, dir), ground = { 0 }, p[3];
    float ground_far = ed.terrain && Terrain_Raycast(ed.terrain, menu_ray, 8000.0f, &ground) ? Vector3Distance(ground, menu_ray.position) : 1e30f;
    Entity first = ENTITY_NULL;
    for (int i = 0; i < 3; i++) {                                // three rays side by side: the plane through where they land
        Ray r = { menu_ray.position, Vector3Add(dir, Vector3Scale(i == 1 ? side : up, i ? 0.001f : 0)) };
        float far;
        Entity e = Scene_PickModel(ed.world, ed.models, r, &far);
        if (i == 0) first = e;
        if (e == ENTITY_NULL || e != first || (i == 0 && far > ground_far)) {
            if (i == 0 && ground_far < 1e30f) { *at = ground; *normal = Terrain_NormalAt(ed.terrain, ground.x, ground.z); }
            return;
        }
        p[i] = Vector3Add(r.position, Vector3Scale(Vector3Normalize(r.direction), far));
        if (i == 0) *at = p[0];
    }
    Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(p[1], p[0]), Vector3Subtract(p[2], p[0])));
    if (Vector3Length(n) < 0.5f) return;
    *normal = Vector3DotProduct(n, dir) > 0 ? Vector3Negate(n) : n;
}

static void begin_drag(void) {
    dragged_n = Selection_Roots(dragged, DRAG_MAX);
    for (int i = 0; i < dragged_n; i++) dragged_at[i] = Scene_WorldPosition(ed.world, dragged[i]);
    drag_from = flat_mouse();
    drag_from_screen = GetMousePosition();
    dragging = dragged_n > 0;
    drag_moved = false;
}

// The picked entities follow the mouse; with snapping, the first one lands on the move step
static void drag_entities(void) {
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        if (drag_moved) History_End();
        dragging = false;
        return;
    }
    if (!drag_moved) {                                   // a click is not a move
        if (Vector2Distance(GetMousePosition(), drag_from_screen) < 4) return;
        drag_moved = true;
        History_Begin("Move");
    }
    Vector3 by = Vector3Subtract(flat_mouse(), drag_from);
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    if (Snap_Active(Prefs()->snap_on, ctrl)) {
        by.x = Snap_Move(by.x, dragged_at[0].x, Prefs()->snap_move, Prefs()->snap_world_grid);
        by.y = Snap_Move(by.y, dragged_at[0].y, Prefs()->snap_move, Prefs()->snap_world_grid);
    }
    for (int i = 0; i < dragged_n; i++) {
        CTransform *t = World_GetRaw(ed.world, dragged[i], ed.ids.transform);
        if (!t) continue;
        CTransform before = *t;
        Scene_SetWorldPosition(ed.world, dragged[i], Vector3Add(dragged_at[i], (Vector3){ by.x, by.y, 0 }));
        History_Values(dragged[i], ed.ids.transform, &before, t, sizeof *t);
    }
    Scene_UpdateTransforms(ed.world);
}

static void select_tool(Terrain *terrain) {
    bool usable = hovered && !flying && !panning;
    if (flat && TilePaint_Active()) { TilePaint_Frame(usable); return; }
    Ray ray = Viewport_MouseRay();
    if (dragging) { drag_entities(); return; }
    if (!flat && SplineView_Frame(cam, ray, usable)) return;      // a spline's points and handles have the mouse
    if (Gizmo_Frame(cam, ray, usable)) return;          // the handles have the mouse
    if (!usable || !IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) return;
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    Vector3 ground = { 0, 0, 0 };
    if (shift && flat) ground = flat_mouse();
    if (shift && (flat || (terrain && Terrain_Raycast(terrain, ray, 8000.0f, &ground)))) {
        // Place: a copy of the selected entity (or a new one) where the ground was clicked
        if (Selection_Primary()) {
            History_Begin("Place");                       // the copy and its move: one step
            Entity src = Selection_Primary();
            Selection_Set(src);
            SceneEdit_DuplicateSelected();
            if (Selection_Primary() && Selection_Primary() != src) {
                CTransform *tr = World_GetRaw(ed.world, Selection_Primary(), ed.ids.transform);
                CTransform before = tr ? *tr : (CTransform){ 0 };
                if (flat) ground.z = Scene_WorldPosition(ed.world, Selection_Primary()).z;
                Scene_SetWorldPosition(ed.world, Selection_Primary(), ground);
                if (tr) History_Values(Selection_Primary(), ed.ids.transform, &before, tr, sizeof *tr);
            }
            History_End();
        } else {
            SceneEdit_Create("Entity", ENTITY_NULL, ground, NULL);
        }
        return;
    }
    Entity entity = Scene_Pick(ed.world, ed.models, ray, NULL);
    if (!entity && !flat) entity = SplineView_PickCurve();       // a curve with nothing built on it has no model to hit
    if (ctrl) { if (entity) Selection_Toggle(entity); }
    else if (!entity || !flat || !Selection_Has(entity)) Selection_Set(entity);
    if (flat && entity && !ctrl) begin_drag();
}

static void flat_frame(bool inside) {
    static Vector2 pan_from;
    static float pan_moved;
    static bool pan_right;
    Vector2 m = GetMousePosition();
    if (!inside) hovered = false;
    float wheel = GetMouseWheelMove();
    if (hovered && wheel != 0 && !IsKeyDown(KEY_LEFT_CONTROL)) {   // zoom about the mouse
        Vector3 under = flat_mouse();
        float next = Clamp(flat_height * (wheel > 0 ? 1 / 1.2f : 1.2f), 1.0f, 2000.0f);
        flat_at.x = under.x + (flat_at.x - under.x) * next / flat_height;
        flat_at.y = under.y + (flat_at.y - under.y) * next / flat_height;
        flat_height = next;
    }
    if (hovered && !panning && (IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE) || IsMouseButtonPressed(MOUSE_BUTTON_RIGHT))) {
        panning = true;
        pan_right = IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
        pan_from = m;
        pan_moved = 0;
    }
    if (panning) {
        Vector2 d = Vector2Subtract(m, pan_from);
        pan_from = m;
        pan_moved += fabsf(d.x) + fabsf(d.y);
        float k = flat_height / fmaxf(1.0f, rect.height);
        flat_at.x -= d.x * k;
        flat_at.y += d.y * k;
        if (!IsMouseButtonDown(pan_right ? MOUSE_BUTTON_RIGHT : MOUSE_BUTTON_MIDDLE)) {
            panning = false;
            if (pan_right && pan_moved < 6) { flat_camera(); open_menu(); }
        }
    }
    flat_camera();
}

void Viewport_Frame(Terrain *terrain) {
    Vector2 m = GetMousePosition();
    if (Play_IsPlaying()) {
        hovered = false;
        if (flying) { flying = false; panning = false; }
        return;
    }
    bool inside = has_rect && CheckCollisionPointRec(m, rect);
    hovered = inside && area_mouse_free;
    float dt = GetFrameTime();

    if (flat) {
        flat_frame(inside);
        if (ed.tool == TOOL_ADDON && ed.world) Addons_ViewportFrame();
        else if (ed.tool == TOOL_SELECT && ed.world) select_tool(terrain);
        return;
    }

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
    if (ed.tool == TOOL_ADDON && ed.world) Addons_ViewportFrame();   // an add-on's tool (addons.h)
    else if (ed.tool == TOOL_SELECT && ed.world) select_tool(terrain);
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

// A 2D camera: the rectangle it shows on a 16:9 screen
static void draw_camera2d(Matrix m, const CCamera2D *cc, bool selected) {
    Camera3D view = Camera2D_View(cc, m, 0, 0);
    Vector3 up = view.up, right = { up.y, -up.x, 0 };
    Vector3 y = Vector3Scale(up, view.fovy * 0.5f), x = Vector3Scale(right, view.fovy * 0.5f * 16.0f / 9.0f);
    Vector3 p = { m.m12, m.m13, m.m14 };
    Vector3 k[4] = { Vector3Subtract(Vector3Subtract(p, x), y), Vector3Subtract(Vector3Add(p, x), y),
                     Vector3Add(Vector3Add(p, x), y), Vector3Add(Vector3Subtract(p, x), y) };
    Color c = selected ? (Color){ 250, 220, 60, 255 } : (Color){ 180, 140, 250, 255 };
    for (int i = 0; i < 4; i++) Draw3D_Line(k[i], k[(i + 1) % 4], c);
}

// A 2D collider's shape, in green
static void draw_collider2d(Matrix m, const CCollider2D *c) {
    float sx = sqrtf(m.m0 * m.m0 + m.m1 * m.m1), sy = sqrtf(m.m4 * m.m4 + m.m5 * m.m5);
    Vector3 p = { m.m12 + c->offset.x * sx, m.m13 + c->offset.y * sy, m.m14 };
    Color green = { 80, 230, 120, 255 };
    if (c->shape == COLLIDER2D_CIRCLE) {
        Draw3D_Circle(p, (Vector3){ 1, 0, 0 }, (Vector3){ 0, 1, 0 }, c->radius * fmaxf(sx, sy), 32, green);
        return;
    }
    float w = fabsf(c->size.x) * sx * 0.5f, h = fabsf(c->size.y) * sy * 0.5f;
    Vector3 k[4] = { { p.x - w, p.y - h, p.z }, { p.x + w, p.y - h, p.z }, { p.x + w, p.y + h, p.z }, { p.x - w, p.y + h, p.z } };
    for (int i = 0; i < 4; i++) Draw3D_Line(k[i], k[(i + 1) % 4], green);
}

// The 2D view's grid: whole units (more when zoomed far out), the axes in colour
static void draw_flat_grid(float aspect) {
    float step = 1;
    while (flat_height / step > 40) step *= 5;
    float hh = flat_height * 0.5f, hw = hh * aspect;
    for (float x = floorf((flat_at.x - hw) / step) * step; x <= flat_at.x + hw; x += step)
        Draw3D_Line((Vector3){ x, flat_at.y - hh, 0 }, (Vector3){ x, flat_at.y + hh, 0 },
                    fabsf(x) < step * 0.5f ? Pal_Raylib(Pal_Alpha(Pal()->green, 200)) : Pal_Raylib(Pal_Alpha(Pal()->overlay0, 90)));
    for (float y = floorf((flat_at.y - hh) / step) * step; y <= flat_at.y + hh; y += step)
        Draw3D_Line((Vector3){ flat_at.x - hw, y, 0 }, (Vector3){ flat_at.x + hw, y, 0 },
                    fabsf(y) < step * 0.5f ? Pal_Raylib(Pal_Alpha(Pal()->red, 200)) : Pal_Raylib(Pal_Alpha(Pal()->overlay0, 90)));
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

// The outlines of the scene's entities: boxes, lights, cameras (drawn after post-processing)
static void draw_scene_outlines(void) {
    ComponentId light_id = World_FindComponent(ed.world, "Light");
    ComponentId camera2d_id = World_FindComponent(ed.world, "Camera2D");
    ComponentId collider2d_id = World_FindComponent(ed.world, "Collider2D");
    ComponentId ids[] = { ed.ids.world_transform };
    for (Query q = World_Query(ed.world, ids, 1); Query_Next(&q);) {
        CModel *m = World_GetRaw(ed.world, q.entity, ed.ids.model);
        bool selected = Selection_Has(q.entity);
        if (m && m->path[0] && !selected) continue;
        const CCollider2D *solid = collider2d_id != COMPONENT_NONE ? World_GetRaw(ed.world, q.entity, collider2d_id) : NULL;
        if (solid && selected) draw_collider2d(((const CWorldTransform *)q.data[0])->matrix, solid);
        const CCamera2D *cam2d = camera2d_id != COMPONENT_NONE ? World_GetRaw(ed.world, q.entity, camera2d_id) : NULL;
        if (cam2d) { draw_camera2d(((const CWorldTransform *)q.data[0])->matrix, cam2d, selected); continue; }
        SpriteQuad quad;
        if (Sprite_EntityQuad(ed.world, q.entity, ed.project.root, true, &quad)) {   // a picture shows itself
            Color yellow = q.entity == Selection_Primary() ? (Color){ 250, 220, 60, 255 } : (Color){ 250, 170, 60, 255 };
            for (int i = 0; selected && i < 4; i++) Draw3D_Line(quad.pos[i], quad.pos[(i + 1) % 4], yellow);
            continue;
        }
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

static void viewport_render(Terrain *terrain);

void Viewport_Render(Terrain *terrain) {
    PROFILE_ZONE(z, "Viewport render");
    Profiler_Begin(z);
    viewport_render(terrain);
    Profiler_End(z);
}

static void viewport_render(Terrain *terrain) {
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
        PostFx_AllowLens(true);
        Play_Draw(w, h);
        Render_SetTarget((RenderImage){ 0 });
        return;
    }
    if (NkShell_Workspace() == NK_WORKSPACE_UI) {          // the UI editor's preview (nk_ui.c)
        NkUi_Render(w, h);
        Render_SetTarget((RenderImage){ 0 });
        return;
    }
    PostFx_SetRoot(ed.project.root);
    // Depth of field and motion blur are for the game's camera: here they show only while the component is selected
    ComponentId fx_id = ed.world ? World_FindComponent(ed.world, "PostFx") : COMPONENT_NONE;
    PostFx_AllowLens(fx_id != COMPONENT_NONE && Selection_Primary() != ENTITY_NULL && World_Has(ed.world, Selection_Primary(), fx_id));
    PostFx_LookFrom(&cam.position);           // (effect areas go by this view, not the scene's camera)
    if (ed.world) PostFx_Begin(ed.world);     // the scene goes through a PostFx's passes (until PostFx_End)
    Render_Clear(flat ? Pal_Raylib(Pal()->mantle) : SKY);
    Render_SetView(MatrixLookAt(cam.position, cam.target, cam.up));
    Render_SetProjection(flat
        ? MatrixOrtho(-flat_height * 0.5 * w / (h > 0 ? h : 1), flat_height * 0.5 * w / (h > 0 ? h : 1),
                      -flat_height * 0.5, flat_height * 0.5, 0.1, 6000.0)
        : MatrixPerspective(cam.fovy * DEG2RAD, (double)w / (double)(h > 0 ? h : 1), 0.1, 6000.0));
    RenderState plain = Render_GetState(), deep = plain;
    deep.depth_test = true;
    Render_SetState(deep);
    Terrain_SetFog(SKY, 0.0012f);                  // a Sky in the scene recolours it
    if (ed.world) Scene_Lighting(ed.world, ed.models, terrain, cam.position);
    if (terrain && !flat) Terrain_Draw(terrain, cam.position);
    else if (!flat) Draw3D_Grid(40, 10.0f);
    if (ed.world) Scene_Draw(ed.world, ed.models);
    if (ed.world) {                                // a preview
        Particles_Update(ed.world, GetFrameTime());
        Particles_Draw(ed.world, cam, ed.project.root);
    }
    if (ed.world) Scene_DrawViewModels(ed.world, ed.models);
    Matrix seen = Render_View(), lens = Render_Projection();
    Render_SetState(deep);
    PostFx_End();                                  // (puts back the camera from before PostFx_Begin)
    Render_SetView(seen);
    Render_SetProjection(lens);
    Render_SetState(deep);   // the tools below draw over the processed picture
    if (flat) draw_flat_grid((float)w / (float)(h > 0 ? h : 1));   // over the pictures, so it shows on full backgrounds
    if (ed.world) { draw_scene_outlines(); ColliderView_Draw(); JointView_Draw(); CellView_Draw(); NavEdit_Draw(); }
    if (ed.world) { SplineView_Draw(); ProbeView_Draw(); }
    if (terrain && ed.tool == TOOL_TERRAIN) TerrainTool_Draw3D(terrain);
    if (ed.tool == TOOL_TILES) TileTool_Draw3D();
    if (ed.tool == TOOL_VOXELS) VoxelTool_Draw3D();
    if (flat && TilePaint_Active()) TilePaint_Draw3D();
    else if (ed.tool == TOOL_SELECT) Gizmo_Draw3D(cam);
    if (ed.world) Addons_Draw3D();
    Render_SetState(plain);
    Render_SetTarget((RenderImage){ 0 });
}
