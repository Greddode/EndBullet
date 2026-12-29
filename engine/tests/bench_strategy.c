// The overhead camera, fog of war, minimap, selection rings and game speed (strategy.h) in a window, over hills. It pans the
// camera by itself, walks a few units, and takes pictures. Needs a display.
//
//   ./bench_strategy [--frames 360] [--shot prefix]       (pictures: <prefix>-1.png ... at frames 60, 180 and 300)
#include "engine/app.h"
#include "engine/game_runtime.h"
#include "engine/gui.h"
#include "engine/scene.h"
#include "engine/strategy.h"
#include "engine/terrain.h"
#include <raylib.h>
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define UNITS 12

static Terrain *terrain;
static GameHost host;
static Project project;
static Entity unit[UNITS], camera, mini;
static int frames = 360, frame;
static const char *shot;
static double cost_ms;
static bool live;                                          // --live: the keys and the mouse move the camera (try it by hand)

static Vector3 where(int i, int f) {
    float t = (float)f * 0.01f + (float)i * 0.9f;
    return (Vector3){ 128 + 60 * cosf(t * 0.6f + (float)i) , 0, 128 + 45 * sinf(t * 0.5f + (float)i * 2) };
}

static void on_init(World *w) {
    srand(7);
    terrain = Terrain_Create(256, 1.0f);
    for (int i = 0; i < 30; i++) {
        TerrainBrush b = { TERRAIN_BRUSH_RAISE, { (float)(rand() % 256), (float)(rand() % 256) }, 14 + (float)(rand() % 24), 6, 1, 0, 0 };
        for (int k = 0; k < 20; k++) Terrain_ApplyBrush(terrain, &b, 0.1f);
    }
    host = (GameHost){ .api_version = GAME_API_VERSION, .project = &project, .world = w, .terrain = terrain, .width = 1280, .height = 720 };
    GameRuntime_Start(&host, NULL);

    camera = Scene_Create(w, "Camera", ENTITY_NULL);
    World_AddRaw(w, camera, World_FindComponent(w, "Camera"));
    COverheadCamera *rig = World_AddRaw(w, camera, World_FindComponent(w, "OverheadCamera"));
    *rig = *(const COverheadCamera *)COverheadCameraType.defaults;
    rig->focus = (Vector3){ 128, 0, 128 };
    rig->distance = 70;
    rig->yaw = 20;
    rig->edge_margin = 0;                                   // the demo moves the camera itself
    rig->keys = live;
    rig->zoom_to_cursor = live;
    if (live) rig->edge_margin = 12;

    Fog_Setup(terrain, 256, 256, 0, 0, 256, 256, 2);
    Fog_SetViewer(0);
    Fog_Show(terrain, 0);
    Minimap_Bake(terrain, 256, 0, 0, 256, 256);

    for (int i = 0; i < UNITS; i++) {
        Entity e = Scene_Create(w, "Unit", ENTITY_NULL);
        unit[i] = e;
        int team = i < 8 ? 0 : 1;
        *(CVision *)World_AddRaw(w, e, World_FindComponent(w, "Vision")) = (CVision){ .team = team, .radius = team == 0 ? 28.0f : 0.0f, .eye_height = 1.6f, .hide_in_fog = team == 1 };
        *(CSelectable *)World_AddRaw(w, e, World_FindComponent(w, "Selectable")) = (CSelectable){ .team = team, .radius = 1.3f };
        *(CMapIcon *)World_AddRaw(w, e, World_FindComponent(w, "MapIcon")) = (CMapIcon){ .color = team == 0 ? (Color){ 90, 220, 120, 255 } : (Color){ 240, 90, 80, 255 }, .size = 5, .team = team, .hide_in_fog = team == 1 };
    }
    Entity canvas = Gui_CreateCanvas(w, "HUD", ENTITY_NULL);
    mini = Gui_Create(w, GUI_KIND_MINIMAP, "Map", canvas);
    CControl *c = World_GetRaw(w, mini, World_FindComponent(w, "Control"));
    c->anchor_left = c->anchor_right = 1; c->anchor_top = c->anchor_bottom = 1;
    c->offset_left = -230; c->offset_top = -230; c->offset_right = -20; c->offset_bottom = -20;
    if (live) ScriptVM_RunString(host.scripts, "Selection.enable{ team = 0 }; Orders.enable{ team = 0 }; Events.on('orders.started', function(u, o) print('ORDER', o.kind, o.goal and o.goal.x, o.goal and o.goal.z) end); Events.on('selection.changed', function(l) print('SELECTED', #l) end)", "live");
    else ScriptVM_RunString(host.scripts, "Selection.enable{ team = 0 }; local list = {}; for u in world:each('Selectable') do list[#list + 1] = u end; mine = {}; for i = 1, 5 do mine[i] = list[i] end; Selection.set(mine)", "demo");
    GameSpeed_Set(2);
}

