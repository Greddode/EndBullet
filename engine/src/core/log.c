#include "engine/log.h"
#include <raylib.h>
#include <stdio.h>
#include <stdarg.h>

static char file_path[1024];
static FILE *file;    // optional copy of everything logged (Log_OpenFile)
static LogHook hook;  // optional listener (Log_SetHook)
static void   *hook_user;

static const char *const tags[] = { "INFO", "WARNING", "ERROR" };

void Log_SetHook(LogHook fn, void *user) { hook = fn; hook_user = user; }

static void vlog(LogLevel level, const char *fmt, va_list args) {
    const char *tag = tags[level];
    va_list copy, for_hook;
    va_copy(copy, args);
    va_copy(for_hook, args);
    printf("[%s] ", tag);
    vprintf(fmt, args);
    printf("\n");
    fflush(stdout);   // written out now, so the last lines survive a crash
    if (file) {
        fprintf(file, "[%s] ", tag);
        vfprintf(file, fmt, copy);
        fprintf(file, "\n");
        fflush(file);
    }
    va_end(copy);
    if (hook) {
        char text[1024];
        vsnprintf(text, sizeof text, fmt, for_hook);
        hook(level, text, hook_user);
    }
    va_end(for_hook);
}

void Log_Print(const char *text)        { Log_Info("%s", text ? text : ""); }
void Log_PrintWarning(const char *text) { Log_Warning("%s", text ? text : ""); }
void Log_PrintError(const char *text)   { Log_Error("%s", text ? text : ""); }

void Log_Info(const char *fmt, ...) {
    va_list a; va_start(a, fmt); vlog(LOG_LEVEL_INFO, fmt, a); va_end(a);
}

void Log_Warning(const char *fmt, ...) {
    va_list a; va_start(a, fmt); vlog(LOG_LEVEL_WARNING, fmt, a); va_end(a);
}

void Log_Error(const char *fmt, ...) {
    va_list a; va_start(a, fmt); vlog(LOG_LEVEL_ERROR, fmt, a); va_end(a);
}

static void from_trace_log(int type, const char *text, va_list args) {
    LogLevel level = type >= LOG_ERROR ? LOG_LEVEL_ERROR : type == LOG_WARNING ? LOG_LEVEL_WARNING : LOG_LEVEL_INFO;
    vlog(level, text, args);
}

void Log_TakeTraceLog(void) { SetTraceLogCallback(from_trace_log); }

bool Log_OpenFile(const char *path) {
    Log_CloseFile();
    file = fopen(path, "w");          // a fresh log every run
    snprintf(file_path, sizeof file_path, "%s", file ? path : "");
    return file != NULL;
}

void Log_CloseFile(void) {
    if (file) fclose(file);
    file = NULL;
    file_path[0] = 0;
}

const char *Log_FilePath(void) { return file ? file_path : NULL; }
