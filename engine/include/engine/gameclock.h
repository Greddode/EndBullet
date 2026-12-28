#ifndef ENGINE_GAMECLOCK_H
#define ENGINE_GAMECLOCK_H
#include <stdbool.h>
#include <stdint.h>

// The game clock: game time in whole TICKS, with a scheduler for things that happen later.
//
// Two ways to move time, chosen with Clock_SetMode:
//   CLOCK_REALTIME  Clock_Update(dt) turns real seconds into ticks at 'rate' ticks a second
//                   (a fixed step, whatever the frame rate), times 'scale', unless paused.
//   CLOCK_TURN      time only moves when the game says so: Clock_Advance(ticks). A move that
//                   costs 10 time units calls Clock_Advance(10), and everything scheduled
//                   inside that span (a monster's turn, a poison tick, a torch burning out) runs
//                   in order on the way, each at its own tick.
// Jobs are scheduled with Clock_Schedule(delay, ...). When one is due the 'run' callback is called
// with it; its result is the delay until it runs again (0: it is done). Jobs due at the same
// tick run in the order they were scheduled.
//
// The Lua Clock table (game_runtime.h) is this, with Lua functions or event names as jobs.

typedef enum { CLOCK_REALTIME, CLOCK_TURN } ClockMode;

#define CLOCK_MAX_JOBS 4096
#define CLOCK_EVENT_NAME 48

typedef struct {
    uint32_t id;
    int64_t  due;
    uint32_t seq;
    int64_t  period;                       // > 0: repeats this often
    int      ref, data_ref;                // the binding's handles (Lua registry references; -1 none)
    char     event[CLOCK_EVENT_NAME];      // an event to emit instead of calling a function
    uint32_t owner;                        // the binding's: whose job it is (0: nobody's)
} ClockJob;

// Returns the ticks until the job should run again, 0 or less to drop it.
typedef int64_t (*ClockRunFn)(void *user, ClockJob *job, int64_t tick);
typedef void    (*ClockDropFn)(void *user, ClockJob *job);       // a job removed without running again

typedef struct {
    ClockMode mode;
    int64_t   tick;                        // the time now
    float     rate;                        // ticks a second in realtime mode (default 60)
    float     scale;                       // speed multiplier (default 1)
    bool      paused;
    double    remainder;                   // fraction of a tick carried between frames
    uint32_t  next_id, next_seq;
    ClockJob  jobs[CLOCK_MAX_JOBS];        // sorted by (due, seq)
    int       count;
    bool      running;                     // inside a callback
} Clock;

void     Clock_Init(Clock *c);
void     Clock_SetMode(Clock *c, ClockMode mode);
// Adds a job due 'delay' ticks from now (at least 0: due at once, run by the next Advance/Update).
// Returns its id, or 0 if the table is full. repeat > 0 repeats it every that many ticks.
uint32_t Clock_Schedule(Clock *c, int64_t delay, int64_t repeat, int ref, int data_ref, const char *event);
bool     Clock_Cancel(Clock *c, uint32_t id, ClockDropFn drop, void *user);
void     Clock_Clear(Clock *c, ClockDropFn drop, void *user);
void     Clock_Rename(Clock *c, uint32_t id, uint32_t to);          // gives a job the id it had in a saved game, if that is free
void     Clock_SetOwner(Clock *c, uint32_t id, uint32_t owner);
// Takes out the jobs that 'want' says yes to, without dropping them, in the order they are due: a malloc'd list and its length
// (NULL, 0 if there are none). Clock_Return puts one back, due 'delay' ticks from now; false if the table is full.
ClockJob *Clock_Take(Clock *c, bool (*want)(void *user, const ClockJob *job), void *user, int *count);
bool     Clock_Return(Clock *c, ClockJob job, int64_t delay);
// Moves time on by 'ticks' running every due job on the way. Safe to call from a job's callback
// only through the scheduler itself (a nested call is ignored).
void     Clock_Advance(Clock *c, int64_t ticks, ClockRunFn run, ClockDropFn drop, void *user);
// Realtime: turns dt seconds into ticks and advances. Does nothing in turn mode or when paused.
// A frame never runs more than one second's worth of ticks.
int64_t  Clock_Update(Clock *c, double dt, ClockRunFn run, ClockDropFn drop, void *user);
double   Clock_Seconds(const Clock *c);   // tick / rate

#endif
