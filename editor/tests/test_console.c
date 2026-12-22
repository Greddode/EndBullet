// Tests for the console line (editor/console.c): expressions print their values,
// statements run, errors fail, odd brackets survive, and the history walks.
#include "test.h"
#include "app/console.h"
#include "engine/ecs.h"
#include "engine/log.h"
#include <stdio.h>
#include <string.h>

static char last[256];
static int  errors;
static void hook(LogLevel level, const char *text, void *user) {
    (void)user;
    if (level == LOG_LEVEL_ERROR) errors++;
    snprintf(last, sizeof last, "%s", text);
}

static ScriptVM *vm_new(World **world) {
    *world = World_Create();
    return ScriptVM_Create(*world, NULL);
}

TEST(expressions_print_and_statements_run) {
    World *world; ScriptVM *vm = vm_new(&world);
    Log_SetHook(hook, NULL);
    CHECK(Console_Run(vm, "1 + 2"));
    CHECK(strcmp(last, "3") == 0);
    CHECK(Console_Run(vm, "x = 40"));
    CHECK(strcmp(last, "> x = 40") == 0);        // nothing printed
    CHECK(Console_Run(vm, "x + 2, 'a'"));
    CHECK(strcmp(last, "42\ta") == 0);
    errors = 0;
    CHECK(!Console_Run(vm, "error('boom')"));
    CHECK(errors == 1);
    CHECK(!Console_Run(vm, "this is not lua"));
    CHECK(Console_Run(vm, "s = ']]' .. ']=]' .. ']==]'"));
    CHECK(Console_Run(vm, "#s"));
    CHECK(strcmp(last, "9") == 0);
    CHECK(!Console_Run(NULL, "1"));              // not playing
    CHECK(!Console_Run(vm, "   "));
    Log_SetHook(NULL, NULL);
    ScriptVM_Destroy(vm);
    World_Destroy(world);
}

TEST(history_walks_and_skips_repeats) {
    Console_ClearHistory();
    Console_Run(NULL, "a");
    Console_Run(NULL, "b");
    Console_Run(NULL, "b");
    CHECK(Console_HistoryCount() == 2);
    CHECK(strcmp(Console_Recall(-1), "b") == 0);
    CHECK(strcmp(Console_Recall(-1), "a") == 0);
    CHECK(strcmp(Console_Recall(-1), "a") == 0);  // stays at the oldest
    CHECK(strcmp(Console_Recall(+1), "b") == 0);
    CHECK(strcmp(Console_Recall(+1), "") == 0);   // back to the empty line
}

int main(void) {
    RUN(expressions_print_and_statements_run);
    RUN(history_walks_and_skips_repeats);
    return TEST_RESULT();
}
