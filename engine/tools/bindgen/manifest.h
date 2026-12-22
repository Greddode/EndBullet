#ifndef MANIFEST_H
#define MANIFEST_H
// The script API once it is read, for the files that write it out for a language.
#include "bindgen.h"

typedef enum { GROUP_MODULE, GROUP_CLASS, GROUP_RECORD, GROUP_GLOBAL, GROUP_HOOKS, GROUP_EVENTS } GroupKind;

typedef struct {
    GroupKind    kind;
    char        *name, *doc;                     // name: "" for global, hooks and events
    ApiFunction *functions;
    int          function_count;
    ApiField    *fields;
    int          field_count;
} Group;

typedef struct { char *name, *doc; char **values; int count; bool c_enum; } Constants;

extern Group     *groups;
extern int        group_count;
extern Constants *constants;
extern int        constants_count;

Group *find_group(GroupKind kind, const char *group_name);
bool   in_words(const char *s, const char *const *list);             // list ends with NULL
bool   is_name_start(char c);
bool   gives_object(const ApiFunction *f);                           // its result belongs to the engine
bool   can_end_before(const ApiFunction *f, int i);                  // every parameter from i on can be left out

// The name of a component too: in C++ and Rust, whose components are types, the two become one
bool   Manifest_WithComponent(const char *module);

// A type taken apart. "A | nil" is an optional A.
typedef enum { TYPE_NAME, TYPE_TEXT, TYPE_FUNCTION, TYPE_MAP, TYPE_LIST, TYPE_UNION } TypeKind;
typedef struct ApiType {
    TypeKind        kind;
    char           *name;                        // NAME; TEXT: with its quotes
    struct ApiType *of;                          // MAP, LIST; UNION: the first, and then by next
    struct ApiType *next;
    bool            optional;
} ApiType;
ApiType *parse_type(const char *text);
void     free_type(ApiType *t);
// All its parts are texts: "planar" | "box"
bool     is_texts(const ApiType *t);

#endif
