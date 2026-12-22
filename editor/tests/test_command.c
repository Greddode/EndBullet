// Tests for the editor's command history (editor/command.c), on a few ints.
#include "test.h"
#include "undo/command.h"
#include <stdlib.h>
#include <string.h>

static int value[4];         // what the commands change
static int context;          // stands in for the editor's selection
static int freed;

typedef struct { int slot, before, after; } SetInt;

static bool set_valid(const void *d) { const SetInt *s = d; return s->slot >= 0 && s->slot < 4; }
static bool set_do(void *d) { SetInt *s = d; if (value[s->slot] == s->after) return false; value[s->slot] = s->after; return true; }
static void set_undo(void *d) { SetInt *s = d; value[s->slot] = s->before; }
static bool set_merge(void *d, const void *next) {
    SetInt *s = d; const SetInt *n = next;
    if (s->slot != n->slot) return false;
    s->after = n->after;
    return true;
}
static void set_free(void *d) { (void)d; freed++; }

static const CommandType set_cmd = { "Set", set_valid, set_do, set_undo, set_merge, set_free, NULL };

static void save_ctx(void *out) { *(int *)out = context; }
static void load_ctx(const void *in) { context = *(const int *)in; }

static void reset(void) {
    Command_SetContext(sizeof(int), save_ctx, load_ctx);
    Command_SetLimits(256, 1LL << 30);
    for (int i = 0; i < 4; i++) value[i] = 0;
    context = 0; freed = 0;
}

static bool set(int slot, int to) { SetInt s = { slot, value[slot < 0 || slot > 3 ? 0 : slot], to }; return Command_Run(&set_cmd, &s, sizeof s); }

TEST(run_undo_redo) {
    reset();
    CHECK(set(0, 5));
    CHECK(set(0, 7));
    CHECK_EQ_INT(Command_StepCount(), 2);
    CHECK(Command_Undo()); CHECK_EQ_INT(value[0], 5);
    CHECK(Command_Undo()); CHECK_EQ_INT(value[0], 0);
    CHECK(!Command_Undo());
    CHECK(Command_Redo()); CHECK_EQ_INT(value[0], 5);
    CHECK(Command_Redo()); CHECK_EQ_INT(value[0], 7);
    CHECK(!Command_Redo());
    CHECK(strcmp(Command_UndoLabel(), "Set") == 0);
}

TEST(invalid_or_no_change_is_not_recorded) {
    reset();
    CHECK(!set(9, 1));                  // fails validate
    CHECK(set(1, 2));
    CHECK(!set(1, 2));                  // execute changes nothing
    CHECK_EQ_INT(Command_StepCount(), 1);
    CHECK_EQ_INT(freed, 2);             // both refused copies were freed
}

TEST(new_step_drops_redo) {
    reset();
    set(0, 1); set(0, 2);
    Command_Undo();
    CHECK(Command_CanRedo());
    set(1, 3);
    CHECK(!Command_CanRedo());
    CHECK_EQ_INT(Command_StepCount(), 2);
}

TEST(transaction_is_one_step) {
    reset();
    Command_Begin("Move");
    set(0, 1);
    Command_Begin("inner");            // nested: joins the outer one
    set(1, 2);
    Command_End(NULL);
    CHECK(Command_InTransaction());
    CHECK(!Command_CanUndo());          // not while one is open
    set(2, 3);
    Command_End(NULL);
    CHECK_EQ_INT(Command_StepCount(), 1);
    CHECK(strcmp(Command_UndoLabel(), "Move") == 0);
    Command_Undo();
    CHECK(value[0] == 0 && value[1] == 0 && value[2] == 0);
    Command_Redo();
    CHECK(value[0] == 1 && value[1] == 2 && value[2] == 3);
}

TEST(empty_transaction_records_nothing) {
    reset();
    Command_Begin("Nothing");
    Command_End("Renamed");
    CHECK_EQ_INT(Command_StepCount(), 0);
}

TEST(cancel_undoes_inner_level) {
    reset();
    Command_Begin("Outer");
    set(0, 1);
    Command_Begin("Inner");
    set(1, 2);
    Command_Cancel();
    CHECK_EQ_INT(value[1], 0);
    CHECK_EQ_INT(value[0], 1);
    Command_End(NULL);
    CHECK_EQ_INT(Command_StepCount(), 1);
    Command_Begin("All");
    context = 9;
    set(2, 5);
    Command_Cancel();
    CHECK_EQ_INT(value[2], 0);
    CHECK_EQ_INT(context, 0);           // the context from Begin is back
    CHECK_EQ_INT(Command_StepCount(), 1);
}

TEST(record_joins_and_merges) {
    reset();
    // A drag: the widget changed the value already; each frame records before -> after
    for (int f = 1; f <= 5; f++) {
        SetInt s = { 0, f - 1, f };
        value[0] = f;
        Command_Record(&set_cmd, &s, sizeof s, f > 1);
    }
    SetInt other = { 1, 0, 4 };
    value[1] = 4;
    Command_Record(&set_cmd, &other, sizeof other, true);
    CHECK_EQ_INT(Command_StepCount(), 1);
    const SetInt *last = Command_Last(&set_cmd);
    CHECK(last && last->slot == 1);
    Command_Undo();
    CHECK(value[0] == 0 && value[1] == 0);
    CHECK(Command_Last(&set_cmd) == NULL);   // nothing to join while redo is pending
    Command_Redo();
    CHECK(value[0] == 5 && value[1] == 4);
}

TEST(context_follows_steps) {
    reset();
    context = 1;
    Command_Begin("A");
    context = 2;
    set(0, 1);
    Command_End(NULL);
    context = 3;
    Command_Undo();
    CHECK_EQ_INT(context, 1);
    Command_Redo();
    CHECK_EQ_INT(context, 2);
}

TEST(limits_drop_oldest) {
    reset();
    Command_SetLimits(3, 1LL << 30);
    for (int i = 1; i <= 5; i++) set(0, i);
    CHECK_EQ_INT(Command_StepCount(), 3);
    while (Command_Undo()) {}
    CHECK_EQ_INT(value[0], 2);
    Command_SetLimits(256, 1);          // one step always stays
    CHECK_EQ_INT(Command_StepCount(), 1);
}

TEST(clear_frees_everything) {
    reset();
    set(0, 1); set(1, 1);
    Command_Begin("open");
    set(2, 1);
    Command_Clear();
    CHECK_EQ_INT(freed, 3);
    CHECK(!Command_InTransaction());
    CHECK(!Command_CanUndo());
}

TEST(not_recording_runs_but_keeps_nothing) {
    reset();
    Command_SetRecording(false);
    CHECK(set(0, 4));
    CHECK_EQ_INT(value[0], 4);
    CHECK(!Command_CanUndo());
    CHECK_EQ_INT(freed, 1);
    Command_SetRecording(true);
    CHECK(set(0, 5));
    CHECK(Command_Undo());
    CHECK_EQ_INT(value[0], 4);
}

int main(void) {
    RUN(run_undo_redo);
    RUN(invalid_or_no_change_is_not_recorded);
    RUN(new_step_drops_redo);
    RUN(transaction_is_one_step);
    RUN(empty_transaction_records_nothing);
    RUN(cancel_undoes_inner_level);
    RUN(record_joins_and_merges);
    RUN(context_follows_steps);
    RUN(limits_drop_oldest);
    RUN(clear_frees_everything);
    RUN(not_recording_runs_but_keeps_nothing);
    Command_Clear();
    return TEST_RESULT();
}
