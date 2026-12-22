// The game core's C parts: Random (rng.h), Clock (gameclock.h) and Stats (stats.h).
#include "test.h"
#include "engine/rng.h"
#include "engine/gameclock.h"
#include "engine/stats.h"
#include <string.h>

TEST(rng_same_seed_same_numbers) {
    Random a, b, c;
    Random_Seed(&a, 12345); Random_Seed(&b, 12345); Random_Seed(&c, 12346);
    bool same = true, differs = false;
    for (int i = 0; i < 100; i++) {
        uint32_t x = Random_U32(&a), y = Random_U32(&b), z = Random_U32(&c);
        if (x != y) same = false;
        if (x != z) differs = true;
    }
    CHECK(same);
    CHECK(differs);
    Random r;
    Random_Seed(&r, 42);                                   // the PCG32 reference sequence for seed 42, stream 54
    uint32_t first = Random_U32(&r);
    Random_Seed(&r, 42);
    CHECK(Random_U32(&r) == first);
}

TEST(rng_ranges_and_state) {
    Random r;
    Random_Seed(&r, 7);
    int counts[6] = { 0 };
    for (int i = 0; i < 6000; i++) {
        int v = Random_Int(&r, 1, 6);
        CHECK(v >= 1 && v <= 6);
        counts[v - 1]++;
    }
    for (int i = 0; i < 6; i++) CHECK(counts[i] > 850 && counts[i] < 1150);      // roughly even
    for (int i = 0; i < 1000; i++) { float f = Random_Float(&r); CHECK(f >= 0 && f < 1); }
    CHECK(Random_Int(&r, 5, 5) == 5);
    CHECK(Random_Int(&r, 9, 3) >= 3);                       // swapped bounds
    int sum = 0;
    for (int i = 0; i < 1000; i++) sum += Random_Chance(&r, 0.25f);
    CHECK(sum > 190 && sum < 310);
    CHECK(Random_Chance(&r, 1.0f) && !Random_Chance(&r, 0.0f));
    for (int i = 0; i < 100; i++) { int d = Random_Roll(&r, 2, 6, 1); CHECK(d >= 3 && d <= 13); }

    uint64_t st[2];
    Random_GetState(&r, st);
    uint32_t next = Random_U32(&r);
    Random other;
    Random_Seed(&other, 999);
    Random_SetState(&other, st);
    CHECK(Random_U32(&other) == next);
}

typedef struct { int log[64]; int64_t at[64]; int n; int64_t again; int dropped; } Log;

static int64_t run(void *user, ClockJob *j, int64_t tick) {
    Log *l = user;
    l->log[l->n] = j->ref; l->at[l->n] = tick; l->n++;
    return j->ref == 99 ? l->again : j->period;
}
static void drop(void *user, ClockJob *j) { (void)j; ((Log *)user)->dropped++; }

TEST(clock_turn_mode_runs_jobs_in_order_at_their_tick) {
    static Clock c;
    Clock_Init(&c);
    Clock_SetMode(&c, CLOCK_TURN);
    Log l = { 0 };
    Clock_Schedule(&c, 10, 0, 1, -1, NULL);
    Clock_Schedule(&c, 5, 0, 2, -1, NULL);
    Clock_Schedule(&c, 5, 0, 3, -1, NULL);             // same tick: after 2
    Clock_Schedule(&c, 50, 0, 4, -1, NULL);
    Clock_Update(&c, 10.0, run, drop, &l);              // turn mode: real time does nothing
    CHECK_EQ_INT(c.tick, 0);
    CHECK_EQ_INT(l.n, 0);
    Clock_Advance(&c, 12, run, drop, &l);
    CHECK_EQ_INT(l.n, 3);
    CHECK_EQ_INT(l.log[0], 2); CHECK_EQ_INT(l.at[0], 5);
    CHECK_EQ_INT(l.log[1], 3); CHECK_EQ_INT(l.at[1], 5);
    CHECK_EQ_INT(l.log[2], 1); CHECK_EQ_INT(l.at[2], 10);
    CHECK_EQ_INT(c.tick, 12);
    CHECK_EQ_INT(c.count, 1);
    CHECK_EQ_INT(l.dropped, 3);
    Clock_Advance(&c, 100, run, drop, &l);
    CHECK_EQ_INT(l.n, 4);
    CHECK_EQ_INT(l.at[3], 50);
}

TEST(clock_jobs_repeat_and_cancel) {
    static Clock c;
    Clock_Init(&c);
    Clock_SetMode(&c, CLOCK_TURN);
    Log l = { 0 };
    l.again = 3;
    uint32_t id = Clock_Schedule(&c, 3, 0, 99, -1, NULL);   // 99 asks to run again 3 later, always
    Clock_Advance(&c, 10, run, drop, &l);                    // ticks 3, 6, 9
    CHECK_EQ_INT(l.n, 3);
    CHECK(Clock_Cancel(&c, id, drop, &l));
    CHECK(!Clock_Cancel(&c, id, drop, &l));
    Clock_Advance(&c, 10, run, drop, &l);
    CHECK_EQ_INT(l.n, 3);
    uint32_t p = Clock_Schedule(&c, 0, 4, 7, -1, NULL);      // a periodic job with period 4: due now, then every 4
    (void)p;
    int before = l.n;
    Clock_Advance(&c, 8, run, drop, &l);
    CHECK_EQ_INT(l.n - before, 3);                           // ticks 20, 24, 28
}

