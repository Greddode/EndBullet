#ifndef ENGINE_TIMELINE_H
#define ENGINE_TIMELINE_H
#include <stdbool.h>
#include <stdint.h>
#include "engine/script_bind.h"
#include "engine/ecs.h"
#include "engine/reflect.h"

// Timeline: cutscenes, camera moves and timed events, made of tracks along one clock. A
// .timeline file (text, JSON) holds the tracks; a Timeline component on an entity plays it:
//
//   property   a field of a component (any reflected number, vector, colour or bool: a
//              Transform's position, a Light's intensity, a Sprite's tint) on an entity found
//              by name, moved between keys. Each key has an ease for the stretch after it.
//   event      a name sent to the entity's script (on_timeline_event) at its time
//   audio      a sound played at its time (on a bus, with a volume)
//   animation  a clip started on the target's Animator (or SpriteAnimator) at its time
//   camera     a cut: the named entity's Camera or Camera2D becomes the main one
//
//   { "length": 6, "loop": false, "tracks": [
//     { "kind": "property", "name": "Door opens", "target": "Door", "component": "Transform", "field": "position",
//       "keys": [ { "t": 0, "v": [0, 0, 0] }, { "t": 2, "v": [0, 3, 0], "ease": "inout" } ] },
//     { "kind": "event", "keys": [ { "t": 2, "text": "door_open" } ] },
//     { "kind": "camera", "keys": [ { "t": 0, "text": "Main Camera" }, { "t": 3, "text": "Cutscene Camera" } ] } ] }
//
// A target is the Name of an entity, looked for below the entity that has the Timeline first,
// then in the whole world; "" or "self" is the entity that has the Timeline.
//
// What a timeline sets at a moment depends only on that moment (rotations are written as
// angles in degrees), so it can be played, paused, scrubbed and played backwards alike.
// Events, sounds and animation starts happen as time passes them, never when it is set.

#define TIMELINE_TRACKS 24
#define TIMELINE_KEYS   64

typedef enum { TRACK_PROPERTY, TRACK_EVENT, TRACK_AUDIO, TRACK_ANIMATION, TRACK_CAMERA, TRACK_KIND_COUNT } TimelineTrackKind;
typedef enum { EASE_LINEAR, EASE_STEP, EASE_IN, EASE_OUT, EASE_IN_OUT, EASE_COUNT } TimelineEase;

// What a key holds depends on its track:
//   property   value (as many numbers as the field has; a rotation is x y z in degrees; a colour
//              is r g b a, 0..255), ease
//   event      text: the name
//   audio      text: the sound file, amount: volume (1 = full)
//   animation  text: the clip, amount: crossfade seconds
//   camera     text: the entity whose camera is the main one from here on
typedef struct {
    float time;                  // seconds from the start
    float value[4];
    int32_t ease;
    char  text[64];
    float amount;
} TimelineKey;

typedef struct {
    int32_t kind;                // TimelineTrackKind
    char  name[48];              // for the editor
    char  target[64];            // the entity (property, animation); "" = the one with the Timeline
    char  component[48];         // property: the component's type name
    char  field[48];             // property: the field
    int32_t width;               // property: how many numbers a key's value holds (Timeline_FieldWidth)
    char  bus[24];               // audio: "" = "sfx"
    bool  muted;                 // the track does nothing
    TimelineKey keys[TIMELINE_KEYS];
    int   key_count;             // in time order
} TimelineTrack;

typedef struct {
    float length;                // seconds
    bool  loop;
    TimelineTrack tracks[TIMELINE_TRACKS];
    int   track_count;
} Timeline;

bool Timeline_Load(Timeline *timeline, const char *path);        // false (logged) if it cannot be read
bool Timeline_Save(const Timeline *timeline, const char *path);
// The file's text: written by Timeline_ToText (free it with free), read by FromText (false if it is not a timeline)
char *Timeline_ToText(const Timeline *timeline);
bool  Timeline_FromText(Timeline *timeline, const char *text);
void Timeline_SortKeys(TimelineTrack *track);                    // by time (stable)
const char *Timeline_EaseName(int ease);                         // "linear" ...
const char *Timeline_KindName(int kind);                         // "property" ...
// Index of the key at 'time' that was added, or -1 if the track is full. Keeps the order.
int  Timeline_AddKey(TimelineTrack *track, TimelineKey key);
void Timeline_RemoveKey(TimelineTrack *track, int index);
// How many numbers a property field holds as a key value: 0 if it cannot be animated
int  Timeline_FieldWidth(const FieldInfo *field);

