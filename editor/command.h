#ifndef EDITOR_COMMAND_H
#define EDITOR_COMMAND_H
// Editor commands: changes to the edited project that can be undone and redone.
//
// A command is a type (what it does) and its data (what it changes). One undo step is a
// transaction: the commands run between Command_Begin and Command_End, or a single
// command run outside one. Undo reverses a step's commands newest first; redo runs them
// again in order. Each step also keeps a "context" before and after (the editor's
// selection), saved and put back through the hooks given to Command_SetContext.
//
// Any code may define a CommandType (the editor, a plugin). Its functions must outlive
// the history that holds it: code that can be unloaded clears the history first.
//
// This module knows nothing of the editor, so it can be tested on its own.
#include <stdbool.h>
#include <stddef.h>

typedef struct CommandType {
    const char *name;                                  // also the step's label outside a transaction
    bool (*validate)(const void *data);                // optional: may it run now?
    bool (*execute)(void *data);                       // do and redo; false: it changed nothing
    void (*undo)(void *data);
    // Optional: fold the command that follows (same type, same step) into this one, and
    // return true; false keeps it as its own command.
    bool (*merge)(void *data, const void *next);
    void (*free)(void *data);                          // optional: frees what data points to
    long long (*bytes)(const void *data);              // optional: memory data points to
} CommandType;

// The context kept with each step: `size` bytes, written by save, read back by load.
void Command_SetContext(size_t size, void (*save)(void *out), void (*load)(const void *in));
void Command_SetLimits(int max_steps, long long max_bytes);   // old steps go beyond these

// Validates, executes and records a command; data (size bytes) is copied. False if it was
// not valid or changed nothing (then nothing is recorded, and type->free gets the copy).
// Either way the history owns what data points to from then on (Command_Record too).
bool Command_Run(const CommandType *type, const void *data, size_t size);
// Records a command whose change was already made (a widget edited the value in place).
// join: add it to the newest step instead of starting one (one drag, one typed word);
// joining tries type->merge with that step's commands of the same type first.
void Command_Record(const CommandType *type, const void *data, size_t size, bool join);
// Data of the newest command, if it is of this type and can be joined, else NULL.
const void *Command_Last(const CommandType *type);

// Transactions nest; the outermost one makes the step. End with no commands records
// nothing. Cancel undoes the commands run since Begin. label NULL keeps Begin's.
void Command_Begin(const char *label);
void Command_End(const char *label);
void Command_Cancel(void);
bool Command_InTransaction(void);
// Off: commands still run, but nothing is recorded (the editor's Play mode, whose changes
// are thrown away on Stop).
void Command_SetRecording(bool on);

bool Command_Undo(void);
bool Command_Redo(void);
bool Command_CanUndo(void);
bool Command_CanRedo(void);
const char *Command_UndoLabel(void);
const char *Command_RedoLabel(void);
void Command_Clear(void);                         // every step, and an open transaction
long long Command_Bytes(void);                    // memory the history holds (roughly)
int  Command_StepCount(void);

#endif
