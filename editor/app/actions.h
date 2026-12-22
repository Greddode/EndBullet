#ifndef EDITOR_ACTIONS_H
#define EDITOR_ACTIONS_H
// Editor actions: everything a menu item, a shortcut or a macro can do, by name.
//
// An action has an id ("edit.undo"), a label for menus, a function and, optionally, a test
// for whether it can run now. Up to ACTION_KEYS shortcuts are bound to it: its defaults,
// or what the shortcuts file says. A macro is an action made of other actions, run in order
// as one undo step (through the hooks given to Actions_SetMacroHooks).
//
// Scopes: an action may belong to a scope ("files", "scene", ...), usually a panel. Its
// shortcuts work only while that scope has the focus (Actions_SetFocus), and then they win
// over a global action with the same shortcut; if the scoped action cannot run, the global
// one does. A shortcut is unique within a scope, and among global actions, but a scoped
// action may share one with a global action or with an action of another scope.
//
// The shortcuts file (Config format), one line per action or macro:
//     edit.redo = Ctrl+Shift+Z, Ctrl+Y          ("none" unbinds)
//     macro.copy_twice = scene.duplicate, scene.duplicate | Ctrl+Alt+D
//
// This module knows nothing of the editor or of input, so it can be tested on its own.
#include "engine/config.h"
#include <stdbool.h>
#include <stddef.h>

#define ACTION_KEYS   2            // shortcuts per action
#define ACTION_CTRL   1u
#define ACTION_SHIFT  2u
#define ACTION_ALT    4u

typedef struct { int key; unsigned mods; } Shortcut;   // key 0: none

typedef struct {
    const char *id, *label;        // kept as given: static strings
    void (*run)(void);
    bool (*enabled)(void);         // optional: may it run now?
    Shortcut keys[ACTION_KEYS];    // its default shortcuts
    const char *scope;             // NULL or "": global; else kept as given: a static string
} Action;

bool Actions_Register(const Action *a);           // false if the id is taken or the table is full
void Actions_Clear(void);                         // every action and macro
int  Actions_Count(void);
const char *Actions_IdAt(int i);
const char *Actions_Label(const char *id);        // NULL if there is no such action
bool Actions_Enabled(const char *id);
bool Actions_Run(const char *id);                 // false if missing or not enabled now
const char *Actions_Scope(const char *id);        // "" for a global action, NULL if missing

// A test every action (not macro) must also pass to run: the add-ons' actions stop while
// their add-on is off (addons.c). NULL: none.
void Actions_SetGate(bool (*fn)(const char *id));

// The scope with the focus now (NULL or "": none, only global shortcuts work)
void Actions_SetFocus(const char *scope);
const char *Actions_Focus(void);                  // "" for none

// Shortcuts. Binding one an action of the same scope already has takes it from that action.
void     Actions_Bind(const char *id, int slot, Shortcut s);   // key 0 removes
Shortcut Actions_Key(const char *id, int slot);
// The action it runs with the current focus (the focused scope's, else the global), or NULL
const char *Actions_ForShortcut(Shortcut s);
bool Actions_Press(int key, unsigned mods);      // runs that action (or the global), if enabled
// Runs each enabled action whose shortcut was pressed this frame (pressed(key)), with
// exactly these modifiers held. Returns how many ran.
int  Actions_Poll(bool (*pressed)(int key), unsigned mods);
// "Ctrl+Shift+Z"; the first shortcut of an action ("" if none), for menus
bool Shortcut_Parse(const char *text, Shortcut *out);
void Shortcut_Format(Shortcut s, char *out, size_t size);
const char *Actions_KeyText(const char *id);

// Macros: steps is a comma-separated list of action ids. id is "macro.<name>".
bool Actions_DefineMacro(const char *id, const char *label, const char *steps);
void Actions_SetMacroHooks(void (*begin)(const char *label), void (*end)(void));

// The shortcuts file: Load applies bindings and defines macros; Save writes every action's
// shortcuts and every macro.
void Actions_LoadConfig(const Config *c);
void Actions_SaveConfig(Config *c);

#endif
