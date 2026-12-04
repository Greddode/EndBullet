// raylib compatibility: files, folders, paths, memory, logging and compression.
// Same behaviour as raylib 6.2 (whose API this implements, see ../README.md), written for
// the EndBullet engine; no window or GPU needed.
#include "rl_internal.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"   // vendored: sinfl's unused helpers
#endif
#define SDEFL_IMPLEMENTATION
#include "sdefl.h"
#define SINFL_IMPLEMENTATION
#include "sinfl.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#define stat _stat
#else
#include <dirent.h>
#include <unistd.h>
#endif

// ---------- Logging and memory ----------

static int log_level = LOG_INFO;
static TraceLogCallback log_callback;

void SetTraceLogLevel(int level) { log_level = level; }
void SetTraceLogCallback(TraceLogCallback cb) { log_callback = cb; }

void TraceLog(int type, const char *text, ...) {
    if (type < log_level) return;
    va_list args;
    va_start(args, text);
    if (log_callback) { log_callback(type, text, args); va_end(args); return; }
    static const char *names[] = { "", "TRACE: ", "DEBUG: ", "INFO: ", "WARNING: ", "ERROR: ", "FATAL: " };
    fputs(type >= 0 && type <= LOG_FATAL ? names[type] : "", stdout);
    vprintf(text, args);
    fputc('\n', stdout);
    va_end(args);
    if (type == LOG_FATAL) exit(EXIT_FAILURE);
}

void *MemAlloc(unsigned int size) { return calloc(size, 1); }
void *MemRealloc(void *ptr, unsigned int size) { return realloc(ptr, size); }
void MemFree(void *ptr) { free(ptr); }

// ---------- Whole files ----------

static LoadFileDataCallback load_data_cb;
static SaveFileDataCallback save_data_cb;
static LoadFileTextCallback load_text_cb;
static SaveFileTextCallback save_text_cb;

void SetLoadFileDataCallback(LoadFileDataCallback cb) { load_data_cb = cb; }
void SetSaveFileDataCallback(SaveFileDataCallback cb) { save_data_cb = cb; }
void SetLoadFileTextCallback(LoadFileTextCallback cb) { load_text_cb = cb; }
void SetSaveFileTextCallback(SaveFileTextCallback cb) { save_text_cb = cb; }

