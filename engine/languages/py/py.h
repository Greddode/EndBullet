#ifndef EB_PY_H
#define EB_PY_H
// The Python runtime (ebscript_py), on pocketpy. It does not link to the engine: H is the table of
// functions it was given (ScriptHost, engine/script_language.h).
//
//   py.c           the language: its state, limits, entity scripts and errors
//   py_modules.c   files as modules: imports, hot reload, going back when a new version fails
//   py_values.c    values between the two, the engine's functions and its live objects
//   py_vectors.c   Vector2 to Color: values of their own, or a component's in place
//   py_views.c     components and the world
//   py_state.c     saved games
//   prelude.py     the part written in Python: EntityScript, methods of the engine's tables
//
// pocketpy collects garbage only while Python code runs. So a new value may stand in a C variable until
// something is called; what has to last longer is on the interpreter's stack, in one of its objects, or
// marked by mark_all (py.c).
#include "engine/script_language.h"
#include "pocketpy/pocketpy.h"
#include "pocketpy/interpreter/vm.h"
#include "pocketpy/objects/object.h"
#include <setjmp.h>

typedef struct Py Py;
extern const ScriptHost *H;

typedef struct Held { py_TValue function; struct Held *prev, *next; } Held;      // a function the engine keeps
typedef struct Live Live;

// A function of the engine as Python calls it
typedef struct EngineFunction {
    int  function;                           // kept (ScriptHost.keep)
    int  self;                               // kept: what it is called on, or 0
    int  results;                            // how many it is declared to give; 0: not declared
    int  required, variadic;                 // parameters that must be given; which one takes the rest, or -1
    bool object, method, table;              // gives a table of the engine's; wants its object first; an empty result is no list
} EngineFunction;

// A file. Its module stays the same object for good, and is filled again when the file changed.
typedef struct Source {
    char         name[128];                  // "scripts/a.py"
    char         key[136];                   // "scripts.a", what it is imported by
    py_GlobalRef module;                     // NULL until it ran
    bool         loaded, stale, loading;     // stale: the file, or one it imports, changed since
    int         *imports, import_count, import_cap;     // which sources it imports
} Source;

// An entity script: what its instances are made of
typedef struct Module { char path[128]; int source; py_TValue type; py_Type functions; } Module;     // functions: the class made for a file without one, or 0
typedef struct Instance { py_TValue object; int module; bool used; } Instance;

// A call into Python that is running
typedef struct Entry {
    jmp_buf       jump;                      // where a failed allocation goes
    struct Entry *outer;
    VM           *before;
    py_Frame     *frame;
    py_StackRef   sp;
    int           undo;
} Entry;

#define LIVE_BUCKETS    512
#define COMPONENT_CACHE 64

typedef struct { py_Name type; ScriptView view; } ComponentEntry;
typedef struct ViewNames { const void *key; int count; py_Name *names; } ViewNames;       // the parts of a type of component

enum { VECTOR2, VECTOR3, VECTOR4, QUATERNION, COLOR, VECTOR_KINDS };

struct Py {
    ScriptVM       *vm;
    int             index;                   // of its interpreter, 1 to 15
    ScriptVMOptions limits;
    uint64_t        left;                    // of the instruction limit, beyond the interpreter's own count
    int             saved_budget;            // the count when 'full' cut it short
    size_t          memory;
    bool            full, quiet;             // over the memory limit; an error is being put into words, which must not fail
    Entry          *entry;

    Source   *sources;
    int       source_count, source_cap;
    Module   *modules;
    int       module_count, module_cap;
    Instance *instances;
    int       instance_count, instance_cap, free_from;           // none is free before that one
    struct Undo *undo;                       // py_modules.c
    int       undo_count, undo_cap, load_depth;

    char     *line;                          // printed, but not the end of the line yet
    size_t    line_length, line_cap;

    py_Type   entity_script, error, memory_error;                // classes
    py_Type   table, live, function, engine_module;
    py_Type   vectors[VECTOR_KINDS];
    py_Type   component, component_list, each;
    py_TValue world, prelude;
    int       world_object;                  // Lua's, kept

