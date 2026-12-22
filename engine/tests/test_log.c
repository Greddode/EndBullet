// Tests for the log (engine/log.h): levels reach the hook, and TraceLog's messages are
// taken in by Log_TakeTraceLog.
#include "test.h"
#include "engine/log.h"
#include <raylib.h>
#include <string.h>

static int calls;
static LogLevel last_level;
static char last_text[256];

static void hook(LogLevel level, const char *text, void *user) {
    calls++;
    last_level = level;
    snprintf(last_text, sizeof last_text, "%s", text);
    (void)user;
}

TEST(levels_reach_the_hook) {
    calls = 0;
    Log_SetHook(hook, NULL);
    Log_Info("a %d", 1);
    CHECK(last_level == LOG_LEVEL_INFO && strcmp(last_text, "a 1") == 0);
    Log_Warning("b %s", "x");
    CHECK(last_level == LOG_LEVEL_WARNING && strcmp(last_text, "b x") == 0);
    Log_Error("c");
    CHECK(last_level == LOG_LEVEL_ERROR && strcmp(last_text, "c") == 0);
    Log_PrintWarning("from Lua");
    CHECK(last_level == LOG_LEVEL_WARNING && strcmp(last_text, "from Lua") == 0);
    Log_PrintError(NULL);
    CHECK(last_level == LOG_LEVEL_ERROR && last_text[0] == '\0');
    CHECK_EQ_INT(calls, 5);
    Log_SetHook(NULL, NULL);
    Log_Info("unheard");
    CHECK_EQ_INT(calls, 5);
}

TEST(trace_log_goes_through_log) {
    calls = 0;
    Log_SetHook(hook, NULL);
    TraceLog(LOG_INFO, "before %d", 0);     // not taken yet: printed by TraceLog alone
    CHECK_EQ_INT(calls, 0);
    Log_TakeTraceLog();
    SetTraceLogLevel(LOG_INFO);
    TraceLog(LOG_INFO, "FILEIO: %s", "ok");
    CHECK(last_level == LOG_LEVEL_INFO && strcmp(last_text, "FILEIO: ok") == 0);
    TraceLog(LOG_WARNING, "w");
    CHECK(last_level == LOG_LEVEL_WARNING);
    TraceLog(LOG_ERROR, "e");
    CHECK(last_level == LOG_LEVEL_ERROR);
    TraceLog(LOG_DEBUG, "below the threshold");
    CHECK_EQ_INT(calls, 3);
    SetTraceLogCallback(NULL);
    Log_SetHook(NULL, NULL);
}

int main(void) {
    RUN(levels_reach_the_hook);
    RUN(trace_log_goes_through_log);
    return TEST_RESULT();
}
