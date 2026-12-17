// Tests for the script editor's text buffer (editor/text_buffer.c): lines, moving, editing,
// undo steps, indenting, comments, find and replace, and the saved state.
#include "test.h"
#include "script/text_buffer.h"
#include <stdlib.h>
#include <string.h>

static TextBuffer *with(const char *text) {
    TextBuffer *b = TextBuffer_Create();
    TextBuffer_SetText(b, text, strlen(text));
    return b;
}

static bool is(const TextBuffer *b, const char *text) { return strcmp(TextBuffer_Text(b), text) == 0; }

TEST(lines_are_indexed) {
    TextBuffer *b = with("one\ntwo\n\nfour");
    CHECK_EQ_INT(TextBuffer_LineCount(b), 4);
    CHECK_EQ_INT(TextBuffer_LineStart(b, 1), 4);
    CHECK_EQ_INT(TextBuffer_LineEnd(b, 1), 7);
    CHECK_EQ_INT(TextBuffer_LineStart(b, 2), 8);
    CHECK_EQ_INT(TextBuffer_LineEnd(b, 2), 8);
    CHECK_EQ_INT(TextBuffer_LineEnd(b, 3), 13);
    CHECK_EQ_INT(TextBuffer_LineOf(b, 0), 0);
    CHECK_EQ_INT(TextBuffer_LineOf(b, 3), 0);           // on the '\n'
    CHECK_EQ_INT(TextBuffer_LineOf(b, 4), 1);
    CHECK_EQ_INT(TextBuffer_LineOf(b, 13), 3);
    CHECK_EQ_INT(TextBuffer_LineStart(b, 99), 9);       // clamped
    TextBuffer_SetCursor(b, 13, false);
    TextBuffer_Type(b, "\n");
    CHECK_EQ_INT(TextBuffer_LineCount(b), 5);           // re-indexed after the edit
    TextBuffer_Free(b);
    b = with("");
    CHECK_EQ_INT(TextBuffer_LineCount(b), 1);
    CHECK_EQ_INT(TextBuffer_LineEnd(b, 0), 0);
    TextBuffer_Free(b);
}

TEST(moves_by_character_word_and_line) {
    TextBuffer *b = with("local x = 10\n    foo.bar()");
    TextBuffer_Move(b, TEXT_WORD_RIGHT, false);
    CHECK_EQ_INT(TextBuffer_Cursor(b), 6);              // after "local "
    TextBuffer_Move(b, TEXT_WORD_RIGHT, false);
    CHECK_EQ_INT(TextBuffer_Cursor(b), 8);
    TextBuffer_Move(b, TEXT_END, false);
    CHECK_EQ_INT(TextBuffer_Cursor(b), 12);
    TextBuffer_Move(b, TEXT_WORD_RIGHT, false);
    CHECK_EQ_INT(TextBuffer_Cursor(b), 13);             // over the line break
    TextBuffer_Move(b, TEXT_WORD_LEFT, false);
    CHECK_EQ_INT(TextBuffer_Cursor(b), 12);
    TextBuffer_Move(b, TEXT_WORD_LEFT, false);
    CHECK_EQ_INT(TextBuffer_Cursor(b), 10);             // start of "10"
    TextBuffer_SetCursor(b, 22, false);                 // in "bar"
    TextBuffer_Move(b, TEXT_HOME, false);
    CHECK_EQ_INT(TextBuffer_Cursor(b), 17);             // first non-blank
    TextBuffer_Move(b, TEXT_HOME, false);
    CHECK_EQ_INT(TextBuffer_Cursor(b), 13);             // then the line's start
    TextBuffer_Move(b, TEXT_HOME, false);
    CHECK_EQ_INT(TextBuffer_Cursor(b), 17);
    TextBuffer_Move(b, TEXT_DOC_END, true);
    CHECK(TextBuffer_HasSelection(b));
    CHECK_EQ_INT(TextBuffer_Anchor(b), 17);
    TextBuffer_Move(b, TEXT_LEFT, false);               // collapses to the start
    CHECK_EQ_INT(TextBuffer_Cursor(b), 17);
    CHECK(!TextBuffer_HasSelection(b));
    TextBuffer_Free(b);
}

