#include "system/motor_output.h"
#include "eom-hal.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "update_mode.h"
#include "util/motor_pulse.h"
#include <stddef.h>

static portMUX_TYPE motor_lock = portMUX_INITIALIZER_UNLOCKED;

// Written with the lock held; one byte or word each, so they can be read without.
static uint8_t motor_speed;
static bool motor_stopped;
static bool motor_held;
static uint32_t pulse_set; // beats a minute << 8 | percent on, 0 without pulses

// With the lock held only.
static uint8_t motor_written; // the output
static motor_pulse_t pulse = MOTOR_PULSE_INIT;
// The timer for the next edge, one shot, and what it is set for (INT64_MAX: nothing). Made for the
// first plugin that asks for pulses, and then kept.
static esp_timer_handle_t pulse_timer;
static int64_t pulse_timer_us = INT64_MAX;

uint8_t motor_output_speed(void) {
    return __atomic_load_n(&motor_speed, __ATOMIC_RELAXED);
}

bool motor_output_stopped(void) {
    return __atomic_load_n(&motor_stopped, __ATOMIC_RELAXED);
}

bool motor_output_held(void) {
    return __atomic_load_n(&motor_held, __ATOMIC_RELAXED);
}

motor_output_pulse_t motor_output_pulse(void) {
    uint32_t set = __atomic_load_n(&pulse_set, __ATOMIC_RELAXED);
    return (motor_output_pulse_t){ .bpm = (uint16_t)(set >> 8), .duty = (uint8_t)set };
}

uint8_t motor_output_told_speed(void) {
    motor_output_pulse_t set = motor_output_pulse();
    uint8_t speed = motor_output_speed();
    return set.bpm == 0 ? speed : motor_pulse_average(speed, set.duty);
}

void motor_output_lock(void) {
    portENTER_CRITICAL(&motor_lock);
}

void motor_output_unlock(void) {
    portEXIT_CRITICAL(&motor_lock);
}

// Lock held. Sets the timer for the next edge. esp_timer's own lock is a spinlock as well; it is
// taken inside this one only, and its callbacks run with it given back.
static void set_timer(int64_t now_us) {
    int64_t due_us = motor_pulse_due(&pulse);
    if (due_us == pulse_timer_us || pulse_timer == NULL) return;
    esp_timer_stop(pulse_timer); // or it was not running
    pulse_timer_us = due_us;
    if (due_us == INT64_MAX) return;
    uint64_t in_us = due_us > now_us ? (uint64_t)(due_us - now_us) : 0;
    // Refused: tried again at the next control step, which makes the edges until then.
    if (esp_timer_start_once(pulse_timer, in_us) != ESP_OK) pulse_timer_us = INT64_MAX;
}

// Lock held. The one place where the motor is written: the speed set, or 0 in a pulse's time off.
static void drive(bool also_unchanged) {
    int64_t now_us = esp_timer_get_time();
    uint8_t output = motor_pulse_update(&pulse, now_us, motor_speed > 0) ? motor_speed : 0;
    if (also_unchanged || output != motor_written) {
        motor_written = output;
        // One byte in the HAL and the PWM's registers, under the lock: two writes at once could leave
        // the two different. Right after another write, ESP-IDF 6.1 first waits for that one to take
        // effect (one PWM period, 57 us) with vTaskDelay(1). Under a spinlock that does not switch
        // tasks; the caller sleeps to the next tick once the lock is given back.
        eom_hal_set_motor_speed(output);
    }
    set_timer(now_us);
}

void motor_output_set(uint8_t speed) {
    if (speed > 0 && (motor_stopped || motor_held || update_mode_active())) speed = 0;
    __atomic_store_n(&motor_speed, speed, __ATOMIC_RELAXED);
    drive(true);
}

void motor_output_stop(void) {
    __atomic_store_n(&motor_stopped, true, __ATOMIC_RELAXED);
    motor_output_set(0);
    motor_output_end_pulse();
}

void motor_output_allow(void) {
    __atomic_store_n(&motor_stopped, false, __ATOMIC_RELAXED);
}

void motor_output_hold(bool held) {
    __atomic_store_n(&motor_held, held, __ATOMIC_RELAXED);
}

// esp_timer task. However late it comes, it only does what the speed set says at that moment.
static void on_edge(void* arg) {
    (void)arg;
    motor_output_lock();
    // It has fired. If it was set again while this waited for the lock, it is stopped and set anew.
    pulse_timer_us = INT64_MAX;
    drive(false);
    motor_output_unlock();
}

bool motor_output_pulse_ready(void) {
    if (__atomic_load_n(&pulse_timer, __ATOMIC_ACQUIRE) != NULL) return true;
    const esp_timer_create_args_t args = { .callback = on_edge, .name = "motor_pulse" };
    esp_timer_handle_t made = NULL;
    if (esp_timer_create(&args, &made) != ESP_OK) return false;
    motor_output_lock();
    if (pulse_timer == NULL) {
        __atomic_store_n(&pulse_timer, made, __ATOMIC_RELEASE);
        made = NULL;
    }
    motor_output_unlock();
    if (made != NULL) esp_timer_delete(made); // two plugins at once, on two tasks
    return true;
}

void motor_output_set_pulse(int bpm, int duty) {
    motor_pulse_set(&pulse, bpm, duty);
    __atomic_store_n(&pulse_set, (uint32_t)pulse.bpm << 8 | pulse.duty, __ATOMIC_RELAXED);
    drive(false);
}

void motor_output_end_pulse(void) {
    motor_pulse_end(&pulse);
    __atomic_store_n(&pulse_set, 0, __ATOMIC_RELAXED);
    drive(false);
}

void motor_output_poll(void) {
    if (motor_pulse_due(&pulse) != INT64_MAX) drive(false);
}
