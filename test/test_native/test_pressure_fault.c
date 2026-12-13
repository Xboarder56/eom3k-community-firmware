/**
 * The pressure sensor fault filter (include/util/pressure_fault.h): which readings are left out,
 * when a fault becomes active (the control code then stops the motor) and when it clears.
 */
#include "util/pressure_fault.h"

#include <limits.h>
#include <unity.h>

// Readings every `step_ms` from `*now`, all the same; returns the last result.
static pressure_fault_result_t feed(
    pressure_fault_t* f, uint16_t reading, int count, unsigned long* now, unsigned long step_ms
) {
    pressure_fault_result_t r = PRESSURE_FAULT_GOOD;
    for (int i = 0; i < count; i++) {
        r = pressure_fault_update(f, reading, *now);
        *now += step_ms;
    }
    return r;
}

void test_pressure_fault_values(void) {
    // The HAL's fault value is above the 12-bit range; every real reading is below it.
    TEST_ASSERT_EQUAL_HEX16(0xFFFF, EOM_HAL_PRESSURE_FAULT);
    TEST_ASSERT_TRUE(EOM_HAL_PRESSURE_FAULT > EOM_HAL_PRESSURE_MAX);
    TEST_ASSERT_FALSE(pressure_fault_is_fault(0));
    TEST_ASSERT_FALSE(pressure_fault_is_fault(EOM_HAL_PRESSURE_MAX));
    TEST_ASSERT_TRUE(pressure_fault_is_fault(EOM_HAL_PRESSURE_MAX + 1));
    TEST_ASSERT_TRUE(pressure_fault_is_fault(EOM_HAL_PRESSURE_FAULT));
}

void test_pressure_fault_single_fault_is_skipped_only(void) {
    pressure_fault_t f = PRESSURE_FAULT_INIT;
    unsigned long now = 1000;
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_GOOD, feed(&f, 1500, 10, &now, 28));
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_SKIP, feed(&f, EOM_HAL_PRESSURE_FAULT, 1, &now, 28));
    TEST_ASSERT_FALSE(f.active);
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_GOOD, feed(&f, 1500, 1, &now, 28));
    TEST_ASSERT_FALSE(f.active);
}

void test_pressure_fault_trips_after_300_ms_at_the_usual_rate(void) {
    // 50 Hz setting, a step about every 28 ms: faults at 0, 28, ... 280 ms are skipped, the one
    // at 308 ms (the 12th) trips it, once.
    pressure_fault_t f = PRESSURE_FAULT_INIT;
    unsigned long now = 5000;
    feed(&f, 1500, 5, &now, 28);
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_SKIP, feed(&f, EOM_HAL_PRESSURE_FAULT, 11, &now, 28));
    TEST_ASSERT_FALSE(f.active);
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_TRIPPED, feed(&f, EOM_HAL_PRESSURE_FAULT, 1, &now, 28));
    TEST_ASSERT_TRUE(f.active);
    // Tripped once: the faults after it are skipped.
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_SKIP, feed(&f, EOM_HAL_PRESSURE_FAULT, 100, &now, 28));
    TEST_ASSERT_TRUE(f.active);
}

void test_pressure_fault_trip_time_does_not_depend_on_the_rate(void) {
    // 100 Hz (11 ms steps): still 300 ms, not 12 steps.
    pressure_fault_t f = PRESSURE_FAULT_INIT;
    unsigned long now = 0;
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_SKIP, feed(&f, EOM_HAL_PRESSURE_FAULT, 28, &now, 11)); // 0..297
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_TRIPPED, feed(&f, EOM_HAL_PRESSURE_FAULT, 1, &now, 11)); // 308
}

void test_pressure_fault_a_long_step_alone_does_not_trip(void) {
    // Two faulted readings 400 ms apart (the main loop was blocked): not enough readings.
    pressure_fault_t f = PRESSURE_FAULT_INIT;
    unsigned long now = 0;
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_SKIP, feed(&f, EOM_HAL_PRESSURE_FAULT, 2, &now, 400));
    TEST_ASSERT_FALSE(f.active);
    // The third one, still faulted, trips it.
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_TRIPPED, feed(&f, EOM_HAL_PRESSURE_FAULT, 1, &now, 28));
}

void test_pressure_fault_good_reading_restarts_the_count(void) {
    pressure_fault_t f = PRESSURE_FAULT_INIT;
    unsigned long now = 0;
    for (int round = 0; round < 20; round++) {
        TEST_ASSERT_EQUAL(PRESSURE_FAULT_SKIP, feed(&f, EOM_HAL_PRESSURE_FAULT, 10, &now, 28));
        TEST_ASSERT_EQUAL(PRESSURE_FAULT_GOOD, feed(&f, 1200, 1, &now, 28));
    }
    TEST_ASSERT_FALSE(f.active);
}

void test_pressure_fault_recovers_after_a_second_of_good_readings(void) {
    pressure_fault_t f = PRESSURE_FAULT_INIT;
    unsigned long now = 0;
    feed(&f, EOM_HAL_PRESSURE_FAULT, 20, &now, 28);
    TEST_ASSERT_TRUE(f.active);
    // Good readings are used at once (GOOD), but the fault stays active for 1 s of them.
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_GOOD, feed(&f, 1500, 30, &now, 28)); // 0..812 ms
    TEST_ASSERT_TRUE(f.active);
    // A fault in between starts the recovery afresh.
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_SKIP, feed(&f, EOM_HAL_PRESSURE_FAULT, 1, &now, 28));
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_GOOD, feed(&f, 1500, 36, &now, 28)); // 0..980 ms
    TEST_ASSERT_TRUE(f.active);
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_RECOVERED, feed(&f, 1500, 1, &now, 28)); // 1008 ms
    TEST_ASSERT_FALSE(f.active);
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_GOOD, feed(&f, 1500, 5, &now, 28));
    // A new fault trips again.
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_TRIPPED, feed(&f, EOM_HAL_PRESSURE_FAULT, 12, &now, 28));
}

void test_pressure_fault_survives_the_clock_wrapping(void) {
    pressure_fault_t f = PRESSURE_FAULT_INIT;
    unsigned long now = ULONG_MAX - 100;
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_SKIP, feed(&f, EOM_HAL_PRESSURE_FAULT, 11, &now, 28));
    TEST_ASSERT_EQUAL(PRESSURE_FAULT_TRIPPED, feed(&f, EOM_HAL_PRESSURE_FAULT, 1, &now, 28));
}
