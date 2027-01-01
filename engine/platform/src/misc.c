// Waiting, opening URLs and the VR stereo configuration.
#include "rl_internal.h"
#include "rlgl.h"
#include "raymath.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER
#include <windows.h>
#else
#include <unistd.h>
#endif

// Sleep for most of the time, then spin for the last 5 percent: sleeping alone can overshoot
// by several milliseconds.
void WaitTime(double seconds)
{
    if (seconds <= 0) return;
    double until = GetTime() + seconds;
    double coarse = seconds*0.95;
#if defined(_WIN32)
    Sleep((DWORD)(coarse*1000.0));
#else
    struct timespec req;
    req.tv_sec = (time_t)coarse;
    req.tv_nsec = (long)((coarse - (double)req.tv_sec)*1e9);
    while (nanosleep(&req, &req) == -1) { }
#endif
    while (GetTime() < until) { }
}

// Hand a URL to the system opener. Quotes are refused so the URL cannot end the command.
void OpenURL(const char *url)
{
    if (!url || strchr(url, '\'') || strchr(url, '"')) {
        TRACELOG(LOG_WARNING, "SYSTEM: URL refused, it contains a quote character");
        return;
    }
    size_t n = strlen(url) + 32;
    char *cmd = (char *)calloc(n, 1);
    if (!cmd) return;
#if defined(_WIN32)
    snprintf(cmd, n, "explorer \"%s\"", url);
#elif defined(__APPLE__)
    snprintf(cmd, n, "open '%s' &", url);
#else
    snprintf(cmd, n, "xdg-open '%s' &", url);
#endif
    if (system(cmd) == -1) TRACELOG(LOG_WARNING, "SYSTEM: could not start the URL opener");
    free(cmd);
}

// Per-eye matrices and lens-distortion constants from the device's physical measurements.
VrStereoConfig LoadVrStereoConfig(VrDeviceInfo dev)
{
    VrStereoConfig c = { 0 };
    float aspect = ((float)dev.hResolution*0.5f)/(float)dev.vResolution;

    // lens centres sit off the middle of each half-screen by the lens/screen separation difference
    float shift = (dev.hScreenSize*0.25f - dev.lensSeparationDistance*0.5f)/dev.hScreenSize;
    c.leftLensCenter[0] = 0.25f + shift;   c.leftLensCenter[1] = 0.5f;
    c.rightLensCenter[0] = 0.75f - shift;  c.rightLensCenter[1] = 0.5f;
    c.leftScreenCenter[0] = 0.25f;         c.leftScreenCenter[1] = 0.5f;
    c.rightScreenCenter[0] = 0.75f;        c.rightScreenCenter[1] = 0.5f;

    // the distortion polynomial at the screen edge tells how much the image must be shrunk
    float edge = 1.0f + 4.0f*shift;
    float r2 = edge*edge;
    const float *k = dev.lensDistortionValues;
    float factor = k[0] + r2*(k[1] + r2*(k[2] + r2*k[3]));

    c.scaleIn[0] = 4.0f;                   c.scaleIn[1] = 2.0f/aspect;
    c.scale[0] = 0.25f/factor;             c.scale[1] = 0.5f*aspect/factor;

    float fovy = 2.0f*atanf(dev.vScreenSize*0.5f*factor/dev.eyeToScreenDistance);
    Matrix base = MatrixPerspective(fovy, aspect, rlGetCullDistanceNear(), rlGetCullDistanceFar());
    float off = 4.0f*shift;
    c.projection[0] = base;  c.projection[0].m8 = -off;
    c.projection[1] = base;  c.projection[1].m8 = +off;

    float half = dev.interpupillaryDistance*0.5f;
    c.viewOffset[0] = MatrixTranslate(+half, 0.075f, 0.045f);
    c.viewOffset[1] = MatrixTranslate(-half, 0.075f, 0.045f);
    return c;
}

void UnloadVrStereoConfig(VrStereoConfig config) { (void)config; }

// Stereo drawing needs two viewports in one batch, which this backend does not have.
void BeginVrStereoMode(VrStereoConfig config)
{
    (void)config;
    TRACELOG(LOG_WARNING, "VR stereo rendering is not supported");
}
void EndVrStereoMode(void) { }
