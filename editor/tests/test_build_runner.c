// Tests for build_runner.c: a command runs in the background, in the folder asked for, and
// ends as it says it did.
#include "test.h"
#include "app/build_runner.h"
#include "engine/savefile.h"
#include <stdio.h>
#include <time.h>

#ifdef _WIN32
#define SLOW "ping -n 20 127.0.0.1 >NUL"
#else
#define SLOW "sleep 19"
#endif

static BuildState run(const char *command) {
    CHECK(Build_Start(command, "build_runner_test"));
    BuildState s;
    time_t end = time(NULL) + 30;
    while ((s = Build_Poll()) == BUILD_RUNNING && time(NULL) < end) {}
    return s;
}

static bool exists(const char *path) {
    FILE *f = fopen(path, "r");
    if (f) fclose(f);
    return f != NULL;
}

TEST(runs_in_the_folder_and_reports_the_end) {
    CHECK(SaveFile_MakeFolder("build_runner_test"));
    remove("build_runner_test/made here.txt");
    CHECK_EQ_INT(run("echo one && echo two > \"made here.txt\""), BUILD_OK);
    CHECK(exists("build_runner_test/made here.txt"));
    CHECK_EQ_INT(run("exit 3"), BUILD_FAILED);
    BuildState last = BUILD_IDLE;
    CHECK(Build_TakeFinished(&last));
    CHECK_EQ_INT(last, BUILD_FAILED);
}

TEST(does_not_wait_and_can_be_stopped) {
    time_t began = time(NULL);
    CHECK(Build_Start(SLOW, "build_runner_test"));
    CHECK_EQ_INT(Build_Poll(), BUILD_RUNNING);
    CHECK(!Build_Start("exit 0", "build_runner_test"));   // one at a time
    Build_Stop();
    CHECK_EQ_INT(Build_Poll(), BUILD_IDLE);
    CHECK(time(NULL) - began < 10);
}

int main(void) {
    RUN(runs_in_the_folder_and_reports_the_end);
    RUN(does_not_wait_and_can_be_stopped);
    return TEST_RESULT();
}
