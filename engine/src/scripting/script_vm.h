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
    bool   parked;            // its entity is with a parked level (World_IsParked): nothing is called until it is back
    bool   reloaded;          // its file changed meanwhile: it is told on its return
    bool   loaded;            // from a saved game: it is told with on_loaded, not started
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
    Entity          current;                          // whose script runs now (event handlers and timers belong to it), or ENTITY_NULL
};

#define SCRIPT_EXTRA_KEY "eb.saved_extra"             // registry: the extra table, on its way through script_lua.c

extern const ScriptLanguage script_lua;               // script_lua.c

// script_runtime.c: loads and registers the library of the language that runs such files. False if
// there is none, or it is not installed.
bool ScriptRuntime_Load(const char *path);
// Libraries: NULL if it cannot be opened (reported) or has no such symbol
void *ScriptRuntime_OpenLibrary(const char *path);
void *ScriptRuntime_Symbol(void *library, const char *name);
int64_t ScriptRuntime_FileTime(const char *path);             // when it was written, finer than seconds: a small build takes less
void  ScriptRuntime_CloseLibrary(void *library);

// script_native.c: the language of a native runtime (ScriptRuntime.native). NULL if there is none.
const ScriptLanguage *ScriptNative_Language(const char *id);

// The entity's running script (an index into run) that has not failed, or -1
int  ScriptVM_FindRunning(const ScriptVM *vm, Entity entity);
// Reads a file and watches it, for a language's imports. Freed with VirtualFiles_Free.
char *ScriptVM_ReadImport(ScriptVM *vm, const char *name);
// script_host.c: the language's functions are gone, and new ones may be where they were
void ScriptHost_ForgetCallbacks(ScriptVM *vm, const void *state);
// A script's name for messages: its file, not its GUID
const char *ScriptVM_ShownName(const ScriptVM *vm, const char *path);
// Starts a script that had failed, or whose object is gone, from the beginning
void ScriptVM_RestartInstance(ScriptVM *vm, int index);
// A full instruction budget for a call from another language into Lua, unless Lua is waiting for it
void ScriptVM_ResetBudget(ScriptVM *vm);
// The level's entities have been parked: their scripts rest, keeping their objects and with them every variable. They go on
// when the entities are back (Resumed: tells each on_resumed), or are stopped by the next update when those are forgotten.
void ScriptVM_Parked(ScriptVM *vm);
void ScriptVM_Resumed(ScriptVM *vm);
// Saved games. PushSaved pushes a table with everything the scripts of these entities (sorted) hold, and the table 'extra' (a stack
// index; what Lua parts of the engine know about them) with it. LoadSaved makes the scripts of such a table again, once their
// entities are there, and pushes the extra table; nothing is called yet. Loaded calls their on_loaded, and on_resumed too when
// they come from a parked level. holders: a list of the entities whose scripts had functions in the engine (or nil), at a stack index.
void ScriptVM_PushSaved(ScriptVM *vm, const Entity *entities, int count, int extra);
void ScriptVM_LoadSaved(ScriptVM *vm, int saved);
void ScriptVM_Loaded(ScriptVM *vm, int holders, bool resumed);
// script_native.c: an object that was made anew while it could not be called starts again, with the fields it keeps
void ScriptNative_Again(void *state, int instance);
// Calls a function of a running script, marking it failed on an error
ScriptCallResult ScriptVM_CallInstance(ScriptVM *vm, int index, const char *function, const ScriptValue *args, int arg_count);

#endif
