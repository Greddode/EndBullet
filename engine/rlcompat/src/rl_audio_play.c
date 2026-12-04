// Sound and music playback (raylib's audio device, Sound and Music) on sokol_audio. Every
// sound or music is decoded whole at load into float stereo samples (music too: simple, at
// the cost of memory) and mixed in sokol_audio's thread, with pitch by linear resampling.
#include "rl_internal.h"
#include "sokol_audio.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float *samples; unsigned frames, rate; int refs; } Data;   // stereo frames

struct rAudioBuffer {
    Data *data;
    double pos;                        // in frames of the data
    float volume, pitch, pan;
    bool playing, paused, looping;
    struct rAudioBuffer *next;
};

static struct { bool ready; float master; struct rAudioBuffer *voices; atomic_flag lock; } A = { .master = 1.0f, .lock = ATOMIC_FLAG_INIT };

static void lock(void)   { while (atomic_flag_test_and_set_explicit(&A.lock, memory_order_acquire)) {} }
static void unlock(void) { atomic_flag_clear_explicit(&A.lock, memory_order_release); }

static void mix(float *out, int frames, int channels) {
    memset(out, 0, sizeof(float) * (size_t)frames * (size_t)channels);
    lock();
    int dev = saudio_sample_rate();
    for (struct rAudioBuffer *v = A.voices; v; v = v->next) {
        if (!v->playing || v->paused || !v->data->frames) continue;
        Data *d = v->data;
        double step = (double)d->rate / (dev > 0 ? dev : 44100) * v->pitch;
        float gl = v->volume * A.master * (v->pan > 0 ? 1.0f - v->pan : 1.0f);
        float gr = v->volume * A.master * (v->pan < 0 ? 1.0f + v->pan : 1.0f);
        for (int f = 0; f < frames; f++) {
            if (v->pos >= d->frames) {
                if (!v->looping) { v->playing = false; v->pos = 0; break; }
                v->pos -= d->frames;
            }
            unsigned i = (unsigned)v->pos, j = i + 1 < d->frames ? i + 1 : (v->looping ? 0 : i);
            float t = (float)(v->pos - i);
            float l = d->samples[i * 2] + (d->samples[j * 2] - d->samples[i * 2]) * t;
            float r = d->samples[i * 2 + 1] + (d->samples[j * 2 + 1] - d->samples[i * 2 + 1]) * t;
            if (channels == 1) out[f] += (l * gl + r * gr) * 0.5f;
            else { out[f * channels] += l * gl; out[f * channels + 1] += r * gr; }
            v->pos += step;
        }
    }
    unlock();
}

void InitAudioDevice(void) {
    if (A.ready) return;
    saudio_setup(&(saudio_desc){ .sample_rate = 44100, .num_channels = 2, .stream_cb = mix,
                                 .logger.func = rlc_sokol_log });
    A.ready = saudio_isvalid();
    if (A.ready) TRACELOG(LOG_INFO, "AUDIO: Device initialized successfully (%d Hz)", saudio_sample_rate());
    else TRACELOG(LOG_WARNING, "AUDIO: Failed to initialize the audio device");
}

void CloseAudioDevice(void) { if (A.ready) saudio_shutdown(); A.ready = false; }
bool IsAudioDeviceReady(void) { return A.ready; }
void SetMasterVolume(float volume) { A.master = volume; }
float GetMasterVolume(void) { return A.master; }

// --- Voices ---

static float sample(const unsigned char *p, unsigned size) {
    if (size == 8) return (*p - 128) / 128.0f;
    if (size == 16) { short s; memcpy(&s, p, 2); return s / 32768.0f; }
    float f; memcpy(&f, p, 4); return f;
}

static Data *data_from_wave(Wave w) {
    if (!w.data || !w.frameCount || !w.channels || (w.sampleSize != 8 && w.sampleSize != 16 && w.sampleSize != 32)) return NULL;
    Data *d = calloc(1, sizeof *d);
    if (!d || !(d->samples = malloc(sizeof(float) * 2 * w.frameCount))) { free(d); return NULL; }
    unsigned bytes = w.sampleSize / 8;
    for (unsigned f = 0; f < w.frameCount; f++) {
        const unsigned char *p = (const unsigned char *)w.data + (size_t)f * w.channels * bytes;
        d->samples[f * 2] = sample(p, w.sampleSize);
        d->samples[f * 2 + 1] = w.channels > 1 ? sample(p + bytes, w.sampleSize) : d->samples[f * 2];
    }
    d->frames = w.frameCount;
    d->rate = w.sampleRate ? w.sampleRate : 44100;
    d->refs = 1;
    return d;
}

static AudioStream new_voice(Data *d, bool looping) {
    AudioStream s = { 0 };
    struct rAudioBuffer *v = d ? calloc(1, sizeof *v) : NULL;
    if (!v) return s;
    *v = (struct rAudioBuffer){ .data = d, .volume = 1.0f, .pitch = 1.0f, .looping = looping };
    lock();
    v->next = A.voices;
    A.voices = v;
    unlock();
    s.buffer = v;
    s.sampleRate = d->rate;
    s.sampleSize = 32;
    s.channels = 2;
    return s;
}

static void free_voice(rAudioBuffer *v) {
    if (!v) return;
    lock();
    for (struct rAudioBuffer **p = &A.voices; *p; p = &(*p)->next) if (*p == v) { *p = v->next; break; }
    unlock();
    if (--v->data->refs == 0) { free(v->data->samples); free(v->data); }
    free(v);
}

