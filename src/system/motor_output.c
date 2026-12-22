#include "system/motor_output.h"
#include "eom-hal.h"
#include "freertos/FreeRTOS.h"
#include "update_mode.h"

static portMUX_TYPE motor_lock = portMUX_INITIALIZER_UNLOCKED;

// Written with the lock held; single bytes, so they can be read without.
static uint8_t motor_speed;
static bool motor_stopped;

uint8_t motor_output_speed(void) {
    return __atomic_load_n(&motor_speed, __ATOMIC_RELAXED);
}

bool motor_output_stopped(void) {
    return __atomic_load_n(&motor_stopped, __ATOMIC_RELAXED);
}

void motor_output_lock(void) {
    portENTER_CRITICAL(&motor_lock);
}

void motor_output_unlock(void) {
    portEXIT_CRITICAL(&motor_lock);
}

void motor_output_set(uint8_t speed) {
    if (speed > 0 && (motor_stopped || update_mode_active())) speed = 0;
    __atomic_store_n(&motor_speed, speed, __ATOMIC_RELAXED);
    // One byte in the HAL and the PWM's registers: no wait, so it may run under the lock. Two writes
    // at once could leave the two different.
    eom_hal_set_motor_speed(speed);
}

void motor_output_stop(void) {
    __atomic_store_n(&motor_stopped, true, __ATOMIC_RELAXED);
    motor_output_set(0);
}

void motor_output_allow(void) {
    __atomic_store_n(&motor_stopped, false, __ATOMIC_RELAXED);
}
