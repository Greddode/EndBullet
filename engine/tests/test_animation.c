// Animation: crossfade state (Animator_Play), sampling and blending bones by hand, sockets
// following a bone, and the first-person pass doing nothing without a GPU.
#include "test.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "engine/anim_pose.h"
#include "raymath.h"
#include <stdlib.h>
#include <string.h>

static Entity animated(World *world, const char *clip) {
    Entity entity = Scene_Create(world, "Hero", ENTITY_NULL);
    CAnimator *a = World_AddRaw(world, entity, World_FindComponent(world, "Animator"));
    Reflect_SetDefaults(&CAnimatorType, a);
    snprintf(a->clip, sizeof a->clip, "%s", clip);
    return entity;
}

static CAnimator *anim_of(World *world, Entity entity) { return World_GetRaw(world, entity, World_FindComponent(world, "Animator")); }

TEST(play_crossfades) {
    World *world = World_Create();
    Scene_Register(world);
    Entity entity = animated(world, "idle");
    Scene_Animate(world, 0.5f);
    CHECK_NEAR(anim_of(world, entity)->time, 0.5, 1e-5);
    CHECK(Animator_Play(world, entity, "idle", 0.3f));                       // already playing it: no change
    CHECK(!Animator_Fading(world, entity));
    CHECK_NEAR(anim_of(world, entity)->time, 0.5, 1e-5);
    CHECK(Animator_Play(world, entity, "walk", 0.4f));
    CHECK(strcmp(Animator_Clip(world, entity), "walk") == 0);
    CHECK(Animator_Fading(world, entity));
    CHECK(strcmp(anim_of(world, entity)->from, "idle") == 0);
    CHECK_NEAR(anim_of(world, entity)->from_time, 0.5, 1e-5);                // the old clip carries on from where it was
    CHECK_NEAR(anim_of(world, entity)->time, 0.0, 1e-5);
    Scene_Animate(world, 0.3f);
    CHECK(Animator_Fading(world, entity));
    CHECK_NEAR(anim_of(world, entity)->from_time, 0.8, 1e-5);                // both clips move on while they blend
    CHECK_NEAR(anim_of(world, entity)->time, 0.3, 1e-5);
    Scene_Animate(world, 0.2f);
    CHECK(!Animator_Fading(world, entity));                                  // 0.5 s passed: done
    CHECK(anim_of(world, entity)->from[0] == 0);
    CHECK(Animator_Play(world, entity, "run", 0));                           // fade 0: a cut
    CHECK(!Animator_Fading(world, entity));
    anim_of(world, entity)->playing = false;
    CHECK(Animator_Play(world, entity, "walk", 1.0f));                       // not playing: starts at once, no fade
    CHECK(!Animator_Fading(world, entity) && anim_of(world, entity)->playing);
    Entity none = Scene_Create(world, "None", ENTITY_NULL);
    CHECK(!Animator_Play(world, none, "x", 0.1f));
    CHECK(strcmp(Animator_Clip(world, none), "") == 0);
    World_Destroy(world);
}

// A two-bone clip by hand: bone 0 slides along x from 0 to 10 over 60 frames, bone 1 turns
// a quarter turn about y
static ModelAnimation make_clip(const char *name, float x_end, int frames) {
    ModelAnimation a = { 0 };
    snprintf(a.name, sizeof a.name, "%s", name);
    a.boneCount = 2;
    a.keyframeCount = frames;
    a.keyframePoses = calloc((size_t)frames, sizeof *a.keyframePoses);
    for (int f = 0; f < frames; f++) {
        a.keyframePoses[f] = calloc(2, sizeof(Transform));
        float k = frames > 1 ? (float)f / (float)(frames - 1) : 0;
        a.keyframePoses[f][0] = (Transform){ { x_end * k, 0, 0 }, QuaternionIdentity(), { 1, 1, 1 } };
        a.keyframePoses[f][1] = (Transform){ { 0, 1, 0 }, QuaternionFromAxisAngle((Vector3){ 0, 1, 0 }, 90 * DEG2RAD * k), { 1, 1, 1 } };
    }
    return a;
}

static void free_clip(ModelAnimation *a) {
    for (int f = 0; f < a->keyframeCount; f++) free(a->keyframePoses[f]);
    free(a->keyframePoses);
}

