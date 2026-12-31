#ifndef ENGINE_SCRIPT_LANGUAGE_H
#define ENGINE_SCRIPT_LANGUAGE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/script.h"

// What a scripting language has to provide.
//
// A ScriptVM (script.h) does the work that is the same for every language: it finds the
// entities with a Script component, starts, updates and stops their scripts, reads the files,
// watches them for changes, and keeps the errors. Everything that depends on the language is
// behind the table below. Lua (scripting/script_lua.c) is the first one, and is always there,
// because parts of the engine's script API are written in it.
//
// A file's extension decides its language. An entity script means the same in all of them: a
// file that gives an object with functions called start, update, stop, reload, on_collision
// and so on (the hooks in engine/api/world.api), and an object of its own for each entity that
// has the script, with 'entity' and 'world' set before start.
//
// ERRORS. A language never lets one of its errors out. It reports it with Script_ReportError
// as "file:line: message" and returns false or SCRIPT_CALL_FAILED; the VM then stops that
// entity's script until the file is reloaded.
//
// THREADS. Everything here is called on the main thread.

#define SCRIPT_LANGUAGE_VERSION 3

// A value that goes between a script and the engine.
//
// Text is not copied: it lives as long as the call. The last five kinds are for a language's own
// bindings (ScriptHost below). The engine's script API lives in its Lua state, so its tables,
// functions and objects are Lua's: what the engine gives stands in a slot that is there until
// ScriptHost.reset; one to hold on to is kept with ScriptHost.keep, which gives it a number.
// Values a language gives come in a row, with a table written out as SCRIPT_TABLE, key, value,
// key, value ... SCRIPT_END.
typedef enum {
    SCRIPT_NIL, SCRIPT_BOOL, SCRIPT_INTEGER, SCRIPT_NUMBER, SCRIPT_STRING, SCRIPT_ENTITY,
    SCRIPT_TABLE,                    // from the engine (slot): plain data, meant to be copied
    SCRIPT_END,                      // to the engine: the end of a table
    SCRIPT_OBJECT,                   // something with functions or an identity: a slot, or a kept number
    SCRIPT_FUNCTION,                 // from the engine (slot): a function of the engine or of a Lua script
    SCRIPT_CALLBACK,                 // to the engine: a function of the language (ScriptLanguage.call_function)
} ScriptValueKind;

typedef struct ScriptValue {
    ScriptValueKind kind;
    union {
        bool        boolean;
        int64_t     integer;
        double      number;
        const char *string;          // ends with a 0; length has its size
        Entity      entity;          // ENTITY_NULL reads as nothing (nil, undefined)
        int         slot;            // given by the engine
        int         object;          // given to the engine: from ScriptHost.keep
        struct { void *function, *state; } callback;       // the language's own function, and its state
    } as;
    size_t length;                   // of the string; from the engine also for these two:
} ScriptValue;                       // SCRIPT_OBJECT: 1 if it is more than a table (it has a metatable)
                                     // SCRIPT_FUNCTION: SCRIPT_FROM_ENGINE and SCRIPT_METHOD bits
enum {
    SCRIPT_FROM_ENGINE = 1,          // the engine's own, so what script_api.h says about its name holds
    SCRIPT_METHOD      = 2,          // got from an object's class: called with the object first
};

typedef enum {
    SCRIPT_CALL_OK,
    SCRIPT_CALL_MISSING,             // the script has no function with that name: not an error
    SCRIPT_CALL_FAILED,              // reported
} ScriptCallResult;

typedef void (*ScriptWriteFn)(void *context, const void *bytes, size_t size);

