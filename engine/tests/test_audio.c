// Audio: distance gain, panning, buses, one-shots, sources on entities, music fades.
// There is no audio device in a test run: sounds start and never finish by themselves, which is
// what lets the state be checked.
#include "test.h"
#include "test_files.h"
#include "engine/audio.h"
#include "engine/scene.h"
#include <math.h>
#include <raymath.h>
#include <stdint.h>

#define DIR "test_audio_tmp"

// A 16-bit mono WAV, 0.5 s of a quiet tone
static void put_wav(const char *path) {
    enum { RATE = 8000, N = RATE / 2 };
    unsigned char h[44 + N * 2];
    memcpy(h, "RIFF", 4);
    uint32_t v = 36 + N * 2; memcpy(h + 4, &v, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    v = 16; memcpy(h + 16, &v, 4);
    uint16_t s = 1; memcpy(h + 20, &s, 2); memcpy(h + 22, &s, 2);
    v = RATE; memcpy(h + 24, &v, 4);
    v = RATE * 2; memcpy(h + 28, &v, 4);
    s = 2; memcpy(h + 32, &s, 2);
    s = 16; memcpy(h + 34, &s, 2);
    memcpy(h + 36, "data", 4);
    v = N * 2; memcpy(h + 40, &v, 4);
    for (int i = 0; i < N; i++) { int16_t x = (int16_t)(2000 * sinf(i * 0.2f)); memcpy(h + 44 + i * 2, &x, 2); }
    put_file(path, h, sizeof h);
}

TEST(distance_gain_and_pan_maths) {
    CHECK_NEAR(Audio_Gain(1, 2, 40, AUDIO_ROLLOFF_LINEAR), 1.0, 1e-6);          // inside the near distance
    CHECK_NEAR(Audio_Gain(2, 2, 40, AUDIO_ROLLOFF_LINEAR), 1.0, 1e-6);
    CHECK_NEAR(Audio_Gain(21, 2, 40, AUDIO_ROLLOFF_LINEAR), 0.5, 1e-6);         // halfway
    CHECK_NEAR(Audio_Gain(40, 2, 40, AUDIO_ROLLOFF_LINEAR), 0.0, 1e-6);
    CHECK_NEAR(Audio_Gain(100, 2, 40, AUDIO_ROLLOFF_LINEAR), 0.0, 1e-6);
    CHECK_NEAR(Audio_Gain(4, 2, 40, AUDIO_ROLLOFF_INVERSE), 0.5, 1e-6);         // inverse: min / distance
    CHECK(Audio_Gain(39, 2, 40, AUDIO_ROLLOFF_INVERSE) < 0.05f);                // and gone by the far distance
    CHECK_NEAR(Audio_Gain(40, 2, 40, AUDIO_ROLLOFF_INVERSE), 0.0, 1e-6);
    CHECK_NEAR(Audio_Gain(1, 5, 5, AUDIO_ROLLOFF_LINEAR), 1.0, 1e-6);           // a degenerate range does not divide by zero
    CHECK_NEAR(Audio_Gain(6, 5, 5, AUDIO_ROLLOFF_LINEAR), 0.0, 1e-6);
    float prev = 2;
    for (float d = 0; d <= 50; d += 0.5f) {                                      // never louder further away
        float g = Audio_Gain(d, 2, 40, AUDIO_ROLLOFF_INVERSE);
        CHECK(g <= prev + 1e-6f && g >= 0);
        prev = g;
    }
    Vector3 l = { 0, 0, 0 }, right = { 1, 0, 0 };
    CHECK(Audio_Pan(l, right, (Vector3){ 10, 0, 0 }) > 0.8f);                   // to the right
    CHECK(Audio_Pan(l, right, (Vector3){ -10, 0, 0 }) < -0.8f);
    CHECK_NEAR(Audio_Pan(l, right, (Vector3){ 0, 0, -10 }), 0, 1e-6);           // straight ahead
    CHECK_NEAR(Audio_Pan(l, right, (Vector3){ 0, 0, 10 }), 0, 1e-6);            // behind: no side
    CHECK_NEAR(Audio_Pan(l, right, (Vector3){ 0.01f, 0, 0 }), 0, 1e-6);         // on top of the listener
}

TEST(buses) {
    CHECK_NEAR(Audio_BusVolume("music"), 1, 1e-6);
    Audio_SetBusVolume("music", 0.25f);
    CHECK_NEAR(Audio_BusVolume("music"), 0.25f, 1e-6);
    Audio_SetBusVolume("music", 7);                                              // clamped
    CHECK_NEAR(Audio_BusVolume("music"), 1, 1e-6);
    Audio_SetBusVolume("nope", 0.5f);                                            // unknown: ignored, with a message
    CHECK_NEAR(Audio_BusVolume("nope"), 1, 1e-6);
    CHECK(!Audio_BusMuted("sfx"));
    Audio_SetBusMuted("sfx", true);
    CHECK(Audio_BusMuted("sfx"));
    Audio_SetBusMuted("sfx", false);
}

static World *scene_with_camera(Vector3 at, Vector3 look) {
    World *world = World_Create();
    Scene_Register(world);
    Entity cam = Scene_Create(world, "Camera", ENTITY_NULL);
    World_AddRaw(world, cam, World_FindComponent(world, "Camera"));
    Scene_SetWorldPosition(world, cam, at);
    CTransform *t = World_GetRaw(world, cam, World_FindComponent(world, "Transform"));
    Matrix m = MatrixInvert(MatrixLookAt(at, look, (Vector3){ 0, 1, 0 }));
    t->rotation = QuaternionFromMatrix(m);
    ((CCamera *)World_GetRaw(world, cam, World_FindComponent(world, "Camera")))->main = true;
    Scene_UpdateTransforms(world);
    return world;
}

TEST(one_shots_buses_and_listener) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_wav(DIR "/beep.wav");
    Audio_SetRoot(DIR);
    World *world = scene_with_camera((Vector3){ 0, 0, 0 }, (Vector3){ 0, 0, -1 });
    CHECK_EQ_INT(Audio_Play("missing.wav", "sfx", 1), 0);                        // no such file: 0, with a message
    put_text(DIR "/broken.wav", "this is not a sound");
    CHECK_EQ_INT(Audio_Play("broken.wav", "sfx", 1), 0);                         // not a sound file: 0 as well
    int near_right = Audio_PlayAt("beep.wav", (Vector3){ 3, 0, 0 }, "sfx", 1, 2, 40);
    int far_left = Audio_PlayAt("beep.wav", (Vector3){ -30, 0, 0 }, "sfx", 1, 2, 40);
    int flat = Audio_Play("beep.wav", "ui", 0.5f);
    CHECK(near_right && far_left && flat);
    CHECK_EQ_INT(Audio_VoiceCount(), 3);
    Audio_Update(world, 0.016f);
    float g, p;
    CHECK(Audio_DebugVoice(near_right, &g, &p));
    CHECK(g > 0.9f && p > 0.5f);                                                // loud, on the right
    CHECK(Audio_DebugVoice(far_left, &g, &p));
    CHECK(g > 0.1f && g < 0.4f && p < -0.5f);                                   // quiet, on the left
    CHECK(Audio_DebugVoice(flat, &g, &p));
    CHECK_NEAR(g, 0.5, 1e-5);                                                   // not positioned: its own volume, centred
    CHECK_NEAR(p, 0, 1e-6);
    Audio_SetBusVolume("sfx", 0.5f);
    Audio_SetBusVolume("master", 0.5f);
    Audio_Update(world, 0.016f);
    Audio_DebugVoice(near_right, &g, NULL);
    CHECK(g > 0.2f && g < 0.26f);                                               // 1 * 0.5 * 0.5
    Audio_DebugVoice(flat, &g, NULL);
    CHECK_NEAR(g, 0.5 * 0.5, 1e-5);                                             // the ui bus is untouched, master is not
    Audio_SetBusMuted("master", true);
    Audio_Update(world, 0.016f);
    Audio_DebugVoice(near_right, &g, NULL);
    CHECK_NEAR(g, 0, 1e-6);
    Audio_SetBusMuted("master", false);
    Audio_SetBusVolume("sfx", 1);
    Audio_SetBusVolume("master", 1);
    Audio_SetPosition(near_right, (Vector3){ -3, 0, 0 });                        // moved to the left
    Audio_DebugVoice(near_right, NULL, &p);
    CHECK(p < -0.5f);
    CHECK(Audio_IsPlaying(near_right));
    Audio_Stop(near_right);
    CHECK(!Audio_IsPlaying(near_right));
    CHECK(!Audio_DebugVoice(near_right, NULL, NULL));                           // a stale handle is not another sound's
    int again = Audio_Play("beep.wav", "sfx", 1);
    CHECK(again != near_right);
    CHECK(!Audio_IsPlaying(near_right));
    Audio_StopAll();
    CHECK_EQ_INT(Audio_VoiceCount(), 0);
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(listener_turns_with_the_camera) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_wav(DIR "/beep.wav");
    Audio_SetRoot(DIR);
    World *world = scene_with_camera((Vector3){ 0, 0, 0 }, (Vector3){ 1, 0, 0 });    // looks along +X: +Z is on its right
    int h = Audio_PlayAt("beep.wav", (Vector3){ 0, 0, 5 }, "sfx", 1, 2, 40);
    Audio_Update(world, 0.016f);
    float p;
    Audio_DebugVoice(h, NULL, &p);
    CHECK(p > 0.5f);
    Audio_StopAll();
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(sources_follow_entities_and_stop_with_them) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_wav(DIR "/beep.wav");
    Audio_SetRoot(DIR);
    World *world = scene_with_camera((Vector3){ 0, 0, 0 }, (Vector3){ 0, 0, -1 });
    Entity fire = Scene_Create(world, "Fire", ENTITY_NULL);
    CAudioSource *s = World_AddRaw(world, fire, World_FindComponent(world, "AudioSource"));
    Reflect_SetDefaults(&CAudioSourceType, s);
    snprintf(s->sound, sizeof s->sound, "beep.wav");
    s->loop = true;
    Scene_SetWorldPosition(world, fire, (Vector3){ 21, 0, 0 });                      // halfway out
    Scene_UpdateTransforms(world);
    CHECK_EQ_INT(Audio_VoiceCount(), 0);
    Audio_Update(world, 0.016f);                                                     // play_on_start
    CHECK_EQ_INT(Audio_VoiceCount(), 1);
    Audio_Update(world, 0.016f);
    CHECK_EQ_INT(Audio_VoiceCount(), 1);                                         // not started twice
    Scene_SetWorldPosition(world, fire, (Vector3){ 0, 0, -1 });                      // right next to the listener
    Scene_UpdateTransforms(world);
    Audio_Update(world, 0.016f);
    Audio_PlaySource(world, fire);                                                   // by hand: replaces, not stacks
    CHECK_EQ_INT(Audio_VoiceCount(), 1);
    Audio_StopSource(world, fire);
    CHECK_EQ_INT(Audio_VoiceCount(), 0);
    Audio_Update(world, 0.016f);
    CHECK_EQ_INT(Audio_VoiceCount(), 0);                                         // stopped stays stopped
    Audio_PlaySource(world, fire);
    CHECK_EQ_INT(Audio_VoiceCount(), 1);
    Scene_DestroyTree(world, fire);
    Audio_Update(world, 0.016f);
    CHECK_EQ_INT(Audio_VoiceCount(), 0);                                         // the entity is gone, so is the sound
    Audio_StopAll();
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(many_sounds_reuse_the_quietest_voice) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_wav(DIR "/beep.wav");
    Audio_SetRoot(DIR);
    World *world = scene_with_camera((Vector3){ 0, 0, 0 }, (Vector3){ 0, 0, -1 });
    int handles[100];
    for (int i = 0; i < 100; i++) {
        handles[i] = Audio_PlayAt("beep.wav", (Vector3){ (float)i * 0.4f, 0, 0 }, "sfx", 1, 2, 40);
        Audio_Update(world, 0.016f);
        CHECK(handles[i] != 0);
    }
    CHECK(Audio_VoiceCount() <= 48);
    CHECK(Audio_IsPlaying(handles[99]));                                         // the newest got a voice
    Audio_StopAll();
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(music_fades) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_wav(DIR "/a.wav");
    put_wav(DIR "/b.wav");
    Audio_SetRoot(DIR);
    World *world = scene_with_camera((Vector3){ 0, 0, 0 }, (Vector3){ 0, 0, -1 });
    CHECK(!Audio_MusicPlaying());
    Audio_PlayMusic("a.wav", 0);
    CHECK(Audio_MusicPlaying());
    Audio_PlayMusic("b.wav", 2.0f);                                              // a fades out, b in
    for (int i = 0; i < 60; i++) Audio_Update(world, 0.05f);                         // 3 s
    CHECK(Audio_MusicPlaying());
    Audio_StopMusic(1.0f);
    CHECK(!Audio_MusicPlaying());                                                // the track is leaving
    for (int i = 0; i < 40; i++) Audio_Update(world, 0.05f);
    CHECK(!Audio_MusicPlaying());
    Audio_PlayMusic("missing.ogg", 1);                                           // a missing file changes nothing
    CHECK(!Audio_MusicPlaying());
    Audio_StopAll();
    World_Destroy(world);
    remove_tree(DIR);
}

