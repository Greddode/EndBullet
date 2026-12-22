// Python highlighting (editor/script/py_lex.c)
#include "test.h"
#include "script/lua_lex.h"
#include <stdbool.h>
#include <string.h>

static LuaSpan spans[64];
static int count;
static const char *text;

static int lex(const char *line, int state) { text = line; return PyLex_Line(line, (int)strlen(line), state, spans, 64, &count); }

// The kind of the first place word is at
static LuaKind kind_of(const char *word) {
    const char *at = strstr(text, word);
    int i = at ? (int)(at - text) : -1;
    for (int k = 0; k < count; k++) if (i >= spans[k].start && i < spans[k].start + spans[k].len) return spans[k].kind;
    return LUA_KIND_COUNT;
}

static bool covers(void) {
    int at = 0;
    for (int k = 0; k < count; k++) { if (spans[k].start != at) return false; at += spans[k].len; }
    return at == (int)strlen(text);
}

TEST(words_numbers_and_strings) {
    CHECK(lex("    if self.speed > 0x1F or f(3.5e-2, \"a\\\"b\", f'c'): pass  # note", 0) == 0);
    CHECK(covers());
    CHECK(kind_of("if") == LUA_KEYWORD);
    CHECK(kind_of("self") == LUA_BUILTIN);
    CHECK(kind_of("speed") == LUA_TEXT);
    CHECK(kind_of("0x1F") == LUA_NUMBER);
    CHECK(kind_of("f(3") == LUA_CALL);
    CHECK(kind_of("-2") == LUA_NUMBER);
    CHECK(kind_of("b\"") == LUA_STRING);
    CHECK(kind_of("f'c'") == LUA_STRING);
    CHECK(kind_of("note") == LUA_COMMENT);
    lex("@staticmethod", 0);
    CHECK(kind_of("static") == LUA_CALL);
    lex("a.list = None", 0);
    CHECK(kind_of("list") == LUA_TEXT);                 // a name of its own here
    CHECK(kind_of("None") == LUA_CONSTANT);
}

TEST(long_texts_carry_over) {
    int st = lex("x = \"\"\"one ''' \" two", 0);
    CHECK(st == 2 && kind_of("two") == LUA_STRING && covers());
    st = lex("if still", st);
    CHECK(st == 2 && kind_of("if") == LUA_STRING);
    st = lex("end\"\"\" if x", st);
    CHECK(st == 0 && kind_of("end") == LUA_STRING && kind_of("if") == LUA_KEYWORD);
    CHECK(lex("'''all here''' + 'open", 0) == 0);       // a short one ends with its line
    CHECK(lex("a = '''", 0) == 1);
    CHECK(lex("", 1) == 1);
    CHECK(lex("a = '", 0) == 0 && covers());
    CHECK(lex("a = '\\", 0) == 0 && covers());
}

int main(void) {
    RUN(words_numbers_and_strings);
    RUN(long_texts_carry_over);
    return TEST_RESULT();
}