typedef struct ScriptLanguage {
    int         version;             // SCRIPT_LANGUAGE_VERSION
    const char *name;                // "Lua"
    const char *extensions;          // its files, as IsFileExtension takes them: ".lua;.vcode"

    // One for each ScriptVM that runs a file of the language, made when the first one is
    // needed. limits may be NULL. NULL if it cannot start (reported).
    void *(*create)(ScriptVM *vm, const ScriptVMOptions *limits);
    void  (*destroy)(void *state);

    // Runs code that is not an entity's script. name is what errors call it.
    bool  (*run)(void *state, const char *code, const char *name);

    // Runs an entity script's file and keeps what it gives under 'path'. If there is one
    // already, it is replaced in place: instances keep their own values and use the new
    // functions from their next call. On a failure the old one stays.
    bool  (*load_module)(void *state, const char *path, const char *code, const char *name);

    // An entity's own object, falling back to the module loaded for path. Returns a number above 0
    // that stands for it, or 0 (reported).
    int   (*new_instance)(void *state, const char *path, Entity entity);
    void  (*free_instance)(void *state, int instance);
    // Calls instance.function(args...)
    ScriptCallResult (*call)(void *state, int instance, const char *function, const ScriptValue *args, int arg_count);

    // Without a VM and without running anything. "name:line: message" in err on a mistake.
    bool  (*check_syntax)(const char *code, const char *name, char *err, size_t size);
    size_t (*memory_used)(void *state);          // bytes

    // The rest may be NULL.

    // A file changed that scripts import (ScriptHost.read_file), or that is a script itself. Writes
    // the paths of the entity scripts that have to be loaded again because of it, returns how many.
    int   (*affected)(void *state, const char *name, char (*paths)[128], int max);

    // The language's functions, held by the engine (an event handler, a job of the Clock). hold
    // gives what the engine then calls and drops it by (NULL: out of memory). call_function gives
    // its result with ScriptHost.give; on an error it calls ScriptHost.set_error and returns false,
    // which raises the error in the caller.
    void *(*hold_function)(void *state, void *function);
    void  (*drop_function)(void *state, void *held);
    bool  (*call_function)(void *state, void *held, const ScriptValue *args, int arg_count);

    // For languages whose scripts are one library that a build makes, not files that are read
    // (scripting/script_native.c): called instead of loading changed files again. Takes up the
    // library if it is a new one, makes the instances anew and says so with true.
    bool  (*poll)(void *state);

    // Saved games. save writes what these instances hold, all in one piece, as they may share things: every value that is data
    // (entities are numbers and stay the same). What cannot be written (functions) is left out, with a warning if the script
    // has no on_loaded to set it up again. load gives that to new instances of the same scripts, whose start is not called.
    // An entity the piece has but the list has not is left out. False (reported) if nothing could be written or read.
    bool  (*save)(void *state, const int *instances, const Entity *entities, int count, ScriptWriteFn write, void *context);
    bool  (*load)(void *state, const int *instances, const Entity *entities, int count, const void *bytes, size_t size);
} ScriptLanguage;

// Makes a language known to every VM from now on. The table is not copied: keep it. False if
// it was built for another version, or an extension is taken by another language.
bool Script_RegisterLanguage(const ScriptLanguage *language);
int  Script_LanguageCount(void);
const ScriptLanguage *Script_LanguageAt(int i);              // 0 is Lua
const ScriptLanguage *Script_LanguageOf(const char *path);   // by the extension; NULL if there is none

// For languages: logs an error a script made and counts it for the VM. "file:line: message"
void Script_ReportError(ScriptVM *vm, const char *message);

// ---------- Languages in their own library ----------
//
// Every language but Lua is a separate library, ebscript_<id>, in the runtimes folder next to the
// editor. It is loaded when the first of its files is run, and Export ships it only with games
// that have such files. A library does not link to the engine (a shipped game is one program with
// the engine inside), so it is given what it needs as this table of functions. It exports
//
//     const ScriptLanguage *EbScript_Open(const ScriptHost *host);

// A place inside a component: a struct, an array, or a vector or color. It stays valid to hold on
// to; every use looks the component up again, and is an error once the entity lost it.
typedef enum { SCRIPT_VIEW_STRUCT, SCRIPT_VIEW_ARRAY, SCRIPT_VIEW_VALUE } ScriptViewKind;
typedef struct ScriptView {
    ScriptViewKind   kind;
    FieldKind        value_kind;     // of the vector or color, or of the array's elements
    Entity           entity;
    ComponentId      component;
    uint32_t         offset;
    const TypeInfo  *root, *type;    // the component's, the struct's
    const FieldInfo *field;          // the array's
} ScriptView;

// Where a view is, for a saved game: "Light", "Transform.position", "Mover.points.2" (elements count from 0). False: no room.
static inline bool ScriptView_Path(const ScriptView *view, char *out, size_t size) {
    const TypeInfo *type = view->root;
    uint32_t offset = view->offset;
    int n = snprintf(out, size, "%s", type->name);
    while (n >= 0 && (size_t)n < size && !(view->kind == SCRIPT_VIEW_STRUCT && offset == 0 && type == view->type)) {
        const FieldInfo *f = NULL;
        for (int i = 0; i < type->field_count && !f; i++)
            if (offset >= type->fields[i].offset && offset - type->fields[i].offset < type->fields[i].size) f = &type->fields[i];
        if (!f) return false;
        n += snprintf(out + n, size - (size_t)n, ".%s", f->name);
        offset -= f->offset;
        if (f->kind == FIELD_STRUCT) { type = f->type; continue; }
        if (view->kind == SCRIPT_VIEW_VALUE && f->count > 1 && (size_t)n < size) n += snprintf(out + n, size - (size_t)n, ".%u", (unsigned)(offset / (f->size / f->count)));
        break;
    }
    return n >= 0 && (size_t)n < size;
}

