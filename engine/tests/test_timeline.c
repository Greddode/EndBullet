// Timeline: the file, what a moment sets, events passing, playing and the script functions
#include "test.h"
#include "engine/scene.h"
#include "engine/sprite2d.h"
#include "engine/timeline.h"
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static TimelineTrack *add_track(Timeline *t, TimelineTrackKind kind, const char *target) {
    TimelineTrack *track = &t->tracks[t->track_count++];
    memset(track, 0, sizeof *track);
    track->kind = kind;
    snprintf(track->target, sizeof track->target, "%s", target);
    return track;
}
static TimelineTrack *position_track(Timeline *t, const char *target) {
    TimelineTrack *track = add_track(t, TRACK_PROPERTY, target);
    snprintf(track->component, sizeof track->component, "Transform");
    snprintf(track->field, sizeof track->field, "position");
    track->width = 3;
    return track;
}
static void key(TimelineTrack *track, float time, float x, float y, float z, int ease) {
    Timeline_AddKey(track, (TimelineKey){ .time = time, .value = { x, y, z }, .ease = ease });
}
static void text_key(TimelineTrack *track, float time, const char *text, float amount) {
    TimelineKey k = { .time = time, .amount = amount };
    snprintf(k.text, sizeof k.text, "%s", text);
    Timeline_AddKey(track, k);
}
static Timeline *make(void) {
    Timeline *t = calloc(1, sizeof *t);
    t->length = 4;
    return t;
}
static Vector3 position_of(World *w, Entity e) {
    CTransform *t = World_GetRaw(w, e, World_FindComponent(w, "Transform"));
    return t->position;
}

TEST(a_timeline_file_keeps_what_was_written) {
    Timeline *t = make();
    t->loop = true;
    TimelineTrack *p = position_track(t, "Door");
    snprintf(p->name, sizeof p->name, "Door opens");
    key(p, 2, 0, 3, 0, EASE_IN_OUT);
    key(p, 0, 0, 0, 0, EASE_LINEAR);                       // added out of order
    TimelineTrack *e = add_track(t, TRACK_EVENT, "");
    text_key(e, 1.5f, "open", 0);
    TimelineTrack *a = add_track(t, TRACK_AUDIO, "");
    snprintf(a->bus, sizeof a->bus, "voice");
    text_key(a, 0.5f, "assets/boom.wav", 0.8f);
    a->muted = true;
    const char *path = "/tmp/eb_test_timeline.timeline";
    CHECK(Timeline_Save(t, path));
    Timeline *back = calloc(1, sizeof *back);
    CHECK(Timeline_Load(back, path));
    CHECK_NEAR(back->length, 4, 1e-6);
    CHECK(back->loop);
    CHECK_EQ_INT(back->track_count, 3);
    CHECK_EQ_INT(back->tracks[0].key_count, 2);
    CHECK_NEAR(back->tracks[0].keys[0].time, 0, 1e-6);       // in time order
    CHECK_NEAR(back->tracks[0].keys[1].value[1], 3, 1e-6);
    CHECK_EQ_INT(back->tracks[0].keys[1].ease, EASE_IN_OUT);
    CHECK(strcmp(back->tracks[0].name, "Door opens") == 0 && strcmp(back->tracks[0].target, "Door") == 0);
    CHECK(strcmp(back->tracks[1].keys[0].text, "open") == 0);
    CHECK(strcmp(back->tracks[2].bus, "voice") == 0 && back->tracks[2].muted);
    CHECK_NEAR(back->tracks[2].keys[0].amount, 0.8, 1e-6);
    CHECK(!Timeline_Load(back, "/tmp/eb_no_such.timeline"));
    free(t); free(back);
    remove(path);
}

