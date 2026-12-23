#include "engine/app.h"
#include "engine/crash.h"
#include "engine/log.h"
#include "engine/savefile.h"
#include "engine/version.h"
#include <stdarg.h>
#include <stdio.h>
#include "engine/project.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <signal.h>

#ifdef _WIN32
  #define WIN32_LEAN_AND_MEAN
  #include <windows.h>
#else
  #include <unistd.h>
  #include <sys/wait.h>
  #include <sys/utsname.h>
  #if defined(__GLIBC__)
    #include <execinfo.h>
    #define HAVE_BACKTRACE 1
  #endif
#endif

#define PATH_MAX_ 1024

static char program[128] = "EndBullet";
static char folder[PATH_MAX_];
static char report_path[PATH_MAX_ + 64];
static volatile int in_crash;
static bool installed;
static bool script_dialogs, script_dialog_shown;

const char *Crash_Folder(void) { return installed ? folder : NULL; }

// ---------- The message ----------

#ifndef _WIN32
// Runs one dialog program and waits for it; false if it is not there or could not show.
static bool run_dialog(char *const argv[]) {
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        execvp(argv[0], argv);
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return false;
    return WIFEXITED(status) && WEXITSTATUS(status) != 127;
}
#endif

void Crash_ShowError(const char *title, const char *text) {
    fprintf(stderr, "\n%s\n%s\n", title, text);
    fflush(stderr);
    if (getenv("EB_NO_DIALOG") || App_IsHeadless()) return;      // (a server has no one to click)
#ifdef _WIN32
    MessageBoxA(NULL, text, title, MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
#else
    if (!getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY")) return;
    char *zenity[]  = { "zenity", "--error", "--no-markup", "--width=480", "--title", (char *)title, "--text", (char *)text, NULL };
    char *kdialog[] = { "kdialog", "--title", (char *)title, "--error", (char *)text, NULL };
    char *xmessage[] = { "xmessage", "-center", (char *)text, NULL };
    if (run_dialog(zenity) || run_dialog(kdialog) || run_dialog(xmessage)) return;
#endif
}

// ---------- The report ----------

static void write_system(FILE *f) {
#ifdef _WIN32
    fprintf(f, "System:  Windows");
  #if defined(_WIN64)
    fprintf(f, " x64\n");
  #else
    fprintf(f, " x86\n");
  #endif
#else
    struct utsname u;
    if (uname(&u) == 0) fprintf(f, "System:  %s %s %s\n", u.sysname, u.release, u.machine);
#endif
}

// The end of the log file, which says what the program was doing
static void write_log_tail(FILE *f) {
    const char *path = Log_FilePath();
    if (!path) return;
    FILE *in = fopen(path, "rb");
    if (!in) return;
    fseek(in, 0, SEEK_END);
    long size = ftell(in);
    long from = size > 4000 ? size - 4000 : 0;
    fseek(in, from, SEEK_SET);
    char buf[512];
    size_t n;
    fprintf(f, "\nEnd of the log (%s):\n", path);
    if (from > 0) fprintf(f, "...");
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) fwrite(buf, 1, n, f);
    fclose(in);
}

#ifdef _WIN32
static void write_frame(FILE *f, int i, void *addr) {
    HMODULE mod = NULL;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)addr, &mod)) {
        GetModuleFileNameA(mod, name, sizeof name);
        const char *slash = strrchr(name, '\\');
        fprintf(f, "  #%d %s+0x%llx\n", i, slash ? slash + 1 : name, (unsigned long long)((char *)addr - (char *)mod));
    } else {
        fprintf(f, "  #%d %p\n", i, addr);
    }
}
#endif

// Writes the report; 'ex' is the platform's exception record when there is one
static const char *write_report(const char *what, void *ex) {
    if (!installed) return NULL;
    time_t now = time(NULL);
    struct tm tmv;
#ifdef _WIN32
    localtime_s(&tmv, &now);
#else
    localtime_r(&now, &tmv);
#endif
    char stamp[32];
    strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &tmv);
    snprintf(report_path, sizeof report_path, "%s/crash-%s.txt", folder, stamp);
    FILE *f = fopen(report_path, "w");
    if (!f) { report_path[0] = 0; return NULL; }
    char when[40];
    strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &tmv);
    fprintf(f, "%s %s crashed\n\n", program, EB_VERSION_STRING);
    fprintf(f, "Program: %s\nVersion: %s\n", program, EB_VERSION_STRING);
    fprintf(f, "When:    %s\n", when);
    write_system(f);
    fprintf(f, "Problem: %s\n", what);
    fprintf(f, "\nBacktrace:\n");
#ifdef _WIN32
    if (ex) {
        EXCEPTION_POINTERS *ep = ex;
        write_frame(f, 0, ep->ExceptionRecord->ExceptionAddress);
    }
    {
        void *frames[48];
        USHORT n = CaptureStackBackTrace(0, 48, frames, NULL);
        for (USHORT i = 0; i < n; i++) write_frame(f, i + 1, frames[i]);
    }
#elif defined(HAVE_BACKTRACE)
    (void)ex;
    {
        void *frames[48];
        int n = backtrace(frames, 48);
        fflush(f);
        backtrace_symbols_fd(frames, n, fileno(f));
    }
#else
    (void)ex;
    fprintf(f, "  (not available on this system)\n");
#endif
    fflush(f);
    write_log_tail(f);
    fclose(f);
    return report_path;
}

const char *Crash_WriteReport(const char *what) { return write_report(what, NULL); }

