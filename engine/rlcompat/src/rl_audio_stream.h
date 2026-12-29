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

// Keeps the finished mix within -1..1, full scale (rl_audio_play.c): gain is what it is turned down to, kept between calls (starts at 1)
void rlc_audio_limit(float *out, int frames, int channels, int rate, float *gain);

#endif
