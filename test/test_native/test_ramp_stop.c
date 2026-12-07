/**
 * Vibration mode Ramp/Stop (src/vibration_modes/ramp_stop_controller.c), compiled as it is. The
 * tick length comes from test_detection.c's orgasm_control_get_tick_seconds() (28 ms).
 */
#include "../../src/vibration_modes/ramp_stop_controller.c"

#include <unity.h>

static float ramp(uint8_t min, uint8_t max, int ticks) {
    Config.motor_min_speed = min;
    Config.motor_max_speed = max;
    Config.motor_ramp_time_s = 20;
    float s = RampStopController.start();
    for (int i = 0; i < ticks; i++) {
        s = RampStopController.increment();
        RampStopController.tick(s, 0);
    }
    return s;
}

void test_ramp_stop_ramps_from_min_to_max(void) {
    TEST_ASSERT_EQUAL_FLOAT(10.0f, ramp(10, 128, 0));
    float half = ramp(10, 128, 350); // about 10 s of 20 s
    TEST_ASSERT_TRUE(half > 40.0f && half < 100.0f);
    TEST_ASSERT_EQUAL_FLOAT(128.0f, ramp(10, 128, 2000));
}

void test_ramp_stop_min_above_max_holds_max(void) {
    // Past the config check (a replay's --set): the motor must not fall to 0 and stay off.
    TEST_ASSERT_EQUAL_FLOAT(40.0f, ramp(60, 40, 0));
    TEST_ASSERT_EQUAL_FLOAT(40.0f, ramp(60, 40, 1));
    TEST_ASSERT_EQUAL_FLOAT(40.0f, ramp(60, 40, 5000));
    TEST_ASSERT_EQUAL_FLOAT(9.0f, ramp(10, 9, 5000));
}
