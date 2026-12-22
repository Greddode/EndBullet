#include "script/native_scripts.h"
#include "script/native_types.h"
#include "app/child_process.h"
#include "app/toolchains.h"
#include "engine/log.h"
#include "engine/savefile.h"
#include "engine/thread.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SOURCES ".cpp;.cc;.cxx"
#define WATCHED ".cpp;.cc;.cxx;.h;.hpp;.hh;.hxx;.inl"
#define SCAN_EVERY 0.75

typedef struct { char file[200], text[400]; } FileError;

static struct {
    char          root[1024];
    NativeState   state;
    int           sources;
    long          changed, built;                            // signatures of the files: as they are, as they were built
    ChildProcess *build;
    int           builds;
    bool          again;                                     // the files changed while a build ran
    double        next_scan;
    FileError     errors[64];
    int           error_count, errors_said;
    char          last[40][300];                             // what was printed last, for a failure that names no file
    int           last_count;
} native;

// ---------- Files ----------

// The project's folder in full and with "/", as CMake writes it
static const char *full_path(const char *root) {
    static char full[1100];
#ifdef _WIN32
    char *real = _fullpath(NULL, root, 0);
#else
    char *real = realpath(root, NULL);
#endif
    snprintf(full, sizeof full, "%s", real ? real : root);
    free(real);
    for (char *c = full; *c; c++) if (*c == '\\') *c = '/';
    return full;
}

static long signature(const char *root, int *sources) {
    char dir[1100];
    long sum = 0;
    *sources = 0;
    snprintf(dir, sizeof dir, "%s/assets", root);
    if (DirectoryExists(dir)) {
        FilePathList files = LoadDirectoryFilesEx(dir, WATCHED, true);
        sum = (long)files.count;
        for (unsigned i = 0; i < files.count; i++) {
            sum = sum * 31 + GetFileModTime(files.paths[i]) + GetFileLength(files.paths[i]);
            if (IsFileExtension(files.paths[i], SOURCES)) ++*sources;
        }
        UnloadDirectoryFiles(files);
    }
    snprintf(dir, sizeof dir, "%s/native/CMakeLists.txt", root);
    return sum * 31 + (FileExists(dir) ? GetFileModTime(dir) : 0);
}

// The folder with endbullet.hpp, "" if it is not installed
static const char *runtime_folder(void) {
    static char dir[1100];
    static const char *const places[] = { "runtimes/cpp", "../runtimes/cpp", "../../runtimes/cpp" };
    for (int i = 0; i < 3; i++) {
        snprintf(dir, sizeof dir, "%s%s", GetApplicationDirectory(), places[i]);
        if (!FileExists(TextFormat("%s/endbullet.hpp", dir))) continue;
        for (char *c = dir; *c; c++) if (*c == '\\') *c = '/';
        return dir;
    }
    return "";
}

static bool write_changed(const char *path, const char *text) {          // left alone when it is the same: it would be built again
    char *now = FileExists(path) ? LoadFileText(path) : NULL;
    bool same = now && strcmp(now, text) == 0;
    if (now) UnloadFileText(now);
    if (same || SaveFileText(path, text)) return true;
    Log_Error("Script: cannot write %s", path);
    return false;
}

static const char project_file[] =
    "# Builds this project's C++ scripts (assets/**/*.cpp) into one library. The editor runs it when a script is\n"
    "# saved. It is yours to change: add include folders and libraries below.\n"
    "cmake_minimum_required(VERSION 3.20)\n"
    "project(native_scripts CXX)\n"
    "include(${CMAKE_CURRENT_LIST_DIR}/../build/native/generated/engine.cmake)      # written by the editor\n"
    "endbullet_scripts()\n"
    "\n"
    "# target_include_directories(ebnative_cpp PRIVATE include)\n"
    "# target_link_libraries(ebnative_cpp PRIVATE some_library)\n";

