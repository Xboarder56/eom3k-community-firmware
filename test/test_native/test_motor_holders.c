/**
 * Who gets set_motor_speed's error, and how often (include/util/motor_holders.h).
 */
#include "util/motor_holders.h"

#include <unity.h>

void test_motor_holders(void) {
    motor_holders_t m = { 0 };
    int a, b, never, many[MOTOR_HOLDERS_MAX + 2];

    // Never had the motor: every time.
    for (int i = 0; i < 3; i++) TEST_ASSERT_TRUE(motor_holders_refuse(&m, &never));
    TEST_ASSERT_TRUE(motor_holders_refuse(&m, NULL));

    // Had it and lost it: once. Each on its own.
    motor_holders_took(&m, &a);
    motor_holders_took(&m, &b);
    TEST_ASSERT_TRUE(motor_holders_refuse(&m, &a));
    TEST_ASSERT_TRUE(motor_holders_refuse(&m, &b));
    for (int i = 0; i < 100; i++) {
        TEST_ASSERT_FALSE(motor_holders_refuse(&m, &a));
        TEST_ASSERT_FALSE(motor_holders_refuse(&m, &b));
        // Taking the motor again and again does not start the errors again...
        motor_holders_took(&m, &a);
    }
    // ...driving it does.
    motor_holders_drove(&m, &a);
    TEST_ASSERT_TRUE(motor_holders_refuse(&m, &a));
    TEST_ASSERT_FALSE(motor_holders_refuse(&m, &a));
    TEST_ASSERT_FALSE(motor_holders_refuse(&m, &b));

    // Gone: the address starts afresh.
    motor_holders_gone(&m, &a);
    TEST_ASSERT_TRUE(motor_holders_refuse(&m, &a));
    TEST_ASSERT_TRUE(motor_holders_refuse(&m, &a));

    // More holders than places: the oldest is forgotten, nothing else breaks.
    m = (motor_holders_t){ 0 };
    for (int i = 0; i < MOTOR_HOLDERS_MAX + 2; i++) motor_holders_took(&m, &many[i]);
    TEST_ASSERT_TRUE(motor_holders_refuse(&m, &many[MOTOR_HOLDERS_MAX + 1]));
    TEST_ASSERT_FALSE(motor_holders_refuse(&m, &many[MOTOR_HOLDERS_MAX + 1]));
    TEST_ASSERT_TRUE(motor_holders_refuse(&m, &many[0]));
    TEST_ASSERT_TRUE(motor_holders_refuse(&m, &many[0]));
}
