#ifndef ENGINE_SCRIPT_VM_H
#define ENGINE_SCRIPT_VM_H
// The inside of a ScriptVM, for script.c (what every language shares) and script_lua.c.
#include "engine/script_language.h"
#include "engine/terrain.h"
#include "lua.h"

#define SCRIPT_MAX_LANGUAGES 16

// A script file that was run, watched for changes
typedef struct {
    char path[128];
    long mtime;
    int  size;
    bool module;              // an entity script
    bool run;                 // a file run with RunFile
    bool imported;            // read by a script that imports it (ScriptHost.read_file)
    bool loaded;              // a module whose language has a working version of it
} ScriptFile;

// One entity's running script
typedef struct {
    Entity e;
    char   path[128];
    int    language;          // index into ScriptVM.states, once there is an object
    int    object;            // the language's instance; 0 until started
    bool   started, failed;
    char   error[256];        // why it failed
} ScriptInstance;

struct ScriptVM {
    World          *w;
    Terrain        *terrain;
    ComponentId     script_id;
    ScriptVMOptions limits;
    char            base[512];
    int             errors;
    char            last_error[256];
    void           *states[SCRIPT_MAX_LANGUAGES];     // by language; NULL until it is needed
    lua_State      *L;                                // Lua's
    lua_State      *at;                               // the coroutine Lua is in (or L) when it calls another language
    char            host_error[1024];                 // ScriptHost.error
    ScriptFile     *files;
    int             file_count, file_cap;
    ScriptInstance *run;
    int             run_count, run_cap;
};

extern const ScriptLanguage script_lua;               // script_lua.c

// script_runtime.c: loads and registers the library of the language that runs such files. False if
// there is none, or it is not installed.
bool ScriptRuntime_Load(const char *path);

// The entity's running script (an index into run) that has not failed, or -1
int  ScriptVM_FindRunning(const ScriptVM *vm, Entity entity);
// Reads a file and watches it, for a language's imports. Freed with VirtualFiles_Free.
char *ScriptVM_ReadImport(ScriptVM *vm, const char *name);
// A full instruction budget for a call from another language into Lua, unless Lua is waiting for it
void ScriptVM_ResetBudget(ScriptVM *vm);
// Calls a function of a running script, marking it failed on an error
ScriptCallResult ScriptVM_CallInstance(ScriptVM *vm, int index, const char *function, const ScriptValue *args, int arg_count);

#endif
