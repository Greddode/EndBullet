#ifndef ENGINE_SAVE_LUA_H
#define ENGINE_SAVE_LUA_H
#include <stdbool.h>
#include <stdint.h>
#include "scripting/script_internal.h"

// The Lua Save table (see game_runtime.h). Slots are files "<folder>/<slot>.sav" made with savefile.h, each
// holding one Lua value tree. folder_parent is where a "saves" folder is made; NULL = beside the game's log
// (Crash_Folder). Games from the editor pass the project folder, so playtests keep their saves with the project.
struct ScriptVM;
void Save_OpenLua(struct ScriptVM *vm, const char *folder_parent);

// The serializer on its own (tests): a Lua value (table, string, number, boolean, nil) to bytes and back.
// Returns the byte count, or -1 with a message in err. Vectors, colors and other tables come back as plain tables.
int  SaveLua_Encode(lua_State *L, int idx, uint8_t *out, int cap, char *err, int err_size);
bool SaveLua_Decode(lua_State *L, const uint8_t *data, int len);   // pushes the value; false on bad data
#endif
