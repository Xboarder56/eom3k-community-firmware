/**
 * The beats of a pulsed motor output (src/util/motor_pulse.c). The device's timer is played: it calls
 * when an edge is due, on time, a little late, or after a hold-up.
 */
#include "../../src/util/motor_pulse.c"

#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

static motor_pulse_t p;
static int64_t now;
static bool runs, out;
static int64_t last_edge;

// The edges, as the motor sees them.
static struct {
    long ons, offs;
    int64_t on_min, on_max, on_sum, off_min, off_max;
    int64_t first_on, last_on;
} seen;

static uint32_t seed;
static uint32_t rnd(uint32_t below) {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return below ? seed % below : 0;
}

static void forget(void) {
    memset(&seen, 0, sizeof(seen));
    seen.on_min = seen.off_min = INT64_MAX;
}

static void update(void) {
    bool on = motor_pulse_update(&p, now, runs);
    if (on == out) return;
    int64_t length = now - last_edge;
    if (on) {
        if (seen.ons > 0 || seen.offs > 0) {
            if (length < seen.off_min) seen.off_min = length;
            if (length > seen.off_max) seen.off_max = length;
        }
        if (seen.ons++ == 0) seen.first_on = now;
        seen.last_on = now;
    } else {
        if (seen.ons > 0) {
            if (length < seen.on_min) seen.on_min = length;
            if (length > seen.on_max) seen.on_max = length;
            seen.on_sum += length;
        }
        seen.offs++;
    }
    last_edge = now;
    out = on;
}

// Time passes to `until`; the timer calls up to late_max late.
static void run_to(int64_t until, uint32_t late_max) {
    for (;;) {
        int64_t due = motor_pulse_due(&p);
        if (due > until) break;
        int64_t at = due + rnd(late_max + 1);
        if (at > now) now = at;
        update();
    }
    if (until > now) now = until;
}

static void fresh(void) {
    p = (motor_pulse_t)MOTOR_PULSE_INIT;
    now = last_edge = 5000000;
    runs = out = false;
    seed = 2463534242u;
    forget();
}

static void start(int bpm, int duty) {
    fresh();
    motor_pulse_set(&p, bpm, duty);
    runs = true;
    update();
}

void test_motor_pulse_limits(void) {
    fresh();
    TEST_ASSERT_FALSE(motor_pulse_is_set(&p));
    motor_pulse_set(&p, 0, 0); // never "no pulses": that would be steadily on
    TEST_ASSERT_TRUE(motor_pulse_is_set(&p));
    TEST_ASSERT_EQUAL_INT(20, p.bpm);
    TEST_ASSERT_EQUAL_INT(20, p.duty);
    motor_pulse_set(&p, INT_MIN, INT_MIN);
    TEST_ASSERT_EQUAL_INT(20, p.bpm);
    TEST_ASSERT_EQUAL_INT(20, p.duty);
    motor_pulse_set(&p, INT_MAX, INT_MAX);
    TEST_ASSERT_EQUAL_INT(1000, p.bpm);
    TEST_ASSERT_EQUAL_INT(80, p.duty);
    motor_pulse_set(&p, 333, 47);
    TEST_ASSERT_EQUAL_INT(333, p.bpm);
    TEST_ASSERT_EQUAL_INT(47, p.duty);
}

void test_motor_pulse_without_pulses_is_the_motor(void) {
    fresh();
    TEST_ASSERT_FALSE(motor_pulse_update(&p, now, false));
    TEST_ASSERT_TRUE(motor_pulse_update(&p, now, true)); // at once, also right after it went off
    TEST_ASSERT_TRUE(motor_pulse_due(&p) == INT64_MAX);
    TEST_ASSERT_FALSE(motor_pulse_update(&p, now + 1, false));
    TEST_ASSERT_TRUE(motor_pulse_update(&p, now + 2, true));
}

void test_motor_pulse_every_rhythm_on_time(void) {
    for (int bpm = 20; bpm <= 1000; bpm += bpm < 100 ? 1 : 7) {
        for (int duty = 20; duty <= 80; duty += 5) {
            start(bpm, duty);
            TEST_ASSERT_TRUE(out); // the first beat begins with the motor
            int64_t beat = 60000000 / bpm, on = beat * duty / 100;
            run_to(now + 40 * beat - 1, 0);
            TEST_ASSERT_EQUAL_INT(40, seen.ons);
            TEST_ASSERT_EQUAL_INT64(on, seen.on_min);
            TEST_ASSERT_EQUAL_INT64(on, seen.on_max);
            TEST_ASSERT_EQUAL_INT64(beat - on, seen.off_min);
            TEST_ASSERT_EQUAL_INT64(beat - on, seen.off_max);
            TEST_ASSERT_TRUE(on >= 12000 && beat - on >= 12000);
        }
    }
}

// A timer that is up to 1 ms late each time: beats are right to 1 ms and the average does not slip.
void test_motor_pulse_a_little_late(void) {
    static const int rhythms[][2] = { { 20, 20 }, { 60, 50 }, { 250, 80 }, { 1000, 20 }, { 1000, 50 }, { 1000, 80 } };
    for (size_t i = 0; i < sizeof(rhythms) / sizeof(rhythms[0]); i++) {
        start(rhythms[i][0], rhythms[i][1]);
        int64_t beat = 60000000 / rhythms[i][0], on = beat * rhythms[i][1] / 100;
        run_to(now + 2000 * beat, 1000);
        TEST_ASSERT_TRUE(seen.on_min >= on && seen.on_max <= on + 1000);
        TEST_ASSERT_TRUE(seen.off_min >= beat - on - 2000 && seen.off_min >= MOTOR_PULSE_SHORTEST_US);
        TEST_ASSERT_TRUE(seen.off_max <= beat - on + 1000);
        int64_t whole = seen.last_on - seen.first_on;
        TEST_ASSERT_TRUE(llabs(whole - (seen.ons - 1) * beat) <= 1000);
    }
}

