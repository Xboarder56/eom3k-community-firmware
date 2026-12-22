#include "config.h"
#include "esp_random.h"
#include "orgasm_control.h"
#include "util/waveform_modes.h"
#include "vibration_mode_controller.h"
#include <stdlib.h>

/*
 * Tide, Staircase, Heartbeat and Surge: waveforms on the Ramp/Stop ramp (util/waveform_modes.h
 * has the shapes). Like Ramp/Stop and Pattern, on_edge returns 0: at the Arousal Limit the control
 * loop stops the motor and cools down as always, and after the cooldown the waveform starts again
 * from the beginning. Every speed is between Motor Min Speed and Motor Max Speed.
 *
 * One state for the four: only the selected mode is stepped. A mode chosen while automatic mode
 * runs carries on from the state the last one left (its ramp, for one), without a start; every
 * value in it is bounded, so any mix of them still gives a speed within the range.
 */

static waveform_state_t state;

// Surge's times. esp_random(), as the cooldown's random part: random() gives the same numbers after every
// power-on.
static uint32_t draw(void) {
    return esp_random();
}

static float speed(waveform_kind_t kind, float tick_s) {
    float share = waveform_step(&state, kind, tick_s, Config.motor_ramp_time_s, draw);
    return waveform_speed(Config.motor_min_speed, Config.motor_max_speed, share);
}

static float start(waveform_kind_t kind) {
    waveform_reset(&state);
    return speed(kind, 0.0f);
}

static float increment(waveform_kind_t kind) {
    return speed(kind, orgasm_control_get_tick_seconds());
}

static float stop(void) {
    waveform_reset(&state);
    return 0.0f;
}

static float on_edge(void) {
    return 0;
}

static void tick(float motor_speed, uint16_t arousal) {
    (void)motor_speed;
    (void)arousal;
}

static float tide_start(void) {
    return start(WAVEFORM_TIDE);
}
static float tide_increment(void) {
    return increment(WAVEFORM_TIDE);
}
static float staircase_start(void) {
    return start(WAVEFORM_STAIRCASE);
}
static float staircase_increment(void) {
    return increment(WAVEFORM_STAIRCASE);
}
static float heartbeat_start(void) {
    return start(WAVEFORM_HEARTBEAT);
}
static float heartbeat_increment(void) {
    return increment(WAVEFORM_HEARTBEAT);
}
static float surge_start(void) {
    return start(WAVEFORM_SURGE);
}
static float surge_increment(void) {
    return increment(WAVEFORM_SURGE);
}

const vibration_mode_controller_t TideController = {
    .start = tide_start,
    .increment = tide_increment,
    .stop = stop,
    .on_edge = on_edge,
    .tick = tick,
};

const vibration_mode_controller_t StaircaseController = {
    .start = staircase_start,
    .increment = staircase_increment,
    .stop = stop,
    .on_edge = on_edge,
    .tick = tick,
};

const vibration_mode_controller_t HeartbeatController = {
    .start = heartbeat_start,
    .increment = heartbeat_increment,
    .stop = stop,
    .on_edge = on_edge,
    .tick = tick,
};

const vibration_mode_controller_t SurgeController = {
    .start = surge_start,
    .increment = surge_increment,
    .stop = stop,
    .on_edge = on_edge,
    .tick = tick,
};