static void announce(const char *what, const char *path) {
    char text[4096];
    char title[160];
    snprintf(title, sizeof title, "%s has stopped", program);
    snprintf(text, sizeof text,
             "%s %s hit a problem and has to close.\n\n%s\n\n%s%s\n\n"
             "Please send that file when you report this at github.com/Greddode/EndBullet/issues",
             program, EB_VERSION_STRING, what,
             path ? "A report was saved to:\n" : "No report could be saved in:\n", path ? path : folder);
    Crash_ShowError(title, text);
}

// ---------- Crashes ----------

#ifdef _WIN32
static LONG WINAPI on_exception(EXCEPTION_POINTERS *ep) {
    if (in_crash) return EXCEPTION_CONTINUE_SEARCH;
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (code == EXCEPTION_BREAKPOINT || code == DBG_PRINTEXCEPTION_C || code == 0x406D1388) return EXCEPTION_CONTINUE_SEARCH;
    if (code < 0xC0000000u) return EXCEPTION_CONTINUE_SEARCH;       // not an error (C++ throws, debugger messages)
    in_crash = 1;
    char what[96];
    snprintf(what, sizeof what, "Windows exception 0x%08lX%s", (unsigned long)code,
             code == EXCEPTION_ACCESS_VIOLATION ? " (access violation)" :
             code == EXCEPTION_STACK_OVERFLOW ? " (stack overflow)" :
             code == EXCEPTION_INT_DIVIDE_BY_ZERO ? " (divide by zero)" : "");
    Log_Error("Crash: %s", what);
    announce(what, write_report(what, ep));
    return EXCEPTION_CONTINUE_SEARCH;       // Windows ends the program
}

static void on_signal(int sig) {
    if (in_crash) return;
    in_crash = 1;
    const char *what = sig == SIGABRT ? "abort() was called (a failed check or a fatal error in a library)" : "the program did something it must not";
    announce(what, write_report(what, NULL));
}
#else
static void on_signal(int sig, siginfo_t *si, void *ctx) {
    (void)ctx;
    if (in_crash) return;
    in_crash = 1;
    char what[160];
    const char *name = sig == SIGSEGV ? "Segmentation fault (a bad memory access)" :
                       sig == SIGBUS ? "Bus error (a bad memory access)" :
                       sig == SIGFPE ? "Arithmetic error (divide by zero?)" :
                       sig == SIGILL ? "Illegal instruction" :
                       sig == SIGABRT ? "abort() was called (a failed check or a fatal error in a library)" : "Fatal signal";
    if (sig == SIGSEGV || sig == SIGBUS || sig == SIGFPE || sig == SIGILL) snprintf(what, sizeof what, "%s at address %p", name, si ? si->si_addr : NULL);
    else snprintf(what, sizeof what, "%s", name);
    announce(what, write_report(what, NULL));
    // The handler was reset to the default on entry: returning runs the fault again, or
    // abort() on, and the program ends the way it would have, with its exit status and core.
}

static void install_handlers(void) {
    static char altstack[64 * 1024];              // so a stack overflow can still be reported
    stack_t ss = { .ss_sp = altstack, .ss_size = sizeof altstack };
    sigaltstack(&ss, NULL);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_signal;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    int sigs[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT };
    for (size_t i = 0; i < sizeof sigs / sizeof sigs[0]; i++) sigaction(sigs[i], &sa, NULL);
}
#endif

void Crash_Install(const char *name, const char *dir) {
    snprintf(program, sizeof program, "%s", name && name[0] ? name : "EndBullet");
    if (dir && dir[0]) {
        snprintf(folder, sizeof folder, "%s", dir);
    } else {
        char clean[128];
        int n = 0;
        for (const char *c = program; *c && n < (int)sizeof clean - 1; c++)
            if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '-' || *c == '_') clean[n++] = *c;
        clean[n] = 0;
        if (!n) snprintf(clean, sizeof clean, "EndBulletGame");
#ifdef _WIN32
        const char *base = getenv("APPDATA");
        snprintf(folder, sizeof folder, "%s/%s", base ? base : ".", clean);
#else
        const char *base = getenv("XDG_DATA_HOME");
        if (base && base[0]) snprintf(folder, sizeof folder, "%s/%s", base, clean);
        else snprintf(folder, sizeof folder, "%s/.local/share/%s", getenv("HOME") ? getenv("HOME") : ".", clean);
#endif
    }
    SaveFile_MakeFolder(folder);
    installed = true;
    if (!Log_FilePath()) {
        char path[PATH_MAX_ + 16];
        snprintf(path, sizeof path, "%s/log.txt", folder);
        Log_OpenFile(path);
    }
    Log_Info("%s %s", program, EB_VERSION_STRING);
#ifdef _WIN32
    SetUnhandledExceptionFilter(on_exception);
    signal(SIGABRT, on_signal);
#else
    install_handlers();
#endif
}

void Crash_Fatal(const char *fmt, ...) {
    char msg[768];
    va_list a;
    va_start(a, fmt);
    vsnprintf(msg, sizeof msg, fmt, a);
    va_end(a);
    Log_Error("Fatal: %s", msg);
    announce(msg, write_report(msg, NULL));
    exit(1);
}

// ---------- Lua errors ----------

void Crash_ShowScriptErrors(bool on) { script_dialogs = on; script_dialog_shown = false; }

void Crash_ScriptError(const char *text) {
    if (!script_dialogs || script_dialog_shown || Project_PlayedByEditor()) return;       // (the editor shows them)
    script_dialog_shown = true;
    char msg[1536];
    const char *log = Log_FilePath();
    snprintf(msg, sizeof msg,
             "A script in this game had an error:\n\n%s\n\n%s %s keeps running. Later errors are only written to the log%s%s",
             text, program, EB_VERSION_STRING, log ? ":\n" : ".", log ? log : "");
    Crash_ShowError("Script error", msg);
}
