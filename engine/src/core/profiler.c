#include "engine/profiler.h"
#include "engine/thread.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    char   name[32];
    double start;           // the outermost Begin's time
    int    depth;           // Begin calls not yet ended (zones can nest in themselves)
    double acc;             // seconds so far this frame
    int    calls;
} Zone;

static struct {
    Zone   zone[PROFILE_MAX_ZONES];
    int    zones;
    bool   enabled;
    bool   in_frame;
    double frame_start, last_start;
    double frame_ms[PROFILE_HISTORY], work_ms[PROFILE_HISTORY];
    float  ms[PROFILE_HISTORY][PROFILE_MAX_ZONES];
    unsigned short calls[PROFILE_HISTORY][PROFILE_MAX_ZONES];
    int    head, count;     // head: where the next frame goes
} P = { .enabled = true };

static THREAD_LOCAL bool recording;     // set on the thread that runs the frames

int Profiler_Zone(const char *name) {
    if (!name) return -1;
    for (int i = 0; i < P.zones; i++) if (strcmp(P.zone[i].name, name) == 0) return i;
    if (P.zones >= PROFILE_MAX_ZONES) return -1;
    Zone *z = &P.zone[P.zones];
    memset(z, 0, sizeof *z);
    snprintf(z->name, sizeof z->name, "%s", name);
    return P.zones++;
}

void Profiler_Begin(int zone) {
    if (!P.enabled || !recording || !P.in_frame || zone < 0 || zone >= P.zones) return;
    Zone *z = &P.zone[zone];
    if (z->depth++ == 0) z->start = GetTime();
}

void Profiler_End(int zone) {
    if (!P.enabled || !recording || !P.in_frame || zone < 0 || zone >= P.zones) return;
    Zone *z = &P.zone[zone];
    if (z->depth <= 0) return;                         // an End with no Begin (the frame began in between)
    if (--z->depth == 0) { z->acc += GetTime() - z->start; z->calls++; }
}

void Profiler_FrameBegin(void) {
    recording = true;
    if (!P.enabled) { P.in_frame = false; return; }
    double now = GetTime();
    P.frame_start = now;
    for (int i = 0; i < P.zones; i++) { P.zone[i].acc = 0; P.zone[i].calls = 0; P.zone[i].depth = 0; }
    P.in_frame = true;
}

void Profiler_FrameEnd(void) {
    if (!P.in_frame) return;
    P.in_frame = false;
    double now = GetTime();
    int h = P.head;
    P.work_ms[h] = (now - P.frame_start) * 1000.0;
    P.frame_ms[h] = P.last_start > 0 ? (P.frame_start - P.last_start) * 1000.0 : P.work_ms[h];
    P.last_start = P.frame_start;
    for (int i = 0; i < PROFILE_MAX_ZONES; i++) {
        bool used = i < P.zones;
        P.ms[h][i] = used ? (float)(P.zone[i].acc * 1000.0) : 0;
        P.calls[h][i] = used ? (unsigned short)(P.zone[i].calls > 65535 ? 65535 : P.zone[i].calls) : 0;
    }
    P.head = (h + 1) % PROFILE_HISTORY;
    if (P.count < PROFILE_HISTORY) P.count++;
}

void Profiler_SetEnabled(bool on) { P.enabled = on; if (!on) { P.in_frame = false; P.last_start = 0; } }
bool Profiler_Enabled(void) { return P.enabled; }
void Profiler_Reset(void) { P.head = P.count = 0; P.last_start = 0; }

int Profiler_ZoneCount(void) { return P.zones; }
const char *Profiler_ZoneName(int zone) { return zone >= 0 && zone < P.zones ? P.zone[zone].name : ""; }

int Profiler_HistoryCount(void) { return P.count; }

static int slot(int back) { return back >= 0 && back < P.count ? (P.head - 1 - back + PROFILE_HISTORY * 2) % PROFILE_HISTORY : -1; }

float Profiler_FrameMs(int back) { int s = slot(back); return s < 0 ? 0 : (float)P.frame_ms[s]; }
float Profiler_WorkMs(int back) { int s = slot(back); return s < 0 ? 0 : (float)P.work_ms[s]; }
float Profiler_ZoneMs(int zone, int back) {
    int s = slot(back);
    return s < 0 || zone < 0 || zone >= PROFILE_MAX_ZONES ? 0 : P.ms[s][zone];
}
int Profiler_ZoneCalls(int zone, int back) {
    int s = slot(back);
    return s < 0 || zone < 0 || zone >= PROFILE_MAX_ZONES ? 0 : P.calls[s][zone];
}

static int clampn(int frames) { return frames > P.count ? P.count : frames; }

float Profiler_ZoneAverage(int zone, int frames) {
    int n = clampn(frames);
    if (n <= 0) return 0;
    double sum = 0;
    for (int i = 0; i < n; i++) sum += Profiler_ZoneMs(zone, i);
    return (float)(sum / n);
}

float Profiler_ZoneMax(int zone, int frames) {
    int n = clampn(frames);
    float m = 0;
    for (int i = 0; i < n; i++) { float v = Profiler_ZoneMs(zone, i); if (v > m) m = v; }
    return m;
}

float Profiler_FrameAverage(int frames) {
    int n = clampn(frames);
    if (n <= 0) return 0;
    double sum = 0;
    for (int i = 0; i < n; i++) sum += Profiler_FrameMs(i);
    return (float)(sum / n);
}

float Profiler_WorkAverage(int frames) {
    int n = clampn(frames);
    if (n <= 0) return 0;
    double sum = 0;
    for (int i = 0; i < n; i++) sum += Profiler_WorkMs(i);
    return (float)(sum / n);
}

int Profiler_Report(char *out, int size, int frames) {
    if (!out || size <= 0) return 0;
    int n = clampn(frames), at = 0;
    out[0] = '\0';
    float fa = Profiler_FrameAverage(n);
    at += snprintf(out + at, (size_t)(size - at), "Last %d frames: %.2f ms a frame (%.0f fps), %.2f ms of work\n",
                   n, fa, fa > 0 ? 1000.0f / fa : 0.0f, Profiler_WorkAverage(n));
    for (int i = 0; i < P.zones && at < size; i++)
        at += snprintf(out + at, (size_t)(size - at), "  %-24s avg %7.3f ms   max %7.3f ms\n",
                       P.zone[i].name, Profiler_ZoneAverage(i, n), Profiler_ZoneMax(i, n));
    return at < size ? at : size - 1;
}