TEST(utf8_characters_stay_whole) {
    TextBuffer *b = with("a\xC3\xA9" "b");              // a é b
    TextBuffer_SetCursor(b, 1, false);
    TextBuffer_Move(b, TEXT_RIGHT, false);
    CHECK_EQ_INT(TextBuffer_Cursor(b), 3);
    TextBuffer_SetCursor(b, 2, false);                  // inside é: back to its start
    CHECK_EQ_INT(TextBuffer_Cursor(b), 1);
    TextBuffer_SetCursor(b, 3, false);
    TextBuffer_Backspace(b, false);
    CHECK(is(b, "ab"));
    TextBuffer_Free(b);
}

TEST(typing_joins_one_undo_step_until_a_space) {
    TextBuffer *b = with("");
    const char *keys[] = { "l", "o", "c", "a", "l", " ", "x" };
    for (int i = 0; i < 7; i++) TextBuffer_Type(b, keys[i]);
    CHECK(is(b, "local x"));
    CHECK(TextBuffer_Modified(b));
    CHECK(TextBuffer_Undo(b));
    CHECK(is(b, "local"));
    CHECK(TextBuffer_Undo(b));
    CHECK(is(b, ""));
    CHECK(!TextBuffer_Modified(b));
    CHECK(!TextBuffer_Undo(b));
    CHECK(TextBuffer_Redo(b));
    CHECK(TextBuffer_Redo(b));
    CHECK(is(b, "local x"));
    CHECK_EQ_INT(TextBuffer_Cursor(b), 7);
    CHECK(!TextBuffer_Redo(b));
    // Moving the cursor ends the step
    TextBuffer_Type(b, "y");
    TextBuffer_SetCursor(b, 0, false);
    TextBuffer_Type(b, "z");
    CHECK(is(b, "zlocal xy"));
    TextBuffer_Undo(b);
    CHECK(is(b, "local xy"));
    TextBuffer_Free(b);
}

TEST(backspace_and_delete_join_and_undo) {
    TextBuffer *b = with("hello world");
    TextBuffer_SetCursor(b, 5, false);
    for (int i = 0; i < 3; i++) TextBuffer_Backspace(b, false);
    CHECK(is(b, "he world"));
    TextBuffer_Undo(b);
    CHECK(is(b, "hello world"));
    CHECK_EQ_INT(TextBuffer_Cursor(b), 5);
    TextBuffer_SetCursor(b, 5, false);
    TextBuffer_Delete(b, false);
    TextBuffer_Delete(b, false);
    CHECK(is(b, "helloorld"));
    TextBuffer_Undo(b);
    CHECK(is(b, "hello world"));
    TextBuffer_SetCursor(b, 11, false);
    TextBuffer_Backspace(b, true);                       // a word
    CHECK(is(b, "hello "));
    TextBuffer_Delete(b, false);                         // nothing after the end
    CHECK(is(b, "hello "));
    TextBuffer_Free(b);
}

TEST(backspace_in_a_space_indent_goes_to_the_last_stop) {
    TextBuffer *b = with("      x");
    TextBuffer_SetCursor(b, 6, false);
    TextBuffer_Backspace(b, false);
    CHECK(is(b, "    x"));
    TextBuffer_Backspace(b, false);
    CHECK(is(b, "x"));
    TextBuffer_Free(b);
}

TEST(typing_replaces_the_selection_as_one_step) {
    TextBuffer *b = with("speed = 5");
    TextBuffer_Select(b, 8, 9);
    TextBuffer_Type(b, "1");
    TextBuffer_Type(b, "2");
    CHECK(is(b, "speed = 12"));
    TextBuffer_Undo(b);
    CHECK(is(b, "speed = 5"));
    CHECK_EQ_INT(TextBuffer_Anchor(b), 8);              // the selection comes back
    CHECK_EQ_INT(TextBuffer_Cursor(b), 9);
    TextBuffer_Free(b);
}

TEST(newline_keeps_the_indent_and_opens_blocks) {
    TextBuffer *b = with("    if x then");
    TextBuffer_Move(b, TEXT_DOC_END, false);
    TextBuffer_Newline(b);
    CHECK(is(b, "    if x then\n        "));
    TextBuffer_Type(b, "y = 1");
    TextBuffer_Newline(b);
    CHECK(is(b, "    if x then\n        y = 1\n        "));
    TextBuffer_Free(b);
    b = with("local f = function(a, b)");
    TextBuffer_Move(b, TEXT_DOC_END, false);
    TextBuffer_Newline(b);
    CHECK(is(b, "local f = function(a, b)\n    "));
    TextBuffer_Free(b);
    b = with("if x then return end");
    TextBuffer_Move(b, TEXT_DOC_END, false);
    TextBuffer_Newline(b);
    CHECK(is(b, "if x then return end\n"));
    TextBuffer_Free(b);
    b = with("x = { a = 1,");                            // not at the end: no block
    TextBuffer_Move(b, TEXT_DOC_END, false);
    TextBuffer_Newline(b);
    CHECK(is(b, "x = { a = 1,\n"));
    TextBuffer_Free(b);
}

