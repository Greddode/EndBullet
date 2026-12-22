// Tests for toolchains.c: finding a tool on PATH and in EndBullet's own folder.
#include "test.h"
#include "app/toolchains.h"
#include "engine/savefile.h"
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define EXE ".exe"
#define SEP ";"
#else
#define EXE ""
#define SEP ":"
#endif

static void touch(const char *path) {
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f) fclose(f);
}

TEST(path_first_then_our_folder) {
    CHECK(SaveFile_MakeFolder("toolchains_test/own"));
    CHECK(SaveFile_MakeFolder("toolchains_test/ours/cmake/bin"));
    const char *path = "toolchains_test/none" SEP "toolchains_test/own";
    ToolStatus s = Toolchains_Find(TOOL_CMAKE, path, "toolchains_test/nothing");
    CHECK(!s.found && !s.ours && !s.path[0]);

    touch("toolchains_test/ours/cmake/bin/cmake" EXE);
    s = Toolchains_Find(TOOL_CMAKE, path, "toolchains_test/ours");
    CHECK(s.found && s.ours);
    // added to PATH, it still counts as ours
    s = Toolchains_Find(TOOL_CMAKE, "toolchains_test/ours/cmake/bin", "toolchains_test/ours");
    CHECK(s.found && s.ours);

    touch("toolchains_test/own/cmake" EXE);
    s = Toolchains_Find(TOOL_CMAKE, path, "toolchains_test/ours");
    CHECK(s.found && !s.ours);
    CHECK(strcmp(s.path, "toolchains_test/own/cmake" EXE) == 0);
    remove("toolchains_test/own/cmake" EXE);
    remove("toolchains_test/ours/cmake/bin/cmake" EXE);
}

TEST(any_compiler_will_do) {
    CHECK(SaveFile_MakeFolder("toolchains_test/cc"));
    touch("toolchains_test/cc/clang" EXE);
    ToolStatus s = Toolchains_Find(TOOL_COMPILER, "toolchains_test/cc", "");
    CHECK(s.found && !s.ours);
    remove("toolchains_test/cc/clang" EXE);
}

int main(void) {
    RUN(path_first_then_our_folder);
    RUN(any_compiler_will_do);
    return TEST_RESULT();
}
