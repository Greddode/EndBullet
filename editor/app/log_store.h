#ifndef EDITOR_LOG_STORE_H
#define EDITOR_LOG_STORE_H
// The Log panel's model: the newest LOG_STORE_LINES messages from the engine, the editor
// and the game, with how often each came in a row. Thread-safe: any thread may log.
//
// Each entry has an id, counting up from 1 and never reused, so a list of ids stays valid
// while other threads add lines; an id that has fallen out of the store is simply missing.
//
// This module knows nothing of the editor or of Nuklear, so it can be tested on its own.
#include "engine/log.h"
#include <stdbool.h>
#include <stddef.h>

#define LOG_STORE_LINES 1000
#define LOG_STORE_TEXT  1024

// Masks of levels, for filtering
#define LOG_SHOW_INFO    (1u << LOG_LEVEL_INFO)
#define LOG_SHOW_WARNING (1u << LOG_LEVEL_WARNING)
#define LOG_SHOW_ERROR   (1u << LOG_LEVEL_ERROR)
#define LOG_SHOW_ALL     (LOG_SHOW_INFO | LOG_SHOW_WARNING | LOG_SHOW_ERROR)

typedef struct {
    unsigned id;
    LogLevel level;
    int repeats;                  // 1, or how many times it came in a row
    long long time;               // seconds since 1970 (time()) of its last arrival
    char text[LOG_STORE_TEXT];
} LogEntry;

void LogStore_Init(void);         // before any thread logs; listens to Log (Log_SetHook)
void LogStore_Shutdown(void);     // stops listening

void LogStore_Add(LogLevel level, const char *text, long long time);
void LogStore_Clear(void);
int  LogStore_Count(void);        // entries held now
bool LogStore_Get(unsigned id, LogEntry *out);   // false if it is not held (any more)
// Messages of a level since the last Clear, repeats and dropped lines included
int  LogStore_Total(LogLevel level);
unsigned LogStore_Version(void);  // changes whenever a line is added or the store cleared

// The ids of the held entries of the levels in 'show' whose text contains 'search' (any
// case; NULL or "" matches all), oldest first, at most 'max'. Returns how many.
int  LogStore_Filter(unsigned show, const char *search, unsigned *ids, int max);

// "12:04:31" in local time
void LogStore_FormatTime(long long time, char *out, size_t size);

#endif