static void on_update(World *w, float dt) {
    (void)dt;
    double a = GetTime();
    for (int i = 0; i < UNITS; i++) {
        Vector3 p = where(i, live ? 0 : frame);
        p.y = Terrain_HeightAt(terrain, p.x, p.z);
        CTransform *t = World_GetRaw(w, unit[i], World_FindComponent(w, "Transform"));
        t->position = p;
    }
    Scene_UpdateTransforms(w);
    COverheadCamera *rig = World_GetRaw(w, camera, World_FindComponent(w, "OverheadCamera"));
    OverheadInput in = { .pan_x = frame < 120 ? 0.12f : -0.08f, .rotate = frame > 200 ? 0.4f : 0, .zoom = frame == 150 ? 2.0f : 0, .view_w = 1280, .view_h = 720 };
    if (!live) OverheadCamera_Step(w, terrain, 1.0f / 60, &in);
    else if (IsKeyPressed(KEY_HOME)) { rig->focus = (Vector3){ 128, 0, 128 }; rig->yaw = 0; }   // Home puts it back
    GameRuntime_PreUpdate(&host, 1.0f / 60);
    GameRuntime_PostUpdate(&host, 1.0f / 60);
    cost_ms += (GetTime() - a) * 1000;
    if (live && frame % 20 == 0) {
        Vector3 g;
        Vector2 su;
        Scene_WorldToScreen(w, Scene_WorldPosition(w, unit[0]), 1280, 720, &su);
        if (OverheadCamera_CursorGround(w, terrain, &g)) printf("G %.2f %.2f unit0 at %.0f %.0f yaw %.1f\n", g.x, g.z, su.x, su.y, ((const COverheadCamera *)World_GetRaw(w, camera, World_FindComponent(w, "OverheadCamera")))->yaw);
        else printf("G none unit0 at %.0f %.0f\n", su.x, su.y);
    }
}

static void on_draw(World *w) {
    Camera3D cam = { 0 };
    Scene_MainCamera(w, &cam);
    ClearBackground((Color){ 160, 190, 220, 255 });
    BeginMode3D(cam);
    Terrain_Draw(terrain, cam.position);
    for (int i = 0; i < UNITS; i++) {
        Vector3 p = Scene_WorldPosition(w, unit[i]);
        const CModel *m = NULL;
        (void)m;
        if (i >= 8 && !Fog_Visible(0, p.x, p.z)) continue;                   // the other team's, out of sight
        DrawCube((Vector3){ p.x, p.y + 0.9f, p.z }, 1.2f, 1.8f, 1.2f, i < 8 ? (Color){ 60, 170, 90, 255 } : (Color){ 220, 70, 60, 255 });
    }
    EndMode3D();
    GameRuntime_DrawUI(&host);
    if (shot && (frame == 60 || frame == 180 || frame == 300)) {
        char name[256];
        snprintf(name, sizeof name, "%s-%d.png", shot, frame / 120 + 1);
        TakeScreenshot(name);
    }
    if (++frame >= frames) App_RequestQuit();
}

static void on_shutdown(World *w) {
    const COverheadCamera *r = World_GetRaw(w, camera, World_FindComponent(w, "OverheadCamera"));
    printf("camera: yaw %.1f, distance %.1f, focus %.1f %.1f\n", r->yaw, r->distance, r->focus.x, r->focus.z);
    Fog_Clear(NULL);
    Minimap_Clear();
    GameRuntime_Stop(&host);
    Terrain_Free(terrain);
    Terrain_UnloadShared();
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) frames = atoi(argv[++i]);
        else if (strcmp(argv[i], "--live") == 0) live = true;
        else if (strcmp(argv[i], "--shot") == 0 && i + 1 < argc) shot = argv[++i];
        else { printf("Unknown option %s (see the top of bench_strategy.c)\n", argv[i]); return 1; }
    }
    AppConfig cfg = { .title = "EndBullet strategy bench", .width = 1280, .height = 720, .on_init = on_init, .on_update = on_update, .on_draw = on_draw, .on_shutdown = on_shutdown };
    App_Run(&cfg);
    printf("%d frames: update, scripts, camera and fog %.3f ms a frame\n", frame, cost_ms / frame);
    return 0;
}
