#ifndef ENGINE_SCRIPT_INTERNAL_H
#define ENGINE_SCRIPT_INTERNAL_H
// What the generated Lua glue (build/engine/generated/script_bindings.c) needs from script.c.
#include <raylib.h>
#include "lua.h"
#include "lauxlib.h"
#include "engine/ecs.h"
#include "engine/terrain.h"
#include "engine/script.h"
#include "engine/script_language.h"

// Conversions between Lua values and C values. Check* raise a Lua error on a bad value.
// Vectors are tables (or views) with x, y, z, w; colors with r, g, b, a; a ray has
// position and direction. Arrays {1, 2, 3} are accepted too.
Vector2    Script_CheckVector2(lua_State *L, int idx);
Vector3    Script_CheckVector3(lua_State *L, int idx);
Vector4    Script_CheckVector4(lua_State *L, int idx);
Quaternion Script_CheckQuaternion(lua_State *L, int idx);
Color      Script_CheckColor(lua_State *L, int idx);
Ray        Script_CheckRay(lua_State *L, int idx);
Entity     Script_CheckEntity(lua_State *L, int idx);       // integer, or nil for none

void Script_PushVector2(lua_State *L, Vector2 v);
void Script_PushVector3(lua_State *L, Vector3 v);
void Script_PushVector4(lua_State *L, Vector4 v);
void Script_PushQuaternion(lua_State *L, Quaternion q);
void Script_PushColor(lua_State *L, Color c);
void Script_PushRay(lua_State *L, Ray r);
void Script_PushEntity(lua_State *L, Entity entity);             // nil for ENTITY_NULL

// The VM's world and terrain (a Lua error if there is no terrain).
World   *Script_ContextWorld(lua_State *L);
Terrain *Script_ContextTerrain(lua_State *L);

// Adds the functions to global table 'name' (made if missing).
void Script_OpenModule(lua_State *L, const char *name, const luaL_Reg *fns);

// script_world.c: the world object, component views and vector2/vector3/... constructors
void Script_OpenWorld(lua_State *L);

// A component view for a saved game: its entity and where in it it is (ScriptView_Path). False if the value is no view. PushViewAt
// pushes it again, or nil if the entity has no such component.
bool Script_ViewPath(lua_State *L, int idx, Entity *entity, char *out, size_t size);
void Script_PushViewAt(lua_State *L, Entity entity, const char *path);

// script_state.c: what these instances of Lua scripts (registry references) hold, and one more table on the stack's top (or nil),
// for a saved game (ScriptLanguage.save). Load gives it back to new instances and pushes that table. Both keep the stack else.
bool ScriptState_Save(lua_State *L, const int *instances, const Entity *entities, int count, ScriptWriteFn write, void *context);
bool ScriptState_Load(lua_State *L, const int *instances, const Entity *entities, int count, const void *bytes, size_t size);

// Calls method(self, ...) on e's running script with the nargs values on top of the stack
// (popped either way). False if it has no running script or no such method, or the call
// failed (logged; the script stops, as for its own functions).
struct ScriptVM;
bool Script_CallMethodN(struct ScriptVM *vm, Entity entity, const char *method, int nargs);
// lua_pcall with the VM's instruction budget; an error is logged and popped (false)
bool Script_PCall(struct ScriptVM *vm, int nargs, int nresults);

// Generated
void Script_OpenBindings(lua_State *L);
extern const int script_binding_count;
extern const ScriptFunction script_functions[];   // ends with an all-zero entry

#endif
