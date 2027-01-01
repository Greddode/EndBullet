#ifndef ENGINE_SCRIPT_H
#define ENGINE_SCRIPT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "engine/ecs.h"
#include "engine/reflect.h"

// Lua scripting (Lua 5.4, engine/third_party/lua).
//
// A ScriptVM is one Lua state working on one World. Scripts reach the world's entities and
// components through reflection, so every registered component type works in Lua, the
// game's own types included, with no code per type:
//
//     local t = world:get(e, "Transform")       -- a live view of the component
//     t.position.y = t.position.y + 2 * dt      -- reads and writes the component's bytes
//     for e, t, m in world:each("Transform", "Model") do ... end
//
// The Lua API is described in full at the end of this file; engine/api has every function in a
// form tools can read. Entity scripts can be in other languages too: script_language.h.
//
// ERRORS never reach the host: a syntax error, a runtime error, a bad field name or a
// value of the wrong type is logged with Log_Error as "file:line: message" and the call
// returns false. A script on an entity that fails stops running until its file is
// reloaded (so one broken script does not log every frame).
//
// LIMITS (ScriptVMOptions): memory_limit caps the bytes Lua may hold (an allocation past it
// is a "not enough memory" error); instruction_limit caps the Lua instructions of each call
// from C (each Run, Call, and each script's start/update/stop), which stops an endless loop.
//
// HOT RELOAD. ScriptVM_ReloadFile runs a file again in the same Lua state: globals it does
// not set keep their values. For entity scripts (the Script component) the module is
// replaced in place: every running instance keeps its 'self' table (its state) and uses the
// new functions from the next call; the new module's optional reload(self) is called on each.
// ScriptVM_ReloadChanged does that for every file whose modification time or size changed.
//
// SANDBOX. Open: base (without dofile/loadfile; load takes text chunks only), coroutine,
// table, string, math, utf8, and os.clock/time/date/difftime. Not open: io, package,
// debug, the rest of os. print() goes to Log_Info.

// ---------- The Script component ----------

// An entity's script: a Lua file that returns a table of functions (see the Lua API).
typedef struct {
    char path[128];      // a .lua file, relative to the VM's base folder (ScriptVM_SetBaseDir)
    bool enabled;
} CScript;

extern EB_DATA const TypeInfo CScriptType;          // called "Script" in files and in the editor

ComponentId Script_Register(World *world);      // also done by Scene_Register and ScriptVM_Create

// ---------- VMs ----------

typedef struct ScriptVM ScriptVM;
struct lua_State;
struct Terrain;

typedef struct {
    size_t   memory_limit;          // bytes; 0 = no limit
    uint32_t instruction_limit;     // per call from C; 0 = no limit (counted in steps of 1000)
} ScriptVMOptions;

// opt may be NULL (no limits). Registers the core scene types and Script in w.
ScriptVM *ScriptVM_Create(World *world, const ScriptVMOptions *opt);
// Stops every running entity script (stop(self)) and closes the state. Destroy the VM
// before its world.
void      ScriptVM_Destroy(ScriptVM *vm);

World    *ScriptVM_World(const ScriptVM *vm);
// The terrain Terrain.* functions ask (they raise a Lua error while there is none).
void      ScriptVM_SetTerrain(ScriptVM *vm, struct Terrain *terrain);
// The folder script paths are relative to (a project's root). "" = the working directory.
void      ScriptVM_SetBaseDir(ScriptVM *vm, const char *dir);

// Runs Lua code. chunk_name is what error messages call it ("" = "string").
bool      ScriptVM_RunString(ScriptVM *vm, const char *code, const char *chunk_name);
// Runs a file (relative to the base folder) and watches it for ScriptVM_ReloadChanged.
bool      ScriptVM_RunFile(ScriptVM *vm, const char *path);

// Calls a global function. fmt lists the arguments, then '>' and the results:
//   b bool   i int   n double   s const char *   e Entity
// Results are written through pointers of those types (a string result points into Lua
// and stays valid until the next call into the VM). False (logged) if the function does
// not exist, fails, or returns a value of the wrong type.
//     double sum; ScriptVM_Call(vm, "add", "nn>n", 1.0, 2.0, &sum);
bool      ScriptVM_Call(ScriptVM *vm, const char *function, const char *fmt, ...);

// Runs path again now (a file run with RunFile, or an entity script module). False if it
// fails to load or run: the old code is kept then.
bool      ScriptVM_ReloadFile(ScriptVM *vm, const char *path);
// Reloads every watched file that changed on disk; returns how many were reloaded.
int       ScriptVM_ReloadChanged(ScriptVM *vm);
// The next ReloadChanged reloads path even if its time and size look the same (saved twice
// within a second). Nothing happens for a file the VM does not watch.
void      ScriptVM_MarkChanged(ScriptVM *vm, const char *path);

