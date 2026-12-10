#ifndef EXTERNAL_EDITOR_H
#define EXTERNAL_EDITOR_H
// Opening files in the user's own text editor, at a line.
//
// The command comes from editor.cfg (script_editor). It is split at spaces ("double quotes"
// keep one together); {file} becomes the file's full path and {line} the line (1 when none
// is known). Without {file} the path goes last. Examples:
//     code -g {file}:{line}        subl {file}:{line}        kate -l {line} {file}
//     gvim +{line} {file}          notepad++ -n{line} {file}
// "system" opens the file with the system's program (no line). An empty command means the
// built-in script editor: the editor does not call this module then.
#include <stdbool.h>
#include <stddef.h>

void ExternalEditor_SetCommand(const char *command);
const char *ExternalEditor_Command(void);
bool ExternalEditor_Open(const char *full_path, int line);   // false (logged) if it cannot start

// Splits command into at most max-1 arguments (argv[n] = NULL) in buf, with {file} and
// {line} filled in. Returns the count; 0 for an empty command or when buf is too small.
int  ExternalEditor_Args(const char *command, const char *file, int line,
                         char *buf, size_t size, char **argv, int max);

// Finds "some/file.lua:12:" in a message (a Lua error). True with the path as written
// (Lua may shorten a long one to "...end/of/path.lua") and the line.
bool ExternalEditor_FindLocation(const char *text, char *path, size_t size, int *line);
#endif
