#include "script/lua_lex.h"
#include <stdbool.h>
#include <string.h>

// Rust highlighting (lua_lex.h). States: 0 code; 1 inside a "text"; 2 + n inside a raw text that ends with n '#';
// 100 + depth inside comments, which nest.
#define IN_TEXT    1
#define IN_RAW     2
#define IN_COMMENT 100

static const char *const keywords[] = {
    "as", "async", "await", "break", "const", "continue", "crate", "dyn", "else", "enum", "extern", "fn", "for", "if", "impl", "in", "let", "loop",
    "match", "mod", "move", "mut", "pub", "ref", "return", "static", "struct", "super", "trait", "type", "union", "unsafe", "use", "where", "while", "yield", NULL };
static const char *const constants[] = { "true", "false", "None", "Some", "Ok", "Err", "NIL", NULL };
static const char *const builtins[] = {
    "self", "Self", "bool", "char", "str", "f32", "f64", "i8", "i16", "i32", "i64", "i128", "isize", "u8", "u16", "u32", "u64", "u128", "usize",
    "Option", "Result", "String", "Vec", "Box", "Default", "Entity", "EntityScript", "Value", "Object", "Function", "Vector2", "Vector3", "Vector4",
    "Quaternion", "Color", "Lua", NULL };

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

// Goes on in what *state says from i on: the place after its end, with *state 0, or n
static int go_on(const char *s, int n, int i, int *state) {
    for (; i < n; i++) {
        if (*state >= IN_COMMENT) {
            if (i + 1 < n && s[i] == '/' && s[i + 1] == '*') { ++*state; i++; }
            else if (i + 1 < n && s[i] == '*' && s[i + 1] == '/') {
                i++;
                if (--*state == IN_COMMENT) { *state = 0; return i + 1; }
            }
        } else if (*state == IN_TEXT) {
            if (s[i] == '\\') i++;
            else if (s[i] == '"') { *state = 0; return i + 1; }
        } else if (s[i] == '"') {
            int k = 0;
            while (k < *state - IN_RAW && i + 1 + k < n && s[i + 1 + k] == '#') k++;
            if (k == *state - IN_RAW) { *state = 0; return i + 1 + k; }
        }
    }
    return n;
}

int RustLex_Line(const char *s, int n, int state, LuaSpan *spans, int max, int *count) {
    Out o = { spans, max > 0 ? max : 1, 0 };
    int i = 0;
    if (state) {
        LuaKind kind = state >= IN_COMMENT ? LUA_COMMENT : LUA_STRING;
        i = go_on(s, n, 0, &state);
        emit(&o, 0, i, kind);
        if (state) { *count = o.count; return state; }
    }
    while (i < n) {
        char c = s[i], next = i + 1 < n ? s[i + 1] : 0;
        int j = i + 1;
        LuaKind kind = LUA_TEXT;
        if (c == '/' && next == '/') { emit(&o, i, n - i, LUA_COMMENT); break; }
        // What a text starts with: " b" c" r" r#" br##"
        int quote = i, hashes = 0;
        while (quote < n && quote - i < 2 && strchr("brc", s[quote])) quote++;
        bool raw = quote > i && s[quote - 1] == 'r';
        while (raw && quote < n && s[quote] == '#') { quote++; hashes++; }
        bool text = quote < n && s[quote] == '"' && hashes < IN_COMMENT - IN_RAW;
        if (text || (c == '/' && next == '*')) {
            state = !text ? IN_COMMENT + 1 : raw ? IN_RAW + hashes : IN_TEXT;
            j = go_on(s, n, text ? quote + 1 : i + 2, &state);
            emit(&o, i, j - i, text ? LUA_STRING : LUA_COMMENT);
            if (state) { *count = o.count; return state; }
            i = j;
            continue;
        }
        if (c == '\'') {
            // 'x' or '\n' is a character, 'name a lifetime
            int end = j;
            if (next == '\\') { end = j + 2; while (end < n && s[end] != '\'') end++; }
            else { end = j + 1; while (end < n && ((unsigned char)s[end] & 0xC0) == 0x80) end++; }
            if (end < n && s[end] == '\'') { j = end + 1; kind = LUA_STRING; }
            else { while (j < n && word_char(s[j])) j++; kind = LUA_KEYWORD; }
        } else if (c == '#' && (next == '[' || (next == '!' && i + 2 < n && s[i + 2] == '['))) {
            int depth = 0;                                    // #[derive(Clone)]
            for (; j < n; j++) {
                if (s[j] == '[') depth++;
                else if (s[j] == ']' && --depth == 0) { j++; break; }
            }
            kind = LUA_KEYWORD;
        } else if (digit(c)) {
            bool hex = c == '0' && next == 'x';
            for (; j < n && (word_char(s[j]) || (s[j] == '.' && j + 1 < n && digit(s[j + 1]))); j++)
                if (!hex && (s[j] == 'e' || s[j] == 'E') && j + 1 < n && (s[j + 1] == '+' || s[j + 1] == '-')) j++;
            if (j < n && s[j] == '.' && (j + 1 == n || (s[j + 1] != '.' && !word_start(s[j + 1])))) j++;      // 1. but not 1..5
            kind = LUA_NUMBER;
        } else if (word_start(c)) {
            if (c == 'r' && next == '#' && i + 2 < n && word_start(s[i + 2])) j = i + 2;                      // r#type
            bool as_name = j > i + 1;
            while (j < n && word_char(s[j])) j++;
            if (as_name) kind = LUA_TEXT;
            else if (in_list(keywords, s + i, j - i)) kind = LUA_KEYWORD;
            else if (in_list(constants, s + i, j - i)) kind = LUA_CONSTANT;
            else if (in_list(builtins, s + i, j - i)) kind = LUA_BUILTIN;
            else if (j < n && s[j] == '!' && !(j + 1 < n && s[j + 1] == '=')) { j++; kind = LUA_BUILTIN; }    // a macro
            else if (j < n && (s[j] == '(' || (j + 2 < n && s[j] == ':' && s[j + 1] == ':' && s[j + 2] == '<'))) kind = LUA_CALL;
        }
        emit(&o, i, j - i, kind);
        i = j;
    }
    *count = o.count;
    return 0;
}
