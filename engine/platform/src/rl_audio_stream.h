#ifndef RL_AUDIO_STREAM_H
#define RL_AUDIO_STREAM_H
// An audio file decoded a piece at a time (rl_audio_stream.c). The file's bytes must outlive it.
#include "rl_internal.h"

typedef struct {
    int type;                       // 0: not open
    void *ctx;
    unsigned channels, rate;
    unsigned long long frames;      // the whole file's length
} RlcStream;

bool rlc_stream_open(RlcStream *s, const char *type, const unsigned char *data, int size);   // type: ".ogg"...
unsigned rlc_stream_read(RlcStream *s, float *stereo, unsigned frames);   // fewer at the end
void rlc_stream_seek(RlcStream *s, unsigned long long frame);
void rlc_stream_close(RlcStream *s);

// Keeps the finished mix about as loud as other programs, and within full scale (rl_audio_play.c). Start with gain 1.
typedef struct { float gain, power; } RlcLimiter;
// What the sound device gets: every voice mixed, then limited. Called by the device's thread, or by a test that has no device.
void rlc_audio_mix(float *out, int frames, int channels);
void rlc_audio_limit(float *out, int frames, int channels, int rate, RlcLimiter *l);

#endif
