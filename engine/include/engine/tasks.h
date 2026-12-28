#ifndef ENGINE_TASKS_H
#define ENGINE_TASKS_H
#include <stdbool.h>
#include <stddef.h>

// Background tasks: long work that runs over many frames on its own threads.
//
// The job system (jobs.h) is for work that finishes inside the frame. A task is for work that takes
// longer (a world simulation step, a map generator, a big search): it runs on separate task threads
// (two by default), so it never holds up the jobs the frame waits for, and the game checks on it later.
//
// A task is a named function that is called again and again, a step at a time, until it says it is done.
// Keep a step short (a few milliseconds up to a second); the host can only stop a task between steps.
//
//   static bool Simulate(void *data, TaskContext *ctx) {      // data: the task's own copy of what Task_Start was given
//       Sim *s = data;
//       advance(s, 1000);                                      // one slice of the work
//       Task_SetProgress(ctx, (float)s->done / s->total);
//       return s->done >= s->total;                            // true: finished; false: call me again
//   }
//
//   Tasks_Register("simulate", Simulate);                      // in start() AND in reloaded()
//   Sim init = { ... };
//   Task t = Task_Start("simulate", &init, sizeof init);
//   ... each frame: if (Task_State(t) == TASK_DONE) { Sim result; Task_Result(t, &result, sizeof result); Task_Release(t); }
//
// A task's function is looked up by name at every step, and its data lives in the host (a copy), so a
// hot reload of the game is safe: before it unloads the library the host calls Tasks_Pause, which waits
// for the steps that are running to end and holds the rest; the game registers its functions again in
// reloaded(); the host then calls Tasks_Resume and the tasks go on where they were. A task whose name
// is not registered again is cancelled.
//
// Without Tasks_Init the threads start at the first Task_Start. Tasks never touch the World, scripts
// or the renderer by themselves: they work on their own data (or on data the game keeps still while
// they run). Task_Result reads that data once the task is done.

typedef int Task;                              // 0 is no task
typedef struct TaskContext TaskContext;
typedef bool (*TaskFn)(void *data, TaskContext *ctx);      // true when the work is finished

typedef enum { TASK_NONE, TASK_RUNNING, TASK_DONE, TASK_CANCELLED } TaskState;    // NONE: never started, or released

void Tasks_Init(int threads);                  // optional: how many task threads (0 = 2)
void Tasks_Shutdown(void);                     // cancels what is left, waits for the steps, stops the threads

void Tasks_Register(const char *name, TaskFn fn);          // at most 64 names; registering a name again replaces it
Task Task_Start(const char *name, const void *data, size_t size);       // copies data; 0 if the name is not registered or there is no room (256 tasks)

TaskState Task_State(Task t);
float     Task_Progress(Task t);               // 0 to 1, as the task last set it
bool      Task_Cancel(Task t);                 // asks it to stop; it stops at the end of its current step
bool      Task_Wait(Task t, int timeout_ms);   // true when it is no longer running (-1: wait for as long as it takes)
bool      Task_Result(Task t, void *out, size_t size);     // copies the task's data out, once it is TASK_DONE
void      Task_Release(Task t);                // forgets a finished (or cancelled) task; a running one is cancelled and waited for

// Inside a task function
bool Task_Cancelled(const TaskContext *ctx);   // cancelling was asked: return true soon
void Task_SetProgress(TaskContext *ctx, float progress);

// The host, around a hot reload of the game library
bool Tasks_Pause(int timeout_ms);              // stops steps from starting and waits for the running ones; false if they did not end in time (nothing is paused then)
void Tasks_Resume(void);
int  Tasks_Running(void);                      // tasks not done yet

#endif
