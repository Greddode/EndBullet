#include "engine/gameclock.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

void Clock_Init(Clock *c) {
    memset(c, 0, sizeof *c);
    c->rate = 60.0f;
    c->scale = 1.0f;
    c->next_id = 1;
}

void Clock_SetMode(Clock *c, ClockMode mode) { c->mode = mode; c->remainder = 0; }

static bool before(const ClockJob *a, const ClockJob *b) {
    return a->due < b->due || (a->due == b->due && a->seq < b->seq);
}

static bool insert(Clock *c, ClockJob j) {
    if (c->count >= CLOCK_MAX_JOBS) return false;
    int i = c->count++;
    while (i > 0 && before(&j, &c->jobs[i - 1])) { c->jobs[i] = c->jobs[i - 1]; i--; }
    c->jobs[i] = j;
    return true;
}

uint32_t Clock_Schedule(Clock *c, int64_t delay, int64_t repeat, int ref, int data_ref, const char *event) {
    if (delay < 0) delay = 0;
    ClockJob j = { .id = c->next_id, .due = c->tick + delay, .seq = c->next_seq, .period = repeat > 0 ? repeat : 0,
                   .ref = ref, .data_ref = data_ref };
    if (event) strncpy(j.event, event, CLOCK_EVENT_NAME - 1);
    if (!insert(c, j)) return 0;
    c->next_id++;
    c->next_seq++;
    return j.id;
}

bool Clock_Cancel(Clock *c, uint32_t id, ClockDropFn drop, void *user) {
    for (int i = 0; i < c->count; i++) {
        if (c->jobs[i].id != id) continue;
        ClockJob j = c->jobs[i];
        memmove(&c->jobs[i], &c->jobs[i + 1], sizeof(ClockJob) * (size_t)(c->count - i - 1));
        c->count--;
        if (drop) drop(user, &j);
        return true;
    }
    return false;
}

void Clock_Clear(Clock *c, ClockDropFn drop, void *user) {
    while (c->count > 0) {
        ClockJob j = c->jobs[--c->count];
        if (drop) drop(user, &j);
    }
}

void Clock_Rename(Clock *c, uint32_t id, uint32_t to) {
    if (!to) return;
    for (int i = 0; i < c->count; i++) if (c->jobs[i].id == to) return;
    for (int i = 0; i < c->count; i++) if (c->jobs[i].id == id) c->jobs[i].id = to;
    if (c->next_id <= to) c->next_id = to + 1;
}

void Clock_SetOwner(Clock *c, uint32_t id, uint32_t owner) {
    for (int i = 0; i < c->count; i++) if (c->jobs[i].id == id) c->jobs[i].owner = owner;
}

ClockJob *Clock_Take(Clock *c, bool (*want)(void *user, const ClockJob *job), void *user, int *count) {
    int n = 0, kept = 0;
    for (int i = 0; i < c->count; i++) n += want(user, &c->jobs[i]);
    ClockJob *taken = n ? malloc(sizeof *taken * (size_t)n) : NULL;
    *count = taken ? n : 0;
    if (!taken) return NULL;
    n = 0;
    for (int i = 0; i < c->count; i++) {
        if (want(user, &c->jobs[i])) taken[n++] = c->jobs[i];
        else c->jobs[kept++] = c->jobs[i];
    }
    c->count = kept;
    return taken;
}

bool Clock_Return(Clock *c, ClockJob job, int64_t delay) {
    job.due = c->tick + (delay > 0 ? delay : 0);
    job.seq = c->next_seq++;
    return insert(c, job);
}

void Clock_Advance(Clock *c, int64_t ticks, ClockRunFn run, ClockDropFn drop, void *user) {
    if (c->running || ticks < 0) return;
    int64_t target = c->tick + ticks;
    c->running = true;
    while (c->count > 0 && c->jobs[0].due <= target) {
        ClockJob j = c->jobs[0];
        memmove(&c->jobs[0], &c->jobs[1], sizeof(ClockJob) * (size_t)(c->count - 1));
        c->count--;
        if (j.due > c->tick) c->tick = j.due;
        int64_t again = run ? run(user, &j, c->tick) : 0;
        if (again > 0) {
            j.due = c->tick + again;
            j.seq = c->next_seq++;
            if (!insert(c, j) && drop) drop(user, &j);
        } else if (drop) {
            drop(user, &j);
        }
    }
    c->tick = target;
    c->running = false;
}

int64_t Clock_Update(Clock *c, double dt, ClockRunFn run, ClockDropFn drop, void *user) {
    if (c->mode != CLOCK_REALTIME || c->paused || dt <= 0 || c->rate <= 0) return 0;
    double ticks = dt * c->scale * c->rate + c->remainder;
    double max = c->rate;                                  // one second's worth
    if (ticks > max) ticks = max;
    int64_t whole = (int64_t)floor(ticks);
    c->remainder = ticks - (double)whole;
    Clock_Advance(c, whole, run, drop, user);
    return whole;
}

double Clock_Seconds(const Clock *c) { return c->rate > 0 ? (double)c->tick / (double)c->rate : 0; }
