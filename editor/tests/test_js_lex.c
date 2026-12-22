// JavaScript highlighting (editor/script/js_lex.c)
#include "test.h"
#include "script/lua_lex.h"
#include <stdbool.h>
#include <string.h>

static LuaSpan spans[64];
static int count;
static const char *text;

static int lex(const char *line, int state) { text = line; return JsLex_Line(line, (int)strlen(line), state, spans, 64, &count); }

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
    CHECK(lex("const x = print(this.speed, 0x1F, 3.5e-2, \"a\\\"b\", 'c'); // note", 0) == 0);
    CHECK(covers());
    CHECK(kind_of("const") == LUA_KEYWORD);
    CHECK(kind_of("x") == LUA_TEXT);
    CHECK(kind_of("print") == LUA_BUILTIN);
    CHECK(kind_of("this") == LUA_BUILTIN);
    CHECK(kind_of("0x1F") == LUA_NUMBER);
    CHECK(kind_of("-2") == LUA_NUMBER);
    CHECK(kind_of("b\"") == LUA_STRING);
    CHECK(kind_of("note") == LUA_COMMENT);
    lex("world.get(this.entity, null).default", 0);
    CHECK(kind_of("get") == LUA_CALL);                  // a name here, not the keyword
    CHECK(kind_of("null") == LUA_CONSTANT);
    CHECK(kind_of("default") == LUA_TEXT);
}

TEST(regular_expressions_and_division) {
    lex("a = b / c; d = /[/\"]x/g.test(s)", 0);
    CHECK(covers());
    CHECK(kind_of("c;") == LUA_TEXT);
    CHECK(kind_of("x/g") == LUA_STRING);
    CHECK(kind_of("test") == LUA_CALL);
}

TEST(comments_and_templates_carry_over) {
    CHECK(lex("a /* one", 0) == 1);
    CHECK(lex("two", 1) == 1 && kind_of("two") == LUA_COMMENT);
    CHECK(lex("*/ let", 1) == 0 && kind_of("let") == LUA_KEYWORD);
    CHECK(lex("`a ${b} c` + 1", 0) == 0 && kind_of("1") == LUA_NUMBER);
    CHECK(lex("s = `one", 0) == 2);
    CHECK(lex("two ${ {", 2) == 4);
    CHECK(lex("} } three` ; let", 4) == 0);
    CHECK(kind_of("three") == LUA_STRING && kind_of("let") == LUA_KEYWORD);
    CHECK(lex("\"open\\", 0) == 0 && covers());
    CHECK(lex("`open\\", 0) == 2 && covers());
}

int main(void) {
    RUN(words_numbers_and_strings);
    RUN(regular_expressions_and_division);
    RUN(comments_and_templates_carry_over);
    return TEST_RESULT();
}