TEST(bus_settings_are_remembered) {
    remove_tree(DIR);
    Audio_ResetBuses();
    CHECK(!Audio_LoadSettings());                                   // no file set: nothing to read
    CHECK(!Audio_SaveSettings());
    Audio_SetSettingsFile(DIR "/data/audio.cfg");                   // (the folder does not exist yet)
    CHECK_NEAR(Audio_BusVolume("music"), 1.0, 1e-6);                // no file yet: unchanged
    Audio_SetBusVolume("music", 0.4f);
    Audio_SetBusMuted("sfx", true);
    CHECK(Audio_SaveSettings());                                    // and the folder was made
    Audio_ResetBuses();
    CHECK_NEAR(Audio_BusVolume("music"), 1.0, 1e-6);
    CHECK(!Audio_BusMuted("sfx"));
    CHECK(Audio_LoadSettings());
    CHECK_NEAR(Audio_BusVolume("music"), 0.4, 1e-4);
    CHECK(Audio_BusMuted("sfx"));
    CHECK_NEAR(Audio_BusVolume("master"), 1.0, 1e-6);

    // A change is saved by itself once things have been quiet a moment, and when the game stops
    World *world = World_Create();
    Scene_Register(world);
    Audio_SetBusVolume("voice", 0.25f);
    Audio_Update(world, 0.1f);                                          // too soon
    Audio_SetSettingsFile(DIR "/data/audio.cfg");                   // (reads the file again: the change is not there yet)
    CHECK_NEAR(Audio_BusVolume("voice"), 1.0, 1e-6);
    Audio_SetBusVolume("voice", 0.25f);
    Audio_Update(world, 0.3f);
    Audio_Update(world, 0.3f);                                          // 0.6 s since the change
    Audio_ResetBuses();
    Audio_LoadSettings();
    CHECK_NEAR(Audio_BusVolume("voice"), 0.25, 1e-4);
    Audio_SetBusVolume("ambient", 0.5f);
    Audio_StopAll();                                                // flushes
    Audio_ResetBuses();
    Audio_LoadSettings();
    CHECK_NEAR(Audio_BusVolume("ambient"), 0.5, 1e-4);

    // A file with junk and an unknown bus loads what it understands
    put_text(DIR "/data/audio.cfg", "EBAUDIO 1\nmusic 7 0\nnonsense\ncinema 0.2 1\nui -3 1\n");
    Audio_ResetBuses();
    CHECK(Audio_LoadSettings());
    CHECK_NEAR(Audio_BusVolume("music"), 1.0, 1e-6);                // clamped
    CHECK_NEAR(Audio_BusVolume("ui"), 0.0, 1e-6);
    CHECK(Audio_BusMuted("ui"));
    put_text(DIR "/data/audio.cfg", "not a settings file\nmusic 0.1 0\n");
    Audio_ResetBuses();
    CHECK(!Audio_LoadSettings());
    CHECK_NEAR(Audio_BusVolume("music"), 1.0, 1e-6);

    Audio_SetSettingsFile("");                                      // later tests change buses and write nothing
    Audio_ResetBuses();
    World_Destroy(world);
    remove_tree(DIR);
}