// ---------- Setting a moment ----------

// Puts everything the timeline sets at 'time' into the world: properties between their keys,
// each camera cut already made. 'owner' (may be ENTITY_NULL) is where targets are looked for.
// Does not send events, play sounds or start animations. With record the value of each field
// it sets is kept first, once, for Timeline_Restore.
void Timeline_Evaluate(World *world, Entity owner, const Timeline *timeline, float time, bool record);
// The same for the editor's preview, which changes nothing for good: everything is recorded, and
// animation tracks also pose their target at the clip's time (a sprite's frame needs one
// SpriteAnimators_Update with dt 0 after this). Timeline_Restore undoes it.
void Timeline_Preview(World *world, Entity owner, const Timeline *timeline, float time);
// Puts back what Timeline_Evaluate recorded (all of it for owner, ENTITY_NULL being "no owner")
void Timeline_Restore(World *world, Entity owner);
bool Timeline_HasRecorded(const World *world);
// The entity a target names, from owner: below it first, then anywhere. ENTITY_NULL if there is none.
Entity Timeline_FindTarget(const World *world, Entity owner, const char *name);
// Reads a property track's field in the world (the numbers a key would hold); false if the
// target, component or field is missing or cannot be animated.
bool Timeline_ReadField(const World *world, Entity owner, const TimelineTrack *track, float out[4]);

// ---------- Playing ----------

// Plays a .timeline on its entity. Events and sounds are not saved with it.
typedef struct {
    char  asset[128];            // a .timeline file, relative to the project
    float speed;
    bool  playing;               // plays from the start of the game; off: a script starts it
    bool  restore;               // when it ends or is stopped, what it changed goes back
    float time;                  // (not saved)
    bool  finished;              // (not saved)
    bool  began;                 // (not saved)
    bool  dirty;                 // time was set: set the world to it (not saved)
} CTimeline;

extern EB_DATA const TypeInfo CTimelineType;

// What happened in a playing timeline: an event of its tracks, or (end) it reaching its end
typedef void (*TimelineEventFn)(Entity owner, const char *name, bool end, void *user);
typedef void (*TimelineAudioFn)(const char *sound, const char *bus, float volume, void *user);
typedef struct { TimelineEventFn event; TimelineAudioFn audio; void *user; } TimelineHooks;

// Fires what lies in (from, to] of 'timeline': events, sounds, animation starts. from < 0 includes 0.
void Timeline_Fire(World *world, Entity owner, const Timeline *timeline, float from, float to, const TimelineHooks *hooks);
// Moves every playing Timeline on by dt and sets the world to it. The hooks' callbacks come
// after all of them have moved, so they may change the world. The game runtime calls this.
void Timelines_Update(World *world, const char *root, float dt, const TimelineHooks *hooks);
// The asset a Timeline component names, kept loaded (and read again when the file changes)
const Timeline *Timeline_Asset(const char *root, const char *name);

// Starts the entity's timeline from its beginning (restart) or from where it is paused. False if it has none.
EB_SCRIPT bool  Timeline_Play(World *world, Entity entity, bool restart);
EB_SCRIPT bool  Timeline_Pause(World *world, Entity entity);
// Stops it and goes back to the start (what it changed goes back too, if its Timeline says restore)
EB_SCRIPT bool  Timeline_Stop(World *world, Entity entity);
// Jumps to a time: the world is set to it next update, with no events or sounds on the way
EB_SCRIPT bool  Timeline_Seek(World *world, Entity entity, float seconds);
EB_SCRIPT bool  Timeline_IsPlaying(const World *world, Entity entity);
EB_SCRIPT bool  Timeline_Finished(const World *world, Entity entity);    // played to its end (not looping)
EB_SCRIPT float Timeline_Time(const World *world, Entity entity);

#endif
