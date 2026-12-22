#ifndef EDITOR_CHILD_PROCESS_H
#define EDITOR_CHILD_PROCESS_H
#include <stdbool.h>

// A program the editor runs beside itself, a build or a game, with what it prints read a line at a time while
// the editor keeps drawing. It ends with the editor.
typedef struct ChildProcess ChildProcess;
typedef void (*ChildLineFn)(void *user, const char *line);

// A command for the shell: "cmake --build build". NULL (reported) if it cannot start.
ChildProcess *ChildProcess_Command(const char *command, const char *folder, ChildLineFn line, void *user);
// A program with no arguments, which is all that Play needs: the rest goes in its environment. folder may be NULL.
ChildProcess *ChildProcess_Program(const char *program, const char *folder, ChildLineFn line, void *user);
// Call every frame: hands on what was printed. False once it has ended, with its exit code (above 255, or negative:
// it crashed).
bool ChildProcess_Poll(ChildProcess *p, int *exit_code);
// Ends it and all that it started, if it still runs, and frees p. NULL is fine.
void ChildProcess_Close(ChildProcess *p);

#endif
