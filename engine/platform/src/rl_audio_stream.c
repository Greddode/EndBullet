// Decoding an audio file a piece at a time, for streamed music (rl_audio_play.c): WAV, OGG,
// MP3 and FLAC, read from memory into float stereo frames.
#include "rl_audio_stream.h"
#include <stdlib.h>
#include <string.h>
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "dr_wav.h"                         // implementations: rl_audio_libs.c
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#include "dr_mp3.h"
#include "dr_flac.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

enum { WAV = 1, OGG, MP3, FLAC };

bool rlc_stream_open(RlcStream *s, const char *type, const unsigned char *data, int size) {
    memset(s, 0, sizeof *s);
    if (!type || !data || size <= 0) return false;
    if (TextIsEqual(type, ".wav") || TextIsEqual(type, ".WAV")) {
        drwav *w = RL_MALLOC(sizeof *w);
        if (w && drwav_init_memory(w, data, (size_t)size, NULL)) *s = (RlcStream){ WAV, w, w->channels, w->sampleRate, w->totalPCMFrameCount };
        else RL_FREE(w);
    } else if (TextIsEqual(type, ".ogg") || TextIsEqual(type, ".OGG")) {
        stb_vorbis *v = stb_vorbis_open_memory(data, size, NULL, NULL);
        if (v) {
            stb_vorbis_info i = stb_vorbis_get_info(v);
            *s = (RlcStream){ OGG, v, (unsigned)i.channels, i.sample_rate, stb_vorbis_stream_length_in_samples(v) };
        }
    } else if (TextIsEqual(type, ".mp3") || TextIsEqual(type, ".MP3")) {
        drmp3 *m = RL_MALLOC(sizeof *m);
        if (m && drmp3_init_memory(m, data, (size_t)size, NULL)) {
            *s = (RlcStream){ MP3, m, m->channels, m->sampleRate, 0 };
            s->frames = drmp3_get_pcm_frame_count(m);       // scans the file, then back to the start
            drmp3_seek_to_pcm_frame(m, 0);
        } else RL_FREE(m);
    } else if (TextIsEqual(type, ".flac") || TextIsEqual(type, ".FLAC")) {
        drflac *f = drflac_open_memory(data, (size_t)size, NULL);
        if (f) *s = (RlcStream){ FLAC, f, f->channels, f->sampleRate, f->totalPCMFrameCount };
    }
    if (s->type && (!s->channels || !s->rate)) rlc_stream_close(s);
    return s->type != 0;
}

unsigned rlc_stream_read(RlcStream *s, float *stereo, unsigned frames) {
    float tmp[4096];
    unsigned ch = s->channels, done = 0;
    while (done < frames) {
        unsigned want = frames - done, max = (unsigned)(sizeof tmp / sizeof tmp[0]) / ch, got = 0;
        if (want > max) want = max;
        switch (s->type) {
        case WAV: got = (unsigned)drwav_read_pcm_frames_f32(s->ctx, want, tmp); break;
        case OGG: got = (unsigned)stb_vorbis_get_samples_float_interleaved(s->ctx, (int)ch, tmp, (int)(want * ch)); break;
        case MP3: got = (unsigned)drmp3_read_pcm_frames_f32(s->ctx, want, tmp); break;
        case FLAC: got = (unsigned)drflac_read_pcm_frames_f32(s->ctx, want, tmp); break;
        }
        for (unsigned f = 0; f < got; f++) {
            stereo[(done + f) * 2] = tmp[f * ch];
            stereo[(done + f) * 2 + 1] = tmp[f * ch + (ch > 1)];
        }
        done += got;
        if (got < want) break;
    }
    return done;
}

void rlc_stream_seek(RlcStream *s, unsigned long long frame) {
    switch (s->type) {
    case WAV: drwav_seek_to_pcm_frame(s->ctx, frame); break;
    case OGG: stb_vorbis_seek(s->ctx, (unsigned)frame); break;
    case MP3: drmp3_seek_to_pcm_frame(s->ctx, frame); break;
    case FLAC: drflac_seek_to_pcm_frame(s->ctx, frame); break;
    }
}

void rlc_stream_close(RlcStream *s) {
    switch (s->type) {
    case WAV: drwav_uninit(s->ctx); RL_FREE(s->ctx); break;
    case OGG: stb_vorbis_close(s->ctx); break;
    case MP3: drmp3_uninit(s->ctx); RL_FREE(s->ctx); break;
    case FLAC: drflac_close(s->ctx); break;
    }
    memset(s, 0, sizeof *s);
}