static bool write_files(const char *root, const char *runtime) {
    char path[1300], text[6000];
    snprintf(path, sizeof path, "%s/build/native/generated", root);
    if (!SaveFile_MakeFolder(path)) { Log_Error("Script: cannot make the folder %s", path); return false; }
    snprintf(path, sizeof path, "%s/endbullet_api.hpp", runtime);
    char *api = LoadFileText(path), *components = api ? NativeTypes_Cpp(api) : NULL;
    if (api) UnloadFileText(api);
    if (!components) { Log_Error("Script: cannot read %s", path); return false; }
    snprintf(path, sizeof path, "%s/build/native/generated/endbullet_components.hpp", root);
    bool ok = write_changed(path, components);
    free(components);
    const char *full = full_path(root);
    snprintf(path, sizeof path, "%s/build/native/generated/engine.cmake", root);
    snprintf(text, sizeof text, "# Written by the editor before each build: do not edit\nset(EB_PROJECT \"%s\")\nset(EB_GENERATED \"%s/build/native/generated\")\ninclude(\"%s/endbullet.cmake\")\n", full, full, runtime);
    ok = write_changed(path, text) && ok;

    snprintf(path, sizeof path, "%s/native/CMakeLists.txt", root);
    if (!FileExists(path)) {
        char folder[1100];
        snprintf(folder, sizeof folder, "%s/native", root);
        ok = SaveFile_MakeFolder(folder) && write_changed(path, project_file) && ok;
        // clangd, which many code editors complete C++ with
        snprintf(path, sizeof path, "%s/.clangd", root);
        if (!FileExists(path)) write_changed(path, "CompileFlags:\n    CompilationDatabase: build/native/cmake\n");
    }
    return ok;
}

// Whether CMake has set the folder up, for the project where it is now
static bool configured(const char *root) {
    char path[1200], home[2200];
    snprintf(path, sizeof path, "%s/build/native/cmake/CMakeCache.txt", root);
    if (!FileExists(path)) return false;
    char *cache = LoadFileText(path);
    snprintf(home, sizeof home, "CMAKE_HOME_DIRECTORY:INTERNAL=%s/native", full_path(root));
    bool ours = cache && strstr(cache, home), whole = cache && strstr(cache, "CMAKE_GENERATOR:INTERNAL=");
    if (cache) UnloadFileText(cache);
    if (!ours) remove(path);                                 // moved: CMake would refuse to go on
    snprintf(path, sizeof path, "%s/build/native/cmake/cmake_install.cmake", root);      // the last file it writes
    return ours && whole && FileExists(path);
}

// ---------- What the compilers say ----------

void NativeScripts_ShortLine(const char *root, const char *line, char *out, size_t size) {
    char text[2048];
    size_t n = 0, length = strlen(root);
    while (length && (root[length - 1] == '/' || root[length - 1] == '\\')) length--;
    // The project's folder goes, wherever it is in the line. In its names all slashes are the same.
    for (const char *p = line; *p && n + 1 < sizeof text;) {
        size_t k = 0;
        while (length && k < length && p[k] && (p[k] == root[k] || ((p[k] == '/' || p[k] == '\\') && (root[k] == '/' || root[k] == '\\')))) k++;
        if (length && k == length && (p[k] == '/' || p[k] == '\\')) {
            p += k + 1;
            while (*p && !strchr(":( '\"", *p) && n + 1 < sizeof text) { text[n++] = *p == '\\' ? '/' : *p; p++; }
        } else text[n++] = *p++;
    }
    text[n] = 0;
    // Visual Studio: file(12,5): error
    char *open = strchr(text, '('), *close = open ? strstr(open, "): ") : NULL;
    bool place = close && open > text && open[1] >= '0' && open[1] <= '9';
    for (char *c = open ? open + 1 : NULL; place && c < close; c++) place = (*c >= '0' && *c <= '9') || *c == ',';
    if (place) {
        *open = ':';
        for (char *c = open + 1; c < close; c++) if (*c == ',') *c = ':';
        memmove(close, close + 1, strlen(close + 1) + 1);
    }
    snprintf(out, size, "%s", text);
}

static void take_line(void *user, const char *line) {
    (void)user;
    char text[1024];
    NativeScripts_ShortLine(full_path(native.root), line, text, sizeof text);
    snprintf(native.last[native.last_count++ % 40], sizeof native.last[0], "%.290s", text);
    bool error = strstr(text, ": error") || strstr(text, "fatal error") || strstr(text, "undefined reference") || strstr(text, "undefined symbol");
    if (!error) {
        if (strstr(text, ": warning")) Log_Warning("%s", text);
        return;
    }
    if (++native.errors_said <= 50) Log_Error("%s", text);
    const char *end = strchr(text, ':');
    if (strncmp(text, "assets/", 7) != 0 || !end || end - text >= (int)sizeof native.errors[0].file || native.error_count == 64) return;
    FileError *e = &native.errors[native.error_count];
    snprintf(e->file, sizeof e->file, "%.*s", (int)(end - text), text);
    if (NativeScripts_FileError(e->file)) return;            // the first one counts
    snprintf(e->text, sizeof e->text, "%.390s", text);
    native.error_count++;
}

const char *NativeScripts_FileError(const char *rel) {
    for (int i = 0; i < native.error_count; i++) if (strcmp(native.errors[i].file, rel) == 0) return native.errors[i].text;
    return NULL;
}

// ---------- Building ----------

