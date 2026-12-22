#include "app/log_store.h"
#include "engine/thread.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static LogEntry lines[LOG_STORE_LINES];   // ring: id n is in lines[n % LOG_STORE_LINES]
static unsigned first_id = 1, next_id = 1;
static int totals[3];
static unsigned version;
static Mutex lock;
static bool ready;

static void on_log(LogLevel level, const char *text, void *user) {
    (void)user;
    LogStore_Add(level, text, (long long)time(NULL));
}

void LogStore_Init(void) {
    if (!ready) Mutex_Init(&lock);
    ready = true;
    Log_SetHook(on_log, NULL);
}

void LogStore_Shutdown(void) {
    Log_SetHook(NULL, NULL);
}

static void enter(void) { if (ready) Mutex_Lock(&lock); }
static void leave(void) { if (ready) Mutex_Unlock(&lock); }

void LogStore_Add(LogLevel level, const char *text, long long time) {
    if ((unsigned)level > LOG_LEVEL_ERROR) level = LOG_LEVEL_ERROR;
    if (!text) text = "";
    enter();
    totals[level]++;
    version++;
    LogEntry *last = next_id > first_id ? &lines[(next_id - 1) % LOG_STORE_LINES] : NULL;
    if (last && last->level == level && strncmp(last->text, text, LOG_STORE_TEXT - 1) == 0) {
        last->repeats++;
        last->time = time;
    } else {
        if (next_id - first_id == LOG_STORE_LINES) first_id++;   // the oldest goes
        LogEntry *e = &lines[next_id % LOG_STORE_LINES];
        e->id = next_id++;
        e->level = level;
        e->repeats = 1;
        e->time = time;
        snprintf(e->text, sizeof e->text, "%s", text);
    }
    leave();
}

void LogStore_Clear(void) {
    enter();
    first_id = next_id;
    memset(totals, 0, sizeof totals);
    version++;
    leave();
}

int LogStore_Count(void) {
    enter();
    int n = (int)(next_id - first_id);
    leave();
    return n;
}

bool LogStore_Get(unsigned id, LogEntry *out) {
    enter();
    bool held = id >= first_id && id < next_id;
    if (held && out) *out = lines[id % LOG_STORE_LINES];
    leave();
    return held;
}

int LogStore_Total(LogLevel level) {
    if ((unsigned)level > LOG_LEVEL_ERROR) return 0;
    enter();
    int n = totals[level];
    leave();
    return n;
}

unsigned LogStore_Version(void) {
    enter();
    unsigned v = version;
    leave();
    return v;
}

static bool contains(const char *text, const char *search) {
    if (!search || !search[0]) return true;
    for (; *text; text++) {
        size_t i = 0;
        while (search[i] && text[i] && tolower((unsigned char)text[i]) == tolower((unsigned char)search[i])) i++;
        if (!search[i]) return true;
    }
    return false;
}

int LogStore_Filter(unsigned show, const char *search, unsigned *ids, int max) {
    int n = 0;
    enter();
    for (unsigned id = first_id; id < next_id && n < max; id++) {
        const LogEntry *e = &lines[id % LOG_STORE_LINES];
        if ((show & (1u << e->level)) && contains(e->text, search)) ids[n++] = id;
    }
    leave();
    return n;
}

void LogStore_FormatTime(long long t, char *out, size_t size) {
    time_t tt = (time_t)t;
    struct tm *tm = localtime(&tt);
    if (!tm || !strftime(out, size, "%H:%M:%S", tm)) snprintf(out, size, "--:--:--");
}
