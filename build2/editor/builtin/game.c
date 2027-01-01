// EndBullet Game: the game. Starter code from the EndBullet editor: a 2D camera (Camera2D) is left
// to the scripts; if the main camera has a FollowCamera, you walk its CharacterController around (the engine moves both, see
// engine/character.h); with an OverheadCamera the rig moves it (strategy.h); otherwise you fly the camera (WASD, Q/E, right mouse to look).
// Make it yours.
//
// Hot reload: the editor rebuilds and reloads this code while you play, keeping State.
// Keep everything in State, and no pointers into this code there (see engine/game_api.h).
#include "engine/game_api.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "engine/postfx.h"
#include "engine/sprite2d.h"
#include "engine/character.h"
#include "engine/terrain.h"
#include "engine/particles.h"
#include "engine/gui.h"
#include <raylib.h>
#include <raymath.h>
#include <math.h>

typedef struct {
    ModelCache *models;          // the host's models (host->models): fine across reloads
    Entity      camera;          // the camera the player moves
    float       yaw, pitch;      // where it looks, radians
    bool        own_models;      // made here (an old host without host->models)
} State;

static Quaternion look(const State *s) {
    return QuaternionMultiply(QuaternionFromAxisAngle((Vector3){ 0, 1, 0 }, s->yaw),
                              QuaternionFromAxisAngle((Vector3){ 1, 0, 0 }, s->pitch));
}

static void start(void *state, GameHost *host) {
    State *s = state;
    s->models = host->models ? host->models : ModelCache_Create(host->project->root, true);
    s->own_models = !host->models;
    Scene_UpdateTransforms(host->world);
    s->camera = Scene_MainCamera(host->world, NULL);
    if (!s->camera) {                                   // a scene with no camera: make one
        s->camera = Scene_Create(host->world, "Player Camera", ENTITY_NULL);
        Scene_SetWorldPosition(host->world, s->camera, (Vector3){ 0, 2, 6 });
        CCamera *c = World_AddRaw(host->world, s->camera, World_FindComponent(host->world, "Camera"));
        if (c) *c = (CCamera){ 60.0f, true };
        Scene_UpdateTransforms(host->world);
    }
    Camera3D cam;
    if (Scene_MainCamera(host->world, &cam)) {          // start looking the way it faces
        Vector3 d = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
        s->yaw = atan2f(-d.x, -d.z);
        s->pitch = asinf(Clamp(d.y, -1.0f, 1.0f));
    }
}

static void update(void *state, GameHost *host, float dt) {
    State *s = state;
    // Esc leaves (not while typing in the UI: there it lets go of the text box)
    if (!host->in_editor && IsKeyPressed(KEY_ESCAPE) && !Gui_WantsKeyboard()) { host->quit(); return; }
    CTransform *t = World_GetRaw(host->world, s->camera, World_FindComponent(host->world, "Transform"));
    if (!t || World_Has(host->world, s->camera, World_FindComponent(host->world, "FollowCamera")) ||
        World_Has(host->world, s->camera, World_FindComponent(host->world, "Camera2D")) ||     // 2D: scripts move it
        World_Has(host->world, s->camera, World_FindComponent(host->world, "OverheadCamera"))) {   // overhead: the rig moves it (strategy.h)
        Particles_Update(host->world, dt);                  // smoke, sparks, fog
        Scene_Animate(host->world, dt);             // a FollowCamera moves it (character.h)
        Scene_UpdateTransforms(host->world);
        return;
    }
    if (Gui_WantsKeyboard()) { Scene_Animate(host->world, dt); Scene_UpdateTransforms(host->world); return; }   // typing in the UI
    if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT) && !Gui_WantsMouse()) {
        Vector2 md = GetMouseDelta();
        s->yaw -= md.x * 0.003f;
        s->pitch = Clamp(s->pitch - md.y * 0.003f, -1.5f, 1.5f);
    }
    Quaternion q = look(s);
    Vector3 fwd = Vector3RotateByQuaternion((Vector3){ 0, 0, -1 }, q);
    Vector3 right = Vector3RotateByQuaternion((Vector3){ 1, 0, 0 }, q);
    Vector3 move = { 0 };
    if (IsKeyDown(KEY_W)) move = Vector3Add(move, fwd);
    if (IsKeyDown(KEY_S)) move = Vector3Subtract(move, fwd);
    if (IsKeyDown(KEY_D)) move = Vector3Add(move, right);
    if (IsKeyDown(KEY_A)) move = Vector3Subtract(move, right);
    if (IsKeyDown(KEY_E)) move.y += 1;
    if (IsKeyDown(KEY_Q)) move.y -= 1;
    float speed = IsKeyDown(KEY_LEFT_SHIFT) ? 25.0f : 6.0f;
    if (Vector3Length(move) > 0) t->position = Vector3Add(t->position, Vector3Scale(Vector3Normalize(move), speed * dt));
    if (host->terrain) {                                // stay above the ground
        float ground = Terrain_HeightAt(host->terrain, t->position.x, t->position.z) + 1.7f;
        if (t->position.y < ground) t->position.y = ground;
    }
    t->rotation = q;
    Scene_Animate(host->world, dt);                     // models with an Animator play their clip
    Scene_UpdateTransforms(host->world);
}

