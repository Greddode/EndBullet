#ifndef ENGINE_MESH_LUA_H
#define ENGINE_MESH_LUA_H
// The Lua Mesh table: editable meshes (engine/editmesh.h) made and changed from scripts, saved
// as .emesh files or shown on entities. See the Lua API reference (Mesh).
//
// models: the cache entities draw from (m:Show refreshes it; may be NULL). root: the folder
// Mesh.Load and m:Save paths are relative to (a project's root).
struct ScriptVM;
struct ModelCache;
void Mesh_OpenLua(struct ScriptVM *vm, struct ModelCache *models, const char *root);
// Forgets the meshes scripts showed on entities (call when the VM is destroyed)
void Mesh_CloseLua(void);
#endif
