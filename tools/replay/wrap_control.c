/*
 * The firmware's control loop, as it is: this file includes src/orgasm_control.c and adds what a
 * replay needs to reach its private state (the state the device had when the recording began,
 * and the random part of each cooldown, which the device does not record).
 */
#include "replay.h"
#include <stdlib.h>

// The control code calls esp_random() in one place: the random part of a cooldown.
#include "esp_random.h"
#define esp_random replay_random
#include "../../src/orgasm_control.c"
#undef esp_random

void replay_force_due(void) {
    unsigned long now = esp_timer_get_time() / 1000UL;
    int hz = Config.update_frequency_hz > 0 ? Config.update_frequency_hz : 1;
    arousal_state.last_update_ms = now - (1000UL / (unsigned long)hz) - 1;
}

void replay_set_last_step_us(int64_t us) {
    arousal_state.last_update_us = us;
}

void replay_set_arousal(double value) {
    _set_arousal((float)value);
}

void replay_fill_average(uint16_t value) {
    if (arousal_state.average == NULL) return;
    for (size_t i = 0; i < arousal_state.average->window; i++) {
        running_average_add_value(arousal_state.average, value);
    }
    arousal_state.pressure_average = running_avergae_get_average(arousal_state.average);
}

unsigned replay_trough(void) {
    return arousal_state.peak_start;
}

int replay_ctl_state(void) {
    switch (output_state.control_state) {
    case OC_STATE_RUNNING: return REPLAY_CTL_RUNNING;
    case OC_STATE_COOLDOWN: return REPLAY_CTL_COOLDOWN;
    default: return REPLAY_CTL_RESUMING;
    }
}

void replay_seed_cooldown(unsigned long start_ms) {
    output_state.control_state = OC_STATE_COOLDOWN;
    output_state.cooldown_start_ms = start_ms;
    output_state.motor_speed = 0;
}

void replay_end_cooldown(void) {
    output_state.control_state = OC_STATE_RESUMING;
}

void replay_seed_running(void) {
    output_state.control_state = OC_STATE_RUNNING;
    output_state.resume_start_ms =
        esp_timer_get_time() / 1000UL - (unsigned long)Config.arousal_holdoff_ms;
}

void replay_set_motor_speed(double speed) {
    output_state.motor_speed = (float)speed;
}

void replay_set_motor(unsigned speed) {
    motor_output_lock();
    motor_output_set((uint8_t)speed);
    motor_output_unlock();
}

unsigned long replay_cooldown_start_ms(void) {
    return output_state.cooldown_start_ms;
}

void replay_set_cooldown_jitter(unsigned long ms) {
    output_state.cooldown_jitter_ms = ms;
}