typedef struct { float gain, power; } RlcLimiter;                                       // rl_audio_play.c
void rlc_audio_limit(float *out, int frames, int channels, int rate, RlcLimiter *l);

enum { SECOND = 44100 };
static float mixed[SECOND * 2];
// A second of a tone of this height through the limiter; how loud its last half is (RMS)
static float loudness_after(RlcLimiter *l, float height) {
    for (int i = 0; i < SECOND * 2; i++) mixed[i] = height * sinf((float)(i / 2) * 0.05f);
    rlc_audio_limit(mixed, SECOND, 2, SECOND, l);
    double sum = 0;
    for (int i = SECOND; i < SECOND * 2; i++) sum += mixed[i] * mixed[i];
    return (float)sqrt(sum / SECOND);
}

TEST(a_game_is_not_louder_than_other_programs) {
    RlcLimiter l = { .gain = 1 };
    CHECK_NEAR(loudness_after(&l, 0.15f), 0.15 / sqrt(2), 0.001);                      // of a normal loudness: left as it is
    CHECK_NEAR(l.gain, 1, 1e-4);
    float full = loudness_after(&l, 1);                                                // recorded at full scale, and eight of those at once
    CHECK(full > 0.15f && full < 0.22f);
    float many = loudness_after(&l, 8);
    CHECK(many > 0.15f && many < 0.22f);
    for (int i = 0; i < SECOND * 2; i++) CHECK(fabsf(mixed[i]) <= 1);
    l = (RlcLimiter){ .gain = 1 };                                                     // a sudden one is turned down within 20 ms
    loudness_after(&l, 1);
    float late = 0;
    for (int i = SECOND * 2 / 50; i < SECOND * 2 / 10; i++) late = fmaxf(late, fabsf(mixed[i]));
    CHECK(late < 0.6f);
    for (int s = 0; s < 3; s++) loudness_after(&l, 0.1f);                              // and quiet sounds are back afterwards
    CHECK_NEAR(l.gain, 1, 0.01);
    mixed[10] = NAN;
    rlc_audio_limit(mixed, 100, 2, SECOND, &l);
    CHECK(mixed[10] == 0);
}

