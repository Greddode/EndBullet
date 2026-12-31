// Wave editing on the CPU: format conversion, copies, crops, float samples (raylib raudio.c,
// zlib licence, Copyright (c) 2013-2025 Ramon Santamaria). raylib converts formats with
// miniaudio; WaveFormat here is eb_platform's own: linear resampling and channel mixing.
#include "rl_internal.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static float read_sample(const unsigned char *p, int size) {
    if (size == 8) return (*p - 128) / 128.0f;
    if (size == 16) { short s; memcpy(&s, p, 2); return s / 32768.0f; }
    float f; memcpy(&f, p, 4); return f;
}

static void write_sample(unsigned char *p, int size, float v) {
    if (v > 1.0f) v = 1.0f;
    if (v < -1.0f) v = -1.0f;
    if (size == 8) *p = (unsigned char)(v * 127.0f + 128.0f);
    else if (size == 16) { short s = (short)(v * 32767.0f); memcpy(p, &s, 2); }
    else memcpy(p, &v, 4);
}

// One frame's channel c, mixed to the output's channel count: mono takes the average, a
// mono source fills every channel, otherwise channels match and extra ones are silent
static float channel_value(const unsigned char *frame, int size, int in, int out, int c) {
    int bytes = size / 8;
    if (out == 1 && in > 1) {
        float sum = 0.0f;
        for (int i = 0; i < in; i++) sum += read_sample(frame + i * bytes, size);
        return sum / (float)in;
    }
    if (in == 1) return read_sample(frame, size);
    return c < in ? read_sample(frame + c * bytes, size) : 0.0f;
}

void WaveFormat(Wave *wave, int sampleRate, int sampleSize, int channels)
{
    if ((wave == NULL) || (wave->data == NULL) || (wave->frameCount == 0) || (wave->sampleRate == 0) || (sampleRate <= 0) || (channels <= 0) ||
        ((sampleSize != 8) && (sampleSize != 16) && (sampleSize != 32)) ||
        ((wave->sampleSize != 8) && (wave->sampleSize != 16) && (wave->sampleSize != 32)))
    {
        TRACELOG(LOG_WARNING, "WAVE: Failed format conversion");
        return;
    }

    int inBytes = wave->sampleSize/8*wave->channels, outBytes = sampleSize/8;
    double step = (double)wave->sampleRate/(double)sampleRate;
    unsigned int frameCount = (unsigned int)((double)wave->frameCount/step);
    if (frameCount == 0) frameCount = 1;
    unsigned char *data = (unsigned char *)RL_CALLOC((size_t)frameCount*channels*outBytes, 1);
    if (data == NULL) return;

    const unsigned char *in = (const unsigned char *)wave->data;
    for (unsigned int f = 0; f < frameCount; f++)
    {
        double pos = f*step;
        unsigned int i = (unsigned int)pos;
        if (i >= wave->frameCount) i = wave->frameCount - 1;
        unsigned int j = (i + 1 < wave->frameCount)? i + 1 : i;
        float t = (float)(pos - i);
        for (int c = 0; c < channels; c++)
        {
            float a = channel_value(in + (size_t)i*inBytes, wave->sampleSize, wave->channels, channels, c);
            float b = channel_value(in + (size_t)j*inBytes, wave->sampleSize, wave->channels, channels, c);
            write_sample(data + ((size_t)f*channels + c)*outBytes, sampleSize, a + (b - a)*t);
        }
    }

    RL_FREE(wave->data);
    wave->data = data;
    wave->frameCount = frameCount;
    wave->sampleSize = sampleSize;
    wave->sampleRate = sampleRate;
    wave->channels = channels;
}

// Copy a wave to a new wave
Wave WaveCopy(Wave wave)
{
    Wave newWave = { 0 };

    newWave.data = RL_MALLOC(wave.frameCount*wave.channels*wave.sampleSize/8);

    if (newWave.data != NULL)
    {
        // NOTE: Size must be provided in bytes
        memcpy(newWave.data, wave.data, wave.frameCount*wave.channels*wave.sampleSize/8);

        newWave.frameCount = wave.frameCount;
        newWave.sampleRate = wave.sampleRate;
        newWave.sampleSize = wave.sampleSize;
        newWave.channels = wave.channels;
    }

    return newWave;
}

// Crop a wave to defined frames range
// NOTE: Security check in case of out-of-range
void WaveCrop(Wave *wave, int initFrame, int finalFrame)
{
    if ((initFrame >= 0) && (initFrame < finalFrame) && ((unsigned int)finalFrame <= wave->frameCount))
    {
        int frameCount = finalFrame - initFrame;

        void *data = RL_MALLOC(frameCount*wave->channels*wave->sampleSize/8);

        memcpy(data, (unsigned char *)wave->data + (initFrame*wave->channels*wave->sampleSize/8), frameCount*wave->channels*wave->sampleSize/8);

        RL_FREE(wave->data);
        wave->data = data;
        wave->frameCount = (unsigned int)frameCount;
    }
    else TRACELOG(LOG_WARNING, "WAVE: Crop range out of bounds");
}

