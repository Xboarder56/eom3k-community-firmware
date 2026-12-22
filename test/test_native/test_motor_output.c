/**
 * The motor's one owner (src/system/motor_output.c, the file itself): what goes to the motor, and
 * that nothing but 0 does after a stop or during an update, whoever asks.
 */
#include "../../src/system/motor_output.c"

#include <unity.h>

static uint8_t out;       // the motor
static int writes;
static int writes_unlocked; // made without the lock: never
static bool updating;

void eom_hal_set_motor_speed(uint8_t speed) {
    out = speed;
    writes++;
    if (motor_lock != 1) writes_unlocked++;
}

bool update_mode_active(void) {
    return updating;
}

static void set(uint8_t speed) {
    motor_output_lock();
    motor_output_set(speed);
    motor_output_unlock();
}

static void stop(void) {
    motor_output_lock();
    motor_output_stop();
    motor_output_unlock();
}

static void allow(void) {
    motor_output_lock();
    motor_output_allow();
    motor_output_unlock();
}

static void fresh(void) {
    updating = false;
    allow();
    set(0);
    writes = writes_unlocked = 0;
}

void test_motor_output_passes_speeds(void) {
    fresh();
    for (int speed = 0; speed <= 255; speed++) {
        set((uint8_t)speed);
        TEST_ASSERT_EQUAL_UINT8(speed, out);
        TEST_ASSERT_EQUAL_UINT8(speed, motor_output_speed());
    }
    TEST_ASSERT_EQUAL_INT(256, writes);
    TEST_ASSERT_EQUAL_INT(0, writes_unlocked);
    TEST_ASSERT_EQUAL_INT(0, motor_lock); // given back every time
}

void test_motor_output_stop_has_the_last_word(void) {
    fresh();
    set(200);
    stop();
    TEST_ASSERT_EQUAL_UINT8(0, out);
    TEST_ASSERT_TRUE(motor_output_stopped());
    // A step, a plugin or a mode change that was under way, on whatever task.
    for (int i = 0; i < 5; i++) {
        set((uint8_t)(50 * i + 55));
        TEST_ASSERT_EQUAL_UINT8(0, out);
        TEST_ASSERT_EQUAL_UINT8(0, motor_output_speed());
    }
    // A second stop, then the user's action: the motor stays off until something sets it.
    stop();
    allow();
    TEST_ASSERT_FALSE(motor_output_stopped());
    TEST_ASSERT_EQUAL_UINT8(0, out);
    set(120);
    TEST_ASSERT_EQUAL_UINT8(120, out);
    TEST_ASSERT_EQUAL_INT(0, writes_unlocked);
}

void test_motor_output_off_during_an_update(void) {
    fresh();
    set(90);
    updating = true;
    set(91);
    TEST_ASSERT_EQUAL_UINT8(0, out);
    set(0);
    TEST_ASSERT_EQUAL_UINT8(0, out);
    updating = false;
    set(92);
    TEST_ASSERT_EQUAL_UINT8(92, out);
}
