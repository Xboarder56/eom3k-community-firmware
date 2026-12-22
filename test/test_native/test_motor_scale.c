/**
 * A plugin's speed scale for automatic mode (include/util/motor_scale.h).
 */
#include "util/motor_scale.h"

#include <unity.h>

void test_motor_scale(void) {
    TEST_ASSERT_EQUAL_UINT8(0, motor_scale_clamp(-5));
    TEST_ASSERT_EQUAL_UINT8(37, motor_scale_clamp(37));
    TEST_ASSERT_EQUAL_UINT8(100, motor_scale_clamp(1000));

    TEST_ASSERT_EQUAL_UINT8(100, motor_scale_apply(200, 50, 10));
    TEST_ASSERT_EQUAL_UINT8(217, motor_scale_apply(255, 85, 10));
    // Not under Motor Min Speed, but a speed that is under it stays as it is.
    TEST_ASSERT_EQUAL_UINT8(60, motor_scale_apply(100, 50, 60));
    TEST_ASSERT_EQUAL_UINT8(20, motor_scale_apply(20, 50, 60));
    TEST_ASSERT_EQUAL_UINT8(1, motor_scale_apply(3, 10, 0));

    // Every value: never higher, off only for a stop or 0 %, and no change at 100 %.
    for (int speed = 0; speed <= 255; speed++) {
        for (int percent = 0; percent <= 100; percent++) {
            for (int min = 0; min <= 255; min += 15) {
                uint8_t out = motor_scale_apply((uint8_t)speed, (uint8_t)percent, (uint8_t)min);
                TEST_ASSERT_TRUE(out <= speed);
                TEST_ASSERT_EQUAL_INT(speed > 0 && percent > 0, out > 0);
                if (percent == 100) TEST_ASSERT_EQUAL_UINT8(speed, out);
                if (percent > 0 && speed >= min) TEST_ASSERT_TRUE(out >= min);
            }
        }
    }
}
