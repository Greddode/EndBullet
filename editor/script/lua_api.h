#ifndef EDITOR_LUA_API_H
#define EDITOR_LUA_API_H
// What Lua scripts can call, as the editor's help knows it: read from api.json (the list the
// build makes from the EB_SCRIPT functions and engine/api/*.api, see engine/api/README.md).
// Used by the completion, the signature help and the warnings (lua_ide.h). Stands on cJSON only.
#include <stdbool.h>

typedef enum {
    API_OWNER_GLOBAL,      // names with no table around them: vector3(), world
    API_OWNER_MODULE,      // Physics.raycast
    API_OWNER_CLASS,       // an object's functions and fields: inv:add
    API_OWNER_RECORD,      // a plain table with these fields
    API_OWNER_CONSTANTS,   // Mouse.LEFT
    API_OWNER_HOOKS,       // functions an entity's script may have: update(dt)
    API_OWNER_EVENTS       // names on the Events bus
} LuaApiOwnerKind;

typedef struct { char name[48]; char type[128]; bool optional, variadic; } LuaApiParam;

typedef struct {
    const char *owner;     // "" for a global
    LuaApiOwnerKind owner_kind;
    char name[64];
    bool is_function;      // else a field or a constant
    LuaApiParam *params;
    int  param_count;
    char returns[128];     // "a, b?" as text, "" for none (a field: its type)
    char *doc;             // "" for none
} LuaApiItem;

typedef struct LuaApi LuaApi;

LuaApi *LuaApi_Parse(const char *json);                       // NULL if it is not the list
void    LuaApi_Free(LuaApi *api);
int     LuaApi_Count(const LuaApi *api);
const LuaApiItem *LuaApi_At(const LuaApi *api, int i);
// One item: owner "" for a global, else the module, class or table; NULL if there is none
const LuaApiItem *LuaApi_Find(const LuaApi *api, const char *owner, const char *name);
// What a table name is (Physics, Mouse, Inventory ...); false if it is no table of the API
bool    LuaApi_IsOwner(const LuaApi *api, const char *name, LuaApiOwnerKind *kind);
// "raycast(origin: vector3, max?: number): RayHit?", or the field "name: type"
void    LuaApi_Signature(const LuaApiItem *it, char *out, int size);
// The fewest and the most arguments a call takes (max -1: any number)
void    LuaApi_ArgRange(const LuaApiItem *it, int *min, int *max);
#endif
