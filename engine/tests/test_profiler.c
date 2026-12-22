// Tests for the profiler (engine/profiler.h): zones add up per frame, the history is a ring of
// the latest frames, nesting counts once, and a disabled profiler records nothing.
#include "test.h"
#include "engine/profiler.h"
#include <raylib.h>
#include <string.h>

static void spin(double seconds) {
    double end = GetTime() + seconds;
    while (GetTime() < end) {}
}

TEST(zones_are_named_once) {
    int a = Profiler_Zone("test.a"), b = Profiler_Zone("test.b");
    CHECK(a >= 0 && b >= 0 && a != b);
    CHECK_EQ_INT(Profiler_Zone("test.a"), a);
    CHECK(strcmp(Profiler_ZoneName(a), "test.a") == 0);
    CHECK_EQ_INT(Profiler_Zone(NULL), -1);
}

TEST(a_zone_is_timed_and_counted) {
    Profiler_SetEnabled(true);
    Profiler_Reset();
    int z = Profiler_Zone("test.timed");
    Profiler_FrameBegin();
    Profiler_Begin(z); spin(0.004); Profiler_End(z);
    Profiler_Begin(z); spin(0.004); Profiler_End(z);
    Profiler_FrameEnd();
    CHECK_EQ_INT(Profiler_HistoryCount(), 1);
    CHECK(Profiler_ZoneMs(z, 0) >= 7.5f && Profiler_ZoneMs(z, 0) < 50.0f);
    CHECK_EQ_INT(Profiler_ZoneCalls(z, 0), 2);
    CHECK(Profiler_WorkMs(0) >= Profiler_ZoneMs(z, 0) - 0.01f);
}

TEST(nesting_in_itself_counts_once) {
    Profiler_Reset();
    int z = Profiler_Zone("test.nested");
    Profiler_FrameBegin();
    double start = GetTime();
    Profiler_Begin(z);
    Profiler_Begin(z); spin(0.003); Profiler_End(z);
    Profiler_End(z);
    float around = (float)((GetTime() - start) * 1000.0);       // a busy machine stretches both alike
    Profiler_FrameEnd();
    CHECK_EQ_INT(Profiler_ZoneCalls(z, 0), 1);
    CHECK(Profiler_ZoneMs(z, 0) >= 2.5f && Profiler_ZoneMs(z, 0) <= around + 0.1f);
}

TEST(zones_do_not_carry_over_a_frame) {
    Profiler_Reset();
    int z = Profiler_Zone("test.carry");
    Profiler_FrameBegin(); Profiler_Begin(z); spin(0.003); Profiler_End(z); Profiler_FrameEnd();
    Profiler_FrameBegin(); Profiler_FrameEnd();
    CHECK(Profiler_ZoneMs(z, 0) == 0.0f);                 // the latest frame did not use it
    CHECK(Profiler_ZoneMs(z, 1) >= 2.5f);                 // the one before did
    CHECK(Profiler_ZoneAverage(z, 2) >= 1.2f);
    CHECK(Profiler_ZoneMax(z, 2) >= 2.5f);
}

TEST(history_keeps_the_latest_frames) {
    Profiler_Reset();
    for (int i = 0; i < PROFILE_HISTORY + 20; i++) { Profiler_FrameBegin(); Profiler_FrameEnd(); }
    CHECK_EQ_INT(Profiler_HistoryCount(), PROFILE_HISTORY);
    CHECK(Profiler_FrameMs(PROFILE_HISTORY) == 0.0f);        // past the history
}

TEST(disabled_records_nothing) {
    Profiler_Reset();
    Profiler_SetEnabled(false);
    int z = Profiler_Zone("test.off");
    Profiler_FrameBegin(); Profiler_Begin(z); spin(0.002); Profiler_End(z); Profiler_FrameEnd();
    CHECK_EQ_INT(Profiler_HistoryCount(), 0);
    Profiler_SetEnabled(true);
}

TEST(end_without_begin_is_ignored) {
    Profiler_Reset();
    int z = Profiler_Zone("test.stray");
    Profiler_FrameBegin();
    Profiler_End(z);
    Profiler_FrameEnd();
    CHECK_EQ_INT(Profiler_ZoneCalls(z, 0), 0);
}

TEST(the_report_names_the_zones) {
    Profiler_Reset();
    int z = Profiler_Zone("test.report");
    Profiler_FrameBegin(); Profiler_Begin(z); spin(0.002); Profiler_End(z); Profiler_FrameEnd();
    char out[1024];
    int n = Profiler_Report(out, sizeof out, 10);
    CHECK(n > 0 && strstr(out, "test.report") != NULL && strstr(out, "1 frames") != NULL);
}

int main(void) {
    RUN(zones_are_named_once);
    RUN(a_zone_is_timed_and_counted);
    RUN(nesting_in_itself_counts_once);
    RUN(zones_do_not_carry_over_a_frame);
    RUN(history_keeps_the_latest_frames);
    RUN(disabled_records_nothing);
    RUN(end_without_begin_is_ignored);
    RUN(the_report_names_the_zones);
    return TEST_RESULT();
}
