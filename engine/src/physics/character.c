#include "engine/input.h"
#include "engine/character.h"
#include "engine/gui.h"
#include "engine/physics.h"
#include "engine/network.h"
#include "engine/scene.h"
#include "engine/reflect.h"
#include <raymath.h>
#include <math.h>

#define RUNTIME (FIELD_TRANSIENT)
#define STATE   (FIELD_TRANSIENT | FIELD_READONLY)

static const FieldInfo character_fields[] = {
    REFLECT_FIELD(CCharacter, radius, FIELD_F32, .min = 0.05f, .max = 5, .step = 0.01f),
    REFLECT_FIELD(CCharacter, height, FIELD_F32, .min = 0.1f, .max = 10, .step = 0.01f, .tooltip = "Feet to the top of the head"),
    REFLECT_FIELD(CCharacter, step_height, FIELD_F32, .min = 0, .max = 2, .step = 0.01f, .tooltip = "Highest step it walks onto"),
    REFLECT_FIELD(CCharacter, max_slope, FIELD_F32, .flags = FIELD_ANGLE, .min = 0, .max = 1.5f, .tooltip = "Steeper ground is a wall"),
    REFLECT_FIELD(CCharacter, walk_speed, FIELD_F32, .min = 0, .max = 100, .step = 0.1f, .tooltip = "m/s"),
    REFLECT_FIELD(CCharacter, run_speed, FIELD_F32, .min = 0, .max = 100, .step = 0.1f, .tooltip = "m/s"),
    REFLECT_FIELD(CCharacter, jump_speed, FIELD_F32, .min = 0, .max = 100, .step = 0.1f, .tooltip = "m/s up when it jumps"),
    REFLECT_FIELD(CCharacter, acceleration, FIELD_F32, .min = 0, .max = 1000, .step = 0.5f, .tooltip = "m/s^2 (0: changes speed at once)"),
    REFLECT_FIELD(CCharacter, gravity_scale, FIELD_F32, .min = -10, .max = 10, .step = 0.1f),
    REFLECT_FIELD(CCharacter, player_input, FIELD_BOOL, .tooltip = "Walks with the player's move, run and jump actions (WASD / arrows, Shift, Space, gamepad)"),
    REFLECT_FIELD(CCharacter, face_move, FIELD_BOOL, .tooltip = "Turn to face the way it walks"),
    REFLECT_FIELD(CCharacter, move, FIELD_VEC3, .flags = RUNTIME | FIELD_HIDDEN),
    REFLECT_FIELD(CCharacter, run, FIELD_BOOL, .flags = RUNTIME | FIELD_HIDDEN),
    REFLECT_FIELD(CCharacter, jump, FIELD_BOOL, .flags = RUNTIME | FIELD_HIDDEN),
    REFLECT_FIELD(CCharacter, velocity, FIELD_VEC3, .flags = STATE),
    REFLECT_FIELD(CCharacter, vertical_speed, FIELD_F32, .flags = STATE),
    REFLECT_FIELD(CCharacter, grounded, FIELD_BOOL, .flags = STATE),
};
static const CCharacter character_defaults = {
    .radius = 0.35f, .height = 1.8f, .step_height = 0.35f, .max_slope = 0.8f,
    .walk_speed = 4.0f, .run_speed = 8.0f, .jump_speed = 5.0f, .acceleration = 40.0f,
    .gravity_scale = 1.0f, .player_input = true, .face_move = true,
};

static const char *const mode_names[] = { "Third person", "First person" };
static const FieldInfo follow_fields[] = {
    REFLECT_FIELD(CFollowCamera, target, FIELD_ENTITY, .tooltip = "The character it follows"),
    REFLECT_FIELD(CFollowCamera, mode, FIELD_ENUM, .enum_names = mode_names, .enum_count = FOLLOW_MODE_COUNT),
    REFLECT_FIELD(CFollowCamera, distance, FIELD_F32, .min = 0, .max = 100, .step = 0.1f, .tooltip = "Metres behind", .visible_if = "mode==Third person"),
    REFLECT_FIELD(CFollowCamera, height, FIELD_F32, .min = -10, .max = 10, .step = 0.05f, .tooltip = "Eyes / pivot above the feet"),
    REFLECT_FIELD(CFollowCamera, sensitivity, FIELD_F32, .min = 0, .max = 0.05f, .step = 0.0005f, .tooltip = "Radians per pixel"),
    REFLECT_FIELD(CFollowCamera, collide, FIELD_BOOL, .tooltip = "Stays out of walls", .visible_if = "mode==Third person"),
    REFLECT_FIELD(CFollowCamera, yaw, FIELD_F32, .flags = RUNTIME | FIELD_ANGLE | FIELD_HIDDEN),
    REFLECT_FIELD(CFollowCamera, pitch, FIELD_F32, .flags = RUNTIME | FIELD_ANGLE | FIELD_HIDDEN),
    REFLECT_FIELD(CFollowCamera, started, FIELD_BOOL, .flags = RUNTIME | FIELD_HIDDEN),
};
static const CFollowCamera follow_defaults = {
    .mode = FOLLOW_THIRD_PERSON, .distance = 4.0f, .height = 1.6f, .sensitivity = 0.003f, .collide = true,
};

