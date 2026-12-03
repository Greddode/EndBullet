#ifndef ENGINE_SCRIPT_INTERNAL_H
#define ENGINE_SCRIPT_INTERNAL_H
// What the generated Lua glue (build/engine/generated/script_bindings.c) needs from script.c.
#include <raylib.h>
#include "lua.h"
#include "lauxlib.h"
#include "engine/ecs.h"
#include "engine/terrain.h"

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
void Script_PushEntity(lua_State *L, Entity e);             // nil for ENTITY_NULL

// The VM's world and terrain (a Lua error if there is no terrain).
World   *Script_ContextWorld(lua_State *L);
Terrain *Script_ContextTerrain(lua_State *L);

// Adds the functions to global table 'name' (made if missing).
void Script_OpenModule(lua_State *L, const char *name, const luaL_Reg *fns);

// script_world.c: the world object, component views and vec2/vec3/... constructors
void Script_OpenWorld(lua_State *L);

// Generated
void Script_OpenBindings(lua_State *L);
extern const int script_binding_count;

#endif
