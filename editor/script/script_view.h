#ifndef EDITOR_SCRIPT_VIEW_H
#define EDITOR_SCRIPT_VIEW_H
// The script editor's text area (script_view.c): draws an open script with line numbers,
// Lua colours, the selection and the cursor, and edits it with the mouse and the typing keys
// (arrows, Home/End, Page Up/Down, Backspace/Delete, Enter, Tab, characters). Commands with
// shortcuts (copy, undo, find, ...) are actions, in nk_script.c.
#include "script/script_docs.h"
#include <stdbool.h>
#include <stddef.h>
struct nk_context;
struct nk_rect;

typedef struct {
    const char *find;             // matches to show ("" or NULL: none)
    bool match_case;
    int  error_line;              // 1-based, 0: none
} ScriptViewMarks;

// keys: the text has the keyboard this frame. Returns true when the mouse pressed in it.
bool ScriptView_Draw(struct nk_context *ctx, ScriptDoc *d, struct nk_rect r, bool keys, const ScriptViewMarks *marks);
bool ScriptView_TakeGoto(size_t *offset);   // Ctrl+click on a name: where (once)
void ScriptView_Follow(void);     // brings the cursor into view at the next draw
void ScriptView_Center(void);     // the same, with its line in the middle
bool ScriptView_MouseFree(const struct nk_context *ctx);   // no menu or window over the mouse
void ScriptView_Reset(void);      // another script is shown: drags and the remembered column end
int  ScriptView_PageLines(void);  // lines the view shows
#endif
