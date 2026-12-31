// Sound and music playback (raylib's audio device, Sound, Music and AudioStream) on
// sokol_audio, mixed in sokol_audio's thread with pitch by linear resampling. A sound is decoded
// whole at load into float stereo samples. Music (WAV, OGG, MP3, FLAC) streams: UpdateMusicStream
// decodes ahead into a ring of a few seconds that the mixer reads from; other formats load
// whole. An AudioStream's PCM goes into the same kind of ring, from UpdateAudioStream or from
// its callback in the mixer's thread. Processors get each voice's frames, or the whole mix, as
// float stereo before volume and pan, as in raylib.
#include "rl_audio_stream.h"
#include "sokol_audio.h"
#include <math.h>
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
    RlcStream stream;                  // streamed music: data is a ring of RING frames
    unsigned char *bytes;              // the file, when loaded here
    unsigned long long written;        // frames decoded into the ring so far (pos counts the same way)
    bool ended;                        // the decoder reached the end (and is not looping)
    bool raw;                          // an AudioStream: frames come from UpdateAudioStream or the callback
    unsigned in_size, in_channels;     // its PCM: bits per sample, channels
    unsigned sub;                      // its buffer size in frames (raylib's sub-buffer)
    AudioCallback callback;
    struct rAudioProcessor *procs;
};

struct rAudioProcessor { AudioCallback process; struct rAudioProcessor *next; };

#define RING 65536

#define CHUNK 1024                     // frames mixed at a time

static struct {
    bool ready; float master; struct rAudioBuffer *voices; atomic_flag lock;
    struct rAudioProcessor *mixed;     // AttachAudioMixedProcessor
    int sub_default;                   // SetAudioStreamBufferSizeDefault
    RlcLimiter limit;
    float voice[CHUNK * 2], acc[CHUNK * 2], pcm[CHUNK * 8];
} A = { .master = 1.0f, .limit = { .gain = 1.0f }, .lock = ATOMIC_FLAG_INIT };

static void lock(void)   { while (atomic_flag_test_and_set_explicit(&A.lock, memory_order_acquire)) {} }
static void unlock(void) { atomic_flag_clear_explicit(&A.lock, memory_order_release); }

static void raw_fill(rAudioBuffer *v);

// Renders up to frames of a voice into A.voice (float stereo, before volume and pan); returns
// how many it rendered
static int render(rAudioBuffer *v, int frames, int dev) {
    Data *d = v->data;
    double step = (double)d->rate / (dev > 0 ? dev : 44100) * v->pitch;
    bool ring = v->stream.type != 0 || v->raw;
    int f = 0;
    for (; f < frames; f++) {
        unsigned i, j;
        if (ring) {
            if (v->pos + 1 >= (double)v->written) { if (v->ended) v->playing = false; break; }   // or not there yet
            i = (unsigned)((unsigned long long)v->pos % RING);
            j = (i + 1) % RING;
        } else {
            if (v->pos >= d->frames) {
                if (!v->looping) { v->playing = false; v->pos = 0; break; }
                v->pos -= d->frames;
            }
            i = (unsigned)v->pos;
            j = i + 1 < d->frames ? i + 1 : (v->looping ? 0 : i);
        }
        float t = (float)(v->pos - floor(v->pos));                   // (not - i: in a ring that starts again at 0, pos does not)
        A.voice[f * 2] = d->samples[i * 2] + (d->samples[j * 2] - d->samples[i * 2]) * t;
        A.voice[f * 2 + 1] = d->samples[i * 2 + 1] + (d->samples[j * 2 + 1] - d->samples[i * 2 + 1]) * t;
        v->pos += step;
    }
    return f;
}