// ---------- Debugger (breakpoints and stepping for Lua scripts) ----------
// Lines to stop at. The game is not halted inside the line: the stop is noted (the values then) and
// the frame finishes, so the editor pauses Play right after it. ScriptDebug_TakeStop says once that
// there was a stop, and ScriptDebug_Step ends it (SCRIPT_STEP_NONE: Continue).

typedef struct { char name[40]; char value[96]; } ScriptDebugVar;
typedef struct {
    char script[128];               // as the script was loaded
    int  line;
    char function[48];
    ScriptDebugVar vars[32];        // the function's locals at the stop
    int  var_count;
    char stack[10][160];            // "function  (file:line)", the innermost first
    int  stack_count;
} ScriptDebugStop;
typedef enum { SCRIPT_STEP_NONE, SCRIPT_STEP_INTO, SCRIPT_STEP_OVER, SCRIPT_STEP_OUT } ScriptStepKind;

// Replaces the breakpoints: scripts[i] (its path, or the end of it) and lines[i] (1-based)
void ScriptDebug_SetBreakpoints(ScriptVM *vm, const char *const *scripts, const int *lines, int count);
// Goes on; stops at the next line of the kind (INTO: any; OVER: this function's or a caller's; OUT: a caller's) or breakpoint
void ScriptDebug_Step(ScriptVM *vm, ScriptStepKind kind);
// A stop waits: fills out, true until the next ScriptDebug_Step
bool ScriptDebug_TakeStop(ScriptVM *vm, ScriptDebugStop *out);

// ---------- Entity scripts ----------

// Once a frame: starts the script of each new enabled Script entity (start(self)), calls
// update(self, dt) on every running one, and stops (stop(self)) those whose entity died,
// lost its Script, was disabled or changed path. Scripts added during the call start next time.
void      ScriptVM_Update(ScriptVM *vm, float dt);
void      ScriptVM_StopAll(ScriptVM *vm);           // stop(self) on every running script
// Calls method(self, arg) on e's running script, if it has that method (arg nil when
// ENTITY_NULL). False if it has no running script, no such method, or the call failed.
bool      ScriptVM_CallMethod(ScriptVM *vm, Entity entity, const char *method, Entity arg);
int       ScriptVM_RunningCount(const ScriptVM *vm);
// Why e's script stopped ("file:line: message"), or NULL if it has none or it runs fine.
// Cleared when its file reloads.
const char *ScriptVM_EntityError(const ScriptVM *vm, Entity entity);

// Compiles code without running it (no VM needed). False with "name:line: message" in err
// (may be NULL) on a syntax error. chunk_name is the file's path as errors should show it.
bool      Script_CheckSyntax(const char *code, const char *chunk_name, char *err, size_t size);

// ---------- The engine functions, as data ----------

// Every EB_SCRIPT function (script_bind.h) described for tools, such as the visual scripting
// editor's node list. params: "name:k name:k" (the Lua arguments), returns: one letter per
// result (the function's own, then its outputs). Letters: b bool, i integer or enum,
// n number, s string, e entity, 2 3 4 Vector2/3/4, q Quaternion, c Color, r Ray.
typedef struct ScriptFunction { const char *module, *name, *params, *returns; } ScriptFunction;
int  Script_FunctionCount(void);
const ScriptFunction *Script_FunctionAt(int i);

// ---------- Inspection ----------

size_t    ScriptVM_MemoryUsed(const ScriptVM *vm);
int       ScriptVM_ErrorCount(const ScriptVM *vm);  // errors logged since creation
// The Lua state, to add your own functions (lua.h / lauxlib.h). Do not close it.
struct lua_State *ScriptVM_Lua(ScriptVM *vm);