typedef struct ScriptHost {
    int version;                     // SCRIPT_LANGUAGE_VERSION

    void  (*report_error)(ScriptVM *vm, const char *message);           // Script_ReportError
    void  (*log)(int level, const char *text);                          // 0 info, 1 warning, 2 error
    // A file of the project for a script that imports it, watched for changes from now on; ends
    // with a 0. NULL if there is none. Free it with free_text.
    char *(*read_file)(ScriptVM *vm, const char *name);
    void  (*free_text)(char *text);

    // Functions that can fail return false (or NULL, 0), and error() then says why.
    const char *(*error)(ScriptVM *vm);
    void  (*set_error)(ScriptVM *vm, const char *message);

    // Slots: mark() before using any, reset(mark) when done with what was given since.
    int   (*mark)(ScriptVM *vm);
    void  (*reset)(ScriptVM *vm, int mark);
    bool  (*global)(ScriptVM *vm, const char *name, ScriptValue *out);
    int   (*keep)(ScriptVM *vm, int slot);                              // a number above 0
    void  (*drop)(ScriptVM *vm, int object);
    int   (*slot_of)(ScriptVM *vm, int object);                         // a kept one, in a slot again
    const void *(*identity)(ScriptVM *vm, int slot);                    // the same for the same object
    // Calls a kept function with a row of values. live: tables it returns are given as objects,
    // so that changes to them count. Fills in up to max results; *count is how many there were.
    bool  (*call)(ScriptVM *vm, int function, const ScriptValue *values, int value_count, bool live,
                  ScriptValue *results, int max, int *count);
    // Fields of a kept object. Tables in it are given as objects. set takes a value written as a row.
    bool  (*get)(ScriptVM *vm, int object, const ScriptValue *key, ScriptValue *out);
    bool  (*set)(ScriptVM *vm, int object, const ScriptValue *key, const ScriptValue *values, int value_count);
    // A table in a slot: how many elements it has when it is a list and nothing else, else -1
    // (0: empty); and what is in it, one pair per call (*cursor starts at 0; false at the end).
    int   (*list_length)(ScriptVM *vm, int slot);
    int   (*length)(ScriptVM *vm, int slot);                            // elements from 1 on, whatever else there is
    bool  (*next)(ScriptVM *vm, int slot, bool live, int *cursor, ScriptValue *key, ScriptValue *value);
    // For call_function: what it returns
    bool  (*give)(ScriptVM *vm, const ScriptValue *values, int value_count);

    // Components. The parts of a view go by number: a struct's fields, an array's elements, a
    // vector's or color's x y z w or r g b a. view_name tells what they are called.
    bool  (*add_component)(ScriptVM *vm, Entity entity, const char *type);
    int   (*view)(ScriptVM *vm, Entity entity, const char *type, ScriptView *out);      // 1, 0: it has none, -1: an error
    bool  (*view_of)(ScriptVM *vm, ScriptView *view, Entity entity);    // a component's view, moved to another entity; false: it has none
    int   (*view_get)(ScriptVM *vm, ScriptView *view, int part, ScriptValue *out, ScriptView *sub);     // 1: out, 2: sub, 0: an error
    bool  (*view_set)(ScriptVM *vm, ScriptView *view, int part, const ScriptValue *value);              // not what is a sub-view: set its parts
    int   (*view_count)(const ScriptView *view);
    const char *(*view_name)(const ScriptView *view, int part);         // NULL for an array
    // The entities that have every type, oldest first. *out is freed with free_entities. -1: an error
    int   (*entities)(ScriptVM *vm, const char *const *types, int type_count, Entity **out);
    void  (*free_entities)(Entity *entities);

    // For compiled scripts, which have the components as structs. component_type: a number for
    // component(), 0 (an error) if there is no such type or its size is another one. component: the
    // entity's own, NULL if it has none; good until components are added or removed.
    uint32_t (*component_type)(ScriptVM *vm, const char *type, size_t size);
    void *(*component)(ScriptVM *vm, Entity entity, uint32_t type);
} ScriptHost;

typedef const ScriptLanguage *(*ScriptOpenFn)(const ScriptHost *host);
#define SCRIPT_OPEN_SYMBOL "EbScript_Open"
const ScriptHost *Script_Host(void);

// The languages there are libraries for, whether loaded or not
//
// native: the scripts are compiled, all of a project's into one library, ebnative_<id>, which is the
// project's own (languages/eb_native.h). The engine has what runs them.
typedef struct ScriptRuntime { const char *id, *name, *extensions; bool native; } ScriptRuntime;     // "js", "JavaScript", ".js;.mjs"
int  Script_RuntimeCount(void);
const ScriptRuntime *Script_RuntimeAt(int i);
const char *Script_RuntimeFileName(const ScriptRuntime *runtime);      // "ebscript_js.dll", "ebnative_cpp.dll"
const ScriptRuntime *Script_RuntimeOf(const char *path);     // by the extension; NULL if Lua runs it or nothing does
// Where its library is ("" if it is not installed): next to the program, in its runtimes folder,
// or, in a build tree, in the runtimes folder of the build. Of a native one: next to a shipped game.
const char *Script_RuntimeLibrary(const ScriptRuntime *runtime);
void        Script_RuntimeRescan(void);      // a runtime that failed to load may be tried again (a plugin was installed)
// Where a project's native scripts are built to: <project>/build/native/ebnative_cpp.dll
const char *Script_NativeLibrary(const ScriptRuntime *runtime, const char *project);

#endif
