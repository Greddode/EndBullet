#include "script/native_scripts.h"
#include "script/native_types.h"
#include "app/child_process.h"
#include "app/toolchains.h"
#include "engine/log.h"
#include "engine/savefile.h"
#include "engine/script_language.h"
#include "engine/thread.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WATCHED ".cpp;.cc;.cxx;.h;.hpp;.hh;.hxx;.inl;.rs"
#define SCAN_EVERY 0.75

typedef enum { CPP, RUST, LANGUAGES } Language;
static const struct { const char *name, *folder, *extensions, *has; } languages[LANGUAGES] = {
    [CPP]  = { "C++",  "cpp",  ".cpp;.cc;.cxx", "endbullet.hpp" },
    [RUST] = { "Rust", "rust", ".rs",           "endbullet_api.rs" },
};

typedef struct { char file[200], text[400]; } FileError;

static struct {
    char          root[1024];
    NativeState   state;
    int           sources[LANGUAGES];                       // how many files
    Language      building;
    bool          failed;                                    // one of the languages did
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

static long signature(const char *root, int sources[LANGUAGES]) {
    char dir[1100];
    long sum = 0;
    memset(sources, 0, LANGUAGES * sizeof *sources);
    snprintf(dir, sizeof dir, "%s/assets", root);
    if (DirectoryExists(dir)) {
        FilePathList files = LoadDirectoryFilesEx(dir, WATCHED, true);
        sum = (long)files.count;
        for (unsigned i = 0; i < files.count; i++) {
            sum = sum * 31 + GetFileModTime(files.paths[i]) + GetFileLength(files.paths[i]);
            for (int k = 0; k < LANGUAGES; k++) if (IsFileExtension(files.paths[i], languages[k].extensions)) sources[k]++;
        }
        UnloadDirectoryFiles(files);
    }
    static const char *const own[] = { "CMakeLists.txt", "Cargo.toml" };
    for (int i = 0; i < 2; i++) {
        snprintf(dir, sizeof dir, "%s/native/%s", root, own[i]);
        sum = sum * 31 + (FileExists(dir) ? GetFileModTime(dir) : 0);
    }
    return sum;
}
static bool any(const int sources[LANGUAGES]) { return sources[CPP] || sources[RUST]; }

// The folder with what the language is built with, "" if it is not installed
static const char *runtime_folder(Language language) {
    static char dir[1100];
    static const char *const places[] = { "runtimes", "../runtimes", "../../runtimes" };
    for (int i = 0; i < 3; i++) {
        snprintf(dir, sizeof dir, "%s%s/%s", GetApplicationDirectory(), places[i], languages[language].folder);
        if (!FileExists(TextFormat("%s/%s", dir, languages[language].has))) continue;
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

static const char cmake_file[] =
    "# Builds this project's C++ scripts (assets/**/*.cpp) into one library. The editor runs it when a script is\n"
    "# saved. It is yours to change: add include folders and libraries below.\n"
    "cmake_minimum_required(VERSION 3.20)\n"
    "project(native_scripts CXX)\n"
    "include(${CMAKE_CURRENT_LIST_DIR}/../build/native/generated/engine.cmake)      # written by the editor\n"
    "endbullet_scripts()\n"
    "\n"
    "# target_include_directories(ebnative_cpp PRIVATE include)\n"
    "# target_link_libraries(ebnative_cpp PRIVATE some_library)\n";

static bool write_cpp(const char *root, const char *runtime) {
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
        ok = SaveFile_MakeFolder(folder) && write_changed(path, cmake_file) && ok;
        // clangd, which many code editors complete C++ with
        snprintf(path, sizeof path, "%s/.clangd", root);
        if (!FileExists(path)) write_changed(path, "CompileFlags:\n    CompilationDatabase: build/native/cmake\n");
    }
    return ok;
}

static const char cargo_file[] =
    "# Builds this project's Rust scripts (assets/**/*.rs) into one library. The editor runs it when a script is\n"
    "# saved. It is yours to change: add crates under [dependencies].\n"
    "[package]\n"
    "name = \"scripts\"\n"
    "version = \"0.1.0\"\n"
    "edition = \"2021\"\n"
    "\n"
    "[lib]\n"
    "name = \"ebnative_rust\"\n"
    "crate-type = [\"cdylib\"]\n"
    "path = \"../build/native/generated/scripts.rs\"           # written by the editor: a mod for each file\n"
    "\n"
    "[dependencies]\n"
    "endbullet = { path = \"../build/native/generated/endbullet\" }\n"
    "\n"
    "[profile.release]\n"
    "incremental = true\n"
    "strip = true\n"
    "\n"
    "[workspace]\n";

typedef struct { char *text; size_t n; } Growing;
static void append(Growing *g, const char *s) {
    size_t n = strlen(s);
    char *more = realloc(g->text, g->n + n + 1);
    if (!more) return;
    memcpy(more + g->n, s, n + 1);
    g->text = more;
    g->n += n;
}

static int by_path(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

// In a Rust text a \ would start an escape
static void append_path(Growing *out, const char *path) {
    char text[1300];
    snprintf(text, sizeof text, "%s", path);
    for (char *c = text; *c; c++) if (*c == '\\') *c = '/';
    append(out, text);
}

// A mod for each .rs file, in one for each folder: assets/scripts/spin.rs is crate::scripts::spin
static bool write_mods(Growing *out, const char *folder, int depth) {
    if (depth > 12) return false;
    FilePathList list = LoadDirectoryFiles(folder);
    if (list.count) qsort(list.paths, list.count, sizeof *list.paths, by_path);
    Growing taken = { 0 };
    append(&taken, " ");
    bool found = false;
    for (int folders = 0; folders < 2; folders++) {
        for (unsigned i = 0; i < list.count; i++) {
            const char *path = list.paths[i];
            if (GetFileName(path)[0] == '.' || DirectoryExists(path) != (bool)folders || (!folders && !IsFileExtension(path, ".rs"))) continue;
            Growing inner = { 0 };
            if (folders && !write_mods(&inner, path, depth + 1)) { free(inner.text); continue; }
            char name[160], find[170];
            NativeTypes_RustName(folders ? GetFileName(path) : GetFileNameWithoutExt(path), name, sizeof name - 8);
            for (;;) {
                snprintf(find, sizeof find, " %s ", name);
                if (!strstr(taken.text, find) || strlen(name) > sizeof name - 2) break;
                strcat(name, "_");
            }
            append(&taken, find + 1);
            if (folders) { append(out, "pub mod "); append(out, name); append(out, " {\n"); append(out, inner.text); append(out, "}\n"); }
            else { append(out, "#[path = \""); append_path(out, path); append(out, "\"]\npub mod "); append(out, name); append(out, ";\n"); }
            free(inner.text);
            found = true;
        }
    }
    free(taken.text);
    UnloadDirectoryFiles(list);
    return found;
}

static bool write_rust(const char *root, const char *runtime) {
    char path[1300], folder[1100];
    snprintf(folder, sizeof folder, "%s/build/native/generated/endbullet/src", root);
    if (!SaveFile_MakeFolder(folder)) { Log_Error("Script: cannot make the folder %s", folder); return false; }
    bool ok = true;
    // The engine's crate goes with the project: its components are a part of it
    FilePathList files = LoadDirectoryFilesEx(runtime, ".rs", false);
    for (unsigned i = 0; i < files.count; i++) {
        char *text = LoadFileText(files.paths[i]);
        snprintf(path, sizeof path, "%s/%s", folder, GetFileName(files.paths[i]));
        ok = text && write_changed(path, text) && ok;
        if (text && strcmp(GetFileName(path), languages[RUST].has) == 0) {
            char *components = NativeTypes_Rust(text);
            snprintf(path, sizeof path, "%s/endbullet_components.rs", folder);
            ok = components && write_changed(path, components) && ok;
            free(components);
        }
        if (text) UnloadFileText(text);
    }
    UnloadDirectoryFiles(files);
    snprintf(path, sizeof path, "%s/build/native/generated/endbullet/Cargo.toml", root);
    ok = write_changed(path, "[package]\nname = \"endbullet\"\nversion = \"0.0.0\"\nedition = \"2021\"\n") && ok;

    Growing mods = { 0 };
    char assets[1200];
    snprintf(assets, sizeof assets, "%s/assets", full_path(root));
    append(&mods, "// Written by the editor before each build: do not edit\n#![allow(dead_code, unused_variables, non_snake_case)]\nendbullet::module!(\"");
    append(&mods, full_path(root));
    append(&mods, "\");\n");
    write_mods(&mods, assets, 0);
    snprintf(path, sizeof path, "%s/build/native/generated/scripts.rs", root);
    ok = mods.text && write_changed(path, mods.text) && ok;
    free(mods.text);

    snprintf(path, sizeof path, "%s/native/Cargo.toml", root);
    if (FileExists(path)) return ok;
    snprintf(folder, sizeof folder, "%s/native", root);
    return SaveFile_MakeFolder(folder) && write_changed(path, cargo_file) && ok;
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

static bool tools_there(Language language) {
    Toolchains_UseInstalled();
    if (language == RUST) {
        if (Toolchains_Status(TOOL_RUST).found) return true;
        Log_Error("Script: Rust scripts need Rust (cargo), which is not installed. %s%s", Toolchains_CanDownload() ? "Edit > Settings > Build tools can download it" : "Install with: ",
                  Toolchains_CanDownload() ? "" : Toolchains_InstallCommand());
        return false;
    }
    bool cmake = Toolchains_Status(TOOL_CMAKE).found, compiler = Toolchains_Status(TOOL_COMPILER).found;
#ifdef _WIN32
    compiler = true;                                         // Visual Studio is not on PATH: CMake finds it
#endif
    if (cmake && compiler) return true;
    Log_Error("Script: C++ scripts need %s%s%s, which %s not installed. %s%s", cmake ? "" : "CMake", cmake || compiler ? "" : " and ", compiler ? "" : "a C++ compiler",
              cmake || compiler ? "is" : "are", Toolchains_CanDownload() ? "Edit > Settings > Build tools can download it" : "Install with: ", Toolchains_CanDownload() ? "" : Toolchains_InstallCommand());
    return false;
}

static bool start(Language language) {
    const char *root = native.root, *runtime = runtime_folder(language);
    if (!runtime[0]) { Log_Error("Script: the files %s scripts are built with are missing (runtimes/%s next to the editor)", languages[language].name, languages[language].folder); return false; }
    if (!tools_there(language) || !(language == RUST ? write_rust : write_cpp)(root, runtime)) return false;
    char command[2600], build[128];
    if (language == RUST) snprintf(command, sizeof command, "cargo build --release --manifest-path native/Cargo.toml --target-dir build/native/cargo --message-format short");
    else {
        snprintf(build, sizeof build, "cmake --build build/native/cmake --config RelWithDebInfo -j %d", Thread_CpuCount());
        snprintf(command, sizeof command, "cmake -S \"%s/native\" -B build/native/cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo && %s", full_path(root), build);
        bool there = configured(root);
#ifdef _WIN32
        there = false;                                   // Visual Studio would see a new file only a build later
#endif
        if (there) snprintf(command, sizeof command, "%s", build);
    }
    native.build = ChildProcess_Command(command, root, take_line, NULL);
    if (!native.build) return false;
    native.building = language;
    native.state = NATIVE_BUILDING;
    Log_Info("Script: building the %s scripts", languages[language].name);
    return true;
}

// The next language from that one on; without one the build is over
static void start_from(int language) {
    for (; language < LANGUAGES; language++) {
        if (!native.sources[language]) continue;
        native.last_count = native.errors_said = 0;
        if (start((Language)language)) return;
        native.failed = true;
    }
    native.builds++;
    native.state = native.failed ? NATIVE_FAILED : NATIVE_READY;
}

// Cargo leaves the library in a folder and under a name of its own. In place only when it is whole.
static bool place_rust_library(void) {
#if defined(_WIN32)
    static const char *const before = "", *const extension = ".dll";
#elif defined(__APPLE__)
    static const char *const before = "lib", *const extension = ".dylib";
#else
    static const char *const before = "lib", *const extension = ".so";
#endif
    char from[1300], to[1300], half[1310];
    snprintf(from, sizeof from, "%s/build/native/cargo/release/%sebnative_rust%s", native.root, before, extension);
    snprintf(to, sizeof to, "%s/build/native/%s", native.root, Script_RuntimeFileName(Script_RuntimeOf("a.rs")));
    snprintf(half, sizeof half, "%s.new", to);
    if (FileExists(to) && GetFileModTime(to) > GetFileModTime(from) && GetFileLength(to) == GetFileLength(from)) return true;
    int size = 0;
    unsigned char *bytes = LoadFileData(from, &size);
    bool ok = bytes && SaveFileData(half, bytes, size);
    if (bytes) UnloadFileData(bytes);
#ifdef _WIN32
    if (ok) remove(to);
#endif
    if (ok && rename(half, to) == 0) return true;
    Log_Error("Script: cannot write %s", to);
    return false;
}

bool NativeScripts_Build(const char *root, bool again) {
    if (strcmp(native.root, root) != 0) {
        NativeScripts_Stop();
        snprintf(native.root, sizeof native.root, "%s", root);
    }
    long now = signature(root, native.sources);
    if (!any(native.sources)) { native.state = NATIVE_NONE; return true; }
    if (native.state == NATIVE_BUILDING) { native.again = native.again || again || now != native.built; return true; }
    if (!again && native.state == NATIVE_READY && now == native.built) return true;
    native.changed = native.built = now;
    native.state = NATIVE_FAILED;
    native.error_count = 0;
    native.again = native.failed = false;
    start_from(0);
    return native.state != NATIVE_FAILED;
}

static void poll_build(void) {
    int code = 1;
    if (!native.build || ChildProcess_Poll(native.build, &code)) return;
    ChildProcess_Close(native.build);
    native.build = NULL;
    const char *name = languages[native.building].name;
    if (code == 0 && native.building == RUST && !place_rust_library()) code = 1;
    if (code == 0) Log_Info("Script: the %s scripts are built", name);
    else {
        native.failed = true;
        // No line looked like an error: all of it may help
        int first = native.last_count > 40 ? native.last_count - 40 : 0;
        for (int i = first; i < native.last_count && !native.errors_said; i++) Log_Error("%s", native.last[i % 40]);
        Log_Error("Script: the %s scripts did not build%s", name, native.errors_said > 50 ? " (more errors are not shown)" : "");
    }
    start_from(native.building + 1);
    if (native.state == NATIVE_BUILDING) return;
    if (native.again) NativeScripts_Build(native.root, true);
}

void NativeScripts_Frame(const char *root, bool automatic) {
    if (strcmp(native.root, root) != 0) {
        NativeScripts_Stop();
        snprintf(native.root, sizeof native.root, "%s", root);
        if (root[0]) native.changed = native.built = signature(root, native.sources);
        native.state = any(native.sources) ? NATIVE_CHANGED : NATIVE_NONE;
    }
    if (!root[0]) return;
    poll_build();
    if (GetTime() < native.next_scan) return;
    native.next_scan = GetTime() + SCAN_EVERY;
    int sources[LANGUAGES];
    long now = signature(root, sources);
    if (native.state != NATIVE_BUILDING) memcpy(native.sources, sources, sizeof sources);
    if (!any(sources)) { if (native.state != NATIVE_BUILDING) native.state = NATIVE_NONE; native.changed = now; return; }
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
