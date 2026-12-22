// Tests for crash reports (engine/crash.h) and the version number (engine/version.h).
#include "test.h"
#include "engine/crash.h"
#include "engine/log.h"
#include "engine/version.h"
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
  #include <unistd.h>
  #include <sys/wait.h>
  #include <dirent.h>
  #include <signal.h>
#else
  #include <process.h>
#endif

static char dir[256];

static char *slurp(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    static char buf[16384];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    buf[n] = 0;
    fclose(f);
    return buf;
}

TEST(version_is_set) {
    CHECK(strlen(EB_VERSION_STRING) >= 5);
    char want[32];
    snprintf(want, sizeof want, "%d.%d.%d", EB_VERSION_MAJOR, EB_VERSION_MINOR, EB_VERSION_PATCH);
    CHECK(strcmp(want, EB_VERSION_STRING) == 0);
}

TEST(a_report_has_the_version_the_reason_and_the_log) {
    CHECK(Crash_Folder() != NULL);
    Log_Info("something before the problem");
    const char *path = Crash_WriteReport("test reason");
    CHECK(path != NULL);
    char *text = path ? slurp(path) : NULL;
    CHECK(text != NULL);
    if (!text) return;
    CHECK(strstr(text, EB_VERSION_STRING) != NULL);
    CHECK(strstr(text, "test reason") != NULL);
    CHECK(strstr(text, "Backtrace") != NULL);
    CHECK(strstr(text, "something before the problem") != NULL);
}

#ifndef _WIN32
TEST(a_real_crash_writes_a_report) {
    pid_t pid = fork();
    if (pid == 0) {
        Log_Info("about to crash");
        *(volatile int *)0 = 1;
        _exit(0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV);   // ends the way it would have
    int found = 0;
    DIR *d = opendir(dir);
    for (struct dirent *e = d ? readdir(d) : NULL; e; e = readdir(d)) {
        if (strncmp(e->d_name, "crash-", 6) != 0) continue;
        char path[512];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        char *text = slurp(path);
        if (text && strstr(text, "Segmentation fault") && strstr(text, "about to crash")) found = 1;
    }
    if (d) closedir(d);
    CHECK(found);
}
#endif

int main(void) {
#ifdef _WIN32
    _putenv("EB_NO_DIALOG=1");
    const char *tmp = getenv("TEMP");
    snprintf(dir, sizeof dir, "%s/eb_crash_test_%d", tmp ? tmp : ".", _getpid());
#else
    setenv("EB_NO_DIALOG", "1", 1);
    snprintf(dir, sizeof dir, "/tmp/eb_crash_test_%d", (int)getpid());
#endif
    Crash_Install("EndBullet Test", dir);
    RUN(version_is_set);
    RUN(a_report_has_the_version_the_reason_and_the_log);
#ifndef _WIN32
    RUN(a_real_crash_writes_a_report);
#endif
    return TEST_RESULT();
}
