#ifndef ENGINE_THREAD_H
#define ENGINE_THREAD_H
#include <stdbool.h>

// A thin layer over the platform's threads: pthreads on Linux, Win32 on Windows.
// For atomics use C11 <stdatomic.h> directly.
//
//   Thread t;
//   Thread_Create(&t, Work, data);    // 't' must stay where it is until joined
//   Thread_Join(&t);

// Storage local to each thread: THREAD_LOCAL int counter;
#if defined(_MSC_VER) && !defined(__clang__)
#define THREAD_LOCAL __declspec(thread)
#else
#define THREAD_LOCAL _Thread_local
#endif

typedef void (*ThreadFn)(void *arg);

#ifdef _WIN32
// Each is the size of the Win32 object it stands for (HANDLE, SRWLOCK, CONDITION_VARIABLE),
// so this header needs no <windows.h>.
typedef struct { void *handle; ThreadFn fn; void *arg; } Thread;
typedef struct { void *lock; } Mutex;
typedef struct { void *cond; } ConditionVariable;
#else
#include <pthread.h>
typedef struct { pthread_t handle; ThreadFn fn; void *arg; } Thread;
typedef struct { pthread_mutex_t lock; } Mutex;
typedef struct { pthread_cond_t cond; } ConditionVariable;
#endif

bool Thread_Create(Thread *t, ThreadFn fn, void *arg);   // false if the OS refused
void Thread_Join(Thread *t);                              // waits for it to finish
int  Thread_CpuCount(void);                               // logical cores, at least 1
void Thread_Yield(void);                                  // give the rest of the time slice away
void Thread_Pause(void);                                  // a CPU hint inside spin loops

void Mutex_Init(Mutex *m);
void Mutex_Destroy(Mutex *m);
void Mutex_Lock(Mutex *m);
void Mutex_Unlock(Mutex *m);

// The usual rule: check the condition in a loop, with the mutex held, around ConditionVariable_Wait,
// since a wait can end without a signal.
void ConditionVariable_Init(ConditionVariable *c);
void ConditionVariable_Destroy(ConditionVariable *c);
void ConditionVariable_Wait(ConditionVariable *c, Mutex *m);      // unlocks m while asleep, locks it again after
void ConditionVariable_Signal(ConditionVariable *c);              // wakes one waiter
void ConditionVariable_Broadcast(ConditionVariable *c);           // wakes them all

#endif
