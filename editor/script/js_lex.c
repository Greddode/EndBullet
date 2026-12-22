#include "script/lua_lex.h"
#include <stdbool.h>
#include <string.h>

// JavaScript highlighting (lua_lex.h). States: 0 code; 1 inside a /* comment */; 2 + depth inside
// a `template`, depth being the open braces of the ${ } it is in.

static const char *const keywords[] = {
    "async", "await", "break", "case", "catch", "class", "const", "continue", "debugger", "default", "delete", "do", "else",
    "export", "extends", "finally", "for", "from", "function", "get", "if", "import", "in", "instanceof", "let", "new", "of",
    "return", "set", "static", "super", "switch", "throw", "try", "typeof", "var", "void", "while", "with", "yield", NULL };
static const char *const constants[] = { "true", "false", "null", "undefined", "NaN", "Infinity", NULL };
static const char *const builtins[] = {
    "this", "print", "console", "globalThis", "Array", "BigInt", "Boolean", "Date", "Error", "JSON", "Map", "Math", "Number",
    "Object", "Promise", "Reflect", "RegExp", "Set", "String", "Symbol", "EntityScript", "Lua", NULL };

static bool in_list(const char *const *list, const char *s, int n) {
    for (; *list; list++) if ((int)strlen(*list) == n && memcmp(*list, s, (size_t)n) == 0) return true;
    return false;
}

static bool digit(char c) { return c >= '0' && c <= '9'; }
static bool word_start(char c) { return c == '_' || c == '$' || c == '#' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (unsigned char)c >= 0x80; }
static bool word_char(char c) { return word_start(c) || digit(c); }

typedef struct { LuaSpan *spans; int max, count; char before; } Out;      // before: the last character that is no space

static void emit(Out *o, const char *s, int start, int len, LuaKind kind) {
    if (len <= 0) return;
    if (s[start + len - 1] != ' ' && s[start + len - 1] != '\t') o->before = s[start + len - 1];
    LuaSpan *last = o->count ? &o->spans[o->count - 1] : NULL;
    if (last && (last->kind == kind || o->count == o->max)) { last->len = start + len - last->start; return; }
    o->spans[o->count++] = (LuaSpan){ start, len, kind };
}

// The end of a template from i on, or n with *depth as it is there (-1: it ended)
static int template_end(const char *s, int n, int i, int *depth) {
    for (; i < n; i++) {
        if (s[i] == '\\') i++;
        else if (*depth == 0 && s[i] == '`') { *depth = -1; return i + 1; }
        else if (*depth == 0 && s[i] == '$' && i + 1 < n && s[i + 1] == '{') { *depth = 1; i++; }
        else if (*depth > 0 && s[i] == '{') ++*depth;
        else if (*depth > 0 && s[i] == '}') --*depth;
    }
    return n;
}

static int comment_end(const char *s, int n, int i) {
    for (; i + 1 < n; i++) if (s[i] == '*' && s[i + 1] == '/') return i + 2;
    return -1;
}

int JsLex_Line(const char *s, int n, int state, LuaSpan *spans, int max, int *count) {
    Out o = { spans, max > 0 ? max : 1, 0, 0 };
    int i = 0;
    if (state == 1) {
        int end = comment_end(s, n, 0);
        emit(&o, s, 0, end < 0 ? n : end, LUA_COMMENT);
        if (end < 0) { *count = o.count; return 1; }
        i = end;
    } else if (state >= 2) {
        int depth = state - 2;
        i = template_end(s, n, 0, &depth);
        emit(&o, s, 0, i, LUA_STRING);
        if (depth >= 0) { *count = o.count; return 2 + depth; }
    }
    while (i < n) {
        char c = s[i], next = i + 1 < n ? s[i + 1] : 0;
        int j = i + 1;
        LuaKind kind = LUA_TEXT;
        if (c == '/' && next == '/') { emit(&o, s, i, n - i, LUA_COMMENT); break; }
        if (c == '/' && next == '*') {
            j = comment_end(s, n, i + 2);
            emit(&o, s, i, (j < 0 ? n : j) - i, LUA_COMMENT);
            if (j < 0) { *count = o.count; return 1; }
            i = j;
            continue;
        }
        if (c == '`') {
            int depth = 0;
            j = template_end(s, n, i + 1, &depth);
            emit(&o, s, i, j - i, LUA_STRING);
            if (depth >= 0) { *count = o.count; return 2 + depth; }
            i = j;
            continue;
        }
        if (c == '"' || c == '\'' || (c == '/' && (!o.before || strchr("(,=:[!&|?{};+-*%<>~^", o.before)))) {
            // A string, or a regular expression where a value can start. It ends with the line.
            bool set = false;                                 // [...] in a regular expression may hold a '/'
            for (; j < n && (s[j] != c || set); j++) {
                if (s[j] == '\\') j++;
                else if (c == '/' && s[j] == '[') set = true;
                else if (c == '/' && s[j] == ']') set = false;
            }
            j = j < n ? j + 1 : n;
            if (c == '/') while (j < n && s[j] >= 'a' && s[j] <= 'z') j++;
            kind = LUA_STRING;
        } else if (digit(c) || (c == '.' && digit(next))) {
            bool hex = c == '0' && (next == 'x' || next == 'X');
            for (j = i; j < n && (word_char(s[j]) || s[j] == '.'); j++)
                if (!hex && (s[j] == 'e' || s[j] == 'E') && j + 1 < n && (s[j + 1] == '+' || s[j + 1] == '-')) j++;
            if (j > n) j = n;
            kind = LUA_NUMBER;
        } else if (word_start(c)) {
            while (j < n && word_char(s[j])) j++;
            int k = j;
            while (k < n && (s[k] == ' ' || s[k] == '\t')) k++;
            bool call = k < n && s[k] == '(', member = o.before == '.';
            // get, set, from and of are names too, as is any word after a dot
            bool name = member || (call && (in_list((const char *const[]){ "get", "set", "from", "of", NULL }, s + i, j - i)));
            if (!name && in_list(keywords, s + i, j - i)) kind = LUA_KEYWORD;
            else if (!name && in_list(constants, s + i, j - i)) kind = LUA_CONSTANT;
            else if (!name && in_list(builtins, s + i, j - i)) kind = LUA_BUILTIN;
            else if (call) kind = LUA_CALL;
        }
        emit(&o, s, i, j - i, kind);
        i = j;
    }
    *count = o.count;
    return 0;
}
