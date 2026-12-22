#include "script/lua_lex.h"
#include <stdbool.h>
#include <string.h>

// Python highlighting (lua_lex.h). States: 0 code; 1 inside a ''' text; 2 inside a """ one.

static const char *const keywords[] = {
    "and", "as", "assert", "break", "class", "continue", "def", "del", "elif", "else", "except", "finally", "for", "from", "global",
    "if", "import", "in", "is", "lambda", "nonlocal", "not", "or", "pass", "raise", "return", "try", "while", "with", "yield", NULL };
static const char *const constants[] = { "True", "False", "None", NULL };
static const char *const builtins[] = {
    "self", "super", "print", "len", "range", "enumerate", "zip", "reversed", "sorted", "abs", "min", "max", "sum", "round", "isinstance", "type", "getattr",
    "setattr", "hasattr", "repr", "iter", "next", "any", "all", "int", "float", "str", "bool", "list", "dict", "set", "tuple", "map", "filter",
    "Exception", "ValueError", "TypeError", "KeyError", "IndexError", "EntityScript", "Lua", NULL };

static bool in_list(const char *const *list, const char *s, int n) {
    for (; *list; list++) if ((int)strlen(*list) == n && memcmp(*list, s, (size_t)n) == 0) return true;
    return false;
}

static bool digit(char c) { return c >= '0' && c <= '9'; }
static bool word_start(char c) { return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (unsigned char)c >= 0x80; }
static bool word_char(char c) { return word_start(c) || digit(c); }

typedef struct { LuaSpan *spans; int max, count; char before; } Out;      // before: the last character that is no space

static void emit(Out *o, const char *s, int start, int len, LuaKind kind) {
    if (len <= 0) return;
    if (s[start + len - 1] != ' ' && s[start + len - 1] != '\t') o->before = s[start + len - 1];
    LuaSpan *last = o->count ? &o->spans[o->count - 1] : NULL;
    if (last && (last->kind == kind || o->count == o->max)) { last->len = start + len - last->start; return; }
    o->spans[o->count++] = (LuaSpan){ start, len, kind };
}

// The end of a text in three quotes, from i on; -1: not on this line
static int long_end(const char *s, int n, int i, char quote) {
    for (; i < n; i++) {
        if (s[i] == '\\') i++;
        else if (i + 2 < n && s[i] == quote && s[i + 1] == quote && s[i + 2] == quote) return i + 3;
    }
    return -1;
}

int PyLex_Line(const char *s, int n, int state, LuaSpan *spans, int max, int *count) {
    Out o = { spans, max > 0 ? max : 1, 0, 0 };
    int i = 0;
    if (state) {
        int end = long_end(s, n, 0, state == 1 ? '\'' : '"');
        emit(&o, s, 0, end < 0 ? n : end, LUA_STRING);
        if (end < 0) { *count = o.count; return state; }
        i = end;
    }
    while (i < n) {
        char c = s[i], next = i + 1 < n ? s[i + 1] : 0;
        int j = i + 1;
        LuaKind kind = LUA_TEXT;
        if (c == '#') { emit(&o, s, i, n - i, LUA_COMMENT); break; }
        int quote = i;                                        // f"...", r'...', rb"..."
        while (quote < n && quote < i + 2 && s[quote] && strchr("fFrRbBuU", s[quote])) quote++;
        if (quote < n && (s[quote] == '"' || s[quote] == '\'')) {
            char q = s[quote];
            if (quote + 2 < n && s[quote + 1] == q && s[quote + 2] == q) {
                j = long_end(s, n, quote + 3, q);
                emit(&o, s, i, (j < 0 ? n : j) - i, LUA_STRING);
                if (j < 0) { *count = o.count; return q == '\'' ? 1 : 2; }
                i = j;
                continue;
            }
            for (j = quote + 1; j < n && s[j] != q; j++) if (s[j] == '\\') j++;
            j = j < n ? j + 1 : n;
            kind = LUA_STRING;
        } else if (digit(c) || (c == '.' && digit(next))) {
            bool hex = c == '0' && (next == 'x' || next == 'X');
            for (j = i; j < n && (word_char(s[j]) || s[j] == '.'); j++)
                if (!hex && (s[j] == 'e' || s[j] == 'E') && j + 1 < n && (s[j + 1] == '+' || s[j + 1] == '-')) j++;
            if (j > n) j = n;
            kind = LUA_NUMBER;
        } else if (c == '@' && !o.before && word_start(next)) {              // a decorator
            while (j < n && (word_char(s[j]) || s[j] == '.')) j++;
            kind = LUA_CALL;
        } else if (word_start(c)) {
            while (j < n && word_char(s[j])) j++;
            int k = j;
            while (k < n && (s[k] == ' ' || s[k] == '\t')) k++;
            bool member = o.before == '.';                    // any word after a dot is a name
            if (in_list(keywords, s + i, j - i)) kind = LUA_KEYWORD;                         // (from . import x)
            else if (in_list(constants, s + i, j - i)) kind = LUA_CONSTANT;
            else if (!member && in_list(builtins, s + i, j - i)) kind = LUA_BUILTIN;
            else if (k < n && s[k] == '(') kind = LUA_CALL;
        }
        emit(&o, s, i, j - i, kind);
        i = j;
    }
    *count = o.count;
    return 0;
}
