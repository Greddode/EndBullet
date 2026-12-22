#include "undo/command.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The history is a list of steps and a position in it: steps before pos are applied, the
// rest can be redone. A new step drops the ones that could be redone.

#define MAX_DEPTH 16

typedef struct {
    const CommandType *type;
    void *data;
    size_t size;
} Cmd;

typedef struct {
    char label[32];
    Cmd *cmds;
    int  count, cap;
    void *before, *after;          // context
    long long bytes;
} Step;

static Step *steps;
static int   count, cap, pos;
static int   max_steps = 256;
static long long max_bytes = 512LL << 20;
static bool recording = true;

static size_t ctx_size;
static void (*ctx_save)(void *out);
static void (*ctx_load)(const void *in);

static Step open_step;             // the transaction being built
static int  depth;
static int  starts[MAX_DEPTH];     // open_step.count when each level began

void Command_SetContext(size_t size, void (*save)(void *), void (*load)(const void *)) {
    Command_Clear();
    ctx_size = size; ctx_save = save; ctx_load = load;
}

static long long cmd_bytes(const Cmd *c) {
    return (long long)c->size + (long long)sizeof *c + (c->type->bytes ? c->type->bytes(c->data) : 0);
}

static void free_cmd(Cmd *c) {
    if (c->type->free) c->type->free(c->data);
    free(c->data);
}

static void free_step(Step *s) {
    for (int i = 0; i < s->count; i++) free_cmd(&s->cmds[i]);
    free(s->cmds); free(s->before); free(s->after);
    memset(s, 0, sizeof *s);
}

static void *save_context(void) {
    if (!ctx_size || !ctx_save) return NULL;
    void *p = calloc(1, ctx_size);
    if (p) ctx_save(p);
    return p;
}

static void drop_oldest(void) {
    free_step(&steps[0]);
    memmove(steps, steps + 1, (size_t)(count - 1) * sizeof *steps);
    count--; pos--;
}

static void trim(void) {
    while (count > max_steps) drop_oldest();
    while (count > 1 && Command_Bytes() > max_bytes) drop_oldest();
}

void Command_SetLimits(int steps_max, long long bytes_max) {
    max_steps = steps_max > 1 ? steps_max : 1;
    max_bytes = bytes_max;
    trim();
}

static bool add_cmd(Step *s, const CommandType *type, const void *data, size_t size) {
    if (s->count == s->cap) {
        int ncap = s->cap ? s->cap * 2 : 4;
        Cmd *n = realloc(s->cmds, (size_t)ncap * sizeof *n);
        if (!n) return false;
        s->cmds = n; s->cap = ncap;
    }
    void *copy = malloc(size ? size : 1);
    if (!copy) return false;
    memcpy(copy, data, size);
    Cmd *c = &s->cmds[s->count++];
    c->type = type; c->data = copy; c->size = size;
    s->bytes += cmd_bytes(c);
    return true;
}

// Moves a finished step (its commands already applied) into the history
static void push_step(Step *s) {
    while (count > pos) free_step(&steps[--count]);
    if (count == cap) {
        int ncap = cap ? cap * 2 : 64;
        Step *n = realloc(steps, (size_t)ncap * sizeof *n);
        if (!n) { free_step(s); return; }
        steps = n; cap = ncap;
    }
    s->after = save_context();
    steps[count++] = *s;
    pos = count;
    memset(s, 0, sizeof *s);
    trim();
}

// The step a joined command goes into: the open transaction, or the newest step
static Step *join_target(void) {
    if (depth > 0) return &open_step;
    return pos > 0 && pos == count ? &steps[pos - 1] : NULL;
}

const void *Command_Last(const CommandType *type) {
    Step *s = join_target();
    if (!s || s->count == 0) return NULL;
    Cmd *c = &s->cmds[s->count - 1];
    return c->type == type ? c->data : NULL;
}