TEST(a_property_moves_between_its_keys_and_eases) {
    World *w = World_Create();
    Scene_Register(w);
    Entity door = Scene_Create(w, "Door", ENTITY_NULL);
    Timeline *t = make();
    TimelineTrack *p = position_track(t, "Door");
    key(p, 1, 0, 0, 0, EASE_LINEAR);
    key(p, 3, 0, 4, 0, EASE_IN);
    key(p, 4, 0, 4, 8, EASE_STEP);
    Timeline_Evaluate(w, ENTITY_NULL, t, 0, false);
    CHECK_NEAR(position_of(w, door).y, 0, 1e-5);             // before the first key: the first
    Timeline_Evaluate(w, ENTITY_NULL, t, 2, false);
    CHECK_NEAR(position_of(w, door).y, 2, 1e-5);
    Timeline_Evaluate(w, ENTITY_NULL, t, 3.5f, false);       // each key's ease is for the stretch after it: 'in' gives a quarter
    CHECK_NEAR(position_of(w, door).y, 4, 1e-5);
    CHECK_NEAR(position_of(w, door).z, 2, 1e-5);
    t->tracks[0].keys[1].ease = EASE_STEP;
    Timeline_Evaluate(w, ENTITY_NULL, t, 3.5f, false);       // a step holds the earlier key until the next
    CHECK_NEAR(position_of(w, door).z, 0, 1e-5);
    t->tracks[0].keys[1].ease = EASE_IN;
    Timeline_Evaluate(w, ENTITY_NULL, t, 9, false);
    CHECK_NEAR(position_of(w, door).z, 8, 1e-5);             // after the last: the last
    t->tracks[0].keys[0].ease = EASE_IN;
    Timeline_Evaluate(w, ENTITY_NULL, t, 2, false);
    CHECK_NEAR(position_of(w, door).y, 1, 1e-5);             // u 0.5 squared, of 4
    Timeline_Evaluate(w, ENTITY_NULL, t, 0.5f, false);       // going back gives the same as going forward
    CHECK_NEAR(position_of(w, door).y, 0, 1e-5);
    free(t);
    World_Destroy(w);
}

TEST(rotations_colours_and_flags_are_animated_too) {
    World *w = World_Create();
    Scene_Register(w);
    Entity e = Scene_Create(w, "Lamp", ENTITY_NULL);
    Timeline *t = make();
    TimelineTrack *r = add_track(t, TRACK_PROPERTY, "Lamp");
    snprintf(r->component, sizeof r->component, "Transform");
    snprintf(r->field, sizeof r->field, "rotation");
    r->width = 3;
    key(r, 0, 0, 0, 0, EASE_LINEAR);
    key(r, 2, 0, 90, 0, EASE_LINEAR);
    Timeline_Evaluate(w, ENTITY_NULL, t, 1, false);
    CTransform *tr = World_GetRaw(w, e, World_FindComponent(w, "Transform"));
    Vector3 angles = QuaternionToEuler(tr->rotation);
    CHECK_NEAR(angles.y * RAD2DEG, 45, 0.01);
    float read[4];
    CHECK(Timeline_ReadField(w, ENTITY_NULL, r, read));
    CHECK_NEAR(read[1], 45, 0.01);

    World_Destroy(w);
    w = World_Create();
    Scene_Register(w);
    Entity cam = Scene_Create(w, "Cam", ENTITY_NULL);
    CCamera *c = World_AddRaw(w, cam, World_FindComponent(w, "Camera"));
    Reflect_SetDefaults(&CCameraType, c);
    TimelineTrack *f = add_track(t, TRACK_PROPERTY, "Cam");
    snprintf(f->component, sizeof f->component, "Camera");
    snprintf(f->field, sizeof f->field, "fov");
    f->width = 1;
    key(f, 0, 40, 0, 0, EASE_LINEAR);
    key(f, 2, 80, 0, 0, EASE_LINEAR);
    TimelineTrack *m = add_track(t, TRACK_PROPERTY, "Cam");
    snprintf(m->component, sizeof m->component, "Camera");
    snprintf(m->field, sizeof m->field, "main");
    m->width = 1;
    key(m, 0, 0, 0, 0, EASE_LINEAR);
    key(m, 1, 1, 0, 0, EASE_LINEAR);
    Timeline_Evaluate(w, ENTITY_NULL, t, 1, false);
    CHECK_NEAR(c->fov, 60, 1e-4);
    CHECK(c->main);                                           // flags switch at the key, they do not blend
    Timeline_Evaluate(w, ENTITY_NULL, t, 0.5f, false);
    CHECK(!c->main);
    free(t);
    World_Destroy(w);
}

