/**
 * Motor Min Speed kept at or below Motor Max Speed (src/util/motor_speed_range.c): the rule the
 * range check (config.json, configSet, `config set`, plugins) and the device menus apply.
 */
#include "../../src/util/motor_speed_range.c"

#include <unity.h>

void test_motor_speed_range_min_above_max_is_lowered_to_max(void) {
    uint8_t min = 60;
    TEST_ASSERT_TRUE(motor_speed_range_fix(&min, 40));
    TEST_ASSERT_EQUAL_UINT8(40, min);

    min = 10;
    TEST_ASSERT_TRUE(motor_speed_range_fix(&min, 9));
    TEST_ASSERT_EQUAL_UINT8(9, min);

    min = 255;
    TEST_ASSERT_TRUE(motor_speed_range_fix(&min, 0));
    TEST_ASSERT_EQUAL_UINT8(0, min);
}

void test_motor_speed_range_min_equal_to_max_is_kept(void) {
    uint8_t min = 128;
    TEST_ASSERT_FALSE(motor_speed_range_fix(&min, 128));
    TEST_ASSERT_EQUAL_UINT8(128, min);

    min = 0;
    TEST_ASSERT_FALSE(motor_speed_range_fix(&min, 0));
    TEST_ASSERT_EQUAL_UINT8(0, min);
}

void test_motor_speed_range_normal_values_are_unchanged(void) {
    uint8_t min = 10; // the defaults: 10 / 128
    TEST_ASSERT_FALSE(motor_speed_range_fix(&min, 128));
    TEST_ASSERT_EQUAL_UINT8(10, min);

    min = 0;
    TEST_ASSERT_FALSE(motor_speed_range_fix(&min, 255));
    TEST_ASSERT_EQUAL_UINT8(0, min);
}
