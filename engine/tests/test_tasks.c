#include "test.h"
#include "engine/tasks.h"
#include <raylib.h>
#include <string.h>

typedef struct { int steps, total; int ms; } Work;

static bool Count(void *d, TaskContext *ctx) {
    Work *w = d;
    if (w->ms) WaitTime(w->ms / 1000.0);
    w->steps++;
    Task_SetProgress(ctx, (float)w->steps / (float)w->total);
    return w->steps >= w->total;
}

static bool Forever(void *d, TaskContext *ctx) {
    (void)d;
    while (!Task_Cancelled(ctx)) WaitTime(0.001);
    return true;
}

TEST(a_task_runs_in_steps_and_hands_back_its_data) {
    Tasks_Register("count", Count);
    Work w = { 0, 5, 0 };
    Task t = Task_Start("count", &w, sizeof w);
    CHECK(t != 0);
    CHECK(Task_Wait(t, 5000));
    CHECK(Task_State(t) == TASK_DONE);
    Work out = { 0 };
    CHECK(Task_Result(t, &out, sizeof out));
    CHECK_EQ_INT(out.steps, 5);
    CHECK_NEAR(Task_Progress(t), 1.0f, 1e-6);
    Task_Release(t);
    CHECK(Task_State(t) == TASK_NONE);
    CHECK(Task_Start("nobody", NULL, 0) == 0);
}

TEST(a_task_can_be_cancelled) {
    Tasks_Register("forever", Forever);
    Task t = Task_Start("forever", NULL, 0);
    WaitTime(0.02);
    CHECK(Task_State(t) == TASK_RUNNING);
    CHECK(Task_Cancel(t));
    CHECK(Task_Wait(t, 5000));
    CHECK(Task_State(t) == TASK_CANCELLED);
    Task_Release(t);
    Task_Release(Task_Start("forever", NULL, 0));          // releasing a running one cancels it
    CHECK_EQ_INT(Tasks_Running(), 0);
}

TEST(a_long_task_does_not_stop_the_frames) {
    Tasks_Register("count", Count);
    Work w = { 0, 1, 400 };                                  // one step of 0.4 s
    Task t = Task_Start("count", &w, sizeof w);
    double worst = 0, last = GetTime();
    for (int i = 0; i < 30; i++) {                           // frames of about 10 ms meanwhile
        WaitTime(0.01);
        double now = GetTime();
        if (now - last > worst) worst = now - last;
        last = now;
    }
    CHECK(worst < 0.1);
    CHECK(Task_Wait(t, 5000));
    CHECK(Task_State(t) == TASK_DONE);
    Task_Release(t);
}

TEST(a_task_survives_a_reload) {
    Tasks_Register("count", Count);
    Work w = { 0, 40, 5 };                                   // 40 steps of 5 ms
    Task t = Task_Start("count", &w, sizeof w);
    WaitTime(0.03);
    CHECK(Tasks_Pause(2000));                                // the running step ends; the library could be unloaded now
    WaitTime(0.05);                                          // nothing moves while paused
    CHECK(Task_State(t) == TASK_RUNNING);
    Tasks_Resume();                                          // (not registered again: cancelled)
    CHECK(Task_State(t) == TASK_CANCELLED);
    Task_Release(t);
    Tasks_Register("count", Count);
    t = Task_Start("count", &w, sizeof w);
    WaitTime(0.03);
    CHECK(Tasks_Pause(2000));
    Tasks_Register("count", Count);                          // reloaded(): registered again
    Tasks_Resume();
    CHECK(Task_Wait(t, 5000));
    CHECK(Task_State(t) == TASK_DONE);
    Work out;
    CHECK(Task_Result(t, &out, sizeof out));
    CHECK(out.steps >= 40);
    Task_Release(t);
}

TEST(pausing_gives_up_when_a_step_is_too_long) {
    Tasks_Register("count", Count);
    Work w = { 0, 1, 300 };
    Task t = Task_Start("count", &w, sizeof w);
    WaitTime(0.05);
    CHECK(!Tasks_Pause(10));                                 // mid-step: nothing is paused, the host tries again later
    CHECK(Task_Wait(t, 5000));
    CHECK(Tasks_Pause(1000));
    Tasks_Register("count", Count);
    Tasks_Resume();
    Task_Release(t);
}

int main(void) {
    RUN(a_task_runs_in_steps_and_hands_back_its_data);
    RUN(a_task_can_be_cancelled);
    RUN(a_long_task_does_not_stop_the_frames);
    RUN(a_task_survives_a_reload);
    RUN(pausing_gives_up_when_a_step_is_too_long);
    Tasks_Shutdown();
    return TEST_RESULT();
}