TEST(targets_are_found_below_the_owner_first) {
    World *w = World_Create();
    Scene_Register(w);
    Entity elsewhere = Scene_Create(w, "Door", ENTITY_NULL);
    Entity owner = Scene_Create(w, "Scene A", ENTITY_NULL);
    Entity mine = Scene_Create(w, "Door", owner);
    CHECK(Timeline_FindTarget(w, owner, "Door") == mine);
    CHECK(Timeline_FindTarget(w, ENTITY_NULL, "Door") == elsewhere || Timeline_FindTarget(w, ENTITY_NULL, "Door") == mine);
    CHECK(Timeline_FindTarget(w, owner, "self") == owner && Timeline_FindTarget(w, owner, "") == owner);
    CHECK(Timeline_FindTarget(w, owner, "Nobody") == ENTITY_NULL);
    World_DestroyEntity(w, mine);
    CHECK(Timeline_FindTarget(w, owner, "Door") == elsewhere);       // the old answer is not kept once it is gone
    World_Destroy(w);
}

TEST(a_preview_changes_nothing_for_good) {
    World *w = World_Create();
    Scene_Register(w);
    Entity door = Scene_Create(w, "Door", ENTITY_NULL);
    CTransform *tr = World_GetRaw(w, door, World_FindComponent(w, "Transform"));
    tr->position = (Vector3){ 1, 2, 3 };
    Entity cam_a = Scene_Create(w, "A", ENTITY_NULL), cam_b = Scene_Create(w, "B", ENTITY_NULL);
    CCamera *a = World_AddRaw(w, cam_a, World_FindComponent(w, "Camera")), *b = World_AddRaw(w, cam_b, World_FindComponent(w, "Camera"));
    Reflect_SetDefaults(&CCameraType, a); Reflect_SetDefaults(&CCameraType, b);
    a->main = true;
    b->main = false;
    Timeline *t = make();
    key(position_track(t, "Door"), 0, 9, 9, 9, EASE_LINEAR);
    text_key(add_track(t, TRACK_CAMERA, ""), 0, "B", 0);
    Timeline_Preview(w, ENTITY_NULL, t, 1);
    CHECK_NEAR(position_of(w, door).x, 9, 1e-6);
    CHECK(!a->main && b->main);
    CHECK(Timeline_HasRecorded(w));
    Timeline_Preview(w, ENTITY_NULL, t, 2);                  // scrubbing on keeps the first values
    Timeline_Restore(w, ENTITY_NULL);
    CHECK_NEAR(position_of(w, door).x, 1, 1e-6);
    CHECK_NEAR(position_of(w, door).z, 3, 1e-6);
    CHECK(a->main && !b->main);
    CHECK(!Timeline_HasRecorded(w));
    free(t);
    World_Destroy(w);
}

typedef struct { int events, ends, sounds; char last[64], last_sound[64]; float volume; } Heard;
static void heard_event(Entity owner, const char *name, bool end, void *user) {
    (void)owner;
    Heard *h = user;
    if (end) h->ends++; else { h->events++; snprintf(h->last, sizeof h->last, "%s", name); }
}
static void heard_audio(const char *sound, const char *bus, float volume, void *user) {
    Heard *h = user;
    (void)bus;
    h->sounds++; h->volume = volume;
    snprintf(h->last_sound, sizeof h->last_sound, "%s", sound);
}

static const char *project_with(const char *file, const Timeline *t) {
    static char root[] = "/tmp/eb_test_timeline_proj";
    MakeDirectory(root);
    char path[300];
    snprintf(path, sizeof path, "%s/%s", root, file);
    Timeline_Save(t, path);
    return root;
}

TEST(events_and_sounds_happen_once_as_time_passes_them) {
    World *w = World_Create();
    Scene_Register(w);
    Timeline *t = make();
    text_key(add_track(t, TRACK_EVENT, ""), 0, "start", 0);
    text_key(&t->tracks[0], 1, "one", 0);
    TimelineTrack *a = add_track(t, TRACK_AUDIO, "");
    text_key(a, 2, "boom.wav", 0.5f);
    const char *root = project_with("a.timeline", t);
    Entity e = Scene_Create(w, "Show", ENTITY_NULL);
    CTimeline *c = World_AddRaw(w, e, World_FindComponent(w, "Timeline"));
    Reflect_SetDefaults(&CTimelineType, c);
    snprintf(c->asset, sizeof c->asset, "a.timeline");
    Heard h = { 0 };
    TimelineHooks hooks = { heard_event, heard_audio, &h };
    Timelines_Update(w, root, 0.5f, &hooks);
    CHECK_EQ_INT(h.events, 1);                                // the key at 0 on the first update
    CHECK(strcmp(h.last, "start") == 0);
    Timelines_Update(w, root, 0.4f, &hooks);
    CHECK_EQ_INT(h.events, 1);
    Timelines_Update(w, root, 0.2f, &hooks);
    CHECK_EQ_INT(h.events, 2);
    CHECK(strcmp(h.last, "one") == 0);
    Timelines_Update(w, root, 1.0f, &hooks);
    CHECK_EQ_INT(h.sounds, 1);
    CHECK(strcmp(h.last_sound, "boom.wav") == 0);
    CHECK_NEAR(h.volume, 0.5, 1e-6);
    CHECK(Timeline_IsPlaying(w, e) && !Timeline_Finished(w, e));
    Timelines_Update(w, root, 5.0f, &hooks);
    CHECK(Timeline_Finished(w, e) && !Timeline_IsPlaying(w, e));
    CHECK_EQ_INT(h.ends, 1);
    CHECK_NEAR(Timeline_Time(w, e), 4, 1e-6);
    Timelines_Update(w, root, 1.0f, &hooks);
    CHECK_EQ_INT(h.ends, 1);                                  // a finished timeline stays finished
    free(t);
    World_Destroy(w);
}