TEST(sampling_and_blending) {
    ModelAnimation a = make_clip("slide", 10, 61);                  // exactly one second at 60 a second
    CHECK_NEAR(Anim_Frame(&a, 0.5f, true), 30, 1e-3);
    CHECK_NEAR(Anim_Frame(&a, 1.25f, true), 15, 1e-3);              // wraps
    CHECK_NEAR(Anim_Frame(&a, 1.25f, false), 60, 1e-3);             // holds the last frame
    CHECK_NEAR(Anim_Frame(&a, -0.25f, true), 45, 1e-3);
    CHECK_NEAR(Anim_Frame(NULL, 1, true), 0, 0);
    Transform t = Anim_SampleBone(&a, 30, 0);
    CHECK_NEAR(t.translation.x, 5, 1e-4);
    t = Anim_SampleBone(&a, 30.5f, 0);                              // between two keyframes
    CHECK_NEAR(t.translation.x, 5.0 + 10.0 / 60.0 * 0.5, 1e-4);
    t = Anim_SampleBone(&a, 60, 0);                                 // the last frame (no frame after it)
    CHECK_NEAR(t.translation.x, 10, 1e-4);
    t = Anim_SampleBone(&a, 30, 1);
    Vector3 fwd = Vector3RotateByQuaternion((Vector3){ 1, 0, 0 }, t.rotation);
    CHECK_NEAR(fwd.x, cos(45 * DEG2RAD), 1e-4);                     // half of the quarter turn
    CHECK_NEAR(fwd.z, -sin(45 * DEG2RAD), 1e-4);
    Transform b = Anim_SampleBone(&a, 60, 0);
    Transform mid = Anim_BlendTransform(t, b, 0.5f);
    CHECK_NEAR(mid.translation.x, 5.0, 1e-4);                       // (0 at bone 1) and (10 at bone 0) halfway
    CHECK_NEAR(Anim_Ease(0), 0, 0); CHECK_NEAR(Anim_Ease(1), 1, 0); CHECK_NEAR(Anim_Ease(0.5f), 0.5, 1e-6);
    CHECK(Anim_Ease(0.25f) < 0.25f && Anim_Ease(0.75f) > 0.75f);   // eases in and out
    Matrix m = Anim_TransformMatrix(b);
    CHECK_NEAR(m.m12, 10, 1e-4);
    // bones by name
    Model model = { 0 };
    BoneInfo bones[2] = { { "Hand.R", -1 }, { "Hip", -1 } };
    model.skeleton.boneCount = 2;
    model.skeleton.bones = bones;
    CHECK_EQ_INT(Anim_FindBone(&model, "Hip"), 1);
    CHECK_EQ_INT(Anim_FindBone(&model, "Hand.R"), 0);
    CHECK_EQ_INT(Anim_FindBone(&model, "Foot"), -1);
    CHECK_EQ_INT(Anim_FindBone(NULL, "Hip"), -1);
    free_clip(&a);
}

static bool fake_bone(const World *world, Entity me, const char *bone, Matrix *out, void *user) {
    (void)world; (void)me;
    int *calls = user;
    (*calls)++;
    if (strcmp(bone, "Hand.R") != 0) return false;
    *out = MatrixTranslate(0, 2, 0);
    return true;
}

TEST(socket_follows_bone) {
    World *world = World_Create();
    Scene_Register(world);
    int calls = 0;
    Scene_SetBoneResolver(fake_bone, &calls);
    Entity hero = Scene_Create(world, "Hero", ENTITY_NULL);
    Entity sword = Scene_Create(world, "Sword", hero);
    Entity tip = Scene_Create(world, "Tip", sword);                     // under the sword: goes with it
    Entity other = Scene_Create(world, "Other", hero);
    CTransform *ht = World_GetRaw(world, hero, World_FindComponent(world, "Transform"));
    ht->position = (Vector3){ 5, 0, 0 };
    ht->scale = (Vector3){ 2, 2, 2 };
    CTransform *tt = World_GetRaw(world, tip, World_FindComponent(world, "Transform"));
    tt->position = (Vector3){ 0, 1, 0 };
    CSocket *s = World_AddRaw(world, sword, World_FindComponent(world, "Socket"));
    Reflect_SetDefaults(&CSocketType, s);
    snprintf(s->bone, sizeof s->bone, "Hand.R");
    CSocket *so = World_AddRaw(world, other, World_FindComponent(world, "Socket"));
    snprintf(so->bone, sizeof so->bone, "Nowhere");                 // no such bone: stays at the parent's origin
    Scene_UpdateTransforms(world);
    Vector3 p = Scene_WorldPosition(world, sword);
    CHECK_NEAR(p.x, 5, 1e-4); CHECK_NEAR(p.y, 4, 1e-4);            // the bone at y 2, in a model scaled by 2
    p = Scene_WorldPosition(world, tip);
    CHECK_NEAR(p.y, 6, 1e-4);                                       // and its child 1 further up, scaled too
    p = Scene_WorldPosition(world, other);
    CHECK_NEAR(p.x, 5, 1e-4); CHECK_NEAR(p.y, 0, 1e-4);
    CHECK(calls >= 2);
    const CWorldTransform *wt = World_GetRaw(world, sword, World_FindComponent(world, "WorldTransform"));
    CHECK(wt != NULL);
    Scene_SetBoneResolver(NULL, NULL);
    Scene_UpdateTransforms(world);
    p = Scene_WorldPosition(world, sword);
    CHECK_NEAR(p.y, 0, 1e-4);                                       // no resolver: an ordinary child
    World_Destroy(world);
}

TEST(first_person_pass_needs_gpu) {
    World *world = World_Create();
    Scene_Register(world);
    Entity arms = Scene_Create(world, "Arms", ENTITY_NULL);
    CViewModel *v = World_AddRaw(world, arms, World_FindComponent(world, "ViewModel"));
    Reflect_SetDefaults(&CViewModelType, v);
    CHECK_NEAR(v->fov, 60, 0);
    CHECK(v->shadows);                                              // casts shadows unless told not to
    ModelCache *c = ModelCache_Create(".", false);
    CHECK_EQ_INT(Scene_DrawViewModels(world, c), 0);                    // gpu = false: nothing
    CHECK_EQ_INT(Scene_DrawViewModels(world, NULL), 0);
    ModelCache_Destroy(c);
    World_Destroy(world);
}

int main(void) {
    RUN(play_crossfades);
    RUN(sampling_and_blending);
    RUN(socket_follows_bone);
    RUN(first_person_pass_needs_gpu);
    return TEST_RESULT();
}
