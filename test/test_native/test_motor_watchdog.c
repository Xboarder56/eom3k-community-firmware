/**
 * The motor watchdog's decision (src/util/motor_watchdog.c), asked every 250 ms as on the device.
 */
#include "../../src/util/motor_watchdog.c"

#include <unity.h>

// Asks every 250 ms from `from` for `ms`, with no control step after `step`. Returns how long it
// took to say stop, or -1.
static long ask(motor_watchdog_t* wd, uint32_t from, uint32_t ms, uint32_t step, bool on) {
    for (uint32_t t = 0; t <= ms; t += 250) {
        if (motor_watchdog_check(wd, from + t, step, on)) return (long)t;
    }
    return -1;
}

void test_motor_watchdog_trips(void) {
    motor_watchdog_t wd = MOTOR_WATCHDOG_INIT;
    // Steps every 30 ms: never, however long.
    for (uint32_t t = 0; t < 60000; t += 250) {
        TEST_ASSERT_FALSE(motor_watchdog_check(&wd, 10000 + t, 10000 + t - t % 30, true));
    }
    // Held up from 70000 on: 5 s after the check that saw the last step.
    TEST_ASSERT_FALSE(motor_watchdog_check(&wd, 70000, 69990, true));
    TEST_ASSERT_EQUAL_INT(5000, ask(&wd, 70000, 20000, 69990, true));
    // Still held up, and something switched the motor on again at once: the time starts again.
    TEST_ASSERT_EQUAL_INT(5000, ask(&wd, 75000, 20000, 69990, true));
}

void test_motor_watchdog_leaves_alone(void) {
    motor_watchdog_t wd = MOTOR_WATCHDOG_INIT;
    // A 4.75 s hold-up, then a step.
    TEST_ASSERT_EQUAL_INT(-1, ask(&wd, 10000, 4750, 9990, true));
    TEST_ASSERT_FALSE(motor_watchdog_check(&wd, 15000, 14999, true));
    TEST_ASSERT_EQUAL_INT(-1, ask(&wd, 15000, 4750, 14999, true));
    // The motor off: a 40 s wait in a menu does nothing.
    TEST_ASSERT_EQUAL_INT(-1, ask(&wd, 20000, 40000, 19990, false));
    // Switched on at the end of that wait, before the next step: not stopped for the wait.
    TEST_ASSERT_FALSE(motor_watchdog_check(&wd, 60250, 19990, true));
    TEST_ASSERT_FALSE(motor_watchdog_check(&wd, 60500, 60400, true));
    // Switched on (by a client) while the loop stays held up: 5 s of it.
    TEST_ASSERT_FALSE(motor_watchdog_check(&wd, 70000, 60400, false));
    TEST_ASSERT_EQUAL_INT(5000, ask(&wd, 70250, 20000, 60400, true));
    // The very first check, with no control step yet.
    motor_watchdog_t fresh = MOTOR_WATCHDOG_INIT;
    TEST_ASSERT_FALSE(motor_watchdog_check(&fresh, 9000, 0, true));
}

void test_motor_watchdog_clock_wrap(void) {
    // The 32-bit millisecond clock wraps after 49.7 days: neither a false stop nor a missed one.
    motor_watchdog_t wd = MOTOR_WATCHDOG_INIT;
    uint32_t start = UINT32_MAX - 2000;
    for (uint32_t t = 0; t < 10000; t += 250) {
        TEST_ASSERT_FALSE(motor_watchdog_check(&wd, start + t, start + t - 10, true));
    }
    wd = (motor_watchdog_t)MOTOR_WATCHDOG_INIT;
    TEST_ASSERT_EQUAL_INT(5000, ask(&wd, start, 20000, start - 10, true));
}