static void mix_chunk(float *out, int frames, int channels) {
    int dev = saudio_sample_rate();
    memset(A.acc, 0, sizeof(float) * 2 * (size_t)frames);
    for (struct rAudioBuffer *v = A.voices; v; v = v->next) {
        if (!v->playing || v->paused || !v->data->frames) continue;
        if (v->raw && v->callback) raw_fill(v);
        int n = render(v, frames, dev);
        if (n <= 0) continue;
        for (struct rAudioProcessor *p = v->procs; p; p = p->next) p->process(A.voice, (unsigned)n);
        float gl = v->volume * A.master * (v->pan > 0 ? 1.0f - v->pan : 1.0f);
        float gr = v->volume * A.master * (v->pan < 0 ? 1.0f + v->pan : 1.0f);
        for (int f = 0; f < n; f++) { A.acc[f * 2] += A.voice[f * 2] * gl; A.acc[f * 2 + 1] += A.voice[f * 2 + 1] * gr; }
    }
    for (struct rAudioProcessor *p = A.mixed; p; p = p->next) p->process(A.acc, (unsigned)frames);
    for (int f = 0; f < frames; f++) {
        if (channels == 1) out[f] = (A.acc[f * 2] + A.acc[f * 2 + 1]) * 0.5f;
        else { out[f * channels] = A.acc[f * 2]; out[f * channels + 1] = A.acc[f * 2 + 1]; }
    }
}

// The computer's volume is applied to the finished mix as it is, so how loud a game is at a given setting depends on the
// samples it sends. Music and other programs average a tenth to a fifth of full scale; many sounds at once, one that was
// recorded at full scale, or a mistake that makes noise, average up to ten times that, and then a game sounds far louder than the setting suggests.
// So the whole mix is turned down while its average over a moment (RMS, 50 ms) is above LOUDEST, within a few milliseconds,
// and comes back up over about half a second. Short peaks (a hit, a click) keep their punch, up to full scale.
#define LOUDEST 0.2f                   // 14 dB below full scale, where music services put a song
void rlc_audio_limit(float *out, int frames, int channels, int rate, RlcLimiter *l) {
    float hz = (float)(rate > 0 ? rate : 44100);
    float window = 1.0f - expf(-1.0f / (0.05f * hz)), down = 1.0f - expf(-1.0f / (0.003f * hz)), up = 1.0f - expf(-1.0f / (0.5f * hz));
    for (int f = 0; f < frames; f++, out += channels) {
        float peak = 0;
        for (int c = 0; c < channels; c++) {
            if (!isfinite(out[c])) out[c] = 0;                 // (a processor's mistake)
            peak = fmaxf(peak, fabsf(out[c]));
        }
        l->power += (peak * peak - l->power) * window;
        float want = l->power > LOUDEST * LOUDEST ? LOUDEST / sqrtf(l->power) : 1.0f;
        l->gain += (want - l->gain) * (want < l->gain ? down : up);
        for (int c = 0; c < channels; c++) out[c] = fmaxf(-1.0f, fminf(1.0f, out[c] * l->gain));
    }
}

void rlc_audio_mix(float *out, int frames, int channels) {
    memset(out, 0, sizeof(float) * (size_t)frames * (size_t)channels);
    lock();
    for (int done = 0; done < frames; done += CHUNK)
        mix_chunk(out + (size_t)done * (size_t)channels, frames - done < CHUNK ? frames - done : CHUNK, channels);
    unlock();
    rlc_audio_limit(out, frames, channels, saudio_sample_rate(), &A.limit);
}

void InitAudioDevice(void) {
    if (A.ready) return;
    saudio_setup(&(saudio_desc){ .sample_rate = 44100, .num_channels = 2, .stream_cb = rlc_audio_mix,
                                 .logger.func = rlc_sokol_log });
    A.ready = saudio_isvalid();
    if (A.ready) TRACELOG(LOG_INFO, "AUDIO: Device initialized successfully (%d Hz)", saudio_sample_rate());
    else TRACELOG(LOG_WARNING, "AUDIO: Failed to initialize the audio device");
}

void CloseAudioDevice(void) {
    if (A.ready) saudio_shutdown();
    A.ready = false;
    while (A.mixed) { struct rAudioProcessor *p = A.mixed; A.mixed = p->next; free(p); }
}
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
    rlc_stream_close(&v->stream);
    UnloadFileData(v->bytes);
    while (v->procs) { struct rAudioProcessor *p = v->procs; v->procs = p->next; free(p); }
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