const TypeInfo CCharacterType    = REFLECT_NAMED_TYPE(CCharacter, "CharacterController", character_fields, &character_defaults);
const TypeInfo CFollowCameraType = REFLECT_NAMED_TYPE(CFollowCamera, "FollowCamera", follow_fields, &follow_defaults);

CharacterIds Character_Register(World *world) {
    return (CharacterIds){ World_RegisterComponent(world, &CCharacterType), World_RegisterComponent(world, &CFollowCameraType) };
}

static Quaternion yaw_pitch(float yaw, float pitch) {
    return QuaternionMultiply(QuaternionFromAxisAngle((Vector3){ 0, 1, 0 }, yaw),
                              QuaternionFromAxisAngle((Vector3){ 1, 0, 0 }, pitch));
}

// ---------- Characters ----------

// The yaw of the camera following e (0 if none), so W walks the way it looks
static float camera_yaw(World *world, ComponentId fid, Entity entity) {
    for (Query q = World_Query(world, &fid, 1); Query_Next(&q);) {
        const CFollowCamera *f = q.data[0];
        if (f->target == entity) return f->yaw;
    }
    return 0;
}

static void read_keys(World *world, ComponentId fid, Entity entity, CCharacter *c) {
    Vector2 in = { 0 };
    if (Gui_WantsKeyboard() || Input_Capturing()) { c->move = (Vector3){ 0 }; c->run = false; return; }   // typing in a TextBox
    in.y = Input_ActionValue("move_forward") - Input_ActionValue("move_back");
    in.x = Input_ActionValue("move_right") - Input_ActionValue("move_left");
    float yaw = camera_yaw(world, fid, entity);
    Vector3 fwd = { -sinf(yaw), 0, -cosf(yaw) }, right = { cosf(yaw), 0, -sinf(yaw) };
    c->move = Vector3Add(Vector3Scale(fwd, in.y), Vector3Scale(right, in.x));
    c->run = Input_ActionDown("run");
    c->jump = c->jump || Input_ActionPressed("jump");
}

static void step_character(World *world, PhysicsWorld *physics, ComponentId tid, Entity entity, CCharacter *c, float dt) {
    CTransform *t = World_GetRaw(world, entity, tid);
    if (!t) return;
    Vector3 move = { c->move.x, 0, c->move.z };
    float len = Vector3Length(move);
    if (len > 1) move = Vector3Scale(move, 1 / len);
    Vector3 want = Vector3Scale(move, c->run ? c->run_speed : c->walk_speed);
    Vector3 have = { c->velocity.x, 0, c->velocity.z };
    float top = fmaxf(c->walk_speed, c->run_speed), hl = Vector3Length(have);
    if (hl > top && hl > 0) have = Vector3Scale(have, top / hl);   // a slide down a ramp or a push out of a wall must not become running speed
    Vector3 diff = Vector3Subtract(want, have);
    float most = c->acceleration * dt, d = Vector3Length(diff);
    Vector3 walk = (c->acceleration <= 0 || d <= most) ? want : Vector3Add(have, Vector3Scale(diff, most / d));

    PhysicsCharacter ch = PhysicsCharacter_Default(Scene_WorldPosition(world, entity));
    ch.radius = c->radius;
    ch.height = fmaxf(c->height, 2 * c->radius);
    ch.step_height = c->step_height;
    ch.max_slope = c->max_slope;
    ch.self = entity;
    ch.grounded = c->grounded;
    ch.vertical_speed = c->vertical_speed;
    if (c->jump && c->grounded) { ch.vertical_speed = c->jump_speed; ch.grounded = false; }
    c->jump = false;
    float g = -Physics_Gravity(physics).y * c->gravity_scale;
    PhysicsCharacter_Update(physics, &ch, walk, g, dt);

    Scene_SetWorldPosition(world, entity, ch.position);
    c->velocity = (Vector3){ ch.velocity.x, ch.vertical_speed, ch.velocity.z };
    c->vertical_speed = ch.vertical_speed;
    c->grounded = ch.grounded;
    if (c->face_move && Vector3Length(move) > 0.1f) {            // turn towards where it walks
        Quaternion to = QuaternionFromAxisAngle((Vector3){ 0, 1, 0 }, atan2f(-move.x, -move.z));
        t->rotation = QuaternionSlerp(t->rotation, to, fminf(1.0f, 12.0f * dt));
    }
}

