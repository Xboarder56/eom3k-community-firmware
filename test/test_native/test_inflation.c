/** Inflation check: percent, status and the at-rest tracker (src/util/inflation.c). */
#include "../../src/util/inflation.c"

#include <string.h>
#include <unity.h>

void test_inflation_percent_rounds_and_bounds(void) {
    TEST_ASSERT_EQUAL_UINT8(0, inflation_percent(0));
    TEST_ASSERT_EQUAL_UINT8(0, inflation_percent(20));   // 0.49 %
    TEST_ASSERT_EQUAL_UINT8(1, inflation_percent(21));   // 0.51 %
    TEST_ASSERT_EQUAL_UINT8(50, inflation_percent(2047)); // 49.99 %
    TEST_ASSERT_EQUAL_UINT8(75, inflation_percent(3070)); // 74.97 %
    TEST_ASSERT_EQUAL_UINT8(75, inflation_percent(3091)); // 75.48 %
    TEST_ASSERT_EQUAL_UINT8(76, inflation_percent(3092)); // 75.51 %
    TEST_ASSERT_EQUAL_UINT8(100, inflation_percent(4095));
    TEST_ASSERT_EQUAL_UINT8(100, inflation_percent(65535));
    // Every reading: the rounded value, never above 100.
    for (uint32_t p = 0; p <= 4095; p++) {
        int want = (int)((p * 100.0 / 4095.0) + 0.5);
        TEST_ASSERT_EQUAL_INT(want, inflation_percent((uint16_t)p));
    }
}

void test_inflation_status_boundaries(void) {
    TEST_ASSERT_EQUAL(INFLATION_OFF, inflation_status(78, 0, true));
    TEST_ASSERT_EQUAL(INFLATION_OFF, inflation_status(78, 0, false));
    TEST_ASSERT_EQUAL(INFLATION_OFF, inflation_status(-1, 0, true));
    TEST_ASSERT_EQUAL(INFLATION_LOW, inflation_status(72, 75, true));
    TEST_ASSERT_EQUAL(INFLATION_OK, inflation_status(73, 75, true));
    TEST_ASSERT_EQUAL(INFLATION_OK, inflation_status(75, 75, true));
    TEST_ASSERT_EQUAL(INFLATION_OK, inflation_status(77, 75, true));
    TEST_ASSERT_EQUAL(INFLATION_HIGH, inflation_status(78, 75, true));
    TEST_ASSERT_EQUAL(INFLATION_LOW, inflation_status(0, 50, true));
    TEST_ASSERT_EQUAL(INFLATION_HIGH, inflation_status(100, 95, true));
    TEST_ASSERT_EQUAL(INFLATION_OK, inflation_status(97, 95, true));
    // Motor running (not at rest), or no at-rest value yet.
    TEST_ASSERT_EQUAL(INFLATION_MOTOR, inflation_status(75, 75, false));
    TEST_ASSERT_EQUAL(INFLATION_MOTOR, inflation_status(-1, 75, true));
    TEST_ASSERT_EQUAL_STRING("ok", inflation_status_name(INFLATION_OK));
    TEST_ASSERT_EQUAL_STRING("low", inflation_status_name(INFLATION_LOW));
    TEST_ASSERT_EQUAL_STRING("high", inflation_status_name(INFLATION_HIGH));
    TEST_ASSERT_EQUAL_STRING("off", inflation_status_name(INFLATION_OFF));
    TEST_ASSERT_EQUAL_STRING("motor", inflation_status_name(INFLATION_MOTOR));
}

// 35 Hz ticks of the given pressure for ms milliseconds.
static uint32_t run(inflation_t* s, uint32_t t, uint32_t ms, uint16_t p, bool motor) {
    for (uint32_t done = 0; done < ms; done += 28, t += 28) inflation_update(s, t, p, motor);
    return t;
}

void test_inflation_tracker_settles_then_holds_while_motor_runs(void) {
    inflation_t s;
    memset(&s, 0, sizeof s);
    uint32_t t = 5000;
    // Nothing until the first second at rest has passed.
    inflation_update(&s, t, 3070, false);
    TEST_ASSERT_EQUAL_INT(-1, inflation_get_percent(&s));
    TEST_ASSERT_EQUAL(INFLATION_MOTOR, inflation_get_status(&s, 75));
    TEST_ASSERT_EQUAL(INFLATION_OFF, inflation_get_status(&s, 0));
    t = run(&s, t, 900, 3070, false);
    TEST_ASSERT_EQUAL_INT(-1, inflation_get_percent(&s));
    t = run(&s, t, 200, 3070, false);
    TEST_ASSERT_EQUAL_INT(75, inflation_get_percent(&s));
    TEST_ASSERT_EQUAL(INFLATION_OK, inflation_get_status(&s, 75));
    TEST_ASSERT_EQUAL(INFLATION_LOW, inflation_get_status(&s, 80));
    TEST_ASSERT_EQUAL(INFLATION_HIGH, inflation_get_status(&s, 70));

    // The motor runs and raises the reading: the at-rest value is kept, status motor.
    t = run(&s, t, 10000, 3300, true);
    TEST_ASSERT_EQUAL_INT(75, inflation_get_percent(&s));
    TEST_ASSERT_EQUAL(INFLATION_MOTOR, inflation_get_status(&s, 75));
    // Just stopped: still motor for the settle time, the old value kept.
    t = run(&s, t, 900, 2900, false);
    TEST_ASSERT_EQUAL(INFLATION_MOTOR, inflation_get_status(&s, 75));
    TEST_ASSERT_EQUAL_INT(75, inflation_get_percent(&s));
    // After it: a new rest starts from the reading, not from the old level.
    t = run(&s, t, 200, 2900, false);
    TEST_ASSERT_EQUAL_INT(71, inflation_get_percent(&s));
    TEST_ASSERT_EQUAL(INFLATION_LOW, inflation_get_status(&s, 75));
}

void test_inflation_tracker_smooths_a_short_clench(void) {
    inflation_t s;
    memset(&s, 0, sizeof s);
    uint32_t t = run(&s, 0, 5000, 3070, false);
    TEST_ASSERT_EQUAL_INT(75, inflation_get_percent(&s));
    // A 0.3 s squeeze of +200 counts (about 5 points) moves it less than the tolerance.
    t = run(&s, t, 300, 3270, false);
    TEST_ASSERT_INT_WITHIN(INFLATION_TOLERANCE, 75, inflation_get_percent(&s));
    TEST_ASSERT_EQUAL(INFLATION_OK, inflation_get_status(&s, 75));
    // A level held for 10 s is followed (time constant 2 s).
    t = run(&s, t, 10000, 3480, false);
    TEST_ASSERT_EQUAL_INT(85, inflation_get_percent(&s));
    TEST_ASSERT_EQUAL(INFLATION_HIGH, inflation_get_status(&s, 75));
    // The millisecond clock wrapping does not stall it or count as a settle.
    inflation_t w;
    memset(&w, 0, sizeof w);
    uint32_t tw = run(&w, 0xFFFFFFFFu - 3000u, 2000, 3070, false);
    tw = run(&w, tw, 4000, 3070, false);
    TEST_ASSERT_EQUAL_INT(75, inflation_get_percent(&w));
    TEST_ASSERT_EQUAL(INFLATION_OK, inflation_get_status(&w, 75));
}
