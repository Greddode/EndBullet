#ifndef EB_NATIVE_H
#define EB_NATIVE_H
/* What a library of native scripts (C++, Rust) and the engine agree on.
 *
 * All of a project's scripts in one of these languages are compiled into one library, ebnative_<id>. It does
 * not link to the engine: it is handed EbHost, and exports EbNative_Open, which gives the engine its EbModule.
 * This file needs nothing else of the engine. The types mirror engine/script_language.h, where the meaning of
 * each is written down; scripting/script_native.c checks at compile time that the two are the same.
 *
 * Nothing may be thrown across: a function that fails calls EbHost.set_error and says so in its result. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EB_NATIVE_VERSION 1          /* raised when anything here changes: older libraries are built again */

typedef uint32_t EbEntity;
typedef struct EbVM EbVM;            /* the engine's script machine */

typedef enum { EB_NIL, EB_BOOL, EB_INTEGER, EB_NUMBER, EB_STRING, EB_ENTITY, EB_TABLE, EB_END, EB_OBJECT, EB_FUNCTION, EB_CALLBACK } EbKind;

typedef struct EbValue {
    EbKind kind;
    union {
        bool        boolean;
        int64_t     integer;
        double      number;
        const char *string;
        EbEntity    entity;
        int         slot, object;
        struct { void *function, *state; } callback;
    } as;
    size_t length;
} EbValue;

typedef struct EbHost {
    int   version;                                                      /* of script_language.h */
    void  (*report_error)(EbVM *vm, const char *message);
    void  (*log)(int level, const char *text);
    char *(*read_file)(EbVM *vm, const char *name);
    void  (*free_text)(char *text);
    const char *(*error)(EbVM *vm);
    void  (*set_error)(EbVM *vm, const char *message);
    int   (*mark)(EbVM *vm);
    void  (*reset)(EbVM *vm, int mark);
    bool  (*global)(EbVM *vm, const char *name, EbValue *out);
    int   (*keep)(EbVM *vm, int slot);
    void  (*drop)(EbVM *vm, int object);
    int   (*slot_of)(EbVM *vm, int object);
    const void *(*identity)(EbVM *vm, int slot);
    bool  (*call)(EbVM *vm, int function, const EbValue *values, int value_count, bool live, EbValue *results, int max, int *count);
    bool  (*get)(EbVM *vm, int object, const EbValue *key, EbValue *out);
    bool  (*set)(EbVM *vm, int object, const EbValue *key, const EbValue *values, int value_count);
    int   (*list_length)(EbVM *vm, int slot);
    int   (*length)(EbVM *vm, int slot);
    bool  (*next)(EbVM *vm, int slot, bool live, int *cursor, EbValue *key, EbValue *value);
    bool  (*give)(EbVM *vm, const EbValue *values, int value_count);
    bool  (*add_component)(EbVM *vm, EbEntity entity, const char *type);
    void *views[6];                                                     /* for the other languages */
    int   (*entities)(EbVM *vm, const char *const *types, int type_count, EbEntity **out);
    void  (*free_entities)(EbEntity *entities);
    /* A type of component by name: a number for component(), 0 (an error) if there is none or it is not size bytes */
    uint32_t (*component_type)(EbVM *vm, const char *type, size_t size);
    /* An entity's component itself, NULL if it has none. Good until components are added or removed anywhere. */
    void *(*component)(EbVM *vm, EbEntity entity, uint32_t type);
} EbHost;

enum { EB_CALL_OK, EB_CALL_MISSING, EB_CALL_FAILED };                   /* FAILED: set_error has the message */

/* What an object keeps when the library is built again and its object made anew: values by name */
typedef struct EbState {
    void *context;
    void  (*save)(void *context, const char *name, const void *bytes, size_t size);
    const void *(*load)(void *context, const char *name, size_t *size); /* NULL: there is none */
} EbState;

/* An entity script: one for each file */
typedef struct EbScript {
    const char *file;                                                   /* "assets/scripts/spin.cpp" */
    void *(*create)(EbEntity entity);                                   /* NULL: failed */
    void  (*destroy)(void *self);
    int   (*call)(void *self, const char *function, const EbValue *args, int arg_count);
    bool  (*state)(void *self, const EbState *state, bool saving);
} EbScript;

typedef struct EbModule {
    int  version;                                                       /* EB_NATIVE_VERSION */
    int  (*script_count)(void);
    const EbScript *(*script)(int i);
    void (*attach)(EbVM *vm, void *state);                              /* before anything else is called. state goes with every EB_CALLBACK */
    void (*detach)(EbVM *vm);                                           /* lets go of everything it keeps of the engine's */
    /* A function given to the engine (EB_CALLBACK), see ScriptLanguage */
    void *(*hold)(void *function);
    void  (*release)(void *held);
    bool  (*call_held)(void *held, const EbValue *args, int arg_count);
} EbModule;

typedef const EbModule *(*EbNativeOpenFn)(const EbHost *host);
#define EB_NATIVE_OPEN "EbNative_Open"

#ifdef __cplusplus
}
#endif
#endif