static bool tools_there(void) {
    Toolchains_UseInstalled();
    bool cmake = Toolchains_Status(TOOL_CMAKE).found, compiler = Toolchains_Status(TOOL_COMPILER).found;
#ifdef _WIN32
    compiler = true;                                         // Visual Studio is not on PATH: CMake finds it
#endif
    if (cmake && compiler) return true;
    Log_Error("Script: C++ scripts need %s%s%s, which %s not installed. %s%s", cmake ? "" : "CMake", cmake || compiler ? "" : " and ", compiler ? "" : "a C++ compiler",
              cmake || compiler ? "is" : "are", Toolchains_CanDownload() ? "The Project panel can download it" : "Install with: ", Toolchains_CanDownload() ? "" : Toolchains_InstallCommand());
    return false;
}

bool NativeScripts_Build(const char *root, bool again) {
    if (strcmp(native.root, root) != 0) {
        NativeScripts_Stop();
        snprintf(native.root, sizeof native.root, "%s", root);
    }
    long now = signature(root, &native.sources);
    if (!native.sources) { native.state = NATIVE_NONE; return true; }
    if (native.state == NATIVE_BUILDING) { native.again = native.again || again || now != native.built; return true; }
    if (!again && native.state == NATIVE_READY && now == native.built) return true;
    native.changed = native.built = now;
    native.state = NATIVE_FAILED;
    native.error_count = native.errors_said = native.last_count = 0;
    native.again = false;
    const char *runtime = runtime_folder();
    if (!runtime[0]) { Log_Error("Script: the files C++ scripts are built with are missing (runtimes/cpp next to the editor)"); return false; }
    if (!tools_there() || !write_files(root, runtime)) return false;
    char command[2600], build[128];
    snprintf(build, sizeof build, "cmake --build build/native/cmake --config RelWithDebInfo -j %d", Thread_CpuCount());
    snprintf(command, sizeof command, "cmake -S \"%s/native\" -B build/native/cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo && %s", full_path(root), build);
    bool there = configured(root);
#ifdef _WIN32
    there = false;                                       // Visual Studio would see a new file only a build later
#endif
    if (there) snprintf(command, sizeof command, "%s", build);
    native.build = ChildProcess_Command(command, root, take_line, NULL);
    if (!native.build) return false;
    Log_Info("Script: building the C++ scripts");
    native.state = NATIVE_BUILDING;
    return true;
}

static void poll_build(void) {
    int code = 1;
    if (!native.build || ChildProcess_Poll(native.build, &code)) return;
    ChildProcess_Close(native.build);
    native.build = NULL;
    native.builds++;
    native.state = code == 0 ? NATIVE_READY : NATIVE_FAILED;
    if (code == 0) Log_Info("Script: the C++ scripts are built");
    else {
        // No line looked like an error: all of it may help
        int first = native.last_count > 40 ? native.last_count - 40 : 0;
        for (int i = first; i < native.last_count && !native.errors_said; i++) Log_Error("%s", native.last[i % 40]);
        Log_Error("Script: the C++ scripts did not build%s", native.errors_said > 50 ? " (more errors are not shown)" : "");
    }
    if (native.again) NativeScripts_Build(native.root, true);
}

void NativeScripts_Frame(const char *root, bool automatic) {
    if (strcmp(native.root, root) != 0) {
        NativeScripts_Stop();
        snprintf(native.root, sizeof native.root, "%s", root);
        if (root[0]) native.changed = native.built = signature(root, &native.sources);
        native.state = native.sources ? NATIVE_CHANGED : NATIVE_NONE;
    }
    if (!root[0]) return;
    poll_build();
    if (GetTime() < native.next_scan) return;
    native.next_scan = GetTime() + SCAN_EVERY;
    int sources;
    long now = signature(root, &sources);
    if (!sources) { if (native.state != NATIVE_BUILDING) native.state = NATIVE_NONE; native.sources = 0; native.changed = now; return; }
    native.sources = sources;
    if (native.state == NATIVE_NONE) native.state = NATIVE_CHANGED;
    if (now == native.changed) return;
    native.changed = now;
    if (native.state != NATIVE_BUILDING) native.state = NATIVE_CHANGED;
    if (automatic) NativeScripts_Build(root, false);
}

bool NativeScripts_BuildNow(const char *root) {
    if (!NativeScripts_Build(root, false)) return false;
    while (native.state == NATIVE_BUILDING) { poll_build(); if (native.build) WaitTime(0.01); }
    return native.state == NATIVE_READY || native.state == NATIVE_NONE;
}

NativeState NativeScripts_State(void) { return native.state; }
int NativeScripts_Builds(void) { return native.builds; }

void NativeScripts_Stop(void) {
    ChildProcess_Close(native.build);
    int builds = native.builds;
    memset(&native, 0, sizeof native);
    native.builds = builds;
}
