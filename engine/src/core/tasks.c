#include "engine/tasks.h"
#include "engine/log.h"
#include "engine/thread.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <raylib.h>

#define MAX_TASKS 256
#define MAX_NAMES 64
#define MAX_THREADS 8

typedef struct {
    int        id;
    char       name[32];
    void      *data;
    size_t     size;
    TaskState  state;                  // guarded by the lock
    bool       stepping;               // a thread is inside a step of it
    bool       cancel;
    atomic_int progress_bits;
} TaskRec;

struct TaskContext { TaskRec *t; };

static struct {
    Mutex lock;
    ConditionVariable work, changed;   // work: a task can be stepped; changed: a step ended, a task finished, or pause/resume
    bool inited, stopping, paused;
    int  threads_n, next_id, running_steps, rr;
    Thread threads[MAX_THREADS];
    TaskRec *tasks[MAX_TASKS];
    struct { char name[32]; TaskFn fn; } names[MAX_NAMES];
} T;

static TaskFn find_fn(const char *name) {
    for (int i = 0; i < MAX_NAMES; i++) if (T.names[i].name[0] && strcmp(T.names[i].name, name) == 0) return T.names[i].fn;
    return NULL;
}

static TaskRec *find_task(Task id) {
    for (int i = 0; i < MAX_TASKS; i++) if (T.tasks[i] && T.tasks[i]->id == id) return T.tasks[i];
    return NULL;
}

// Under the lock: the next task that may be stepped, round robin
static TaskRec *pick(void) {
    for (int k = 0; k < MAX_TASKS; k++) {
        int i = (T.rr + k) % MAX_TASKS;
        TaskRec *t = T.tasks[i];
        if (t && t->state == TASK_RUNNING && !t->stepping) { T.rr = i + 1; return t; }
    }
    return NULL;
}

static void worker(void *arg) {
    (void)arg;
    Mutex_Lock(&T.lock);
    for (;;) {
        TaskRec *t = NULL;
        while (!T.stopping && (T.paused || !(t = pick()))) ConditionVariable_Wait(&T.work, &T.lock);
        if (T.stopping) break;
        TaskFn fn = find_fn(t->name);
        if (!fn || t->cancel) { t->state = TASK_CANCELLED; ConditionVariable_Broadcast(&T.changed); continue; }
        t->stepping = true;
        T.running_steps++;
        Mutex_Unlock(&T.lock);
        TaskContext ctx = { t };
        bool finished = fn(t->data, &ctx);
        Mutex_Lock(&T.lock);
        t->stepping = false;
        T.running_steps--;
        if (t->cancel) t->state = TASK_CANCELLED;
        else if (finished) { t->state = TASK_DONE; atomic_store(&t->progress_bits, 0x3f800000); }
        ConditionVariable_Broadcast(&T.changed);
    }
    Mutex_Unlock(&T.lock);
}

static void start_threads(int n) {              // under the lock; threads wait for it
    if (n <= 0) n = 2;
    if (n > MAX_THREADS) n = MAX_THREADS;
    for (; T.threads_n < n; T.threads_n++) if (!Thread_Create(&T.threads[T.threads_n], worker, NULL)) break;
}

// The lock is created on first use. Tasks are started from the main thread, so this is not racy in practice.
void Tasks_Init(int threads) {
    if (!T.inited) { Mutex_Init(&T.lock); ConditionVariable_Init(&T.work); ConditionVariable_Init(&T.changed); T.inited = true; T.next_id = 1; }
    Mutex_Lock(&T.lock);
    start_threads(threads);
    Mutex_Unlock(&T.lock);
}

void Tasks_Shutdown(void) {
    if (!T.inited) return;
    Mutex_Lock(&T.lock);
    T.stopping = true;
    for (int i = 0; i < MAX_TASKS; i++) if (T.tasks[i]) T.tasks[i]->cancel = true;
    ConditionVariable_Broadcast(&T.work);
    Mutex_Unlock(&T.lock);
    for (int i = 0; i < T.threads_n; i++) Thread_Join(&T.threads[i]);
    for (int i = 0; i < MAX_TASKS; i++) if (T.tasks[i]) { free(T.tasks[i]->data); free(T.tasks[i]); T.tasks[i] = NULL; }
    T.threads_n = 0;
    memset(T.names, 0, sizeof T.names);
    T.stopping = T.paused = false;
    T.running_steps = 0;
}

void Tasks_Register(const char *name, TaskFn fn) {
    if (!name || !*name || !fn || strlen(name) >= sizeof T.names[0].name) return;
    if (!T.inited) { Tasks_Init(0); }
    Mutex_Lock(&T.lock);
    int slot = -1;
    for (int i = 0; i < MAX_NAMES; i++) {
        if (T.names[i].name[0] && strcmp(T.names[i].name, name) == 0) { slot = i; break; }
        if (!T.names[i].name[0] && slot < 0) slot = i;
    }
    if (slot >= 0) { snprintf(T.names[slot].name, sizeof T.names[slot].name, "%s", name); T.names[slot].fn = fn; }
    else Log_Error("Tasks_Register: no room for \"%s\"", name);
    Mutex_Unlock(&T.lock);
}

