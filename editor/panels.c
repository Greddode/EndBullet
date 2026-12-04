#include "editor.h"
#include "engine/log.h"
#include <stdio.h>
#include <string.h>

// The Log panel's lines: the newest LOG_LINES messages from the engine and the editor.

#define LOG_LINES 300
#define LOG_LEN   200

static char log_text[LOG_LINES][LOG_LEN];
static bool log_error[LOG_LINES];
static int  log_count, log_next;

static void on_log(bool error, const char *text, void *user) {
    (void)user;
    snprintf(log_text[log_next], LOG_LEN, "%s", text);
    log_error[log_next] = error;
    log_next = (log_next + 1) % LOG_LINES;
    if (log_count < LOG_LINES) log_count++;
}

void Panels_Init(void) { Log_SetHook(on_log, NULL); }

int Panels_LogCount(void) { return log_count; }

const char *Panels_LogLine(int age, bool *error) {
    int i = ((log_next - 1 - age) % LOG_LINES + LOG_LINES) % LOG_LINES;
    if (error) *error = log_error[i];
    return log_text[i];
}
