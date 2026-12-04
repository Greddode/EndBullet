#include "editor.h"
#include "dock.h"
#include "raygui.h"
#include <rlgl.h>
#include <raymath.h>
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
static RenderTexture2D rt;
static Rectangle rect;              // where the view is on screen this frame
static bool has_rect, hovered, flying, panning;
static bool area_set, area_mouse_free;   // the Nuklear shell reports the view's area (Viewport_SetArea)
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
    Terrain_SetFog(SKY, 0.0012f);
}

void Viewport_Shutdown(void) {
    if (rt.id) UnloadRenderTexture(rt);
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

Texture2D Viewport_Texture(void) { return rt.texture; }

void Viewport_SetArea(Rectangle pixels, bool mouse_free) {
    rect = pixels;
    has_rect = pixels.width >= 8 && pixels.height >= 8;
    area_set = true;
    area_mouse_free = mouse_free;
}

void Viewport_Status(char *out, size_t size) {
    snprintf(out, size, "%d FPS   %d tiles   fly speed %.0f m/s", GetFPS(), Terrain_TilesDrawn(), speed);
}

const char *Viewport_Hint(void) {
    if (flying) return NULL;
    return ed.tool == TOOL_SELECT ? "Click: select   Shift+click: place a copy   Right mouse + WASD: fly   F: frame"
                                  : "Left: brush   Right mouse + WASD: fly   Middle: pan   F: frame";
}

void Viewport_SetTool(EditorTool tool) {
    if (ed.tool != tool) { ed.tool = tool; TerrainTool_ResetStroke(); }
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

Ray Viewport_MouseRay(void) {
    Vector2 m = GetMousePosition();
    return GetScreenToWorldRayEx((Vector2){ m.x - rect.x, m.y - rect.y }, cam, (int)rect.width, (int)rect.height);
}

// The dock decides where the view is; the panel callback reports it for the next frame
void Viewport_Panel(Rectangle content, void *user) {
    (void)user;
    Viewport_SetArea(content, true);
    area_set = false;                            // raygui: hover is decided in Viewport_Frame
    if (!has_rect || !rt.id) return;
    DrawTextureRec(rt.texture, (Rectangle){ 0, 0, (float)rt.texture.width, -(float)rt.texture.height },
                   (Vector2){ content.x, content.y }, WHITE);

    // Play / Stop, top right
    bool playing = Play_IsPlaying();
    Rectangle pb = { content.x + content.width - 130, content.y + 8, 120, 30 };
    if (GuiButton(pb, playing ? "Stop (F5)" : "Play (F5)")) Play_Toggle();
    if (playing) {
        DrawRectangleLinesEx(content, 3, (Color){ 230, 80, 70, 255 });
        return;                                  // the game draws its own information
    }

    // Tools, top left
    Rectangle tb = { content.x + 8, content.y + 8, 96, 30 };
    bool sel = ed.tool == TOOL_SELECT;
    GuiToggle(tb, "Select", &sel);
    if (sel) Viewport_SetTool(TOOL_SELECT);
    tb.x += 100;
    bool ter = ed.tool == TOOL_TERRAIN;
    GuiToggle(tb, "Terrain", &ter);
    if (ter) Viewport_SetTool(TOOL_TERRAIN);
    if (ed.tool == TOOL_SELECT) {
        static const char *names[] = { "Move (W)", "Rotate (E)", "Scale (R)" };
        tb.x += 116;
        tb.width = 110;
        for (int i = 0; i < 3; i++, tb.x += 114) {
            bool on = Gizmo_Mode() == (GizmoMode)i;
            GuiToggle(tb, names[i], &on);
            if (on && Gizmo_Mode() != (GizmoMode)i) Gizmo_SetMode((GizmoMode)i);
        }
    }

    char info[160];
    Viewport_Status(info, sizeof info);
    Ed_Text(info, content.x + 10, content.y + content.height - 28, (Color){ 20, 24, 30, 220 });
    if (Viewport_Hint()) Ed_Text(Viewport_Hint(), content.x + 10, content.y + content.height - 54, (Color){ 20, 24, 30, 200 });
}

static void select_tool(Terrain *t) {
    bool usable = hovered && !flying && !panning;
    if (usable && !Editor_TextEditing() && !IsKeyDown(KEY_LEFT_CONTROL)) {
        if (IsKeyPressed(KEY_W)) Gizmo_SetMode(GIZMO_MOVE);
        if (IsKeyPressed(KEY_E)) Gizmo_SetMode(GIZMO_ROTATE);
        if (IsKeyPressed(KEY_R)) Gizmo_SetMode(GIZMO_SCALE);
    }
    Ray ray = Viewport_MouseRay();
    if (Gizmo_Frame(cam, ray, usable)) return;          // the handles have the mouse
    if (!usable || !IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) return;
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    Vector3 ground;
    if (shift && t && Terrain_Raycast(t, ray, 8000.0f, &ground)) {
        // Place: a copy of the selected entity (or a new one) where the ground was clicked
        if (Selection_Primary()) {
            Entity src = Selection_Primary();
            Selection_Set(src);
            SceneEdit_DuplicateSelected();
            if (Selection_Primary() && Selection_Primary() != src) {
                CTransform *tr = World_GetRaw(ed.world, Selection_Primary(), ed.ids.transform);
                CTransform before = tr ? *tr : (CTransform){ 0 };
                Scene_SetWorldPosition(ed.world, Selection_Primary(), ground);
                if (tr) History_Values(Selection_Primary(), ed.ids.transform, &before, tr, sizeof *tr);
            }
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
    hovered = inside && (area_set ? area_mouse_free : !Dock_Busy() && !GuiIsLocked());
    float dt = GetFrameTime();

    // Look and fly
    if (!flying && hovered && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) { flying = true; settle = 3; grab_pos = m; DisableCursor(); }
    if (flying && !IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) { flying = false; EnableCursor(); SetMousePosition((int)grab_pos.x, (int)grab_pos.y); }
    if (flying) {
        Vector2 d = GetMouseDelta();
        if (settle > 0) { settle--; d = (Vector2){ 0, 0 }; }
        yaw += d.x * 0.0035f;
        pitch = Clamp(pitch - d.y * 0.0035f, -1.55f, 1.55f);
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
    // F frames the selection (or the terrain) wherever the mouse is, e.g. right after
    // picking an entity in the Scene panel, unless a text field has the keyboard.
    bool frame_key = IsKeyPressed(KEY_F) && !flying && !Editor_TextEditing() && !IsKeyDown(KEY_LEFT_CONTROL) && !IsKeyDown(KEY_RIGHT_CONTROL);
    if (frame_key && Selection_Primary() && ed.world) {
        BoundingBox b = Scene_EntityBounds(ed.world, ed.models, Selection_Primary());
        Vector3 c = Vector3Scale(Vector3Add(b.min, b.max), 0.5f);
        float radius = fmaxf(0.5f, Vector3Distance(b.min, b.max) * 0.5f);
        float dist = radius / sinf(30.0f * DEG2RAD) * 1.2f;          // the whole box fits the 60 degree view
        glide_to = Vector3Add(c, Vector3Scale(forward(), -dist));
        gliding = true;
    } else if (frame_key && t) {
        speed = fmaxf(30.0f, Terrain_Size(t) / 12.0f);
        glide_to = Vector3Add(Terrain_Center(t), Vector3Scale(forward(), -Terrain_Size(t) * 0.8f));
        gliding = true;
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
static void draw_camera(Matrix m, const CCamera *cam, Color c) {
    Vector3 eye = { m.m12, m.m13, m.m14 };
    Vector3 x = Vector3Normalize((Vector3){ m.m0, m.m1, m.m2 }), y = Vector3Normalize((Vector3){ m.m4, m.m5, m.m6 });
    Vector3 f = Vector3Normalize((Vector3){ -m.m8, -m.m9, -m.m10 });
    float d = 1.0f, h = d * tanf(cam->fov * 0.5f * DEG2RAD), w = h * 16.0f / 9.0f;
    Vector3 mid = Vector3Add(eye, Vector3Scale(f, d)), corner[4];
    for (int i = 0; i < 4; i++)
        corner[i] = Vector3Add(mid, Vector3Add(Vector3Scale(x, (i == 0 || i == 3) ? -w : w), Vector3Scale(y, i < 2 ? h : -h)));
    for (int i = 0; i < 4; i++) { DrawLine3D(eye, corner[i], c); DrawLine3D(corner[i], corner[(i + 1) % 4], c); }
    DrawLine3D(Vector3Add(mid, Vector3Scale(y, h)), Vector3Add(mid, Vector3Scale(y, h * 1.4f)), c);   // which way is up
    if (cam->main) DrawSphere(eye, 0.06f, c);
}

static void draw_scene(void) {
    Scene_Draw(ed.world, ed.models);
    ComponentId ids[] = { ed.ids.world_transform };
    for (Query q = World_Query(ed.world, ids, 1); Query_Next(&q);) {
        CModel *m = World_GetRaw(ed.world, q.entity, ed.ids.model);
        bool selected = Selection_Has(q.entity);
        if (m && m->path[0] && !selected) continue;
        BoundingBox b = Scene_EntityBounds(ed.world, ed.models, q.entity);
        Color c = selected ? (q.entity == Selection_Primary() ? (Color){ 250, 220, 60, 255 } : (Color){ 250, 170, 60, 255 })
                           : (Color){ 60, 70, 90, 200 };
        const CCamera *camc = World_GetRaw(ed.world, q.entity, ed.ids.camera);
        if (camc) draw_camera(((const CWorldTransform *)q.data[0])->matrix, camc, selected ? c : (Color){ 230, 230, 240, 255 });
        else DrawBoundingBox(b, c);
        Entity parent = Scene_Parent(ed.world, q.entity);
        if (selected && parent) DrawLine3D(Scene_WorldPosition(ed.world, q.entity), Scene_WorldPosition(ed.world, parent), c);
    }
}

void Viewport_Render(Terrain *t) {
    if (!has_rect) return;
    int w = (int)rect.width, h = (int)rect.height;
    if (!rt.id || rt.texture.width != w || rt.texture.height != h) {
        if (rt.id) UnloadRenderTexture(rt);
        rt = LoadRenderTexture(w, h);
    }
    rlSetClipPlanes(0.1, 6000.0);      // big terrains reach well past the default 1 km
    BeginTextureMode(rt);
    if (Play_IsPlaying()) {
        Play_Draw(w, h);
        EndTextureMode();
        return;
    }
    ClearBackground(SKY);
    BeginMode3D(cam);
    if (t) Terrain_Draw(t, cam.position);
    else DrawGrid(40, 10.0f);
    if (ed.world) { draw_scene(); ColliderView_Draw(); }
    if (t && ed.tool == TOOL_TERRAIN) TerrainTool_Draw3D(t);
    if (ed.tool == TOOL_SELECT) Gizmo_Draw3D(cam);
    EndMode3D();
    EndTextureMode();
}
