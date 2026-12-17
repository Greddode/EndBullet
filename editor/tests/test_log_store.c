// Tests for the Log panel's model (editor/log_store.c): repeats, the ring, totals, filters,
// listening to Log, and logging from many threads.
#include "test.h"
#include "app/log_store.h"
#include "engine/thread.h"
#include <string.h>

static LogEntry get(unsigned id) { LogEntry e = { 0 }; LogStore_Get(id, &e); return e; }

TEST(adds_and_collapses_repeats) {
    LogStore_Clear();
    unsigned v = LogStore_Version();
    LogStore_Add(LOG_LEVEL_INFO, "hello", 10);
    LogStore_Add(LOG_LEVEL_INFO, "hello", 12);
    LogStore_Add(LOG_LEVEL_ERROR, "hello", 13);   // another level: a line of its own
    LogStore_Add(LOG_LEVEL_INFO, "hello", 14);    // not in a row any more
    CHECK(LogStore_Version() != v);
    CHECK_EQ_INT(LogStore_Count(), 3);
    unsigned ids[8];
    CHECK_EQ_INT(LogStore_Filter(LOG_SHOW_ALL, NULL, ids, 8), 3);
    LogEntry a = get(ids[0]);
    CHECK_EQ_INT(a.repeats, 2);
    CHECK_EQ_INT(a.time, 12);
    CHECK(strcmp(a.text, "hello") == 0);
    CHECK(get(ids[1]).level == LOG_LEVEL_ERROR);
    CHECK_EQ_INT(get(ids[2]).repeats, 1);
    CHECK_EQ_INT(LogStore_Total(LOG_LEVEL_INFO), 3);
    CHECK_EQ_INT(LogStore_Total(LOG_LEVEL_ERROR), 1);
    CHECK_EQ_INT(LogStore_Total(LOG_LEVEL_WARNING), 0);
}

TEST(clear_empties_but_ids_go_on) {
    LogStore_Clear();
    LogStore_Add(LOG_LEVEL_WARNING, "one", 0);
    unsigned ids[2];
    LogStore_Filter(LOG_SHOW_ALL, NULL, ids, 2);
    unsigned old = ids[0];
    LogStore_Clear();
    CHECK_EQ_INT(LogStore_Count(), 0);
    CHECK_EQ_INT(LogStore_Total(LOG_LEVEL_WARNING), 0);
    CHECK(!LogStore_Get(old, NULL));
    LogStore_Add(LOG_LEVEL_WARNING, "one", 0);    // not a repeat of a cleared line
    LogStore_Filter(LOG_SHOW_ALL, NULL, ids, 2);
    CHECK(ids[0] > old);
    CHECK_EQ_INT(get(ids[0]).repeats, 1);
}

TEST(the_oldest_lines_fall_out) {
    LogStore_Clear();
    char text[32];
    for (int i = 0; i < LOG_STORE_LINES + 5; i++) {
        snprintf(text, sizeof text, "line %d", i);
        LogStore_Add(LOG_LEVEL_INFO, text, i);
    }
    CHECK_EQ_INT(LogStore_Count(), LOG_STORE_LINES);
    CHECK_EQ_INT(LogStore_Total(LOG_LEVEL_INFO), LOG_STORE_LINES + 5);
    static unsigned ids[LOG_STORE_LINES + 8];
    int n = LogStore_Filter(LOG_SHOW_ALL, "", ids, LOG_STORE_LINES + 8);
    CHECK_EQ_INT(n, LOG_STORE_LINES);
    CHECK(strcmp(get(ids[0]).text, "line 5") == 0);
    CHECK(!LogStore_Get(ids[0] - 1, NULL));
    snprintf(text, sizeof text, "line %d", LOG_STORE_LINES + 4);
    CHECK(strcmp(get(ids[n - 1]).text, text) == 0);
    CHECK_EQ_INT(LogStore_Filter(LOG_SHOW_ALL, NULL, ids, 10), 10);   // at most max
}

TEST(filters_by_level_and_text) {
    LogStore_Clear();
    LogStore_Add(LOG_LEVEL_INFO, "Loaded terrain", 0);
    LogStore_Add(LOG_LEVEL_WARNING, "Export: missing texture", 0);
    LogStore_Add(LOG_LEVEL_ERROR, "Script: TERRAIN.lua:3: nil", 0);
    unsigned ids[4];
    CHECK_EQ_INT(LogStore_Filter(LOG_SHOW_ERROR, NULL, ids, 4), 1);
    CHECK(get(ids[0]).level == LOG_LEVEL_ERROR);
    CHECK_EQ_INT(LogStore_Filter(LOG_SHOW_INFO | LOG_SHOW_WARNING, NULL, ids, 4), 2);
    CHECK_EQ_INT(LogStore_Filter(LOG_SHOW_ALL, "terrain", ids, 4), 2);   // any case
    CHECK_EQ_INT(LogStore_Filter(LOG_SHOW_INFO, "terrain", ids, 4), 1);
    CHECK_EQ_INT(LogStore_Filter(LOG_SHOW_ALL, "nothing like it", ids, 4), 0);
    CHECK_EQ_INT(LogStore_Filter(0, NULL, ids, 4), 0);
}

TEST(listens_to_log) {
    LogStore_Clear();
    LogStore_Init();
    Log_Warning("disk %d%% full", 90);
    Log_Error("bad");
    unsigned ids[4];
    CHECK_EQ_INT(LogStore_Filter(LOG_SHOW_ALL, NULL, ids, 4), 2);
    LogEntry e = get(ids[0]);
    CHECK(e.level == LOG_LEVEL_WARNING && strcmp(e.text, "disk 90% full") == 0);
    CHECK(e.time > 0);
    LogStore_Shutdown();
    Log_Info("not stored");
    CHECK_EQ_INT(LogStore_Count(), 2);
}

#define THREADS 4
#define EACH    2000
static void spam(void *arg) {
    char text[32];
    for (int i = 0; i < EACH; i++) {
        snprintf(text, sizeof text, "t%d %d", *(int *)arg, i);
        LogStore_Add(LOG_LEVEL_INFO, text, 0);
    }
}

TEST(many_threads_at_once) {
    LogStore_Init();
    LogStore_Clear();
    Thread t[THREADS];
    int which[THREADS];
    for (int i = 0; i < THREADS; i++) { which[i] = i; Thread_Create(&t[i], spam, &which[i]); }
    for (int i = 0; i < THREADS; i++) Thread_Join(&t[i]);
    CHECK_EQ_INT(LogStore_Total(LOG_LEVEL_INFO), THREADS * EACH);
    CHECK_EQ_INT(LogStore_Count(), LOG_STORE_LINES);
    LogStore_Shutdown();
}

TEST(formats_time) {
    char s[16];
    LogStore_FormatTime(0, s, sizeof s);
    CHECK_EQ_INT(strlen(s), 8);
    CHECK(s[2] == ':' && s[5] == ':');
}

int main(void) {
    RUN(adds_and_collapses_repeats);
    RUN(clear_empties_but_ids_go_on);
    RUN(the_oldest_lines_fall_out);
    RUN(filters_by_level_and_text);
    RUN(listens_to_log);
    RUN(many_threads_at_once);
    RUN(formats_time);
    return TEST_RESULT();
}
