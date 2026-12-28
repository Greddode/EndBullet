#ifndef EB_JS_H
#define EB_JS_H
// The JavaScript runtime (ebscript_js), on QuickJS-ng. It does not link to the engine: H is the
// table of functions it was given (ScriptHost, engine/script_language.h).
//
//   js.c         the language: its state, limits, modules, entity scripts and errors
//   js_values.c  values between the two, the engine's functions and its live objects
//   js_views.c   components and the world
//   prelude.js   the part written in JavaScript: console, vectors
#include "engine/script_language.h"
#include "quickjs.h"

typedef struct Js Js;
extern const ScriptHost *H;

typedef struct Held { JSValue function; struct Held *prev, *next; } Held;      // a function the engine keeps
typedef struct Live Live;

#define LIVE_BUCKETS     512
#define FUNCTION_CACHE   256
#define COMPONENT_CACHE  64

typedef struct { JSAtom type; ScriptView view; } ComponentEntry;
typedef struct ViewNames { const void *key; int count; JSAtom *names; } ViewNames;  // the parts of a type of component

struct Js {
    ScriptVM       *vm;
    JSRuntime      *rt;
    JSContext      *ctx;
    ScriptVMOptions limits;
    uint64_t        used;                    // of the instruction limit, by the call from outside that is running
    int             depth;                   // calls into JavaScript, nested through the engine

    struct Source   *sources;                // js.c
    int              source_count, source_cap;
    struct Module   *modules;
    int              module_count, module_cap;
    struct Instance *instances;
    int              instance_count, instance_cap, free_from;     // none is free before that one
    struct { JSValue promise, reason; } *rejected;
    int              rejected_count, rejected_cap;

    JSClassID       live_class, function_class, view_class, each_class;
    Held            held;                    // a ring
    Live           *live[LIVE_BUCKETS];      // the objects there are, by the engine's address
    struct { const void *id; int bits; JSValue function; } functions[FUNCTION_CACHE];
    JSValue         array_proto, world;
    JSValue         save, load;              // the prelude's, for saved games
    int             world_object;            // Lua's, kept
    JSAtom          length;
    ViewNames      *view_names;
    int             view_names_count;
    ComponentEntry  components[COMPONENT_CACHE];
};

static inline Js *js_of(JSContext *ctx) { return JS_GetRuntimeOpaque(JS_GetRuntime(ctx)); }

// QuickJS keeps whole numbers from 0 on in the atom itself. True for such a property name.
static inline bool js_atom_index(JSAtom atom, uint32_t *index) {
    *index = atom & ~(1u << 31);
    return atom >> 31;
}

// ---------- js.c ----------

void Js_Enter(Js *js);
void Js_Leave(Js *js);                       // runs what promises left to do, once the outermost call is over
// The pending exception as "file:line: message", which clears it
void Js_TakeError(Js *js, char *out, size_t size);
bool Js_HasPosition(const char *message);    // it starts with "file:line:"

// ---------- js_values.c ----------

// Values on their way to the engine, in a row (ScriptValue), with the text they point to
typedef struct {
    JSContext   *ctx;
    ScriptValue  few[16], *values;
    int          count, cap;
    const char  *few_text[8], **text;
    int          text_count, text_cap;
} Row;
void Row_Begin(Row *row, JSContext *ctx);
bool Row_Add(Row *row, JSValueConst value);                  // false: an exception is pending
bool Row_AddValue(Row *row, ScriptValue value);
void Row_End(Row *row);

JSValue Js_FromHost(Js *js, const ScriptValue *v);           // may be an exception
JSValue Js_ThrowHostError(Js *js);                           // what H->error says
bool    Js_ToEntity(JSContext *ctx, JSValueConst value, Entity *out);
bool    Js_OpenValues(Js *js);                               // classes and the engine's modules, as globals
void    Js_CloseValues(Js *js);
// The engine's global function or object's function as a JavaScript one; self: a kept object it is called on
JSValue Js_NewFunction(Js *js, const ScriptValue *function, const char *module, const char *name, int self);

// ---------- js_views.c ----------

bool       Js_OpenViews(Js *js);
bool       Js_OpenWorld(Js *js);                             // js->world is there, with Lua's functions
void       Js_CloseViews(Js *js);
ScriptView *Js_GetView(Js *js, JSValueConst value);          // NULL if it is not one
JSValue    Js_NewView(Js *js, const ScriptView *view);

#endif
