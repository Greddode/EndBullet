#include "core/path_util.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define getcwd _getcwd
#else
#include <unistd.h>
#endif

static int fold(int c) {
#ifdef _WIN32
    return tolower((unsigned char)c);
#else
    return (unsigned char)c;
#endif
}

int Path_CompareN(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        int x = fold(a[i]), y = fold(b[i]);
        if (x != y) return x < y ? -1 : 1;
        if (!x) return 0;
    }
    return 0;
}

int Path_Compare(const char *a, const char *b) { return Path_CompareN(a, b, (size_t)-1); }

static bool is_drive(const char *s) {
    return isalpha((unsigned char)s[0]) && s[1] == ':';
}

bool Path_Normalize(const char *in, char *out, size_t cap) {
    if (!in || cap < 4) return false;
    char buf[PATH_UTIL_MAX * 2];
    bool absolute = in[0] == '/' || in[0] == '\\' || is_drive(in);
    if (absolute) {
        if (snprintf(buf, sizeof buf, "%s", in) >= (int)sizeof buf) return false;
    } else {
        char cwd[PATH_UTIL_MAX];
        if (!getcwd(cwd, sizeof cwd)) return false;
        if (snprintf(buf, sizeof buf, "%s/%s", cwd, in) >= (int)sizeof buf) return false;
    }
    for (char *p = buf; *p; p++) if (*p == '\\') *p = '/';

    // The beginning that is not a folder name
    size_t len = 0;
    const char *s = buf;
    if (is_drive(s)) {
        out[len++] = s[0];
        out[len++] = ':';
        out[len++] = '/';
        s += 2;
    } else if (s[0] == '/' && s[1] == '/' && s[2] != '/') {
        out[len++] = '/';
        out[len++] = '/';
        s += 2;
    } else {
        out[len++] = '/';
    }
    size_t root = len;

    while (*s) {
        while (*s == '/') s++;
        if (!*s) break;
        const char *e = strchr(s, '/');
        size_t n = e ? (size_t)(e - s) : strlen(s);
        if (n == 1 && s[0] == '.') {
            // nothing
        } else if (n == 2 && s[0] == '.' && s[1] == '.') {
            if (len > root) {                                  // drop the last part
                while (len > root && out[len - 1] != '/') len--;
                if (len > root) len--;                         // and its slash
            }
        } else {
            if (len > root) { if (len + 1 >= cap) return false; out[len++] = '/'; }
            if (len + n >= cap) return false;
            memcpy(out + len, s, n);
            len += n;
        }
        s += n;
    }
    out[len] = '\0';
    return true;
}

bool Path_PackName(const char *in, char *out, size_t cap) {
    if (!in || !cap) return false;
    if (in[0] == '/' || in[0] == '\\' || is_drive(in)) return false;
    size_t len = 0;
    const char *s = in;
    while (*s) {
        while (*s == '/' || *s == '\\') s++;
        if (!*s) break;
        size_t n = strcspn(s, "/\\");
        if (n == 1 && s[0] == '.') { s += n; continue; }
        if (n == 2 && s[0] == '.' && s[1] == '.') return false;
        for (size_t i = 0; i < n; i++)
            if ((unsigned char)s[i] < 32 || s[i] == ':') return false;
        if (len) { if (len + 1 >= cap) return false; out[len++] = '/'; }
        if (len + n >= cap) return false;
        memcpy(out + len, s, n);
        len += n;
        s += n;
    }
    out[len] = '\0';
    return len > 0;
}

const char *Path_Under(const char *full, const char *dir) {
    size_t n = strlen(dir);
    if (Path_CompareN(full, dir, n) != 0) return NULL;
    if (n && dir[n - 1] == '/') return full + n;               // a root: "/", "C:/"
    if (full[n] == '\0') return full + n;
    if (full[n] == '/') return full + n + 1;
    return NULL;
}

void Path_Parent(const char *path, char *out, size_t cap) {
    const char *a = strrchr(path, '/'), *b = strrchr(path, '\\');
    const char *slash = a > b ? a : b;
    if (!slash) { snprintf(out, cap, "."); return; }
    size_t n = (size_t)(slash - path);
    if (n == 0) n = 1;                                         // "/file" -> "/"
    if (n >= cap) n = cap - 1;
    memcpy(out, path, n);
    out[n] = '\0';
}
