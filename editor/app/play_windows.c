// The other players' windows (play_windows.h). What they should do goes in their environment,
// so that a game's own program needs nothing for it: EB_PROJECT (project.c), EB_NETWORK
// (network.c) and EB_MUTE (audio.c).
#include "app/play_windows.h"
#include "engine/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef HANDLE Process;
#else
#include <errno.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
typedef pid_t Process;
#endif

static Process running[PLAY_WINDOWS_MAX];
static int     count_running;

static void set_variable(const char *name, const char *value) {        // NULL: none
#ifdef _WIN32
    SetEnvironmentVariableA(name, value);
#else
    if (value) setenv(name, value, 1);
    else unsetenv(name);
#endif
}

static bool start(const char *program, Process *out) {
#ifdef _WIN32
    char command[1200];
    snprintf(command, sizeof command, "\"%s\"", program);
    STARTUPINFOA si = { .cb = sizeof si };
    PROCESS_INFORMATION pi;
    if (!CreateProcessA(program, command, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return false;
    CloseHandle(pi.hThread);
    *out = pi.hProcess;
    return true;
#else
    pid_t pid = fork();
    if (pid == 0) {
        execl(program, program, (char *)NULL);
        _exit(127);
    }
    *out = pid;
    return pid > 0;
#endif
}

static bool still_runs(Process p) {
#ifdef _WIN32
    if (WaitForSingleObject(p, 0) == WAIT_TIMEOUT) return true;
    CloseHandle(p);
    return false;
#else
    return waitpid(p, NULL, WNOHANG) == 0;
#endif
}

bool PlayWindows_Open(int count, const char *program, const char *project, int port) {
    PlayWindows_Close();
    char text[64];
    snprintf(text, sizeof text, "join:127.0.0.1:%d", port);
    set_variable("EB_PROJECT", project);
    set_variable("EB_NETWORK", text);
    set_variable("EB_MUTE", "1");
    bool ok = true;
    for (int i = 0; i < count && i < PLAY_WINDOWS_MAX && ok; i++) {
        ok = start(program, &running[count_running]);
        if (ok) count_running++;
        else Log_Error("Play: could not start %s", program);
    }
    static const char *const names[] = { "EB_PROJECT", "EB_NETWORK", "EB_MUTE" };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) set_variable(names[i], NULL);
    return ok;
}

int PlayWindows_Running(void) {
    for (int i = 0; i < count_running; i++) if (!still_runs(running[i])) running[i--] = running[--count_running];
    return count_running;
}

void PlayWindows_Close(void) {
    PlayWindows_Running();                                  // forget those that were closed by hand
    for (int i = 0; i < count_running; i++) {
#ifdef _WIN32
        TerminateProcess(running[i], 0);
        CloseHandle(running[i]);
#else
        kill(running[i], SIGKILL);
        while (waitpid(running[i], NULL, 0) < 0 && errno == EINTR) {}
#endif
    }
    count_running = 0;
}
