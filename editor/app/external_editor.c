#include "app/external_editor.h"
#include "engine/log.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#else
#include <spawn.h>
extern char **environ;
#endif

// External editor (external_editor.h): the command, its arguments, and finding file:line.

static char command[512];

void ExternalEditor_SetCommand(const char *c) { snprintf(command, sizeof command, "%s", c ? c : ""); }
const char *ExternalEditor_Command(void) { return command; }

// Appends s to buf at *n; false when full
static bool put(char *buf, size_t size, size_t *n, const char *s) {
    size_t len = strlen(s);
    if (*n + len + 1 > size) return false;
    memcpy(buf + *n, s, len + 1);
    *n += len;
    return true;
}

int ExternalEditor_Args(const char *cmd, const char *file, int line, char *buf, size_t size, char **argv, int max) {
    char num[16];
    snprintf(num, sizeof num, "%d", line > 0 ? line : 1);
    int argc = 0;
    size_t n = 0;
    bool had_file = false;
    const char *p = cmd ? cmd : "";
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        if (argc >= max - 2) return 0;              // room for the file and the NULL
        if (n >= size) return 0;
        buf[n] = 0;                                  // "" is an empty argument
        argv[argc++] = buf + n;
        bool quoted = false;
        for (; *p && (quoted || (*p != ' ' && *p != '\t')); p++) {
            if (*p == '"') { quoted = !quoted; continue; }
            char one[2] = { *p, 0 };
            const char *s = one;
            if (strncmp(p, "{file}", 6) == 0) { s = file; p += 5; had_file = true; }
            else if (strncmp(p, "{line}", 6) == 0) { s = num; p += 5; }
            if (!put(buf, size, &n, s)) return 0;
        }
        if (n + 1 >= size) return 0;
        n++;                                         // ends the argument (put left a 0)
    }
    if (argc == 0) return 0;
    if (!had_file) {
        argv[argc++] = buf + n;
        if (!put(buf, size, &n, file)) return 0;
    }
    argv[argc] = NULL;
    return argc;
}

static bool spawn(char **argv) {
#ifdef _WIN32
    char quoted[16][600];                            // the CRT joins arguments with spaces
    char *args[17];
    int i = 0;
    for (; argv[i] && i < 16; i++) {
        if (strchr(argv[i], ' ')) { snprintf(quoted[i], sizeof quoted[i], "\"%s\"", argv[i]); args[i] = quoted[i]; }
        else args[i] = argv[i];
    }
    args[i] = NULL;
    return _spawnvp(_P_NOWAIT, args[0], (const char *const *)args) != -1;
#else
    pid_t pid;
    return posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) == 0;
#endif
}

bool ExternalEditor_Open(const char *full, int line) {
    char buf[2048], *argv[16];
    int argc = strcmp(command, "system") == 0 ? 0 : ExternalEditor_Args(command, full, line, buf, sizeof buf, argv, 16);
    if (argc == 0) {                                 // the system's program for the file
        char path[1024];
        snprintf(path, sizeof path, "%s", full);
#ifdef _WIN32
        for (char *c = path; *c; c++) if (*c == '/') *c = '\\';
        char *sys[] = { "explorer", path, NULL };
#elif defined(__APPLE__)
        char *sys[] = { "open", path, NULL };
#else
        char *sys[] = { "xdg-open", path, NULL };
#endif
        if (spawn(sys)) return true;
        Log_Error("Cannot open %s", full);
        return false;
    }
    if (spawn(argv)) return true;
    Log_Error("Cannot start the script editor '%s' (script_editor in editor.cfg)", argv[0]);
    return false;
}

// "path<ext>:line:" in text, from its first place on
static bool find_with(const char *text, const char *ext, char *path, size_t size, int *line, const char **at) {
    size_t n = strlen(ext);
    for (const char *p = strstr(text, ext); p; p = strstr(p + 1, ext)) {
        const char *d = p + n;
        if (*d++ != ':' || !isdigit((unsigned char)*d)) continue;
        int l = 0;
        while (isdigit((unsigned char)*d)) l = l * 10 + (*d++ - '0');
        if (*d != ':') continue;
        const char *s = p;                           // back to the start of the path
        while (s > text && !strchr(" \t\"'([<", s[-1])) s--;
        size_t len = (size_t)(p + n - s);
        if (*s == '@') { s++; len--; }
        if (len == 0 || len >= size) continue;
        memcpy(path, s, len);
        path[len] = 0;
        *line = l;
        *at = p;
        return true;
    }
    return false;
}

bool ExternalEditor_FindLocation(const char *text, char *path, size_t size, int *line) {
    static const char *const exts[] = { ".lua", ".js", ".mjs", ".py", ".cpp", ".cc", ".cxx", ".hpp", ".hh", ".hxx", ".h", ".inl", ".rs" };
    const char *first = NULL;
    for (size_t i = 0; text && i < sizeof exts / sizeof *exts; i++) {
        char found[512];
        int l;
        const char *at;
        if (!find_with(text, exts[i], found, size < sizeof found ? size : sizeof found, &l, &at) || (first && at > first)) continue;
        first = at;
        snprintf(path, size, "%s", found);
        *line = l;
    }
    return first != NULL;
}
