# Background tasks

`tasks.h` runs work that takes longer than a frame on its own threads (two by default), so it never holds up the frame or the job system (`jobs.h` is for work that finishes inside the frame).

A task is a named function that is called again and again, one step at a time, until it returns true:

```c
static bool Simulate(void *data, TaskContext *ctx) {
    Sim *s = data;                       // the task's own copy of what Task_Start was given
    advance(s, 1000);                    // one slice of the work: a few ms to about a second
    Task_SetProgress(ctx, (float)s->done / s->total);
    return s->done >= s->total;          // true: finished
}

Tasks_Register("simulate", Simulate);    // in start() and again in reloaded()
Task t = Task_Start("simulate", &init, sizeof init);
// each frame
if (Task_State(t) == TASK_DONE) { Sim out; Task_Result(t, &out, sizeof out); Task_Release(t); }
```

`Task_Cancel` stops a task at the end of its current step (`Task_Cancelled(ctx)` lets a long step stop sooner). `Task_Wait(t, ms)` waits, `Task_Progress` reads the 0 to 1 value.

**Hot reload.** The function is looked up by name at every step and the data is a copy kept by the host, so nothing in a task points into the game library. Before the editor swaps the library it calls
`Tasks_Pause`, which waits for the running steps to end (if one is too long, the swap is tried again on the next look) and clears the registered names; `reloaded()` registers them again, and
`Tasks_Resume` lets the tasks go on where they were. A task whose name was not registered again is cancelled.

Tasks must not touch the World, scripts or the renderer unless the game keeps those still; they work on their own data. Up to 256 tasks and 64 names.
