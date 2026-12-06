/**
 * Vibration mode Pattern (src/vibration_modes/pattern_controller.c), compiled as it is: a wave
 * between Motor Min Speed and Motor Max Speed, 10 s a wave, that stops at the limit. The tick
 * length comes from test_detection.c's orgasm_control_get_tick_seconds() (28 ms).
 */
#include "../../src/vibration_modes/pattern_controller.c"

#include <unity.h>

#define PATTERN_TICKS_PER_WAVE ((int)(PATTERN_PERIOD_S / 0.028f + 0.5f)) // 357

static void set_speeds(uint8_t min, uint8_t max) {
    Config.motor_min_speed = min;
    Config.motor_max_speed = max;
}

void test_pattern_waves_between_min_and_max(void) {
    set_speeds(40, 200);
    TEST_ASSERT_EQUAL_FLOAT(40.0f, PatternController.start());

    // Rises for half a wave, falls for the other half, never leaves min..max.
    float prev = 40.0f, highest = 0.0f, lowest = 255.0f;
    int half = PATTERN_TICKS_PER_WAVE / 2;
    for (int i = 1; i <= PATTERN_TICKS_PER_WAVE; i++) {
        float s = PatternController.increment();
        TEST_ASSERT_TRUE(s >= 40.0f - 0.01f && s <= 200.0f + 0.01f);
        if (i < half) TEST_ASSERT_TRUE(s > prev);
        if (i > half + 1) TEST_ASSERT_TRUE(s < prev);
        if (s > highest) highest = s;
        if (s < lowest) lowest = s;
        prev = s;
    }
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 200.0f, highest);
    // One wave later it is back near the minimum.
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 40.0f, prev);
}

void test_pattern_stops_at_the_limit_and_starts_over(void) {
    set_speeds(0, 255);
    PatternController.start();
    for (int i = 0; i < 100; i++) PatternController.increment();
    // At the limit: 0 means deny (stop and cool down), as Ramp/Stop.
    TEST_ASSERT_EQUAL_FLOAT(0.0f, PatternController.on_edge());
    TEST_ASSERT_EQUAL_FLOAT(0.0f, PatternController.stop());
    // After the cooldown the wave starts again at the minimum.
    TEST_ASSERT_EQUAL_FLOAT(0.0f, PatternController.start());
    TEST_ASSERT_TRUE(PatternController.increment() < 1.0f);
}

void test_pattern_keeps_min_and_max_in_order(void) {
    // Equal speeds: a steady motor. Min above max (before the config check): never above min.
    set_speeds(120, 120);
    PatternController.start();
    for (int i = 0; i < PATTERN_TICKS_PER_WAVE; i++) {
        TEST_ASSERT_EQUAL_FLOAT(120.0f, PatternController.increment());
    }
    set_speeds(150, 100);
    PatternController.start();
    for (int i = 0; i < PATTERN_TICKS_PER_WAVE; i++) {
        TEST_ASSERT_EQUAL_FLOAT(150.0f, PatternController.increment());
    }
}