unsigned char *LoadFileData(const char *fileName, int *dataSize) {
    *dataSize = 0;
    if (!fileName) return NULL;
    if (load_data_cb) return load_data_cb(fileName, dataSize);
    FILE *f = fopen(fileName, "rb");
    if (!f) { TRACELOG(LOG_WARNING, "FILEIO: [%s] Failed to open file", fileName); return NULL; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *data = size > 0 ? malloc((size_t)size) : NULL;
    if (data && fread(data, 1, (size_t)size, f) == (size_t)size) *dataSize = (int)size;
    else { free(data); data = NULL; }
    fclose(f);
    return data;
}

void UnloadFileData(unsigned char *data) { free(data); }

bool SaveFileData(const char *fileName, const void *data, int dataSize) {
    if (save_data_cb) return save_data_cb(fileName, (void *)data, dataSize);
    FILE *f = fopen(fileName, "wb");
    if (!f) { TRACELOG(LOG_WARNING, "FILEIO: [%s] Failed to open file", fileName); return false; }
    bool ok = fwrite(data, 1, (size_t)dataSize, f) == (size_t)dataSize;
    return fclose(f) == 0 && ok;
}

char *LoadFileText(const char *fileName) {
    if (!fileName) return NULL;
    if (load_text_cb) return load_text_cb(fileName);
    FILE *f = fopen(fileName, "rb");
    if (!f) { TRACELOG(LOG_WARNING, "FILEIO: [%s] Failed to open text file", fileName); return NULL; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *text = malloc((size_t)(size > 0 ? size : 0) + 1);
    size_t n = text && size > 0 ? fread(text, 1, (size_t)size, f) : 0;
    if (text) text[n] = '\0';
    fclose(f);
    return text;
}

void UnloadFileText(char *text) { free(text); }

bool SaveFileText(const char *fileName, const char *text) {
    if (save_text_cb) return save_text_cb(fileName, text);
    return SaveFileData(fileName, text, (int)strlen(text));
}

// ---------- Paths ----------

bool FileExists(const char *fileName) {
    struct stat st;
    return stat(fileName, &st) == 0;
}

bool DirectoryExists(const char *dirPath) {
    struct stat st;
    return stat(dirPath, &st) == 0 && (st.st_mode & S_IFMT) == S_IFDIR;
}

static bool is_file(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && (st.st_mode & S_IFMT) == S_IFREG;
}

int GetFileLength(const char *fileName) {
    struct stat st;
    return stat(fileName, &st) == 0 ? (int)st.st_size : 0;
}

long GetFileModTime(const char *fileName) {
    struct stat st;
    return stat(fileName, &st) == 0 ? (long)st.st_mtime : 0;
}

const char *GetFileExtension(const char *fileName) {
    const char *dot = strrchr(fileName, '.');
    return (!dot || dot == fileName) ? NULL : dot;
}

// fileName's extension is one of the ';'-separated list (case does not matter; the leading
// '.' is optional)
bool IsFileExtension(const char *fileName, const char *ext) {
    const char *fe = GetFileExtension(fileName);
    if (!fe) return false;
    size_t fl = strlen(fe);
    for (const char *s = ext; *s;) {
        const char *end = strchr(s, ';');
        size_t n = end ? (size_t)(end - s) : strlen(s);
        const char *f = fe;
        size_t m = fl;
        if (n && s[0] != '.') { f++; m--; }
        if (m == n) {
            size_t i = 0;
            while (i < n && tolower_ascii(f[i]) == tolower_ascii(s[i])) i++;
            if (i == n) return true;
        }
        if (!end) break;
        s = end + 1;
    }
    return false;
}

static const char *last_slash(const char *p) {
    const char *a = strrchr(p, '/'), *b = strrchr(p, '\\');
    return a > b ? a : b;
}

const char *GetFileName(const char *filePath) {
    const char *s = last_slash(filePath);
    return s ? s + 1 : filePath;
}

const char *GetFileNameWithoutExt(const char *filePath) {
    static char name[MAX_FILEPATH_LENGTH];
    snprintf(name, sizeof name, "%s", GetFileName(filePath));
    char *dot = strrchr(name, '.');
    if (dot && dot != name) *dot = '\0';
    return name;
}

const char *GetDirectoryPath(const char *filePath) {
    static char dir[MAX_FILEPATH_LENGTH];
    bool relative = filePath[0] && filePath[1] != ':' && filePath[0] != '\\' && filePath[0] != '/';
    const char *s = last_slash(filePath);
    if (!s) { snprintf(dir, sizeof dir, "%s", relative ? "./" : ""); return dir; }
    if (s == filePath) { dir[0] = filePath[0]; dir[1] = '\0'; return dir; }
    snprintf(dir, sizeof dir, "%s%.*s", relative ? "./" : "", (int)(s - filePath), filePath);
    return dir;
}

const char *GetPrevDirectoryPath(const char *dirPath) {
    static char prev[MAX_FILEPATH_LENGTH];
    memset(prev, 0, sizeof prev);
    int last = (int)strlen(dirPath) - 1;
    bool file = is_file(dirPath);
    for (int i = last; i >= 0; i--) {
        if (dirPath[i] != '\\' && dirPath[i] != '/') continue;
        if (i == 0 || (i == 2 && dirPath[1] == ':')) i += 1;
        else if (i == last) continue;
        if (!file) { memcpy(prev, dirPath, (size_t)i < sizeof prev ? (size_t)i : sizeof prev - 1); break; }
        file = false;
    }
    return prev;
}

const char *GetWorkingDirectory(void) {
    static char dir[MAX_FILEPATH_LENGTH];
#ifdef _WIN32
    if (!_getcwd(dir, sizeof dir)) dir[0] = '\0';
#else
    if (!getcwd(dir, sizeof dir)) dir[0] = '\0';
#endif
    return dir;
}

// The program's folder, with a trailing separator
const char *GetApplicationDirectory(void) {
    static char dir[MAX_FILEPATH_LENGTH];
    dir[0] = '\0';
#ifdef _WIN32
    DWORD n = GetModuleFileNameA(NULL, dir, (DWORD)sizeof dir);
    if (n == 0 || n >= sizeof dir) { snprintf(dir, sizeof dir, ".\\"); return dir; }
#else
    ssize_t n = readlink("/proc/self/exe", dir, sizeof dir - 1);
    if (n <= 0) { snprintf(dir, sizeof dir, "./"); return dir; }
    dir[n] = '\0';
#endif
    char *s = (char *)last_slash(dir);
    if (s) s[1] = '\0';
    return dir;
}

int ChangeDirectory(const char *dir) {
#ifdef _WIN32
    int r = _chdir(dir);
#else
    int r = chdir(dir);
#endif
    if (r != 0) TRACELOG(LOG_WARNING, "SYSTEM: Failed to change to directory: %s", dir);
    return r;
}

// Makes the folder and any missing parents; 0 on success
int MakeDirectory(const char *dirPath) {
    if (!dirPath || !dirPath[0]) return -1;
    if (DirectoryExists(dirPath)) return 0;
    char path[MAX_FILEPATH_LENGTH];
    snprintf(path, sizeof path, "%s", dirPath);
    for (char *p = path + 1; *p; p++) {
        if (*p != '/' && *p != '\\') continue;
        char c = *p;
        *p = '\0';
        if (!DirectoryExists(path)) {
#ifdef _WIN32
            _mkdir(path);
#else
            mkdir(path, 0755);
#endif
        }
        *p = c;
    }
#ifdef _WIN32
    if (!DirectoryExists(path)) _mkdir(path);
#else
    if (!DirectoryExists(path)) mkdir(path, 0755);
#endif
    return DirectoryExists(path) ? 0 : -1;
}

// ---------- Folder listings ----------

#define TAG_ALL   "*.*"
#define TAG_FILES "FILES*"
#define TAG_DIRS  "DIRS*"

static void add_path(FilePathList *l, unsigned *cap, const char *path) {
    if (l->count == *cap) {
        unsigned n = *cap ? *cap * 2 : 64;
        char **p = realloc(l->paths, n * sizeof *p);
        if (!p) return;
        l->paths = p;
        *cap = n;
    }
    size_t len = strlen(path) + 1;
    char *s = malloc(len);
    if (!s) return;
    memcpy(s, path, len);
    l->paths[l->count++] = s;
}

static void scan(const char *base, FilePathList *l, unsigned *cap, const char *filter, bool subdirs) {
    char path[MAX_FILEPATH_LENGTH];
#ifdef _WIN32
    char pattern[MAX_FILEPATH_LENGTH];
    snprintf(pattern, sizeof pattern, "%s\\*", base);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) { TRACELOG(LOG_WARNING, "FILEIO: Directory cannot be opened (%s)", base); return; }
    do {
        const char *name = fd.cFileName;
#else
    DIR *d = opendir(base);
    if (!d) { TRACELOG(LOG_WARNING, "FILEIO: Directory cannot be opened (%s)", base); return; }
    for (struct dirent *e; (e = readdir(d));) {
        const char *name = e->d_name;
#endif
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
#ifdef _WIN32
        int n = snprintf(path, sizeof path, "%s\\%s", base, name);
#else
        int n = snprintf(path, sizeof path, "%s/%s", base, name);
#endif
        if (n < 0 || n >= (int)sizeof path) continue;
        if (is_file(path)) {
            if (!filter || strstr(filter, TAG_ALL) || strstr(filter, TAG_FILES) || IsFileExtension(path, filter)) add_path(l, cap, path);
        } else {
            if (filter && (strstr(filter, TAG_DIRS) || strstr(filter, TAG_ALL))) add_path(l, cap, path);
            if (subdirs) scan(path, l, cap, filter, subdirs);
        }
#ifdef _WIN32
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    }
    closedir(d);
#endif
}

FilePathList LoadDirectoryFilesEx(const char *basePath, const char *filter, bool scanSubdirs) {
    FilePathList l = { 0 };
    unsigned cap = 0;
    if (DirectoryExists(basePath)) scan(basePath, &l, &cap, filter, scanSubdirs);
    else TRACELOG(LOG_WARNING, "FILEIO: Directory cannot be opened (%s)", basePath);
    return l;
}

FilePathList LoadDirectoryFiles(const char *dirPath) { return LoadDirectoryFilesEx(dirPath, TAG_ALL, false); }

void UnloadDirectoryFiles(FilePathList files) {
    for (unsigned i = 0; i < files.count; i++) free(files.paths[i]);
    free(files.paths);
}

// ---------- Compression (raw DEFLATE, as raylib writes it) ----------

unsigned char *CompressData(const unsigned char *data, int dataSize, int *compDataSize) {
    struct sdefl *s = calloc(1, sizeof *s);
    int bound = sdefl_bound(dataSize);
    unsigned char *out = calloc((size_t)bound, 1);
    *compDataSize = 0;
    if (s && out) *compDataSize = sdeflate(s, out, data, dataSize, 8);   // compression level 8
    free(s);
    if (!*compDataSize) { free(out); return NULL; }
    return out;
}

unsigned char *DecompressData(const unsigned char *compData, int compDataSize, int *dataSize) {
    // The size is not stored: grow until it fits (raylib allocates a fixed 40 MB)
    int cap = compDataSize * 4 > 1024 ? compDataSize * 4 : 1024;
    for (;;) {
        unsigned char *out = malloc((size_t)cap);
        if (!out) { *dataSize = 0; return NULL; }
        int n = sinflate(out, cap, compData, compDataSize);   // -1: did not fit (sinfl.h, bounds checked)
        if (n >= 0) { *dataSize = n; return out; }
        free(out);
        if (cap > (1 << 28)) { *dataSize = 0; return NULL; }
        cap *= 4;
    }
}