// --- Music ---

// Decodes ahead until the ring is nearly full; at the end, starts over when looping
static void fill(rAudioBuffer *v) {
    while (!v->ended) {
        lock();
        unsigned long long read = (unsigned long long)v->pos;
        unlock();
        unsigned long long used = v->written > read ? v->written - read : 0;
        if (used + 2048 >= RING) return;
        unsigned at = (unsigned)(v->written % RING), n = (unsigned)(RING - 2048 - used);
        if (n > RING - at) n = RING - at;
        if (n > 8192) n = 8192;
        unsigned got = rlc_stream_read(&v->stream, v->data->samples + (size_t)at * 2, n);
        if (got == 0) {
            if (!v->looping || v->stream.frames == 0) { v->ended = true; return; }
            rlc_stream_seek(&v->stream, 0);
            if (rlc_stream_read(&v->stream, v->data->samples + (size_t)at * 2, 1) == 0) { v->ended = true; return; }
            got = 1;
        }
        lock();
        v->written += got;
        unlock();
    }
}

// Puts the music at a frame of the file, and decodes ahead from there
static void start_at(rAudioBuffer *v, unsigned long long frame) {
    lock();
    v->pos = (double)frame;
    v->written = frame;
    v->ended = false;
    unlock();
    rlc_stream_seek(&v->stream, frame);
    fill(v);
}

static Music music_whole(Wave w) {
    Data *d = data_from_wave(w);
    UnloadWave(w);
    Music m = { .stream = new_voice(d, true), .frameCount = d ? d->frames : 0, .looping = true };
    if (!m.stream.buffer && d) { free(d->samples); free(d); }
    return m;
}

static Music music_open(const char *type, const unsigned char *data, int size, unsigned char *owned) {
    RlcStream st;
    if (!rlc_stream_open(&st, type, data, size)) {         // QOA and others: decoded whole
        Music m = music_whole(LoadWaveFromMemory(type, data, size));
        UnloadFileData(owned);
        return m;
    }
    Data *d = calloc(1, sizeof *d);
    if (d && !(d->samples = calloc(RING * 2, sizeof(float)))) { free(d); d = NULL; }
    if (!d) { rlc_stream_close(&st); UnloadFileData(owned); return (Music){ 0 }; }
    d->frames = RING;
    d->rate = st.rate;
    d->refs = 1;
    Music m = { .stream = new_voice(d, true), .frameCount = (unsigned)st.frames, .looping = true };
    if (!m.stream.buffer) { free(d->samples); free(d); rlc_stream_close(&st); UnloadFileData(owned); return m; }
    m.stream.buffer->stream = st;
    m.stream.buffer->bytes = owned;
    return m;
}

Music LoadMusicStream(const char *fileName) {
    int size = 0;
    unsigned char *data = LoadFileData(fileName, &size);
    if (!data) return (Music){ 0 };
    return music_open(GetFileExtension(fileName), data, size, data);
}

// As in raylib, the data must stay until UnloadMusicStream
Music LoadMusicStreamFromMemory(const char *fileType, const unsigned char *data, int dataSize) {
    return music_open(fileType, data, dataSize, NULL);
}

static bool streamed(rAudioBuffer *v) { return v && v->stream.type; }

bool IsMusicValid(Music music) { return music.stream.buffer != NULL; }
void UnloadMusicStream(Music music) { free_voice(music.stream.buffer); }
bool IsMusicStreamPlaying(Music music) { return music.stream.buffer && music.stream.buffer->playing && !music.stream.buffer->paused; }
void StopMusicStream(Music music) { stop(music.stream.buffer); }
void PauseMusicStream(Music music) { pause_(music.stream.buffer, true); }
void ResumeMusicStream(Music music) { pause_(music.stream.buffer, false); }
void SetMusicVolume(Music music, float volume) { if (music.stream.buffer) music.stream.buffer->volume = volume; }
void SetMusicPitch(Music music, float pitch) { if (music.stream.buffer && pitch > 0) music.stream.buffer->pitch = pitch; }
void SetMusicPan(Music music, float pan) { if (music.stream.buffer) music.stream.buffer->pan = pan < -1 ? -1 : pan > 1 ? 1 : pan; }