TEST(indent_and_unindent_lines) {
    TextBuffer *b = with("a\nb\n\nc");
    TextBuffer_Select(b, 0, 6);                          // a, b, the blank line, into c
    TextBuffer_Indent(b, false);
    CHECK(is(b, "    a\n    b\n\n    c"));                // blank lines stay empty
    size_t from, to;
    TextBuffer_Selection(b, &from, &to);
    CHECK_EQ_INT(from, 0);
    CHECK_EQ_INT(to, 18);
    TextBuffer_Indent(b, true);
    CHECK(is(b, "a\nb\n\nc"));
    TextBuffer_Undo(b);
    CHECK(is(b, "    a\n    b\n\n    c"));
    TextBuffer_Undo(b);
    CHECK(is(b, "a\nb\n\nc"));
    TextBuffer_Free(b);
    b = with("x");
    TextBuffer_SetCursor(b, 0, false);
    TextBuffer_Indent(b, false);                         // one line: the unit at the cursor
    CHECK(is(b, "    x"));
    TextBuffer_Indent(b, true);
    CHECK(is(b, "x"));
    CHECK_EQ_INT(TextBuffer_Cursor(b), 0);
    TextBuffer_SetIndentUnit(b, "\t");
    TextBuffer_Indent(b, false);
    CHECK(is(b, "\tx"));
    TextBuffer_Free(b);
}

TEST(guesses_tabs_or_spaces) {
    TextBuffer *b = with("a\n\tb\n\tc\n  d");
    TextBuffer_GuessIndent(b);
    CHECK(strcmp(TextBuffer_IndentUnit(b), "\t") == 0);
    TextBuffer_SetText(b, "a\n    b", 7);
    TextBuffer_GuessIndent(b);
    CHECK(strcmp(TextBuffer_IndentUnit(b), "    ") == 0);
    TextBuffer_Free(b);
}

TEST(toggles_comments) {
    TextBuffer *b = with("  a\n    b\n\n  c");
    TextBuffer_SelectAll(b);
    TextBuffer_ToggleComment(b, "--");
    CHECK(is(b, "  -- a\n  --   b\n\n  -- c"));
    TextBuffer_SelectAll(b);
    TextBuffer_ToggleComment(b, "--");
    CHECK(is(b, "  a\n    b\n\n  c"));
    TextBuffer_SetCursor(b, 3, false);                  // one line, cursor after "a"
    TextBuffer_ToggleComment(b, "--");
    CHECK(is(b, "  -- a\n    b\n\n  c"));
    CHECK_EQ_INT(TextBuffer_Cursor(b), 6);              // still after "a"
    TextBuffer_Undo(b);
    CHECK(is(b, "  a\n    b\n\n  c"));
    TextBuffer_SetCursor(b, 2, false);                  // right where the mark goes
    TextBuffer_ToggleComment(b, "--");
    CHECK_EQ_INT(TextBuffer_Cursor(b), 5);              // after it
    TextBuffer_ToggleComment(b, "--");
    CHECK_EQ_INT(TextBuffer_Cursor(b), 2);
    TextBuffer_Free(b);
}

TEST(duplicates_lines) {
    TextBuffer *b = with("one\ntwo");
    TextBuffer_SetCursor(b, 1, false);
    TextBuffer_DuplicateLines(b);
    CHECK(is(b, "one\none\ntwo"));
    CHECK_EQ_INT(TextBuffer_Cursor(b), 5);
    TextBuffer_Undo(b);
    CHECK(is(b, "one\ntwo"));
    TextBuffer_Free(b);
}

