// Script languages in libraries of their own (script_language.h): which there are, where their
// libraries are, and loading one when the first of its files is run.
#include "engine/pluginstore.h"
#include "engine/script_language.h"
#include "engine/log.h"
#include "engine/pack.h"
#include "scripting/script_vm.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
    #define LIBRARY_SUFFIX ".dll"
    __declspec(dllimport) void *__stdcall LoadLibraryA(const char *path);       // windows.h and raylib.h do not mix
    __declspec(dllimport) void *__stdcall GetProcAddress(void *library, const char *name);
    static void *lib_open(const char *p)         { return LoadLibraryA(p); }
    static void *lib_sym(void *h, const char *s) { return GetProcAddress(h, s); }
    __declspec(dllimport) int __stdcall FreeLibrary(void *library);
    __declspec(dllimport) int __stdcall GetFileAttributesExA(const char *path, int level, void *data);
    static void lib_close(void *h)               { FreeLibrary(h); }
    static const char *lib_error(void)           { return "LoadLibrary failed"; }
#else
    #include <dlfcn.h>
    #include <sys/stat.h>
    #define LIBRARY_SUFFIX ".so"
    static void *lib_open(const char *p)         { return dlopen(p, RTLD_NOW | RTLD_LOCAL); }
    static void *lib_sym(void *h, const char *s) { return dlsym(h, s); }
    static void lib_close(void *h)               { dlclose(h); }
    static const char *lib_error(void)           { const char *e = dlerror(); return e ? e : "unknown"; }
#endif

int64_t ScriptRuntime_FileTime(const char *path) {
#ifdef _WIN32
    struct { unsigned long attributes, created[2], read[2], written[2], size[2]; } data;             // WIN32_FILE_ATTRIBUTE_DATA
    if (!GetFileAttributesExA(path, 0, &data)) return 0;
    return (int64_t)(((uint64_t)data.written[1] << 32) | data.written[0]);
#else
    struct stat s;
    if (stat(path, &s) != 0) return 0;
  #ifdef __APPLE__
    return (int64_t)s.st_mtimespec.tv_sec * 1000000000 + s.st_mtimespec.tv_nsec;
  #else
    return (int64_t)s.st_mtim.tv_sec * 1000000000 + s.st_mtim.tv_nsec;
  #endif
#endif
}

static const ScriptRuntime runtimes[] = {
    { "js", "JavaScript", ".js;.mjs", false },
    { "py", "Python", ".py", false },
    { "cpp", "C++", ".cpp;.cc;.cxx", true },
    { "rust", "Rust", ".rs", true },
};
enum { RUNTIME_COUNT = (int)(sizeof runtimes / sizeof *runtimes) };
static bool tried[RUNTIME_COUNT];                 // a library that does not work is not loaded again and again

int Script_RuntimeCount(void) { return RUNTIME_COUNT; }
const ScriptRuntime *Script_RuntimeAt(int i) { return i >= 0 && i < RUNTIME_COUNT ? &runtimes[i] : NULL; }

const ScriptRuntime *Script_RuntimeOf(const char *path) {
    for (int i = 0; i < RUNTIME_COUNT; i++) if (IsFileExtension(path, runtimes[i].extensions)) return &runtimes[i];
    return NULL;
}

const char *Script_RuntimeFileName(const ScriptRuntime *runtime) {
    static char name[64];
    snprintf(name, sizeof name, "%s_%s" LIBRARY_SUFFIX, runtime->native ? "ebnative" : "ebscript", runtime->id);
    return name;
}

void Script_RuntimeRescan(void) { memset(tried, 0, sizeof tried); }

const char *Script_RuntimeLibrary(const ScriptRuntime *runtime) {
    static char path[1024];
    // The last two are for programs run from a build tree. A shipped game looks only at home.
    static const char *const places[] = { "", "runtimes/", "../runtimes/", "../../runtimes/" };
    int count = runtime->native ? 1 : Pack_MountedCount() ? 2 : 4;
    for (int i = 0; i < count; i++) {
        snprintf(path, sizeof path, "%s%s%s", GetApplicationDirectory(), places[i], Script_RuntimeFileName(runtime));
        if (FileExists(path)) return path;
    }
    if (!runtime->native && !Pack_MountedCount()) {          // installed from the plugin store (engine/pluginstore.h)
        const char *file = PluginStore_FindFile(strcmp(runtime->id, "js") == 0 ? "javascript" : "python", Script_RuntimeFileName(runtime));
        if (file[0]) { snprintf(path, sizeof path, "%s", file); return path; }
    }
    return "";
}

const char *Script_NativeLibrary(const ScriptRuntime *runtime, const char *project) {
    static char path[1200];
    snprintf(path, sizeof path, "%s%sbuild/native/%s", project, project[0] ? "/" : "", Script_RuntimeFileName(runtime));
    return path;
}

void *ScriptRuntime_OpenLibrary(const char *path) {
    void *handle = lib_open(path);
    if (!handle) Log_Error("Script: cannot load %s: %s", path, lib_error());
    return handle;
}
void *ScriptRuntime_Symbol(void *library, const char *name) { return lib_sym(library, name); }
void  ScriptRuntime_CloseLibrary(void *library) { lib_close(library); }

bool ScriptRuntime_Load(const char *path) {
    const ScriptRuntime *runtime = Script_RuntimeOf(path);
    if (!runtime) return false;
    if (runtime->native) {
        const ScriptLanguage *native = ScriptNative_Language(runtime->id);
        return native && Script_RegisterLanguage(native);
    }
    const char *library = Script_RuntimeLibrary(runtime);
    if (!library[0] || tried[runtime - runtimes]) return false;
    tried[runtime - runtimes] = true;
    void *handle = ScriptRuntime_OpenLibrary(library);        // stays loaded: the language is registered for good
    if (!handle) return false;
    ScriptOpenFn open;
    void *symbol = lib_sym(handle, SCRIPT_OPEN_SYMBOL);
    memcpy(&open, &symbol, sizeof open);                      // (ISO C has no cast from data to function pointers)
    const ScriptLanguage *language = open ? open(Script_Host()) : NULL;
    if (!language) { Log_Error("Script: %s is not a script runtime for this version of the engine", library); return false; }
    return Script_RegisterLanguage(language);
}
