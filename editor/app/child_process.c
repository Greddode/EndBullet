#include "app/child_process.h"
#include "engine/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <unistd.h>
#endif

struct ChildProcess {
    ChildLineFn line;
    void       *user;
    bool        ended;
    int         exit_code;
    int         length;
    char        text[2048];                          // the line that is not whole yet
#if defined(_WIN32)
    HANDLE      process, job, output;
#else
    pid_t       process;
    int         output;
#endif
};

static void end_line(ChildProcess *p) {
    p->text[p->length] = 0;
    if (p->length) p->line(p->user, p->text);
    p->length = 0;
}

static void take_output(ChildProcess *p, const char *bytes, int count) {
    for (int i = 0; i < count; i++) {
        if (bytes[i] == '\n' || bytes[i] == '\r') end_line(p);
        else if (p->length < (int)sizeof p->text - 1) p->text[p->length++] = bytes[i];
    }
}

static ChildProcess *new_process(ChildLineFn line, void *user) {
    ChildProcess *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->line = line;
    p->user = user;
    return p;
}

#if defined(_WIN32)

// Its output is in a pipe that Poll empties without waiting. A job object holds it and everything it starts
// (cmake, make, compilers), so that closing it, or the editor ending, ends them all.
static ChildProcess *start(char *command, const char *folder, ChildLineFn line, void *user) {
    SECURITY_ATTRIBUTES inherit = { sizeof inherit, NULL, TRUE };
    HANDLE read_end, write_end;
    ChildProcess *p = new_process(line, user);
    if (!p) return NULL;
    if (!CreatePipe(&read_end, &write_end, &inherit, 0)) { Log_Error("Could not start %s: no pipe", command); free(p); return NULL; }
    SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
    HANDLE nothing = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, NULL);
    STARTUPINFOA si = { .cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = nothing, .hStdOutput = write_end, .hStdError = write_end };
    PROCESS_INFORMATION pi;
    // suspended until it is in the job, so nothing it starts can be outside
    BOOL started = CreateProcessA(NULL, command, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, folder, &si, &pi);
    CloseHandle(write_end);
    if (nothing != INVALID_HANDLE_VALUE) CloseHandle(nothing);
    if (!started) { CloseHandle(read_end); free(p); Log_Error("Could not start %s", command); return NULL; }
    p->job = CreateJobObjectA(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = { 0 };
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (p->job) {
        SetInformationJobObject(p->job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
        AssignProcessToJobObject(p->job, pi.hProcess);
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    p->process = pi.hProcess;
    p->output = read_end;
    return p;
}

ChildProcess *ChildProcess_Command(const char *command, const char *folder, ChildLineFn line, void *user) {
    char text[4096];
    snprintf(text, sizeof text, "cmd.exe /d /s /c \"%s\"", command);         // /s: the quotes inside stay as written
    return start(text, folder, line, user);
}

ChildProcess *ChildProcess_Program(const char *program, const char *folder, ChildLineFn line, void *user) {
    char text[4096];
    snprintf(text, sizeof text, "\"%s\"", program);
    return start(text, folder, line, user);
}

// false when there was nothing to read
static bool drain(ChildProcess *p) {
    char buf[4096];
    DWORD waiting = 0, n = 0;
    if (!PeekNamedPipe(p->output, NULL, 0, NULL, &waiting, NULL) || !waiting) return false;
    if (!ReadFile(p->output, buf, waiting < sizeof buf ? waiting : (DWORD)sizeof buf, &n, NULL) || !n) return false;
    take_output(p, buf, (int)n);
    return true;
}

bool ChildProcess_Poll(ChildProcess *p, int *exit_code) {
    if (!p->ended) {
        bool over = WaitForSingleObject(p->process, 0) == WAIT_OBJECT_0;       // asked first: then all it wrote is in the pipe
        for (int i = 0; i < 64 && drain(p); i++) {}                            // a bounded share of each frame
        DWORD waiting = 0;
        if (!over || (PeekNamedPipe(p->output, NULL, 0, NULL, &waiting, NULL) && waiting)) return true;
        DWORD code = 1;
        GetExitCodeProcess(p->process, &code);
        end_line(p);
        p->ended = true;
        p->exit_code = (int)code;
    }
    if (exit_code) *exit_code = p->exit_code;
    return false;
}

void ChildProcess_Close(ChildProcess *p) {
    if (!p) return;
    if (!p->ended) {
        if (p->job) TerminateJobObject(p->job, 1); else TerminateProcess(p->process, 1);
        WaitForSingleObject(p->process, 5000);
    }
    CloseHandle(p->output);
    CloseHandle(p->process);
    if (p->job) CloseHandle(p->job);                 // ends whatever it left running
    free(p);
}

#else

static ChildProcess *start(const char *command, const char *program, const char *folder, ChildLineFn line, void *user) {
    int fds[2];
    ChildProcess *p = new_process(line, user);
    if (!p) return NULL;
    if (pipe(fds) != 0) { Log_Error("Could not start %s: no pipe", command ? command : program); free(p); return NULL; }
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);              // other children do not hold on to this one's pipe
    pid_t pid = fork();
    if (pid < 0) { close(fds[0]); close(fds[1]); free(p); Log_Error("Could not start %s", command ? command : program); return NULL; }
    if (pid == 0) {                                  // the child: become the program
#ifdef __linux__
        prctl(PR_SET_PDEATHSIG, SIGTERM);            // the editor may end without closing it
#endif
        setpgid(0, 0);                               // its own group, so Close ends make and cc too
        dup2(fds[1], STDOUT_FILENO);
        dup2(fds[1], STDERR_FILENO);
        close(fds[1]);
        if (folder && chdir(folder) != 0) _exit(127);
        if (command) execl("/bin/sh", "sh", "-c", command, (char *)NULL);
        else execl(program, program, (char *)NULL);
        _exit(127);
    }
    setpgid(pid, pid);                               // here too: Close may come before the child's own
    close(fds[1]);
    fcntl(fds[0], F_SETFL, fcntl(fds[0], F_GETFL) | O_NONBLOCK);
    p->process = pid;
    p->output = fds[0];
    return p;
}

ChildProcess *ChildProcess_Command(const char *command, const char *folder, ChildLineFn line, void *user) { return start(command, NULL, folder, line, user); }
ChildProcess *ChildProcess_Program(const char *program, const char *folder, ChildLineFn line, void *user) { return start(NULL, program, folder, line, user); }

static void drain(ChildProcess *p, int most) {
    char buf[4096];
    ssize_t n;
    while (most-- > 0 && (n = read(p->output, buf, sizeof buf)) > 0) take_output(p, buf, (int)n);
}

bool ChildProcess_Poll(ChildProcess *p, int *exit_code) {
    if (!p->ended) {
        drain(p, 64);                                // a bounded share of each frame
        int status = 0;
        if (waitpid(p->process, &status, WNOHANG) != p->process) return true;
        drain(p, 1 << 20);
        end_line(p);
        p->ended = true;
        p->exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -WTERMSIG(status);
    }
    if (exit_code) *exit_code = p->exit_code;
    return false;
}

void ChildProcess_Close(ChildProcess *p) {
    if (!p) return;
    if (!p->ended) {
        kill(-p->process, SIGTERM);
        for (int i = 0; i < 50 && waitpid(p->process, NULL, WNOHANG) == 0; i++) {
            usleep(10000);
            if (i == 48) { kill(-p->process, SIGKILL); waitpid(p->process, NULL, 0); break; }
        }
    }
    close(p->output);
    free(p);
}

#endif
