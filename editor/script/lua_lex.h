#ifndef EDITOR_LUA_LEX_H
#define EDITOR_LUA_LEX_H
// Script syntax highlighting, one line at a time: the line's text cut into spans of a kind.
// Long strings and comments ([[ ]], --[==[ ]==]) carry over to the next lines through a
// state: 0 in code, else what the line starts inside. Stands alone (tested on its own).

typedef enum {
    LUA_TEXT,          // names, operators, spaces
    LUA_KEYWORD,       // local, function, if, end, ...
    LUA_CONSTANT,      // true, false, nil
    LUA_BUILTIN,       // print, pairs, self, math, ...
    LUA_NUMBER,
    LUA_STRING,
    LUA_COMMENT,
    LUA_CALL,          // a name before '(': a function called or defined
    LUA_KIND_COUNT
} LuaKind;

typedef struct { int start, len; LuaKind kind; } LuaSpan;

// Spans cover the line from its start, in order, without gaps (at most max: the last one
// takes the rest). *count gets how many. Returns the state the next line starts in.
int LuaLex_Line(const char *line, int n, int state, LuaSpan *spans, int max, int *count);

// The same for JavaScript (js_lex.c), with states of its own
int JsLex_Line(const char *line, int n, int state, LuaSpan *spans, int max, int *count);
// And for Python (py_lex.c)
int PyLex_Line(const char *line, int n, int state, LuaSpan *spans, int max, int *count);
// And for C++ (cpp_lex.c)
int CppLex_Line(const char *line, int n, int state, LuaSpan *spans, int max, int *count);
// And for Rust (rust_lex.c)
int RustLex_Line(const char *line, int n, int state, LuaSpan *spans, int max, int *count);
#endif
