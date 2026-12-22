// Tests for external_editor.c: command templates become arguments, and Lua error messages
// give their file and line.
#include "test.h"
#include "app/external_editor.h"
#include <string.h>

TEST(args) {
    char buf[256], *argv[8];
    int n = ExternalEditor_Args("code -g {file}:{line}", "/p/a b.lua", 12, buf, sizeof buf, argv, 8);
    CHECK_EQ_INT(n, 3);
    CHECK(strcmp(argv[0], "code") == 0);
    CHECK(strcmp(argv[1], "-g") == 0);
    CHECK(strcmp(argv[2], "/p/a b.lua:12") == 0);
    CHECK(argv[3] == NULL);

    n = ExternalEditor_Args("  \"my editor\"  -n{line} ", "f.lua", 0, buf, sizeof buf, argv, 8);
    CHECK_EQ_INT(n, 3);                             // no {file}: it goes last; no line: 1
    CHECK(strcmp(argv[0], "my editor") == 0);
    CHECK(strcmp(argv[1], "-n1") == 0);
    CHECK(strcmp(argv[2], "f.lua") == 0);

    CHECK_EQ_INT(ExternalEditor_Args("", "f.lua", 3, buf, sizeof buf, argv, 8), 0);
    CHECK_EQ_INT(ExternalEditor_Args("a b c d", "f.lua", 3, buf, sizeof buf, argv, 4), 0);   // too many
    CHECK_EQ_INT(ExternalEditor_Args("edit {file}", "f.lua", 3, buf, 8, argv, 8), 0);       // too long
}

TEST(locations) {
    char path[128];
    int line = 0;
    CHECK(ExternalEditor_FindLocation("assets/scripts/spin.lua:14: attempt to index a nil value", path, sizeof path, &line));
    CHECK(strcmp(path, "assets/scripts/spin.lua") == 0);
    CHECK_EQ_INT(line, 14);
    CHECK(ExternalEditor_FindLocation("[string \"x\"]: in @...ts/long.lua:3: oops", path, sizeof path, &line));
    CHECK(strcmp(path, "...ts/long.lua") == 0);
    CHECK_EQ_INT(line, 3);
    CHECK(ExternalEditor_FindLocation("assets/a.js:7: TypeError: b.lua:9: x", path, sizeof path, &line));
    CHECK(strcmp(path, "assets/a.js") == 0);
    CHECK_EQ_INT(line, 7);
    CHECK(!ExternalEditor_FindLocation("a.json:7: x", path, sizeof path, &line));
    CHECK(!ExternalEditor_FindLocation("console:1: syntax error", path, sizeof path, &line));
    CHECK(!ExternalEditor_FindLocation("a.lua:x: no", path, sizeof path, &line));
    CHECK(!ExternalEditor_FindLocation(NULL, path, sizeof path, &line));
}

int main(void) {
    RUN(args);
    RUN(locations);
    return TEST_RESULT();
}
