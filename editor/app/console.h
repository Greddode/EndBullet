#ifndef EDITOR_CONSOLE_H
#define EDITOR_CONSOLE_H
// The console's command line: Lua typed into the Log panel runs in the playing game's
// script VM. An expression's values are printed ("1 + 2" logs 3); a statement just runs.
// Errors go to the log like any script error. Lines are kept for Up/Down recall.
//
// This module knows nothing of the editor or of Nuklear, so it can be tested on its own.
#include "engine/script.h"
#include <stdbool.h>
#include <stddef.h>

#define CONSOLE_LINE    512
#define CONSOLE_HISTORY 32

// Runs one line in vm (logged first as "> line"). false on a Lua error or an empty line.
bool Console_Run(ScriptVM *vm, const char *line);

// The Lua chunk that runs line and prints its values (out of size bytes). false if too long.
bool Console_Wrap(const char *line, char *out, size_t size);

// History: Console_Run keeps each line (not a repeat of the last). Recall walks it:
// dir -1 is older, +1 newer; past the newest it gives "". Any Run resets the walk.
int         Console_HistoryCount(void);
const char *Console_Recall(int dir);
void        Console_ClearHistory(void);

#endif
