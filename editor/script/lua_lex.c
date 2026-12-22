#include "script/lua_lex.h"
#include <stdbool.h>
#include <string.h>

// Lua highlighting (lua_lex.h). States: 0 code; 2 + 2*level inside a long string, 3 + 2*level
// inside a long comment (level = the number of '=' in its brackets).

static const char *const keywords[] = {
    "and", "break", "do", "else", "elseif", "end", "for", "function", "goto", "if", "in",
    "local", "not", "or", "repeat", "return", "then", "until", "while", NULL };
static const char *const constants[] = { "true", "false", "nil", NULL };
static const char *const builtins[] = {
    "self", "assert", "collectgarbage", "error", "getmetatable", "ipairs", "load", "next",
    "pairs", "pcall", "print", "rawequal", "rawget", "rawlen", "rawset", "require", "select",
    "setmetatable", "tonumber", "tostring", "type", "xpcall", "coroutine", "string", "table",
    "math", "utf8", "os", "_G", "_ENV", "_VERSION", NULL };

static bool in_list(const char *const *list, const char *s, int n) {
    for (; *list; list++) if ((int)strlen(*list) == n && memcmp(*list, s, (size_t)n) == 0) return true;
    return false;
}

static bool word_start(unsigned char c) { return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0x80; }
static bool word_char(unsigned char c) { return word_start(c) || (c >= '0' && c <= '9'); }
static bool digit(unsigned char c) { return c >= '0' && c <= '9'; }

typedef struct { LuaSpan *spans; int max, count; } Out;

static void emit(Out *o, int start, int len, LuaKind kind) {
    if (len <= 0) return;
    LuaSpan *last = o->count ? &o->spans[o->count - 1] : NULL;
    if (last && (last->kind == kind || o->count == o->max)) { last->len = start + len - last->start; return; }
    o->spans[o->count++] = (LuaSpan){ start, len, kind };
}

// A long bracket opening at s[i] ("[", any '=', "["): its level, or -1
static int long_open(const char *s, int n, int i) {
    if (i >= n || s[i] != '[') return -1;
    int j = i + 1, level = 0;
    while (j < n && s[j] == '=') { j++; level++; }
    return j < n && s[j] == '[' ? level : -1;
}

// Where the closing bracket of that level ends (just past it), from i; -1 if not on this line
static int long_close(const char *s, int n, int i, int level) {
    for (; i < n; i++) {
        if (s[i] != ']') continue;
        int j = i + 1, l = 0;
        while (j < n && s[j] == '=') { j++; l++; }
        if (l == level && j < n && s[j] == ']') return j + 1;
    }
    return -1;
}

int LuaLex_Line(const char *s, int n, int state, LuaSpan *spans, int max, int *count) {
    Out o = { spans, max > 0 ? max : 1, 0 };
    int i = 0;
    if (state > 0) {                                        // inside a long string or comment
        int level = (state - 2) / 2;
        LuaKind kind = state & 1 ? LUA_COMMENT : LUA_STRING;
        int end = long_close(s, n, 0, level);
        if (end < 0) { emit(&o, 0, n, kind); *count = o.count; return state; }
        emit(&o, 0, end, kind);
        i = end;
    }
    while (i < n) {
        unsigned char c = (unsigned char)s[i];
        if (c == '-' && i + 1 < n && s[i + 1] == '-') {       // a comment
            int level = long_open(s, n, i + 2);
            if (level >= 0) {
                int end = long_close(s, n, i + 4 + level, level);
                if (end < 0) { emit(&o, i, n - i, LUA_COMMENT); *count = o.count; return 3 + 2 * level; }
                emit(&o, i, end - i, LUA_COMMENT);
                i = end;
                continue;
            }
            emit(&o, i, n - i, LUA_COMMENT);
            break;
        }
        int level = long_open(s, n, i);
        if (level >= 0) {                                    // a long string
            int end = long_close(s, n, i + 2 + level, level);
            if (end < 0) { emit(&o, i, n - i, LUA_STRING); *count = o.count; return 2 + 2 * level; }
            emit(&o, i, end - i, LUA_STRING);
            i = end;
            continue;
        }
        if (c == '"' || c == '\'') {                         // a short string (ends with the line)
            int j = i + 1;
            while (j < n && s[j] != (char)c) j += s[j] == '\\' && j + 1 < n ? 2 : 1;
            if (j < n) j++;
            emit(&o, i, j - i, LUA_STRING);
            i = j;
            continue;
        }
        if (digit(c) || (c == '.' && i + 1 < n && digit((unsigned char)s[i + 1]))) {
            int j = i;
            bool hex = c == '0' && i + 1 < n && (s[i + 1] == 'x' || s[i + 1] == 'X');
            while (j < n && (word_char((unsigned char)s[j]) || s[j] == '.')) {
                char e = s[j];
                j++;
                bool exp = hex ? (e == 'p' || e == 'P') : (e == 'e' || e == 'E');
                if (exp && j < n && (s[j] == '+' || s[j] == '-')) j++;
            }
            emit(&o, i, j - i, LUA_NUMBER);
            i = j;
            continue;
        }
        if (word_start(c)) {
            int j = i;
            while (j < n && word_char((unsigned char)s[j])) j++;
            const char *w = s + i;
            int len = j - i;
            LuaKind kind = LUA_TEXT;
            if (in_list(keywords, w, len)) kind = LUA_KEYWORD;
            else if (in_list(constants, w, len)) kind = LUA_CONSTANT;
            else if (in_list(builtins, w, len)) kind = LUA_BUILTIN;
            else {
                int k = j;
                while (k < n && (s[k] == ' ' || s[k] == '\t')) k++;
                if (k < n && s[k] == '(') kind = LUA_CALL;
            }
            emit(&o, i, len, kind);
            i = j;
            continue;
        }
        emit(&o, i, 1, LUA_TEXT);
        i++;
    }
    *count = o.count;
    return 0;
}