void PlayMusicStream(Music music) {
    rAudioBuffer *v = music.stream.buffer;
    if (!v) return;
    v->looping = music.looping;
    if (!streamed(v)) { play(v); return; }
    start_at(v, 0);
    v->playing = true;
    v->paused = false;
}

void UpdateMusicStream(Music music) {
    rAudioBuffer *v = music.stream.buffer;
    if (!v) return;
    v->looping = music.looping;
    if (streamed(v) && v->playing) fill(v);
}

void SeekMusicStream(Music music, float position) {
    rAudioBuffer *v = music.stream.buffer;
    if (!v) return;
    double f = (double)position * v->data->rate;
    unsigned long long length = streamed(v) ? v->stream.frames : v->data->frames;
    if (f < 0 || f >= (double)length) f = 0;
    if (streamed(v)) { start_at(v, (unsigned long long)f); return; }
    lock();
    v->pos = f;
    unlock();
}

float GetMusicTimeLength(Music music) {
    rAudioBuffer *v = music.stream.buffer;
    if (!v) return 0.0f;
    return (float)(streamed(v) ? v->stream.frames : v->data->frames) / (float)v->data->rate;
}

float GetMusicTimePlayed(Music music) {
    rAudioBuffer *v = music.stream.buffer;
    if (!v) return 0.0f;
    double pos = v->pos;
    if (streamed(v) && v->stream.frames) pos = fmod(pos, (double)v->stream.frames);
    return (float)(pos / v->data->rate);
}

// --- AudioStream: raw PCM into a ring of float stereo frames ---

// Converts PCM frames of the stream's format into the ring (the caller holds the lock)
static void raw_put(rAudioBuffer *v, const void *data, unsigned frames) {
    unsigned bytes = v->in_size / 8;
    for (unsigned f = 0; f < frames; f++) {
        const unsigned char *p = (const unsigned char *)data + (size_t)f * v->in_channels * bytes;
        float *o = v->data->samples + (size_t)(v->written % RING) * 2;
        o[0] = sample(p, v->in_size);
        o[1] = v->in_channels > 1 ? sample(p + bytes, v->in_size) : o[0];
        v->written++;
    }
}

static unsigned long long raw_queued(const rAudioBuffer *v) {
    unsigned long long read = (unsigned long long)v->pos;
    return v->written > read ? v->written - read : 0;
}

// In the mixer's thread: asks the callback for a buffer whenever one is free
static void raw_fill(rAudioBuffer *v) {
    unsigned max = (unsigned)(sizeof A.pcm / (v->in_channels * (v->in_size / 8)));
    while (raw_queued(v) <= v->sub) {
        unsigned n = v->sub < max ? v->sub : max;
        v->callback(A.pcm, n);
        raw_put(v, A.pcm, n);
    }
}

void SetAudioStreamBufferSizeDefault(int size) { A.sub_default = size > 0 ? size : 0; }

AudioStream LoadAudioStream(unsigned int sampleRate, unsigned int sampleSize, unsigned int channels) {
    if ((sampleSize != 8 && sampleSize != 16 && sampleSize != 32) || channels == 0 || channels > 8 || sampleRate == 0) {
        TRACELOG(LOG_WARNING, "STREAM: Format not supported");
        return (AudioStream){ 0 };
    }
    Data *d = calloc(1, sizeof *d);
    if (d && !(d->samples = calloc(RING * 2, sizeof(float)))) { free(d); d = NULL; }
    if (!d) return (AudioStream){ 0 };
    d->frames = RING;
    d->rate = sampleRate;
    d->refs = 1;
    AudioStream s = new_voice(d, false);
    rAudioBuffer *v = s.buffer;
    if (!v) { free(d->samples); free(d); return s; }
    unsigned sub = A.sub_default ? (unsigned)A.sub_default : 4096;
    if (sub > RING / 2) sub = RING / 2;
    lock();
    v->raw = true;
    v->in_size = sampleSize;
    v->in_channels = channels;
    v->sub = sub;
    unlock();
    s.sampleRate = sampleRate;
    s.sampleSize = sampleSize;
    s.channels = channels;
    return s;
}