TEST(a_loop_starts_its_events_again_and_never_ends) {
    World *w = World_Create();
    Scene_Register(w);
    Timeline *t = make();
    t->length = 2;
    t->loop = true;
    text_key(add_track(t, TRACK_EVENT, ""), 0, "tick", 0);
    const char *root = project_with("loop.timeline", t);
    Entity e = Scene_Create(w, "Show", ENTITY_NULL);
    CTimeline *c = World_AddRaw(w, e, World_FindComponent(w, "Timeline"));
    Reflect_SetDefaults(&CTimelineType, c);
    snprintf(c->asset, sizeof c->asset, "loop.timeline");
    Heard h = { 0 };
    TimelineHooks hooks = { heard_event, heard_audio, &h };
    for (int i = 0; i < 6; i++) Timelines_Update(w, root, 1.0f, &hooks);     // 6 s of a 2 s loop
    CHECK_EQ_INT(h.events, 4);                                // at 0, 2, 4 and 6
    CHECK_EQ_INT(h.ends, 0);
    CHECK(Timeline_IsPlaying(w, e));
    free(t);
    World_Destroy(w);
}

TEST(play_pause_seek_and_stop_from_a_script) {
    World *w = World_Create();
    Scene_Register(w);
    Entity door = Scene_Create(w, "Door", ENTITY_NULL);
    Timeline *t = make();
    key(position_track(t, "Door"), 0, 0, 0, 0, EASE_LINEAR);
    key(&t->tracks[0], 4, 0, 8, 0, EASE_LINEAR);
    text_key(add_track(t, TRACK_EVENT, ""), 3, "late", 0);
    const char *root = project_with("s.timeline", t);
    Entity e = Scene_Create(w, "Show", ENTITY_NULL);
    CHECK(!Timeline_Play(w, e, true));                        // no Timeline component
    CTimeline *c = World_AddRaw(w, e, World_FindComponent(w, "Timeline"));
    Reflect_SetDefaults(&CTimelineType, c);
    snprintf(c->asset, sizeof c->asset, "s.timeline");
    c->playing = false;
    Heard h = { 0 };
    TimelineHooks hooks = { heard_event, heard_audio, &h };
    Timelines_Update(w, root, 1.0f, &hooks);
    CHECK_NEAR(Timeline_Time(w, e), 0, 1e-6);                 // waits for the script
    CHECK(Timeline_Play(w, e, true));
    Timelines_Update(w, root, 1.0f, &hooks);
    CHECK_NEAR(position_of(w, door).y, 2, 1e-5);
    CHECK(Timeline_Pause(w, e));
    Timelines_Update(w, root, 1.0f, &hooks);
    CHECK_NEAR(position_of(w, door).y, 2, 1e-5);
    CHECK(Timeline_Seek(w, e, 3.5f));                         // jumping over the 'late' key sends nothing
    Timelines_Update(w, root, 0.0f, &hooks);
    CHECK_NEAR(position_of(w, door).y, 7, 1e-5);
    CHECK_EQ_INT(h.events, 0);
    CHECK(Timeline_Play(w, e, false));
    Timelines_Update(w, root, 0.25f, &hooks);
    CHECK_NEAR(Timeline_Time(w, e), 3.75f, 1e-5);
    CHECK_EQ_INT(h.events, 0);
    CHECK(Timeline_Stop(w, e));
    Timelines_Update(w, root, 0.0f, &hooks);
    CHECK_NEAR(position_of(w, door).y, 0, 1e-5);              // stopped: back at the start
    CHECK(!Timeline_IsPlaying(w, e));
    free(t);
    World_Destroy(w);
}