static void play(rAudioBuffer *v)  { if (v) { lock(); v->pos = 0; v->playing = true; v->paused = false; unlock(); } }
static void stop(rAudioBuffer *v)  { if (v) { lock(); v->playing = false; v->pos = 0; unlock(); } }
static void pause_(rAudioBuffer *v, bool p) { if (v) v->paused = p; }

// --- Sound ---

Sound LoadSoundFromWave(Wave wave) {
    Data *d = data_from_wave(wave);
    Sound s = { .stream = new_voice(d, false), .frameCount = d ? d->frames : 0 };
    if (!s.stream.buffer && d) { free(d->samples); free(d); }
    return s;
}

Sound LoadSound(const char *fileName) {
    Wave w = LoadWave(fileName);
    Sound s = LoadSoundFromWave(w);
    UnloadWave(w);
    return s;
}

Sound LoadSoundAlias(Sound source) {
    Sound s = { 0 };
    if (!source.stream.buffer) return s;
    source.stream.buffer->data->refs++;
    s.stream = new_voice(source.stream.buffer->data, false);
    if (!s.stream.buffer) source.stream.buffer->data->refs--;
    s.frameCount = source.frameCount;
    return s;
}

bool IsSoundValid(Sound sound) { return sound.stream.buffer != NULL; }
void UnloadSound(Sound sound) { free_voice(sound.stream.buffer); }
void UnloadSoundAlias(Sound alias) { free_voice(alias.stream.buffer); }

void UpdateSound(Sound sound, const void *data, int frameCount) {        // 32-bit float stereo
    rAudioBuffer *v = sound.stream.buffer;
    if (!v || !data || frameCount <= 0) return;
    lock();
    memcpy(v->data->samples, data, sizeof(float) * 2 * (size_t)((unsigned)frameCount < v->data->frames ? (unsigned)frameCount : v->data->frames));
    unlock();
}

void PlaySound(Sound sound) { play(sound.stream.buffer); }
void StopSound(Sound sound) { stop(sound.stream.buffer); }
void PauseSound(Sound sound) { pause_(sound.stream.buffer, true); }
void ResumeSound(Sound sound) { pause_(sound.stream.buffer, false); }
bool IsSoundPlaying(Sound sound) { return sound.stream.buffer && sound.stream.buffer->playing && !sound.stream.buffer->paused; }
void SetSoundVolume(Sound sound, float volume) { if (sound.stream.buffer) sound.stream.buffer->volume = volume; }
void SetSoundPitch(Sound sound, float pitch) { if (sound.stream.buffer && pitch > 0) sound.stream.buffer->pitch = pitch; }
void SetSoundPan(Sound sound, float pan) { if (sound.stream.buffer) sound.stream.buffer->pan = pan < -1 ? -1 : pan > 1 ? 1 : pan; }

// --- Music (decoded whole, like a looping Sound) ---

static Music music_from_wave(Wave w) {
    Data *d = data_from_wave(w);
    UnloadWave(w);
    Music m = { .stream = new_voice(d, true), .frameCount = d ? d->frames : 0, .looping = true };
    if (!m.stream.buffer && d) { free(d->samples); free(d); }
    return m;
}

Music LoadMusicStream(const char *fileName) { return music_from_wave(LoadWave(fileName)); }
Music LoadMusicStreamFromMemory(const char *fileType, const unsigned char *data, int dataSize) {
    return music_from_wave(LoadWaveFromMemory(fileType, data, dataSize));
}

bool IsMusicValid(Music music) { return music.stream.buffer != NULL; }
void UnloadMusicStream(Music music) { free_voice(music.stream.buffer); }
void PlayMusicStream(Music music) { if (music.stream.buffer) { music.stream.buffer->looping = music.looping; play(music.stream.buffer); } }
bool IsMusicStreamPlaying(Music music) { return music.stream.buffer && music.stream.buffer->playing && !music.stream.buffer->paused; }
void UpdateMusicStream(Music music) { if (music.stream.buffer) music.stream.buffer->looping = music.looping; }
void StopMusicStream(Music music) { stop(music.stream.buffer); }
void PauseMusicStream(Music music) { pause_(music.stream.buffer, true); }
void ResumeMusicStream(Music music) { pause_(music.stream.buffer, false); }
void SetMusicVolume(Music music, float volume) { if (music.stream.buffer) music.stream.buffer->volume = volume; }
void SetMusicPitch(Music music, float pitch) { if (music.stream.buffer && pitch > 0) music.stream.buffer->pitch = pitch; }
void SetMusicPan(Music music, float pan) { if (music.stream.buffer) music.stream.buffer->pan = pan < -1 ? -1 : pan > 1 ? 1 : pan; }

void SeekMusicStream(Music music, float position) {
    rAudioBuffer *v = music.stream.buffer;
    if (!v) return;
    double f = (double)position * v->data->rate;
    lock();
    v->pos = f < 0 ? 0 : f < v->data->frames ? f : 0;
    unlock();
}

float GetMusicTimeLength(Music music) {
    rAudioBuffer *v = music.stream.buffer;
    return v ? (float)v->data->frames / (float)v->data->rate : 0.0f;
}

float GetMusicTimePlayed(Music music) {
    rAudioBuffer *v = music.stream.buffer;
    return v ? (float)(v->pos / v->data->rate) : 0.0f;
}