TEST(finds_and_replaces) {
    TextBuffer *b = with("Foo foo FOO bar");
    size_t at = 99;
    CHECK(TextBuffer_Find(b, "foo", 0, true, true, &at));
    CHECK_EQ_INT(at, 4);
    CHECK(TextBuffer_Find(b, "foo", 1, true, false, &at));
    CHECK_EQ_INT(at, 4);
    CHECK(TextBuffer_Find(b, "foo", 5, true, false, &at));
    CHECK_EQ_INT(at, 8);
    CHECK(TextBuffer_Find(b, "foo", 9, true, false, &at));   // wraps
    CHECK_EQ_INT(at, 0);
    CHECK(TextBuffer_Find(b, "foo", 8, false, false, &at));  // backward: before 8
    CHECK_EQ_INT(at, 4);
    CHECK(TextBuffer_Find(b, "foo", 0, false, false, &at));  // wraps to the end
    CHECK_EQ_INT(at, 8);
    CHECK(!TextBuffer_Find(b, "baz", 0, true, false, &at));
    CHECK(!TextBuffer_Find(b, "", 0, true, false, &at));
    TextBuffer_SetCursor(b, 15, false);
    CHECK_EQ_INT(TextBuffer_ReplaceAll(b, "foo", "x", false), 3);
    CHECK(is(b, "x x x bar"));
    CHECK_EQ_INT(TextBuffer_Cursor(b), 9);              // still at the end
    TextBuffer_Undo(b);                                  // one step
    CHECK(is(b, "Foo foo FOO bar"));
    CHECK_EQ_INT(TextBuffer_ReplaceAll(b, "o", "oo", true), 4);   // no endless growth
    CHECK(is(b, "Foooo foooo FOO bar"));
    TextBuffer_Free(b);
}

TEST(saved_state_follows_undo_and_redo) {
    TextBuffer *b = with("a");
    CHECK(!TextBuffer_Modified(b));
    TextBuffer_Move(b, TEXT_DOC_END, false);
    TextBuffer_Type(b, "b");
    TextBuffer_MarkSaved(b);
    CHECK(!TextBuffer_Modified(b));
    TextBuffer_Type(b, "c");                             // does not join the saved step
    CHECK(TextBuffer_Modified(b));
    TextBuffer_Undo(b);
    CHECK(is(b, "ab"));
    CHECK(!TextBuffer_Modified(b));
    TextBuffer_Undo(b);
    CHECK(TextBuffer_Modified(b));
    TextBuffer_Type(b, "z");                             // the saved text can't come back
    TextBuffer_Undo(b);
    CHECK(is(b, "a"));
    CHECK(TextBuffer_Modified(b));
    TextBuffer_Free(b);
}

TEST(steps_group_edits_and_selection_copies) {
    TextBuffer *b = with("abc");
    TextBuffer_BeginStep(b);
    TextBuffer_Replace(b, 0, 1, "X");
    TextBuffer_Replace(b, 2, 3, "Z");
    CHECK(!TextBuffer_CanUndo(b));                       // not while a step is open
    TextBuffer_EndStep(b);
    CHECK(is(b, "XbZ"));
    TextBuffer_Undo(b);
    CHECK(is(b, "abc"));
    TextBuffer_Redo(b);
    CHECK(is(b, "XbZ"));
    char *s = TextBuffer_Copy(b, 1, 3);
    CHECK(strcmp(s, "bZ") == 0);
    free(s);
    TextBuffer_SelectWord(b, 1);
    size_t from, to;
    TextBuffer_Selection(b, &from, &to);
    CHECK_EQ_INT(from, 0);
    CHECK_EQ_INT(to, 3);
    TextBuffer_SetText(b, "a = 1\nb", 7);
    TextBuffer_SelectLine(b, 0);
    TextBuffer_Selection(b, &from, &to);
    CHECK_EQ_INT(to, 6);                                 // with its '\n'
    CHECK(!TextBuffer_CanUndo(b));                       // SetText cleared it
    TextBuffer_Insert(b, "pasted\n");
    CHECK(is(b, "pasted\nb"));
    TextBuffer_Free(b);
}

int main(void) {
    RUN(lines_are_indexed);
    RUN(moves_by_character_word_and_line);
    RUN(utf8_characters_stay_whole);
    RUN(typing_joins_one_undo_step_until_a_space);
    RUN(backspace_and_delete_join_and_undo);
    RUN(backspace_in_a_space_indent_goes_to_the_last_stop);
    RUN(typing_replaces_the_selection_as_one_step);
    RUN(newline_keeps_the_indent_and_opens_blocks);
    RUN(indent_and_unindent_lines);
    RUN(guesses_tabs_or_spaces);
    RUN(toggles_comments);
    RUN(duplicates_lines);
    RUN(finds_and_replaces);
    RUN(saved_state_follows_undo_and_redo);
    RUN(steps_group_edits_and_selection_copies);
    return TEST_RESULT();
}