TEST(restore_puts_back_what_a_finished_cutscene_changed) {
    World *w = World_Create();
    Scene_Register(w);
    Entity door = Scene_Create(w, "Door", ENTITY_NULL);
    CTransform *tr = World_GetRaw(w, door, World_FindComponent(w, "Transform"));
    tr->position = (Vector3){ 5, 5, 5 };
    Timeline *t = make();
    t->length = 1;
    key(position_track(t, "Door"), 0, 0, 0, 0, EASE_LINEAR);
    const char *root = project_with("r.timeline", t);
    Entity e = Scene_Create(w, "Show", ENTITY_NULL);
    CTimeline *c = World_AddRaw(w, e, World_FindComponent(w, "Timeline"));
    Reflect_SetDefaults(&CTimelineType, c);
    snprintf(c->asset, sizeof c->asset, "r.timeline");
    c->restore = true;
    Timelines_Update(w, root, 0.5f, NULL);
    CHECK_NEAR(position_of(w, door).x, 0, 1e-6);
    Timelines_Update(w, root, 1.0f, NULL);
    CHECK(Timeline_Finished(w, e));
    CHECK_NEAR(position_of(w, door).x, 5, 1e-6);
    free(t);
    World_Destroy(w);
}

TEST(an_animation_track_starts_the_clip_as_time_passes_it) {
    World *w = World_Create();
    Scene_Register(w);
    Entity hero = Scene_Create(w, "Hero", ENTITY_NULL);
    CAnimator *a = World_AddRaw(w, hero, World_FindComponent(w, "Animator"));
    Reflect_SetDefaults(&CAnimatorType, a);
    snprintf(a->clip, sizeof a->clip, "idle");
    Timeline *t = make();
    text_key(add_track(t, TRACK_ANIMATION, "Hero"), 1, "walk", 0.2f);
    Timeline_Fire(w, ENTITY_NULL, t, -1, 0.5f, NULL);
    CHECK(strcmp(Animator_Clip(w, hero), "idle") == 0);
    Timeline_Fire(w, ENTITY_NULL, t, 0.5f, 1.0f, NULL);
    CHECK(strcmp(Animator_Clip(w, hero), "walk") == 0);
    CHECK(Animator_Fading(w, hero));
    Timeline_Preview(w, ENTITY_NULL, t, 1.5f);               // a preview poses it at the clip's time instead
    CHECK_NEAR(a->time, 0.5, 1e-5);
    Timeline_Restore(w, ENTITY_NULL);
    CHECK(strcmp(Animator_Clip(w, hero), "walk") == 0);
    free(t);
    World_Destroy(w);
}

TEST(the_component_is_saved_without_its_clock) {
    CTimeline c;
    Reflect_SetDefaults(&CTimelineType, &c);
    snprintf(c.asset, sizeof c.asset, "x.timeline");
    c.time = 2; c.finished = true;
    struct cJSON *json = Reflect_ToJSON(&CTimelineType, &c, NULL, NULL);
    CHECK(json != NULL);
    CTimeline back;
    Reflect_SetDefaults(&CTimelineType, &back);
    CHECK(Reflect_FromJSON(&CTimelineType, &back, json, NULL, NULL));
    CHECK(strcmp(back.asset, "x.timeline") == 0);
    CHECK_NEAR(back.time, 0, 1e-6);
    CHECK(Reflect_Validate(&CTimelineType));
    extern void cJSON_Delete(struct cJSON *);
    cJSON_Delete(json);
}

int main(void) {
    RUN(a_timeline_file_keeps_what_was_written);
    RUN(a_property_moves_between_its_keys_and_eases);
    RUN(rotations_colours_and_flags_are_animated_too);
    RUN(targets_are_found_below_the_owner_first);
    RUN(a_preview_changes_nothing_for_good);
    RUN(events_and_sounds_happen_once_as_time_passes_them);
    RUN(a_loop_starts_its_events_again_and_never_ends);
    RUN(play_pause_seek_and_stop_from_a_script);
    RUN(restore_puts_back_what_a_finished_cutscene_changed);
    RUN(an_animation_track_starts_the_clip_as_time_passes_it);
    RUN(the_component_is_saved_without_its_clock);
    return TEST_RESULT();
}
