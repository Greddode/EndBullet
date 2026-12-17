#ifndef EDITOR_SCRIPT_DOCS_H
#define EDITOR_SCRIPT_DOCS_H
// The scripts open in the script editor: each one's text (text_buffer.h), its file in the
// project, and how that file looked when it was last read or written, to notice changes made
// outside. nk_script.c draws them.
#include "script/text_buffer.h"
#include <stdbool.h>

#define SCRIPT_DOCS_MAX 32

typedef struct {
    char rel[256];               // the file, relative to the project
    TextBuffer *text;
    bool crlf, bom;              // written back as it was read
    long mtime;                  // the file on disk when last read or written
    int  size;
    bool disk_changed;           // changed outside while it has unsaved edits here: ask
    bool missing;                // the file is gone (saving writes it again)
    float scroll_x, scroll_y;    // the view (nk_script.c)
    int  mark_line;              // 1-based line an error points at (0: none), with its message
    char mark[256];
} ScriptDoc;

int  ScriptDocs_Count(void);
ScriptDoc *ScriptDocs_At(int i);
int  ScriptDocs_Find(const char *rel);           // its index, or -1
int  ScriptDocs_Open(const char *rel);           // loads it if it is not open; -1 (logged) on failure
bool ScriptDocs_Save(int i);                     // false (logged) if it cannot be written
bool ScriptDocs_SaveAll(void);
void ScriptDocs_Reload(int i);                   // the file's text again (one undo step)
void ScriptDocs_Close(int i);                    // without asking
void ScriptDocs_CloseAll(void);
bool ScriptDocs_Modified(int i);
bool ScriptDocs_AnyModified(void);
void ScriptDocs_Moved(const char *from, const char *to);   // a file or folder renamed in the project
// Once in a while: files changed outside are read again (asked about when edited here)
void ScriptDocs_Poll(void);
#endif