void Character_Update(World *world, PhysicsWorld *physics, float dt) {
    if (!physics || dt <= 0) return;
    CharacterIds ids = Character_Register(world);
    ComponentId tid = World_FindComponent(world, "Transform");
    Entity list[256];
    int n = 0;
    for (Query q = World_Query(world, &ids.character, 1); Query_Next(&q) && n < 256;) list[n++] = q.entity;
    for (int i = 0; i < n; i++) {                       // each one sees the others' new places
        CCharacter *c = World_GetRaw(world, list[i], ids.character);
        if (Network_IsRemote(world, list[i])) continue;     // another player's machine walks it
        if (c->player_input) read_keys(world, ids.follow_camera, list[i], c);
        step_character(world, physics, tid, list[i], c, dt);
    }
}

// ---------- Cameras ----------

void FollowCamera_Update(World *world, const PhysicsWorld *physics, float dt) {
    CharacterIds ids = Character_Register(world);
    ComponentId tid = World_FindComponent(world, "Transform");
    Vector2 md, stick;
    Input_MouseDelta(&md.x, &md.y);                        // with the player's sensitivity and inversion
    Input_StickLook(dt, &stick.x, &stick.y);
    bool look = (IsMouseButtonDown(MOUSE_BUTTON_RIGHT) && !Gui_WantsMouse()) || IsCursorHidden();
    if (!look) md = (Vector2){ 0 };
    md = Vector2Add(md, stick);
    for (Query q = World_Query(world, &ids.follow_camera, 1); Query_Next(&q);) {
        CFollowCamera *f = q.data[0];
        CTransform *t = World_GetRaw(world, q.entity, tid);
        if (!t || !World_IsAlive(world, f->target) || f->target == q.entity) continue;
        if (!f->started) {                              // start behind the target, looking its way
            const CTransform *tt = World_GetRaw(world, f->target, tid);
            Vector3 fwd = Vector3RotateByQuaternion((Vector3){ 0, 0, -1 }, tt ? tt->rotation : QuaternionIdentity());
            f->yaw = atan2f(-fwd.x, -fwd.z);
            f->pitch = f->mode == FOLLOW_FIRST_PERSON ? 0.0f : -0.35f;
            f->started = true;
        }
        if (md.x != 0 || md.y != 0) {
            f->yaw -= md.x * f->sensitivity;
            f->pitch = Clamp(f->pitch - md.y * f->sensitivity, -1.45f, 1.45f);
        }
        Quaternion r = yaw_pitch(f->yaw, f->pitch);
        Vector3 pivot = Vector3Add(Scene_WorldPosition(world, f->target), (Vector3){ 0, f->height, 0 });
        // Stairs move the character up in jumps: follow its height smoothly (a teleport or a fall snaps)
        if (!f->started_y || fabsf(pivot.y - f->eye_y) > 2.0f) f->eye_y = pivot.y;
        else f->eye_y += (pivot.y - f->eye_y) * (1.0f - expf(-18.0f * dt));
        f->started_y = true;
        pivot.y = f->eye_y;
        Vector3 at = pivot;
        if (f->mode != FOLLOW_FIRST_PERSON) {
            Vector3 back = Vector3RotateByQuaternion((Vector3){ 0, 0, 1 }, r);
            float dist = f->distance;
            PhysicsFilter filt = { PHYS_LAYER_ALL, f->target, 0 };
            PhysicsHit h;
            if (f->collide && physics && dist > 0 && Physics_Raycast(physics, pivot, back, dist, &filt, &h))
                dist = fmaxf(h.distance - 0.2f, 0.1f);
            at = Vector3Add(pivot, Vector3Scale(back, dist));
        }
        Scene_SetWorldPosition(world, q.entity, at);
        t->rotation = r;
    }
}