    EngineFunction **functions;              // of the engine's modules, for good
    int       function_count, function_cap;
    Held      held;                          // a ring
    Live     *lives[LIVE_BUCKETS];           // the objects there are, by the engine's address
    ViewNames *view_names;
    int       view_names_count;
    ComponentEntry components[COMPONENT_CACHE];
};

static inline Py *py_of(void) { return py_getvmctx(); }

// ---------- py.c ----------

// Runs body(py, arg) as a call from outside. On an error it writes "file:line: message" to err (if
// there is one) and returns false.
bool Py_Run(Py *py, bool (*body)(Py *, void *), void *arg, char *err, size_t size);
bool Py_Grow(void **list, int count, int *cap, int first, size_t size);
#define GROW(list, count, cap, first) Py_Grow((void **)&(list), count, &(cap), first, sizeof *(list))
bool Py_ThrowHostError(Py *py);                                  // what H->error says. Always false
bool Py_Throw(Py *py, const char *fmt, ...);                     // an EngineError. Always false
void Py_UseClass(Py *py, int module, py_Type type);              // instances of it, those that run too

// ---------- py_modules.c ----------

int  Py_FindSource(Py *py, const char *name, bool add);          // -1: there is none, or no room
bool Py_Execute(Py *py, int source, const char *code);           // runs a file as its module; false: an exception, and all is as before
int  Py_ImportHook(const char *path);
int  Py_Affected(void *state, const char *name, char (*paths)[128], int max);
void Py_Rollback(Py *py, int to);                                // undoes what was loaded since
void Py_MarkUndo(Py *py, void (*mark)(py_Ref, void *), void *ctx);
void Py_CloseModules(Py *py);

// ---------- py_values.c ----------

// Values on their way to the engine, in a row (ScriptValue). Text belongs to the Python objects it
// came from.
typedef struct { ScriptValue few[24], *values; int count, cap; } Row;
void Row_Begin(Row *row);
bool Row_Add(Row *row, py_Ref value);                            // false: an exception is set
bool Row_AddValue(Row *row, ScriptValue value);
void Row_End(Row *row);

void Py_NewText(py_OutRef out, const char *text, size_t length); // bytes if it is not UTF-8
bool Py_FromHost(Py *py, const ScriptValue *v, bool table, py_OutRef out);
bool Py_ToEntity(py_Ref value, Entity *out);
bool Py_OpenValues(Py *py);                                      // types and the engine's modules, as builtins
bool Py_OpenPrelude(Py *py);
void Py_CloseValues(Py *py);

// ---------- py_vectors.c ----------

extern const char *const Py_VectorParts[VECTOR_KINDS];           // "xyz"
bool Py_OpenVectors(Py *py);
void Py_NewVector(Py *py, int kind, const double *values, py_OutRef out);
void Py_NewVectorView(Py *py, const ScriptView *view, py_OutRef out);
bool Py_IsVector(Py *py, py_Ref value);
// The parts a value has: of a vector, a dict, a list or a tuple. *given gets a bit for each. what: for the error
bool Py_ReadParts(Py *py, py_Ref value, int kind, const char *what, double *out, int *given);
int  Py_VectorKind(py_Ref vector);                               // of what Py_IsVector says is one
bool Py_VectorValues(Py *py, py_Ref vector, double *out);

// The view behind a vector that is a component's own; NULL for any other value
const ScriptView *Py_VectorView(Py *py, py_Ref value);

// ---------- py_state.c ----------

void Py_OpenState(Py *py, py_GlobalRef module);                  // the prelude's functions for saved games
bool Py_SaveState(void *state, const int *instances, const Entity *entities, int count, ScriptWriteFn write, void *context);
bool Py_LoadState(void *state, const int *instances, const Entity *entities, int count, const void *bytes, size_t size);

// ---------- py_views.c ----------

bool Py_OpenViews(Py *py);
bool Py_OpenWorld(Py *py);                                       // py->world is there, with Lua's functions
void Py_CloseViews(Py *py);
ScriptView *Py_GetView(Py *py, py_Ref value);                    // NULL if it is no component or list in one
bool Py_ReadPart(Py *py, ScriptView *view, int part, py_OutRef out);

#endif
