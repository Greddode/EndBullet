#ifndef EDITOR_ACTIONS_H
#define EDITOR_ACTIONS_H
// Editor actions: everything a menu item, a shortcut or a macro can do, by name.
//
// An action has an id ("edit.undo"), a label for menus, a function and, optionally, a test
// for whether it can run now. Up to ACTION_KEYS shortcuts are bound to it: its defaults,
// or what the shortcuts file says. A macro is an action made of other actions, run in order
// as one undo step (through the hooks given to Actions_SetMacroHooks).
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
} Action;

bool Actions_Register(const Action *a);           // false if the id is taken or the table is full
void Actions_Clear(void);                         // every action and macro
int  Actions_Count(void);
const char *Actions_IdAt(int i);
const char *Actions_Label(const char *id);        // NULL if there is no such action
bool Actions_Enabled(const char *id);
bool Actions_Run(const char *id);                 // false if missing or not enabled now

// Shortcuts. Binding one an action already has elsewhere takes it from that action.
void     Actions_Bind(const char *id, int slot, Shortcut s);   // key 0 removes
Shortcut Actions_Key(const char *id, int slot);
const char *Actions_ForShortcut(Shortcut s);     // the action bound to it, or NULL
bool Actions_Press(int key, unsigned mods);      // runs the action bound to it, if enabled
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