// ---------- The Lua API ----------
//
// ENTITIES are integers; "no entity" is nil (0 is accepted too).
//
//   world                       the VM's world (also self.world in entity scripts)
//   world:create()              a bare entity
//   world:spawn(name [, parent]) a scene entity (Name, Transform, Hierarchy...), see Scene_Create
//   world:destroy(e)            a scene entity with everything under it, else just e
//   world:alive(e)              bool
//   world:add(e, "Type" [, t])  adds the component (or keeps the one it has), sets the fields
//                               given in table t, returns its view
//   world:get(e, "Type")        its view, or nil if e has none
//   world:has(e, "Type")        bool
//   world:remove(e, "Type")
//   world:count("Type")         entities that have it
//   world:each("A", "B", ...)   for e, a, b in world:each("A", "B") do ... end (up to 8 types;
//                               entities that gain or lose them during the loop are handled)
//   world:name(e) / world:set_name(e, s)
//   world:parent(e)             entity or nil
//   world:children(e)           array of entities (e = nil: the roots)
//   world:set_parent(e, parent [, keep_world_position])
//   world:position(e)           world position {x, y, z}
//   world:set_position(e, v)    moves it there (sets its local position to match)
//
// An unknown type name is an error. A type the world does not have yet but the engine
// knows (Reflect_Find) is registered on first use.
//
// COMPONENT VIEWS read and write the component in place, field by field:
//   bool -> boolean, i32/u32 -> integer, f32 -> number, string/asset -> string (written
//   text is cut to fit, never inside a UTF-8 character), entity -> integer or nil,
//   enum -> its name (an integer is accepted when writing), nested struct -> a view of it,
//   vector2/vector3/vec4/quat -> a view with x, y, z, w; color -> a view with r, g, b, a (0..255),
//   array fields -> a view indexed 1..#a.
// Assign a table (or another view) to a vector, color, struct or array field to set several
// parts at once: t.position = vector3(0, 2, 0); t.position = {y = 2} (missing parts are kept).
// Views are references: keep a copy with vector3(t.position). A view becomes an error to use
// when its entity loses the component, or the component's type is reloaded with a new
// layout (get it again). pairs(view) lists the fields; tostring(view) describes it.
//
// VALUES: vector2(x, y), vector3(x, y, z), vector4(x, y, z, w), quaternion(x, y, z, w), color(r, g, b [, a])
// make plain tables; each also copies from a table or view: vector3(t.position).
//
// ENTITY SCRIPTS: a Script component's file returns a table; each entity gets its own
// 'self' that falls back to that table:
//     local Spin = {}
//     function Spin.start(self) self.speed = 2 end
//     function Spin.update(self, dt)
//         local t = self.world:get(self.entity, "Transform")
//         t.position.y = t.position.y + self.speed * dt
//     end
//     function Spin.stop(self) end
//     function Spin.reload(self) end            -- after a hot reload of the file
//     return Spin
// self.entity and self.world are set before start().
//
// UI (engine/gui.h): the game's menus, HUD and text are scene entities with a Control and
// an element component (Label, Button, TextBox, Image, Panel, CheckBox, Slider, ProgressBar,
// Container), made in the editor's UI workspace. Their components work like any other:
//     world:get(UI.find("HUD/Score"), "Label").text = "Score: " .. score
// and the UI table adds:
//   UI.find(path)               an element by name, or a path from a root ("HUD/Score"); nil
//   UI.text(e) / UI.set_text(e, s)   a Label's, Button's, TextBox's or CheckBox's text
//   UI.show(e [, on]) / UI.hide(e) / UI.visible(e)
//   UI.rect(e)                  {x, y, w, h} in canvas units
//   UI.focus(e) / UI.focused()  the TextBox that has the keyboard (nil: none)
//   UI.wants_mouse() / UI.wants_keyboard()   the UI took the mouse / is being typed in
//   UI.pressed(e)               the Button was pressed this frame
//   UI.create(kind, name [, parent])   kind: "Canvas", "Label", "Button", "TextBox", "Image",
//                               "Panel", "CheckBox", "Slider", "ProgressBar", "Control",
//                               "Column", "Row", "Grid", "Center", "Margin"
//   UI.connect(e, event, fn)    fn(e [, value]) on each of e's events
// Events: "pressed", "toggled" (value: on), "text_changed" and "text_submitted" (value: the
// text), "value_changed" (value: the number), "mouse_entered", "mouse_exited". An element's
// own script gets them as on_pressed(self), on_toggled(self, on), on_text_submitted(self,
// text) and so on. While a TextBox is typed in, Input.Key* see no keys; over a button (any
// element whose Control.mouse is Stop), Input.Mouse* see no clicks.
//
// ENGINE FUNCTIONS marked EB_SCRIPT (engine/script_bind.h) are in tables by module:
// Input.SetMouseLocked(true) hides and locks the cursor (Input.MouseDelta then moves a camera);
// Input.MouseLocked() asks.
// Log.Print, Noise.Fractal3, Scene.Parent, Terrain.HeightAt, Input.KeyDown ... Key.W, Key.SPACE
// and Mouse.LEFT/RIGHT/MIDDLE hold the key and button codes Input.* takes.

#endif