static void record(const CommandType *type, const void *data, size_t size, bool join) {
    if (!recording) { if (type->free) type->free((void *)data); return; }
    Step *s = join ? join_target() : NULL;
    if (s && s->count > 0 && s->cmds[s->count - 1].type == type) {
        if (type->merge) {
            for (int i = s->count - 1; i >= 0; i--) {
                Cmd *c = &s->cmds[i];
                if (c->type != type) continue;
                long long old = cmd_bytes(c);
                if (type->merge(c->data, data)) {
                    if (type->free) type->free((void *)data);
                    s->bytes += cmd_bytes(c) - old;
                    if (s != &open_step) trim();
                    return;
                }
            }
        }
        if (!add_cmd(s, type, data, size) && type->free) type->free((void *)data);
        if (s != &open_step) trim();
        return;
    }
    if (depth > 0) {
        if (!add_cmd(&open_step, type, data, size) && type->free) type->free((void *)data);
        return;
    }
    Step one = {0};
    snprintf(one.label, sizeof one.label, "%s", type->name ? type->name : "");
    one.before = save_context();
    if (!add_cmd(&one, type, data, size)) {
        if (type->free) type->free((void *)data);
        free_step(&one);
        return;
    }
    push_step(&one);
}

bool Command_Run(const CommandType *type, const void *data, size_t size) {
    void *copy = malloc(size ? size : 1);
    if (!copy) return false;
    memcpy(copy, data, size);
    bool ok = (!type->validate || type->validate(copy)) && type->execute(copy);
    if (ok) record(type, copy, size, false);       // record copies it again
    else if (type->free) type->free(copy);
    free(copy);
    return ok;
}

void Command_Record(const CommandType *type, const void *data, size_t size, bool join) {
    record(type, data, size, join);
}

void Command_Begin(const char *label) {
    if (depth == MAX_DEPTH) { depth++; return; }      // too deep: joins the level above
    if (depth == 0) {
        memset(&open_step, 0, sizeof open_step);
        snprintf(open_step.label, sizeof open_step.label, "%s", label ? label : "");
        open_step.before = save_context();
    }
    starts[depth++] = open_step.count;
}

void Command_End(const char *label) {
    if (depth == 0) return;
    if (label && depth == 1) snprintf(open_step.label, sizeof open_step.label, "%s", label);
    if (--depth > 0) return;
    if (open_step.count == 0) free_step(&open_step);
    else push_step(&open_step);
}

void Command_Cancel(void) {
    if (depth == 0) return;
    int start = depth <= MAX_DEPTH ? starts[depth - 1] : open_step.count;
    depth--;
    while (open_step.count > start) {
        Cmd *c = &open_step.cmds[--open_step.count];
        c->type->undo(c->data);
        open_step.bytes -= cmd_bytes(c);
        free_cmd(c);
    }
    if (depth == 0) {
        if (ctx_load && open_step.before) ctx_load(open_step.before);
        free_step(&open_step);
    }
}

bool Command_InTransaction(void) { return depth > 0; }

void Command_SetRecording(bool on) { recording = on; }

bool Command_Undo(void) {
    if (depth > 0 || pos == 0) return false;
    Step *s = &steps[--pos];
    for (int i = s->count - 1; i >= 0; i--) s->cmds[i].type->undo(s->cmds[i].data);
    if (ctx_load && s->before) ctx_load(s->before);
    return true;
}

bool Command_Redo(void) {
    if (depth > 0 || pos == count) return false;
    Step *s = &steps[pos++];
    for (int i = 0; i < s->count; i++) s->cmds[i].type->execute(s->cmds[i].data);
    if (ctx_load && s->after) ctx_load(s->after);
    return true;
}

bool Command_CanUndo(void) { return depth == 0 && pos > 0; }
bool Command_CanRedo(void) { return depth == 0 && pos < count; }
const char *Command_UndoLabel(void) { return pos > 0 ? steps[pos - 1].label : ""; }
const char *Command_RedoLabel(void) { return pos < count ? steps[pos].label : ""; }

void Command_Clear(void) {
    for (int i = 0; i < count; i++) free_step(&steps[i]);
    free(steps);
    steps = NULL;
    count = cap = pos = 0;
    free_step(&open_step);
    depth = 0;
}

long long Command_Bytes(void) {
    long long b = 0;
    for (int i = 0; i < count; i++) b += steps[i].bytes + (long long)(2 * ctx_size);
    return b;
}

int Command_StepCount(void) { return count; }