// Held up now and then for up to half a second: a long beat or break, then whole ones again.
void test_motor_pulse_after_a_hold_up(void) {
    start(600, 50);
    long held_up = 0;
    for (int i = 0; i < 20000; i++) {
        int64_t due = motor_pulse_due(&p);
        int64_t late = rnd(20) == 0 ? 3000 + rnd(500000) : rnd(1000);
        now = due + late;
        bool was_on = out;
        int64_t length = now - last_edge;
        update();
        TEST_ASSERT_TRUE(was_on != out);
        TEST_ASSERT_TRUE(length >= (was_on ? 50000 : 48000)); // whole, or longer for the hold-up
        if (late > 2000) held_up++;
        else TEST_ASSERT_TRUE(length <= 51000);
    }
    TEST_ASSERT_TRUE(held_up > 500);
}

// The rhythm changes all the time, at any moment. Every beat is wholly one rhythm: that of its start.
void test_motor_pulse_changes_count_from_the_next_beat(void) {
    start(100, 50);
    int64_t on = 300000, off = 300000; // of the beat under way
    long beats = 0;
    int bpm = 100, duty = 50;
    for (int i = 0; i < 60000; i++) {
        if (rnd(3) == 0) {
            bpm = 20 + rnd(981);
            duty = 20 + rnd(61);
            motor_pulse_set(&p, bpm, duty);
        }
        int64_t due = motor_pulse_due(&p);
        int64_t at = rnd(2) ? due : now + rnd(20000); // at the edge, or somewhere before it
        if (at > due) at = due;
        now = at;
        bool was_on = out;
        int64_t length = now - last_edge;
        update();
        if (was_on == out) continue;
        if (was_on) {
            TEST_ASSERT_EQUAL_INT64(on, length);
        } else {
            TEST_ASSERT_EQUAL_INT64(off, length);
            on = 60000000 / bpm * duty / 100;
            off = 60000000 / bpm - on;
            beats++;
        }
    }
    TEST_ASSERT_TRUE(beats > 5000);
}

void test_motor_pulse_motor_off_and_on(void) {
    start(120, 50);
    now += 100000;
    runs = false;
    update();
    TEST_ASSERT_FALSE(out); // at once, in the middle of a beat
    TEST_ASSERT_TRUE(motor_pulse_due(&p) == INT64_MAX); // and no timer brings it back
    now += 3000;
    runs = true;
    update();
    TEST_ASSERT_FALSE(out); // not before it has been off for the shortest time
    TEST_ASSERT_EQUAL_INT64(now + 7000, motor_pulse_due(&p));
    run_to(now + 7000, 0);
    TEST_ASSERT_TRUE(out);
    // A whole new beat.
    TEST_ASSERT_EQUAL_INT64(now + 250000, motor_pulse_due(&p));
    // After a long time off: at once.
    now += 10000;
    runs = false;
    update();
    now += 60000000;
    runs = true;
    update();
    TEST_ASSERT_TRUE(out);
    TEST_ASSERT_EQUAL_INT64(now + 250000, motor_pulse_due(&p));
}

// At any moment: off at once, no time off shorter than 10 ms, no time on longer than one beat's.
void test_motor_pulse_motor_off_and_on_at_random(void) {
    start(500, 50);
    for (int i = 0; i < 60000; i++) {
        run_to(now + rnd(40000), 500);
        if (rnd(3)) {
            runs = !runs;
            update();
            if (!runs) TEST_ASSERT_FALSE(out);
        }
    }
    TEST_ASSERT_TRUE(seen.ons > 10000);
    TEST_ASSERT_TRUE(seen.off_min >= MOTOR_PULSE_SHORTEST_US);
    TEST_ASSERT_TRUE(seen.on_max <= 60000 + 500);
}

void test_motor_pulse_set_and_ended_while_it_runs(void) {
    fresh();
    runs = true;
    update();
    TEST_ASSERT_TRUE(out);
    now += 1000000;
    motor_pulse_set(&p, 60, 30);
    update();
    TEST_ASSERT_FALSE(out); // it has been on long enough: the time off first
    TEST_ASSERT_EQUAL_INT64(now + 700000, motor_pulse_due(&p));
    run_to(now + 700000, 0);
    TEST_ASSERT_TRUE(out);
    // Ended in a beat: it just stays on.
    now += 1000;
    motor_pulse_end(&p);
    update();
    TEST_ASSERT_TRUE(out);
    TEST_ASSERT_TRUE(motor_pulse_due(&p) == INT64_MAX);
    // Ended in a break: on again after the shortest time off.
    motor_pulse_set(&p, 60, 30);
    update();
    TEST_ASSERT_FALSE(out);
    now += 2000;
    motor_pulse_end(&p);
    update();
    TEST_ASSERT_FALSE(out);
    TEST_ASSERT_EQUAL_INT64(now + 8000, motor_pulse_due(&p));
    run_to(now + 8000, 0);
    TEST_ASSERT_TRUE(out);
}

void test_motor_pulse_average_for_toys(void) {
    TEST_ASSERT_EQUAL_UINT8(0, motor_pulse_average(0, 50));
    TEST_ASSERT_EQUAL_UINT8(128, motor_pulse_average(255, 50));
    TEST_ASSERT_EQUAL_UINT8(51, motor_pulse_average(255, 20));
    TEST_ASSERT_EQUAL_UINT8(204, motor_pulse_average(255, 80));
    TEST_ASSERT_EQUAL_UINT8(1, motor_pulse_average(1, 20)); // a motor that runs is never 0
}