TEST(clock_realtime_is_a_fixed_step) {
    static Clock c;
    Clock_Init(&c);                                          // 60 ticks a second
    Log l = { 0 };
    Clock_Schedule(&c, 60, 0, 1, -1, NULL);
    int64_t total = 0;
    for (int i = 0; i < 30; i++) total += Clock_Update(&c, 1.0 / 30.0, run, drop, &l);   // one second in 30 frames
    CHECK_EQ_INT(total, 60);
    CHECK_EQ_INT(c.tick, 60);
    CHECK_EQ_INT(l.n, 1);
    c.paused = true;
    CHECK_EQ_INT(Clock_Update(&c, 1.0, run, drop, &l), 0);
    c.paused = false; c.scale = 2;
    CHECK_EQ_INT(Clock_Update(&c, 0.5, run, drop, &l), 60);
    CHECK_EQ_INT(Clock_Update(&c, 100.0, run, drop, &l), 60 * 2 > 60 ? 60 : 0);   // a long frame is capped at a second
    CHECK_NEAR(Clock_Seconds(&c), 3.0, 1e-9);
}

TEST(stats_formula_limits_and_sources) {
    static CStats s;
    memset(&s, 0, sizeof s);
    int hp = Stats_Define(&s, "hp", 30, true, 0, false, 0, "max_hp");
    int max_hp = Stats_Define(&s, "max_hp", 20, false, 0, false, 0, NULL);
    int str = Stats_Define(&s, "str", 10, false, 0, false, 0, NULL);
    CHECK(hp >= 0 && max_hp >= 0 && str >= 0);
    CHECK_NEAR(Stats_Value(&s, hp), 20, 1e-6);                       // capped by max_hp
    Stats_SetBase(&s, hp, -5);
    CHECK_NEAR(Stats_Value(&s, hp), 0, 1e-6);                        // and floored at 0
    Stats_SetBase(&s, hp, 15);

    // (10 + 2 + 3) * (1 + 0.5 + 0.25) * 2 = 52.5
    Stats_AddMod(&s, str, STAT_MOD_FLAT, 2, "ring", -1);
    Stats_AddMod(&s, str, STAT_MOD_FLAT, 3, "belt", -1);
    Stats_AddMod(&s, str, STAT_MOD_PERCENT, 0.5f, "potion", -1);
    Stats_AddMod(&s, str, STAT_MOD_PERCENT, 0.25f, "ring", -1);
    uint32_t dbl = Stats_AddMod(&s, str, STAT_MOD_MULT, 2, "spell", 100);
    CHECK_NEAR(Stats_Value(&s, str), 52.5, 1e-4);
    CHECK_NEAR(Stats_Base(&s, str), 10, 1e-6);
    uint32_t ch = 0;
    CHECK_EQ_INT(Stats_RemoveSource(&s, "ring", &ch), 2);
    CHECK(ch & (1u << str));
    CHECK_NEAR(Stats_Value(&s, str), (10 + 3) * 1.5f * 2, 1e-4);
    uint32_t set = Stats_AddMod(&s, str, STAT_MOD_SET, 1, "curse", -1);
    CHECK_NEAR(Stats_Value(&s, str), 1, 1e-6);                       // a SET wins over the rest
    CHECK(Stats_RemoveMod(&s, set) == str);
    CHECK(Stats_RemoveMod(&s, set) == -1);
    CHECK_EQ_INT(Stats_Expire(&s, 99, NULL), 0);
    CHECK_EQ_INT(Stats_Expire(&s, 100, &ch), 1);                     // the spell runs out at tick 100
    CHECK_NEAR(Stats_Value(&s, str), 13 * 1.5f, 1e-4);
    (void)dbl;

    Stats_AddMod(&s, max_hp, STAT_MOD_FLAT, 10, "armor", -1);        // raises the cap
    Stats_SetBase(&s, hp, 40);
    CHECK_NEAR(Stats_Value(&s, hp), 30, 1e-6);
    CHECK(Stats_Define(&s, "", 1, false, 0, false, 0, NULL) < 0);    // a name is needed
    for (int i = 0; i < STATS_MAX; i++) { char n[8]; snprintf(n, sizeof n, "s%d", i); Stats_Define(&s, n, 0, false, 0, false, 0, NULL); }
    CHECK(Stats_Define(&s, "one_more", 0, false, 0, false, 0, NULL) < 0);   // full
}

int main(void) {
    RUN(rng_same_seed_same_numbers);
    RUN(rng_ranges_and_state);
    RUN(clock_turn_mode_runs_jobs_in_order_at_their_tick);
    RUN(clock_jobs_repeat_and_cancel);
    RUN(clock_realtime_is_a_fixed_step);
    RUN(stats_formula_limits_and_sources);
    return TEST_RESULT();
}
