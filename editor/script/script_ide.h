#ifndef EDITOR_SCRIPT_IDE_H
#define EDITOR_SCRIPT_IDE_H
// The script editor's help for Lua (lua_ide.h) as the editor shows it: the analysis of the shown
// script, warnings under the text, the completion list and the signature of the call being
// typed, jumping to a name's definition, finding its uses, renaming it, and breakpoints.
// The text area (script_view.c) and the workspace (nk_script.c) call it.
#include "script/script_docs.h"
#include "script/lua_ide.h"
#include "engine/script.h"
#include <stdbool.h>
struct nk_context;
struct nk_rect;

bool ScriptIde_Enabled(const ScriptDoc *d);                 // Lua, JavaScript and Python scripts (the others of the project get no help)
bool ScriptIde_Debuggable(const ScriptDoc *d);              // Lua: breakpoints, stepping and renaming work
void ScriptIde_Frame(ScriptDoc *d);                         // once a frame, before drawing: keeps the analysis up to date
const LuaApi *ScriptIde_Api(void);                          // everything scripts can call (NULL if the list is not there)

// Warnings of the shown script
int  ScriptIde_DiagCount(void);
const LuaIdeDiag *ScriptIde_Diag(int i);

// Completion. PopupKeys: Up, Down, Enter, Tab and Escape while the list is open (true: a key was used).
bool ScriptIde_PopupKeys(ScriptDoc *d);
void ScriptIde_AfterKeys(ScriptDoc *d, bool typed, bool edited);   // opens or updates the list after typing
void ScriptIde_Complete(ScriptDoc *d);                              // Ctrl+Space
bool ScriptIde_PopupHit(float x, float y);                          // the mouse is over the list or a tip
// Draws the list, the signature and the tip of a warning under the mouse. (x, top, bottom): the cursor's
// place on screen; hover_offset: the text offset under the mouse, or -1
void ScriptIde_DrawOverlay(struct nk_context *ctx, ScriptDoc *d, struct nk_rect clip, float x, float top, float bottom, float line_h, int hover_offset);
bool ScriptIde_PopupOpen(void);
void ScriptIde_ClosePopup(void);

// Names. Each works on the name at the cursor.
typedef struct { char rel[256]; int line; int col; char text[120]; } ScriptIdeSpot;
bool ScriptIde_Definition(ScriptDoc *d, size_t offset, char *rel, int size, int *line, int *col);   // rel "" is this script; false if there is none (the reason is logged to the status)
int  ScriptIde_Uses(ScriptDoc *d, size_t offset, ScriptIdeSpot *out, int max);             // in the project for a global, else in this script
// Renames the name at offset in this script, and for a global in the project's other scripts (they are opened, with
// the change unsaved). Returns how many places; 0 with error filled if it cannot be done.
int  ScriptIde_Rename(ScriptDoc *d, size_t offset, const char *new_name, char *error, int error_size);
bool ScriptIde_NameAt(ScriptDoc *d, size_t offset, char *name, int size);
const char *ScriptIde_Note(void);                           // the last thing to tell in the status line ("" for none)

// ---------- The debugger (Play, with Lua scripts) ----------
// Breakpoints are sent to the playing game's script VM. A stop is noted while the frame runs; Play
// pauses right after it, and the script editor shows the line, the values and the calls.
struct ScriptVM;
void ScriptIde_DebugSync(struct ScriptVM *vm);      // Play, before an update: the breakpoints reach the VM
bool ScriptIde_DebugPoll(struct ScriptVM *vm);      // Play, after an update: true when it stopped (Play then pauses)
void ScriptIde_DebugEnd(void);                      // Play ended
bool ScriptIde_DebugStopped(void);
const ScriptDebugStop *ScriptIde_DebugStop(void);
int  ScriptIde_DebugLine(const char *rel);          // the line it stopped at in this script (1-based), else 0
typedef enum { DEBUG_CONTINUE, DEBUG_INTO, DEBUG_OVER, DEBUG_OUT } ScriptIdeDebugAction;
void ScriptIde_DebugResume(ScriptIdeDebugAction action);   // goes on (Play is resumed)

// Breakpoints, by script and line (1-based)
bool ScriptIde_HasBreakpoint(const char *rel, int line);
void ScriptIde_ToggleBreakpoint(const char *rel, int line);
int  ScriptIde_BreakpointCount(void);
bool ScriptIde_Breakpoint(int i, char *rel, int size, int *line);
#endif