void rlc_audio_mix(float *out, int frames, int channels);

// Ten seconds of a quiet streamed tone, as the sound device would get it: it stays the tone it is, also after the ring that
// it is decoded into (65,536 frames) has started again at 0. (No sound device: the mix is only measured.)
TEST(streamed_sound_stays_clean) {
    enum { RATE = 44100, SECONDS = 10, N = RATE * SECONDS, BLOCK = 1024 };
    static short pcm[N];
    for (int i = 0; i < N; i++) pcm[i] = (short)(3276 * sin(i * 0.05));                // a tenth of full scale
    Wave w = { .frameCount = N, .sampleRate = RATE, .sampleSize = 16, .channels = 1, .data = pcm };
    CHECK(ExportWave(w, "eb_test_stream.wav"));
    float block[BLOCK * 2];
    for (int raw = 0; raw < 2; raw++) {                                                // music, and a stream that is given its samples
        Music m = { 0 };
        AudioStream s = { 0 };
        int given = 0;
        if (raw) { s = LoadAudioStream(RATE, 16, 1); PlayAudioStream(s); }
        else { m = LoadMusicStream("eb_test_stream.wav"); CHECK(IsMusicValid(m)); PlayMusicStream(m); SetMusicPitch(m, 1.25f); }
        float worst = 0, jump = 0, before = 0;
        int heard = 0;
        for (int f = 0; f < RATE * 7; f += BLOCK) {
            if (!raw) UpdateMusicStream(m);
            else if (IsAudioStreamProcessed(s) && given + 4096 <= N) { UpdateAudioStream(s, pcm + given, 4096); given += 4096; }
            rlc_audio_mix(block, BLOCK, 2);
            for (int i = 0; i < BLOCK; i++) {
                worst = fmaxf(worst, fabsf(block[i * 2]));
                jump = fmaxf(jump, fabsf(block[i * 2] - before));
                before = block[i * 2];
                heard += fabsf(before) > 0.05f;
            }
        }
        CHECK(worst < 0.11f);
        CHECK(jump < 0.01f);
        CHECK(heard > RATE * 3);
        if (raw) UnloadAudioStream(s); else UnloadMusicStream(m);
    }
    remove("eb_test_stream.wav");
}

int main(void) {
    RUN(distance_gain_and_pan_maths);
    RUN(buses);
    RUN(one_shots_buses_and_listener);
    RUN(listener_turns_with_the_camera);
    RUN(sources_follow_entities_and_stop_with_them);
    RUN(many_sounds_reuse_the_quietest_voice);
    RUN(music_fades);
    RUN(bus_settings_are_remembered);
    RUN(a_game_is_not_louder_than_other_programs);
    RUN(streamed_sound_stays_clean);
    return TEST_RESULT();
}
