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

// In a saved game. The mesh at idx as text (cJSON_free it) and its number; NULL if it is not one. PushText makes it again.
struct lua_State;
char *Mesh_ToText(struct lua_State *L, int idx, int *id);
void  Mesh_PushText(struct lua_State *L, const char *text, int id);
// The meshes that are shown on entities, as a table, and in place of those shown now
void  Mesh_PushShown(struct lua_State *L);
void  Mesh_TakeShown(struct lua_State *L, int idx);
#endif
