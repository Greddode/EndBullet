#ifndef ENGINE_AUDIO_H
#define ENGINE_AUDIO_H
// Audio: sounds in the world and volume groups.
//
//  - BUSES: every sound plays on a bus (volume group): master, music, sfx, voice, ambient, ui. A bus
//    volume (0..1) multiplies every sound on it, and master multiplies all of them. Players turn
//    them up and down in an options screen: Audio.SetBusVolume("music", 0.5).
//  - 3D SOUND: a sound with a position gets quieter with distance (full inside min_distance, silent
//    at max_distance) and is panned left or right by where it is from the listener. The listener is
//    the AudioListener component's entity, else the scene's main camera.
//  - AudioSource: a component that plays a sound from its entity (a campfire, a waterfall, a door).
//  - SETTINGS: with a settings file set (Audio_SetSettingsFile; the game runtime sets one), bus volumes and
//    mutes are remembered between runs: loaded when the file is set, saved shortly after any change and
//    when the game stops. A player's options survive; no Lua is needed.
//  - One-shot sounds and music from code: Audio.Play, Audio.PlayAt, Audio.PlayMusic (with a fade).
//
// Sound files are WAV, OGG, MP3 or FLAC, relative to the project. Without an audio device (a server,
// a test machine) everything still runs, silently.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/script_bind.h"
#include <raylib.h>
#include <stdbool.h>

typedef enum { AUDIO_BUS_MASTER, AUDIO_BUS_MUSIC, AUDIO_BUS_SFX, AUDIO_BUS_VOICE, AUDIO_BUS_AMBIENT, AUDIO_BUS_UI, AUDIO_BUS_COUNT } AudioBus;
typedef enum { AUDIO_ROLLOFF_LINEAR, AUDIO_ROLLOFF_INVERSE } AudioRolloff;

// bus: AudioBus. Distances in metres; spatial = false plays the same in both ears (music, UI).
typedef struct {
    char    sound[128];
    int32_t bus;
    float   volume, pitch;
    bool    loop, spatial, play_on_start;
    float   min_distance, max_distance;
    int32_t rolloff;           // AudioRolloff
} CAudioSource;
typedef struct { float volume; } CAudioListener;      // volume: scales everything the listener hears

extern EB_DATA const TypeInfo CAudioSourceType, CAudioListenerType;

// The project folder sounds are found in; call before playing (the game runtime does)
void  Audio_SetRoot(const char *root);
// Moves the sounds on: listener, distance gain, panning, fades, sources; call once a frame (the game runtime does)
void  Audio_Update(World *world, float dt);
void  Audio_StopAll(void);                              // everything, and the sound cache is emptied (a new game)
void  Audio_Shutdown(void);

// The same maths the mixer is given, for tools and tests: gain 0..1 by distance, pan -1 (left)..1 (right)
float Audio_Gain(float distance, float min_distance, float max_distance, int rolloff);
float Audio_Pan(Vector3 listener, Vector3 listener_right, Vector3 source);

EB_SCRIPT float Audio_BusVolume(const char *bus);                     // 0..1; 1 for an unknown name
EB_SCRIPT void  Audio_SetBusVolume(const char *bus, float volume);    // "master", "music", "sfx", "voice", "ambient", "ui"
EB_SCRIPT void  Audio_SetBusMuted(const char *bus, bool muted);
EB_SCRIPT bool  Audio_BusMuted(const char *bus);

// The file the bus settings are kept in ("" or NULL: none, nothing is remembered). Setting it reads the
// file if there is one. The game runtime points it into the player's data folder (a project's .saves
// folder when run from the editor).
void  Audio_SetSettingsFile(const char *path);
EB_SCRIPT bool  Audio_LoadSettings(void);     // false: no file, or none set; the buses are left as they were
EB_SCRIPT bool  Audio_SaveSettings(void);     // now, instead of waiting; false: none set, or it could not be written
EB_SCRIPT void  Audio_ResetBuses(void);       // every bus back to full volume, unmuted (and saved, with a file)

// One-shots. They return a handle (0: could not play: no such file, or no free voice) to stop or move them.
EB_SCRIPT int   Audio_Play(const char *sound, const char *bus, float volume);        // not positioned (UI, a stinger)
EB_SCRIPT int   Audio_PlayAt(const char *sound, Vector3 position, const char *bus, float volume,
                             float min_distance, float max_distance);                // positioned; 0 distances: 2 and 40 m
EB_SCRIPT int   Audio_PlayLoop(const char *sound, Vector3 position, const char *bus, float volume,
                               float min_distance, float max_distance);              // positioned, until stopped
EB_SCRIPT void  Audio_Stop(int handle);
EB_SCRIPT bool  Audio_IsPlaying(int handle);
EB_SCRIPT void  Audio_SetPosition(int handle, Vector3 position);
EB_SCRIPT void  Audio_SetVolume(int handle, float volume);
EB_SCRIPT int   Audio_VoiceCount(void);                                              // sounds playing now

// Music: one track on the music bus; a new track fades in while the old one fades out.
EB_SCRIPT void  Audio_PlayMusic(const char *sound, float fade_seconds);
EB_SCRIPT void  Audio_StopMusic(float fade_seconds);
EB_SCRIPT bool  Audio_MusicPlaying(void);

// A source component by hand
EB_SCRIPT void  Audio_PlaySource(const World *world, Entity entity);
EB_SCRIPT void  Audio_StopSource(const World *world, Entity entity);

// For tests: what a voice is being played at
bool  Audio_DebugVoice(int handle, float *gain, float *pan);
#endif
