#include "script/lua_lex.h"
#include <stdbool.h>
#include <string.h>

// C++ highlighting (lua_lex.h). States: 0 code; 1 inside a /* comment */; 2 inside a raw string; 3 and 4 after a
// line that ends with a backslash: of a // comment, of a directive.

static const char *const keywords[] = {
    "alignas", "alignof", "auto", "break", "case", "catch", "class", "concept", "const", "consteval", "constexpr", "constinit",
    "const_cast", "continue", "co_await", "co_return", "co_yield", "decltype", "default", "delete", "do", "dynamic_cast",
    "else", "enum", "explicit", "extern", "final", "for", "friend", "goto", "if", "inline", "mutable", "namespace", "new",
    "noexcept", "operator", "override", "private", "protected", "public", "reinterpret_cast", "requires", "return", "sizeof",
    "static", "static_assert", "static_cast", "struct", "switch", "template", "throw", "try", "typedef", "typeid", "typename",
    "union", "using", "virtual", "volatile", "while", NULL };
static const char *const constants[] = { "true", "false", "nullptr", "NULL", "nil", "no_entity", NULL };
static const char *const builtins[] = {
    "this", "bool", "char", "char8_t", "char16_t", "char32_t", "double", "float", "int", "long", "short", "signed", "unsigned",
    "void", "wchar_t", "size_t", "int8_t", "int16_t", "int32_t", "int64_t", "uint8_t", "uint16_t", "uint32_t", "uint64_t",
    "std", "eb", "print", "Entity", "EntityScript", "Value", "Vector2", "Vector3", "Vector4", "Quaternion", "Color", "Lua",
    "EB_KEEP", "EB_ENTITY_SCRIPT", NULL };

static bool in_list(const char *const *list, const char *s, int n) {
    for (; *list; list++) if ((int)strlen(*list) == n && memcmp(*list, s, (size_t)n) == 0) return true;
    return false;
}

static bool digit(char c) { return c >= '0' && c <= '9'; }
static bool word_start(char c) { return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (unsigned char)c >= 0x80; }
static bool word_char(char c) { return word_start(c) || digit(c); }

typedef struct { LuaSpan *spans; int max, count; } Out;

static void emit(Out *o, int start, int len, LuaKind kind) {
    if (len <= 0) return;
    LuaSpan *last = o->count ? &o->spans[o->count - 1] : NULL;
    if (last && (last->kind == kind || o->count == o->max)) { last->len = start + len - last->start; return; }
    o->spans[o->count++] = (LuaSpan){ start, len, kind };
}

static int comment_end(const char *s, int n, int i) {
    for (; i + 1 < n; i++) if (s[i] == '*' && s[i + 1] == '/') return i + 2;
    return -1;
}

// After the )" or )name" of a raw string. Its name is not kept from line to line: any will do.
static int raw_end(const char *s, int n, int i) {
    for (; i < n; i++) {
        if (s[i] != ')') continue;
        int j = i + 1;
        while (j < n && word_char(s[j])) j++;
        if (j < n && s[j] == '"') return j + 1;
    }
    return -1;
}

static bool goes_on(const char *s, int n) { return n > 0 && s[n - 1] == '\\'; }

int CppLex_Line(const char *s, int n, int state, LuaSpan *spans, int max, int *count) {
    Out o = { spans, max > 0 ? max : 1, 0 };
    int i = 0;
    bool directive = state == 4;
    if (state == 1 || state == 2) {
        int end = state == 1 ? comment_end(s, n, 0) : raw_end(s, n, 0);
        emit(&o, 0, end < 0 ? n : end, state == 1 ? LUA_COMMENT : LUA_STRING);
        if (end < 0) { *count = o.count; return state; }
        i = end;
    } else if (state == 3) {
        emit(&o, 0, n, LUA_COMMENT);
        *count = o.count;
        return goes_on(s, n) ? 3 : 0;
    } else if (!directive) {
        int k = 0;
        while (k < n && (s[k] == ' ' || s[k] == '\t')) k++;
        if (k < n && s[k] == '#') {
            int j = k + 1;
            while (j < n && (s[j] == ' ' || s[j] == '\t')) j++;
            int word = j;
            while (j < n && word_char(s[j])) j++;
            emit(&o, 0, k, LUA_TEXT);
            emit(&o, k, j - k, LUA_KEYWORD);
            directive = true;
            i = j;
            if (j - word == 7 && memcmp(s + word, "include", 7) == 0) {       // <vector>
                while (j < n && (s[j] == ' ' || s[j] == '\t')) j++;
                if (j < n && s[j] == '<') {
                    emit(&o, i, j - i, LUA_TEXT);
                    i = j;
                    while (j < n && s[j] != '>') j++;
                    j = j < n ? j + 1 : n;
                    emit(&o, i, j - i, LUA_STRING);
                    i = j;
                }
            }
        }
    }
    while (i < n) {
        char c = s[i], next = i + 1 < n ? s[i + 1] : 0;
        int j = i + 1;
        LuaKind kind = LUA_TEXT;
        if (c == '/' && next == '/') {
            emit(&o, i, n - i, LUA_COMMENT);
            *count = o.count;
            return goes_on(s, n) ? 3 : 0;
        }
        if (c == '/' && next == '*') {
            j = comment_end(s, n, i + 2);
            emit(&o, i, (j < 0 ? n : j) - i, LUA_COMMENT);
            if (j < 0) { *count = o.count; return 1; }
            i = j;
            continue;
        }
        if (c == '"' || c == '\'') {
            while (j < n && s[j] != c) j += s[j] == '\\' ? 2 : 1;
            j = j < n ? j + 1 : n;
            kind = LUA_STRING;
        } else if (digit(c) || (c == '.' && digit(next))) {
            bool hex = c == '0' && (next == 'x' || next == 'X');
            for (j = i; j < n && (word_char(s[j]) || s[j] == '.' || (s[j] == '\'' && j + 1 < n && word_char(s[j + 1]))); j++) {
                bool power = hex ? s[j] == 'p' || s[j] == 'P' : s[j] == 'e' || s[j] == 'E';
                if (power && j + 1 < n && (s[j + 1] == '+' || s[j + 1] == '-')) j++;
            }
            kind = LUA_NUMBER;
        } else if (word_start(c)) {
            while (j < n && word_char(s[j])) j++;
            int len = j - i;
            if (j < n && s[j] == '"' && s[j - 1] == 'R' && len <= 3) {          // R"(...)", also u8R
                int open = j + 1;
                while (open < n && s[open] != '(') open++;
                int end = raw_end(s, n, open);
                emit(&o, i, (end < 0 ? n : end) - i, LUA_STRING);
                if (end < 0) { *count = o.count; return 2; }
                i = end;
                continue;
            }
            int k = j;
            while (k < n && (s[k] == ' ' || s[k] == '\t')) k++;
            if (in_list(keywords, s + i, len)) kind = LUA_KEYWORD;
            else if (in_list(constants, s + i, len)) kind = LUA_CONSTANT;
            else if (in_list(builtins, s + i, len)) kind = LUA_BUILTIN;
            else if (k < n && s[k] == '(') kind = LUA_CALL;
        }
        emit(&o, i, j - i, kind);
        i = j;
    }
    *count = o.count;
    return directive && goes_on(s, n) ? 4 : 0;
}
