#ifndef ENGINE_LOG_H
#define ENGINE_LOG_H
#include "engine/script_bind.h"
#include <stdbool.h>

// Messages for the developer (and for bug reports). Always printed to the console; with
// Log_OpenFile, also written to a file, which matters on Windows where a released game
// has no console window. Any thread may log.
typedef enum { LOG_LEVEL_INFO, LOG_LEVEL_WARNING, LOG_LEVEL_ERROR } LogLevel;

void Log_Info(const char *fmt, ...);
void Log_Warning(const char *fmt, ...);
void Log_Error(const char *fmt, ...);
EB_SCRIPT void Log_Print(const char *text);        // Log_Info("%s", text)
EB_SCRIPT void Log_PrintWarning(const char *text); // Log_Warning("%s", text)
EB_SCRIPT void Log_PrintError(const char *text);   // Log_Error("%s", text)
bool Log_OpenFile(const char *path);   // starts the file empty
void Log_CloseFile(void);
const char *Log_FilePath(void);        // the open file, or NULL

// Also send every message to 'fn' (an editor's log panel, say). NULL stops it. The text
// has no tag and no newline, and is only valid during the call. 'fn' runs on the thread
// that logged, so it must be thread-safe.
typedef void (*LogHook)(LogLevel level, const char *text, void *user);
void Log_SetHook(LogHook fn, void *user);

// Send TraceLog's messages (the raylib API's, which eb_platform and sokol use) through Log
// too, so they reach the file and the hook. TraceLog's own level threshold still applies.
void Log_TakeTraceLog(void);

#endif
