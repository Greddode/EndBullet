// C++ highlighting (editor/script/cpp_lex.c)
#include "test.h"
#include "script/lua_lex.h"
#include <stdbool.h>
#include <string.h>

static LuaSpan spans[64];
static int count;
static const char *text;

static int lex(const char *line, int state) { text = line; return CppLex_Line(line, (int)strlen(line), state, spans, 64, &count); }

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
    CHECK(lex("static const float speed = 0x1Fu + 1'000.5e-2f; // note", 0) == 0);
    CHECK(covers());
    CHECK(kind_of("const") == LUA_KEYWORD);
    CHECK(kind_of("float") == LUA_BUILTIN);
    CHECK(kind_of("speed") == LUA_TEXT);
    CHECK(kind_of("0x1Fu") == LUA_NUMBER);
    CHECK(kind_of("000.5") == LUA_NUMBER);
    CHECK(kind_of("-2f") == LUA_NUMBER);
    CHECK(kind_of("note") == LUA_COMMENT);
    lex("print(\"a\\\"b\", '\\'', nullptr); world.get<Transform>(entity); go(1)", 0);
    CHECK(covers());
    CHECK(kind_of("print") == LUA_BUILTIN);
    CHECK(kind_of("b\"") == LUA_STRING);
    CHECK(kind_of("nullptr") == LUA_CONSTANT);
    CHECK(kind_of("go") == LUA_CALL);
}

TEST(directives) {
    CHECK(lex("  #include <endbullet.hpp> // the engine", 0) == 0);
    CHECK(covers());
    CHECK(kind_of("#include") == LUA_KEYWORD);
    CHECK(kind_of("<endbullet") == LUA_STRING);
    CHECK(kind_of("engine") == LUA_COMMENT);
    CHECK(lex("#define TWICE(x) \\", 0) == 4);
    CHECK(kind_of("TWICE") == LUA_CALL);
    CHECK(lex("    (x + x)", 4) == 0);
    CHECK(covers());
}

TEST(over_several_lines) {
    CHECK(lex("int a; /* starts", 0) == 1);
    CHECK(lex("in it", 1) == 1);
    CHECK(kind_of("in it") == LUA_COMMENT);
    CHECK(lex("ends */ return", 1) == 0);
    CHECK(covers());
    CHECK(kind_of("return") == LUA_KEYWORD);
    CHECK(lex("auto s = R\"x(one \" line", 0) == 2);
    CHECK(kind_of("line") == LUA_STRING);
    CHECK(lex("two)x\"; if", 2) == 0);
    CHECK(kind_of("two") == LUA_STRING);
    CHECK(kind_of("if") == LUA_KEYWORD);
    CHECK(lex("// goes on \\", 0) == 3);
    CHECK(lex("here", 3) == 0);
    CHECK(kind_of("here") == LUA_COMMENT);
    CHECK(lex("auto t = R\"(one line)\"; if", 0) == 0);
    CHECK(kind_of("if") == LUA_KEYWORD);
}

TEST(ends_that_are_missing) {
    CHECK(lex("\"open", 0) == 0); CHECK(covers());
    CHECK(lex("\"open\\", 0) == 0); CHECK(covers());
    CHECK(lex("R\"", 0) == 2); CHECK(covers());
    CHECK(lex("#", 0) == 0); CHECK(covers());
    CHECK(lex("#include <a", 0) == 0); CHECK(covers());
    CHECK(lex("1e", 0) == 0); CHECK(covers());
    CHECK(lex("1e+", 0) == 0); CHECK(covers());
    CHECK(lex("", 0) == 0);
    text = "a \"b\" c \"d\" e";
    CppLex_Line(text, (int)strlen(text), 0, spans, 2, &count);
    CHECK(count == 2 && covers());
}

int main(void) {
    RUN(words_numbers_and_strings);
    RUN(directives);
    RUN(over_several_lines);
    RUN(ends_that_are_missing);
    return TEST_RESULT();
}
