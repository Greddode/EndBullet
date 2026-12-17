// Tests for Lua highlighting (editor/lua_lex.c): kinds of words, strings, numbers, comments,
// and long brackets carried over lines.
#include "test.h"
#include "script/lua_lex.h"
#include <stdbool.h>
#include <string.h>

static LuaSpan spans[64];
static int count;

static int lex(const char *line, int state) { return LuaLex_Line(line, (int)strlen(line), state, spans, 64, &count); }

// The kind of the span holding byte i
static LuaKind kind_at(int i) {
    for (int k = 0; k < count; k++) if (i >= spans[k].start && i < spans[k].start + spans[k].len) return spans[k].kind;
    return LUA_KIND_COUNT;
}

static bool covers(const char *line) {
    int at = 0;
    for (int k = 0; k < count; k++) { if (spans[k].start != at) return false; at += spans[k].len; }
    return at == (int)strlen(line);
}

TEST(words_numbers_and_strings) {
    const char *l = "local x = print(self, 0x1F, 3.5e-2, \"a\\\"b\", 'c') -- note";
    CHECK(lex(l, 0) == 0);
    CHECK(covers(l));
    CHECK(kind_at(0) == LUA_KEYWORD);                   // local
    CHECK(kind_at(6) == LUA_TEXT);                      // x
    CHECK(kind_at(10) == LUA_BUILTIN);                  // print
    CHECK(kind_at(16) == LUA_BUILTIN);                  // self
    CHECK(kind_at(22) == LUA_NUMBER);                   // 0x1F
    CHECK(kind_at(28) == LUA_NUMBER);                   // 3.5e-2 (with its '-')
    CHECK(kind_at(32) == LUA_NUMBER);
    CHECK(kind_at(36) == LUA_STRING);                   // "a\"b" stays one string
    CHECK(kind_at(41) == LUA_STRING);
    CHECK(kind_at(44) == LUA_STRING);                   // 'c'
    CHECK(kind_at(52) == LUA_COMMENT);
    lex("function M.update(self, dt) return nil end", 0);
    CHECK(kind_at(0) == LUA_KEYWORD);
    CHECK(kind_at(11) == LUA_CALL);                     // update(
    CHECK(kind_at(9) == LUA_TEXT);                      // M
    CHECK(kind_at(35) == LUA_CONSTANT);                 // nil
    lex("s = \"open", 0);                               // an unclosed string ends with the line
    CHECK(kind_at(8) == LUA_STRING);
}

TEST(long_strings_and_comments_carry_over) {
    int st = lex("x = [==[ one", 0);
    CHECK(st == 2 + 2 * 2);
    CHECK(kind_at(4) == LUA_STRING);
    st = lex("]] still ]=] in", st);                    // other levels do not close it
    CHECK(st == 6);
    CHECK(kind_at(0) == LUA_STRING);
    st = lex("end ]==] y = 1", st);
    CHECK(st == 0);
    CHECK(kind_at(0) == LUA_STRING);
    CHECK(kind_at(9) == LUA_TEXT);
    CHECK(kind_at(13) == LUA_NUMBER);
    st = lex("a --[[ start", 0);
    CHECK(st == 3);
    CHECK(kind_at(2) == LUA_COMMENT);
    st = lex("still", st);
    CHECK(st == 3 && kind_at(0) == LUA_COMMENT);
    st = lex("]] if", st);
    CHECK(st == 0);
    CHECK(kind_at(3) == LUA_KEYWORD);
    st = lex("--[[ closed ]] local", 0);
    CHECK(st == 0);
    CHECK(kind_at(15) == LUA_KEYWORD);
    st = lex("-- [[ not long", 0);                      // a space: a line comment
    CHECK(st == 0);
}

TEST(a_full_span_list_takes_the_rest) {
    const char *l = "1 + 2 + 3 + 4";           // seven spans
    LuaLex_Line(l, (int)strlen(l), 0, spans, 2, &count);
    CHECK(count == 2);
    CHECK(spans[1].start + spans[1].len == (int)strlen(l));
    lex("", 0);
    CHECK(count == 0);
}

int main(void) {
    RUN(words_numbers_and_strings);
    RUN(long_strings_and_comments_carry_over);
    RUN(a_full_span_list_takes_the_rest);
    return TEST_RESULT();
}
