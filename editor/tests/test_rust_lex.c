// Rust highlighting (editor/script/rust_lex.c)
#include "test.h"
#include "script/lua_lex.h"
#include <stdbool.h>
#include <string.h>

static LuaSpan spans[64];
static int count;
static const char *text;

static int lex(const char *line, int state) { text = line; return RustLex_Line(line, (int)strlen(line), state, spans, 64, &count); }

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
    CHECK(lex("let x: f32 = 0x1F + 3.5e-2 + 1_000u32; // note", 0) == 0);
    CHECK(covers());
    CHECK(kind_of("let") == LUA_KEYWORD);
    CHECK(kind_of("x:") == LUA_TEXT);
    CHECK(kind_of("f32") == LUA_BUILTIN);
    CHECK(kind_of("0x1F") == LUA_NUMBER);
    CHECK(kind_of("-2") == LUA_NUMBER);
    CHECK(kind_of("000u32") == LUA_NUMBER);
    CHECK(kind_of("note") == LUA_COMMENT);
    lex("log!(\"a\\\"b\", None); if a != b { world.get::<Transform>(e) } go(1..5)", 0);
    CHECK(covers());
    CHECK(kind_of("log!") == LUA_BUILTIN);
    CHECK(kind_of("b\"") == LUA_STRING);
    CHECK(kind_of("None") == LUA_CONSTANT);
    CHECK(kind_of("a !=") == LUA_TEXT);
    CHECK(kind_of("get") == LUA_CALL);
    CHECK(kind_of("go") == LUA_CALL);
    CHECK(kind_of("..5") == LUA_TEXT);
    CHECK(kind_of("5)") == LUA_NUMBER);
}

TEST(characters_lifetimes_and_attributes) {
    lex("fn f<'a>(c: &'a str) { 'x'; '\\n'; '\\''; '\xc3\xa9'; r#type }", 0);
    CHECK(covers());
    CHECK(kind_of("'a>") == LUA_KEYWORD);
    CHECK(kind_of("'x'") == LUA_STRING);
    CHECK(kind_of("'\\''") == LUA_STRING);
    CHECK(kind_of("\xa9") == LUA_STRING);
    CHECK(kind_of("r#type") == LUA_TEXT);
    lex("#[derive(Clone, Copy)] struct A;", 0);
    CHECK(kind_of("Clone") == LUA_KEYWORD);
    CHECK(kind_of("A;") == LUA_TEXT);
}

TEST(over_several_lines) {
    int s = lex("a /* one /* two */ still", 0);
    CHECK(s != 0 && kind_of("still") == LUA_COMMENT);
    CHECK(lex("ends */ return", s) == 0);
    CHECK(covers());
    CHECK(kind_of("return") == LUA_KEYWORD);
    s = lex("let s = \"starts", 0);
    CHECK(s != 0 && lex("goes on", s) == s);
    CHECK(lex("ends\"; let", s) == 0);
    CHECK(kind_of("let") == LUA_KEYWORD);
    s = lex("let s = r#\"a \" b", 0);
    CHECK(s != 0 && kind_of("b") == LUA_STRING);
    CHECK(lex("c \" d \"#; let", s) == 0);
    CHECK(kind_of("d ") == LUA_STRING);
    CHECK(kind_of("let") == LUA_KEYWORD);
}

TEST(ends_that_are_missing) {
    static const char *const lines[] = { "'", "'\\", "'a", "\"a\\", "r#", "r#\"", "#[", "1.", "1e", "1e+", "/", "/*", "br", "" };
    for (int i = 0; i < (int)(sizeof lines / sizeof *lines); i++) { lex(lines[i], 0); CHECK(covers()); }
    text = "a \"b\" c \"d\" e";
    RustLex_Line(text, (int)strlen(text), 0, spans, 2, &count);
    CHECK(count == 2 && covers());
}

int main(void) {
    RUN(words_numbers_and_strings);
    RUN(characters_lifetimes_and_attributes);
    RUN(over_several_lines);
    RUN(ends_that_are_missing);
    return TEST_RESULT();
}
