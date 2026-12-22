#include "app/build_runner.h"
#include "engine/log.h"
#include <stdio.h>
#include <string.h>

static BuildState state = BUILD_IDLE;
static bool       just_finished;
static char       line[1024];
static int        line_len;

static void emit_line(void) {
    line[line_len] = '\0';
    if (line_len > 0) {
        bool bad = strstr(line, "error") || strstr(line, "Error") || strstr(line, "undefined reference");
        if (bad) Log_Error("%s", line);
        else if (strstr(line, "warning")) Log_Warning("%s", line);
        else Log_Info("%s", line);
    }
    line_len = 0;
}

static void take_output(const char *buf, int n) {
    for (int i = 0; i < n; i++) {
        if (buf[i] == '\n' || buf[i] == '\r') emit_line();
        else if (line_len < (int)sizeof line - 1) line[line_len++] = buf[i];
    }
}

static void finish(bool ok) {
    emit_line();
    state = ok ? BUILD_OK : BUILD_FAILED;
    just_finished = true;
    if (ok) Log_Info("Build finished");
    else Log_Error("Build failed");
}

bool Build_TakeFinished(BuildState *result) {
    if (!just_finished) return false;
    just_finished = false;
    if (result) *result = state;
    return true;
}

#if defined(_WIN32)

// Windows: cmd.exe runs the command with its output in a pipe that Build_Poll empties without
// waiting. A job object holds it and everything it starts (cmake, make, compilers), so
// Build_Stop, or the editor ending, ends them all.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static HANDLE child, job, out_pipe;

// false when there was nothing to read
static bool drain(void) {
    char buf[4096];
    DWORD waiting = 0, n = 0;
    if (!PeekNamedPipe(out_pipe, NULL, 0, NULL, &waiting, NULL) || !waiting) return false;
    if (!ReadFile(out_pipe, buf, waiting < sizeof buf ? waiting : (DWORD)sizeof buf, &n, NULL) || !n) return false;
    take_output(buf, (int)n);
    return true;
}

static void close_all(void) {
    CloseHandle(out_pipe);
    CloseHandle(child);
    CloseHandle(job);                                // ends whatever the command left running
    out_pipe = child = job = NULL;
}

bool Build_Start(const char *command, const char *folder) {
    if (state == BUILD_RUNNING) return false;
    char cmd[2048];
    snprintf(cmd, sizeof cmd, "cmd.exe /d /s /c \"%s\"", command);   // /s: the quotes inside stay as written

    SECURITY_ATTRIBUTES inherit = { sizeof inherit, NULL, TRUE };
    HANDLE read_end, write_end;
    if (!CreatePipe(&read_end, &write_end, &inherit, 0)) { Log_Error("Build: no pipe"); return false; }
    SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
    HANDLE nothing = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, NULL);

    STARTUPINFOA si = { .cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES,
                        .hStdInput = nothing, .hStdOutput = write_end, .hStdError = write_end };
    PROCESS_INFORMATION pi;
    // suspended until it is in the job, so nothing it starts can be outside
    BOOL started = CreateProcessA(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, folder, &si, &pi);
    CloseHandle(write_end);
    if (nothing != INVALID_HANDLE_VALUE) CloseHandle(nothing);
    if (!started) { CloseHandle(read_end); Log_Error("Build: could not start in %s", folder); return false; }

    job = CreateJobObjectA(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = { 0 };
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (job) {
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
        AssignProcessToJobObject(job, pi.hProcess);
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    child = pi.hProcess;
    out_pipe = read_end;
    state = BUILD_RUNNING;
    line_len = 0;
    Log_Info("Building: %s", command);
    return true;
}

BuildState Build_Poll(void) {
    if (state != BUILD_RUNNING) return state;
    bool ended = WaitForSingleObject(child, 0) == WAIT_OBJECT_0;   // asked first: then all it wrote is in the pipe
    for (int i = 0; i < 64 && drain(); i++) {}                     // a bounded share of each frame
    DWORD waiting = 0;
    if (ended && !(PeekNamedPipe(out_pipe, NULL, 0, NULL, &waiting, NULL) && waiting)) {
        DWORD code = 1;
        GetExitCodeProcess(child, &code);
        close_all();
        finish(code == 0);
    }
    return state;
}

void Build_Stop(void) {
    if (state != BUILD_RUNNING) return;
    TerminateJobObject(job, 1);
    WaitForSingleObject(child, 5000);
    close_all();
    state = BUILD_IDLE;
}

#else

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

static pid_t child = -1;
static int   out_fd = -1;

bool Build_Start(const char *command, const char *folder) {
    if (state == BUILD_RUNNING) return false;
    int fds[2];
    if (pipe(fds) != 0) { Log_Error("Build: no pipe"); return false; }
    pid_t pid = fork();
    if (pid < 0) { close(fds[0]); close(fds[1]); Log_Error("Build: could not start"); return false; }
    if (pid == 0) {                                  // the child: become the build command
        setpgid(0, 0);                               // its own group, so Build_Stop ends make/cc too
        dup2(fds[1], STDOUT_FILENO);
        dup2(fds[1], STDERR_FILENO);
        close(fds[0]); close(fds[1]);
        if (chdir(folder) != 0) _exit(127);
        execl("/bin/sh", "sh", "-c", command, (char *)NULL);
        _exit(127);
    }
    setpgid(pid, pid);                               // here too: Build_Stop may come before the child's own
    close(fds[1]);
    fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL) | O_NONBLOCK);
    child = pid;
    out_fd = fds[0];
    state = BUILD_RUNNING;
    line_len = 0;
    Log_Info("Building: %s", command);
    return true;
}

BuildState Build_Poll(void) {
    if (state != BUILD_RUNNING) return state;
    char buf[4096];
    for (;;) {
        ssize_t n = read(out_fd, buf, sizeof buf);
        if (n > 0) { take_output(buf, (int)n); continue; }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;   // nothing more for now
        break;                                                           // closed: the build ended
    }
    int status = 0;
    pid_t r = waitpid(child, &status, WNOHANG);
    if (r == child) {
        ssize_t n;
        while ((n = read(out_fd, buf, sizeof buf)) > 0) take_output(buf, (int)n);
        close(out_fd);
        out_fd = -1;
        child = -1;
        finish(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
    return state;
}

void Build_Stop(void) {
    if (state != BUILD_RUNNING) return;
    kill(-child, SIGTERM);
    waitpid(child, NULL, 0);
    close(out_fd);
    child = -1;
    out_fd = -1;
    state = BUILD_IDLE;
}

#endif
