#ifndef EDITOR_LUA_ADDON_H
#define EDITOR_LUA_ADDON_H
// Lua add-ons: an add-on written in Lua instead of C. Its addon.json names a script:
//     { "id": "my_tool", "name": "My Tool", "version": "1.0", "script": "main.lua" }
// The script runs once when the add-on is turned on, in a Lua state of its own with a global
// table `editor` (below). Like every add-on that is not built in, it asks for trust first.
//
// SANDBOX. Open: base (no dofile/loadfile; load takes text only), coroutine, table, string,
// math, utf8 and os.clock/time/date/difftime. Not open: io, package, debug, the rest of os.
// require("name") loads name.lua from the add-on's own folder. editor.read_file/write_file
// reach only the open project's folder (never its addons folder). The state holds at most
// 32 MB, and each call into it runs at most about 20 million instructions.
//
// ERRORS are logged as "<id>: file:line: message". A handler (menu action, panel, event) that
// raises an error is logged and then skipped on later calls until the add-on is turned off
// and on again; the rest of the add-on keeps running.
//
//   editor.log(text [, level])               level 0 info (default), 1 warning, 2 error
//   editor.add_action{ id=, label=, run=fn [, enabled=fn] }    id is prefixed with "<addon id>."
//   editor.add_menu_item(menu, label, action_id)   menu "Tools" or "Create"; action_id as given to add_action
//   editor.add_panel(id, title, fn(ui))      a dock tab; fn runs each frame it is visible
//   editor.on(event, fn)                     "project_opened", "project_closed", "save", "frame" (fn(dt))
//   editor.project_path(rel)                 the full path of a file in the project (nil: no project)
//   editor.read_file(rel), editor.write_file(rel, text), editor.file_exists(rel)
//   editor.list_files(rel_folder)            names in a project folder
//   editor.create_entity(name [, parent, x, y, z])   one undo step; returns the entity id
//   editor.selection()                       a list of entity ids
//   editor.select(id)  editor.mark_dirty()  editor.playing()  editor.has_project()
//
// A panel's ui (drawn in the panel each frame):
//   ui.label(text)  ui.button(text) -> clicked   ui.checkbox(text, on) -> on
//   ui.slider(text, value, min, max) -> value    ui.input(id, text) -> text   ui.separator()
#include "addons/addon_api.h"

typedef struct LuaAddon LuaAddon;
struct lua_State;

// Draws a panel's widgets: pushes the `ui` table for ctx onto L's stack (editor/addons/lua_addon_ui.c)
typedef void (*LuaAddonUIBinder)(struct lua_State *L, struct nk_context *ctx);
void LuaAddon_SetUIBinder(LuaAddonUIBinder fn);

// Creates the Lua state, runs folder/script (a path relative to folder) and lets it register
// what it adds through api. NULL (and why) if the script cannot run; its registrations
// before the error stay with the owner (addons.c drops them).
LuaAddon *LuaAddon_Create(const EditorAPI *api, const char *id, const char *folder, const char *script, char *why, size_t why_size);
void LuaAddon_Destroy(LuaAddon *a);
void LuaAddon_Event(LuaAddon *a, const char *event);       // "project_opened", "project_closed"
void LuaAddon_Frame(LuaAddon *a, float dt);
bool LuaAddon_Save(LuaAddon *a);                           // runs its "save" handlers; false if one failed
// Runs a chunk in the add-on's state (tests and the console); false and why on error
bool LuaAddon_Run(LuaAddon *a, const char *code, char *why, size_t why_size);
#endif
