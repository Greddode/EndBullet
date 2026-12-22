#ifndef ENGINE_PROFILER_H
#define ENGINE_PROFILER_H
#include <stdbool.h>

// A frame profiler: named zones timed with Profiler_Begin / Profiler_End, collected per frame into a
// ring of the last PROFILE_HISTORY frames. The editor's Profiler panel shows it; a game can read
// the same numbers (Profiler_ZoneAverage ...) to print its own.
//
//   static int z = -1; if (z < 0) z = Profiler_Zone("Physics");     // PROFILE_ZONE(z, "Physics")
//   Profiler_Begin(z); ... Profiler_End(z);
//
// Only the thread that calls Profiler_FrameBegin records (the main loop's); worker threads' calls
// are ignored. Times are inclusive: a zone inside another counts in both. A zone used twice in
// one frame adds up, and Profiler_ZoneCalls says how often. The loop (App) calls Profiler_FrameBegin at
// the start of a frame and Profiler_FrameEnd before the frame is presented.

#define PROFILE_MAX_ZONES 64
#define PROFILE_HISTORY   240

#define PROFILE_ZONE(var, name) static int var = -1; if ((var) < 0) (var) = Profiler_Zone(name)

int  Profiler_Zone(const char *name);          // the zone called name (made on first use), or -1 when all PROFILE_MAX_ZONES are taken
void Profiler_Begin(int zone);
void Profiler_End(int zone);

void Profiler_FrameBegin(void);
void Profiler_FrameEnd(void);

void Profiler_SetEnabled(bool on);             // off: zones and frames cost nothing and nothing is recorded
bool Profiler_Enabled(void);
void Profiler_Reset(void);                     // forgets the history (zones keep their names)

int         Profiler_ZoneCount(void);
const char *Profiler_ZoneName(int zone);

// The history: back = 0 is the latest finished frame, 1 the one before... Profiler_HistoryCount()
// says how many exist. Profiler_FrameMs is the time between two frames' starts (waiting for the
// display included), Profiler_WorkMs the time the frame's own work took (Begin to End).
int   Profiler_HistoryCount(void);
float Profiler_FrameMs(int back);
float Profiler_WorkMs(int back);
float Profiler_ZoneMs(int zone, int back);
int   Profiler_ZoneCalls(int zone, int back);

// Over the latest 'frames' frames (at most the history): average and worst per-frame milliseconds
float Profiler_ZoneAverage(int zone, int frames);
float Profiler_ZoneMax(int zone, int frames);
float Profiler_FrameAverage(int frames);       // average Profiler_FrameMs
float Profiler_WorkAverage(int frames);

// A text report of the latest 'frames': the average and worst of each zone (for the log or a file)
int Profiler_Report(char *out, int size, int frames);
#endif