// Load samples data from wave as a floats array
// NOTE 1: Returned sample values are normalized to range [-1..1]
// NOTE 2: Sample data allocated should be freed with UnloadWaveSamples()
float *LoadWaveSamples(Wave wave)
{
    float *samples = (float *)RL_MALLOC(wave.frameCount*wave.channels*sizeof(float));

    // NOTE: sampleCount is the total number of interlaced samples (including channels)

    for (unsigned int i = 0; i < wave.frameCount*wave.channels; i++)
    {
        if (wave.sampleSize == 8) samples[i] = (float)(((unsigned char *)wave.data)[i] - 128)/128.0f;
        else if (wave.sampleSize == 16) samples[i] = (float)(((short *)wave.data)[i])/32768.0f;
        else if (wave.sampleSize == 32) samples[i] = ((float *)wave.data)[i];
    }

    return samples;
}

// Unload samples data loaded with LoadWaveSamples()
void UnloadWaveSamples(float *samples)
{
    RL_FREE(samples);
}

// Export wave sample data to code (.h)
bool ExportWaveAsCode(Wave wave, const char *fileName)
{
    bool result = false;

#ifndef TEXT_BYTES_PER_LINE
    #define TEXT_BYTES_PER_LINE     20
#endif

    int waveDataSize = wave.frameCount*wave.channels*wave.sampleSize/8;

    // NOTE: Text data buffer size is estimated considering wave data size in bytes
    // and requiring 12 char bytes for every byte; the actual size varies, but
    // the longest possible char being appended is "%.4ff,\n    ", which is 12 bytes
    char *txtData = (char *)RL_CALLOC(waveDataSize*12 + 2000, sizeof(char));

    int byteCount = 0;
    byteCount += sprintf(txtData + byteCount, "\n//////////////////////////////////////////////////////////////////////////////////\n");
    byteCount += sprintf(txtData + byteCount, "//                                                                              //\n");
    byteCount += sprintf(txtData + byteCount, "// WaveAsCode exporter v1.1 - Wave data exported as an array of bytes           //\n");
    byteCount += sprintf(txtData + byteCount, "//                                                                              //\n");
    byteCount += sprintf(txtData + byteCount, "// more info and bugs-report:  github.com/raysan5/raylib                        //\n");
    byteCount += sprintf(txtData + byteCount, "// feedback and support:       ray[at]raylib.com                                //\n");
    byteCount += sprintf(txtData + byteCount, "//                                                                              //\n");
    byteCount += sprintf(txtData + byteCount, "// Copyright (c) 2018-2026 Ramon Santamaria (@raysan5)                          //\n");
    byteCount += sprintf(txtData + byteCount, "//                                                                              //\n");
    byteCount += sprintf(txtData + byteCount, "//////////////////////////////////////////////////////////////////////////////////\n\n");

    // Get file name from path and convert variable name to uppercase
    char varFileName[256] = { 0 };
    snprintf(varFileName, 256, "%s", GetFileNameWithoutExt(fileName)); // NOTE: Using function provided by [rcore] module
    for (int i = 0; varFileName[i] != '\0'; i++) if (varFileName[i] >= 'a' && varFileName[i] <= 'z') { varFileName[i] = varFileName[i] - 32; }

    // Add wave information
    byteCount += sprintf(txtData + byteCount, "// Wave data information\n");
    byteCount += sprintf(txtData + byteCount, "#define %s_FRAME_COUNT      %u\n", varFileName, wave.frameCount);
    byteCount += sprintf(txtData + byteCount, "#define %s_SAMPLE_RATE      %u\n", varFileName, wave.sampleRate);
    byteCount += sprintf(txtData + byteCount, "#define %s_SAMPLE_SIZE      %u\n", varFileName, wave.sampleSize);
    byteCount += sprintf(txtData + byteCount, "#define %s_CHANNELS         %u\n\n", varFileName, wave.channels);

    // Write wave data as an array of values
    // Wave data is exported as byte array for 8/16bit and float array for 32bit float data
    // NOTE: Frame data exported is channel-interlaced: frame01[sampleChannel1, sampleChannel2, ...], frame02[], frame03[]
    if (wave.sampleSize == 32)
    {
        byteCount += sprintf(txtData + byteCount, "static float %s_DATA[%i] = {\n", varFileName, waveDataSize/4);
        for (int i = 1; i < waveDataSize/4; i++) byteCount += sprintf(txtData + byteCount, ((i%TEXT_BYTES_PER_LINE == 0)? "%.4ff,\n    " : "%.4ff, "), ((float *)wave.data)[i - 1]);
        byteCount += sprintf(txtData + byteCount, "%.4ff };\n", ((float *)wave.data)[waveDataSize/4 - 1]);
    }
    else
    {
        byteCount += sprintf(txtData + byteCount, "static unsigned char %s_DATA[%i] = { ", varFileName, waveDataSize);
        for (int i = 1; i < waveDataSize; i++) byteCount += sprintf(txtData + byteCount, ((i%TEXT_BYTES_PER_LINE == 0)? "0x%x,\n    " : "0x%x, "), ((unsigned char *)wave.data)[i - 1]);
        byteCount += sprintf(txtData + byteCount, "0x%x };\n", ((unsigned char *)wave.data)[waveDataSize - 1]);
    }

    // NOTE: Text data length exported is determined by '\0' (NULL) character
    result = SaveFileText(fileName, txtData);

    RL_FREE(txtData);

    if (result != 0) TRACELOG(LOG_INFO, "FILEIO: [%s] Wave as code exported successfully", fileName);
    else TRACELOG(LOG_WARNING, "FILEIO: [%s] Failed to export wave as code", fileName);

    return result;
}

