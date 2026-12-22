// Script languages in libraries of their own (script_language.h): which there are, where their
// libraries are, and loading one when the first of its files is run.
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
    static const char *lib_error(void)           { return "LoadLibrary failed"; }
#else
    #include <dlfcn.h>
    #define LIBRARY_SUFFIX ".so"
    static void *lib_open(const char *p)         { return dlopen(p, RTLD_NOW | RTLD_LOCAL); }
    static void *lib_sym(void *h, const char *s) { return dlsym(h, s); }
    static const char *lib_error(void)           { const char *e = dlerror(); return e ? e : "unknown"; }
#endif

static const ScriptRuntime runtimes[] = {
    { "js", "JavaScript", ".js;.mjs" },
    { "py", "Python", ".py" },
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
    snprintf(name, sizeof name, "ebscript_%s" LIBRARY_SUFFIX, runtime->id);
    return name;
}

const char *Script_RuntimeLibrary(const ScriptRuntime *runtime) {
    static char path[1024];
    // The last two are for programs run from a build tree. A shipped game looks only at home.
    static const char *const places[] = { "", "runtimes/", "../runtimes/", "../../runtimes/" };
    int count = Pack_MountedCount() ? 2 : 4;
    for (int i = 0; i < count; i++) {
        snprintf(path, sizeof path, "%s%s%s", GetApplicationDirectory(), places[i], Script_RuntimeFileName(runtime));
        if (FileExists(path)) return path;
    }
    return "";
}

bool ScriptRuntime_Load(const char *path) {
    const ScriptRuntime *runtime = Script_RuntimeOf(path);
    if (!runtime) return false;
    const char *library = Script_RuntimeLibrary(runtime);
    if (!library[0] || tried[runtime - runtimes]) return false;
    tried[runtime - runtimes] = true;
    void *handle = lib_open(library);                         // stays loaded: the language is registered for good
    if (!handle) { Log_Error("Script: cannot load %s: %s", library, lib_error()); return false; }
    ScriptOpenFn open;
    void *symbol = lib_sym(handle, SCRIPT_OPEN_SYMBOL);
    memcpy(&open, &symbol, sizeof open);                      // (ISO C has no cast from data to function pointers)
    const ScriptLanguage *language = open ? open(Script_Host()) : NULL;
    if (!language) { Log_Error("Script: %s is not a script runtime for this version of the engine", library); return false; }
    return Script_RegisterLanguage(language);
}
