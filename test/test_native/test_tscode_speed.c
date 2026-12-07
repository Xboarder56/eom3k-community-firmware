/**
 * TS-code speeds as motor speeds (src/util/tscode_speed.c): held to range, NaN is 0.
 */
#include "../../src/util/tscode_speed.c"

#include <math.h>
#include <unity.h>

void test_tscode_speed_percentage_in_range(void) {
    TEST_ASSERT_EQUAL_UINT8(0, tscode_speed_byte(0.0f, true));
    TEST_ASSERT_EQUAL_UINT8(128, tscode_speed_byte(0.5f, true));
    TEST_ASSERT_EQUAL_UINT8(3, tscode_speed_byte(0.01f, true));
    TEST_ASSERT_EQUAL_UINT8(255, tscode_speed_byte(1.0f, true));
}

void test_tscode_speed_percentage_out_of_range(void) {
    TEST_ASSERT_EQUAL_UINT8(255, tscode_speed_byte(1.01f, true));
    TEST_ASSERT_EQUAL_UINT8(255, tscode_speed_byte(2.0f, true));
    TEST_ASSERT_EQUAL_UINT8(255, tscode_speed_byte(1e30f, true));
    TEST_ASSERT_EQUAL_UINT8(255, tscode_speed_byte(INFINITY, true));
    TEST_ASSERT_EQUAL_UINT8(0, tscode_speed_byte(-0.5f, true));
    TEST_ASSERT_EQUAL_UINT8(0, tscode_speed_byte(-INFINITY, true));
    TEST_ASSERT_EQUAL_UINT8(0, tscode_speed_byte(NAN, true));
}

void test_tscode_speed_plain_values(void) {
    TEST_ASSERT_EQUAL_UINT8(0, tscode_speed_byte(0.0f, false));
    TEST_ASSERT_EQUAL_UINT8(100, tscode_speed_byte(100.0f, false));
    TEST_ASSERT_EQUAL_UINT8(100, tscode_speed_byte(100.9f, false)); // fraction dropped, as before
    TEST_ASSERT_EQUAL_UINT8(255, tscode_speed_byte(255.0f, false));
    TEST_ASSERT_EQUAL_UINT8(255, tscode_speed_byte(300.0f, false));
    TEST_ASSERT_EQUAL_UINT8(255, tscode_speed_byte(1e9f, false));
    TEST_ASSERT_EQUAL_UINT8(0, tscode_speed_byte(-1.0f, false));
    TEST_ASSERT_EQUAL_UINT8(0, tscode_speed_byte(NAN, false));
}
