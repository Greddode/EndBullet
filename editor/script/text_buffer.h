#ifndef EDITOR_TEXT_BUFFER_H
#define EDITOR_TEXT_BUFFER_H
// A text being edited: its bytes (UTF-8, lines end in '\n'), a cursor with a selection, and
// undo and redo. The script editor draws it (nk_script.c); this module knows nothing of
// fonts, input or files, so it can be tested on its own.
//
// Positions are byte offsets, always on a character's first byte. The selection runs between
// the anchor and the cursor (empty when they are equal).
//
// Undo: every edit is one step, except that typing, Backspace and Delete in a row join the
// step before (typing breaks at a space after a word, and at a new line). Moving the cursor
// by hand (SetCursor, Move, Select*) ends the step. BeginStep/EndStep make one step of
// several edits.
#include <stdbool.h>
#include <stddef.h>

typedef struct TextBuffer TextBuffer;

TextBuffer *TextBuffer_Create(void);
void TextBuffer_Free(TextBuffer *b);
// The whole text: clears undo, puts the cursor at the start, counts as saved
void TextBuffer_SetText(TextBuffer *b, const char *text, size_t len);
const char *TextBuffer_Text(const TextBuffer *b);        // NUL-terminated
size_t TextBuffer_Length(const TextBuffer *b);
unsigned TextBuffer_Version(const TextBuffer *b);        // changes with every edit

// ---------- Lines (0-based) ----------
int    TextBuffer_LineCount(TextBuffer *b);
size_t TextBuffer_LineStart(TextBuffer *b, int line);    // clamped to the lines there are
size_t TextBuffer_LineEnd(TextBuffer *b, int line);      // before its '\n'
int    TextBuffer_LineOf(TextBuffer *b, size_t pos);

// ---------- Cursor and selection ----------
size_t TextBuffer_Cursor(const TextBuffer *b);
size_t TextBuffer_Anchor(const TextBuffer *b);
void   TextBuffer_SetCursor(TextBuffer *b, size_t pos, bool extend);   // extend keeps the anchor
void   TextBuffer_Select(TextBuffer *b, size_t anchor, size_t cursor);
bool   TextBuffer_HasSelection(const TextBuffer *b);
void   TextBuffer_Selection(const TextBuffer *b, size_t *from, size_t *to);   // from <= to
char  *TextBuffer_Copy(const TextBuffer *b, size_t from, size_t to);  // malloc'd, NUL-terminated
void   TextBuffer_SelectAll(TextBuffer *b);
void   TextBuffer_SelectWord(TextBuffer *b, size_t pos);   // the word (or space, or symbols) at pos
void   TextBuffer_SelectLine(TextBuffer *b, int line);     // with its '\n'

typedef enum {
    TEXT_LEFT, TEXT_RIGHT, TEXT_WORD_LEFT, TEXT_WORD_RIGHT,
    TEXT_HOME,                 // the line's first non-blank character, or its very start from there
    TEXT_END, TEXT_DOC_START, TEXT_DOC_END
} TextMove;
// Without extend, Left and Right first collapse a selection to its edge
void   TextBuffer_Move(TextBuffer *b, TextMove m, bool extend);
size_t TextBuffer_PrevChar(const TextBuffer *b, size_t pos);
size_t TextBuffer_NextChar(const TextBuffer *b, size_t pos);
size_t TextBuffer_WordLeft(const TextBuffer *b, size_t pos);
size_t TextBuffer_WordRight(const TextBuffer *b, size_t pos);

// ---------- Editing (each replaces the selection where it makes sense) ----------
void TextBuffer_SetIndentUnit(TextBuffer *b, const char *unit);   // "    " (the default) or "\t"
const char *TextBuffer_IndentUnit(const TextBuffer *b);
void TextBuffer_GuessIndent(TextBuffer *b);              // tabs if most indented lines use them
void TextBuffer_Type(TextBuffer *b, const char *text);   // typed: joins the typing before it
void TextBuffer_Insert(TextBuffer *b, const char *text); // pasted: a step of its own
void TextBuffer_Backspace(TextBuffer *b, bool word);
void TextBuffer_Delete(TextBuffer *b, bool word);
// Enter: the line's indent again, one more after a Lua block opener (then, do, else, repeat,
// function(...), an open bracket)
void TextBuffer_Newline(TextBuffer *b);
// Tab / Shift+Tab: a selection over several lines indents or unindents them; otherwise Tab
// inserts the indent unit and Shift+Tab unindents the cursor's line
void TextBuffer_Indent(TextBuffer *b, bool out);
void TextBuffer_ToggleComment(TextBuffer *b, const char *prefix);   // "--" for Lua, "//" for JavaScript, "#" for Python
void TextBuffer_DuplicateLines(TextBuffer *b);           // the cursor's line or the selected ones
void TextBuffer_Replace(TextBuffer *b, size_t from, size_t to, const char *text);   // one step

// ---------- Find and replace ----------
// The first match at or after from (forward) or before from (backward), wrapping around
bool TextBuffer_Find(const TextBuffer *b, const char *needle, size_t from, bool forward,
                     bool match_case, size_t *at);
int  TextBuffer_ReplaceAll(TextBuffer *b, const char *needle, const char *with, bool match_case);   // one step

// ---------- Undo ----------
void TextBuffer_BeginStep(TextBuffer *b);                // nests; the outermost End closes it
void TextBuffer_EndStep(TextBuffer *b);
void TextBuffer_BreakUndo(TextBuffer *b);                // the next edit starts a new step
bool TextBuffer_CanUndo(const TextBuffer *b);
bool TextBuffer_CanRedo(const TextBuffer *b);
bool TextBuffer_Undo(TextBuffer *b);
bool TextBuffer_Redo(TextBuffer *b);
void TextBuffer_MarkSaved(TextBuffer *b);
bool TextBuffer_Modified(const TextBuffer *b);           // differs from the saved text
#endif
