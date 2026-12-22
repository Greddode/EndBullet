#include "app/build_runner.h"
#include "app/child_process.h"
#include "engine/log.h"
#include <string.h>

static BuildState    state = BUILD_IDLE;
static bool          just_finished;
static ChildProcess *build;

static void take_line(void *user, const char *line) {
    (void)user;
    bool bad = strstr(line, "error") || strstr(line, "Error") || strstr(line, "undefined reference");
    if (bad) Log_Error("%s", line);
    else if (strstr(line, "warning")) Log_Warning("%s", line);
    else Log_Info("%s", line);
}

bool Build_TakeFinished(BuildState *result) {
    if (!just_finished) return false;
    just_finished = false;
    if (result) *result = state;
    return true;
}

bool Build_Start(const char *command, const char *folder) {
    if (state == BUILD_RUNNING) return false;
    build = ChildProcess_Command(command, folder, take_line, NULL);
    if (!build) return false;
    state = BUILD_RUNNING;
    Log_Info("Building: %s", command);
    return true;
}

BuildState Build_Poll(void) {
    int code = 1;
    if (state != BUILD_RUNNING || ChildProcess_Poll(build, &code)) return state;
    ChildProcess_Close(build);
    build = NULL;
    state = code == 0 ? BUILD_OK : BUILD_FAILED;
    just_finished = true;
    if (code == 0) Log_Info("Build finished");
    else Log_Error("Build failed");
    return state;
}

void Build_Stop(void) {
    if (state != BUILD_RUNNING) return;
    ChildProcess_Close(build);
    build = NULL;
    state = BUILD_IDLE;
}