static void draw(void *state, GameHost *host) {
    State *s = state;
    Camera3D cam = { { 0, 2, 6 }, { 0, 0, 0 }, { 0, 1, 0 }, 60.0f, CAMERA_PERSPECTIVE };
    Scene_MainCamera(host->world, &cam);
    PostFx_SetRoot(host->project->root);
    PostFx_Begin(host->world);                             // a PostFx component: tone mapping, bloom, vignette (postfx.h)
    ClearBackground((Color){ 150, 185, 220, 255 });
    BeginMode3D(cam);
    Scene_Lighting(host->world, s->models, host->terrain, cam.position);   // lights and shadows
    if (host->terrain) Terrain_Draw(host->terrain, cam.position);
    else if (cam.projection == CAMERA_PERSPECTIVE) DrawGrid(40, 1.0f);
    Scene_Draw(host->world, s->models);
    // Characters without a Model: a capsule, so you can see them
    ComponentId cc = World_FindComponent(host->world, "CharacterController");
    ComponentId mid = World_FindComponent(host->world, "Model");
    for (Query q = World_Query(host->world, &cc, 1); Query_Next(&q);) {
        if (World_Has(host->world, q.entity, mid)) continue;
        const CCharacter *c = q.data[0];
        Vector3 feet = Scene_WorldPosition(host->world, q.entity);
        DrawCapsule(Vector3Add(feet, (Vector3){ 0, c->radius, 0 }), Vector3Add(feet, (Vector3){ 0, c->height - c->radius, 0 }),
                    c->radius, 12, 6, (Color){ 230, 140, 60, 255 });
    }
    Particles_Draw(host->world, cam, host->project->root);   // after the solid things
    Scene_DrawViewModels(host->world, s->models);            // first-person arms and weapons, over everything
    EndMode3D();
    PostFx_End();                                          // (also with no PostFx: draw hooks run here)
    // 2D on top goes here (DrawText, DrawRectangle ...). The scene's UI (the help text, menus:
    // the editor's UI workspace, engine/gui.h) is drawn over this by the engine afterwards.
}

static void stop(void *state, GameHost *host) {
    (void)host;
    State *s = state;
    if (s->own_models) ModelCache_Destroy(s->models);
}

static const GameAPI api = {
    .api_version = GAME_API_VERSION,
    .name = "EndBullet Game",
    .state_size = sizeof(State),
    .start = start, .update = update, .draw = draw, .stop = stop,
};

GAME_EXPORT const GameAPI *Game_GetAPI(void) { return &api; }