Task Task_Start(const char *name, const void *data, size_t size) {
    if (!name || !*name) return 0;
    if (!T.inited) Tasks_Init(0);
    Mutex_Lock(&T.lock);
    if (T.threads_n == 0) start_threads(0);
    Task id = 0;
    int slot = -1;
    for (int i = 0; i < MAX_TASKS; i++) if (!T.tasks[i]) { slot = i; break; }
    if (slot >= 0 && find_fn(name) && !T.stopping) {
        TaskRec *t = calloc(1, sizeof *t);
        void *copy = size ? malloc(size) : NULL;
        if (t && (copy || !size)) {
            if (size) memcpy(copy, data, size);
            t->id = id = T.next_id++;
            snprintf(t->name, sizeof t->name, "%s", name);
            t->data = copy; t->size = size; t->state = TASK_RUNNING;
            T.tasks[slot] = t;
            ConditionVariable_Signal(&T.work);
        } else { free(t); free(copy); }
    }
    Mutex_Unlock(&T.lock);
    return id;
}

TaskState Task_State(Task id) {
    if (!T.inited) return TASK_NONE;
    Mutex_Lock(&T.lock);
    TaskRec *t = find_task(id);
    TaskState s = t ? t->state : TASK_NONE;
    Mutex_Unlock(&T.lock);
    return s;
}

float Task_Progress(Task id) {
    if (!T.inited) return 0;
    Mutex_Lock(&T.lock);
    TaskRec *t = find_task(id);
    float f = 0;
    if (t) { int b = atomic_load(&t->progress_bits); memcpy(&f, &b, sizeof f); }
    Mutex_Unlock(&T.lock);
    return f;
}

bool Task_Cancel(Task id) {
    if (!T.inited) return false;
    Mutex_Lock(&T.lock);
    TaskRec *t = find_task(id);
    bool ok = t && t->state == TASK_RUNNING;
    if (ok) {
        t->cancel = true;
        if (!t->stepping) { t->state = TASK_CANCELLED; ConditionVariable_Broadcast(&T.changed); }
    }
    Mutex_Unlock(&T.lock);
    return ok;
}

bool Task_Wait(Task id, int timeout_ms) {
    if (!T.inited) return true;
    Mutex_Lock(&T.lock);
    double end = GetTime() + (timeout_ms >= 0 ? timeout_ms / 1000.0 : 0);
    TaskRec *t;
    while ((t = find_task(id)) && t->state == TASK_RUNNING) {
        if (timeout_ms >= 0 && GetTime() >= end) break;
        Mutex_Unlock(&T.lock); WaitTime(0.001); Mutex_Lock(&T.lock);       // (thread.h has no timed wait)
    }
    t = find_task(id);
    bool done = !t || t->state != TASK_RUNNING;
    Mutex_Unlock(&T.lock);
    return done;
}

bool Task_Result(Task id, void *out, size_t size) {
    if (!T.inited) return false;
    Mutex_Lock(&T.lock);
    TaskRec *t = find_task(id);
    bool ok = t && t->state == TASK_DONE && size <= t->size;
    if (ok && size) memcpy(out, t->data, size);
    Mutex_Unlock(&T.lock);
    return ok;
}

void Task_Release(Task id) {
    if (!T.inited) return;
    Task_Cancel(id);
    Task_Wait(id, -1);
    Mutex_Lock(&T.lock);
    for (int i = 0; i < MAX_TASKS; i++)
        if (T.tasks[i] && T.tasks[i]->id == id) { free(T.tasks[i]->data); free(T.tasks[i]); T.tasks[i] = NULL; break; }
    Mutex_Unlock(&T.lock);
}

bool Task_Cancelled(const TaskContext *ctx) {
    if (!ctx) return false;
    Mutex_Lock(&T.lock);
    bool c = ctx->t->cancel;
    Mutex_Unlock(&T.lock);
    return c;
}

void Task_SetProgress(TaskContext *ctx, float p) {
    if (!ctx) return;
    if (p < 0) p = 0;
    if (p > 1) p = 1;
    int b;
    memcpy(&b, &p, sizeof b);
    atomic_store(&ctx->t->progress_bits, b);
}

bool Tasks_Pause(int timeout_ms) {
    if (!T.inited) return true;
    Mutex_Lock(&T.lock);
    T.paused = true;
    double end = GetTime() + (timeout_ms > 0 ? timeout_ms : 0) / 1000.0;
    while (T.running_steps > 0 && GetTime() < end) { Mutex_Unlock(&T.lock); WaitTime(0.001); Mutex_Lock(&T.lock); }
    bool ok = T.running_steps == 0;
    if (ok) memset(T.names, 0, sizeof T.names);          // the old library's functions are about to go: the game registers again
    else T.paused = false;
    Mutex_Unlock(&T.lock);
    return ok;
}

void Tasks_Resume(void) {
    if (!T.inited) return;
    Mutex_Lock(&T.lock);
    for (int i = 0; i < MAX_TASKS; i++) {                // a task whose function was not registered again cannot go on
        TaskRec *t = T.tasks[i];
        if (t && t->state == TASK_RUNNING && !find_fn(t->name)) { Log_Error("Tasks: \"%s\" was not registered after the reload; cancelled", t->name); t->state = TASK_CANCELLED; }
    }
    T.paused = false;
    ConditionVariable_Broadcast(&T.work);
    ConditionVariable_Broadcast(&T.changed);
    Mutex_Unlock(&T.lock);
}

int Tasks_Running(void) {
    if (!T.inited) return 0;
    Mutex_Lock(&T.lock);
    int n = 0;
    for (int i = 0; i < MAX_TASKS; i++) if (T.tasks[i] && T.tasks[i]->state == TASK_RUNNING) n++;
    Mutex_Unlock(&T.lock);
    return n;
}