bool IsAudioStreamValid(AudioStream stream) { return stream.buffer != NULL; }
void UnloadAudioStream(AudioStream stream) { free_voice(stream.buffer); }

// Queues the frames (raylib fills one of two buffers; here they join the ring, up to its room)
void UpdateAudioStream(AudioStream stream, const void *data, int frameCount) {
    rAudioBuffer *v = stream.buffer;
    if (!v || !v->raw || !data || frameCount <= 0) return;
    lock();
    unsigned long long room = RING - 2 - raw_queued(v);
    unsigned n = (unsigned long long)frameCount < room ? (unsigned)frameCount : (unsigned)room;
    if (n < (unsigned)frameCount) TRACELOG(LOG_WARNING, "STREAM: Buffer full, %u frames dropped", (unsigned)frameCount - n);
    raw_put(v, data, n);
    unlock();
}

// True while no more than one buffer's worth waits to be played, as raylib's free sub-buffer
bool IsAudioStreamProcessed(AudioStream stream) {
    rAudioBuffer *v = stream.buffer;
    if (!v || !v->raw) return false;
    lock();
    bool r = raw_queued(v) <= v->sub;
    unlock();
    return r;
}

void PlayAudioStream(AudioStream stream) {
    rAudioBuffer *v = stream.buffer;
    if (!v) return;
    lock();
    if (!v->raw) v->pos = 0;            // a stream keeps what is queued
    v->playing = true;
    v->paused = false;
    unlock();
}

void StopAudioStream(AudioStream stream) {
    rAudioBuffer *v = stream.buffer;
    if (!v) return;
    lock();
    v->playing = false;
    if (v->raw) v->pos = (double)v->written;   // drops what was queued
    else v->pos = 0;
    unlock();
}

void PauseAudioStream(AudioStream stream) { pause_(stream.buffer, true); }
void ResumeAudioStream(AudioStream stream) { pause_(stream.buffer, false); }
bool IsAudioStreamPlaying(AudioStream stream) { return stream.buffer && stream.buffer->playing && !stream.buffer->paused; }
void SetAudioStreamVolume(AudioStream stream, float volume) { if (stream.buffer) stream.buffer->volume = volume; }
void SetAudioStreamPitch(AudioStream stream, float pitch) { if (stream.buffer && pitch > 0) stream.buffer->pitch = pitch; }
void SetAudioStreamPan(AudioStream stream, float pan) { if (stream.buffer) stream.buffer->pan = pan < -1 ? -1 : pan > 1 ? 1 : pan; }

void SetAudioStreamCallback(AudioStream stream, AudioCallback callback) {
    rAudioBuffer *v = stream.buffer;
    if (!v || !v->raw) return;
    lock();
    v->callback = callback;
    unlock();
}

// --- Processors ---

static void attach(struct rAudioProcessor **list, AudioCallback process) {
    struct rAudioProcessor *p = process ? calloc(1, sizeof *p) : NULL;
    if (!p) return;
    p->process = process;
    lock();
    struct rAudioProcessor **end = list;
    while (*end) end = &(*end)->next;
    *end = p;
    unlock();
}

static void detach(struct rAudioProcessor **list, AudioCallback process) {
    lock();
    for (struct rAudioProcessor **p = list; *p;) {
        if ((*p)->process == process) { struct rAudioProcessor *gone = *p; *p = gone->next; free(gone); }
        else p = &(*p)->next;
    }
    unlock();
}

void AttachAudioStreamProcessor(AudioStream stream, AudioCallback processor) { if (stream.buffer) attach(&stream.buffer->procs, processor); }
void DetachAudioStreamProcessor(AudioStream stream, AudioCallback processor) { if (stream.buffer) detach(&stream.buffer->procs, processor); }
void AttachAudioMixedProcessor(AudioCallback processor) { attach(&A.mixed, processor); }
void DetachAudioMixedProcessor(AudioCallback processor) { detach(&A.mixed, processor); }
