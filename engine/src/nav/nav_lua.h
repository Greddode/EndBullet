#ifndef ENGINE_NAV_LUA_H
#define ENGINE_NAV_LUA_H
#include "engine/physics.h"
struct ScriptVM;
// The Lua Nav table's functions that need the active mesh and the physics world (find, nearest, walkable,
// bake, load, save, ready). The others (SetTarget, Stop, State) are generated from navmesh.h.
// root: the project folder navmesh files are read from and written to.
void Navigation_OpenLua(struct ScriptVM *vm, PhysicsWorld *physics, const char *root);
#endif
